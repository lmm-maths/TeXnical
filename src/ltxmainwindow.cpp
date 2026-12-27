#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QWhatsThis>

#include <compile/LtxCompiler>
#include <compile/LtxLogParser>
#include <compile/LtxPackageManager>
#include <compile/LtxSyncTex>
#include <compile/LtxTexLiveManager>
#include <dialogs/LtxAboutDialog>
#include <dialogs/LtxCommandRefDialog>
#include <dialogs/LtxFigureWizardDialog>
#include <dialogs/LtxHistoryDialog>
#include <dialogs/LtxLicenseDialog>
#include <dialogs/LtxPackageDialog>
#include <dialogs/LtxPreferencesDialog>
#include <dialogs/LtxSpellcheckDialog>
#include <dialogs/LtxTableWizardDialog>
#include <dialogs/LtxTemplateDialog>
#include <dialogs/LtxTexLiveManagerDialog>
#include <dialogs/LtxTikzWizardDialog>
#include <editor/LtxEditor>
#include <editor/LtxSpellchecker>
#include <git/LtxGitManager>
#include <indexer/LtxProjectIndexer>
#include <models/LtxFileModel>
#include <widgets/LtxFileTree>
#include <widgets/LtxFindBar>
#include <widgets/LtxLogDrawer>
#include <widgets/LtxMenuBar>
#include <widgets/LtxOutlineTree>
#include <widgets/LtxPdfPane>
#include <widgets/LtxPdfView>
#include <widgets/LtxSidebar>
#include <widgets/LtxStackedWidget>
#include <widgets/LtxStatusBar>
#include <widgets/LtxTabWidget>
#include <widgets/LtxWelcomeWidget>
#include <widgets/LtxCommandPalette>
#include <widgets/LtxSymbolDrawer>
#include <LtxMainWindow>

LTX_NAMESPACE

/*!
    \class LtxMainWindow
    \inmodule TeXnical
    \brief Provides the primary three-pane IDE window for TeXnical.

    LtxMainWindow coordinates the project sidebar (\l LtxSidebar), optional
    symbol drawer (\l LtxSymbolDrawer), tabbed editor stack
    (\l LtxStackedWidget) with inline find bar (\l LtxFindBar), log and project
    search drawer (\l LtxLogDrawer), and PDF preview pane (\l LtxPdfPane). It
    also integrates compilation (\l LtxCompiler), automatic package
    installation (\l LtxPackageManager), local Git tracking (\l LtxGitManager),
    per-project indexing (\l LtxProjectIndexer), session persistence, external
    file watching, the command palette (\l LtxCommandPalette), and wizard
    dialogs.
*/

static void getTargetLineRange(LtxEditor *ed, bool wholeDocIfNoSelection, int &firstLine, int &lastLine)
{
    if (!ed->hasSelectedText()) {
        if (wholeDocIfNoSelection) {
            firstLine = 0;
            lastLine = ed->lines() - 1;
        } else {
            int col = 0;
            ed->getCursorPosition(&firstLine, &col);
            lastLine = firstLine;
        }

        return;
    }

    int l1 = 0, i1 = 0, l2 = 0, i2 = 0;
    ed->getSelection(&l1, &i1, &l2, &i2);
    if (l2 < l1 || (l2 == l1 && i2 < i1)) {
        qSwap(l1, l2);
        qSwap(i1, i2);
    }

    if (i2 == 0 && l2 > l1) {
        --l2;
    }

    firstLine = l1;
    lastLine = l2;
}

/*!
    Constructs an LtxMainWindow with the given \a parent.

    Initializes all UI panes, background services, menu shortcuts, external
    file watching, and debounced session persistence. When
    \a skipSessionRestore is \c false, restores previously open projects, tabs,
    and unsaved buffer snapshots from application settings.
*/
LtxMainWindow::LtxMainWindow(bool skipSessionRestore, QWidget *parent)
    : QMainWindow(parent),
      m_noSession(skipSessionRestore)
{
    DEF_SETTINGS;

    setAcceptDrops(true);
    setAnimated(true);
    setDockNestingEnabled(true);
    setDockOptions(AllowTabbedDocks | GroupedDragging);
    setDocumentMode(true);
    setEnabled(true);
    setObjectName("mainWindow");
    setUnifiedTitleAndToolBarOnMac(true);
    setWindowTitle(tr("[*]TeXnical"));
    resize(1200, 800);

    qApp->installEventFilter(this);

    setupUi();

    {
        QSignalBlocker blocker(m_menuBar->T_S_I);
        m_menuBar->T_S_I->setChecked(GET_SETTINGS_WITH("Tools/InlineSpellcheck", bool, true));
    }

    m_compiler = new LtxCompiler(this);
    m_pkgManager = new LtxPackageManager(this);
    m_gitManager = new LtxGitManager(this);
    m_texLiveManager = new LtxTexLiveManager(this);

    {
        QSignalBlocker blocker(m_menuBar->T_V_A);
        m_menuBar->T_V_A->setChecked(GET_SETTINGS_WITH("Git/AutoSnapshotOnCompile", bool, false));
    }

    connectSignals();
    connectSignalsForRecent();

    LtxPreferencesDialog::applySavedShortcuts(m_menuBar);

    m_fileWatcher = new QFileSystemWatcher(this);
    connect(m_fileWatcher, &QFileSystemWatcher::fileChanged,
            this, &LtxMainWindow::onExternalFileChanged);

    m_sessionSaveTimer = new QTimer(this);
    m_sessionSaveTimer->setSingleShot(true);
    m_sessionSaveTimer->setInterval(1500);
    connect(m_sessionSaveTimer, &QTimer::timeout,
            this, &LtxMainWindow::saveSession);

    restoreSession(!skipSessionRestore);
    updateMenuAndTitle();
    m_menuBar->updateRecentProjects(GET_SETTINGS_WITH("Project/Recent", QStringList, QStringList()));
}

/*!
    Destroys the LtxMainWindow and removes its global application event filter.
*/
LtxMainWindow::~LtxMainWindow()
{
    qApp->removeEventFilter(this);
}

void LtxMainWindow::setupUi()
{
    m_menuBar = new LtxMenuBar(this);
    setMenuBar(m_menuBar);

    m_mainSplitter = new QSplitter(Qt::Horizontal, this);
    m_mainSplitter->setChildrenCollapsible(false);

    m_sidebar = new LtxSidebar(m_mainSplitter);

    m_symbolDrawer = new LtxSymbolDrawer(m_mainSplitter);
    m_symbolDrawer->hide();

    m_centerSplitter = new QSplitter(Qt::Vertical, m_mainSplitter);
    m_centerSplitter->setChildrenCollapsible(false);

    QWidget *editorHost = new QWidget(m_centerSplitter);
    QVBoxLayout *editorHostLayout = new QVBoxLayout(editorHost);
    editorHostLayout->setContentsMargins(0, 0, 0, 0);
    editorHostLayout->setSpacing(0);

    m_findBar = new LtxFindBar(editorHost);
    m_stackedWidget = new LtxStackedWidget(editorHost);
    m_tabWidget = nullptr;

    editorHostLayout->addWidget(m_findBar);
    editorHostLayout->addWidget(m_stackedWidget, 1);

    m_logDrawer = new LtxLogDrawer(m_centerSplitter);
    m_logDrawer->hide();

    m_centerSplitter->addWidget(editorHost);
    m_centerSplitter->addWidget(m_logDrawer);
    m_centerSplitter->setStretchFactor(0, 1);
    m_centerSplitter->setStretchFactor(1, 0);
    m_centerSplitter->setSizes({580, 180});

    m_pdfPane = new LtxPdfPane(m_mainSplitter);

    m_mainSplitter->addWidget(m_sidebar);
    m_mainSplitter->addWidget(m_symbolDrawer);
    m_mainSplitter->addWidget(m_centerSplitter);
    m_mainSplitter->addWidget(m_pdfPane);
    m_mainSplitter->setCollapsible(0, true);
    m_mainSplitter->setCollapsible(1, true);
    m_mainSplitter->setCollapsible(3, true);
    m_mainSplitter->setStretchFactor(0, 0);
    m_mainSplitter->setStretchFactor(1, 0);
    m_mainSplitter->setStretchFactor(2, 1);
    m_mainSplitter->setStretchFactor(3, 1);
    m_mainSplitter->setSizes({240, 230, 500, 460});

    setCentralWidget(m_mainSplitter);

    m_statusBar = new LtxStatusBar(this);
    setStatusBar(m_statusBar);

    m_sidebar->setWhatsThis(tr("Project files tree and live document structure outline."));
    m_stackedWidget->setWhatsThis(tr("Source editor tabs. Press F1 on any LaTeX command for reference."));
    m_pdfPane->setWhatsThis(tr("Built-in PDF preview. Ctrl+Click jumps back to the LaTeX source line."));
    m_logDrawer->setWhatsThis(tr("Parsed LaTeX errors/warnings, raw compiler log, and project search."));
}

//******* the signals have grown to be so disorganized and the labels are inaccurate
//*******     and thus the author gave up fixing it. Use the find action
//*******     belonging to whichever editor you're using to locate for code.
//******* this also applies to the rest of the private members of this file
void LtxMainWindow::connectSignals()
{
    // Welcome screen
    connect(m_stackedWidget->welcomeWidget(), &LtxWelcomeWidget::createProjectRequested,
            this, &LtxMainWindow::onAction_F_N);
    connect(m_stackedWidget->welcomeWidget(), &LtxWelcomeWidget::openProjectRequested,
            this, &LtxMainWindow::onAction_F_O);
    connect(m_stackedWidget->welcomeWidget(), &LtxWelcomeWidget::directoryDropped,
            this, &LtxMainWindow::onDirectoryDropped);
    connect(m_stackedWidget->welcomeWidget(), &LtxWelcomeWidget::filesDropped,
            this, &LtxMainWindow::onFilesDropped);
    connect(m_stackedWidget, &LtxStackedWidget::filesDropped,
            this, &LtxMainWindow::onFilesDropped);
    connect(m_stackedWidget, &LtxStackedWidget::tabCountChanged,
            this, &LtxMainWindow::onTabStateChanged);

    // Sidebar
    connect(m_sidebar, &LtxSidebar::newFileRequested,
            this, &LtxMainWindow::onAction_F_F);
    connect(m_sidebar, &LtxSidebar::openFolderRequested,
            this, &LtxMainWindow::onAction_F_O);
    connect(m_sidebar, &LtxSidebar::fileOpenRequested,
            this, &LtxMainWindow::onFileOpenRequested);
    connect(m_sidebar, &LtxSidebar::setMainTexRequested,
            this, &LtxMainWindow::onSetMainTexRequested);
    connect(m_sidebar, &LtxSidebar::directoryDropped,
            this, &LtxMainWindow::onDirectoryDropped);
    connect(m_sidebar, &LtxSidebar::activeProjectChanged,
            this, &LtxMainWindow::onActiveProjectChanged);
    connect(m_sidebar, &LtxSidebar::closeProjectRequested,
            this, &LtxMainWindow::onCloseProjectRequested);
    connect(m_sidebar, &LtxSidebar::fileRemoved, this, [this](const QString &filePath) {
        if (LtxTabWidget *tabs = m_stackedWidget->currentTabWidget()) {
            tabs->closeTabByPath(filePath);
        }

        const QString absPath = QFileInfo(filePath).absoluteFilePath();
        for (auto it = m_projectMainFiles.begin(); it != m_projectMainFiles.end(); ++it) {
            if (it.value() == absPath) {
                const QString fallback = detectMainTexFile(it.key());
                it.value() = fallback;
                if (LtxFileTree *tree = m_sidebar->fileTreeForPath(it.key())) {
                    tree->fileModel()->setMainTexFile(fallback);
                }

                if (it.key() == m_projectDir) {
                    m_mainTexFile = fallback;
                }
            }
        }
        updateMenuAndTitle();
    });

    connect(m_sidebar, &LtxSidebar::fileRenamed,
            this, &LtxMainWindow::onFileRenamed);

    // PDF & Log Drawer
    connect(m_pdfPane, &LtxPdfPane::recompileRequested,
            this, &LtxMainWindow::compileCurrentProject);
    connect(m_pdfPane, &LtxPdfPane::forwardSyncRequested,
            this, &LtxMainWindow::onForwardSyncRequested);
    connect(m_pdfPane->pdfView(), &LtxPdfView::inverseSyncRequested,
            this, &LtxMainWindow::onInverseSyncRequested);
    connect(m_logDrawer, &LtxLogDrawer::issueActivated,
            this, &LtxMainWindow::onLogIssueActivated);

    m_logDrawer->setOpenBuffersProvider([this]() {
        QHash<QString, QString> buffers;

        for (const QString &projDir : m_stackedWidget->projectDirectories()) {
            LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(projDir);
            if (!tabs) {
                continue;
            }

            for (int i = 0; i < tabs->count(); ++i) {
                if (LtxEditor *ed = tabs->editorAt(i)) {
                    if (!ed->filePath().isEmpty()) {
                        buffers.insert(QDir::cleanPath(ed->filePath()), ed->text());
                    }
                }
            }
        }

        return buffers;
    });

    connect(m_logDrawer, &LtxLogDrawer::searchMatchActivated,
            this, [this](const QString &filePath, int line0, int col0, int matchLen) {
                onNavigateToLocation(filePath, line0, col0);
                if (LtxEditor *ed = currentEditor()) {
                    const QString lineText = ed->text(line0);
                    const int startByte = lineText.left(qBound(0, col0, lineText.length())).toUtf8().size();
                    const int endByte = lineText.left(qBound(0, col0 + matchLen, lineText.length())).toUtf8().size();
                    const int lineStartPos = static_cast<int>(
                        ed->SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, line0));
                        ed->SendScintilla(QsciScintillaBase::SCI_SETSEL,
                            lineStartPos + startByte,
                            lineStartPos + endByte);
                }
            });

    connect(m_compiler, &LtxCompiler::compileStarted,
            this, &LtxMainWindow::onCompileStarted);
    connect(m_compiler, &LtxCompiler::outputReceived,
            this, &LtxMainWindow::onCompileOutput);
    connect(m_compiler, &LtxCompiler::compileFinished,
            this, &LtxMainWindow::onCompileFinished);
    connect(m_logDrawer, &LtxLogDrawer::installPackagesRequested,
            this, &LtxMainWindow::onInstallPackagesRequested);
    connect(m_logDrawer, &LtxLogDrawer::changePackageLocationRequested,
            this, &LtxMainWindow::onChangePackageLocationRequested);
    connect(m_pkgManager, &LtxPackageManager::installStarted,
            this, &LtxMainWindow::onPackageInstallStarted);
    connect(m_pkgManager, &LtxPackageManager::installOutput,
            this, &LtxMainWindow::onPackageInstallOutput);
    connect(m_pkgManager, &LtxPackageManager::installFinished,
            this, &LtxMainWindow::onPackageInstallFinished);

    // Tab widget
    connect(m_stackedWidget, &LtxStackedWidget::editorModificationChanged,
            this, &LtxMainWindow::setWindowModified);
    connect(m_stackedWidget, &LtxStackedWidget::editorTextChanged,
            this, &LtxMainWindow::scheduleSessionSave);
    connect(m_stackedWidget, &LtxStackedWidget::tabCountChanged,
            this, &LtxMainWindow::scheduleSessionSave);
    connect(m_stackedWidget, &LtxStackedWidget::editorOpened,
            this, &LtxMainWindow::watchFile);
    connect(m_stackedWidget, &LtxStackedWidget::editorClosed,
            this, &LtxMainWindow::unwatchFile);
    connect(m_stackedWidget, &LtxStackedWidget::saveEditorRequested,
            this, &LtxMainWindow::onAction_F_S_assistant);
    connect(m_stackedWidget, &LtxStackedWidget::currentEditorChanged,
            this, [this](LtxEditor *editor) {
                onTabStateChanged();
                m_findBar->setEditor(editor);
                m_sidebar->outlineTree()->setEditor(editor);
                m_statusBar->setWordCount(editor ? editor->wordCount() : -1);
                if (editor) {
                    editor->setProjectIndexer(m_projectIndexers.value(m_projectDir, nullptr));
                    connect(editor, &LtxEditor::navigateToLocation,
                            this, &LtxMainWindow::onNavigateToLocation,
                            Qt::UniqueConnection);
                    connect(editor, &LtxEditor::wordCountChanged,
                            this, &LtxMainWindow::onEditorWordCountChanged,
                            Qt::UniqueConnection);
                }
            });

    // Status
    connect(m_statusBar, &LtxStatusBar::sidebarToggled, this, [this](bool visible) {
        m_sidebar->setVisible(visible);
        QSignalBlocker blocker(m_menuBar->W_S);
        m_menuBar->W_S->setChecked(visible);
    });
    connect(m_stackedWidget, &LtxStackedWidget::cursorPositionChanged,
            m_statusBar, &LtxStatusBar::setCursorPosition);

    // &File actions
    connect(m_menuBar->F_N, &QAction::triggered, this, &LtxMainWindow::onAction_F_N);
    connect(m_menuBar->F_F, &QAction::triggered, this, &LtxMainWindow::onAction_F_F);
    connect(m_menuBar->F_O, &QAction::triggered, this, &LtxMainWindow::onAction_F_O);
    connect(m_menuBar->F_T, &QAction::triggered, this, &LtxMainWindow::onAction_F_T);
    connect(m_menuBar->F_R_C, &QAction::triggered, this, &LtxMainWindow::onAction_F_R_C);
    connect(m_menuBar->F_R_L, &QAction::triggered, this, &LtxMainWindow::onAction_F_R_L);
    connect(m_menuBar->F_S, &QAction::triggered, this, &LtxMainWindow::onAction_F_S);
    connect(m_menuBar->F_A, &QAction::triggered, this, &LtxMainWindow::onAction_F_A);
    connect(m_menuBar->F_L, &QAction::triggered, this, &LtxMainWindow::onAction_F_L);
    connect(m_menuBar->F_E, &QAction::triggered, this, &LtxMainWindow::onAction_F_E);
    connect(m_menuBar->F_M, &QAction::triggered, this, &LtxMainWindow::onAction_F_M);
    connect(m_menuBar->F_D_F, &QAction::triggered, this, &LtxMainWindow::onAction_F_D_F);
    connect(m_menuBar->F_D_T, &QAction::triggered, this, &LtxMainWindow::onAction_F_D_T);
    connect(m_menuBar->F_C, &QAction::triggered, this, &LtxMainWindow::onAction_F_C);
    connect(m_menuBar->F_H, &QAction::triggered, this, &LtxMainWindow::onAction_F_H);
    connect(m_menuBar->F_B, &QAction::triggered, this, &LtxMainWindow::onAction_F_B);
    connect(m_menuBar->F_P, &QAction::triggered, this, &LtxMainWindow::onAction_F_P);
    connect(m_menuBar->F_Q, &QAction::triggered, this, &LtxMainWindow::onAction_F_Q);

    // Edit
    auto bindEdit = [this](QAction *action, unsigned int msg) {
        connect(action, &QAction::triggered, this, [this, msg]() {
            routeEditAction(msg);
        });
    };

    bindEdit(m_menuBar->E_U, QsciScintillaBase::SCI_UNDO);
    bindEdit(m_menuBar->E_R, QsciScintillaBase::SCI_REDO);
    bindEdit(m_menuBar->E_T, QsciScintillaBase::SCI_CUT);
    bindEdit(m_menuBar->E_C, QsciScintillaBase::SCI_COPY);
    bindEdit(m_menuBar->E_P, QsciScintillaBase::SCI_PASTE);
    bindEdit(m_menuBar->E_A, QsciScintillaBase::SCI_SELECTALL);

    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *) {
        updateEditActionsForFocus();
    });

    connect(m_menuBar->E_O, &QAction::triggered, this, [this]() {
        if (m_projectDir.isEmpty()) {
            return;
        }

        QString seed;
        if (LtxEditor *ed = currentEditor()) {
            const QString sel = ed->selectedText();
            if (!sel.isEmpty() && !sel.contains(QLatin1Char('\n')) && !sel.contains(QLatin1Char('\r'))) {
                seed = sel;
            }
        }

        setLogDrawerVisible(true);
        m_logDrawer->focusProjectSearch(seed);
    });

    auto bindIndent = [this](QAction *action, bool increase) {
        connect(action, &QAction::triggered, this, [this, increase]() {
            LtxEditor *ed = currentEditor();
            if (!ed) {
                return;
            }

            int first = 0, last = 0;
            getTargetLineRange(ed, false, first, last);
            ed->beginUndoAction();
            for (int line = first; line <= last; ++line) {
                if (increase) {
                    ed->indent(line);
                } else {
                    ed->unindent(line);
                }
            }

            ed->endUndoAction();
        });
    };

    bindIndent(m_menuBar->E_I_I, true);
    bindIndent(m_menuBar->E_I_D, false);

    connect(m_menuBar->E_L_T, &QAction::triggered, this, [this]() {
        LtxEditor *ed = currentEditor();
        if (!ed) {
            return;
        }

        int first = 0, last = 0;
        getTargetLineRange(ed, true, first, last);

        ed->beginUndoAction();
        for (int line = first; line <= last; ++line) {
            const QString raw = ed->text(line);
            int contentEnd = raw.length();
            while (contentEnd > 0 && (raw.at(contentEnd - 1) == '\n' || raw.at(contentEnd - 1) == '\r')) {
                --contentEnd;
            }

            int trimEnd = contentEnd;
            while (trimEnd > 0 && (raw.at(trimEnd - 1) == ' ' || raw.at(trimEnd - 1) == '\t')) {
                --trimEnd;
            }

            if (trimEnd < contentEnd) {
                const int startPos = ed->positionFromLineIndex(line, trimEnd);
                const int endPos = ed->positionFromLineIndex(line, contentEnd);
                ed->SendScintilla(QsciScintillaBase::SCI_SETTARGETSTART, startPos);
                ed->SendScintilla(QsciScintillaBase::SCI_SETTARGETEND, endPos);
                ed->SendScintilla(QsciScintillaBase::SCI_REPLACETARGET, (int)0, "");
            }
        }
        ed->endUndoAction();
    });

    connect(m_menuBar->E_I_S, &QAction::triggered, this, [this]() {
        LtxEditor *ed = currentEditor();
        if (!ed) {
            return;
        }

        const int tabW = qMax(1, ed->tabWidth());
        int first = 0, last = 0;
        getTargetLineRange(ed, true, first, last);

        ed->beginUndoAction();
        for (int line = first; line <= last; ++line) {
            const QString raw = ed->text(line);
            int contentEnd = raw.length();
            while (contentEnd > 0 && (raw.at(contentEnd - 1) == '\n' || raw.at(contentEnd - 1) == '\r')) {
                --contentEnd;
            }

            const QString content = raw.left(contentEnd);
            if (!content.contains('\t')) {
                continue;
            }

            QString expanded;
            int col = 0;
            for (const QChar &ch : content) {
                if (ch == '\t') {
                    const int spaces = tabW - (col % tabW);
                    expanded.append(QString(spaces, ' '));
                    col += spaces;
                } else {
                    expanded.append(ch);
                    ++col;
                }
            }

            const QByteArray utf8 = expanded.toUtf8();
            const int startPos = ed->positionFromLineIndex(line, 0);
            const int endPos = ed->positionFromLineIndex(line, contentEnd);
            ed->SendScintilla(QsciScintillaBase::SCI_SETTARGETSTART, startPos);
            ed->SendScintilla(QsciScintillaBase::SCI_SETTARGETEND, endPos);
            ed->SendScintilla(QsciScintillaBase::SCI_REPLACETARGET, utf8.size(), utf8.constData());
        }
        ed->endUndoAction();
    });

    bindEdit(m_menuBar->E_L_D, QsciScintillaBase::SCI_LINEDUPLICATE);
    bindEdit(m_menuBar->E_L_L, QsciScintillaBase::SCI_LINEDELETE);
    bindEdit(m_menuBar->E_L_U, QsciScintillaBase::SCI_MOVESELECTEDLINESUP);
    bindEdit(m_menuBar->E_L_W, QsciScintillaBase::SCI_MOVESELECTEDLINESDOWN);
    bindEdit(m_menuBar->E_V,   QsciScintillaBase::SCI_EDITTOGGLEOVERTYPE);

    connect(m_menuBar->E_B, &QAction::triggered, this, [this]() {
        if (LtxEditor *ed = currentEditor()) {
            ed->moveToMatchingBrace();
        }
    });

    connect(m_menuBar->E_G, &QAction::triggered, this, [this]() {
        LtxEditor *ed = currentEditor();
        if (!ed) {
            return;
        }

        int curLine = 0;
        int curCol = 0;
        ed->getCursorPosition(&curLine, &curCol);

        bool ok = false;
        const int line = QInputDialog::getInt(
            this, tr("Go to Line"), tr("Line number (1–%1):").arg(ed->lines()),
            curLine + 1, 1, ed->lines(), 1, &ok
        );

        if (ok) {
            ed->setCursorPosition(line - 1, 0);
            ed->ensureLineVisible(line - 1);
            ed->setFocus();
        }
    });

    connect(m_menuBar->E_M, &QAction::triggered, this, &LtxMainWindow::onAction_E_M);

    // View
    connect(m_menuBar->V_F, &QAction::toggled, this, [this](bool checked) {
        if (checked) {
            showFullScreen();
        } else {
            showNormal();
        }
    });

    // Editor Zoom
    connect(m_menuBar->V_Z_I, &QAction::triggered, this, [this]() {
        if (LtxEditor *ed = currentEditor()) {
            ed->zoomIn();
        }
    });

    connect(m_menuBar->V_Z_O, &QAction::triggered, this, [this]() {
        if (LtxEditor *ed = currentEditor()) {
            ed->zoomOut();
        }
    });

    connect(m_menuBar->V_Z_R, &QAction::triggered, this, [this]() {
        if (LtxEditor *ed = currentEditor()) {
            ed->zoomTo(0);
        }
    });

    connect(m_menuBar->V_O_H, &QAction::triggered, this, [this]() {
        if (LtxEditor *ed = currentEditor()) {
            ed->foldHere();
        }
    });

    connect(m_menuBar->V_O_A, &QAction::triggered, this, [this]() {
        if (LtxEditor *ed = currentEditor()) {
            ed->foldAllLines();
        }
    });

    connect(m_menuBar->V_O_E, &QAction::triggered, this, [this]() {
        if (LtxEditor *ed = currentEditor()) {
            ed->expandAllLines();
        }
    });

    // PDF Zoom & Page Mode
    connect(m_menuBar->V_P_I, &QAction::triggered, m_pdfPane->pdfView(), &LtxPdfView::zoomInStep);
    connect(m_menuBar->V_P_O, &QAction::triggered, m_pdfPane->pdfView(), &LtxPdfView::zoomOutStep);
    connect(m_menuBar->V_P_W, &QAction::triggered, m_pdfPane->pdfView(), &LtxPdfView::setFitWidth);
    connect(m_menuBar->V_P_P, &QAction::triggered, m_pdfPane->pdfView(), &LtxPdfView::setFitPage);
    connect(m_menuBar->V_P_S, &QAction::triggered, this, [this]() {
        m_pdfPane->pdfView()->setPageMode(QPdfView::PageMode::SinglePage);
    });

    connect(m_menuBar->V_P_M, &QAction::triggered, this, [this]() {
        m_pdfPane->pdfView()->setPageMode(QPdfView::PageMode::MultiPage);
    });

    // Editor Display Toggles
    connect(m_menuBar->V_W, &QAction::toggled, this, [this](bool checked) {
        DEF_SETTINGS;
        SET_SETTINGS("Editor/WordWrap", checked);
        if (LtxEditor *ed = currentEditor()) {
            ed->setWrapMode(checked ? QsciScintilla::WrapWord : QsciScintilla::WrapNone);
        }
    });

    connect(m_menuBar->V_L, &QAction::toggled, this, [this](bool checked) {
        DEF_SETTINGS;
        SET_SETTINGS("Editor/LineNumbers", checked);
        if (LtxEditor *ed = currentEditor()) {
            ed->setMarginLineNumbers(0, checked);
            ed->setMarginWidth(0, checked ? QStringLiteral("00000") : QString());
        }
    });

    connect(m_menuBar->V_S, &QAction::toggled, this, [this](bool checked) {
        DEF_SETTINGS;
        SET_SETTINGS("Editor/Whitespace", checked);
        if (LtxEditor *ed = currentEditor()) {
            ed->setWhitespaceVisibility(checked ? QsciScintilla::WsVisible : QsciScintilla::WsInvisible);
        }
    });

    connect(m_menuBar->V_I, &QAction::toggled, this, [this](bool checked) {
        DEF_SETTINGS;
        SET_SETTINGS("Editor/IndentGuides", checked);
        if (LtxEditor *ed = currentEditor()) {
            ed->setIndentationGuides(checked);
        }
    });

    auto applyThemeMode = [this](LtxColorScheme::ThemeMode mode) {
        LtxColorScheme::saveModeToSettings(mode);
        LtxColorScheme::setUseCustomInSettings(false);
        const LtxColorScheme scheme = LtxColorScheme::effectiveScheme();
        for (const QString &projDir : m_stackedWidget->projectDirectories()) {
            LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(projDir);
            if (!tabs) {
                continue;
            }

            for (int i = 0; i < tabs->count(); ++i) {
                if (LtxEditor *ed = tabs->editorAt(i)) {
                    ed->applyColorScheme(scheme);
                }
            }
        }

        if (m_historyDialog) {
            m_historyDialog->applyColorScheme(scheme);
        }
    };

    connect(m_menuBar->V_T_L, &QAction::triggered, this, [applyThemeMode]() {
        applyThemeMode(LtxColorScheme::Light);
    });

    connect(m_menuBar->V_T_D, &QAction::triggered, this, [applyThemeMode]() {
        applyThemeMode(LtxColorScheme::Dark);
    });

    connect(m_menuBar->V_T_S, &QAction::triggered, this, [applyThemeMode]() {
        applyThemeMode(LtxColorScheme::System);
    });

    // Tools
    connect(m_menuBar->T_W, &QAction::triggered, this, &LtxMainWindow::onAction_T_W);
    connect(m_menuBar->T_S_I, &QAction::toggled, this, [this](bool checked) {
        DEF_SETTINGS;
        SET_SETTINGS("Tools/InlineSpellcheck", checked);
        for (const QString &projDir : m_stackedWidget->projectDirectories()) {
            if (LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(projDir)) {
                for (int i = 0; i < tabs->count(); ++i) {
                    if (LtxEditor *ed = tabs->editorAt(i)) {
                        ed->setInlineSpellcheckEnabled(checked);
                    }
                }
            }
        }
    });

    connect(m_menuBar->T_S_C, &QAction::triggered, this, [this]() {
        LtxEditor *ed = currentEditor();
        if (!ed) {
            return;
        }

        if (!LtxSpellChecker::instance().isLoaded()) {
            QMessageBox::warning(this, tr("No Dictionary Loaded"),
                tr("No Hunspell dictionary (.aff / .dic) was found."));
            return;
        }
        LtxSpellCheckDialog dlg(ed, this);
        dlg.exec();
    });

    connect(m_menuBar->T_S_S, &QAction::triggered, this, [this]() {
        const QStringList dicts = LtxSpellChecker::instance().availableDictionaries();
        if (dicts.isEmpty()) {
            QMessageBox::warning(this, tr("No Dictionaries Found"),
                tr("Place Hunspell .aff and .dic files in the dicts/ folder."));
            return;
        }

        const QString cur = LtxSpellChecker::instance().currentDictionary();
        const int curIdx = qMax(0, dicts.indexOf(cur));
        bool ok = false;
        const QString chosen = QInputDialog::getItem(
            this, tr("Select Dictionary"), tr("Spellcheck dictionary:"),
            dicts, curIdx, false, &ok
        );

        if (ok && !chosen.isEmpty()) {
            LtxSpellChecker::instance().loadDictionary(chosen);
        }
    });

    connect(m_menuBar->T_S_M, &QAction::triggered, this, [this]() {
        LtxUserDictDialog dlg(this);
        dlg.exec();
    });

    // Tools -> Version History (Git)
    connect(m_menuBar->T_V_E, &QAction::triggered, this, &LtxMainWindow::onAction_T_V_E);
    connect(m_menuBar->T_V_C, &QAction::triggered, this, &LtxMainWindow::onAction_T_V_C);
    connect(m_menuBar->T_V_A, &QAction::toggled, this, [](bool checked) {
        DEF_SETTINGS;
        SET_SETTINGS("Git/AutoSnapshotOnCompile", checked);
    });

    connect(m_menuBar->T_V_B, &QAction::triggered, this, &LtxMainWindow::onAction_T_V_B);

    connect(m_gitManager, &LtxGitManager::repositoryChanged,
            this, &LtxMainWindow::onGitRepositoryChanged);
    connect(m_gitManager, &LtxGitManager::workingTreeFilesModified,
            this, &LtxMainWindow::onGitFilesModified);
    connect(m_gitManager, &LtxGitManager::commitCreated,
            this, [this](const QString &oid, const QString &, bool isAuto) {
                m_statusBar->setBuildStatus(isAuto
                    ? tr("Auto-snapshot created (%1)").arg(oid.left(7))
                    : tr("Committed (%1)").arg(oid.left(7)));
            });

    // &Build
    connect(m_menuBar->B_R, &QAction::triggered, this, &LtxMainWindow::compileCurrentProject);
    connect(m_menuBar->B_S, &QAction::triggered, m_compiler, &LtxCompiler::stop);

    auto bindEngine = [this](QAction *act, const QString &name) {
        connect(act, &QAction::triggered, this, [this, name]() {
            m_pdfPane->setSelectedEngine(name);
            DEF_SETTINGS;
            SET_SETTINGS("Build/Engine", name);
        });
    };

    bindEngine(m_menuBar->B_E_P, QStringLiteral("pdfLaTeX"));
    bindEngine(m_menuBar->B_E_X, QStringLiteral("XeLaTeX"));
    bindEngine(m_menuBar->B_E_L, QStringLiteral("LuaLaTeX"));

    connect(m_pdfPane, &LtxPdfPane::engineChanged, this, [this](const QString &name) {
        DEF_SETTINGS;
        SET_SETTINGS("Build/Engine", name);
        m_menuBar->B_E_P->setChecked(name == QLatin1String("pdfLaTeX"));
        m_menuBar->B_E_X->setChecked(name == QLatin1String("XeLaTeX"));
        m_menuBar->B_E_L->setChecked(name == QLatin1String("LuaLaTeX"));
    });

    {
        DEF_SETTINGS;
        QSignalBlocker blocker(m_menuBar->B_A);
        m_menuBar->B_A->setChecked(GET_SETTINGS_WITH("Build/AutoCompileOnSave", bool, false));
    }

    connect(m_menuBar->B_A, &QAction::toggled, this, [](bool checked) {
        DEF_SETTINGS;
        SET_SETTINGS("Build/AutoCompileOnSave", checked);
    });

    connect(m_menuBar->B_F, &QAction::triggered, this, &LtxMainWindow::onForwardSyncRequested);
    connect(m_menuBar->B_B, &QAction::triggered, this, [this]() {
        const QString pdfPath = m_pdfPane->pdfPath();
        if (pdfPath.isEmpty()) {
            m_statusBar->setBuildStatus(tr("Compile the project first to use Backward Sync"));
            return;
        }

        int page0 = -1;
        QPointF pdfPt;
        if (m_pdfPane->pdfView()->currentCenterPdfLocation(page0, pdfPt)) {
            const LtxSourceLocation loc = LtxSyncTex::inverseSync(pdfPath, page0, pdfPt.x(), pdfPt.y());
            if (loc.valid) {
                onNavigateToLocation(loc.filePath, loc.line, loc.column);
                m_statusBar->setBuildStatus(
                    tr("Backward Sync (tip: Ctrl+Click anywhere in PDF to jump to source)"));
                return;
            }
        }

        m_statusBar->setBuildStatus(
            tr("Backward Sync: Ctrl+Click or right-click in the PDF view to jump to source"));
    });

    connect(m_menuBar->B_C, &QAction::triggered, this, [this]() {
        if (!m_mainTexFile.isEmpty()) {
            m_compiler->cleanAux(m_mainTexFile);
            m_statusBar->setBuildStatus(tr("Cleaned auxiliary files"));
        }
    });

    connect(m_menuBar->B_V, &QAction::triggered, this, [this]() {
        setLogDrawerVisible(true);
        m_logDrawer->showRawLogTab();
    });

    // &Tools -> Te&X Packages...
    connect(m_menuBar->T_X, &QAction::triggered,
            this, &LtxMainWindow::onChangePackageLocationRequested);

    // Window
    connect(m_menuBar->W_O, &QAction::toggled, this, [this](bool checked) {
        if (QWidget *outlinePane = m_sidebar->outlineTree()->parentWidget()) {
            outlinePane->setVisible(checked);
        }
    });

    connect(m_menuBar->W_P, &QAction::toggled, m_pdfPane, &QWidget::setVisible);
    connect(m_menuBar->W_B, &QAction::toggled, m_statusBar, &QWidget::setVisible);

    connect(m_menuBar->W_L, &QAction::toggled,
            this, &LtxMainWindow::setLogDrawerVisible);
    connect(m_pdfPane, &LtxPdfPane::logsToggled,
            this, &LtxMainWindow::setLogDrawerVisible);
    connect(m_logDrawer, &LtxLogDrawer::closeRequested, this, [this]() {
        setLogDrawerVisible(false);
    });

    // Insert -> Sectioning, Environments, Formatting, References
    auto bindInsertCmd = [this](QAction *act, const QString &cmd, bool triggerCompletion = false) {
        connect(act, &QAction::triggered, this, [this, cmd, triggerCompletion]() {
            if (LtxEditor *ed = currentEditor()) {
                ed->insertCommandWrapper(cmd, triggerCompletion);
            }
        });
    };

    auto bindInsertEnv = [this](QAction *act, const QString &env) {
        connect(act, &QAction::triggered, this, [this, env]() {
            if (LtxEditor *ed = currentEditor()) {
                ed->insertEnvironmentSnippet(env);
            }
        });
    };

    bindInsertCmd(m_menuBar->I_S_P, QStringLiteral("\\part"));
    bindInsertCmd(m_menuBar->I_S_C, QStringLiteral("\\chapter"));
    bindInsertCmd(m_menuBar->I_S_S, QStringLiteral("\\section"));
    bindInsertCmd(m_menuBar->I_S_U, QStringLiteral("\\subsection"));
    bindInsertCmd(m_menuBar->I_S_B, QStringLiteral("\\subsubsection"));

    bindInsertEnv(m_menuBar->I_E_E, QStringLiteral("equation"));
    bindInsertEnv(m_menuBar->I_E_A, QStringLiteral("align"));
    bindInsertEnv(m_menuBar->I_E_I, QStringLiteral("itemize"));
    bindInsertEnv(m_menuBar->I_E_N, QStringLiteral("enumerate"));
    bindInsertEnv(m_menuBar->I_E_F, QStringLiteral("figure"));
    bindInsertEnv(m_menuBar->I_E_T, QStringLiteral("table"));
    bindInsertEnv(m_menuBar->I_E_V, QStringLiteral("verbatim"));

    bindInsertCmd(m_menuBar->I_O_B, QStringLiteral("\\textbf"));
    bindInsertCmd(m_menuBar->I_O_I, QStringLiteral("\\textit"));
    bindInsertCmd(m_menuBar->I_O_U, QStringLiteral("\\underline"));
    bindInsertCmd(m_menuBar->I_O_T, QStringLiteral("\\texttt"));
    bindInsertCmd(m_menuBar->I_O_E, QStringLiteral("\\emph"));

    bindInsertCmd(m_menuBar->I_R_L, QStringLiteral("\\label"));
    bindInsertCmd(m_menuBar->I_R_R, QStringLiteral("\\ref"), true);
    bindInsertCmd(m_menuBar->I_R_C, QStringLiteral("\\cite"), true);
    bindInsertCmd(m_menuBar->I_R_F, QStringLiteral("\\footnote"));

    connect(m_menuBar->I_T, &QAction::triggered, this, &LtxMainWindow::onAction_I_T);
    connect(m_menuBar->I_F, &QAction::triggered, this, &LtxMainWindow::onAction_I_F);
    connect(m_menuBar->I_Z, &QAction::triggered, this, &LtxMainWindow::onAction_I_Z);

    // Command Reference (F1), LaTeX2e Reference, Shift+F1 What's This
    connect(m_menuBar->T_C, &QAction::triggered, this, &LtxMainWindow::onAction_T_C);
    connect(m_menuBar->H_L, &QAction::triggered, this, &LtxMainWindow::onAction_H_L);
    auto *whatsThisShortcut = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F1), this);
    connect(whatsThisShortcut, &QShortcut::activated, this, []() {
        QWhatsThis::enterWhatsThisMode();
    });

    connect(m_menuBar->T_M, &QAction::triggered, this, &LtxMainWindow::onAction_T_M);

    // Help
    connect(m_menuBar->H_A, &QAction::triggered, this, [this]() {
        if (!m_aboutDialog)
            m_aboutDialog = new LtxAboutDialog(this);
        m_aboutDialog->exec();
    });
    connect(m_menuBar->H_Q, &QAction::triggered, qApp, &QApplication::aboutQt);
    connect(m_menuBar->H_S, &QAction::triggered, this, [this]() {
        if (!m_licenseDialog)
            m_licenseDialog = new LtxLicenseDialog(this);
        m_licenseDialog->exec();
    });

    // &Window actions
    connect(m_menuBar->W_S, &QAction::toggled, this, &LtxMainWindow::onAction_W_S);
    connect(m_menuBar->T_P, &QAction::triggered, this, &LtxMainWindow::onAction_T_P);

    // Symbol Drawer
    connect(m_menuBar->W_Y, &QAction::toggled, m_symbolDrawer, &QWidget::setVisible);
    connect(m_menuBar->I_M, &QAction::triggered, this, [this]() {
        m_menuBar->W_Y->setChecked(true);
        m_symbolDrawer->show();
        m_symbolDrawer->focusSearch();
    });

    connect(m_symbolDrawer, &LtxSymbolDrawer::closeRequested, this, [this]() {
        m_symbolDrawer->hide();
        QSignalBlocker b(m_menuBar->W_Y);
        m_menuBar->W_Y->setChecked(false);
    });

    connect(m_symbolDrawer, &LtxSymbolDrawer::insertRequested,
            this, [this](const QString &rawLatex, const QString &pkg, bool wrapMath) {
                LtxEditor *ed = currentEditor();
                if (!ed || ed->isReadOnly()) return;

                QString snippet = rawLatex;
                if (wrapMath && !snippet.contains(QLatin1Char('$'))) {
                    const int caret = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
                    const int style = static_cast<int>(ed->SendScintilla(
                        QsciScintillaBase::SCI_GETSTYLEAT, qMax(0, caret - 1)));
                    if (style != 5 && style != 6) {
                        snippet = QStringLiteral("$%1$").arg(snippet);
                    }
                }

                const int cursorTokenIdx = snippet.indexOf(QStringLiteral("$CURSOR$"));
                QString clean = snippet;
                clean.remove(QStringLiteral("$CURSOR$"));

                const QStringList pkgs = pkg.isEmpty() ? QStringList() : QStringList{pkg};
                const int insertStart = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
                insertWizardLatex(ed, clean, pkgs, !pkg.isEmpty());
                if (cursorTokenIdx >= 0) {
                    const int targetOffset = clean.left(cursorTokenIdx).toUtf8().size();
                    ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, insertStart + targetOffset);
                }
            });

    // Command Palette (Ctrl+P Quick Open, Ctrl+Shift+P Commands, Double-Shift Search Everywhere)
    auto *quickOpenSc = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_P), this);
    connect(quickOpenSc, &QShortcut::activated, this, [this]() {
        openCommandPalette(QString());
    });

    auto *cmdPaletteSc = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), this);
    connect(cmdPaletteSc, &QShortcut::activated, this, [this]() {
        openCommandPalette(QStringLiteral(">"));
    });
}

void LtxMainWindow::connectSignalsForRecent()
{
    for (QAction *act : m_menuBar->recentProjectActions()) {
        connect(act, &QAction::triggered, this, [this, act]() {
            const QString dir = act->data().toString();
            if (!dir.isEmpty()) {
                loadProject(dir);
            }
        });
    }
}

void LtxMainWindow::loadProject(const QString &dirPath)
{
    QFileInfo dirInfo(dirPath);
    if (!dirInfo.exists() || !dirInfo.isDir()) {
        return;
    }

    const QString absDir = QDir::cleanPath(dirInfo.absoluteFilePath());

    // switch both sidebar and editor stack to it if alr opened
    if (m_projectMainFiles.contains(absDir)) {
        m_projectDir = absDir;
        m_mainTexFile = m_projectMainFiles.value(absDir);
        {
            QSignalBlocker blocker(m_sidebar);
            m_sidebar->openProject(absDir, m_mainTexFile);
        }
        m_stackedWidget->setCurrentProject(absDir);
        m_tabWidget = m_stackedWidget->currentTabWidget();
        m_logDrawer->setProjectDirectory(m_projectDir);
        updateMenuAndTitle();
        refreshGitRepositoryContext();
        return;
    }

    m_projectDir = absDir;
    m_mainTexFile = detectMainTexFile(m_projectDir);
    m_projectMainFiles.insert(m_projectDir, m_mainTexFile);
    m_logDrawer->setProjectDirectory(m_projectDir);

    auto *indexer = new LtxProjectIndexer(this);
    indexer->setRootPath(m_projectDir);
    m_projectIndexers.insert(m_projectDir, indexer);
    connect(indexer, &LtxProjectIndexer::indexUpdated, this, [this]() {
        autoDetectMainTexIfEmpty();
    });

    {
        QSignalBlocker blocker(m_sidebar);
        m_sidebar->openProject(m_projectDir, m_mainTexFile);
    }

    m_tabWidget = m_stackedWidget->ensureProjectTabs(m_projectDir);
    if (!m_mainTexFile.isEmpty()) {
        m_tabWidget->openEditor(m_mainTexFile);
    }

    if (LtxEditor *cur = currentEditor()) {
        cur->setProjectIndexer(m_projectIndexers.value(m_projectDir, nullptr));
    }

    DEF_SETTINGS;
    QStringList recent = GET_SETTINGS_WITH("Project/Recent", QStringList, QStringList());
    recent.removeAll(m_projectDir);
    recent.prepend(m_projectDir);
    while (recent.size() > 10) {
        recent.removeLast();
    }
    SET_SETTINGS("Project/Recent", recent);

    updateMenuAndTitle();
    m_menuBar->updateRecentProjects(recent);
    refreshProjectPdfPreview();
    refreshGitRepositoryContext();
}

void LtxMainWindow::updateMenuAndTitle()
{
    if ((m_stackedWidget->hasAnyProject() || m_stackedWidget->hasAnyOpenFiles())
        && m_stackedWidget->currentWidget() == m_stackedWidget->welcomeWidget()) {
        m_stackedWidget->updatePage();
        m_tabWidget = m_stackedWidget->currentTabWidget();
    }

    const bool hasProject = !m_projectDir.isEmpty();
    const bool hasMainTex = hasProject && !m_mainTexFile.isEmpty();
    LtxEditor *cur = m_tabWidget ? m_tabWidget->currentEditor() : nullptr;
    const bool hasEditor = (cur != nullptr);
    const bool hasFilePath = hasEditor && !cur->filePath().isEmpty();

    m_menuBar->updateState(hasProject, hasMainTex, hasEditor, hasFilePath);
    updateEditActionsForFocus();
    m_menuBar->syncEditorStates(cur);
    m_statusBar->setReadOnly(hasEditor && cur->isReadOnly());

    const bool hasGit = hasProject && m_gitManager && m_gitManager->hasRepository();
    {
        QSignalBlocker blocker(m_menuBar->T_V_E);
        m_menuBar->T_V_E->setChecked(hasGit);
    }

    m_menuBar->T_V_C->setEnabled(hasGit);
    m_menuBar->T_V_A->setEnabled(hasGit);
    m_menuBar->T_V_B->setEnabled(hasProject);

    if (hasProject) {
        setWindowTitle(tr("[*]TeXnical — %1").arg(QFileInfo(m_projectDir).fileName()));
    } else {
        setWindowTitle(tr("[*]TeXnical"));
    }

    m_pdfPane->setCompileEnabled(hasMainTex);
}

void LtxMainWindow::onAction_F_N()
{
    LtxTemplateDialog dlg(LtxTemplateDialog::Mode::NewProject, QString(), this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    const QString projDir = dlg.createdProjectDir();
    const QString mainPath = dlg.createdFilePath();

    loadProject(projDir);
    if (!mainPath.isEmpty()) {
        onSetMainTexRequested(mainPath);
        onFileOpenRequested(mainPath);
    }

    const QString eng = dlg.recommendedEngine();
    if (!eng.isEmpty()) {
        m_pdfPane->setSelectedEngine(eng);
        DEF_SETTINGS;
        SET_SETTINGS("Build/Engine", eng);
    }

    if (dlg.initGitRequested() && m_gitManager) {
        m_gitManager->initRepository(projDir, QStringLiteral("main"), true, false);
    }
}

LtxEditor *LtxMainWindow::currentEditor() const
{
    return m_tabWidget ? m_tabWidget->currentEditor() : nullptr;
}

void LtxMainWindow::onExternalFileChanged(const QString &path)
{
    const QString absPath = QFileInfo(path).absoluteFilePath();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_savingPaths.contains(absPath)
        || (now - m_lastSelfSaveMs.value(absPath, 0) < 900)
        || m_pendingWatchPaths.contains(absPath)) {
        return;
    }

    m_pendingWatchPaths.insert(absPath);

    QTimer::singleShot(100, this, [this, absPath]() {
        m_pendingWatchPaths.remove(absPath);

        LtxEditor *ed = findEditorByPath(absPath);
        if (!ed) {
            m_fileWatcher->removePath(absPath);
            return;
        }

        if (QFileInfo::exists(absPath)) {
            watchFile(absPath);
            if (!ed->isModified()) {
                QFile checkFile(absPath);
                if (checkFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    const QByteArray diskBytes = checkFile.readAll();
                    if (diskBytes == ed->text().toUtf8()) {
                        return;  // identical to buffer
                    }
                }
                ed->openFile(absPath, true);
                m_statusBar->setBuildStatus(
                    tr("Reloaded %1 (modified externally)").arg(QFileInfo(absPath).fileName()));
            }
            return;
        }

        // else if deleted or renamed externally -> Save Now or Discard (no Cancel)
        QMessageBox msg(this);
        msg.setIcon(QMessageBox::Warning);
        msg.setWindowTitle(tr("File Missing on Disk"));
        msg.setText(tr("'%1' was deleted or renamed outside TeXnical.").arg(absPath));
        msg.setInformativeText(tr("Save the current buffer back to disk or discard this tab."));
        QPushButton *btnSave = msg.addButton(tr("Save Now"), QMessageBox::AcceptRole);
        msg.addButton(tr("Discard"), QMessageBox::DestructiveRole);
        msg.exec();

        if (msg.clickedButton() == (QAbstractButton*)btnSave) {
            QDir().mkpath(QFileInfo(absPath).absolutePath());
            m_savingPaths.insert(absPath);
            QFile file(absPath);
            if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
                file.write(ed->text().toUtf8());
                file.close();
                ed->setModified(false);
                watchFile(absPath);
            }

            m_savingPaths.remove(absPath);
        } else {
            if (LtxTabWidget *tabs = tabWidgetForPath(absPath)) {
                tabs->closeTabByPath(absPath);
            }
        }
    });
}

void LtxMainWindow::onAction_F_F()
{
    if (m_projectDir.isEmpty()) {
        return;
    }

    bool ok = false;
    QString name = QInputDialog::getText(
        this, tr("New File in Project"), tr("File name (e.g. chapter1.tex):"),
        QLineEdit::Normal, "untitled.tex", &ok
    );

    name = name.trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }

    const QString fullPath = QDir(m_projectDir).filePath(name);
    if (!QFileInfo::exists(fullPath)) {
        QFile file(fullPath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(this, tr("Error"), tr("Could not create file:\n%1").arg(fullPath));
            return;
        }

        file.close();
    }

    autoDetectMainTexIfEmpty(fullPath);
    m_tabWidget->openEditor(fullPath);
}

void LtxMainWindow::onAction_F_O()
{
    const QString dirPath = QFileDialog::getExistingDirectory(
        this, tr("Open Project Folder"), QDir::homePath()
    );

    if (dirPath.isEmpty()) {
        return;
    }

    loadProject(dirPath);
}

void LtxMainWindow::onAction_F_T()
{
    if (m_projectDir.isEmpty()) {
        return;
    }

    LtxTemplateDialog dlg(LtxTemplateDialog::Mode::NewFileInProject, m_projectDir, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    const QString filePath = dlg.createdFilePath();
    if (!filePath.isEmpty()) {
        onFileOpenRequested(filePath);
        if (dlg.copyIncludeRequested()) {
            const QString rel = QDir(m_projectDir).relativeFilePath(filePath);
            const QString inc = QStringLiteral("\\input{%1}").arg(rel);
            QGuiApplication::clipboard()->setText(inc);
            m_statusBar->setBuildStatus(tr("Created %1 (copied %2)").arg(rel, inc));
        }
    }
}

void LtxMainWindow::onAction_F_R_C()
{
    DEF_SETTINGS;
    SET_SETTINGS("Project/Recent", QStringList());
    m_menuBar->updateRecentProjects(QStringList());
}

void LtxMainWindow::onAction_F_R_L()
{
    DEF_SETTINGS;
    const QStringList recent = GET_SETTINGS_WITH("Project/Recent", QStringList, QStringList());
    if (!recent.isEmpty()) {
        loadProject(recent.first());
    }
}

void LtxMainWindow::onAction_F_S()
{
    if (!m_tabWidget) {
        return;
    }

    LtxEditor *ed = m_tabWidget->currentEditor();
    onAction_F_S_assistant(ed);
}

void LtxMainWindow::onAction_F_S_assistant(LtxEditor *ed)
{
    if (!ed) {
        return;
    }

    if (ed->filePath().isEmpty()) {
        onAction_F_A();
        return;
    }

    const QString path = QFileInfo(ed->filePath()).absoluteFilePath();
    m_savingPaths.insert(path);
    m_lastSelfSaveMs.insert(path, QDateTime::currentMSecsSinceEpoch());

    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write(ed->text().toUtf8());
        file.close();
        ed->setModified(false);
    }
    m_savingPaths.remove(path);
    watchFile(path);

    if (m_menuBar->B_A->isChecked() && !m_mainTexFile.isEmpty()) {
        compileCurrentProject();
    }
}

void LtxMainWindow::onAction_F_A()
{
    LtxEditor *ed = currentEditor();
    if (m_projectDir.isEmpty() || !ed) {
        return;
    }

    const QString newPath = QFileDialog::getSaveFileName(this, tr("Save File As"), m_projectDir);
    if (newPath.isEmpty()) {
        return;
    }

    const QString oldPath = ed->filePath();
    const QString absNewPath = QFileInfo(newPath).absoluteFilePath();

    unwatchFile(oldPath);
    m_savingPaths.insert(absNewPath);

    QFile file(absNewPath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write(ed->text().toUtf8());
        file.close();
        ed->setFilePath(absNewPath);
        ed->setModified(false);

        const int idx = m_tabWidget->currentIndex();
        m_tabWidget->setTabText(idx, QFileInfo(absNewPath).fileName());
        m_tabWidget->setTabToolTip(idx, absNewPath);
        updateMenuAndTitle();
        scheduleSessionSave();
    }

    m_savingPaths.remove(absNewPath);
    watchFile(absNewPath);
}

void LtxMainWindow::onAction_F_L()
{
    for (const QString &projDir : m_stackedWidget->projectDirectories()) {
        LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(projDir);
        if (!tabs) {
            continue;
        }

        for (int i = 0; i < tabs->count(); ++i) {
            LtxEditor *ed = tabs->editorAt(i);
            if (ed && !ed->filePath().isEmpty() && ed->isModified()) {
                onAction_F_S_assistant(ed);
            }
        }
    }
}

void LtxMainWindow::onAction_F_E()
{
    LtxEditor *ed = m_tabWidget->currentEditor();
    if (ed && !ed->filePath().isEmpty()) {
        ed->openFile(ed->filePath());
    }
}

void LtxMainWindow::onAction_F_M()
{
    LtxEditor *ed = m_tabWidget->currentEditor();
    if (ed && !ed->filePath().isEmpty()) {
        onSetMainTexRequested(ed->filePath());
    }
}

void LtxMainWindow::onAction_F_D_F()
{
    if (!m_projectDir.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_projectDir));
    }
}

void LtxMainWindow::onAction_F_D_T()
{
    if (m_projectDir.isEmpty()) {
        return;
    }

#ifdef Q_OS_WIN
    if (!QStandardPaths::findExecutable("wt.exe").isEmpty()) {
        QProcess::startDetached("wt.exe", {"-d", m_projectDir});
    } else {
        QProcess::startDetached("cmd.exe", {"/K", "cd", "/d", m_projectDir});
    }
#elif defined(Q_OS_MAC)
    QProcess::startDetached("open", {"-a", "Terminal", m_projectDir});
#else
    const QStringList terminals = {
        "x-terminal-emulator", "gnome-terminal", "konsole",
        "xfce4-terminal", "alacritty", "kitty", "xterm"
    };

    for (const QString &term : terminals) {
        if (!QStandardPaths::findExecutable(term).isEmpty()) {
            QProcess::startDetached(term, {}, m_projectDir);
            return;
        }
    }

    QMessageBox::warning(this, tr("Terminal Not Found"),
        tr("Could not find a supported terminal emulator."));
#endif
}

void LtxMainWindow::onAction_F_C()
{
    if (m_tabWidget) {
        m_tabWidget->closeTabAt(m_tabWidget->currentIndex());
    }
}

void LtxMainWindow::onAction_F_H()
{
    if (m_tabWidget) {
        m_tabWidget->closeOtherTabs(m_tabWidget->currentIndex());
    }
}

void LtxMainWindow::onAction_F_B()
{
    if (m_tabWidget) {
        m_tabWidget->closeAllTabs();
    }
}

void LtxMainWindow::onAction_F_P()
{
    if (!m_projectDir.isEmpty()) {
        onCloseProjectRequested(m_projectDir);
    }
}

void LtxMainWindow::onAction_F_Q()
{
    close();
}

void LtxMainWindow::onAction_E_M()
{
    if (LtxEditor *ed = currentEditor()) {
        ed->toggleComment();
    }
}

void LtxMainWindow::onAction_W_S(bool checked)
{
    m_sidebar->setVisible(checked);
    m_statusBar->setSidebarChecked(checked);
}

void LtxMainWindow::onFileOpenRequested(const QString &filePath)
{
    autoDetectMainTexIfEmpty(filePath);
    m_tabWidget->openEditor(filePath);
}

void LtxMainWindow::onSetMainTexRequested(const QString &filePath)
{
    QFileInfo fileInfo(filePath);
    if (!fileInfo.suffix().endsWith("tex")) {
        return;
    }

    const QString absPath = fileInfo.absoluteFilePath();
    if (LtxFileTree *tree = m_sidebar->fileTreeForPath(absPath)) {
        const QString projDir = tree->projectDirectory();
        m_projectMainFiles.insert(projDir, absPath);
        tree->fileModel()->setMainTexFile(absPath);

        if (projDir == m_projectDir) {
            m_mainTexFile = absPath;
            updateMenuAndTitle();
        }

        scheduleSessionSave();
    }
}

void LtxMainWindow::onDirectoryDropped(const QString &dirPath)
{
    loadProject(dirPath);
}

void LtxMainWindow::onFilesDropped(const QStringList &filePaths)
{
    if (filePaths.isEmpty()) {
        return;
    }

    if (m_projectDir.isEmpty()) {
        loadProject(QFileInfo(filePaths.first()).absolutePath());
    }

    if (m_tabWidget) {
        for (const QString &path : filePaths) {
            autoDetectMainTexIfEmpty(path);
            m_tabWidget->openEditor(path);
        }

        m_stackedWidget->setCurrentWidget(m_tabWidget);
        updateMenuAndTitle();
    }
}

void LtxMainWindow::onTabStateChanged()
{
    updateMenuAndTitle();
}

void LtxMainWindow::onActiveProjectChanged(const QString &dirPath)
{
    if (dirPath.isEmpty()) {
        m_projectDir.clear();
        m_mainTexFile.clear();
        m_stackedWidget->setCurrentProject(QString());
        m_tabWidget = nullptr;
        m_logDrawer->setProjectDirectory(QString());
        m_statusBar->clearEditorInfo();
        updateMenuAndTitle();
        refreshGitRepositoryContext();
        return;
    }

    m_projectDir = dirPath;
    m_mainTexFile = m_projectMainFiles.value(dirPath);
    m_stackedWidget->setCurrentProject(dirPath);
    m_tabWidget = m_stackedWidget->currentTabWidget();
    m_logDrawer->setProjectDirectory(m_projectDir);

    if (!m_projectMainFiles.contains(dirPath)) {
        return;
    }

    if (LtxEditor *cur = currentEditor()) {
        cur->setProjectIndexer(m_projectIndexers.value(m_projectDir, nullptr));
    }

    refreshProjectPdfPreview();
    refreshGitRepositoryContext();
    updateMenuAndTitle();
}

void LtxMainWindow::onCloseProjectRequested(const QString &dirPath)
{
    if (LtxProjectIndexer *indexer = m_projectIndexers.take(dirPath)) {
        indexer->deleteLater();
    }

    m_stackedWidget->removeProject(dirPath);
    m_projectMainFiles.remove(dirPath);
    m_sidebar->closeCurrentProject();
}

void LtxMainWindow::onFileRenamed(const QString &oldPath, const QString &newPath)
{
    const QString absOld = QFileInfo(oldPath).absoluteFilePath();
    const QString absNew = QFileInfo(newPath).absoluteFilePath();
    const bool isDir = QFileInfo(absNew).isDir();

    auto updateTab = [this](LtxTabWidget *tabs, LtxEditor *ed, const QString &updatedPath) {
        ed->setFilePath(updatedPath);
        const int idx = tabs->indexOf(ed);
        if (idx >= 0) {
            const QString base = QFileInfo(updatedPath).fileName();
            tabs->setTabText(idx, ed->isModified() ? ("*" + base) : base);
            tabs->setTabToolTip(idx, updatedPath);
        }

        watchFile(updatedPath);
    };

    // first update any open tabs across all projects
    for (const QString &projDir : m_stackedWidget->projectDirectories()) {
        LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(projDir);
        if (!tabs) {
            continue;
        }
        for (int i = 0; i < tabs->count(); ++i) {
            LtxEditor *ed = tabs->editorAt(i);
            if (!ed) {
                continue;
            }
            const QString curPath = ed->filePath();
            if (!isDir && curPath == absOld) {
                unwatchFile(absOld);
                updateTab(tabs, ed, absNew);
            } else if (isDir && curPath.startsWith(absOld + "/")) {
                const QString suffix = curPath.mid(absOld.length());
                unwatchFile(curPath);
                updateTab(tabs, ed, absNew + suffix);
            }
        }
    }

    // then update m_projectMainFiles if a main .tex (or its parent folder) was renamed
    for (auto it = m_projectMainFiles.begin(); it != m_projectMainFiles.end(); ++it) {
        QString updatedMain;
        if (!isDir && it.value() == absOld) {
            updatedMain = absNew;
        } else if (isDir && it.value().startsWith(absOld + "/")) {
            updatedMain = absNew + it.value().mid(absOld.length());
        }

        autoDetectMainTexIfEmpty(absNew);

        if (!updatedMain.isEmpty()) {
            it.value() = updatedMain;
            if (LtxFileTree *tree = m_sidebar->fileTreeForPath(updatedMain)) {
                tree->fileModel()->setMainTexFile(updatedMain);
            }
            if (it.key() == m_projectDir) {
                m_mainTexFile = updatedMain;
            }
        }
    }

    updateMenuAndTitle();
    scheduleSessionSave();
}

QString LtxMainWindow::detectMainTexFile(const QString &dirPath) const
{
    QDir dir(dirPath);
    const QStringList texFiles = dir.entryList({"*.tex"}, QDir::Files, QDir::Name);
    if (texFiles.isEmpty()) {
        return QString();
    }

    // scoring is goated. fxxk off levenshtein (not sure if spelled it right). yes.

    static const QRegularExpression docClassRe(R"(\\documentclass(?:\[[^\]]*\])?\{([^}]*)\})");
    static const QRegularExpression beginDocRe(R"(\\begin\{document\})");
    static const QRegularExpression inputRe(R"(\\(?:input|include)\{)");

    QString bestFile;
    int bestScore = -1;

    for (const QString &name : texFiles) {
        const QString fullPath = dir.filePath(name);
        QFile file(fullPath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            continue;
        }

        // read first 4 KB (enough for preamble + start of document)
        const QString head = QString::fromUtf8(file.read(4096));
        int score = 0;

        const QRegularExpressionMatch clsMatch = docClassRe.match(head);
        if (clsMatch.hasMatch()) {
            score += (clsMatch.captured(1).trimmed() == "subfiles") ? 2 : 10;
        }

        if (beginDocRe.match(head).hasMatch()) {
            score += 5;
        }

        if (inputRe.match(head).hasMatch()) {
            score += 3;
        }

        if (name.compare("main.tex", Qt::CaseInsensitive) == 0) {
            score += 4;
        }

        if (score > bestScore) {
            bestScore = score;
            bestFile = fullPath;
        }
    }

    return bestFile;
}

void LtxMainWindow::scheduleSessionSave()
{
    if (!m_restoringSession && m_sessionSaveTimer) {
        m_sessionSaveTimer->start();
    }
}

/*!
    \reimp
*/
void LtxMainWindow::closeEvent(QCloseEvent *event)
{
    if (m_sessionSaveTimer && m_sessionSaveTimer->isActive()) {
        m_sessionSaveTimer->stop();
    }

    saveSession();

    DEF_SETTINGS;
    SET_SETTINGS("Window/Geometry", saveGeometry());
    SET_SETTINGS("Window/State", saveState());
    SET_SETTINGS("Window/MainSplitter", m_mainSplitter->saveState());
    SET_SETTINGS("Window/CenterSplitter", m_centerSplitter->saveState());
    event->accept();
}

void LtxMainWindow::saveSession()
{
    if (m_restoringSession || m_noSession) {
        return;
    }

    const QStringList projects = m_stackedWidget->projectDirectories();
    QVariantMap mainFilesMap;
    QVariantMap tabsMap;
    QVariantMap activeTabMap;
    QVariantMap unsavedBuffers;

    for (const QString &projDir : projects) {
        if (m_projectMainFiles.contains(projDir)) {
            mainFilesMap.insert(projDir, m_projectMainFiles.value(projDir));
        }

        LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(projDir);
        if (!tabs) {
            continue;
        }

        QStringList openPaths;
        for (int i = 0; i < tabs->count(); ++i) {
            LtxEditor *ed = tabs->editorAt(i);
            if (!ed || ed->filePath().isEmpty()) {
                continue;
            }

            const QString path = ed->filePath();
            openPaths.append(path);
            if (ed->isModified()) {
                unsavedBuffers.insert(path, ed->text());
            }
        }

        tabsMap.insert(projDir, openPaths);

        if (LtxEditor *cur = tabs->currentEditor()) {
            if (!cur->filePath().isEmpty()) {
                activeTabMap.insert(projDir, cur->filePath());
            }
        }
    }

    DEF_SETTINGS;
    SET_SETTINGS("Session/OpenProjects", projects);
    SET_SETTINGS("Session/ActiveProject", m_projectDir);
    SET_SETTINGS("Session/ProjectMainFiles", mainFilesMap);
    SET_SETTINGS("Session/ProjectTabs", tabsMap);
    SET_SETTINGS("Session/ProjectActiveTab", activeTabMap);
    SET_SETTINGS("Session/UnsavedBuffers", unsavedBuffers);
}

void LtxMainWindow::restoreSession(bool restoreProjects)
{
    DEF_SETTINGS;
    const QByteArray geom = GET_SETTINGS_WITH("Window/Geometry", QByteArray, QByteArray());
    if (!geom.isEmpty()) {
        restoreGeometry(geom);
    }

    const QByteArray state = GET_SETTINGS_WITH("Window/State", QByteArray, QByteArray());
    if (!state.isEmpty()) {
        restoreState(state);
    }

    const QByteArray mainSplit = GET_SETTINGS_WITH("Window/MainSplitter", QByteArray, QByteArray());
    if (!mainSplit.isEmpty()) {
        m_mainSplitter->restoreState(mainSplit);
    }

    const QByteArray centerSplit = GET_SETTINGS_WITH("Window/CenterSplitter", QByteArray, QByteArray());
    if (!centerSplit.isEmpty()) {
        m_centerSplitter->restoreState(centerSplit);
    }

    if (!restoreProjects) {
        return;
    }

    const QStringList projects = GET_SETTINGS_WITH("Session/OpenProjects", QStringList, QStringList());
    if (projects.isEmpty()) {
        return;
    }
    
    const QString activeProjectRaw = GET_SETTINGS_WITH("Session/ActiveProject", QString, QString());
    const QString activeProject = activeProjectRaw.isEmpty()
        ? QString()
        : QDir::cleanPath(QFileInfo(activeProjectRaw).absoluteFilePath());    const QVariantMap mainFilesMap = GET_SETTINGS_WITH("Session/ProjectMainFiles", QVariantMap, QVariantMap());
    const QVariantMap tabsMap = GET_SETTINGS_WITH("Session/ProjectTabs", QVariantMap, QVariantMap());
    const QVariantMap activeTabMap = GET_SETTINGS_WITH("Session/ProjectActiveTab", QVariantMap, QVariantMap());
    const QVariantMap unsavedBuffers = GET_SETTINGS_WITH("Session/UnsavedBuffers", QVariantMap, QVariantMap());

    m_restoringSession = true;

    for (const QString &projDir : projects) {
        const QFileInfo dirInfo(projDir);
        if (!dirInfo.exists() || !dirInfo.isDir()) {
            continue;
        }

        loadProject(projDir);

        const QString cleanProjDir = QDir::cleanPath(dirInfo.absoluteFilePath());

        const QString savedMain = mainFilesMap.value(projDir).toString();
        if (!savedMain.isEmpty() && QFileInfo::exists(savedMain)) {
            onSetMainTexRequested(savedMain);
        }

        LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(cleanProjDir);
        if (!tabs) {
            continue;
        }

        const QStringList savedTabs = tabsMap.value(projDir).toStringList();
        for (const QString &filePath : savedTabs) {
            if (!QFileInfo::exists(filePath)) {
                continue;
            }
            LtxEditor *ed = tabs->openEditor(filePath);
            if (ed && unsavedBuffers.contains(filePath)) {
                ed->setText(unsavedBuffers.value(filePath).toString());
                ed->setModified(true);
            }
        }

        const QString activeTabPath = activeTabMap.value(projDir).toString();
        if (!activeTabPath.isEmpty()) {
            tabs->openEditor(activeTabPath);
        }
    }

    if (!activeProject.isEmpty() && m_projectMainFiles.contains(activeProject)) {
        loadProject(activeProject);
    } else if (!m_projectMainFiles.isEmpty()) {
        m_stackedWidget->updatePage();
        m_tabWidget = m_stackedWidget->currentTabWidget();
    }

    m_restoringSession = false;
}

void LtxMainWindow::watchFile(const QString &filePath)
{
    if (!filePath.isEmpty() && QFileInfo::exists(filePath)) {
        m_fileWatcher->addPath(filePath);
    }
}

void LtxMainWindow::unwatchFile(const QString &filePath)
{
    if (!filePath.isEmpty() && !findEditorByPath(filePath)) {
        m_fileWatcher->removePath(filePath);
    }
}

LtxTabWidget *LtxMainWindow::tabWidgetForPath(const QString &filePath) const
{
    const QString absPath = QFileInfo(filePath).absoluteFilePath();

    for (const QString &projDir : m_stackedWidget->projectDirectories()) {
        LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(projDir);
        if (!tabs) {
            continue;
        }

        for (int i = 0; i < tabs->count(); ++i) {
            LtxEditor *ed = tabs->editorAt(i);
            if (ed && ed->filePath() == absPath) {
                return tabs;
            }
        }
    }

    return nullptr;
}

LtxEditor *LtxMainWindow::findEditorByPath(const QString &filePath) const
{
    const QString absPath = QFileInfo(filePath).absoluteFilePath();

    if (LtxTabWidget *tabs = tabWidgetForPath(absPath)) {
        for (int i = 0; i < tabs->count(); ++i) {
            LtxEditor *ed = tabs->editorAt(i);
            if (ed && ed->filePath() == absPath) {
                return ed;
            }
        }
    }

    return nullptr;
}

void LtxMainWindow::onNavigateToLocation(const QString &filePath, int line, int column)
{
    if (!m_tabWidget || filePath.isEmpty()) {
        return;
    }

    LtxEditor *ed = m_tabWidget->openEditor(filePath);

    if (!ed) {
        return;
    }

    m_stackedWidget->setCurrentWidget(m_tabWidget);

    applyDiagnosticsToEditor(ed);

    ed->setProjectIndexer(m_projectIndexers.value(m_projectDir, nullptr));
    connect(ed, &LtxEditor::navigateToLocation,
            this, &LtxMainWindow::onNavigateToLocation,
            Qt::UniqueConnection);

    const QString lineText = ed->text(line);
    const int byteCol = lineText.left(qBound(0, column, lineText.length())).toUtf8().size();
    ed->setCursorPosition(line, byteCol);
    ed->ensureLineVisible(line);
    ed->setFocus();
}

void LtxMainWindow::onAction_T_W()
{
    if (m_projectDir.isEmpty()) {
        return;
    }

    QList<QPair<QString, int>> rows;
    int totalWords = 0;

    QDir root(m_projectDir);
    QDirIterator it(m_projectDir,
        {QStringLiteral("*.tex"), QStringLiteral("*.ltx")},
        QDir::Files,
        QDirIterator::Subdirectories);

    while (it.hasNext()) {
        const QString absPath = QFileInfo(it.next()).absoluteFilePath();
        const QString relPath = root.relativeFilePath(absPath);

        int count = 0;
        if (LtxEditor *openEd = findEditorByPath(absPath)) {
            count = (openEd->wordCount() >= 0)
                ? openEd->wordCount()
                : LtxEditor::countTexProseWords(openEd->text().toUtf8());
        } else {
            QFile f(absPath);
            if (f.open(QIODevice::ReadOnly)) {
                count = LtxEditor::countTexProseWords(f.readAll());
            }
        }

        rows.append({relPath, count});
        totalWords += count;
    }

    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        return a.first.compare(b.first, Qt::CaseInsensitive) < 0;
    });

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Project Word Count — %1").arg(QFileInfo(m_projectDir).fileName()));
    dlg.resize(440, 340);

    auto *layout = new QVBoxLayout(&dlg);
    auto *table = new QTableWidget(rows.size() + 1, 2, &dlg);
    table->setHorizontalHeaderLabels({tr("File"), tr("Words")});
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

    for (int r = 0; r < rows.size(); ++r) {
        table->setItem(r, 0, new QTableWidgetItem(rows.at(r).first));
        auto *numItem = new QTableWidgetItem(QString::number(rows.at(r).second));
        numItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        table->setItem(r, 1, numItem);
    }

    const int totalRow = rows.size();
    auto *totalLabel = new QTableWidgetItem(tr("Total"));
    auto *totalNum = new QTableWidgetItem(QString::number(totalWords));
    QFont boldFont = totalLabel->font();
    boldFont.setBold(true);
    totalLabel->setFont(boldFont);
    totalNum->setFont(boldFont);
    totalNum->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    table->setItem(totalRow, 0, totalLabel);
    table->setItem(totalRow, 1, totalNum);

    layout->addWidget(table);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    dlg.exec();
}

void LtxMainWindow::onEditorWordCountChanged(int count)
{
    if (sender() == currentEditor()) {
        m_statusBar->setWordCount(count);
    }
}

void LtxMainWindow::refreshProjectPdfPreview()
{
    if (m_mainTexFile.isEmpty()) {
        m_pdfPane->clearPdf();
        return;
    }

    const QFileInfo fi(m_mainTexFile);
    const QString pdfPath = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral(".pdf");
    if (QFileInfo::exists(pdfPath)) {
        m_pdfPane->loadPdf(pdfPath);
    } else {
        m_pdfPane->clearPdf();
    }
}

void LtxMainWindow::onForwardSyncRequested()
{
    LtxEditor *ed = currentEditor();
    const QString pdfPath = m_pdfPane->pdfPath();
    if (!ed || ed->filePath().isEmpty() || pdfPath.isEmpty()) {
        return;
    }

    int line = 0, col = 0;
    ed->getCursorPosition(&line, &col);
    const QVector<LtxSyncTarget> targets = LtxSyncTex::forwardSync(pdfPath, ed->filePath(), line, col);
    if (targets.isEmpty()) {
        return;
    }

    const int targetPage = targets.first().page;
    QVector<QRectF> pageRects;
    for (const LtxSyncTarget &t : targets) {
        if (t.page == targetPage) {
            pageRects.append(t.rect);
        }
    }

    m_pdfPane->pdfView()->jumpToPdfLocation(targetPage, targets.first().rect.topLeft());
    m_pdfPane->pdfView()->flashHighlight(targetPage, pageRects.at(0));
}

void LtxMainWindow::onInverseSyncRequested(int page0, const QPointF &pdfPoint)
{
    const QString pdfPath = m_pdfPane->pdfPath();
    if (pdfPath.isEmpty()) {
        return;
    }

    const LtxSourceLocation loc = LtxSyncTex::inverseSync(pdfPath, page0, pdfPoint.x(), pdfPoint.y());
    if (loc.valid) {
        onNavigateToLocation(loc.filePath, loc.line, loc.column);
    }
}

void LtxMainWindow::onLogIssueActivated(const QString &filePath, int line)
{
    const QString targetFile = filePath.isEmpty() ? m_mainTexFile : filePath;
    if (!targetFile.isEmpty()) {
        onNavigateToLocation(targetFile, qMax(0, line - 1), 0);
    }
}

void LtxMainWindow::setLogDrawerVisible(bool visible)
{
    m_logDrawer->setVisible(visible);

    {
        QSignalBlocker b1(m_pdfPane);
        m_pdfPane->setLogsChecked(visible);
    }

    {
        QSignalBlocker b2(m_menuBar->W_L);
        m_menuBar->W_L->setChecked(visible);
    }

    if (visible) {
        QList<int> sizes = m_centerSplitter->sizes();
        if (sizes.size() == 2 && sizes.at(1) < 80) {
            const int total = sizes.at(0) + sizes.at(1);
            const int drawerH = qMin(220, qMax(140, total / 4));
            m_centerSplitter->setSizes({qMax(120, total - drawerH), drawerH});
        }
    }
}

void LtxMainWindow::onCompileStarted(const QString &mainTexPath)
{
    Q_UNUSED(mainTexPath);
    m_compileOutput.clear();
    m_lastDiagnostics.clear();
    applyDiagnosticsToOpenEditors();
    m_pdfPane->setCompiling(true);
    m_logDrawer->clear();
    m_statusBar->setBuildStatus(tr("Compiling %1...").arg(QFileInfo(m_mainTexFile).fileName()));
}

void LtxMainWindow::onCompileOutput(const QString &chunk)
{
    m_compileOutput.append(chunk);
}

void LtxMainWindow::onChangePackageLocationRequested()
{
    LtxPackageDialog dlg(m_pkgManager, this);
    dlg.exec();

    if (!m_lastMissingFiles.isEmpty()) {
        m_logDrawer->showMissingPackages(m_lastMissingFiles,
            LtxPackageManager::resolvedTargetDir());
    }
}

void LtxMainWindow::onPackageInstallStarted(const QStringList &packages, const QString &targetDir)
{
    m_statusBar->setBuildStatus(tr("Installing [%1] to %2...")
        .arg(packages.join(QStringLiteral(", ")), targetDir));
}

void LtxMainWindow::applyDiagnosticsToEditor(LtxEditor *ed) const
{
    if (!ed) {
        return;
    }

    if (m_lastDiagnostics.isEmpty() || ed->filePath().isEmpty()) {
        ed->clearDiagnostics();
        return;
    }

    const QString edPath = QFileInfo(ed->filePath()).absoluteFilePath();
    QList<LtxLogEntry> matching;

    for (const LtxLogEntry &entry : m_lastDiagnostics) {
        const QString entryPath = entry.file.isEmpty()
        ? m_mainTexFile
        : QFileInfo(entry.file).absoluteFilePath();
        if (entryPath == edPath) {
            matching.append(entry);
        }
    }

    ed->setDiagnostics(matching);
}

void LtxMainWindow::applyDiagnosticsToOpenEditors() const
{
    if (!m_tabWidget) {
        return;
    }

    for (int i = 0; i < m_tabWidget->count(); ++i) {
        applyDiagnosticsToEditor(m_tabWidget->editorAt(i));
    }
}

void LtxMainWindow::compileCurrentProject()
{
    startCompile(true);
}

void LtxMainWindow::startCompile(bool resetAutoInstall)
{
    if (m_mainTexFile.isEmpty() || !m_compiler || m_compiler->isRunning()) {
        return;
    }

    if (resetAutoInstall) {
        m_autoInstallAttempts = 0;
        m_lastInstallLog.clear();
    }

    // save modified project buffers before compiling
    // qt creator yay!
    if (m_tabWidget) {
        for (int i = 0; i < m_tabWidget->count(); ++i) {
            LtxEditor *ed = m_tabWidget->editorAt(i);
            if (ed && !ed->filePath().isEmpty() && ed->isModified()) {
                onAction_F_S_assistant(ed);
            }
        }
    }

    const QString engName = m_pdfPane->selectedEngine();
    LtxCompiler::Engine engine = LtxCompiler::Engine::PdfLaTeX;
    if (engName == QLatin1String("XeLaTeX")) {
        engine = LtxCompiler::Engine::XeLaTeX;
    } else if (engName == QLatin1String("LuaLaTeX")) {
        engine = LtxCompiler::Engine::LuaLaTeX;
    } else if (engName == QLatin1String("LaTeX")) {
        engine = LtxCompiler::Engine::LaTeX;
    }

    m_compiler->compile(m_mainTexFile, engine);
}

void LtxMainWindow::onCompileFinished(bool success, int exitCode, const QString &pdfPath, const QString &logPath)
{
    Q_UNUSED(exitCode);
    m_pdfPane->setCompiling(false);

    m_lastMissingFiles.clear();
    QString rawLogText;
    if (!logPath.isEmpty() && QFileInfo::exists(logPath)) {
        QFile f(logPath);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = f.readAll();
            rawLogText = QString::fromUtf8(raw);
            m_lastDiagnostics = LtxLogParser::parseContent(raw, m_projectDir);
            m_logDrawer->setEntries(m_lastDiagnostics);
            m_lastMissingFiles = LtxLogParser::extractMissingFiles(raw);
        }

        applyDiagnosticsToOpenEditors();
    } else if (!m_compileOutput.isEmpty()) {
        rawLogText = m_compileOutput;
    }

    const bool hasPdf = !pdfPath.isEmpty() && QFileInfo::exists(pdfPath);
    if (hasPdf) {
        m_pdfPane->loadPdf(pdfPath);
    }

    if (success && hasPdf) {
        m_autoInstallAttempts = 0;
        m_lastInstallLog.clear();
        m_logDrawer->setRawLog(rawLogText);
        m_pdfPane->loadPdf(pdfPath);
        m_statusBar->setBuildStatus(tr("Compiled: %1 (%2 errors, %3 warnings)")
            .arg(QFileInfo(pdfPath).fileName())
            .arg(m_logDrawer->errorCount())
            .arg(m_logDrawer->warningCount()));
        if (m_menuBar->T_V_A->isChecked() && m_gitManager && m_gitManager->hasRepository()) {
            m_gitManager->createAutoSnapshot(QFileInfo(m_mainTexFile).fileName());
        }
        return;
    }

    if (!m_lastInstallLog.isEmpty()) {
        m_logDrawer->setRawLog(m_lastInstallLog + QStringLiteral("\n--- Compiler Log ---\n") + rawLogText);
    } else {
        m_logDrawer->setRawLog(rawLogText);
    }

    setLogDrawerVisible(true);
    m_statusBar->setBuildStatus(tr("Compile failed (%1 errors, %2 warnings)")
        .arg(m_logDrawer->errorCount())
        .arg(m_logDrawer->warningCount()));

    if (!m_lastMissingFiles.isEmpty()) {
        m_logDrawer->showMissingPackages(m_lastMissingFiles,
            LtxPackageManager::resolvedTargetDir());
        if (LtxPackageManager::autoInstallEnabled() && !m_pkgManager->isBusy()) {
            if (m_autoInstallAttempts < 5) {
                ++m_autoInstallAttempts;
                onInstallPackagesRequested(m_lastMissingFiles);
            } else {
                m_statusBar->setBuildStatus(tr("Stopped auto-installing after 5 attempts"));
            }
        }
    }
}

void LtxMainWindow::onInstallPackagesRequested(const QStringList &files)
{
    if (!m_pkgManager || m_pkgManager->isBusy() || files.isEmpty()) {
        return;
    }

    const QString header = QStringLiteral("\n--- Package Manager ---\n");
    m_lastInstallLog.append(header);
    if (!m_mainTexFile.isEmpty()) {
        m_compiler->cleanAux(m_mainTexFile);
    }

    m_logDrawer->setInstallingPackage(true);
    m_pdfPane->setCompileEnabled(false);
    m_logDrawer->appendRawLog(header);
    m_pkgManager->resolveAndInstall(files);
}

void LtxMainWindow::onPackageInstallOutput(const QString &chunk)
{
    m_lastInstallLog.append(chunk);
    m_logDrawer->appendRawLog(chunk);
}

void LtxMainWindow::onPackageInstallFinished(bool success, const QStringList &installedPackages)
{
    m_logDrawer->setInstallingPackage(false);
    m_pdfPane->setCompileEnabled(!m_mainTexFile.isEmpty());

    if (success) {
        m_logDrawer->hidePackageBanner();
        m_statusBar->setBuildStatus(tr("Installed [%1]. Recompiling...")
            .arg(installedPackages.join(QStringLiteral(", "))));
        startCompile(false);
    } else {
        m_statusBar->setBuildStatus(tr("Package installation failed"));
    }
}

/*!
    Applies the parsed command-line directives in \a cmd to this window.

    Raises and activates the window, applies optional theme and engine
    overrides, opens specified project directories and files (loading owning
    projects automatically when a file is outside currently open projects),
    populates piped standard input tabs when requested, and triggers optional
    auxiliary cleanup, compilation, or the package manager dialog.
*/
void LtxMainWindow::applyCommandLine(const LtxCommandLine::Result &cmd)
{
    // first is to bring window to front (important for secondary-instance forwarding)
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    raise();
    activateWindow();

    // second is theme override
    if (cmd.theme == QLatin1String("light")) {
        m_menuBar->V_T_L->trigger();
    } else if (cmd.theme == QLatin1String("dark")) {
        m_menuBar->V_T_D->trigger();
    } else if (cmd.theme == QLatin1String("system")) {
        m_menuBar->V_T_S->trigger();
    }

    // third is engine override
    if (cmd.engine == QLatin1String("pdflatex")) {
        m_menuBar->B_E_P->trigger();
    } else if (cmd.engine == QLatin1String("xelatex")) {
        m_menuBar->B_E_X->trigger();
    } else if (cmd.engine == QLatin1String("lualatex")) {
        m_menuBar->B_E_L->trigger();
    }

    // fourth is open project folder if specified
    if (!cmd.projectDir.isEmpty()) {
        loadProject(cmd.projectDir);
    }

    // fifth is open files (with :line[:col] / --line / --column / --read-only)
    if (!cmd.files.isEmpty()) {
        for (const LtxCommandLine::FileTarget &ft : cmd.files) {
            if (!QFileInfo::exists(ft.path)) {
                QMessageBox::warning(this, tr("File Not Found"),
                    tr("Could not open '%1': file does not exist.").arg(ft.path));
                continue;
            }

            const QString absFile = QFileInfo(ft.path).absoluteFilePath();

            // Check if absFile belongs to any already-opened project
            QString owningProject;
            for (auto it = m_projectMainFiles.cbegin(); it != m_projectMainFiles.cend(); ++it) {
                const QString projDir = QDir::cleanPath(it.key());
                if (absFile == projDir || absFile.startsWith(projDir + QLatin1Char('/'))) {
                    if (projDir.length() > owningProject.length()) {
                        owningProject = projDir;
                    }
                }
            }

            if (!owningProject.isEmpty()) {
                if (m_projectDir != owningProject) {
                    loadProject(owningProject);
                }
            } else {
                loadProject(QFileInfo(absFile).absolutePath());
            }

            if (ft.line > 0) {
                onNavigateToLocation(absFile, ft.line - 1, qMax(0, ft.column - 1));
            } else if (m_tabWidget) {
                if (LtxEditor *ed = m_tabWidget->openEditor(absFile)) {
                    m_stackedWidget->setCurrentWidget(m_tabWidget);
                    applyDiagnosticsToEditor(ed);
                }
            }

            if (cmd.readOnly) {
                if (LtxEditor *ed = findEditorByPath(absFile)) {
                    ed->setReadOnly(true);
                    if (LtxTabWidget *tabs = tabWidgetForPath(absFile)) {
                        const int idx = tabs->indexOf(ed);
                        if (idx >= 0) {
                            tabs->setTabToolTip(idx, tr("%1 [Read-Only]").arg(absFile));
                        }
                    }
                }
            }
        }
    }

    // sixth is piped stdin (--stdin)
    if (cmd.readStdin) {
        if (m_projectDir.isEmpty()) {
            const QString fallbackDir = cmd.workingDirectory.isEmpty()
                ? QDir::currentPath()
                : cmd.workingDirectory;
            loadProject(fallbackDir);
        }

        if (m_tabWidget) {
            auto *ed = new LtxEditor(m_tabWidget);
            ed->setText(cmd.stdinContent);
            ed->setModified(!cmd.stdinContent.isEmpty());
            ed->setReadOnly(cmd.readOnly);
            const int idx = m_tabWidget->addTab(ed, tr("stdin"));
            if (cmd.readOnly) {
                m_tabWidget->setTabToolTip(idx, tr("stdin [Read-Only]"));
            }
            m_tabWidget->setCurrentIndex(idx);
            m_stackedWidget->setCurrentWidget(m_tabWidget);
            ed->setFocus();
        }
    }

    m_stackedWidget->updatePage();
    m_tabWidget = m_stackedWidget->currentTabWidget();
    updateMenuAndTitle();

    // seventh is build / clean / packages
    if (cmd.cleanAux && !m_mainTexFile.isEmpty()) {
        m_compiler->cleanAux(m_mainTexFile);
        m_statusBar->setBuildStatus(tr("Cleaned auxiliary files"));
    }

    if (cmd.buildOnOpen && !m_mainTexFile.isEmpty()) {
        compileCurrentProject();
    }

    if (cmd.openPackages) {
        QTimer::singleShot(0, this, &LtxMainWindow::onChangePackageLocationRequested);
    }
}

void LtxMainWindow::refreshGitRepositoryContext()
{
    if (!m_gitManager) {
        return;
    }

    if (m_projectDir.isEmpty()) {
        m_gitManager->discoverRepository(QString(), QString());
        return;
    }

    LtxEditor *cur = currentEditor();
    const QString activeFileDir = (cur && !cur->filePath().isEmpty())
        ? QFileInfo(cur->filePath()).absolutePath()
        : QString();
    m_gitManager->discoverRepository(m_projectDir, activeFileDir);
}

void LtxMainWindow::onGitRepositoryChanged(const LtxGitRepoInfo &info)
{
    Q_UNUSED(info);
    updateMenuAndTitle();
    if (m_historyDialog) {
        LtxEditor *cur = currentEditor();
        m_historyDialog->setProjectContext(m_projectDir, cur ? cur->filePath() : QString());
    }
}

void LtxMainWindow::onGitFilesModified(const QStringList &absFilePaths)
{
    for (const QString &absPath : absFilePaths) {
        m_savingPaths.insert(absPath);

        if (LtxEditor *ed = findEditorByPath(absPath)) {
            if (QFileInfo::exists(absPath)) {
                ed->openFile(absPath);
            } else if (LtxTabWidget *tabs = tabWidgetForPath(absPath)) {
                tabs->closeTabByPath(absPath);
            }
        }

        m_savingPaths.remove(absPath);
    }

    if (LtxOutlineTree *outline = m_sidebar->outlineTree()) {
        outline->refresh();
    }
}

void LtxMainWindow::onAction_T_V_E(bool checked)
{
    if (m_projectDir.isEmpty() || !m_gitManager) {
        return;
    }

    if (m_gitManager->hasRepository()) {
        if (!checked) {
            QSignalBlocker blocker(m_menuBar->T_V_E);
            m_menuBar->T_V_E->setChecked(true);
            QMessageBox::information(
                this, tr("Git Repository Active"),
                tr("Local Git tracking is active at:\n%1\n\n"
                    "TeXnical will never delete your .git folder automatically.")
                        .arg(m_gitManager->repositoryWorkDir()));
        }

        return;
    }

    if (!checked) {
        return;
    }

    const QMessageBox::StandardButton ans = QMessageBox::question(
        this,
        tr("Enable Local Git Tracking"),
        tr("Initialize a local Git repository in:\n%1\n\n"
            "Add a .gitignore for LaTeX build artifacts (*.aux, *.log, *.synctex.gz, ...)?")
                .arg(m_projectDir),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
        QMessageBox::Yes);

    if (ans == QMessageBox::Cancel) {
        QSignalBlocker blocker(m_menuBar->T_V_E);
        m_menuBar->T_V_E->setChecked(false);
        return;
    }

    m_gitManager->initRepository(m_projectDir, QStringLiteral("main"), ans == QMessageBox::Yes, false);
}

void LtxMainWindow::onAction_T_V_C()
{
    if (!m_gitManager || !m_gitManager->hasRepository()) {
        return;
    }

    bool ok = false;
    const QString label = QInputDialog::getText(
        this, tr("Create Labeled Snapshot"), tr("Snapshot label:"),
        QLineEdit::Normal, QString(), &ok);

    if (!ok || label.trimmed().isEmpty()) {
        return;
    }

    onAction_F_L();
    m_gitManager->createLabeledSnapshot(label.trimmed());
}

void LtxMainWindow::onAction_T_V_B()
{
    if (m_projectDir.isEmpty() || !m_gitManager) {
        return;
    }

    LtxEditor *cur = currentEditor();
    const QString activeFile = cur ? cur->filePath() : QString();

    if (!m_historyDialog) {
        m_historyDialog = new LtxHistoryDialog(m_gitManager, m_projectDir, activeFile, this);
        m_historyDialog->setLiveBufferProvider([this](const QString &absPath, QByteArray &outUtf8) {
            if (LtxEditor *ed = findEditorByPath(absPath)) {
                outUtf8 = ed->text().toUtf8();
                return true;
            }
            return false;
        });

        connect(m_historyDialog, &LtxHistoryDialog::openFileRequested,
                this, &LtxMainWindow::onNavigateToLocation);
        connect(m_historyDialog, &LtxHistoryDialog::saveDirtyBuffersRequested,
                this, &LtxMainWindow::onAction_F_L);
    } else {
        m_historyDialog->setProjectContext(m_projectDir, activeFile);
    }

    m_historyDialog->applyColorScheme(LtxColorScheme::forMode(LtxColorScheme::modeFromSettings()));
    m_historyDialog->show();
    m_historyDialog->raise();
    m_historyDialog->activateWindow();
}

void LtxMainWindow::onAction_T_C()
{
    QString token;
    QWidget *fw = QApplication::focusWidget();

    if (fw && m_logDrawer && (fw == m_logDrawer || m_logDrawer->isAncestorOf(fw))) {
        token = m_logDrawer->selectedDiagnosticHelpHint();
    } else if (LtxEditor *ed = currentEditor()) {
        if (fw == ed || ed->isAncestorOf(fw) || ed->underMouse()) {
            token = ed->contextHelpToken(true);
        }
    }

    if (!m_commandRefDialog) {
        m_commandRefDialog = new LtxCommandRefDialog(this);
        connect(m_commandRefDialog, &LtxCommandRefDialog::insertSnippetRequested,
                this, [this](const QString &snippet, bool isEnv) {
                    if (LtxEditor *ed = currentEditor()) {
                        if (isEnv) {
                            ed->insertEnvironmentSnippet(snippet);
                        } else {
                            ed->insertCommandWrapper(snippet);
                        }
                    }
                });
    }

    if (token.isEmpty()) {
        m_commandRefDialog->openOverview();
    } else {
        m_commandRefDialog->openForToken(token);
    }

    m_commandRefDialog->show();
    m_commandRefDialog->raise();
    m_commandRefDialog->activateWindow();
}

void LtxMainWindow::onAction_H_L()
{
    if (!m_commandRefDialog) {
        m_commandRefDialog = new LtxCommandRefDialog(this);
        connect(m_commandRefDialog, &LtxCommandRefDialog::insertSnippetRequested,
                this, [this](const QString &snippet, bool isEnv) {
                    if (LtxEditor *ed = currentEditor()) {
                        if (isEnv) {
                            ed->insertEnvironmentSnippet(snippet);
                        } else {
                            ed->insertCommandWrapper(snippet);
                        }
                    }
                });
    }

    m_commandRefDialog->openOverview();
    m_commandRefDialog->show();
    m_commandRefDialog->raise();
    m_commandRefDialog->activateWindow();
}

void LtxMainWindow::onAction_T_P()
{
    LtxPreferencesDialog dlg(m_menuBar, this);
    connect(&dlg, &LtxPreferencesDialog::openPackageManagerRequested,
            this, &LtxMainWindow::onChangePackageLocationRequested);
    connect(&dlg, &LtxPreferencesDialog::openGitManagerRequested,
            this, &LtxMainWindow::onAction_T_V_B);
    connect(&dlg, &LtxPreferencesDialog::openUserDictionaryRequested, this, [this]() {
        LtxUserDictDialog ud(this);
        ud.exec();
    });

    connect(&dlg, &LtxPreferencesDialog::preferencesApplied, this, [this]() {
        DEF_SETTINGS;
        {
            QSignalBlocker b(m_menuBar->T_S_I);
            m_menuBar->T_S_I->setChecked(GET_SETTINGS_WITH("Tools/InlineSpellcheck", bool, true));
        }

        {
            QSignalBlocker b(m_menuBar->B_A);
            m_menuBar->B_A->setChecked(GET_SETTINGS_WITH("Build/AutoCompileOnSave", bool, false));
        }

        const QString defEng = GET_SETTINGS_WITH("Build/Engine", QString, QStringLiteral("pdfLaTeX"));
        m_pdfPane->setSelectedEngine(defEng);
        m_menuBar->B_E_P->setChecked(defEng == QLatin1String("pdfLaTeX"));
        m_menuBar->B_E_X->setChecked(defEng == QLatin1String("XeLaTeX"));
        m_menuBar->B_E_L->setChecked(defEng == QLatin1String("LuaLaTeX"));

        const auto mode = LtxColorScheme::modeFromSettings();
        m_menuBar->V_T_L->setChecked(mode == LtxColorScheme::Light);
        m_menuBar->V_T_D->setChecked(mode == LtxColorScheme::Dark);
        m_menuBar->V_T_S->setChecked(mode == LtxColorScheme::System);

        if (m_sessionSaveTimer) {
            m_sessionSaveTimer->setInterval(GET_SETTINGS_WITH("Session/SaveIntervalMs", int, 1500));
        }

        const LtxColorScheme scheme = LtxColorScheme::effectiveScheme();
        for (const QString &projDir : m_stackedWidget->projectDirectories()) {
            if (LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(projDir)) {
                for (int i = 0; i < tabs->count(); ++i) {
                    if (LtxEditor *ed = tabs->editorAt(i)) {
                        ed->applyDefaultSettings();
                    }
                }
            }
        }

        if (m_historyDialog) {
            m_historyDialog->applyColorScheme(scheme);
        }

        updateMenuAndTitle();
    });

    dlg.exec();
}

void LtxMainWindow::insertWizardLatex(LtxEditor *ed, const QString &latex, const QStringList &packages,
    bool ensurePreamblePackages)
{
    if (!ed || ed->isReadOnly() || latex.isEmpty()) {
        return;
    }

    ed->beginUndoAction();

    const int pos = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
    const QByteArray utf8 = latex.toUtf8();
    if (ed->hasSelectedText()) {
        int s = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));
        int e = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));
        if (s > e) qSwap(s, e);
        ed->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, s, e);
        ed->SendScintilla(QsciScintillaBase::SCI_REPLACETARGET, utf8.size(), utf8.constData());
        ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, (int)(s + utf8.size()));
    } else {
        ed->SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, utf8.constData());
        ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, (int)(pos + utf8.size()));
    }

    if (ensurePreamblePackages && !packages.isEmpty()) {
        const QString text = ed->text();
        const int beginDoc = text.indexOf(QStringLiteral("\\begin{document}"));
        if (beginDoc > 0) {
            const QString preamble = text.left(beginDoc);
            QStringList toInsert;
            for (const QString &pkg : packages) {
                if (!preamble.contains(QStringLiteral("{%1}").arg(pkg))) {
                    toInsert << QStringLiteral("\\usepackage{%1}\n").arg(pkg);
                }
            }

            if (!toInsert.isEmpty()) {
                const QByteArray pkgBytes = toInsert.join(QString()).toUtf8();
                const int insertBytePos = preamble.toUtf8().size();
                ed->SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, insertBytePos, pkgBytes.constData());
            }
        }
    }

    ed->endUndoAction();
    ed->setFocus();
}

void LtxMainWindow::onAction_I_T()
{
    LtxEditor *ed = currentEditor();
    if (!ed) return;

    LtxTableWizardDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        insertWizardLatex(ed, dlg.generatedLatex(), dlg.requiredPackages(),
            dlg.shouldAddPackagesToPreamble());
    }
}

void LtxMainWindow::onAction_I_F()
{
    LtxEditor *ed = currentEditor();
    if (!ed) return;

    const QString docDir = ed->filePath().isEmpty()
        ? m_projectDir
        : QFileInfo(ed->filePath()).absolutePath();
    LtxFigureWizardDialog dlg(m_projectDir, docDir, this);
    if (dlg.exec() == QDialog::Accepted) {
        dlg.performCopyToProjectFigures();
        insertWizardLatex(ed, dlg.generatedLatex(), dlg.requiredPackages(),
            dlg.shouldAddPackagesToPreamble());
    }
}

void LtxMainWindow::onAction_I_Z()
{
    LtxEditor *ed = currentEditor();
    if (!ed) return;

    LtxTikzWizardDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        insertWizardLatex(ed, dlg.generatedLatex(), dlg.requiredPackages(),
            dlg.shouldAddPackagesToPreamble());
    }
}

void LtxMainWindow::openCommandPalette(const QString &prefix)
{
    if (!m_commandPalette) {
        m_commandPalette = new LtxCommandPalette(m_menuBar, this);
        m_commandPalette->setContextProvider([this]() {
            LtxCommandPalette::ContextSnapshot snap;
            snap.activeProjectDir = m_projectDir;
            snap.openProjectDirs = m_stackedWidget->projectDirectories();
            DEF_SETTINGS;
            snap.recentProjectDirs = GET_SETTINGS_WITH("Project/Recent", QStringList, QStringList());

            for (const QString &proj : snap.openProjectDirs) {
                LtxTabWidget *tabs = m_stackedWidget->tabWidgetForProject(proj);
                if (!tabs) continue;
                for (int i = 0; i < tabs->count(); ++i) {
                    if (LtxEditor *ed = tabs->editorAt(i)) {
                        if (!ed->filePath().isEmpty()) {
                            snap.openTabs.append({ed->filePath(), proj, ed->isModified()});
                        }
                    }
                }
            }

            if (LtxProjectIndexer *idx = m_projectIndexers.value(m_projectDir, nullptr)) {
                snap.labels = idx->allLabels();
                snap.bibEntries = idx->allBibEntries();
            }

            if (LtxEditor *cur = currentEditor()) {
                snap.currentEditorLineCount = cur->lines();
            }
            return snap;
        });

        connect(m_commandPalette, &LtxCommandPalette::actionSelected, this, [](QAction *act) {
            if (act && act->isEnabled()) {
                act->trigger();
            }
        });

        connect(m_commandPalette, &LtxCommandPalette::openProjectSelected,
                this, &LtxMainWindow::loadProject);
        connect(m_commandPalette, &LtxCommandPalette::openFileSelected,
                this, [this](const QString &filePath, int line0, int col0) {
                    if (line0 >= 0) {
                        onNavigateToLocation(filePath, line0, col0);
                        return;
                    }

                    const QString cleanAbs = QDir::cleanPath(QFileInfo(filePath).absoluteFilePath());
                    for (const QString &proj : m_stackedWidget->projectDirectories()) {
                        if (cleanAbs.startsWith(proj + QLatin1Char('/'))) {
                            if (m_projectDir != proj) loadProject(proj);
                            break;
                        }
                    }

                    if (m_tabWidget) {
                        m_tabWidget->openEditor(cleanAbs);
                        m_stackedWidget->setCurrentWidget(m_tabWidget);
                        updateMenuAndTitle();
                    }
                });

        connect(m_commandPalette, &LtxCommandPalette::gotoLineSelected, this, [this](int line1) {
            if (LtxEditor *ed = currentEditor()) {
                const int target = qBound(0, line1 - 1, ed->lines() - 1);
                ed->setCursorPosition(target, 0);
                ed->ensureLineVisible(target);
                ed->setFocus();
            }
        });
    }

    m_commandPalette->openWithPrefix(prefix);
}

/*!
    \reimp
*/
bool LtxMainWindow::eventFilter(QObject *watched, QEvent *event)
{
    Q_UNUSED(watched);

    if (isActiveWindow()) {
        if (event->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (ke->key() == Qt::Key_Shift && !ke->isAutoRepeat()
                && ke->modifiers() == Qt::ShiftModifier) {
                m_shiftPressedAlone = true;
            } else {
                m_shiftPressedAlone = false;
            }
        } else if (event->type() == QEvent::KeyRelease) {
            auto *ke = static_cast<QKeyEvent *>(event);
            if (ke->key() == Qt::Key_Shift && !ke->isAutoRepeat() && m_shiftPressedAlone) {
                m_shiftPressedAlone = false;

                if (m_doubleShiftTimer.isValid() && m_doubleShiftTimer.elapsed() <= 350) {
                    m_doubleShiftTimer.invalidate();
                    openCommandPalette(QString());
                    return true;
                }

                m_doubleShiftTimer.restart();
            } else if (ke->key() != Qt::Key_Shift) {
                m_shiftPressedAlone = false;
            }
        }
    }

    return QMainWindow::eventFilter(watched, event);
}

void LtxMainWindow::autoDetectMainTexIfEmpty(const QString &candidateTexPath)
{
    if (m_projectDir.isEmpty() || !m_mainTexFile.isEmpty()) {
        return;
    }

    QString detected = detectMainTexFile(m_projectDir);
    if (detected.isEmpty() && !candidateTexPath.isEmpty()) {
        const QFileInfo fi(candidateTexPath);
        if (fi.exists() && fi.suffix().compare(QLatin1String("tex"), Qt::CaseInsensitive) == 0) {
            const QString abs = QDir::cleanPath(fi.absoluteFilePath());
            if (abs.startsWith(m_projectDir + QLatin1Char('/'))) {
                detected = abs;
            }
        }
    }

    if (!detected.isEmpty()) {
        onSetMainTexRequested(detected);
        refreshProjectPdfPreview();
    }
}

void LtxMainWindow::routeEditAction(unsigned int sciMsg)
{
    QWidget *fw = QApplication::focusWidget();
    if (!fw) return;

    if (LtxEditor *ed = qobject_cast<LtxEditor *>(fw)) {
        ed->SendScintilla(sciMsg);
        return;
    }

    if (fw->parentWidget()) {
        if (LtxEditor *ed = qobject_cast<LtxEditor *>(fw->parentWidget())) {
            ed->SendScintilla(sciMsg);
            return;
        }
    }

    if (LtxPdfView *pdf = qobject_cast<LtxPdfView *>(fw)) {
        if (sciMsg == QsciScintillaBase::SCI_COPY) pdf->copySelection();
        else if (sciMsg == QsciScintillaBase::SCI_SELECTALL) pdf->selectAllText();
        return;
    }

    if (fw->parentWidget()) {
        if (LtxPdfView *pdf = qobject_cast<LtxPdfView *>(fw->parentWidget())) {
            if (sciMsg == QsciScintillaBase::SCI_COPY) pdf->copySelection();
            else if (sciMsg == QsciScintillaBase::SCI_SELECTALL) pdf->selectAllText();
            return;
        }
    }

    if (auto *le = qobject_cast<QLineEdit *>(fw)) {
        if (sciMsg == QsciScintillaBase::SCI_UNDO) le->undo();
        else if (sciMsg == QsciScintillaBase::SCI_REDO) le->redo();
        else if (sciMsg == QsciScintillaBase::SCI_CUT) le->cut();
        else if (sciMsg == QsciScintillaBase::SCI_COPY) le->copy();
        else if (sciMsg == QsciScintillaBase::SCI_PASTE) le->paste();
        else if (sciMsg == QsciScintillaBase::SCI_SELECTALL) le->selectAll();
        return;
    }

    if (auto *pte = qobject_cast<QPlainTextEdit *>(fw)) {
        if (sciMsg == QsciScintillaBase::SCI_UNDO) pte->undo();
        else if (sciMsg == QsciScintillaBase::SCI_REDO) pte->redo();
        else if (sciMsg == QsciScintillaBase::SCI_CUT) pte->cut();
        else if (sciMsg == QsciScintillaBase::SCI_COPY) pte->copy();
        else if (sciMsg == QsciScintillaBase::SCI_PASTE) pte->paste();
        else if (sciMsg == QsciScintillaBase::SCI_SELECTALL) pte->selectAll();
        return;
    }

    if (auto *te = qobject_cast<QTextEdit *>(fw)) {
        if (sciMsg == QsciScintillaBase::SCI_UNDO) te->undo();
        else if (sciMsg == QsciScintillaBase::SCI_REDO) te->redo();
        else if (sciMsg == QsciScintillaBase::SCI_CUT) te->cut();
        else if (sciMsg == QsciScintillaBase::SCI_COPY) te->copy();
        else if (sciMsg == QsciScintillaBase::SCI_PASTE) te->paste();
        else if (sciMsg == QsciScintillaBase::SCI_SELECTALL) te->selectAll();
        return;
    }

    if (auto *tbl = qobject_cast<QTableWidget *>(fw)) {
        if (sciMsg == QsciScintillaBase::SCI_COPY && tbl->currentRow() >= 0) {
            QStringList cols;
            for (int c = 0; c < tbl->columnCount(); ++c) {
                if (auto *it = tbl->item(tbl->currentRow(), c)) cols << it->text();
            }
            QGuiApplication::clipboard()->setText(cols.join(QLatin1Char('\t')));
        } else if (sciMsg == QsciScintillaBase::SCI_SELECTALL) {
            tbl->selectAll();
        }

        return;
    }

    if (auto *tree = qobject_cast<QTreeWidget *>(fw)) {
        if (sciMsg == QsciScintillaBase::SCI_COPY && tree->currentItem()) {
            QGuiApplication::clipboard()->setText(tree->currentItem()->text(0));
        } else if (sciMsg == QsciScintillaBase::SCI_SELECTALL) {
            tree->selectAll();
        }

        return;
    }
}

void LtxMainWindow::updateEditActionsForFocus()
{
    QWidget *fw = QApplication::focusWidget();
    const bool inPdf = fw && (qobject_cast<LtxPdfView *>(fw)
        || (fw->parentWidget() && qobject_cast<LtxPdfView *>(fw->parentWidget())));
    const bool inTextInput = fw && (qobject_cast<QLineEdit *>(fw)
        || qobject_cast<QPlainTextEdit *>(fw)
        || qobject_cast<QTextEdit *>(fw));
    const bool inItemView = fw && (qobject_cast<QTableWidget *>(fw) || qobject_cast<QTreeWidget *>(fw));
    const bool inEditor = (currentEditor() != nullptr)
        && fw && (fw == currentEditor() || currentEditor()->isAncestorOf(fw));

    if (inPdf) {
        m_menuBar->E_C->setEnabled(true);
        m_menuBar->E_A->setEnabled(true);
        m_menuBar->E_U->setEnabled(false);
        m_menuBar->E_R->setEnabled(false);
        m_menuBar->E_T->setEnabled(false);
        m_menuBar->E_P->setEnabled(false);
    } else if (inTextInput) {
        m_menuBar->E_U->setEnabled(true);
        m_menuBar->E_R->setEnabled(true);
        m_menuBar->E_T->setEnabled(true);
        m_menuBar->E_C->setEnabled(true);
        m_menuBar->E_P->setEnabled(true);
        m_menuBar->E_A->setEnabled(true);
    } else if (inItemView) {
        m_menuBar->E_C->setEnabled(true);
        m_menuBar->E_A->setEnabled(true);
        m_menuBar->E_U->setEnabled(false);
        m_menuBar->E_R->setEnabled(false);
        m_menuBar->E_T->setEnabled(false);
        m_menuBar->E_P->setEnabled(false);
    } else {
        const bool edOk = inEditor;
        m_menuBar->E_U->setEnabled(edOk);
        m_menuBar->E_R->setEnabled(edOk);
        m_menuBar->E_T->setEnabled(edOk);
        m_menuBar->E_C->setEnabled(edOk);
        m_menuBar->E_P->setEnabled(edOk);
        m_menuBar->E_A->setEnabled(edOk);
    }
}

void LtxMainWindow::onAction_T_M()
{
    if (!m_texLiveManager) return;
    LtxTexLiveManagerDialog dlg(m_texLiveManager, this);
    dlg.exec();
}

LTX_END_NAMESPACE
