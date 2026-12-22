#ifndef LTXHISTORYDIALOG_H
#define LTXHISTORYDIALOG_H

#include <functional>

#include <QDialog>
#include <QHash>
#include <QList>

#include <editor/LtxColorScheme>
#include <git/LtxGitManager>

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;
class QStackedWidget;
class QTabWidget;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;

LTX_NAMESPACE

class LtxDiffView;

class LtxHistoryDialog : public QDialog
{
    Q_OBJECT

public:
    using LiveBufferProvider = std::function<bool(const QString &absPath, QByteArray &outUtf8)>;

    explicit LtxHistoryDialog(LtxGitManager *git, const QString &projectDir,
        const QString &activeFileAbsPath = QString(), QWidget *parent = nullptr);

    void setProjectContext(const QString &projectDir, const QString &activeFileAbsPath);
    void setLiveBufferProvider(LiveBufferProvider provider);
    void applyColorScheme(const LtxColorScheme &scheme);
    void refreshAll();

signals:
    void openFileRequested(const QString &absFilePath, int line0, int col0);
    void saveDirtyBuffersRequested();

private slots:
    //******* Repo & global bar

    void onRepositoryChanged(const LtxGitRepoInfo &info);
    void onInitRepoClicked();
    void onCloneRepoClicked();
    void onCreateSnapshotClicked();

    //******* History tab

    void onReloadHistory();
    void onLoadMoreHistory();
    void onHistoryLoaded(const QList<LtxGitCommit> &commits, int offset, bool hasMore);
    void onCommitSelected();
    void onCommitFilesLoaded(const QString &commitOid, const QList<LtxGitDiffFileEntry> &files);
    void onHistoryFileSelected();
    void onHistoryContextMenu(const QPoint &pos);
    void onRestoreSelectedFile();
    void onRestoreEntireSnapshot();

    //******* Working changes tab

    void onStatusUpdated(const LtxGitStatusSummary &summary);
    void onWorkingFileSelected();
    void onStageSelected();
    void onUnstageSelected();
    void onRestoreWorktreeSelected();
    void onRemoveSelected();
    void onMoveSelected();
    void onResolveConflict(LtxGitManager::ConflictChoice choice);
    void onCommitClicked(bool stageAllFirst);

    //******* Branches & tags tab

    void onRefsLoaded(const QList<LtxGitBranchInfo> &branches, const QList<LtxGitTagInfo> &tags);
    void onCreateBranch();
    void onSwitchBranch(bool force);
    void onRenameBranch();
    void onDeleteBranch();
    void onMergeBranch();
    void onRebaseBranch();
    void onCreateTag();
    void onDeleteTag();

    //******* Grep, Bisect & Settings tab

    void onRunGrep();
    void onGrepFinished(const QList<LtxGitGrepHit> &hits);
    void onGrepItemActivated(QTreeWidgetItem *item, int column);
    void onStartBisect();
    void onBisectUpdated(const LtxGitBisectState &state);
    void onGitignoreLoaded(bool exists, bool ignoresAux, bool ignoresPdf, const QStringList &lines);
    void onSaveIdentity();

private:
    void setupUi();
    QWidget *buildNoRepoPage();
    QWidget *buildHistoryTab();
    QWidget *buildChangesTab();
    QWidget *buildBranchesTab();
    QWidget *buildToolsTab();
    void connectSignals();

    QString selectedCommitOid() const;
    LtxGitCommit selectedCommit() const;
    QString selectedHistoryRelPath() const;
    QStringList selectedChangeRelPaths() const;
    QString selectedBranchName() const;
    QString selectedTagName() const;
    void requestHistoryDiff();
    void requestWorkingDiff(const QString &relPath);
    bool offerSafetySnapshotBeforeRestore();

private:
    LtxGitManager *m_git = nullptr;
    QString m_projectDir;
    QString m_activeFileAbsPath;
    LiveBufferProvider m_liveBufferProvider;

    LtxGitRepoInfo m_repoInfo;
    LtxGitStatusSummary m_status;
    QList<LtxGitCommit> m_commits;
    QList<LtxGitDiffFileEntry> m_commitFiles;
    int m_historyOffset = 0;

    //******* Root UI

    QStackedWidget *m_rootStack = nullptr;
    QLabel *m_repoHeaderLabel = nullptr;
    QLabel *m_repoStateBadge = nullptr;
    QPushButton *m_btnSnapshot = nullptr;
    QPushButton *m_btnRefresh = nullptr;
    QFrame *m_stateBanner = nullptr;
    QLabel *m_stateBannerLabel = nullptr;
    QPushButton *m_btnAbortMerge = nullptr;
    QPushButton *m_btnContinueRebase = nullptr;
    QPushButton *m_btnAbortRebase = nullptr;
    QPushButton *m_btnBisectGoodTop = nullptr;
    QPushButton *m_btnBisectBadTop = nullptr;
    QPushButton *m_btnBisectResetTop = nullptr;
    QTabWidget *m_tabs = nullptr;
    QLabel *m_footerStatus = nullptr;

    //******* No-repo page

    QCheckBox *m_chkInitAuxIgnore = nullptr;
    QCheckBox *m_chkInitPdfIgnore = nullptr;
    QLineEdit *m_initBranchEdit = nullptr;

    //******* History tab

    QComboBox *m_refFilterCombo = nullptr;
    QLineEdit *m_historySearchEdit = nullptr;
    QCheckBox *m_chkCurrentFileOnly = nullptr;
    QTableWidget *m_commitTable = nullptr;
    QPushButton *m_btnLoadMore = nullptr;
    QTableWidget *m_commitFilesTable = nullptr;
    QRadioButton *m_rbCompareParent = nullptr;
    QRadioButton *m_rbCompareWorkdir = nullptr;
    QRadioButton *m_rbCompareBuffer = nullptr;
    QPushButton *m_btnRestoreFile = nullptr;
    QPushButton *m_btnRestoreSnapshot = nullptr;
    LtxDiffView *m_historyDiffView = nullptr;
    bool m_diffsTargetChangesTab = false;

    //******* Working changes tab

    QCheckBox *m_chkShowIgnored = nullptr;
    QTableWidget *m_changesTable = nullptr;
    QFrame *m_conflictBar = nullptr;
    QPlainTextEdit *m_commitMsgEdit = nullptr;
    QLineEdit *m_commitTagEdit = nullptr;
    LtxDiffView *m_changesDiffView = nullptr;

    //******* Branches & tags tab

    QTableWidget *m_branchTable = nullptr;
    QTableWidget *m_tagTable = nullptr;

    //******* Grep, Bisect & Setup tab

    QLineEdit *m_grepEdit = nullptr;
    QCheckBox *m_chkGrepCase = nullptr;
    QCheckBox *m_chkGrepRegex = nullptr;
    QTreeWidget *m_grepTree = nullptr;
    QLineEdit *m_bisectGoodEdit = nullptr;
    QLineEdit *m_bisectBadEdit = nullptr;
    QLabel *m_bisectStatusLabel = nullptr;
    QPushButton *m_btnBisectGood = nullptr;
    QPushButton *m_btnBisectBad = nullptr;
    QPushButton *m_btnBisectReset = nullptr;

    //******* misc

    QCheckBox *m_chkIgnoreAux = nullptr;
    QCheckBox *m_chkIgnorePdf = nullptr;
    QListWidget *m_gitignoreList = nullptr;
    QLineEdit *m_customIgnoreEdit = nullptr;
    QLineEdit *m_authorNameEdit = nullptr;
    QLineEdit *m_authorEmailEdit = nullptr;
};

LTX_END_NAMESPACE

#endif // LTXHISTORYDIALOG_H
