#include <QAbstractItemView>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <dialogs/LtxHistoryDialog>
#include <widgets/LtxDiffView>

LTX_NAMESPACE

/*!
    \class LtxHistoryDialog
    \inmodule TeXnical
    \brief The LtxHistoryDialog class provides a local Git history, staging,
    branching, search, and bisect interface.

    LtxHistoryDialog wraps \l LtxGitManager across four tabs: history and
    diffs, working tree changes and commits, branches and tags, and repository
    tools (\c git \c grep, \c git \c bisect, \c .gitignore presets, and local
    author identity). When no repository is active, it presents an explicit
    initialization and local-clone page.

    \sa LtxGitManager, LtxDiffView
*/

/*!
    \typedef LtxHistoryDialog::LiveBufferProvider

    Callback signature used to retrieve the unsaved UTF-8 contents of an open
    editor buffer for \c absPath into \c outUtf8. Returns \c true if a live
    buffer is available; otherwise returns \c false.
*/

/*!
    \fn void LtxHistoryDialog::openFileRequested(const QString &absFilePath, int line0, int col0)

    This signal is emitted when the user activates a \c grep match.
    \a absFilePath identifies the file on disk, and \a line0 and \a col0 give
    the zero-based target line and column.
*/

/*!
    \fn void LtxHistoryDialog::saveDirtyBuffersRequested()

    This signal is emitted before creating a commit or snapshot so the host
    window can flush unsaved editor buffers to disk.
*/

/*!
    Constructs a Git history dialog backed by \a git for the project at
    \a projectDir and optional active file \a activeFileAbsPath, with the given
    \a parent.

    If \a git already has an open repository, the dialog switches to the active
    workspace page and refreshes its views.
*/
LtxHistoryDialog::LtxHistoryDialog(LtxGitManager *git, const QString &projectDir, const QString &activeFileAbsPath,
    QWidget *parent)
    : QDialog(parent),
      m_git(git),
      m_projectDir(projectDir),
      m_activeFileAbsPath(activeFileAbsPath)
{
    setWindowTitle(tr("Git"));
    resize(1080, 720);

    setupUi();
    connectSignals();

    if (m_git && m_git->hasRepository()) {
        LtxGitRepoInfo info;
        info.valid = true;
        info.workDir = m_git->repositoryWorkDir();
        info.gitDir = m_git->repositoryGitDir();
        m_rootStack->setCurrentIndex(1);
        onRepositoryChanged(info);
        refreshAll();
    } else {
        m_rootStack->setCurrentIndex(0);
    }
}

/*!
    Updates the active \a projectDir and \a activeFileAbsPath context and
    refreshes the dialog if a repository is open.
*/
void LtxHistoryDialog::setProjectContext(const QString &projectDir, const QString &activeFileAbsPath)
{
    m_projectDir = projectDir;
    m_activeFileAbsPath = activeFileAbsPath;
    if (m_chkCurrentFileOnly) {
        const bool hasFile = !m_activeFileAbsPath.isEmpty();
        m_chkCurrentFileOnly->setEnabled(hasFile);
        if (!hasFile) {
            m_chkCurrentFileOnly->setChecked(false);
        }
    }

    if (m_git && m_git->hasRepository()) {
        m_rootStack->setCurrentIndex(1);
        refreshAll();
    } else {
        m_rootStack->setCurrentIndex(0);
    }
}

/*!
    Installs \a provider to supply unsaved editor buffer contents when
    comparing a historical commit against the live editor buffer.
*/
void LtxHistoryDialog::setLiveBufferProvider(LiveBufferProvider provider)
{
    m_liveBufferProvider = std::move(provider);
}

/*!
    Applies \a scheme to both the history and working-tree diff viewers.
*/
void LtxHistoryDialog::applyColorScheme(const LtxColorScheme &scheme)
{
    if (m_historyDiffView) {
        m_historyDiffView->applyColorScheme(scheme);
    }

    if (m_changesDiffView) {
        m_changesDiffView->applyColorScheme(scheme);
    }
}

/*!
    Reloads repository status, references, \c .gitignore state, and commit
    history. Switches back to the no-repository page if no repository is open.
*/
void LtxHistoryDialog::refreshAll()
{
    if (!m_git || !m_git->hasRepository()) {
        m_rootStack->setCurrentIndex(0);
        return;
    }

    m_rootStack->setCurrentIndex(1);
    m_git->refreshStatus(m_chkShowIgnored && m_chkShowIgnored->isChecked());
    m_git->loadRefs();
    m_git->loadGitignoreState();
    onReloadHistory();
}

void LtxHistoryDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    m_rootStack = new QStackedWidget(this);
    m_rootStack->addWidget(buildNoRepoPage());

    // Active repository workspace
    auto *repoPage = new QWidget(m_rootStack);
    auto *repoLayout = new QVBoxLayout(repoPage);
    repoLayout->setContentsMargins(0, 0, 0, 0);
    repoLayout->setSpacing(6);

    // Top bar
    auto *headerRow = new QHBoxLayout();
    m_repoHeaderLabel = new QLabel(tr("Repository"), repoPage);
    QFont boldFont = m_repoHeaderLabel->font();
    boldFont.setBold(true);
    m_repoHeaderLabel->setFont(boldFont);

    m_repoStateBadge = new QLabel(repoPage);
    m_repoStateBadge->setFont(boldFont);
    m_repoStateBadge->hide();

    m_btnSnapshot = new QPushButton(tr("Create Snapshot..."), repoPage);
    m_btnRefresh = new QPushButton(tr("Refresh"), repoPage);

    headerRow->addWidget(m_repoHeaderLabel);
    headerRow->addWidget(m_repoStateBadge);
    headerRow->addStretch();
    headerRow->addWidget(m_btnSnapshot);
    headerRow->addWidget(m_btnRefresh);

    // Operation state banner (Merge / Rebase / Bisect)
    m_stateBanner = new QFrame(repoPage);
    m_stateBanner->setFrameShape(QFrame::StyledPanel);
    auto *sbLayout = new QHBoxLayout(m_stateBanner);
    sbLayout->setContentsMargins(8, 4, 8, 4);
    m_stateBannerLabel = new QLabel(m_stateBanner);
    m_btnAbortMerge = new QPushButton(tr("Abort Merge"), m_stateBanner);
    m_btnContinueRebase = new QPushButton(tr("Continue Rebase"), m_stateBanner);
    m_btnAbortRebase = new QPushButton(tr("Abort Rebase"), m_stateBanner);
    m_btnBisectGoodTop = new QPushButton(tr("Mark Good"), m_stateBanner);
    m_btnBisectBadTop = new QPushButton(tr("Mark Bad"), m_stateBanner);
    m_btnBisectResetTop = new QPushButton(tr("Reset Bisect"), m_stateBanner);

    sbLayout->addWidget(m_stateBannerLabel, 1);
    sbLayout->addWidget(m_btnAbortMerge);
    sbLayout->addWidget(m_btnContinueRebase);
    sbLayout->addWidget(m_btnAbortRebase);
    sbLayout->addWidget(m_btnBisectGoodTop);
    sbLayout->addWidget(m_btnBisectBadTop);
    sbLayout->addWidget(m_btnBisectResetTop);
    m_stateBanner->hide();

    m_tabs = new QTabWidget(repoPage);
    m_tabs->addTab(buildHistoryTab(), tr("History && Diffs"));
    m_tabs->addTab(buildChangesTab(), tr("Working Changes && Commit"));
    m_tabs->addTab(buildBranchesTab(), tr("Branches && Tags"));
    m_tabs->addTab(buildToolsTab(), tr("Grep, Bisect && Setup"));

    repoLayout->addLayout(headerRow);
    repoLayout->addWidget(m_stateBanner);
    repoLayout->addWidget(m_tabs, 1);

    m_rootStack->addWidget(repoPage);
    root->addWidget(m_rootStack, 1);

    auto *bottomRow = new QHBoxLayout();
    m_footerStatus = new QLabel(tr("Ready"), this);
    auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(closeBox, &QDialogButtonBox::rejected, this, &QDialog::accept);
    bottomRow->addWidget(m_footerStatus, 1);
    bottomRow->addWidget(closeBox);
    root->addLayout(bottomRow);
}

QWidget *LtxHistoryDialog::buildNoRepoPage()
{
    auto *page = new QWidget(this);
    auto *outer = new QVBoxLayout(page);
    outer->setAlignment(Qt::AlignCenter);

    auto *card = new QGroupBox(tr("No Local Git Repository Active"), page);
    card->setMaximumWidth(520);
    auto *layout = new QVBoxLayout(card);
    layout->setSpacing(10);

    auto *info = new QLabel(
        tr("TeXnical never initializes a Git repository without your permission. "
            "All version tracking is 100% local on your machine."),
        card);

    info->setWordWrap(true);

    auto *form = new QFormLayout();
    m_initBranchEdit = new QLineEdit(QStringLiteral("main"), card);
    form->addRow(tr("Initial Branch:"), m_initBranchEdit);

    m_chkInitAuxIgnore = new QCheckBox(
        tr("Create .gitignore for standard LaTeX build files (*.aux, *.log, *.synctex.gz, ...)"), card);

    m_chkInitAuxIgnore->setChecked(true);

    m_chkInitPdfIgnore = new QCheckBox(
        tr("Also ignore compiled *.pdf files in .gitignore"), card);

    m_chkInitPdfIgnore->setChecked(false);

    auto *btnRow = new QHBoxLayout();
    auto *btnInit = new QPushButton(tr("Initialize Local Git Here"), card);
    btnInit->setDefault(true);
    auto *btnClone = new QPushButton(tr("Clone Local Folder..."), card);
    btnRow->addWidget(btnInit);
    btnRow->addWidget(btnClone);

    layout->addWidget(info);
    layout->addLayout(form);
    layout->addWidget(m_chkInitAuxIgnore);
    layout->addWidget(m_chkInitPdfIgnore);
    layout->addLayout(btnRow);

    outer->addWidget(card);

    connect(btnInit, &QPushButton::clicked, this, &LtxHistoryDialog::onInitRepoClicked);
    connect(btnClone, &QPushButton::clicked, this, &LtxHistoryDialog::onCloneRepoClicked);
    return page;
}

QWidget *LtxHistoryDialog::buildHistoryTab()
{
    auto *tab = new QWidget(this);
    auto *layout = new QVBoxLayout(tab);
    layout->setContentsMargins(4, 4, 4, 4);

    auto *mainSplit = new QSplitter(Qt::Horizontal, tab);
    mainSplit->setChildrenCollapsible(false);

    // Left -> filter bar + commit table
    auto *leftPane = new QWidget(mainSplit);
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(4);

    auto *filterRow = new QHBoxLayout();
    m_refFilterCombo = new QComboBox(leftPane);
    m_refFilterCombo->addItem(tr("Current Branch (HEAD)"), QString());
    m_refFilterCombo->addItem(tr("All Branches & Tags"), QStringLiteral("*"));

    m_historySearchEdit = new QLineEdit(leftPane);
    m_historySearchEdit->setPlaceholderText(tr("Filter message, author, hash..."));

    m_chkCurrentFileOnly = new QCheckBox(tr("Active File Only"), leftPane);
    m_chkCurrentFileOnly->setEnabled(!m_activeFileAbsPath.isEmpty());

    filterRow->addWidget(m_refFilterCombo);
    filterRow->addWidget(m_historySearchEdit, 1);
    filterRow->addWidget(m_chkCurrentFileOnly);

    m_commitTable = new QTableWidget(0, 4, leftPane);
    m_commitTable->setHorizontalHeaderLabels({tr("Commit / Snapshot"), tr("Author"), tr("Date"), tr("Hash")});
    m_commitTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_commitTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_commitTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_commitTable->setContextMenuPolicy(Qt::CustomContextMenu);
    m_commitTable->verticalHeader()->hide();
    m_commitTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_commitTable->setColumnWidth(1, 110);
    m_commitTable->setColumnWidth(2, 130);
    m_commitTable->setColumnWidth(3, 72);

    m_btnLoadMore = new QPushButton(tr("Load Older Commits..."), leftPane);
    m_btnLoadMore->hide();

    leftLayout->addLayout(filterRow);
    leftLayout->addWidget(m_commitTable, 1);
    leftLayout->addWidget(m_btnLoadMore);

    // Right -> vertical split of changed files + diff view
    auto *rightSplit = new QSplitter(Qt::Vertical, mainSplit);
    rightSplit->setChildrenCollapsible(false);

    auto *filesPane = new QWidget(rightSplit);
    auto *filesLayout = new QVBoxLayout(filesPane);
    filesLayout->setContentsMargins(0, 0, 0, 0);
    filesLayout->setSpacing(4);

    auto *compareRow = new QHBoxLayout();
    m_rbCompareParent = new QRadioButton(tr("vs. Previous"), filesPane);
    m_rbCompareWorkdir = new QRadioButton(tr("vs. Working Tree"), filesPane);
    m_rbCompareBuffer = new QRadioButton(tr("vs. Editor Buffer"), filesPane);
    m_rbCompareParent->setChecked(true);

    auto *cmpGroup = new QButtonGroup(filesPane);
    cmpGroup->addButton(m_rbCompareParent);
    cmpGroup->addButton(m_rbCompareWorkdir);
    cmpGroup->addButton(m_rbCompareBuffer);

    m_btnRestoreFile = new QPushButton(tr("Restore File"), filesPane);
    m_btnRestoreFile->setEnabled(false);
    m_btnRestoreSnapshot = new QPushButton(tr("Restore Snapshot..."), filesPane);
    m_btnRestoreSnapshot->setEnabled(false);

    compareRow->addWidget(m_rbCompareParent);
    compareRow->addWidget(m_rbCompareWorkdir);
    compareRow->addWidget(m_rbCompareBuffer);
    compareRow->addStretch();
    compareRow->addWidget(m_btnRestoreFile);
    compareRow->addWidget(m_btnRestoreSnapshot);

    m_commitFilesTable = new QTableWidget(0, 3, filesPane);
    m_commitFilesTable->setHorizontalHeaderLabels({tr("Status"), tr("File"), tr("Changes")});
    m_commitFilesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_commitFilesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_commitFilesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_commitFilesTable->verticalHeader()->hide();
    m_commitFilesTable->setColumnWidth(0, 80);
    m_commitFilesTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_commitFilesTable->setColumnWidth(2, 80);

    filesLayout->addLayout(compareRow);
    filesLayout->addWidget(m_commitFilesTable, 1);

    m_historyDiffView = new LtxDiffView(rightSplit);

    rightSplit->addWidget(filesPane);
    rightSplit->addWidget(m_historyDiffView);
    rightSplit->setStretchFactor(0, 1);
    rightSplit->setStretchFactor(1, 3);

    mainSplit->addWidget(leftPane);
    mainSplit->addWidget(rightSplit);
    mainSplit->setStretchFactor(0, 2);
    mainSplit->setStretchFactor(1, 3);

    layout->addWidget(mainSplit, 1);
    return tab;
}

QWidget *LtxHistoryDialog::buildChangesTab()
{
    auto *tab = new QWidget(this);
    auto *layout = new QVBoxLayout(tab);
    layout->setContentsMargins(4, 4, 4, 4);

    auto *split = new QSplitter(Qt::Horizontal, tab);
    split->setChildrenCollapsible(false);

    auto *leftPane = new QWidget(split);
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(4);

    auto *toolbar = new QHBoxLayout();
    auto *btnStageAll = new QPushButton(tr("Stage All"), leftPane);
    auto *btnStage = new QPushButton(tr("Stage"), leftPane);
    auto *btnUnstage = new QPushButton(tr("Unstage"), leftPane);
    auto *btnRestore = new QPushButton(tr("Discard Changes"), leftPane);
    auto *btnMove = new QPushButton(tr("Move..."), leftPane);
    auto *btnRemove = new QPushButton(tr("Remove..."), leftPane);
    m_chkShowIgnored = new QCheckBox(tr("Ignored"), leftPane);

    toolbar->addWidget(btnStageAll);
    toolbar->addWidget(btnStage);
    toolbar->addWidget(btnUnstage);
    toolbar->addWidget(btnRestore);
    toolbar->addWidget(btnMove);
    toolbar->addWidget(btnRemove);
    toolbar->addStretch();
    toolbar->addWidget(m_chkShowIgnored);

    m_conflictBar = new QFrame(leftPane);
    m_conflictBar->setFrameShape(QFrame::StyledPanel);
    auto *cfLayout = new QHBoxLayout(m_conflictBar);
    cfLayout->setContentsMargins(6, 4, 6, 4);
    cfLayout->addWidget(new QLabel(tr("Conflicts detected:"), m_conflictBar));
    auto *btnOurs = new QPushButton(tr("Use Ours"), m_conflictBar);
    auto *btnTheirs = new QPushButton(tr("Use Theirs"), m_conflictBar);
    auto *btnResolved = new QPushButton(tr("Mark Resolved"), m_conflictBar);
    cfLayout->addWidget(btnOurs);
    cfLayout->addWidget(btnTheirs);
    cfLayout->addWidget(btnResolved);
    cfLayout->addStretch();
    m_conflictBar->hide();

    m_changesTable = new QTableWidget(0, 3, leftPane);
    m_changesTable->setHorizontalHeaderLabels({tr("Staged"), tr("Worktree"), tr("File")});
    m_changesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_changesTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_changesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_changesTable->verticalHeader()->hide();
    m_changesTable->setColumnWidth(0, 82);
    m_changesTable->setColumnWidth(1, 88);
    m_changesTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);

    auto *commitBox = new QGroupBox(tr("Commit"), leftPane);
    auto *commitLayout = new QVBoxLayout(commitBox);
    m_commitMsgEdit = new QPlainTextEdit(commitBox);
    m_commitMsgEdit->setPlaceholderText(tr("Commit message..."));
    m_commitMsgEdit->setMaximumHeight(78);

    auto *commitBtnRow = new QHBoxLayout();
    m_commitTagEdit = new QLineEdit(commitBox);
    m_commitTagEdit->setPlaceholderText(tr("Optional tag name..."));
    auto *btnCommitStaged = new QPushButton(tr("Commit Staged"), commitBox);
    auto *btnStageAndCommit = new QPushButton(tr("Stage All && Commit"), commitBox);
    btnStageAndCommit->setDefault(true);
    commitBtnRow->addWidget(m_commitTagEdit, 1);
    commitBtnRow->addWidget(btnCommitStaged);
    commitBtnRow->addWidget(btnStageAndCommit);

    commitLayout->addWidget(m_commitMsgEdit);
    commitLayout->addLayout(commitBtnRow);

    leftLayout->addLayout(toolbar);
    leftLayout->addWidget(m_conflictBar);
    leftLayout->addWidget(m_changesTable, 1);
    leftLayout->addWidget(commitBox);

    m_changesDiffView = new LtxDiffView(split);

    split->addWidget(leftPane);
    split->addWidget(m_changesDiffView);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);

    layout->addWidget(split, 1);

    connect(btnStageAll, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->stageAll();
    });

    connect(btnStage, &QPushButton::clicked, this, &LtxHistoryDialog::onStageSelected);
    connect(btnUnstage, &QPushButton::clicked, this, &LtxHistoryDialog::onUnstageSelected);
    connect(btnRestore, &QPushButton::clicked, this, &LtxHistoryDialog::onRestoreWorktreeSelected);
    connect(btnMove, &QPushButton::clicked, this, &LtxHistoryDialog::onMoveSelected);
    connect(btnRemove, &QPushButton::clicked, this, &LtxHistoryDialog::onRemoveSelected);
    connect(m_chkShowIgnored, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_git) m_git->refreshStatus(checked);
    });

    connect(btnOurs, &QPushButton::clicked, this, [this]() {
        onResolveConflict(LtxGitManager::ConflictChoice::Ours);
    });

    connect(btnTheirs, &QPushButton::clicked, this, [this]() {
        onResolveConflict(LtxGitManager::ConflictChoice::Theirs);
    });

    connect(btnResolved, &QPushButton::clicked, this, [this]() {
        onResolveConflict(LtxGitManager::ConflictChoice::MarkResolved);
    });

    connect(btnCommitStaged, &QPushButton::clicked, this, [this]() {
        onCommitClicked(false);
    });

    connect(btnStageAndCommit, &QPushButton::clicked, this, [this]() {
        onCommitClicked(true);
    });

    return tab;
}

QWidget *LtxHistoryDialog::buildBranchesTab()
{
    auto *tab = new QWidget(this);
    auto *layout = new QHBoxLayout(tab);
    layout->setContentsMargins(6, 6, 6, 6);

    // Branches column
    auto *bBox = new QGroupBox(tr("Local Branches"), tab);
    auto *bLayout = new QVBoxLayout(bBox);
    auto *bActions = new QHBoxLayout();
    auto *btnSwitch = new QPushButton(tr("Switch"), bBox);
    auto *btnForceSwitch = new QPushButton(tr("Force Switch"), bBox);
    auto *btnNewBranch = new QPushButton(tr("New..."), bBox);
    auto *btnRenameBranch = new QPushButton(tr("Rename..."), bBox);
    auto *btnDelBranch = new QPushButton(tr("Delete"), bBox);
    auto *btnMerge = new QPushButton(tr("Merge into HEAD"), bBox);
    auto *btnRebase = new QPushButton(tr("Rebase HEAD onto"), bBox);

    bActions->addWidget(btnSwitch);
    bActions->addWidget(btnForceSwitch);
    bActions->addWidget(btnNewBranch);
    bActions->addWidget(btnRenameBranch);
    bActions->addWidget(btnDelBranch);
    bActions->addWidget(btnMerge);
    bActions->addWidget(btnRebase);

    m_branchTable = new QTableWidget(0, 3, bBox);
    m_branchTable->setHorizontalHeaderLabels({tr("Branch"), tr("Head"), tr("Active")});
    m_branchTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_branchTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_branchTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_branchTable->verticalHeader()->hide();
    m_branchTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_branchTable->setColumnWidth(1, 80);
    m_branchTable->setColumnWidth(2, 65);

    bLayout->addLayout(bActions);
    bLayout->addWidget(m_branchTable, 1);

    // Tags column
    auto *tBox = new QGroupBox(tr("Tags & Labeled Snapshots"), tab);
    auto *tLayout = new QVBoxLayout(tBox);
    auto *tActions = new QHBoxLayout();
    auto *btnNewTag = new QPushButton(tr("New Tag..."), tBox);
    auto *btnDelTag = new QPushButton(tr("Delete Tag"), tBox);
    tActions->addWidget(btnNewTag);
    tActions->addWidget(btnDelTag);
    tActions->addStretch();

    m_tagTable = new QTableWidget(0, 3, tBox);
    m_tagTable->setHorizontalHeaderLabels({tr("Tag"), tr("Commit"), tr("Message")});
    m_tagTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tagTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tagTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tagTable->verticalHeader()->hide();
    m_tagTable->setColumnWidth(0, 160);
    m_tagTable->setColumnWidth(1, 80);
    m_tagTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);

    tLayout->addLayout(tActions);
    tLayout->addWidget(m_tagTable, 1);

    layout->addWidget(bBox, 3);
    layout->addWidget(tBox, 2);

    connect(btnSwitch, &QPushButton::clicked, this, [this]() { onSwitchBranch(false); });
    connect(btnForceSwitch, &QPushButton::clicked, this, [this]() { onSwitchBranch(true); });
    connect(btnNewBranch, &QPushButton::clicked, this, &LtxHistoryDialog::onCreateBranch);
    connect(btnRenameBranch, &QPushButton::clicked, this, &LtxHistoryDialog::onRenameBranch);
    connect(btnDelBranch, &QPushButton::clicked, this, &LtxHistoryDialog::onDeleteBranch);
    connect(btnMerge, &QPushButton::clicked, this, &LtxHistoryDialog::onMergeBranch);
    connect(btnRebase, &QPushButton::clicked, this, &LtxHistoryDialog::onRebaseBranch);
    connect(btnNewTag, &QPushButton::clicked, this, &LtxHistoryDialog::onCreateTag);
    connect(btnDelTag, &QPushButton::clicked, this, &LtxHistoryDialog::onDeleteTag);

    return tab;
}

QWidget *LtxHistoryDialog::buildToolsTab()
{
    auto *tab = new QWidget(this);
    auto *layout = new QHBoxLayout(tab);
    layout->setContentsMargins(6, 6, 6, 6);

    // Left -> git grep + git bisect
    auto *leftCol = new QVBoxLayout();

    auto *grepBox = new QGroupBox(tr("Search Committed History (git grep)"), tab);
    auto *grepLayout = new QVBoxLayout(grepBox);
    auto *grepRow = new QHBoxLayout();
    m_grepEdit = new QLineEdit(grepBox);
    m_grepEdit->setPlaceholderText(tr("Pattern in committed HEAD..."));
    m_chkGrepCase = new QCheckBox(tr("Aa"), grepBox);
    m_chkGrepRegex = new QCheckBox(tr(".*"), grepBox);
    auto *btnGrep = new QPushButton(tr("Grep"), grepBox);
    grepRow->addWidget(m_grepEdit, 1);
    grepRow->addWidget(m_chkGrepCase);
    grepRow->addWidget(m_chkGrepRegex);
    grepRow->addWidget(btnGrep);

    m_grepTree = new QTreeWidget(grepBox);
    m_grepTree->setHeaderHidden(true);
    m_grepTree->setUniformRowHeights(true);
    grepLayout->addLayout(grepRow);
    grepLayout->addWidget(m_grepTree, 1);

    auto *bisectBox = new QGroupBox(tr("Binary Search Regression (git bisect)"), tab);
    auto *bisectLayout = new QVBoxLayout(bisectBox);
    auto *bisectForm = new QFormLayout();
    m_bisectGoodEdit = new QLineEdit(bisectBox);
    m_bisectGoodEdit->setPlaceholderText(tr("Known good commit hash..."));
    m_bisectBadEdit = new QLineEdit(bisectBox);
    m_bisectBadEdit->setPlaceholderText(tr("Known bad commit hash (e.g. HEAD)..."));
    bisectForm->addRow(tr("Good OID:"), m_bisectGoodEdit);
    bisectForm->addRow(tr("Bad OID:"), m_bisectBadEdit);

    m_bisectStatusLabel = new QLabel(tr("Not bisecting"), bisectBox);
    m_bisectStatusLabel->setWordWrap(true);

    auto *bisectBtns = new QHBoxLayout();
    auto *btnStartBisect = new QPushButton(tr("Start Bisect"), bisectBox);
    m_btnBisectGood = new QPushButton(tr("Good"), bisectBox);
    m_btnBisectBad = new QPushButton(tr("Bad"), bisectBox);
    m_btnBisectReset = new QPushButton(tr("Reset"), bisectBox);
    m_btnBisectGood->setEnabled(false);
    m_btnBisectBad->setEnabled(false);
    m_btnBisectReset->setEnabled(false);
    bisectBtns->addWidget(btnStartBisect);
    bisectBtns->addWidget(m_btnBisectGood);
    bisectBtns->addWidget(m_btnBisectBad);
    bisectBtns->addWidget(m_btnBisectReset);

    bisectLayout->addLayout(bisectForm);
    bisectLayout->addWidget(m_bisectStatusLabel);
    bisectLayout->addLayout(bisectBtns);

    leftCol->addWidget(grepBox, 2);
    leftCol->addWidget(bisectBox, 1);

    // Right -> .gitignore one-click presets + Local Author Identity + Local Clone
    auto *rightCol = new QVBoxLayout();

    auto *ignoreBox = new QGroupBox(tr(".gitignore Presets"), tab);
    auto *ignoreLayout = new QVBoxLayout(ignoreBox);
    m_chkIgnoreAux = new QCheckBox(
        tr("Ignore LaTeX aux files"), ignoreBox);
    m_chkIgnorePdf = new QCheckBox(
        tr("Ignore compiled *.pdf files"), ignoreBox);
    auto *btnApplyPreset = new QPushButton(tr("Apply Presets to .gitignore"), ignoreBox);

    m_gitignoreList = new QListWidget(ignoreBox);
    m_gitignoreList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    auto *customRow = new QHBoxLayout();
    m_customIgnoreEdit = new QLineEdit(ignoreBox);
    m_customIgnoreEdit->setPlaceholderText(tr("Add custom pattern (e.g. build/)..."));
    auto *btnAddIgnore = new QPushButton(tr("Add"), ignoreBox);
    auto *btnRemIgnore = new QPushButton(tr("Remove Selected"), ignoreBox);
    customRow->addWidget(m_customIgnoreEdit, 1);
    customRow->addWidget(btnAddIgnore);
    customRow->addWidget(btnRemIgnore);

    ignoreLayout->addWidget(m_chkIgnoreAux);
    ignoreLayout->addWidget(m_chkIgnorePdf);
    ignoreLayout->addWidget(btnApplyPreset);
    ignoreLayout->addWidget(m_gitignoreList, 1);
    ignoreLayout->addLayout(customRow);

    auto *idBox = new QGroupBox(tr("Local Git Author Identity"), tab);
    auto *idForm = new QFormLayout(idBox);
    DEF_SETTINGS;
    m_authorNameEdit = new QLineEdit(
        GET_SETTINGS_WITH("Git/AuthorName", QString, QStringLiteral("TeXnical User")), idBox
    );

    m_authorEmailEdit = new QLineEdit(
        GET_SETTINGS_WITH("Git/AuthorEmail", QString, QStringLiteral("local@texnical")), idBox
    );

    auto *btnSaveId = new QPushButton(tr("Save Local Identity"), idBox);
    idForm->addRow(tr("Author Name:"), m_authorNameEdit);
    idForm->addRow(tr("Author Email:"), m_authorEmailEdit);
    idForm->addRow(btnSaveId);

    rightCol->addWidget(ignoreBox, 2);
    rightCol->addWidget(idBox, 0);

    layout->addLayout(leftCol, 1);
    layout->addLayout(rightCol, 1);

    connect(m_grepEdit, &QLineEdit::returnPressed, this, &LtxHistoryDialog::onRunGrep);
    connect(btnGrep, &QPushButton::clicked, this, &LtxHistoryDialog::onRunGrep);
    connect(m_grepTree, &QTreeWidget::itemDoubleClicked, this, &LtxHistoryDialog::onGrepItemActivated);

    connect(btnStartBisect, &QPushButton::clicked, this, &LtxHistoryDialog::onStartBisect);
    connect(m_btnBisectGood, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->markBisect(true);
    });

    connect(m_btnBisectBad, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->markBisect(false);
    });

    connect(m_btnBisectReset, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->resetBisect();
    });

    connect(btnApplyPreset, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->applyGitignorePreset(m_chkIgnoreAux->isChecked(), m_chkIgnorePdf->isChecked());
    });

    connect(btnAddIgnore, &QPushButton::clicked, this, [this]() {
        const QString p = m_customIgnoreEdit->text().trimmed();
        if (m_git && !p.isEmpty()) {
            m_git->addGitignorePatterns({p});
            m_customIgnoreEdit->clear();
        }
    });

    connect(btnRemIgnore, &QPushButton::clicked, this, [this]() {
        if (!m_git) return;
        QStringList patterns;
        for (const QListWidgetItem *item : m_gitignoreList->selectedItems()) {
            patterns.append(item->text());
        }

        if (!patterns.isEmpty()) {
            m_git->removeGitignorePatterns(patterns);
        }
    });

    connect(btnSaveId, &QPushButton::clicked, this, &LtxHistoryDialog::onSaveIdentity);

    return tab;
}

void LtxHistoryDialog::connectSignals()
{
    connect(m_btnSnapshot, &QPushButton::clicked, this, &LtxHistoryDialog::onCreateSnapshotClicked);
    connect(m_btnRefresh, &QPushButton::clicked, this, &LtxHistoryDialog::refreshAll);

    connect(m_btnAbortMerge, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->abortMerge();
    });

    connect(m_btnContinueRebase, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->continueRebase();
    });

    connect(m_btnAbortRebase, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->abortRebase();
    });

    connect(m_btnBisectGoodTop, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->markBisect(true);
    });

    connect(m_btnBisectBadTop, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->markBisect(false);
    });

    connect(m_btnBisectResetTop, &QPushButton::clicked, this, [this]() {
        if (m_git) m_git->resetBisect();
    });

    connect(m_refFilterCombo, &QComboBox::currentIndexChanged, this, &LtxHistoryDialog::onReloadHistory);
    connect(m_historySearchEdit, &QLineEdit::returnPressed, this, &LtxHistoryDialog::onReloadHistory);
    connect(m_chkCurrentFileOnly, &QCheckBox::toggled, this, &LtxHistoryDialog::onReloadHistory);
    connect(m_btnLoadMore, &QPushButton::clicked, this, &LtxHistoryDialog::onLoadMoreHistory);

    connect(m_commitTable, &QTableWidget::itemSelectionChanged, this, &LtxHistoryDialog::onCommitSelected);
    connect(m_commitTable, &QTableWidget::customContextMenuRequested, this, &LtxHistoryDialog::onHistoryContextMenu);
    connect(m_commitFilesTable, &QTableWidget::itemSelectionChanged, this, &LtxHistoryDialog::onHistoryFileSelected);

    connect(m_rbCompareParent, &QRadioButton::toggled, this, [this](bool on) {
        if (on) requestHistoryDiff();
    });

    connect(m_rbCompareWorkdir, &QRadioButton::toggled, this, [this](bool on) {
        if (on) requestHistoryDiff();
    });

    connect(m_rbCompareBuffer, &QRadioButton::toggled, this, [this](bool on) {
        if (on) requestHistoryDiff();
    });

    connect(m_btnRestoreFile, &QPushButton::clicked, this, &LtxHistoryDialog::onRestoreSelectedFile);
    connect(m_btnRestoreSnapshot, &QPushButton::clicked, this, &LtxHistoryDialog::onRestoreEntireSnapshot);
    connect(m_changesTable, &QTableWidget::itemSelectionChanged, this, &LtxHistoryDialog::onWorkingFileSelected);

    if (!m_git) {
        return;
    }

    connect(m_git, &LtxGitManager::repositoryChanged, this, &LtxHistoryDialog::onRepositoryChanged);
    connect(m_git, &LtxGitManager::statusUpdated, this, &LtxHistoryDialog::onStatusUpdated);
    connect(m_git, &LtxGitManager::historyLoaded, this, &LtxHistoryDialog::onHistoryLoaded);
    connect(m_git, &LtxGitManager::commitFilesLoaded, this, &LtxHistoryDialog::onCommitFilesLoaded);
    connect(m_git, &LtxGitManager::refsLoaded, this, &LtxHistoryDialog::onRefsLoaded);
    connect(m_git, &LtxGitManager::grepFinished, this, &LtxHistoryDialog::onGrepFinished);
    connect(m_git, &LtxGitManager::bisectUpdated, this, &LtxHistoryDialog::onBisectUpdated);
    connect(m_git, &LtxGitManager::gitignoreLoaded, this, &LtxHistoryDialog::onGitignoreLoaded);

    connect(m_git, &LtxGitManager::diffReady, this, [this](const LtxGitDiffResult &diff) {
        if (m_diffsTargetChangesTab) {
            m_changesDiffView->setDiff(diff);
        } else {
            m_historyDiffView->setDiff(diff);
        }
    });


    connect(m_git, &LtxGitManager::commitCreated, this, [this](const QString &, const QString &, bool) {
        onReloadHistory();
        m_git->loadRefs();
    });

    connect(m_git, &LtxGitManager::operationInfo, this, [this](const QString &msg) {
        m_footerStatus->setText(msg);
    });

    connect(m_git, &LtxGitManager::operationFailed, this, [this](const QString &err) {
        m_footerStatus->setText(err);
        QMessageBox::warning(this, tr("Git Operation Failed"), err);
    });
}

void LtxHistoryDialog::onRepositoryChanged(const LtxGitRepoInfo &info)
{
    m_repoInfo = info;
    if (!info.valid) {
        m_rootStack->setCurrentIndex(0);
        return;
    }

    m_rootStack->setCurrentIndex(1);

    QString branchText = info.currentBranch;
    if (info.isDetached) {
        branchText = tr("Detached @ %1").arg(info.headOid.left(7));
    } else if (info.isUnborn) {
        branchText = tr("%1 (no commits yet)").arg(branchText);
    }

    m_repoHeaderLabel->setText(tr("Branch: %1  |  %2")
        .arg(branchText, QFileInfo(info.workDir).fileName()));
    m_repoHeaderLabel->setToolTip(info.workDir);

    if (!info.stateLabel.isEmpty()) {
        m_repoStateBadge->setText(tr("[%1 in progress]").arg(info.stateLabel));
        m_repoStateBadge->show();
    } else {
        m_repoStateBadge->hide();
    }

    const bool isMerge = (info.stateLabel == QLatin1String("Merge"));
    const bool isRebase = (info.stateLabel == QLatin1String("Rebase"));
    const bool isBisect = (info.stateLabel == QLatin1String("Bisect"));

    m_stateBanner->setVisible(isMerge || isRebase || isBisect);
    if (isMerge) m_stateBannerLabel->setText(tr("Merge in progress."));
    else if (isRebase) m_stateBannerLabel->setText(tr("Rebase in progress."));
    else if (isBisect) m_stateBannerLabel->setText(tr("Bisect in progress."));

    m_btnAbortMerge->setVisible(isMerge);
    m_btnContinueRebase->setVisible(isRebase);
    m_btnAbortRebase->setVisible(isRebase);
    m_btnBisectGoodTop->setVisible(isBisect);
    m_btnBisectBadTop->setVisible(isBisect);
    m_btnBisectResetTop->setVisible(isBisect);
}

void LtxHistoryDialog::onInitRepoClicked()
{
    if (!m_git || m_projectDir.isEmpty()) {
        return;
    }

    m_git->initRepository(
        m_projectDir,
        m_initBranchEdit->text().trimmed(),
        m_chkInitAuxIgnore->isChecked(),
        m_chkInitPdfIgnore->isChecked());
}

void LtxHistoryDialog::onCloneRepoClicked()
{
    if (!m_git) {
        return;
    }

    const QString src = QFileDialog::getExistingDirectory(
        this, tr("Select Local Git Repository to Clone"), QDir::homePath());
    if (src.isEmpty()) {
        return;
    }

    const QString dst = QFileDialog::getExistingDirectory(
        this, tr("Select Destination Folder"), QDir::homePath());
    if (dst.isEmpty()) {
        return;
    }

    m_git->cloneLocalRepository(src, dst);
}

void LtxHistoryDialog::onCreateSnapshotClicked()
{
    if (!m_git || !m_git->hasRepository()) {
        return;
    }

    bool ok = false;
    const QString label = QInputDialog::getText(
        this, tr("Create Labeled Snapshot"), tr("Snapshot label:"),
        QLineEdit::Normal, QString(), &ok);
    if (!ok || label.trimmed().isEmpty()) {
        return;
    }

    emit saveDirtyBuffersRequested();
    m_git->createLabeledSnapshot(label.trimmed());
}

void LtxHistoryDialog::onReloadHistory()
{
    if (!m_git || !m_git->hasRepository()) {
        return;
    }

    m_historyOffset = 0;
    m_commits.clear();
    m_commitTable->setRowCount(0);
    m_commitFilesTable->setRowCount(0);
    m_historyDiffView->clear();
    m_btnRestoreFile->setEnabled(false);
    m_btnRestoreSnapshot->setEnabled(false);

    QString filterRel;
    if (m_chkCurrentFileOnly->isChecked() && !m_activeFileAbsPath.isEmpty() && !m_repoInfo.workDir.isEmpty()) {
        filterRel = QDir(m_repoInfo.workDir).relativeFilePath(m_activeFileAbsPath);
    }

    m_git->loadHistory(
        0, 100,
        m_refFilterCombo->currentData().toString(),
        filterRel,
        m_historySearchEdit->text().trimmed());
}

void LtxHistoryDialog::onLoadMoreHistory()
{
    if (!m_git || !m_git->hasRepository()) {
        return;
    }

    QString filterRel;
    if (m_chkCurrentFileOnly->isChecked() && !m_activeFileAbsPath.isEmpty() && !m_repoInfo.workDir.isEmpty()) {
        filterRel = QDir(m_repoInfo.workDir).relativeFilePath(m_activeFileAbsPath);
    }
    m_git->loadHistory(
        m_historyOffset, 100,
        m_refFilterCombo->currentData().toString(),
        filterRel,
        m_historySearchEdit->text().trimmed());
}

void LtxHistoryDialog::onHistoryLoaded(const QList<LtxGitCommit> &commits, int offset, bool hasMore)
{
    if (offset == 0) {
        m_commits = commits;
        m_commitTable->setRowCount(0);
    } else {
        m_commits.append(commits);
    }

    m_historyOffset = m_commits.size();
    m_btnLoadMore->setVisible(hasMore);

    const int startRow = m_commitTable->rowCount();
    m_commitTable->setRowCount(m_commits.size());

    for (int i = startRow; i < m_commits.size(); ++i) {
        const LtxGitCommit &c = m_commits.at(i);
        QString label = c.summary;
        if (!c.decorations.isEmpty()) {
            label = QStringLiteral("[%1] %2").arg(c.decorations.join(QStringLiteral(", ")), label);
        }

        auto *msgItem = new QTableWidgetItem(label);
        msgItem->setData(Qt::UserRole, c.oid);
        msgItem->setToolTip(c.message);
        if (c.isSnapshot) {
            QFont f = msgItem->font();
            f.setBold(true);
            msgItem->setFont(f);
        }

        auto *authItem = new QTableWidgetItem(c.authorName);
        auto *dateItem = new QTableWidgetItem(c.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        auto *hashItem = new QTableWidgetItem(c.shortOid);

        m_commitTable->setItem(i, 0, msgItem);
        m_commitTable->setItem(i, 1, authItem);
        m_commitTable->setItem(i, 2, dateItem);
        m_commitTable->setItem(i, 3, hashItem);
    }

    if (offset == 0 && !m_commits.isEmpty()) {
        m_commitTable->selectRow(0);
    }
}

QString LtxHistoryDialog::selectedCommitOid() const
{
    const int row = m_commitTable->currentRow();
    if (row < 0 || row >= m_commits.size()) {
        return QString();
    }

    return m_commits.at(row).oid;
}

LtxGitCommit LtxHistoryDialog::selectedCommit() const
{
    const int row = m_commitTable->currentRow();
    if (row < 0 || row >= m_commits.size()) {
        return LtxGitCommit();
    }

    return m_commits.at(row);
}

QString LtxHistoryDialog::selectedHistoryRelPath() const
{
    const int row = m_commitFilesTable->currentRow();
    if (row < 0 || row >= m_commitFiles.size()) {
        return QString();
    }

    return m_commitFiles.at(row).relPath;
}

void LtxHistoryDialog::onCommitSelected()
{
    const QString oid = selectedCommitOid();
    m_commitFilesTable->setRowCount(0);
    m_commitFiles.clear();
    m_historyDiffView->clear();
    m_btnRestoreFile->setEnabled(false);
    m_btnRestoreSnapshot->setEnabled(!oid.isEmpty());

    if (m_git && !oid.isEmpty()) {
        m_git->loadCommitFiles(oid);
    }
}

void LtxHistoryDialog::onCommitFilesLoaded(const QString &commitOid, const QList<LtxGitDiffFileEntry> &files)
{
    if (commitOid != selectedCommitOid()) {
        return;
    }

    m_commitFiles = files;
    m_commitFilesTable->setRowCount(files.size());

    for (int i = 0; i < files.size(); ++i) {
        const LtxGitDiffFileEntry &f = files.at(i);
        m_commitFilesTable->setItem(i, 0, new QTableWidgetItem(f.status));
        m_commitFilesTable->setItem(i, 1, new QTableWidgetItem(f.relPath));
        const QString stats = f.isBinary
            ? tr("Binary")
            : QStringLiteral("+%1 -%2").arg(f.additions).arg(f.deletions);
        m_commitFilesTable->setItem(i, 2, new QTableWidgetItem(stats));
    }

    if (!files.isEmpty()) {
        m_commitFilesTable->selectRow(0);
    }
}

void LtxHistoryDialog::onHistoryFileSelected()
{
    const bool hasFile = !selectedHistoryRelPath().isEmpty();
    m_btnRestoreFile->setEnabled(hasFile);
    requestHistoryDiff();
}

void LtxHistoryDialog::requestHistoryDiff()
{
    if (!m_git) {
        return;
    }

    const LtxGitCommit c = selectedCommit();
    const QString relPath = selectedHistoryRelPath();
    if (c.oid.isEmpty() || relPath.isEmpty()) {
        return;
    }

    m_diffsTargetChangesTab = false;
    if (m_rbCompareParent->isChecked()) {
        const QString parentOid = c.parentOids.isEmpty() ? QString() : c.parentOids.first();
        m_git->computeDiff(
            parentOid.isEmpty() ? LtxGitManager::DiffSide::Empty : LtxGitManager::DiffSide::CommitOid,
            parentOid,
            LtxGitManager::DiffSide::CommitOid,
            c.oid,
            relPath);
    } else if (m_rbCompareWorkdir->isChecked()) {
        m_git->computeDiff(
            LtxGitManager::DiffSide::CommitOid,
            c.oid,
            LtxGitManager::DiffSide::Workdir,
            QString(),
            relPath);
    } else {
        QByteArray liveBytes;
        const QString absPath = QDir(m_repoInfo.workDir).filePath(relPath);
        if (m_liveBufferProvider && m_liveBufferProvider(absPath, liveBytes)) {
            m_git->computeDiff(
                LtxGitManager::DiffSide::CommitOid,
                c.oid,
                LtxGitManager::DiffSide::LiveBuffer,
                QString(),
                relPath,
                liveBytes);
        } else {
            m_git->computeDiff(
                LtxGitManager::DiffSide::CommitOid,
                c.oid,
                LtxGitManager::DiffSide::Workdir,
                QString(),
                relPath);
        }
    }
}

void LtxHistoryDialog::onHistoryContextMenu(const QPoint &pos)
{
    const LtxGitCommit c = selectedCommit();
    if (!m_git || c.oid.isEmpty()) {
        return;
    }

    QMenu menu(this);
    QAction *actBranch = menu.addAction(tr("Create Branch Here..."));
    QAction *actTag = menu.addAction(tr("Create Tag Here..."));
    menu.addSeparator();
    QAction *actRestoreAll = menu.addAction(tr("Restore Snapshot Files to Working Tree..."));
    menu.addSeparator();
    QMenu *resetMenu = menu.addMenu(tr("Reset Current Branch Here"));
    QAction *actResetSoft = resetMenu->addAction(tr("Soft (keep staged & worktree)"));
    QAction *actResetMixed = resetMenu->addAction(tr("Mixed (keep worktree, unstage)"));
    QAction *actResetHard = resetMenu->addAction(tr("Hard (discard all local changes!)"));
    menu.addSeparator();
    QAction *actBisectGood = menu.addAction(tr("Use as Bisect Good Commit"));
    QAction *actBisectBad = menu.addAction(tr("Use as Bisect Bad Commit"));

    QAction *chosen = menu.exec(m_commitTable->viewport()->mapToGlobal(pos));
    if (!chosen) {
        return;
    }

    if (chosen == actBranch) {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr("Create Branch"), tr("Branch name at %1:").arg(c.shortOid),
            QLineEdit::Normal, QString(), &ok);
        if (ok && !name.trimmed().isEmpty()) {
            m_git->createBranch(name.trimmed(), c.oid, true);
        }
    } else if (chosen == actTag) {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr("Create Tag"), tr("Tag name at %1:").arg(c.shortOid),
            QLineEdit::Normal, QString(), &ok);
        if (ok && !name.trimmed().isEmpty()) {
            m_git->createTag(name.trimmed(), c.oid);
        }
    } else if (chosen == actRestoreAll) {
        onRestoreEntireSnapshot();
    } else if (chosen == actResetSoft) {
        m_git->resetToCommit(c.oid, LtxGitManager::ResetMode::Soft);
    } else if (chosen == actResetMixed) {
        m_git->resetToCommit(c.oid, LtxGitManager::ResetMode::Mixed);
    } else if (chosen == actResetHard) {
        if (QMessageBox::warning(
                this, tr("Hard Reset"),
                tr("Discard ALL uncommitted changes and reset HEAD to %1 (%2)?")
                    .arg(c.shortOid, c.summary),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
            == QMessageBox::Yes) {
            m_git->resetToCommit(c.oid, LtxGitManager::ResetMode::Hard);
        }
    } else if (chosen == actBisectGood) {
        m_bisectGoodEdit->setText(c.oid);
        m_tabs->setCurrentIndex(3);
    } else if (chosen == actBisectBad) {
        m_bisectBadEdit->setText(c.oid);
        m_tabs->setCurrentIndex(3);
    }
}

bool LtxHistoryDialog::offerSafetySnapshotBeforeRestore()
{
    if (m_status.stagedCount == 0 && m_status.unstagedCount == 0 && m_status.untrackedCount == 0) {
        return true;
    }

    const QMessageBox::StandardButton choice = QMessageBox::question(
        this,
        tr("Save Safety Snapshot?"),
        tr("Your working tree has uncommitted changes.\n"
            "Create an automatic safety snapshot before restoring?"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
        QMessageBox::Yes);

    if (choice == QMessageBox::Cancel) {
        return false;
    }

    if (choice == QMessageBox::Yes && m_git) {
        emit saveDirtyBuffersRequested();
        m_git->createAutoSnapshot(QStringLiteral("Before restore"));
    }
    return true;
}

void LtxHistoryDialog::onRestoreSelectedFile()
{
    const QString oid = selectedCommitOid();
    const QString rel = selectedHistoryRelPath();
    if (!m_git || oid.isEmpty() || rel.isEmpty()) {
        return;
    }

    if (!offerSafetySnapshotBeforeRestore()) {
        return;
    }

    m_git->restoreFiles({rel}, oid);
}

void LtxHistoryDialog::onRestoreEntireSnapshot()
{
    const LtxGitCommit c = selectedCommit();
    if (!m_git || c.oid.isEmpty()) {
        return;
    }

    if (m_commitFiles.isEmpty()) {
        return;
    }

    if (!offerSafetySnapshotBeforeRestore()) {
        return;
    }

    QStringList paths;
    paths.reserve(m_commitFiles.size());
    for (const LtxGitDiffFileEntry &f : std::as_const(m_commitFiles)) {
        paths.append(f.relPath);
    }

    m_git->restoreFiles(paths, c.oid);
}

void LtxHistoryDialog::onStatusUpdated(const LtxGitStatusSummary &summary)
{
    m_status = summary;
    onRepositoryChanged(summary.repo);

    m_conflictBar->setVisible(summary.conflictCount > 0);
    m_changesTable->setRowCount(summary.files.size());

    for (int i = 0; i < summary.files.size(); ++i) {
        const LtxGitFileStatus &fs = summary.files.at(i);
        auto *idxItem = new QTableWidgetItem(fs.indexState);
        auto *wtItem = new QTableWidgetItem(fs.conflicted ? tr("CONFLICT") : fs.worktreeState);
        auto *pathItem = new QTableWidgetItem(fs.relPath);
        pathItem->setData(Qt::UserRole, fs.relPath);
        if (fs.conflicted) {
            wtItem->setForeground(QColor(0xE5, 0x39, 0x35));
        }

        m_changesTable->setItem(i, 0, idxItem);
        m_changesTable->setItem(i, 1, wtItem);
        m_changesTable->setItem(i, 2, pathItem);
    }

    m_footerStatus->setText(
        tr("Staged: %1  |  Modified: %2  |  Untracked: %3  |  Conflicts: %4")
            .arg(summary.stagedCount)
            .arg(summary.unstagedCount)
            .arg(summary.untrackedCount)
            .arg(summary.conflictCount));
}

QStringList LtxHistoryDialog::selectedChangeRelPaths() const
{
    QStringList out;
    for (const QTableWidgetItem *item : m_changesTable->selectedItems()) {
        if (item->column() == 2) {
            const QString p = item->data(Qt::UserRole).toString();
            if (!p.isEmpty() && !out.contains(p)) {
                out.append(p);
            }
        }
    }

    return out;
}

void LtxHistoryDialog::onWorkingFileSelected()
{
    const QStringList paths = selectedChangeRelPaths();
    if (paths.isEmpty()) {
        m_changesDiffView->clear();
        return;
    }

    requestWorkingDiff(paths.first());
}

void LtxHistoryDialog::requestWorkingDiff(const QString &relPath)
{
    if (!m_git || relPath.isEmpty()) {
        return;
    }

    LtxGitFileStatus fs;
    for (const LtxGitFileStatus &item : std::as_const(m_status.files)) {
        if (item.relPath == relPath) {
            fs = item;
            break;
        }
    }

    m_diffsTargetChangesTab = true;
    const QString headOid = m_repoInfo.isUnborn ? QString() : m_repoInfo.headOid;

    if (fs.staged && !fs.unstaged) {
        m_git->computeDiff(
            headOid.isEmpty() ? LtxGitManager::DiffSide::Empty : LtxGitManager::DiffSide::CommitOid,
            headOid,
            LtxGitManager::DiffSide::Index,
            QString(),
            relPath);
    } else if (fs.worktreeState == QLatin1String("Untracked")) {
        m_git->computeDiff(
            LtxGitManager::DiffSide::Empty,
            QString(),
            LtxGitManager::DiffSide::Workdir,
            QString(),
            relPath);
    } else {
        m_git->computeDiff(
            fs.staged ? LtxGitManager::DiffSide::Index
                      : (headOid.isEmpty() ? LtxGitManager::DiffSide::Empty : LtxGitManager::DiffSide::CommitOid),
            fs.staged ? QString() : headOid,
            LtxGitManager::DiffSide::Workdir,
            QString(),
            relPath);
    }
}

void LtxHistoryDialog::onStageSelected()
{
    const QStringList paths = selectedChangeRelPaths();
    if (m_git && !paths.isEmpty()) {
        m_git->stageFiles(paths);
    }
}

void LtxHistoryDialog::onUnstageSelected()
{
    const QStringList paths = selectedChangeRelPaths();
    if (m_git && !paths.isEmpty()) {
        m_git->unstageFiles(paths);
    }
}

void LtxHistoryDialog::onRestoreWorktreeSelected()
{
    const QStringList paths = selectedChangeRelPaths();
    if (!m_git || paths.isEmpty()) {
        return;
    }

    if (QMessageBox::question(
            this, tr("Discard Working Changes"),
            tr("Restore %1 file(s) from HEAD/Index and discard local modifications?")
                .arg(paths.size()))
        != QMessageBox::Yes) {
        return;
    }

    m_git->restoreFiles(paths);
}

void LtxHistoryDialog::onRemoveSelected()
{
    const QStringList paths = selectedChangeRelPaths();
    if (!m_git || paths.isEmpty()) {
        return;
    }

    QMessageBox msg(this);
    msg.setWindowTitle(tr("Remove from Git"));
    msg.setText(tr("Remove %1 selected file(s):").arg(paths.size()));
    QPushButton *btnIndexOnly = msg.addButton(tr("Untrack Only (keep on disk)"), QMessageBox::AcceptRole);
    QPushButton *btnBoth = msg.addButton(tr("Delete from Disk & Index"), QMessageBox::DestructiveRole);
    msg.addButton(QMessageBox::Cancel);
    msg.exec();

    if (msg.clickedButton() == btnIndexOnly) {
        m_git->removeFiles(paths, true);
    } else if (msg.clickedButton() == btnBoth) {
        m_git->removeFiles(paths, false);
    }
}

void LtxHistoryDialog::onMoveSelected()
{
    const QStringList paths = selectedChangeRelPaths();
    if (!m_git || paths.isEmpty()) {
        return;
    }

    const QString oldRel = paths.first();
    bool ok = false;
    const QString newRel = QInputDialog::getText(
        this, tr("Move / Rename File"), tr("New relative path:"),
        QLineEdit::Normal, oldRel, &ok);
    if (ok && !newRel.trimmed().isEmpty() && newRel.trimmed() != oldRel) {
        m_git->moveFile(oldRel, newRel.trimmed());
    }
}

void LtxHistoryDialog::onResolveConflict(LtxGitManager::ConflictChoice choice)
{
    const QStringList paths = selectedChangeRelPaths();
    if (!m_git || paths.isEmpty()) {
        return;
    }

    for (const QString &p : paths) {
        m_git->resolveConflict(p, choice);
    }
}

void LtxHistoryDialog::onCommitClicked(bool stageAllFirst)
{
    const QString msg = m_commitMsgEdit->toPlainText().trimmed();
    if (!m_git || msg.isEmpty()) {
        QMessageBox::information(this, tr("Commit Message Required"),
            tr("Please enter a commit message."));
        return;
    }

    emit saveDirtyBuffersRequested();
    m_git->createCommit(msg, stageAllFirst, m_commitTagEdit->text().trimmed());
    m_commitMsgEdit->clear();
    m_commitTagEdit->clear();
}

void LtxHistoryDialog::onRefsLoaded(const QList<LtxGitBranchInfo> &branches, const QList<LtxGitTagInfo> &tags)
{
    const QString prevFilter = m_refFilterCombo->currentData().toString();
    m_refFilterCombo->blockSignals(true);
    m_refFilterCombo->clear();
    m_refFilterCombo->addItem(tr("Current Branch (HEAD)"), QString());
    m_refFilterCombo->addItem(tr("All Branches & Tags"), QStringLiteral("*"));
    for (const LtxGitBranchInfo &b : branches) {
        m_refFilterCombo->addItem(tr("Branch: %1").arg(b.name), QStringLiteral("refs/heads/") + b.name);
    }

    const int restoreIdx = m_refFilterCombo->findData(prevFilter);
    if (restoreIdx >= 0) {
        m_refFilterCombo->setCurrentIndex(restoreIdx);
    }

    m_refFilterCombo->blockSignals(false);

    m_branchTable->setRowCount(branches.size());
    for (int i = 0; i < branches.size(); ++i) {
        const LtxGitBranchInfo &b = branches.at(i);
        auto *nameItem = new QTableWidgetItem(b.name);
        if (b.isCurrent) {
            QFont f = nameItem->font();
            f.setBold(true);
            nameItem->setFont(f);
        }

        m_branchTable->setItem(i, 0, nameItem);
        m_branchTable->setItem(i, 1, new QTableWidgetItem(b.targetOid.left(7)));
        m_branchTable->setItem(i, 2, new QTableWidgetItem(b.isCurrent ? tr("HEAD") : QString()));
    }

    m_tagTable->setRowCount(tags.size());
    for (int i = 0; i < tags.size(); ++i) {
        const LtxGitTagInfo &t = tags.at(i);
        m_tagTable->setItem(i, 0, new QTableWidgetItem(t.name));
        m_tagTable->setItem(i, 1, new QTableWidgetItem(t.targetOid.left(7)));
        m_tagTable->setItem(i, 2, new QTableWidgetItem(t.message));
    }
}

QString LtxHistoryDialog::selectedBranchName() const
{
    const int row = m_branchTable->currentRow();
    if (row < 0) return QString();
    QTableWidgetItem *item = m_branchTable->item(row, 0);
    return item ? item->text() : QString();
}

QString LtxHistoryDialog::selectedTagName() const
{
    const int row = m_tagTable->currentRow();
    if (row < 0) return QString();
    QTableWidgetItem *item = m_tagTable->item(row, 0);
    return item ? item->text() : QString();
}

void LtxHistoryDialog::onCreateBranch()
{
    if (!m_git) return;
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Create Branch"), tr("New branch name:"), QLineEdit::Normal, QString(), &ok);

    if (ok && !name.trimmed().isEmpty()) {
        m_git->createBranch(name.trimmed(), QString(), true);
    }
}

void LtxHistoryDialog::onSwitchBranch(bool force)
{
    const QString b = selectedBranchName();
    if (!m_git || b.isEmpty()) return;
    if (force && QMessageBox::warning(
        this, tr("Force Switch Branch"),
        tr("Force-switching to '%1' will overwrite conflicting uncommitted changes. Continue?").arg(b),
        QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }

    m_git->switchBranch(b, force);
}

void LtxHistoryDialog::onRenameBranch()
{
    const QString oldName = selectedBranchName();
    if (!m_git || oldName.isEmpty()) return;
    bool ok = false;
    const QString newName = QInputDialog::getText(
        this, tr("Rename Branch"), tr("New name for '%1':").arg(oldName),
        QLineEdit::Normal, oldName, &ok);

    if (ok && !newName.trimmed().isEmpty()) {
        m_git->renameBranch(oldName, newName.trimmed());
    }
}

void LtxHistoryDialog::onDeleteBranch()
{
    const QString b = selectedBranchName();
    if (!m_git || b.isEmpty()) return;
    if (QMessageBox::question(this, tr("Delete Branch"), tr("Delete local branch '%1'?").arg(b))
        == QMessageBox::Yes) {
        m_git->deleteBranch(b);
    }
}

void LtxHistoryDialog::onMergeBranch()
{
    const QString b = selectedBranchName();
    if (!m_git || b.isEmpty()) return;
    m_git->mergeBranch(b);
}

void LtxHistoryDialog::onRebaseBranch()
{
    const QString b = selectedBranchName();
    if (!m_git || b.isEmpty()) return;
    m_git->rebaseOnto(b);
}

void LtxHistoryDialog::onCreateTag()
{
    if (!m_git) return;
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Create Tag"), tr("Tag name (at HEAD):"), QLineEdit::Normal, QString(), &ok);

    if (ok && !name.trimmed().isEmpty()) {
        m_git->createTag(name.trimmed());
    }
}

void LtxHistoryDialog::onDeleteTag()
{
    const QString t = selectedTagName();
    if (!m_git || t.isEmpty()) return;
    if (QMessageBox::question(this, tr("Delete Tag"), tr("Delete tag '%1'?").arg(t))
        == QMessageBox::Yes) {
        m_git->deleteTag(t);
    }
}

void LtxHistoryDialog::onRunGrep()
{
    const QString pat = m_grepEdit->text();
    if (!m_git || pat.isEmpty()) {
        return;
    }

    m_grepTree->clear();
    m_git->grepRepository(pat, QString(), m_chkGrepCase->isChecked(), m_chkGrepRegex->isChecked());
}

void LtxHistoryDialog::onGrepFinished(const QList<LtxGitGrepHit> &hits)
{
    m_grepTree->clear();
    QHash<QString, QTreeWidgetItem *> fileNodes;

    for (const LtxGitGrepHit &h : hits) {
        QTreeWidgetItem *parent = fileNodes.value(h.relPath, nullptr);
        if (!parent) {
            parent = new QTreeWidgetItem(m_grepTree);
            parent->setText(0, h.relPath);
            QFont f = parent->font(0);
            f.setBold(true);
            parent->setFont(0, f);
            parent->setExpanded(true);
            fileNodes.insert(h.relPath, parent);
        }

        auto *child = new QTreeWidgetItem(parent);
        child->setText(0, QStringLiteral("Ln %1, Col %2:  %3")
            .arg(h.line0 + 1)
            .arg(h.col0 + 1)
            .arg(h.preview));
        child->setData(0, Qt::UserRole, h.relPath);
        child->setData(0, Qt::UserRole + 1, h.line0);
        child->setData(0, Qt::UserRole + 2, h.col0);
    }

    m_footerStatus->setText(tr("Grep found %1 matches in %2 files")
        .arg(hits.size())
        .arg(fileNodes.size()));
}

void LtxHistoryDialog::onGrepItemActivated(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!item || m_repoInfo.workDir.isEmpty()) {
        return;
    }

    const QString relPath = item->data(0, Qt::UserRole).toString();
    if (relPath.isEmpty()) {
        return;
    }

    const int line0 = item->data(0, Qt::UserRole + 1).toInt();
    const int col0 = item->data(0, Qt::UserRole + 2).toInt();
    const QString absPath = QDir(m_repoInfo.workDir).filePath(relPath);
    if (QFileInfo::exists(absPath)) {
        emit openFileRequested(absPath, line0, col0);
    }
}

void LtxHistoryDialog::onStartBisect()
{
    if (!m_git) return;
    const QString good = m_bisectGoodEdit->text().trimmed();
    const QString bad = m_bisectBadEdit->text().trimmed().isEmpty()
        ? m_repoInfo.headOid
        : m_bisectBadEdit->text().trimmed();
    if (good.isEmpty() || bad.isEmpty()) {
        QMessageBox::information(this, tr("Bisect"),
            tr("Specify both a good commit hash and a bad commit hash."));
        return;
    }
    m_git->startBisect(good, bad);
}

void LtxHistoryDialog::onBisectUpdated(const LtxGitBisectState &state)
{
    m_btnBisectGood->setEnabled(state.active && !state.finished);
    m_btnBisectBad->setEnabled(state.active && !state.finished);
    m_btnBisectReset->setEnabled(state.active);

    if (!state.active) {
        m_bisectStatusLabel->setText(tr("Not bisecting"));
        return;
    }
    if (state.finished) {
        m_bisectStatusLabel->setText(
            tr("First bad commit found: %1\nClick Reset to return to your original branch.")
                .arg(state.culpritOid.left(10)));
        return;
    }
    m_bisectStatusLabel->setText(
        tr("Testing commit %1 (~%2 steps remaining, %3 candidates).\n"
           "Test your project, then mark Good or Bad.")
            .arg(state.currentTestOid.left(10))
            .arg(state.estimatedSteps)
            .arg(state.remainingOids.size()));
}

void LtxHistoryDialog::onGitignoreLoaded(bool exists, bool ignoresAux, bool ignoresPdf, const QStringList &lines)
{
    Q_UNUSED(exists);
    m_chkIgnoreAux->setChecked(ignoresAux);
    m_chkIgnorePdf->setChecked(ignoresPdf);
    m_gitignoreList->clear();
    m_gitignoreList->addItems(lines);
}

void LtxHistoryDialog::onSaveIdentity()
{
    DEF_SETTINGS;
    SET_SETTINGS("Git/AuthorName", m_authorNameEdit->text().trimmed());
    SET_SETTINGS("Git/AuthorEmail", m_authorEmailEdit->text().trimmed());
    m_footerStatus->setText(tr("Saved local Git author identity"));
}

LTX_END_NAMESPACE
