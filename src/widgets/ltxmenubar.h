#ifndef LTXMENUBAR_H
#define LTXMENUBAR_H

#include <QMenuBar>

#include <widgets/LtxGeneralAction>
#include <widgets/LtxGeneralActionGroup>
#include <widgets/LtxGeneralMenu>

LTX_NAMESPACE

class LtxEditor;

class LtxMenuBar : public QMenuBar
{
    Q_OBJECT

public:
    explicit LtxMenuBar(QWidget *parent = nullptr);

    void updateState(bool hasProject, bool hasMainTex, bool hasEditor, bool hasFilePath);
    LtxActionList recentProjectActions() { return m_recentProjectActions; }
    void updateRecentProjects(const QStringList &recentDirs);
    void syncEditorStates(const LtxEditor *editor);

private:
    void createRecentProjectActions();

public:
    // [[Menu]] &File:
    //     [[Action]] &New Project...
    //     [[Action]] New &File in Project...
    //     [[Action]] &Open Project Folder...
    //     [[Menu]] Open &Recent Projects
    //         [[Action]] ...
    //         [[Separator]]
    //         [[Action]] &Clear Recent Projects
    //         [[Action]] Open &Latest Project
    //     [[Action]] New from &Template...
    //     [[Separator]]
    //     [[Action]] &Save
    //     [[Action]] Save &As...
    //     [[Action]] Save A&ll
    //     [[Action]] R&eload from Disk
    //     [[Separator]]
    //     [[Action]] Set as &Main .tex File
    //     [[Menu]] Open Project &Directory
    //         [[Action]] &File Manager
    //         [[Action]] &Terminal
    //     [[Separator]]
    //     [[Action]] &Close Tab
    //     [[Action]] Close Ot&hers
    //     [[Action]] Close All Ta&bs
    //     [[Action]] Close &Project
    //     [[Separator]]
    //     [[Action]] &Quit
    // [[Menu]] &Edit:
    //     [[Action]] &Undo
    //     [[Action]] &Redo
    //     [[Separator]]
    //     [[Action]] Cu&t
    //     [[Action]] &Copy
    //     [[Action]] &Paste
    //     [[Action]] Select &All
    //     [[Separator]]
    //     [[Action]] &Find & Replace...
    //     [[Action]] Find in Pr&oject...
    //     [[Action]] &Go to Line...
    //     [[Action]] Go to Matching &Brace
    //     [[Separator]]
    //     [[Action]] Toggle Co&mment
    //     [[Menu]] &Indentation
    //         [[Action]] &Increase Indentation
    //         [[Action]] &Decrease Indentation
    //         [[Action]] Tabs to &Spaces
    //     [[Menu]] &Line Operations
    //         [[Action]] &Duplicate Line
    //         [[Action]] &Delete Line
    //         [[Action]] Move &Up
    //         [[Action]] Move Do&wn
    //         [[Action]] Remove &Trailing Whitespace
    //     [[Separator]]
    //     [[Action]] Toggle O&vertype
    // [[Menu]] &View:
    //     [[Action]] &Full Screen
    //     [[Separator]]
    //     [[Menu]] Editor &Zoom
    //         [[Action]] Zoom &In
    //         [[Action]] Zoom &Out
    //         [[Action]] &Reset Zoom (100%)
    //     [[Menu]] &PDF Zoom
    //         [[Action]] Zoom &In
    //         [[Action]] Zoom &Out
    //         [[Separator]]
    //         [[Action]] Fit &Width
    //         [[Action]] Fit &Page
    //         [[Separator]]
    //         [[Action]] &Single Page
    //         [[Action]] &Multi-Page
    //     [[Separator]]
    //     [[Action]] &Word Wrap
    //     [[Action]] Show &Line Numbers
    //     [[Action]] Show &Whitespace
    //     [[Action]] Show &Indentation Guides
    //     [[Separator]]
    //     [[Menu]] F&olding
    //         [[Action]] Fold &Here
    //         [[Action]] Fold &All
    //         [[Action]] &Expand All
    //     [[Separator]]
    //     [[Menu]] &Theme
    //         [[Action]] &Light
    //         [[Action]] &Dark
    //         [[Action]] &System Default
    // [[Menu]] &Insert:
    //     [[Action]] &Table Wizard...
    //     [[Action]] &Figure / Image...
    //     [[Action]] Tik&Z / Plot Wizard...
    //     [[Separator]]
    //     [[Menu]] &Sectioning
    //         [[Action]] &Part
    //         [[Action]] &Chapter
    //         [[Action]] &Section
    //         [[Action]] S&ubsection
    //         [[Action]] Su&bsubsection
    //     [[Menu]] &Environments
    //         [[Action]] &Equation
    //         [[Action]] &Align
    //         [[Action]] &Itemize
    //         [[Action]] E&numerate
    //         [[Action]] &Figure
    //         [[Action]] &Table
    //         [[Action]] &Verbatim
    //     [[Menu]] F&ormatting
    //         [[Action]] &Bold (\textbf)
    //         [[Action]] &Italic (\textit)
    //         [[Action]] &Underline (\underline)
    //         [[Action]] &Typewriter (\texttt)
    //         [[Action]] &Emphasis (\emph)
    //     [[Menu]] &References
    //         [[Action]] &Label
    //         [[Action]] &Ref
    //         [[Action]] &Cite
    //         [[Action]] &Footnote
    //     [[Separator]]
    //     [[Action]] Sy&mbol & Snippet Drawer...
    // [[Menu]] &Build:
    //     [[Action]] &Recompile
    //     [[Action]] &Stop Compilation
    //     [[Separator]]
    //     [[Menu]] &Engine
    //         [[Action]] &pdfLaTeX
    //         [[Action]] &XeLaTeX
    //         [[Action]] &LuaLaTeX
    //     [[Action]] &Auto-Compile on Save
    //     [[Separator]]
    //     [[Action]] &Forward Sync (Code -> PDF)
    //     [[Action]] &Backward Sync (PDF -> Code)
    //     [[Separator]]
    //     [[Action]] &Clean Auxiliary Files
    //     [[Action]] &View Raw .log File
    // [[Menu]] &Tools:
    //     [[Menu]] &Spellcheck
    //         [[Action]] &Inline Spellcheck
    //         [[Action]] &Check Entire Document...
    //         [[Separator]]
    //         [[Action]] &Select Dictionary
    //         [[Action]] &Manage User Dictionary...
    //     [[Menu]] &Version History (Git)
    //         [[Action]] &Enable Local Git Tracking
    //         [[Action]] &Create Labeled Snapshot...
    //         [[Action]] &Auto-Snapshot on Compile
    //         [[Action]] &Browse History & Diff...
    //     [[Separator]]
    //     [[Action]] Open &Command Reference (F1)
    //     [[Action]] Project &Word Count...
    //     [[Action]] Te&X Packages...
    //     [[Action]] TinyTeX & TeX Live &Maintenance...
    //     [[Separator]]
    //     [[Action]] &Preferences...
    // [[Menu]] &Window:
    //     [[Action]] Project &Sidebar
    //     [[Action]] File &Outline
    //     [[Action]] &PDF Preview Pane
    //     [[Action]] Compile &Log Drawer
    //     [[Action]] S&ymbol Drawer
    //     [[Separator]]
    //     [[Action]] Status &Bar
    // [[Menu]] &Help:
    //     [[Action]] &LaTeX2e Reference
    //     [[Separator]]
    //     [[Action]] &About TeXnical...
    //     [[Action]] About &Qt...
    //     [[Action]] &Show License...

    LtxGeneralMenu *F;
    LtxGeneralAction *F_N;
    LtxGeneralAction *F_F;
    LtxGeneralAction *F_O;
    LtxGeneralMenu *F_R;
    LtxGeneralAction *F_R_C;
    LtxGeneralAction *F_R_L;
    LtxGeneralAction *F_T;
    LtxGeneralAction *F_S;
    LtxGeneralAction *F_A;
    LtxGeneralAction *F_L;
    LtxGeneralAction *F_E;
    LtxGeneralAction *F_M;
    LtxGeneralMenu *F_D;
    LtxGeneralAction *F_D_F;
    LtxGeneralAction *F_D_T;
    LtxGeneralAction *F_C;
    LtxGeneralAction *F_H;
    LtxGeneralAction *F_B;
    LtxGeneralAction *F_P;
    LtxGeneralAction *F_Q;
    LtxGeneralMenu *E;
    LtxGeneralAction *E_U;
    LtxGeneralAction *E_R;
    LtxGeneralAction *E_T;
    LtxGeneralAction *E_C;
    LtxGeneralAction *E_P;
    LtxGeneralAction *E_A;
    LtxGeneralAction *E_F;
    LtxGeneralAction *E_O;
    LtxGeneralAction *E_G;
    LtxGeneralAction *E_B;
    LtxGeneralAction *E_M;
    LtxGeneralMenu *E_I;
    LtxGeneralAction *E_I_I;
    LtxGeneralAction *E_I_D;
    LtxGeneralAction *E_I_S;
    LtxGeneralMenu *E_L;
    LtxGeneralAction *E_L_D;
    LtxGeneralAction *E_L_L;
    LtxGeneralAction *E_L_U;
    LtxGeneralAction *E_L_W;
    LtxGeneralAction *E_L_T;
    LtxGeneralAction *E_V;
    LtxGeneralMenu *V;
    LtxGeneralAction *V_F;
    LtxGeneralMenu *V_Z;
    LtxGeneralAction *V_Z_I;
    LtxGeneralAction *V_Z_O;
    LtxGeneralAction *V_Z_R;
    LtxGeneralMenu *V_P;
    LtxGeneralAction *V_P_I;
    LtxGeneralAction *V_P_O;
    LtxGeneralAction *V_P_W;
    LtxGeneralAction *V_P_P;
    LtxGeneralAction *V_P_S;
    LtxGeneralAction *V_P_M;
    LtxGeneralAction *V_W;
    LtxGeneralAction *V_L;
    LtxGeneralAction *V_S;
    LtxGeneralAction *V_I;
    LtxGeneralMenu *V_O;
    LtxGeneralAction *V_O_H;
    LtxGeneralAction *V_O_A;
    LtxGeneralAction *V_O_E;
    LtxGeneralMenu *V_T;
    LtxGeneralAction *V_T_L;
    LtxGeneralAction *V_T_D;
    LtxGeneralAction *V_T_S;
    LtxGeneralMenu *I;
    LtxGeneralAction *I_T;
    LtxGeneralAction *I_F;
    LtxGeneralAction *I_Z;
    LtxGeneralMenu *I_S;
    LtxGeneralAction *I_S_P;
    LtxGeneralAction *I_S_C;
    LtxGeneralAction *I_S_S;
    LtxGeneralAction *I_S_U;
    LtxGeneralAction *I_S_B;
    LtxGeneralMenu *I_E;
    LtxGeneralAction *I_E_E;
    LtxGeneralAction *I_E_A;
    LtxGeneralAction *I_E_I;
    LtxGeneralAction *I_E_N;
    LtxGeneralAction *I_E_F;
    LtxGeneralAction *I_E_T;
    LtxGeneralAction *I_E_V;
    LtxGeneralMenu *I_O;
    LtxGeneralAction *I_O_B;
    LtxGeneralAction *I_O_I;
    LtxGeneralAction *I_O_U;
    LtxGeneralAction *I_O_T;
    LtxGeneralAction *I_O_E;
    LtxGeneralMenu *I_R;
    LtxGeneralAction *I_R_L;
    LtxGeneralAction *I_R_R;
    LtxGeneralAction *I_R_C;
    LtxGeneralAction *I_R_F;
    LtxGeneralAction *I_M;
    LtxGeneralMenu *B;
    LtxGeneralAction *B_R;
    LtxGeneralAction *B_S;
    LtxGeneralMenu *B_E;
    LtxGeneralAction *B_E_P;
    LtxGeneralAction *B_E_X;
    LtxGeneralAction *B_E_L;
    LtxGeneralAction *B_A;
    LtxGeneralAction *B_F;
    LtxGeneralAction *B_B;
    LtxGeneralAction *B_C;
    LtxGeneralAction *B_V;
    LtxGeneralMenu *T;
    LtxGeneralMenu *T_S;
    LtxGeneralAction *T_S_I;
    LtxGeneralAction *T_S_C;
    LtxGeneralAction *T_S_S;
    LtxGeneralAction *T_S_M;
    LtxGeneralMenu *T_V;
    LtxGeneralAction *T_V_E;
    LtxGeneralAction *T_V_C;
    LtxGeneralAction *T_V_A;
    LtxGeneralAction *T_V_B;
    LtxGeneralAction *T_C;
    LtxGeneralAction *T_W;
    LtxGeneralAction *T_X;
    LtxGeneralAction *T_M;
    LtxGeneralAction *T_P;
    LtxGeneralMenu *W;
    LtxGeneralAction *W_S;
    LtxGeneralAction *W_O;
    LtxGeneralAction *W_P;
    LtxGeneralAction *W_L;
    LtxGeneralAction *W_Y;
    LtxGeneralAction *W_B;
    LtxGeneralMenu *H;
    LtxGeneralAction *H_L;
    LtxGeneralAction *H_A;
    LtxGeneralAction *H_Q;
    LtxGeneralAction *H_S;

private:
    LtxGeneralActionGroup *ag_PdfMode;
    LtxGeneralActionGroup *ag_Theme;
    LtxGeneralActionGroup *ag_BuildEngine;

    LtxActionList m_recentProjectActions;
};

LTX_END_NAMESPACE

#endif // LTXMENUBAR_H
