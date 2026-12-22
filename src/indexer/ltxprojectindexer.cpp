#include <QtConcurrentRun>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QStringConverter>
#include <QTimer>

#include <indexer/LtxProjectIndexer>

LTX_NAMESPACE

namespace
{

bool isAsciiLetter(QChar ch)
{
    ushort u = ch.unicode();
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
}

bool isCommandLetter(QChar ch)
{
    return isAsciiLetter(ch) || ch == '@' || ch == '_';
}

QString collapseWhitespace(const QString &text)
{
    QString out;
    out.reserve(text.size());
    bool inSpace = true;

    for (QChar ch : text) {
        if (ch.isSpace()) {
            if (!inSpace) {
                out.append(QLatin1Char(' '));
                inSpace = true;
            }
        } else {
            out.append(ch);
            inSpace = false;
        }
    }

    if (out.endsWith(QLatin1Char(' ')))
        out.chop(1);
    return out;
}

// extracts balanced {}, it goes past '}'.
bool extractBracedArg(const QString &text, int openBraceIdx, QString &outArg, int &outNextIdx)
{
    const int n = text.size();
    if (openBraceIdx < 0 || openBraceIdx >= n || text.at(openBraceIdx) != QLatin1Char('{'))
        return false;

    int depth = 1;
    int i = openBraceIdx + 1;
    while (i < n && depth > 0) {
        QChar ch = text.at(i);
        if (ch == QLatin1Char('\\')) {
            i += 2;
            continue;
        }

        if (ch == QLatin1Char('{'))
            ++depth;
        else if (ch == QLatin1Char('}'))
            --depth;
        ++i;
    }

    if (depth != 0)
        return false;

    outArg = text.mid(openBraceIdx + 1, (i - 1) - (openBraceIdx + 1));
    outNextIdx = i;
    return true;
}

int skipWhitespaceAndComments(const QString &text, int pos)
{
    const int n = text.size();

    while (pos < n) {
        QChar ch = text.at(pos);
        if (ch.isSpace()) {
            ++pos;
        } else if (ch == QLatin1Char('%')) {
            while (pos < n && text.at(pos) != QLatin1Char('\n'))
                ++pos;
        } else {
            break;
        }
    }

    return pos;
}

QString extractYearFromDate(const QString &dateStr)
{
    int run = 0;

    for (int i = 0; i < dateStr.size(); ++i) {
        if (dateStr.at(i).isDigit()) {
            ++run;
            if (run == 4)
                return dateStr.mid(i - 3, 4);
        } else {
            run = 0;
        }
    }

    return dateStr.trimmed();
}

}

/*!
    \struct LtxLabelEntry
    \inmodule TeXnical
    \brief Represents an indexed LaTeX \c {\label} definition.

    \a line and \a column are 0-based coordinates within \a filePath.
    \a context stores the nearest enclosing section or caption command, or the
    collapsed source line when none has been seen.
*/

/*!
    \struct LtxBibEntry
    \inmodule TeXnical
    \brief Represents an indexed BibTeX or BibLaTeX bibliography entry.

    \a line and \a column are 0-based coordinates pointing at the \c '@'
    character of the entry in \a filePath. \a venue stores the first available
    field among \c journal, \c journaltitle, \c booktitle, and \c publisher.
*/

/*!
    \struct LtxProjectIndexSnapshot
    \inmodule TeXnical
    \brief Holds the result of an asynchronous full-project index scan.
*/

/*!
    \class LtxProjectIndexer
    \inmodule TeXnical
    \brief Indexes LaTeX labels and BibTeX entries across a project directory.

    LtxProjectIndexer scans \c .tex, \c .sty, \c .cls, \c .ltx, and \c .bib
    files asynchronously on a worker thread, watches the project tree for file
    system changes, and supports debounced reindexing of unsaved editor
    buffers. Hidden directories, \c build, \c out, and \c {_minted-*}
    directories are skipped during scanning.
*/

/*!
    \fn void LtxProjectIndexer::indexUpdated()

    This signal is emitted whenever the indexed labels or bibliography entries
    change after a scan, file system event, buffer reindex, or \l clear().
*/

/*!
    Constructs an LtxProjectIndexer with the given \a parent.

    Sets up the file system watcher, background scan watcher, and a 350 ms
    single-shot debounce timer for unsaved buffer updates.
*/
LtxProjectIndexer::LtxProjectIndexer(QObject *parent)
    : QObject(parent),
      m_watcher(new QFileSystemWatcher(this)),
      m_scanWatcher(new QFutureWatcher<LtxProjectIndexSnapshot>(this)),
      m_bufferTimer(new QTimer(this))
{
    m_bufferTimer->setSingleShot(true);
    m_bufferTimer->setInterval(350);

    connect(m_scanWatcher, &QFutureWatcher<LtxProjectIndexSnapshot>::finished,
            this, &LtxProjectIndexer::onScanFinished);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged,
            this, &LtxProjectIndexer::onDirectoryChanged);
    connect(m_watcher, &QFileSystemWatcher::fileChanged,
            this, &LtxProjectIndexer::onFileChanged);
    connect(m_bufferTimer, &QTimer::timeout,
            this, &LtxProjectIndexer::onBufferTimerTimeout);
}

/*!
    Destroys the LtxProjectIndexer, waiting for any active background scan to
    finish before returning.
*/
LtxProjectIndexer::~LtxProjectIndexer()
{
    if (m_scanWatcher->isRunning())
        m_scanWatcher->waitForFinished();
}

/*!
    Resolves \a rawName to an existing file on disk, trying \a rawName as given
    followed by each extension in \a defaultExtensions if not already present.

    Searches relative to the directory containing \a currentFilePath first and
    then relative to \l rootPath(). Returns the cleaned absolute file path, or
    an empty string if no matching file exists.
*/
QString LtxProjectIndexer::resolveProjectFile(const QString &rawName, const QString &currentFilePath,
    const QStringList &defaultExtensions) const
{
    const QString cleaned = rawName.trimmed();
    if (cleaned.isEmpty()) {
        return QString();
    }

    QStringList candidates;
    candidates.append(cleaned);
    for (const QString &ext : defaultExtensions) {
        if (!cleaned.endsWith(ext, Qt::CaseInsensitive)) {
            candidates.append(cleaned + ext);
        }
    }

    QStringList baseDirs;
    if (!currentFilePath.isEmpty()) {
        const QString curDir = QFileInfo(currentFilePath).absolutePath();
        if (!curDir.isEmpty()) {
            baseDirs.append(curDir);
        }
    }

    if (!m_rootPath.isEmpty() && !baseDirs.contains(m_rootPath)) {
        baseDirs.append(m_rootPath);
    }

    for (const QString &baseDir : baseDirs) {
        const QDir dir(baseDir);
        for (const QString &cand : candidates) {
            const QFileInfo fi(dir.filePath(cand));
            if (fi.exists() && fi.isFile()) {
                return QDir::cleanPath(fi.absoluteFilePath());
            }
        }
    }

    return QString();
}

/*!
    Clears the current index and starts an asynchronous scan of \a rootPath.
    Passing an empty path leaves the indexer cleared.
*/
void LtxProjectIndexer::setRootPath(const QString &rootPath)
{
    clear();
    if (rootPath.isEmpty())
        return;

    m_rootPath = QDir::cleanPath(rootPath);
    m_scanWatcher->setFuture(QtConcurrent::run([path = m_rootPath]() {
        return scanDirectory(path);
    }));
}

/*!
    Returns the cleaned path of the currently indexed project root directory,
    or an empty string if no project is set.
*/
QString LtxProjectIndexer::rootPath() const
{
    return m_rootPath;
}

/*!
    Stops pending buffer reindexing, removes all file system watches, clears
    all indexed entries and lookups, and emits \l indexUpdated().
*/
void LtxProjectIndexer::clear()
{
    m_rootPath.clear();
    m_bufferTimer->stop();
    m_pendingBuffers.clear();

    if (!m_watcher->directories().isEmpty())
        m_watcher->removePaths(m_watcher->directories());
    if (!m_watcher->files().isEmpty())
        m_watcher->removePaths(m_watcher->files());

    m_labelsByFile.clear();
    m_bibsByFile.clear();
    m_labelLookup.clear();
    m_bibLookup.clear();

    emit indexUpdated();
}

/*!
    Queues an unsaved buffer \a content for \a filePath to be reindexed after a
    short debounce interval. Ignored if \a filePath is empty or is neither a
    recognized TeX file nor a BibTeX file.
*/
void LtxProjectIndexer::scheduleBufferReindex(const QString &filePath, const QString &content)
{
    const QString clean = QDir::cleanPath(filePath);
    if (clean.isEmpty() || (!isTexFile(clean) && !isBibFile(clean)))
        return;

    m_pendingBuffers.insert(clean, content);
    m_bufferTimer->start();
}

/*!
    Returns a list containing all indexed \l LtxLabelEntry items across the
    project.
*/
QList<LtxLabelEntry> LtxProjectIndexer::allLabels() const
{
    QList<LtxLabelEntry> result;
    for (auto it = m_labelsByFile.cbegin(); it != m_labelsByFile.cend(); ++it)
        result.append(it.value());
    return result;
}

/*!
    Returns a list containing all indexed \l LtxBibEntry items across the
    project.
*/
QList<LtxBibEntry> LtxProjectIndexer::allBibEntries() const
{
    QList<LtxBibEntry> result;
    for (auto it = m_bibsByFile.cbegin(); it != m_bibsByFile.cend(); ++it)
        result.append(it.value());
    return result;
}

/*!
    Returns \c true if a label with \a key is present in the index; otherwise
    returns \c false.
*/
bool LtxProjectIndexer::hasLabel(const QString &key) const
{
    return m_labelLookup.contains(key);
}

/*!
    Returns the first indexed \l LtxLabelEntry matching \a key, or a
    default-constructed entry if not found.
*/
LtxLabelEntry LtxProjectIndexer::findLabel(const QString &key) const
{
    return m_labelLookup.value(key);
}

/*!
    Returns \c true if a bibliography entry with \a key is present in the
    index; otherwise returns \c false.
*/
bool LtxProjectIndexer::hasBibEntry(const QString &key) const
{
    return m_bibLookup.contains(key);
}

/*!
    Returns the first indexed \l LtxBibEntry matching \a key, or a
    default-constructed entry if not found.
*/
LtxBibEntry LtxProjectIndexer::findBibEntry(const QString &key) const
{
    return m_bibLookup.value(key);
}

/*!
    Returns \c true if \a filePath has a \c .tex, \c .sty, \c .cls, or
    \c .ltx extension (case-insensitive); otherwise returns \c false.
*/
bool LtxProjectIndexer::isTexFile(const QString &filePath)
{
    const QString ext = QFileInfo(filePath).suffix().toLower();
    return ext == QLatin1String("tex")
        || ext == QLatin1String("sty")
        || ext == QLatin1String("cls")
        || ext == QLatin1String("ltx");
}

/*!
    Returns \c true if \a filePath has a \c .bib extension (case-insensitive);
    otherwise returns \c false.
*/
bool LtxProjectIndexer::isBibFile(const QString &filePath)
{
    return QFileInfo(filePath).suffix().toLower() == QLatin1String("bib");
}

bool LtxProjectIndexer::shouldSkipDirectory(const QString &dirName)
{
    if (dirName.isEmpty())
        return false;
    if (dirName.startsWith(QLatin1Char('.')))
        return true;
    return dirName == QLatin1String("build")
           || dirName == QLatin1String("out")
           || dirName.startsWith(QLatin1String("_minted-"));
}

QString LtxProjectIndexer::readTextFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = file.readAll();
    auto toUtf16 = QStringDecoder(QStringDecoder::Utf8);
    return toUtf16(raw);
}

LtxProjectIndexSnapshot LtxProjectIndexer::scanDirectory(const QString &rootPath)
{
    LtxProjectIndexSnapshot snap;
    QDir rootDir(rootPath);
    if (!rootDir.exists())
        return snap;

    QList<QString> dirQueue;
    dirQueue.append(rootPath);

    while (!dirQueue.isEmpty()) {
        const QString currentDir = dirQueue.takeFirst();
        snap.watchedDirs.append(currentDir);

        QDir dir(currentDir);
        const QFileInfoList entries = dir.entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);

        for (const QFileInfo &fi : entries) {
            const QString path = QDir::cleanPath(fi.absoluteFilePath());
            if (fi.isDir()) {
                if (!shouldSkipDirectory(fi.fileName()))
                    dirQueue.append(path);
                continue;
            }

            if (isTexFile(path)) {
                snap.watchedFiles.append(path);
                const QString content = readTextFile(path);
                const QList<LtxLabelEntry> labels = parseTexContent(path, content);
                if (!labels.isEmpty())
                    snap.labelsByFile.insert(path, labels);
            } else if (isBibFile(path)) {
                snap.watchedFiles.append(path);
                const QString content = readTextFile(path);
                const QList<LtxBibEntry> bibs = parseBibContent(path, content);
                if (!bibs.isEmpty())
                    snap.bibsByFile.insert(path, bibs);
            }
        }
    }

    return snap;
}

QList<LtxLabelEntry> LtxProjectIndexer::parseTexContent(const QString &filePath, const QString &content)
{
    QList<LtxLabelEntry> entries;
    const int n = content.size();
    int line = 0;
    int lineStart = 0;
    QString currentContext;

    int i = 0;
    while (i < n) {
        QChar ch = content.at(i);

        if (ch == QLatin1Char('\n')) {
            ++line;
            lineStart = i + 1;
            ++i;
            continue;
        }

        // unescaped '%' starts a comment until eol
        if (ch == QLatin1Char('%')) {
            while (i < n && content.at(i) != QLatin1Char('\n'))
                ++i;
            continue;
        }

        if (ch != QLatin1Char('\\')) {
            ++i;
            continue;
        }

        // \\command
        const int cmdStart = i;
        ++i;
        if (i >= n)
            break;

        if (!isCommandLetter(content.at(i))) {
            // escapes like \%, \\, \{, \}
            ++i;
            continue;
        }

        const int nameStart = i;
        while (i < n && isCommandLetter(content.at(i)))
            ++i;
        const QString cmdName = content.mid(nameStart, i - nameStart);

        // '*' for sectioning commands or theorems - remember amsthm?
        if (i < n && content.at(i) == QLatin1Char('*'))
            ++i;

        // track sectioning/ caption context for a good purpose
        const bool isSectionCmd = (cmdName == QLatin1String("part")
            || cmdName == QLatin1String("chapter")
            || cmdName == QLatin1String("section")
            || cmdName == QLatin1String("subsection")
            || cmdName == QLatin1String("subsubsection")
            || cmdName == QLatin1String("caption"));

        if (cmdName == QLatin1String("label") || isSectionCmd) {
            int p = skipWhitespaceAndComments(content, i);

            // skip optional [] args
            if (p < n && content.at(p) == QLatin1Char('[')) {
                int depth = 1;
                ++p;

                while (p < n && depth > 0) {
                    QChar c = content.at(p);
                    if (c == QLatin1Char('\\')) {
                        p += 2;
                        continue;
                    }

                    if (c == QLatin1Char('['))
                        ++depth;
                    else if (c == QLatin1Char(']'))
                        --depth;
                    ++p;
                }

                p = skipWhitespaceAndComments(content, p);
            }

            QString arg;
            int nextIdx = p;
            if (p < n && extractBracedArg(content, p, arg, nextIdx)) {
                if (cmdName == QLatin1String("label")) {
                    const QString key = arg.trimmed();
                    if (!key.isEmpty()) {
                        LtxLabelEntry entry;
                        entry.key = key;
                        entry.filePath = filePath;
                        entry.line = line;
                        entry.column = cmdStart - lineStart;

                        if (!currentContext.isEmpty()) {
                            entry.context = currentContext;
                        } else {
                            int lineEnd = content.indexOf(QLatin1Char('\n'), lineStart);
                            if (lineEnd < 0)
                                lineEnd = n;
                            entry.context = collapseWhitespace(content.mid(lineStart, lineEnd - lineStart));
                        }

                        entries.append(entry);
                    }

                    for (int k = cmdStart + 1; k < nextIdx; ++k) {
                        if (content.at(k) == QLatin1Char('\n')) {
                            ++line;
                            lineStart = k + 1;
                        }
                    }

                    i = nextIdx;
                    continue;
                } else if (isSectionCmd) {
                    const QString cleanTitle = collapseWhitespace(arg);
                    if (!cleanTitle.isEmpty())
                        currentContext = QStringLiteral("\\%1{%2}").arg(cmdName, cleanTitle);
                }
            }
        }
    }

    return entries;
}

QList<LtxBibEntry> LtxProjectIndexer::parseBibContent(const QString &filePath, const QString &content)
{
    QList<LtxBibEntry> entries;
    const int n = content.size();

    // line starts for fast offset -> (line, col) conversion
    QList<int> lineStarts;
    lineStarts.append(0);
    for (int i = 0; i < n; ++i) {
        if (content.at(i) == QLatin1Char('\n'))
            lineStarts.append(i + 1);
    }

    auto offsetToLineCol = [&lineStarts](int offset, int &outLine, int &outCol) {
        auto it = std::upper_bound(lineStarts.cbegin(), lineStarts.cend(), offset);
        int idx = static_cast<int>(it - lineStarts.cbegin()) - 1;
        if (idx < 0)
            idx = 0;
        outLine = idx;
        outCol = offset - lineStarts.at(idx);
    };

    int i = 0;
    while (i < n) {
        if (content.at(i) != QLatin1Char('@')) {
            ++i;
            continue;
        }

        const int atOffset = i;
        ++i;

        // entry type
        const int typeStart = i;
        while (i < n && (isAsciiLetter(content.at(i)) || content.at(i).isDigit() || content.at(i) == QLatin1Char('_')))
            ++i;
        const QString entryType = content.mid(typeStart, i - typeStart).toLower();
        if (entryType.isEmpty())
            continue;

        while (i < n && content.at(i).isSpace())
            ++i;
        if (i >= n)
            break;

        const QChar openDelim = content.at(i);
        if (openDelim != QLatin1Char('{') && openDelim != QLatin1Char('(')) {
            // unbraced @comment or malformed line
            continue;
        }

        const QChar closeDelim = (openDelim == QLatin1Char('{')) ? QLatin1Char('}') : QLatin1Char(')');
        ++i;

        // matching closing delimiter for the whole entry
        int entryBodyStart = i;
        int depth = 1;
        bool inQuotes = false;
        while (i < n && depth > 0) {
            QChar ch = content.at(i);
            if (ch == QLatin1Char('\\')) {
                i += 2;
                continue;
            }

            if (ch == QLatin1Char('"') && depth == 1) {
                inQuotes = !inQuotes;
            } else if (!inQuotes) {
                if (ch == openDelim)
                    ++depth;
                else if (ch == closeDelim)
                    --depth;
            }

            ++i;
        }

        if (depth != 0)
            break;

        const int entryBodyEnd = i - 1;

        if (entryType == QLatin1String("comment")
            || entryType == QLatin1String("preamble")
            || entryType == QLatin1String("string")) {
            continue;
        }

        // extract citation key
        int p = entryBodyStart;
        while (p < entryBodyEnd && content.at(p).isSpace())
            ++p;

        const int keyStart = p;
        while (p < entryBodyEnd && content.at(p) != QLatin1Char(',') && !content.at(p).isSpace())
            ++p;
        const QString key = content.mid(keyStart, p - keyStart).trimmed();
        if (key.isEmpty())
            continue;

        while (p < entryBodyEnd && content.at(p) != QLatin1Char(','))
            ++p;
        if (p < entryBodyEnd && content.at(p) == QLatin1Char(','))
            ++p;

        LtxBibEntry entry;
        entry.key = key;
        entry.entryType = entryType;
        entry.filePath = filePath;
        offsetToLineCol(atOffset, entry.line, entry.column);

        QString editor;
        QString dateStr;
        QString journal;
        QString journalTitle;
        QString booktitle;
        QString publisher;

        // parse field = value pairs
        while (p < entryBodyEnd) {
            while (p < entryBodyEnd && (content.at(p).isSpace() || content.at(p) == QLatin1Char(',')))
                ++p;
            if (p >= entryBodyEnd)
                break;

            const int fieldStart = p;
            while (p < entryBodyEnd && content.at(p) != QLatin1Char('=') && !content.at(p).isSpace())
                ++p;
            const QString fieldName = content.mid(fieldStart, p - fieldStart).toLower();

            while (p < entryBodyEnd && content.at(p).isSpace())
                ++p;
            if (p >= entryBodyEnd || content.at(p) != QLatin1Char('=')) {
                // omit malformed token to next comma
                while (p < entryBodyEnd && content.at(p) != QLatin1Char(','))
                    ++p;
                continue;
            }

            ++p; // skip '='

            QString value;
            bool moreConcat = true;
            while (moreConcat && p < entryBodyEnd) {
                while (p < entryBodyEnd && content.at(p).isSpace())
                    ++p;
                if (p >= entryBodyEnd)
                    break;

                QString part;
                QChar vch = content.at(p);
                if (vch == QLatin1Char('{')) {
                    int nextP = p;
                    if (extractBracedArg(content, p, part, nextP)) {
                        p = nextP;
                    } else {
                        p = entryBodyEnd;
                    }
                } else if (vch == QLatin1Char('"')) {
                    ++p;
                    const int qStart = p;
                    int braceDepth = 0;
                    while (p < entryBodyEnd) {
                        QChar c = content.at(p);
                        if (c == QLatin1Char('\\')) {
                            p += 2;
                            continue;
                        }

                        if (c == QLatin1Char('{'))
                            ++braceDepth;
                        else if (c == QLatin1Char('}') && braceDepth > 0)
                            --braceDepth;
                        else if (c == QLatin1Char('"') && braceDepth == 0)
                            break;
                        ++p;
                    }

                    part = content.mid(qStart, p - qStart);
                    if (p < entryBodyEnd && content.at(p) == QLatin1Char('"'))
                        ++p;
                } else {
                    const int bareStart = p;
                    while (p < entryBodyEnd && content.at(p) != QLatin1Char(',') && content.at(p) != QLatin1Char('#')
                           && !content.at(p).isSpace()) {
                        ++p;
                    }

                    part = content.mid(bareStart, p - bareStart);
                }

                value.append(part);

                while (p < entryBodyEnd && content.at(p).isSpace())
                    ++p;
                if (p < entryBodyEnd && content.at(p) == QLatin1Char('#')) {
                    ++p;
                    moreConcat = true;
                } else {
                    moreConcat = false;
                }
            }

            // strip inner BibTeX protection braces
            QString cleaned;
            cleaned.reserve(value.size());
            for (QChar c : value) {
                if (c != QLatin1Char('{') && c != QLatin1Char('}'))
                    cleaned.append(c);
            }

            cleaned = collapseWhitespace(cleaned);

            if (fieldName == QLatin1String("title"))
                entry.title = cleaned;
            else if (fieldName == QLatin1String("author"))
                entry.author = cleaned;
            else if (fieldName == QLatin1String("editor"))
                editor = cleaned;
            else if (fieldName == QLatin1String("year"))
                entry.year = cleaned;
            else if (fieldName == QLatin1String("date"))
                dateStr = cleaned;
            else if (fieldName == QLatin1String("journal"))
                journal = cleaned;
            else if (fieldName == QLatin1String("journaltitle"))
                journalTitle = cleaned;
            else if (fieldName == QLatin1String("booktitle"))
                booktitle = cleaned;
            else if (fieldName == QLatin1String("publisher"))
                publisher = cleaned;
        }

        if (entry.author.isEmpty())
            entry.author = editor;
        if (entry.year.isEmpty() && !dateStr.isEmpty())
            entry.year = extractYearFromDate(dateStr);

        if (!journal.isEmpty())
            entry.venue = journal;
        else if (!journalTitle.isEmpty())
            entry.venue = journalTitle;
        else if (!booktitle.isEmpty())
            entry.venue = booktitle;
        else
            entry.venue = publisher;

        entries.append(entry);
    }

    return entries;
}

void LtxProjectIndexer::onScanFinished()
{
    if (m_rootPath.isEmpty())
        return;

    const LtxProjectIndexSnapshot snap = m_scanWatcher->result();
    m_labelsByFile = snap.labelsByFile;
    m_bibsByFile = snap.bibsByFile;

    if (!snap.watchedDirs.isEmpty())
        m_watcher->addPaths(snap.watchedDirs);
    if (!snap.watchedFiles.isEmpty())
        m_watcher->addPaths(snap.watchedFiles);

    rebuildLookups();
    emit indexUpdated();
}

void LtxProjectIndexer::onDirectoryChanged(const QString &dirPath)
{
    const QString cleanDir = QDir::cleanPath(dirPath);
    if (!QFileInfo::exists(cleanDir)) {
        // ditch idx files that were under this deleted directory
        const QString prefix = cleanDir + QLatin1Char('/');
        QStringList toRemove;
        for (auto it = m_labelsByFile.cbegin(); it != m_labelsByFile.cend(); ++it) {
            if (it.key().startsWith(prefix))
                toRemove.append(it.key());
        }

        for (auto it = m_bibsByFile.cbegin(); it != m_bibsByFile.cend(); ++it) {
            if (it.key().startsWith(prefix))
                toRemove.append(it.key());
        }

        for (const QString &p : toRemove)
            removeFileFromIndex(p);
        rebuildLookups();
        emit indexUpdated();
        return;
    }

    watchDirectoryRecursive(cleanDir);

    // look for newly added .tex/.bib files in this directory
    QDir dir(cleanDir);
    const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    bool changed = false;
    for (const QFileInfo &fi : files) {
        const QString path = QDir::cleanPath(fi.absoluteFilePath());
        if ((isTexFile(path) || isBibFile(path)) && !m_watcher->files().contains(path)) {
            m_watcher->addPath(path);
            reindexSingleFileFromDisk(path);
            changed = true;
        }
    }

    if (changed) {
        rebuildLookups();
        emit indexUpdated();
    }
}

void LtxProjectIndexer::onFileChanged(const QString &filePath)
{
    const QString clean = QDir::cleanPath(filePath);
    if (!QFileInfo::exists(clean)) {
        removeFileFromIndex(clean);
        rebuildLookups();
        emit indexUpdated();
        return;
    }

    // append watch in case of atomic save (write temp + rename)
    if (!m_watcher->files().contains(clean))
        m_watcher->addPath(clean);

    // avoid overwriting newer unsaved buffer edits if one is pending
    if (m_pendingBuffers.contains(clean))
        return;

    reindexSingleFileFromDisk(clean);
    rebuildLookups();
    emit indexUpdated();
}

void LtxProjectIndexer::onBufferTimerTimeout()
{
    if (m_pendingBuffers.isEmpty())
        return;

    const QHash<QString, QString> buffers = m_pendingBuffers;
    m_pendingBuffers.clear();

    for (auto it = buffers.cbegin(); it != buffers.cend(); ++it) {
        const QString &path = it.key();
        const QString &text = it.value();

        if (isTexFile(path)) {
            const QList<LtxLabelEntry> labels = parseTexContent(path, text);
            if (labels.isEmpty())
                m_labelsByFile.remove(path);
            else
                m_labelsByFile.insert(path, labels);
        } else if (isBibFile(path)) {
            const QList<LtxBibEntry> bibs = parseBibContent(path, text);
            if (bibs.isEmpty())
                m_bibsByFile.remove(path);
            else
                m_bibsByFile.insert(path, bibs);
        }
    }

    rebuildLookups();
    emit indexUpdated();
}

void LtxProjectIndexer::reindexSingleFileFromDisk(const QString &filePath)
{
    if (isTexFile(filePath)) {
        const QList<LtxLabelEntry> labels = parseTexContent(filePath, readTextFile(filePath));
        if (labels.isEmpty())
            m_labelsByFile.remove(filePath);
        else
            m_labelsByFile.insert(filePath, labels);
    } else if (isBibFile(filePath)) {
        const QList<LtxBibEntry> bibs = parseBibContent(filePath, readTextFile(filePath));
        if (bibs.isEmpty())
            m_bibsByFile.remove(filePath);
        else
            m_bibsByFile.insert(filePath, bibs);
    }
}

void LtxProjectIndexer::removeFileFromIndex(const QString &filePath)
{
    m_labelsByFile.remove(filePath);
    m_bibsByFile.remove(filePath);
}

void LtxProjectIndexer::rebuildLookups()
{
    m_labelLookup.clear();
    for (auto it = m_labelsByFile.cbegin(); it != m_labelsByFile.cend(); ++it) {
        for (const LtxLabelEntry &entry : it.value()) {
            if (!m_labelLookup.contains(entry.key))
                m_labelLookup.insert(entry.key, entry);
        }
    }

    m_bibLookup.clear();
    for (auto it = m_bibsByFile.cbegin(); it != m_bibsByFile.cend(); ++it) {
        for (const LtxBibEntry &entry : it.value()) {
            if (!m_bibLookup.contains(entry.key))
                m_bibLookup.insert(entry.key, entry);
        }
    }
}

void LtxProjectIndexer::watchDirectoryRecursive(const QString &dirPath)
{
    if (shouldSkipDirectory(QFileInfo(dirPath).fileName()))
        return;

    if (!m_watcher->directories().contains(dirPath))
        m_watcher->addPath(dirPath);

    QDir dir(dirPath);
    const QFileInfoList subdirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo &fi : subdirs)
        watchDirectoryRecursive(QDir::cleanPath(fi.absoluteFilePath()));
}

LTX_END_NAMESPACE
