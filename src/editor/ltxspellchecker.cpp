#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTextStream>

#include <hunspell/hunspell.hxx>

#include <editor/LtxSpellchecker>

LTX_NAMESPACE

/*!
    \class LtxSpellChecker
    \inmodule TeXnical
    \brief The LtxSpellChecker class wraps Hunspell to provide singleton
    spellchecking, suggestion lookup, session ignore lists, and persistent user
    dictionary management.

    \sa LtxSpellCheckDialog, LtxUserDictDialog, LtxEditor
*/

/*!
    \fn void LtxSpellChecker::dictionaryChanged(const QString &name)

    This signal is emitted after switching the active Hunspell dictionary to
    \a name.
*/

/*!
    \fn void LtxSpellChecker::userDictionaryChanged()

    This signal is emitted when a word is ignored for the session or added to
    or removed from the persistent user dictionary.
*/

/*!
    Returns the global LtxSpellChecker instance.
*/
LtxSpellChecker &LtxSpellChecker::instance()
{
    static LtxSpellChecker s_instance;
    return s_instance;
}

LtxSpellChecker::LtxSpellChecker(QObject *parent)
    : QObject(parent)
{
    discoverDictionaries();

    DEF_SETTINGS;
    const QString preferred = GET_SETTINGS_WITH("Tools/SpellcheckDictionary", QString, QStringLiteral("en_US"));
    if (!loadDictionary(preferred) && !m_dictPaths.isEmpty()) {
        QStringList keys = m_dictPaths.keys();
        keys.sort();
        loadDictionary(keys.first());
    }
}

LtxSpellChecker::~LtxSpellChecker()
{
    delete m_hunspell;
    m_hunspell = nullptr;
}

void LtxSpellChecker::discoverDictionaries()
{
    m_dictPaths.clear();

    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList searchDirs = {
        appDir + QStringLiteral("/dicts"),
        appDir + QStringLiteral("/../Resources/dicts"),
        QStringLiteral("/usr/share/hunspell"),
        QStringLiteral("/usr/share/myspell/dicts")
    };

    for (const QString &dirPath : searchDirs) {
        QDir dir(dirPath);
        if (!dir.exists()) {
            continue;
        }

        const QFileInfoList affFiles = dir.entryInfoList({QStringLiteral("*.aff")}, QDir::Files);
        for (const QFileInfo &aff : affFiles) {
            const QString base = aff.completeBaseName();
            const QString dicPath = dir.filePath(base + QStringLiteral(".dic"));
            if (QFileInfo::exists(dicPath) && !m_dictPaths.contains(base)) {
                m_dictPaths.insert(base, dir.filePath(base));
            }
        }
    }
}

/*!
    Returns \c true if a Hunspell dictionary is currently loaded; otherwise
    returns \c false.
*/
bool LtxSpellChecker::isLoaded() const
{
    return m_hunspell != nullptr;
}

/*!
    Returns the base name of the active dictionary, or an empty string if none
    is loaded.
*/
QString LtxSpellChecker::currentDictionary() const
{
    return m_currentDict;
}

/*!
    Returns a case-insensitively sorted list of discovered dictionary base
    names.
*/
QStringList LtxSpellChecker::availableDictionaries() const
{
    QStringList list = m_dictPaths.keys();
    list.sort(Qt::CaseInsensitive);
    return list;
}

/*!
    Loads the Hunspell \c .aff/\c .dic pair identified by \a name, reloads the
    persistent user dictionary into it, stores the selection under
    \c Tools/SpellcheckDictionary, and emits dictionaryChanged().

    Returns \c true if \a name was discovered and loaded; otherwise returns
    \c false.
*/
bool LtxSpellChecker::loadDictionary(const QString &name)
{
    if (!m_dictPaths.contains(name)) {
        return false;
    }

    const QString base = m_dictPaths.value(name);
    const QByteArray affBytes = (base + QStringLiteral(".aff")).toLocal8Bit();
    const QByteArray dicBytes = (base + QStringLiteral(".dic")).toLocal8Bit();

    delete m_hunspell;
    m_hunspell = new Hunspell(affBytes.constData(), dicBytes.constData());
    m_currentDict = name;

    const auto enc = QStringConverter::encodingForName(m_hunspell->get_dict_encoding());
    m_encoding = enc.value_or(QStringConverter::Utf8);

    loadUserDictionary();

    DEF_SETTINGS;
    SET_SETTINGS("Tools/SpellcheckDictionary", name);
    emit dictionaryChanged(name);
    return true;
}

/*!
    Returns \c true if \a word is accepted by the active dictionary, user
    dictionary, or session ignore list; otherwise returns \c false.

    Single-character tokens, words containing digits, and all-uppercase
    acronyms are always accepted.
*/
bool LtxSpellChecker::checkWord(const QString &word) const
{
    if (!m_hunspell || word.size() <= 1) {
        return true;
    }

    if (m_ignoredWords.contains(word) || m_userWords.contains(word)) {
        return true;
    }

    // skip words with digits or all-uppercase acronyms
    bool hasLower = false;
    for (const QChar c : word) {
        if (c.isDigit()) {
            return true;
        }

        if (c.isLower()) {
            hasLower = true;
        }
    }

    if (!hasLower) {
        return true;
    }

    QStringEncoder encoder(m_encoding);
    const QByteArray encoded = encoder(word);
    return m_hunspell->spell(encoded.toStdString());
}

/*!
    Returns a list of spelling suggestions for \a word decoded from the active
    dictionary's character encoding.
*/
QStringList LtxSpellChecker::suggest(const QString &word) const
{
    QStringList out;
    if (!m_hunspell || word.isEmpty()) {
        return out;
    }

    QStringEncoder encoder(m_encoding);
    const QByteArray encoded = encoder(word);
    const std::vector<std::string> raw = m_hunspell->suggest(encoded.toStdString());

    QStringDecoder decoder(m_encoding);
    out.reserve(static_cast<int>(raw.size()));
    for (const std::string &s : raw) {
        out.append(decoder(QByteArray::fromStdString(s)));
    }

    return out;
}

/*!
    Adds \a word to the in-memory ignore list for the current session and emits
    userDictionaryChanged().
*/
void LtxSpellChecker::ignoreWord(const QString &word)
{
    if (!word.isEmpty()) {
        m_ignoredWords.insert(word);
        emit userDictionaryChanged();
    }
}

/*!
    Adds \a word to the active Hunspell instance and persistent user dictionary
    file, then emits userDictionaryChanged().
*/
void LtxSpellChecker::addToUserDictionary(const QString &word)
{
    if (word.isEmpty() || m_userWords.contains(word)) {
        return;
    }

    m_userWords.insert(word);
    if (m_hunspell) {
        QStringEncoder encoder(m_encoding);
        m_hunspell->add(encoder(word).data.toStdString());
    }

    saveUserDictionary();
    emit userDictionaryChanged();
}

/*!
    Removes \a word from the active Hunspell instance and persistent user
    dictionary file, then emits userDictionaryChanged().
*/
void LtxSpellChecker::removeFromUserDictionary(const QString &word)
{
    if (!m_userWords.remove(word)) {
        return;
    }

    if (m_hunspell) {
        QStringEncoder encoder(m_encoding);
        m_hunspell->remove(encoder(word).data.toStdString());
    }

    saveUserDictionary();
    emit userDictionaryChanged();
}

/*!
    Returns a case-insensitively sorted list of words stored in the persistent
    user dictionary.
*/
QStringList LtxSpellChecker::userDictionaryWords() const
{
    QStringList list(m_userWords.begin(), m_userWords.end());
    list.sort(Qt::CaseInsensitive);
    return list;
}

QString LtxSpellChecker::userDictionaryPath() const
{
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);
    return dataDir + QStringLiteral("/user_dict.txt");
}

void LtxSpellChecker::loadUserDictionary()
{
    m_userWords.clear();
    QFile file(userDictionaryPath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    QStringEncoder encoder(m_encoding);
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString w = in.readLine().trimmed();
        if (!w.isEmpty()) {
            m_userWords.insert(w);
            if (m_hunspell) {
                m_hunspell->add(encoder(w).data.toStdString());
            }
        }
    }
}

void LtxSpellChecker::saveUserDictionary() const
{
    QFile file(userDictionaryPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return;
    }

    QStringList sorted = userDictionaryWords();
    QTextStream out(&file);
    for (const QString &w : std::as_const(sorted)) {
        out << w << '\n';
    }
}

LTX_END_NAMESPACE
