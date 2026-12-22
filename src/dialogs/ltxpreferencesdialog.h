#ifndef LTXPREFERENCESDIALOG_H
#define LTXPREFERENCESDIALOG_H

#include <QDialog>
#include <QVector>

#include <functional>

#include <LtxGlobals>
#include <editor/LtxColorScheme>

class QAbstractButton;
class QCheckBox;
class QComboBox;
class QFontComboBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;

LTX_NAMESPACE

class LtxMenuBar;

class LtxPreferencesDialog : public QDialog
{
    Q_OBJECT

public:
    struct PageEntry
    {
        QString title;
        QWidget *page = nullptr;
        std::function<void()> load;
        std::function<void()> save;
        std::function<void()> resetDefaults;
    };

    explicit LtxPreferencesDialog(LtxMenuBar *menuBar, QWidget *parent = nullptr);

    void selectCategory(const QString &title);
    static void applySavedShortcuts(LtxMenuBar *menuBar);

signals:
    void preferencesApplied();
    void openPackageManagerRequested();
    void openUserDictionaryRequested();
    void openGitManagerRequested();

private slots:
    void onApply();
    void onAccept();
    void onRestoreDefaults();

private:
    void setupUi();
    void registerPage(const QString &title, QWidget *content, std::function<void()> load, std::function<void()> save,
        std::function<void()> resetDefaults);

    void buildEditorPage();
    void buildEditingCompletionPage();
    void buildAppearancePage();
    void buildToolchainPage();
    void buildSpellingIndexingPage();
    void buildSessionFilesPage();
    void buildInputSyncPage();
    void buildShortcutsPage();

    void refreshColorSwatches();
    void filterShortcutsTable(const QString &needle);
    void applyShortcutPreset(const QString &preset);

private:
    LtxMenuBar *m_menuBar = nullptr;
    QListWidget *m_navList = nullptr;
    QStackedWidget *m_stack = nullptr;
    QVector<PageEntry> m_pages;

    //******* Editor page

    QFontComboBox *m_fontCombo = nullptr;
    QSpinBox *m_fontSizeSpin = nullptr;
    QSpinBox *m_tabWidthSpin = nullptr;
    QCheckBox *m_chkUseTabs = nullptr;
    QCheckBox *m_chkAutoIndent = nullptr;
    QCheckBox *m_chkWordWrap = nullptr;
    QCheckBox *m_chkLineNumbers = nullptr;
    QCheckBox *m_chkWhitespace = nullptr;
    QCheckBox *m_chkIndentGuides = nullptr;
    QCheckBox *m_chkCaretLine = nullptr;
    QComboBox *m_braceMatchCombo = nullptr;
    QComboBox *m_foldStyleCombo = nullptr;
    QSpinBox *m_edgeColSpin = nullptr;
    QComboBox *m_eolCombo = nullptr;

    //******* Editing & Completion page

    QCheckBox *m_chkAutoPair = nullptr;
    QCheckBox *m_chkAutoBeginEnd = nullptr;
    QCheckBox *m_chkAutoComplete = nullptr;
    QSpinBox *m_acThresholdSpin = nullptr;
    QCheckBox *m_chkAcCase = nullptr;
    QCheckBox *m_chkHoverDocs = nullptr;
    QSpinBox *m_hoverDwellSpin = nullptr;

    //******* Appearance & Colors page

    QComboBox *m_themeModeCombo = nullptr;
    QCheckBox *m_chkCustomColors = nullptr;
    QTableWidget *m_colorTable = nullptr;
    LtxColorScheme m_editingScheme;

    //******* Build & Toolchain page

    QComboBox *m_defaultEngineCombo = nullptr;
    QCheckBox *m_chkAutoCompile = nullptr;
    QCheckBox *m_chkAutoShowLog = nullptr;
    QCheckBox *m_chkShellEscape = nullptr;
    QLineEdit *m_extraLatexmkEdit = nullptr;
    QCheckBox *m_chkPreferSystemTex = nullptr;
    QLineEdit *m_customTexBinEdit = nullptr;

    //******* Spelling & Indexing page

    QCheckBox *m_chkInlineSpell = nullptr;
    QComboBox *m_dictCombo = nullptr;
    QSpinBox *m_spellDebounceSpin = nullptr;
    QSpinBox *m_indexDebounceSpin = nullptr;
    QLineEdit *m_ignoredDirsEdit = nullptr;

    //******* Session & Files page

    QCheckBox *m_chkRestoreSession = nullptr;
    QCheckBox *m_chkRestoreUnsaved = nullptr;
    QSpinBox *m_sessionIntervalSpin = nullptr;
    QCheckBox *m_chkAutoReloadExternal = nullptr;
    QSpinBox *m_maxRecentSpin = nullptr;

    //******* Input & Touch page

    QCheckBox *m_chkTrackpadInertia = nullptr;
    QSpinBox *m_longPressSpin = nullptr;
    QCheckBox *m_chkTouchHandles = nullptr;
    QSpinBox *m_syncFlashSpin = nullptr;

    //******* Shortcuts page

    QLineEdit *m_shortcutSearchEdit = nullptr;
    QTableWidget *m_shortcutTable = nullptr;
    QVector<QAction *> m_shortcutActions;
};

LTX_END_NAMESPACE

#endif // LTXPREFERENCESDIALOG_H
