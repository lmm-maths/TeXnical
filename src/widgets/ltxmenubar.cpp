#include <QFileInfo>

#include <editor/LtxEditor>
#include <widgets/LtxMenuBar>

LTX_NAMESPACE

/*!
    \class LtxMenuBar
    \inmodule TeXnical
    \brief Defines the application menu bar, actions, and exclusive action groups.

    LtxMenuBar constructs the \gui File, \gui Edit, \gui View, \gui Insert,
    \gui Build, \gui Tools, \gui Window, and \gui Help menus along with up to
    ten recent-project slots and synchronized action groups for PDF view mode,
    theme, and build engine.
*/

/*!
    Constructs the LtxMenuBar and populates all menus, actions, and action
    groups with the given \a parent.
*/
LtxMenuBar::LtxMenuBar(QWidget *parent)
    : QMenuBar(parent)
{
    setObjectName("menuBar");

    F = new LtxGeneralMenu(this, tr("&File"));
    F_N = new LtxGeneralAction(F, tr("&New Project..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), true);
    F_F = new LtxGeneralAction(F, tr("New &File in Project..."), QKeySequence::New);
    F_O = new LtxGeneralAction(F, tr("&Open Project Folder..."), QKeySequence::Open, true);
    F_R = new LtxGeneralMenu(F, tr("Open &Recent Projects"));
    createRecentProjectActions();
    F_R->addSeparator();
    F_R_C = new LtxGeneralAction(F_R, tr("&Clear Recent Projects"), QKeySequence(), true);
    F_R_L = new LtxGeneralAction(F_R, tr("Open &Latest Project"), QKeySequence(), true);
    F_T = new LtxGeneralAction(F, tr("New from &Template..."), QKeySequence());
    F->addSeparator();
    F_S = new LtxGeneralAction(F, tr("&Save"), QKeySequence::Save);
    F_A = new LtxGeneralAction(F, tr("Save &As..."), QKeySequence::SaveAs);
    F_L = new LtxGeneralAction(F, tr("Save A&ll"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    F_E = new LtxGeneralAction(F, tr("R&eload from Disk"));
    F->addSeparator();
    F_M = new LtxGeneralAction(F, tr("Set as &Main .tex File"));
    F_D = new LtxGeneralMenu(F, tr("Open Project &Directory"));
    F_D_F = new LtxGeneralAction(F_D, tr("&File Manager"));
    F_D_T = new LtxGeneralAction(F_D, tr("&Terminal"));
    F->addSeparator();
    F_C = new LtxGeneralAction(F, tr("&Close Tab"), QKeySequence(Qt::CTRL | Qt::Key_W));
    F_H = new LtxGeneralAction(F, tr("Close Ot&hers"));
    F_B = new LtxGeneralAction(F, tr("Close All Ta&bs"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W));
    F_P = new LtxGeneralAction(F, tr("Close &Project"));
    F->addSeparator();
    F_Q = new LtxGeneralAction(F, tr("&Quit"), QKeySequence::Quit, true);

    E = new LtxGeneralMenu(this, tr("&Edit"));
    E_U = new LtxGeneralAction(E, tr("&Undo"), QKeySequence::Undo);
    E_R = new LtxGeneralAction(E, tr("&Redo"), QKeySequence::Redo);
    E->addSeparator();
    E_T = new LtxGeneralAction(E, tr("Cu&t"), QKeySequence::Cut);
    E_C = new LtxGeneralAction(E, tr("&Copy"), QKeySequence::Copy);
    E_P = new LtxGeneralAction(E, tr("&Paste"), QKeySequence::Paste);
    E_A = new LtxGeneralAction(E, tr("Select &All"), QKeySequence::SelectAll);
    E->addSeparator();
    E_F = new LtxGeneralAction(E, tr("&Find && Replace..."), QKeySequence::Find);
    E_O = new LtxGeneralAction(E, tr("Find in Pr&oject..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
    E_G = new LtxGeneralAction(E, tr("&Go to Line..."), QKeySequence(Qt::CTRL | Qt::Key_G));
    E_B = new LtxGeneralAction(E, tr("Go to Matching &Brace"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G));
    E->addSeparator();
    E_M = new LtxGeneralAction(E, tr("Toggle Co&mment"), QKeySequence(Qt::CTRL | Qt::Key_K));
    E_I = new LtxGeneralMenu(E, tr("&Indentation"));
    E_I_I = new LtxGeneralAction(E_I, tr("&Increase Indentation"));
    E_I_D = new LtxGeneralAction(E_I, tr("&Decrease Indentation"));
    E_I_S = new LtxGeneralAction(E_I, tr("Tabs to &Spaces"));
    E_L = new LtxGeneralMenu(E, tr("&Line Operations"));
    E_L_D = new LtxGeneralAction(E_L, tr("&Duplicate Line"), QKeySequence(Qt::CTRL | Qt::Key_D));
    E_L_L = new LtxGeneralAction(E_L, tr("&Delete Line"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K));
    E_L_U = new LtxGeneralAction(E_L, tr("Move &Up"), QKeySequence(Qt::ALT | Qt::Key_Up));
    E_L_W = new LtxGeneralAction(E_L, tr("Move Do&wn"), QKeySequence(Qt::ALT | Qt::Key_Down));
    E_L_T = new LtxGeneralAction(E_L, tr("Remove &Trailing Whitespace"));
    E->addSeparator();
    E_V = new LtxGeneralAction(E, tr("Toggle O&vertype"), QKeySequence(Qt::Key_Insert), false, true, false);

    V = new LtxGeneralMenu(this, tr("&View"));
    V_F = new LtxGeneralAction(V, tr("&Full Screen"), QKeySequence::FullScreen, true, true, false);
    V->addSeparator();
    V_Z = new LtxGeneralMenu(V, tr("Editor &Zoom"));
    V_Z_I = new LtxGeneralAction(V_Z, tr("Zoom &In"), QKeySequence::ZoomIn);
    V_Z_O = new LtxGeneralAction(V_Z, tr("Zoom &Out"), QKeySequence::ZoomOut);
    V_Z_R = new LtxGeneralAction(V_Z, tr("&Reset Zoom (100%)"), QKeySequence(Qt::CTRL | Qt::Key_0));
    V_P = new LtxGeneralMenu(V, tr("&PDF Zoom"));
    V_P_I = new LtxGeneralAction(V_P, tr("Zoom &In"));
    V_P_O = new LtxGeneralAction(V_P, tr("Zoom &Out"));
    V_P->addSeparator();
    V_P_W = new LtxGeneralAction(V_P, tr("Fit &Width"), QKeySequence(), false, true, true);
    V_P_P = new LtxGeneralAction(V_P, tr("Fit &Page"), QKeySequence(), false, true, false);
    V_P->addSeparator();
    V_P_S = new LtxGeneralAction(V_P, tr("&Single Page"), QKeySequence(), false, true, false);
    V_P_M = new LtxGeneralAction(V_P, tr("&Multi-Page"), QKeySequence(), false, true, true);
    V->addSeparator();
    V_W = new LtxGeneralAction(V, tr("&Word Wrap"), QKeySequence(), false, true, true);
    V_L = new LtxGeneralAction(V, tr("Show &Line Numbers"), QKeySequence(), false, true, true);
    V_S = new LtxGeneralAction(V, tr("Show &Whitespace"), QKeySequence(), false, true, false);
    V_I = new LtxGeneralAction(V, tr("Show &Indentation Guides"), QKeySequence(), false, true, true);
    V->addSeparator();
    V_O = new LtxGeneralMenu(V, tr("F&olding"));
    V_O_H = new LtxGeneralAction(V_O, tr("Fold &Here"));
    V_O_A = new LtxGeneralAction(V_O, tr("Fold &All"));
    V_O_E = new LtxGeneralAction(V_O, tr("&Expand All"));
    V->addSeparator();
    V_T = new LtxGeneralMenu(V, tr("&Theme"));
    V_T_L = new LtxGeneralAction(V_T, tr("&Light"), QKeySequence(), true, true, false);
    V_T_D = new LtxGeneralAction(V_T, tr("&Dark"), QKeySequence(), true, true, false);
    V_T_S = new LtxGeneralAction(V_T, tr("&System Default"), QKeySequence(), true, true, true);

    I = new LtxGeneralMenu(this, tr("&Insert"));
    I_T = new LtxGeneralAction(I, tr("&Table Wizard..."));
    I_F = new LtxGeneralAction(I, tr("&Figure / Image..."));
    I_Z = new LtxGeneralAction(I, tr("Tik&Z / Plot Wizard..."));
    I->addSeparator();
    I_S = new LtxGeneralMenu(I, tr("&Sectioning"));
    I_S_P = new LtxGeneralAction(I_S, tr("&Part"));
    I_S_C = new LtxGeneralAction(I_S, tr("&Chapter"));
    I_S_S = new LtxGeneralAction(I_S, tr("&Section"));
    I_S_U = new LtxGeneralAction(I_S, tr("S&ubsection"));
    I_S_B = new LtxGeneralAction(I_S, tr("Su&bsubsection"));
    I_E = new LtxGeneralMenu(I, tr("&Environments"));
    I_E_E = new LtxGeneralAction(I_E, tr("&Equation"));
    I_E_A = new LtxGeneralAction(I_E, tr("&Align"));
    I_E_I = new LtxGeneralAction(I_E, tr("&Itemize"));
    I_E_N = new LtxGeneralAction(I_E, tr("E&numerate"));
    I_E_F = new LtxGeneralAction(I_E, tr("&Figure"));
    I_E_T = new LtxGeneralAction(I_E, tr("&Table"));
    I_E_V = new LtxGeneralAction(I_E, tr("&Verbatim"));
    I_O = new LtxGeneralMenu(I, tr("F&ormatting"));
    I_O_B = new LtxGeneralAction(I_O, tr("&Bold (\\textbf)"), QKeySequence::Bold);
    I_O_I = new LtxGeneralAction(I_O, tr("&Italic (\\textit)"), QKeySequence::Italic);
    I_O_U = new LtxGeneralAction(I_O, tr("&Underline (\\underline)"), QKeySequence::Underline);
    I_O_T = new LtxGeneralAction(I_O, tr("&Typewriter (\\texttt)"));
    I_O_E = new LtxGeneralAction(I_O, tr("&Emphasis (\\emph)"));
    I_R = new LtxGeneralMenu(I, tr("&References"));
    I_R_L = new LtxGeneralAction(I_R, tr("&Label"));
    I_R_R = new LtxGeneralAction(I_R, tr("&Ref"));
    I_R_C = new LtxGeneralAction(I_R, tr("&Cite"));
    I_R_F = new LtxGeneralAction(I_R, tr("&Footnote"));
    I->addSeparator();
    I_M = new LtxGeneralAction(I, tr("Sy&mbol && Snippet Drawer..."));

    B = new LtxGeneralMenu(this, tr("&Build"));
    B_R = new LtxGeneralAction(B, tr("&Recompile"), QKeySequence(Qt::CTRL | Qt::Key_Return));
    B_S = new LtxGeneralAction(B, tr("&Stop Compilation"));
    B->addSeparator();
    B_E = new LtxGeneralMenu(B, tr("&Engine"));
    B_E_P = new LtxGeneralAction(B_E, tr("&pdfLaTeX"), QKeySequence(), true, true, true);
    B_E_X = new LtxGeneralAction(B_E, tr("&XeLaTeX"), QKeySequence(), true, true, false);
    B_E_L = new LtxGeneralAction(B_E, tr("&LuaLaTeX"), QKeySequence(), true, true, false);
    B_A = new LtxGeneralAction(B, tr("&Auto-Compile on Save"), QKeySequence(), true, true, false);
    B->addSeparator();
    B_F = new LtxGeneralAction(B, tr("&Forward Sync (Code -> PDF)"), QKeySequence(Qt::CTRL | Qt::Key_J));
    B_B = new LtxGeneralAction(B, tr("&Backward Sync (PDF -> Code)"));
    B->addSeparator();
    B_C = new LtxGeneralAction(B, tr("&Clean Auxiliary Files"));
    B_V = new LtxGeneralAction(B, tr("&View Raw .log File"));

    T = new LtxGeneralMenu(this, tr("&Tools"));
    T_S = new LtxGeneralMenu(T, tr("&Spellcheck"));
    T_S_I = new LtxGeneralAction(T_S, tr("&Inline Spellcheck"), QKeySequence(), true, true, true);
    T_S_C = new LtxGeneralAction(T_S, tr("&Check Entire Document..."));
    T_S->addSeparator();
    T_S_S = new LtxGeneralAction(T_S, tr("&Select Dictionary"), QKeySequence(), true);
    T_S_M = new LtxGeneralAction(T_S, tr("&Manage User Dictionary..."), QKeySequence(), true);
    T_V = new LtxGeneralMenu(T, tr("&Version History (Git)"));
    T_V_E = new LtxGeneralAction(T_V, tr("&Enable Local Git Tracking"), QKeySequence(), false, true, false);
    T_V_C = new LtxGeneralAction(T_V, tr("&Create Labeled Snapshot..."));
    T_V_A = new LtxGeneralAction(T_V, tr("&Auto-Snapshot on Compile"), QKeySequence(), false, true, false);
    T_V_B = new LtxGeneralAction(T_V, tr("&Browse History && Diff..."));
    T->addSeparator();
    T_C = new LtxGeneralAction(T, tr("Open &Command Reference (F1)"), QKeySequence(Qt::Key_F1), true, false, false);
    T_W = new LtxGeneralAction(T, tr("Project &Word Count..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W));
    T_X = new LtxGeneralAction(T, tr("Te&X Packages..."), QKeySequence(), true, false, false);
    T_M = new LtxGeneralAction(T, tr("TinyTeX && TeX Live &Maintenance..."), QKeySequence(), true, false, false);
    T->addSeparator();
    T_P = new LtxGeneralAction(T, tr("&Preferences..."), QKeySequence::Preferences, true);

    W = new LtxGeneralMenu(this, tr("&Window"));
    W_S = new LtxGeneralAction(W, tr("Project &Sidebar"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B), true, true, true);
    W_O = new LtxGeneralAction(W, tr("File &Outline"), QKeySequence(), true, true, true);
    W_P = new LtxGeneralAction(W, tr("&PDF Preview Pane"), QKeySequence(), true, true, true);
    W_L = new LtxGeneralAction(W, tr("Compile &Log Drawer"), QKeySequence(), true, true, false);
    W_Y = new LtxGeneralAction(W, tr("S&ymbol Drawer"), QKeySequence(), true, true, false);
    W->addSeparator();
    W_B = new LtxGeneralAction(W, tr("Status &Bar"), QKeySequence(), true, true, true);

    H = new LtxGeneralMenu(this, tr("&Help"));
    H_L = new LtxGeneralAction(H, tr("&LaTeX2e Reference"), QKeySequence(), true);
    H->addSeparator();
    H_A = new LtxGeneralAction(H, tr("&About TeXnical..."), QKeySequence(), true);
    H_Q = new LtxGeneralAction(H, tr("About &Qt..."), QKeySequence(), true);
    H_S = new LtxGeneralAction(H, tr("&Show License..."), QKeySequence(), true);

    ag_PdfMode = new LtxGeneralActionGroup(this, {V_P_S, V_P_M});
    ag_Theme = new LtxGeneralActionGroup(this, {V_T_L, V_T_D, V_T_S});
    ag_BuildEngine = new LtxGeneralActionGroup(this, {B_E_P, B_E_X, B_E_L});
}

/*!
    Enables or disables menu actions based on whether a project is open
    (\a hasProject), a main \c .tex file is configured (\a hasMainTex), an
    editor tab is active (\a hasEditor), and the active editor has an on-disk
    path (\a hasFilePath).
*/
void LtxMenuBar::updateState(bool hasProject, bool hasMainTex, bool hasEditor, bool hasFilePath)
{
    F_F->setEnabled(hasProject);
    F_T->setEnabled(hasProject);
    F_D_F->setEnabled(hasProject);
    F_D_T->setEnabled(hasProject);
    F_P->setEnabled(hasProject);
    B_R->setEnabled(hasProject && hasMainTex);
    B_C->setEnabled(hasProject);
    B_V->setEnabled(hasProject);
    T_V_E->setEnabled(hasProject);
    T_V_C->setEnabled(hasProject);
    T_V_A->setEnabled(hasProject);
    T_V_B->setEnabled(hasProject);
    T_W->setEnabled(hasProject);

    V_P_I->setEnabled(hasProject);
    V_P_O->setEnabled(hasProject);
    V_P_W->setEnabled(hasProject);
    V_P_P->setEnabled(hasProject);
    V_P_S->setEnabled(hasProject);
    V_P_M->setEnabled(hasProject);
    B_B->setEnabled(hasProject);

    F_E->setEnabled(hasEditor && hasFilePath);
    F_M->setEnabled(hasEditor && hasFilePath);

    const QList<LtxGeneralAction *> editorActions = {
        F_S, F_A, F_L, F_C, F_H, F_B,
        E_U, E_R, E_T, E_C, E_P, E_A, E_F, E_O, E_G, E_B, E_M,
        E_I_I, E_I_D, E_I_S, E_L_D, E_L_L, E_L_U, E_L_W, E_L_T, E_V,
        V_Z_I, V_Z_O, V_Z_R, V_W, V_L, V_S, V_I, V_O_H, V_O_A, V_O_E,
        I_T, I_F, I_Z,
        I_S_P, I_S_C, I_S_S, I_S_U, I_S_B,
        I_E_E, I_E_A, I_E_I, I_E_N, I_E_F, I_E_T, I_E_V,
        I_O_B, I_O_I, I_O_U, I_O_T, I_O_E,
        I_R_L, I_R_R, I_R_C, I_R_F, I_M,
        T_S_C
    };

    for (LtxGeneralAction *act : editorActions) {
        act->setEnabled(hasEditor);
    }

    B_F->setEnabled(hasEditor && hasMainTex);
}

void LtxMenuBar::createRecentProjectActions()
{
    const int maxRecent = 10;
    for (int i = 0; i < maxRecent; ++i) {
        LtxGeneralAction *act = new LtxGeneralAction(F_R, QString(), QKeySequence(), true);
        act->setVisible(false);
        m_recentProjectActions.append(act);
    }
}

/*!
    Updates the recent-projects submenu entries with up to ten paths from
    \a recentDirs and enables or disables the clear and open-latest actions
    accordingly.
*/
void LtxMenuBar::updateRecentProjects(const QStringList &recentDirs)
{
    const int limit = qMin(recentDirs.size(), m_recentProjectActions.size());
    for (int i = 0; i < limit; ++i) {
        const QString &dir = recentDirs.at(i);
        QAction *act = m_recentProjectActions.at(i);
        act->setText(QString("&%1. %2").arg(i + 1).arg(QFileInfo(dir).fileName()));
        act->setData(dir);
        act->setToolTip(dir);
        act->setVisible(true);
    }

    for (int i = limit; i < m_recentProjectActions.size(); ++i) {
        m_recentProjectActions.at(i)->setVisible(false);
    }

    const bool hasRecent = !recentDirs.isEmpty();
    F_R_C->setEnabled(hasRecent);
    F_R_L->setEnabled(hasRecent);
}

/*!
    Updates checkable editor toggle actions (word wrap, line numbers,
    whitespace visibility, indentation guides, and overtype mode) without
    emitting signals to match the state of \a editor.
*/
void LtxMenuBar::syncEditorStates(const LtxEditor *editor)
{
    if (!editor) {
        return;
    }

    auto setCheckedSilent = [](QAction *act, bool on) {
        QSignalBlocker blocker(act);
        act->setChecked(on);
    };

    setCheckedSilent(V_W, editor->wrapMode() != QsciScintilla::WrapNone);
    setCheckedSilent(V_L, editor->marginLineNumbers(0));
    setCheckedSilent(V_S, editor->whitespaceVisibility() != QsciScintilla::WsInvisible);
    setCheckedSilent(V_I, editor->indentationGuides());
    setCheckedSilent(E_V, editor->SendScintilla(QsciScintillaBase::SCI_GETOVERTYPE) != 0);
}

LTX_END_NAMESPACE
