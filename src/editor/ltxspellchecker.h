#ifndef LTXSPELLCHECKER_H
#define LTXSPELLCHECKER_H

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringConverter>
#include <QStringList>

#include <LtxGlobals>

class Hunspell;

LTX_NAMESPACE

class LtxSpellChecker : public QObject
{
    Q_OBJECT

public:
    static LtxSpellChecker &instance();

    bool isLoaded() const;
    QString currentDictionary() const;
    QStringList availableDictionaries() const;
    bool loadDictionary(const QString &name);

    bool checkWord(const QString &word) const;
    QStringList suggest(const QString &word) const;

    void ignoreWord(const QString &word);
    void addToUserDictionary(const QString &word);
    void removeFromUserDictionary(const QString &word);
    QStringList userDictionaryWords() const;

signals:
    void dictionaryChanged(const QString &name);
    void userDictionaryChanged();

private:
    explicit LtxSpellChecker(QObject *parent = nullptr);
    ~LtxSpellChecker() override;

    void discoverDictionaries();
    void loadUserDictionary();
    void saveUserDictionary() const;
    QString userDictionaryPath() const;

    Hunspell *m_hunspell = nullptr;
    QString m_currentDict;
    QStringConverter::Encoding m_encoding = QStringConverter::Utf8;
    QHash<QString, QString> m_dictPaths; // name -> base path (without .aff/.dic)
    QSet<QString> m_ignoredWords;
    QSet<QString> m_userWords;
};

LTX_END_NAMESPACE

#endif // LTXSPELLCHECKER_H
