#ifndef LTXGITMANAGER_H
#define LTXGITMANAGER_H

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>

#include <atomic>

#include <LtxGlobals>

LTX_NAMESPACE

struct LtxGitRepoInfo
{
    bool valid = false;
    //! abs path to working tree root
    QString workDir;
    //! abs path to .git
    QString gitDir;
    //! empty if detached/ unborn
    QString currentBranch;
    //! empty if unborn
    QString headOid;
    bool isUnborn = false;
    bool isDetached = false;
    //! Merge, Release etc.
    QString stateLabel;
    //! active-file, project-root, parent, child, none
    QString discoverySource;
};

struct LtxGitFileStatus
{
    QString relPath;
    //! populated for renames
    QString oldRelPath;
    //! added, modified etc.
    QString indexState;
    //! modified, deleted, untracked, etc.
    QString worktreeState;
    bool staged = false;
    bool unstaged = false;
    bool conflicted = false;
    bool ignored = false;
};

struct LtxGitStatusSummary
{
    LtxGitRepoInfo repo;
    QList<LtxGitFileStatus> files;
    int stagedCount = 0;
    int unstagedCount = 0;
    int untrackedCount = 0;
    int conflictCount = 0;
};

struct LtxGitCommit
{
    QString oid;
    QString shortOid;
    QString summary;
    QString message;
    QString authorName;
    QString authorEmail;
    QDateTime timestamp;
    QStringList parentOids;
    //! branch & tag badges at this commit
    QStringList decorations;
    bool isSnapshot = false;
};

struct LtxGitDiffFileEntry
{
    QString relPath;
    QString oldRelPath;
    //! added, modified, deleted etc.
    QString status;
    bool isBinary = false;
    int additions = 0;
    int deletions = 0;
};

struct LtxGitDiffLine
{
    //! space, plus, minus
    char origin = ' ';
    //! Codeforces convention
    int oldLine = -1;
    //! Codeforces convention
    int newLine = -1;
    QString text;
};

struct LtxGitDiffHunk
{
    int oldStart = 0;
    int oldLines = 0;
    int newStart = 0;
    int newLines = 0;
    QString header;
    QList<LtxGitDiffLine> lines;
};

struct LtxGitDiffResult
{
    QString relPath;
    QString leftLabel;
    QString rightLabel;
    QByteArray leftBytes;
    QByteArray rightBytes;
    bool isBinary = false;
    QList<LtxGitDiffHunk> hunks;
    int totalAdditions = 0;
    int totalDeletions = 0;
};

struct LtxGitBranchInfo
{
    QString name;
    QString targetOid;
    bool isCurrent = false;
};

struct LtxGitTagInfo
{
    QString name;
    QString targetOid;
    QString message;
    bool isSnapshotTag = false;
};

struct LtxGitGrepHit
{
    QString relPath;
    int line0 = 0;
    int col0 = 0;
    int length = 0;
    QString preview;
};

struct LtxGitBisectState
{
    bool active = false;
    QString originalBranch;
    QString originalHeadOid;
    QString goodOid;
    QString badOid;
    QString currentTestOid;
    //! oldest -> newest range
    QStringList remainingOids;
    int estimatedSteps = 0;
    bool finished = false;
    QString culpritOid;
};

class LtxGitManager : public QObject
{
    Q_OBJECT

public:
    enum class DiffSide
    {
        Empty,
        CommitOid,
        Index,
        Workdir,
        LiveBuffer
    };

    enum class ResetMode
    {
        Soft,
        Mixed,
        Hard
    };

    enum class ConflictChoice
    {
        Ours,
        Theirs,
        MarkResolved
    };

    explicit LtxGitManager(QObject *parent = nullptr);
    ~LtxGitManager() override;

    QString repositoryWorkDir() const;
    QString repositoryGitDir() const;
    bool hasRepository() const;

    static QString defaultLatexAuxIgnoreHeader();
    static QStringList standardLatexAuxPatterns();

public slots:
    //******* Working area creation & discovery (never auto-initializes)

    void discoverRepository(const QString &projectDir, const QString &activeFileDir = QString());
    void initRepository(const QString &dirPath,
        const QString &initialBranch = QStringLiteral("main"),
        bool createLatexGitignore = false,
        bool ignorePdf = false);
    void cloneLocalRepository(const QString &localSourceDir, const QString &destDir);

    //******* .gitignore management (pure GUI, respects user choice on *.pdf & aux)

    void loadGitignoreState();
    void applyGitignorePreset(bool ignoreAux, bool ignorePdf);
    void addGitignorePatterns(const QStringList &patterns);
    void removeGitignorePatterns(const QStringList &patterns);

    //******* Working tree & index (status, add, restore, rm, mv)

    void refreshStatus(bool includeIgnored = false);
    void stageFiles(const QStringList &relPaths);
    void stageAll();
    void unstageFiles(const QStringList &relPaths);
    void restoreFiles(const QStringList &relPaths, const QString &fromCommitOid = QString());
    void removeFiles(const QStringList &relPaths, bool cachedOnly = false);
    void moveFile(const QString &oldRelPath, const QString &newRelPath);
    void resolveConflict(const QString &relPath, ConflictChoice choice);

    //******* Commits & snapshots

    void createCommit(const QString &message,
        bool stageAllFirst = false,
        const QString &tagName = QString(),
        bool allowEmpty = false);
    void createLabeledSnapshot(const QString &label);
    void createAutoSnapshot(const QString &reason = QStringLiteral("Compile"));

    //******* History, diff, show, grep (log, show, diff, grep)

    void loadHistory(int offset = 0,
        int limit = 100,
        const QString &refOrOid = QString(),
        const QString &filterRelPath = QString(),
        const QString &searchText = QString());
    void loadCommitFiles(const QString &commitOid);
    void loadFileBlob(const QString &commitOid, const QString &relPath);
    void computeDiff(DiffSide leftSide,
        const QString &leftCommitOid,
        DiffSide rightSide,
        const QString &rightCommitOid,
        const QString &relPath,
        const QByteArray &liveBuffer = QByteArray());
    void grepRepository(const QString &pattern,
        const QString &commitOid = QString(),
        bool caseSensitive = false,
        bool useRegex = false);

    //******* Branches, tags, switch, merge, rebase, reset

    void loadRefs();
    void createBranch(const QString &branchName,
        const QString &startCommitOid = QString(),
        bool switchToIt = false);
    void deleteBranch(const QString &branchName);
    void renameBranch(const QString &oldName, const QString &newName);
    void switchBranch(const QString &branchName, bool force = false);

    void createTag(const QString &tagName,
        const QString &targetCommitOid = QString(),
        const QString &annotationMessage = QString());
    void deleteTag(const QString &tagName);

    void mergeBranch(const QString &branchName);
    void abortMerge();
    void resetToCommit(const QString &commitOid, ResetMode mode);

    void rebaseOnto(const QString &upstreamBranch);
    void continueRebase();
    void abortRebase();

    //******* GUI binary search (bisect) over local commit history

    void startBisect(const QString &goodCommitOid, const QString &badCommitOid);
    void markBisect(bool isGood);
    void resetBisect();

signals:
    void repositoryChanged(const LtxGitRepoInfo &info);
    void statusUpdated(const LtxGitStatusSummary &summary);
    void gitignoreLoaded(bool exists, bool ignoresAux, bool ignoresPdf, const QStringList &lines);

    void historyLoaded(const QList<LtxGitCommit> &commits, int offset, bool hasMore);
    void commitFilesLoaded(const QString &commitOid, const QList<LtxGitDiffFileEntry> &files);
    void fileBlobLoaded(const QString &commitOid, const QString &relPath, const QByteArray &content, bool isBinary);
    void diffReady(const LtxGitDiffResult &diff);
    void grepFinished(const QList<LtxGitGrepHit> &hits);

    void refsLoaded(const QList<LtxGitBranchInfo> &branches, const QList<LtxGitTagInfo> &tags);
    void commitCreated(const QString &oid, const QString &message, bool isAutoSnapshot);
    void workingTreeFilesModified(const QStringList &absFilePaths);
    void mergeConflictsDetected(const QStringList &conflictedRelPaths);
    void bisectUpdated(const LtxGitBisectState &state);

    void operationInfo(const QString &message);
    void operationFailed(const QString &errorMessage);

private:
    QString currentWorkDirSafe() const;
    void setRepositoryPaths(const QString &workDir, const QString &gitDir);

    QThreadPool m_pool;
    std::atomic_bool m_cancelRequested{false};

    QString m_workDir;
    QString m_gitDir;
    LtxGitBisectState m_bisectState;
};

LTX_END_NAMESPACE

Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitRepoInfo)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitFileStatus)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitStatusSummary)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitCommit)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitDiffFileEntry)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitDiffResult)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitBranchInfo)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitTagInfo)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitGrepHit)
Q_DECLARE_METATYPE(LTX_NAMESPACE_NAME::LtxGitBisectState)

#endif // LTXGITMANAGER_H
