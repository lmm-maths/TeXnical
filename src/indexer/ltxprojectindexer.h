#ifndef LTXPROJECTINDEXER_H
#define LTXPROJECTINDEXER_H

#include <QFutureWatcher>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

#include <LtxGlobals>

class QFileSystemWatcher;
class QTimer;

LTX_NAMESPACE

struct LtxLabelEntry
{
    QString key;
    QString filePath;
    //! starting at 0
    int line = 0;
    //! starting at 0 with utf16 char offset in line
    int column = 0;
    //! nearest selection or caption or trimmed line
    QString context;
};

struct LtxBibEntry
{
    QString key;
    //! like article, book etc.
    QString entryType;
    QString title;
    QString author;
    QString year;
    //! like journal, journaltitle, booktitle or publisher etc.
    QString venue;
    QString filePath;
    //! starting at 0
    int line = 0;
    //! starting at 0
    int column = 0;
};

struct LtxProjectIndexSnapshot
{
    QHash<QString, QList<LtxLabelEntry>> labelsByFile;
    QHash<QString, QList<LtxBibEntry>> bibsByFile;
    QStringList watchedDirs;
    QStringList watchedFiles;
};

class LtxProjectIndexer : public QObject
{
    Q_OBJECT

public:
    explicit LtxProjectIndexer(QObject *parent = nullptr);
    ~LtxProjectIndexer() override;

    QString resolveProjectFile(const QString &rawName,
        const QString &currentFilePath,
        const QStringList &defaultExtensions) const;

    void setRootPath(const QString &rootPath);
    QString rootPath() const;
    void clear();

    void scheduleBufferReindex(const QString &filePath, const QString &content);

    QList<LtxLabelEntry> allLabels() const;
    QList<LtxBibEntry> allBibEntries() const;

    bool hasLabel(const QString &key) const;
    LtxLabelEntry findLabel(const QString &key) const;

    bool hasBibEntry(const QString &key) const;
    LtxBibEntry findBibEntry(const QString &key) const;

    static bool isTexFile(const QString &filePath);
    static bool isBibFile(const QString &filePath);

signals:
    void indexUpdated();

private slots:
    void onScanFinished();
    void onDirectoryChanged(const QString &dirPath);
    void onFileChanged(const QString &filePath);
    void onBufferTimerTimeout();

private:
    static LtxProjectIndexSnapshot scanDirectory(const QString &rootPath);
    static QList<LtxLabelEntry> parseTexContent(const QString &filePath, const QString &content);
    static QList<LtxBibEntry> parseBibContent(const QString &filePath, const QString &content);
    static QString readTextFile(const QString &filePath);
    static bool shouldSkipDirectory(const QString &dirName);

    void reindexSingleFileFromDisk(const QString &filePath);
    void removeFileFromIndex(const QString &filePath);
    void rebuildLookups();
    void watchDirectoryRecursive(const QString &dirPath);

    QString m_rootPath;
    QFileSystemWatcher *m_watcher = nullptr;
    QFutureWatcher<LtxProjectIndexSnapshot> *m_scanWatcher = nullptr;
    QTimer *m_bufferTimer = nullptr;

    QHash<QString, QList<LtxLabelEntry>> m_labelsByFile;
    QHash<QString, QList<LtxBibEntry>> m_bibsByFile;
    QHash<QString, LtxLabelEntry> m_labelLookup;
    QHash<QString, LtxBibEntry> m_bibLookup;

    QHash<QString, QString> m_pendingBuffers;
};

LTX_END_NAMESPACE

#endif // LTXPROJECTINDEXER_H
