#include <QComboBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <models/LtxFileModel>
#include <widgets/LtxFileTree>
#include <widgets/LtxOutlineTree>
#include <widgets/LtxSidebar>

LTX_NAMESPACE

/*!
    \class LtxSidebar
    \inmodule TeXnical
    \brief Hosts the project file browser and synchronized file outline.

    LtxSidebar is a vertical QSplitter containing a multi-project switcher and
    per-project \l LtxFileTree instances in the upper pane, paired with a shared
    \l LtxOutlineTree in the lower pane.
*/

/*!
    \fn void LtxSidebar::fileOpenRequested(const QString &filePath)

    This signal is emitted when the user requests to open \a filePath from any
    project file tree.
*/

/*!
    \fn void LtxSidebar::setMainTexRequested(const QString &filePath)

    This signal is emitted when the user chooses to mark \a filePath as the
    main \c .tex file.
*/

/*!
    \fn void LtxSidebar::directoryDropped(const QString &dirPath)

    This signal is emitted when a local directory at \a dirPath is dropped onto
    a project file tree.
*/

/*!
    \fn void LtxSidebar::fileRemoved(const QString &filePath)

    This signal is emitted after \a filePath is removed from disk via a project
    file tree.
*/

/*!
    \fn void LtxSidebar::fileRenamed(const QString &oldPath, const QString &newPath)

    This signal is emitted when a file or folder is renamed from \a oldPath to
    \a newPath.
*/

/*!
    \fn void LtxSidebar::newFileRequested()

    This signal is emitted when the user clicks the \gui {+ File} header button.
*/

/*!
    \fn void LtxSidebar::openFolderRequested()

    This signal is emitted when the user clicks the \gui Folder header button.
*/

/*!
    \fn void LtxSidebar::closeProjectRequested(const QString &dirPath)

    This signal is emitted when the user clicks the close button for the active
    project at \a dirPath.
*/

/*!
    \fn void LtxSidebar::activeProjectChanged(const QString &dirPath)

    This signal is emitted when the active project changes to \a dirPath, or an
    empty string when no project remains open.
*/

/*!
    \fn void LtxSidebar::jumpToLineRequested(int line)

    This signal is emitted when the user activates an entry targeting 0-based
    editor \a line in the outline tree.
*/

/*!
    Constructs an LtxSidebar with the given \a parent and non-collapsible
    child panes.
*/
LtxSidebar::LtxSidebar(QWidget *parent)
    : QSplitter(Qt::Vertical, parent)
{
    setObjectName("sidebar");
    setChildrenCollapsible(false);

    setupUi();
    connectSignals();
}

/*!
    Opens the project directory at \a dirPath in the sidebar, activating its
    existing tab if already open or creating a new \l LtxFileTree otherwise.

    If \a mainTexFile is non-empty, sets it as the highlighted main TeX file in
    that project's \l LtxFileModel. Does nothing if \a dirPath does not exist or
    is not a directory.
*/
void LtxSidebar::openProject(const QString &dirPath, const QString &mainTexFile)
{
    const QFileInfo info(dirPath);
    if (!info.exists() || !info.isDir()) {
        return;
    }

    const QString absDir = info.absoluteFilePath();
    const int existing = findProjectIndex(absDir);
    if (existing >= 0) {
        m_projectCombo->setCurrentIndex(existing);

        if (!mainTexFile.isEmpty()) {
            if (LtxFileTree *tree = currentFileTree()) {
                tree->fileModel()->setMainTexFile(mainTexFile);
            }
        }

        return;
    }

    LtxFileTree *tree = new LtxFileTree(m_treeStack);
    tree->setProjectDirectory(absDir);
    if (!mainTexFile.isEmpty()) {
        tree->fileModel()->setMainTexFile(mainTexFile);
    }

    connect(tree, &LtxFileTree::fileOpenRequested,
            this, &LtxSidebar::fileOpenRequested);
    connect(tree, &LtxFileTree::setMainTexRequested,
            this, &LtxSidebar::setMainTexRequested);
    connect(tree, &LtxFileTree::directoryDropped,
            this, &LtxSidebar::directoryDropped);
    connect(tree, &LtxFileTree::fileRemoved,
            this, &LtxSidebar::fileRemoved);
    connect(tree, &LtxFileTree::fileRenamed,
            this, &LtxSidebar::fileRenamed);

    const int stackIdx = m_treeStack->addWidget(tree);
    m_projectCombo->addItem(info.fileName(), absDir);
    m_projectCombo->setItemData(m_projectCombo->count() - 1, absDir, Qt::ToolTipRole);
    m_projectCombo->setCurrentIndex(m_projectCombo->count() - 1);
    m_treeStack->setCurrentIndex(stackIdx);

    m_projectCombo->setEnabled(true);
    m_btnCloseProject->setEnabled(true);
}

/*!
    Closes the currently selected project, removes and deletes its
    \l LtxFileTree, clears the outline if no projects remain, and emits
    \l activeProjectChanged().
*/
void LtxSidebar::closeCurrentProject()
{
    const int idx = m_projectCombo->currentIndex();
    if (idx < 0) {
        return;
    }

    LtxFileTree *tree = qobject_cast<LtxFileTree *>(m_treeStack->widget(idx));
    m_projectCombo->removeItem(idx);
    if (tree) {
        m_treeStack->removeWidget(tree);
        delete tree;
    }

    const bool hasAny = (m_projectCombo->count() > 0);
    m_projectCombo->setEnabled(hasAny);
    m_btnCloseProject->setEnabled(hasAny);
    if (!hasAny) {
        m_outlineTree->clear();
    }

    emit activeProjectChanged(currentProjectDirectory());
}

/*!
    Closes all open projects, clears the project switcher and outline tree, and
    emits \l activeProjectChanged() with an empty path.
*/
void LtxSidebar::closeAllProjects()
{
    m_projectCombo->blockSignals(true);
    m_projectCombo->clear();
    m_projectCombo->setEnabled(false);
    m_btnCloseProject->setEnabled(false);
    m_projectCombo->blockSignals(false);

    while (m_treeStack->count() > 0) {
        QWidget *w = m_treeStack->widget(0);
        m_treeStack->removeWidget(w);
        delete w;
    }

    m_outlineTree->clear();
    emit activeProjectChanged(QString());
}

/*!
    Returns the \l LtxFileTree for the currently selected project, or
    \c nullptr if no project is open.
*/
LtxFileTree *LtxSidebar::currentFileTree() const
{
    return qobject_cast<LtxFileTree *>(m_treeStack->currentWidget());
}

/*!
    Returns the \l LtxFileTree whose project directory contains \a path, or
    falls back to \l currentFileTree() if none matches.
*/
LtxFileTree *LtxSidebar::fileTreeForPath(const QString &path) const
{
    const QString absPath = QFileInfo(path).absoluteFilePath();

    for (int i = 0; i < m_treeStack->count(); ++i) {
        LtxFileTree *tree = qobject_cast<LtxFileTree *>(m_treeStack->widget(i));
        if (tree && absPath.startsWith(tree->projectDirectory() + "/")) {
            return tree;
        }
    }

    return currentFileTree();
}

/*!
    Returns the shared \l LtxOutlineTree displayed in the lower pane.
*/
LtxOutlineTree *LtxSidebar::outlineTree() const
{
    return m_outlineTree;
}

/*!
    Returns the absolute path of the currently selected project directory, or
    an empty string if no project is open.
*/
QString LtxSidebar::currentProjectDirectory() const
{
    const int idx = m_projectCombo->currentIndex();

    if (idx < 0) {
        return QString();
    }

    return m_projectCombo->itemData(idx, Qt::UserRole).toString();
}

void LtxSidebar::setupUi()
{
    QWidget *filesPane = new QWidget(this);
    QVBoxLayout *filesLayout = new QVBoxLayout(filesPane);
    filesLayout->setContentsMargins(4, 4, 4, 4);
    filesLayout->setSpacing(4);

    QHBoxLayout *filesHeader = new QHBoxLayout();
    QLabel *filesTitle = new QLabel(tr("Project Files"), filesPane);
    QFont boldFont = filesTitle->font();
    boldFont.setBold(true);
    filesTitle->setFont(boldFont);

    m_btnNewFile = new QPushButton(tr("+ File"), filesPane);
    m_btnNewFile->setFlat(true);
    m_btnOpenFolder = new QPushButton(tr("Folder"), filesPane);
    m_btnOpenFolder->setFlat(true);
    m_btnCloseProject = new QPushButton(tr("×"), filesPane);
    m_btnCloseProject->setFlat(true);
    m_btnCloseProject->setFixedWidth(24);
    m_btnCloseProject->setToolTip(tr("Close Active Project"));
    m_btnCloseProject->setEnabled(false);

    filesHeader->addWidget(filesTitle);
    filesHeader->addStretch();
    filesHeader->addWidget(m_btnNewFile);
    filesHeader->addWidget(m_btnOpenFolder);
    filesHeader->addWidget(m_btnCloseProject);

    m_projectCombo = new QComboBox(filesPane);
    m_projectCombo->setEnabled(false);
    m_projectCombo->setPlaceholderText(tr("No open project"));

    m_treeStack = new QStackedWidget(filesPane);

    filesLayout->addLayout(filesHeader);
    filesLayout->addWidget(m_projectCombo);
    filesLayout->addWidget(m_treeStack);

    // --- Bottom: File Outline ---
    QWidget *outlinePane = new QWidget(this);
    QVBoxLayout *outlineLayout = new QVBoxLayout(outlinePane);
    outlineLayout->setContentsMargins(4, 4, 4, 4);
    outlineLayout->setSpacing(4);

    QLabel *outlineTitle = new QLabel(tr("File Outline"), outlinePane);
    outlineTitle->setFont(boldFont);

    m_outlineTree = new LtxOutlineTree(outlinePane);

    outlineLayout->addWidget(outlineTitle);
    outlineLayout->addWidget(m_outlineTree);

    addWidget(filesPane);
    addWidget(outlinePane);
    setStretchFactor(0, 3);
    setStretchFactor(1, 2);
}

void LtxSidebar::connectSignals()
{
    connect(m_btnNewFile, &QPushButton::clicked,
            this, &LtxSidebar::newFileRequested);
    connect(m_btnOpenFolder, &QPushButton::clicked,
            this, &LtxSidebar::openFolderRequested);
    connect(m_btnCloseProject, &QPushButton::clicked,
            this, &LtxSidebar::onCloseProjectClicked);
    connect(m_projectCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &LtxSidebar::onProjectComboChanged);

    connect(m_outlineTree, &LtxOutlineTree::jumpToLineRequested,
            this, &LtxSidebar::jumpToLineRequested);
}

int LtxSidebar::findProjectIndex(const QString &dirPath) const
{
    for (int i = 0; i < m_projectCombo->count(); ++i) {
        if (m_projectCombo->itemData(i, Qt::UserRole).toString() == dirPath) {
            return i;
        }
    }
    return -1;
}

void LtxSidebar::onProjectComboChanged(int index)
{
    if (index >= 0 && index < m_treeStack->count()) {
        m_treeStack->setCurrentIndex(index);
    }
    emit activeProjectChanged(currentProjectDirectory());
}

void LtxSidebar::onCloseProjectClicked()
{
    const QString dirPath = currentProjectDirectory();
    if (!dirPath.isEmpty()) {
        emit closeProjectRequested(dirPath);
    }
}

LTX_END_NAMESPACE
