#include <dialogs/LtxPreferencesDialog>
#include <editor/LtxSpellchecker>
#include <widgets/LtxMenuBar>

#include <QAbstractItemView>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

LTX_NAMESPACE

namespace
{

struct ColorSlot
{
    const char *label;
    QColor LtxColorScheme::*member;
};

const QVector<ColorSlot> &colorSlots()
{
    static const QVector<ColorSlot> kSlots = {
        {"Default Text",         &LtxColorScheme::styleDefault},
        {"Comment",              &LtxColorScheme::styleComment},
        {"Command",              &LtxColorScheme::styleCommand},
        {"Sectioning",           &LtxColorScheme::styleSectioning},
        {"Environment",          &LtxColorScheme::styleEnvironment},
        {"Math Delimiter",       &LtxColorScheme::styleMathDelimiter},
        {"Math Content",         &LtxColorScheme::styleMathContent},
        {"Math Error",           &LtxColorScheme::styleMathError},
        {"Brace / Bracket",      &LtxColorScheme::styleDelimiter},
        {"Escaped Character",    &LtxColorScheme::styleEscapedChar},
        {"Verbatim Text",        &LtxColorScheme::styleVerbatim},
        {"Verbatim Background",  &LtxColorScheme::styleVerbatimPaper},
        {"Reference / Citation", &LtxColorScheme::styleReference},
        {"Macro Parameter",      &LtxColorScheme::styleParameter},
        {"Dimension",            &LtxColorScheme::styleDimension},
        {"Ligature / Tie",       &LtxColorScheme::styleLigature},
        {"Editor Paper",         &LtxColorScheme::paper},
        {"Caret",                &LtxColorScheme::caret},
        {"Caret Line",           &LtxColorScheme::caretLine},
        {"Margin Foreground",    &LtxColorScheme::marginFg},
        {"Margin Background",    &LtxColorScheme::marginBg},
        {"Fold Margin",          &LtxColorScheme::foldMarginBg},
        {"Indent Guide",         &LtxColorScheme::indentGuide},
        {"Selection Text",       &LtxColorScheme::selectionFg},
        {"Selection Background", &LtxColorScheme::selectionBg},
        {"Matched Brace Text",   &LtxColorScheme::matchedBraceFg},
        {"Matched Brace Bg",     &LtxColorScheme::matchedBraceBg}
    };
    return kSlots;
}

QList<QAction *> collectConfigurableActions(LtxMenuBar *menuBar)
{
    QList<QAction *> out;
    if (!menuBar) {
        return out;
    }
    const QList<QAction *> all = menuBar->findChildren<QAction *>();
    const LtxActionList &recents = menuBar->recentProjectActions();
    for (QAction *act : all) {
        if (!act || act->isSeparator() || act->menu()) {
            continue;
        }
        if (recents.contains(act)) {
            continue;
        }
        const QString name = act->objectName();
        if (name.isEmpty() || act->text().isEmpty()) {
            continue;
        }
        if (!act->property("_ltxDefaultShortcut").isValid()) {
            act->setProperty("_ltxDefaultShortcut",
                             act->shortcut().toString(QKeySequence::PortableText));
        }
        out.append(act);
    }
    return out;
}

}

/*!
    \class LtxPreferencesDialog
    \inmodule TeXnical
    \brief The LtxPreferencesDialog class provides a categorized settings dialog
    for configuring TeXnical.

    Preferences are organized into scrollable pages covering Editor, Editing &
    Completion, Appearance & Colors, Build & Toolchain, Spelling & Indexing,
    Session & Files, Input & SyncTeX, and Shortcuts. Settings are persisted via
    QSettings when the user applies or accepts the dialog.

    \sa LtxColorScheme, LtxMenuBar
*/

/*!
    \struct LtxPreferencesDialog::PageEntry
    \inmodule TeXnical
    \brief The PageEntry struct stores metadata and persistence callbacks for a
    single category page in \l LtxPreferencesDialog.
*/

/*!
    \fn void LtxPreferencesDialog::preferencesApplied()

    This signal is emitted after all preference pages have saved their values.
*/

/*!
    \fn void LtxPreferencesDialog::openPackageManagerRequested()

    This signal is emitted when the user clicks the button to open the TeX
    Package & Storage Manager from the Build & Toolchain page.
*/

/*!
    \fn void LtxPreferencesDialog::openUserDictionaryRequested()

    This signal is emitted when the user clicks the button to manage the user
    spellcheck dictionary from the Spelling & Indexing page.
*/

/*!
    \fn void LtxPreferencesDialog::openGitManagerRequested()

    This signal is emitted when the user clicks the button to open the local
    Git History & Setup dialog from the Build & Toolchain page.
*/

/*!
    Constructs a preferences dialog linked to \a menuBar (used for shortcut
    configuration) with the given \a parent.

    All category pages are constructed, loaded from settings, and the first
    category is selected.
*/
LtxPreferencesDialog::LtxPreferencesDialog(LtxMenuBar *menuBar, QWidget *parent)
    : QDialog(parent),
      m_menuBar(menuBar)
{
    setWindowTitle(tr("Preferences"));
    resize(860, 580);

    setupUi();

    buildEditorPage();
    buildEditingCompletionPage();
    buildAppearancePage();
    buildToolchainPage();
    buildSpellingIndexingPage();
    buildSessionFilesPage();
    buildInputSyncPage();
    buildShortcutsPage();

    for (const PageEntry &p : std::as_const(m_pages)) {
        if (p.load) {
            p.load();
        }
    }

    if (m_navList->count() > 0) {
        m_navList->setCurrentRow(0);
    }
}

void LtxPreferencesDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    auto *body = new QHBoxLayout();
    body->setSpacing(10);

    m_navList = new QListWidget(this);
    m_navList->setFixedWidth(185);
    m_navList->setUniformItemSizes(true);

    m_stack = new QStackedWidget(this);

    body->addWidget(m_navList);
    body->addWidget(m_stack, 1);

    auto *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults,
        this
    );

    root->addLayout(body, 1);
    root->addWidget(buttonBox);

    connect(m_navList, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &LtxPreferencesDialog::onAccept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttonBox->button(QDialogButtonBox::Apply), &QPushButton::clicked,
            this, &LtxPreferencesDialog::onApply);
    connect(buttonBox->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked,
            this, &LtxPreferencesDialog::onRestoreDefaults);
}

void LtxPreferencesDialog::registerPage(const QString &title, QWidget *content,
    std::function<void()> load, std::function<void()> save,
    std::function<void()> resetDefaults)
{
    auto *scroll = new QScrollArea(m_stack);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(content);

    m_navList->addItem(title);
    m_stack->addWidget(scroll);
    m_pages.append({title, scroll, std::move(load), std::move(save), std::move(resetDefaults)});
}

/*!
    Selects the preferences category matching \a title (case-insensitively).
*/
void LtxPreferencesDialog::selectCategory(const QString &title)
{
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pages.at(i).title.compare(title, Qt::CaseInsensitive) == 0) {
            m_navList->setCurrentRow(i);
            break;
        }
    }
}

void LtxPreferencesDialog::buildEditorPage()
{
    auto *page = new QWidget();
    auto *root = new QVBoxLayout(page);

    auto *fontBox = new QGroupBox(tr("Typography & Indentation"), page);
    auto *fontForm = new QFormLayout(fontBox);

    m_fontCombo = new QFontComboBox(fontBox);
    m_fontCombo->setFontFilters(QFontComboBox::MonospacedFonts);

    m_fontSizeSpin = new QSpinBox(fontBox);
    m_fontSizeSpin->setRange(7, 40);
    m_fontSizeSpin->setSuffix(tr(" pt"));

    m_tabWidthSpin = new QSpinBox(fontBox);
    m_tabWidthSpin->setRange(1, 16);

    m_chkUseTabs = new QCheckBox(tr("Use tab characters instead of spaces"), fontBox);
    m_chkAutoIndent = new QCheckBox(tr("Maintain indentation on new lines"), fontBox);

    fontForm->addRow(tr("Editor Font:"), m_fontCombo);
    fontForm->addRow(tr("Font Size:"), m_fontSizeSpin);
    fontForm->addRow(tr("Tab Width:"), m_tabWidthSpin);
    fontForm->addRow(m_chkUseTabs);
    fontForm->addRow(m_chkAutoIndent);

    auto *dispBox = new QGroupBox(tr("Visual Aids & Formatting"), page);
    auto *dispForm = new QFormLayout(dispBox);

    m_chkWordWrap = new QCheckBox(tr("Enable word wrap"), dispBox);
    m_chkLineNumbers = new QCheckBox(tr("Show line numbers margin"), dispBox);
    m_chkWhitespace = new QCheckBox(tr("Show whitespace dots and tabs"), dispBox);
    m_chkIndentGuides = new QCheckBox(tr("Show vertical indentation guides"), dispBox);
    m_chkCaretLine = new QCheckBox(tr("Highlight active caret line"), dispBox);

    m_braceMatchCombo = new QComboBox(dispBox);
    m_braceMatchCombo->addItem(tr("Disabled"), 0);
    m_braceMatchCombo->addItem(tr("Strict"), 1);
    m_braceMatchCombo->addItem(tr("Sloppy (Recommended)"), 2);

    m_foldStyleCombo = new QComboBox(dispBox);
    m_foldStyleCombo->addItem(tr("Disabled"), 0);
    m_foldStyleCombo->addItem(tr("Plain"), 1);
    m_foldStyleCombo->addItem(tr("Circled Tree"), 2);
    m_foldStyleCombo->addItem(tr("Boxed Tree"), 3);

    m_edgeColSpin = new QSpinBox(dispBox);
    m_edgeColSpin->setRange(0, 240);
    m_edgeColSpin->setSpecialValueText(tr("Off"));
    m_edgeColSpin->setSuffix(tr(" cols"));

    m_eolCombo = new QComboBox(dispBox);
    m_eolCombo->addItem(tr("Auto / Keep Existing"), 0);
    m_eolCombo->addItem(tr("Unix (LF)"), 1);
    m_eolCombo->addItem(tr("Windows (CRLF)"), 2);

    dispForm->addRow(m_chkWordWrap);
    dispForm->addRow(m_chkLineNumbers);
    dispForm->addRow(m_chkWhitespace);
    dispForm->addRow(m_chkIndentGuides);
    dispForm->addRow(m_chkCaretLine);
    dispForm->addRow(tr("Brace Matching:"), m_braceMatchCombo);
    dispForm->addRow(tr("Code Folding Style:"), m_foldStyleCombo);
    dispForm->addRow(tr("Right Margin Guide:"), m_edgeColSpin);
    dispForm->addRow(tr("Line Endings (EOL):"), m_eolCombo);

    root->addWidget(fontBox);
    root->addWidget(dispBox);
    root->addStretch();

    const QFont sysFixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    const int sysPt = qMax(9, sysFixed.pointSize());

    registerPage(
        tr("Editor"), page,
        [this, sysFixed, sysPt]() {
            DEF_SETTINGS;
            const QString fam = GET_SETTINGS_WITH("Editor/FontFamily", QString, sysFixed.family());
            m_fontCombo->setCurrentFont(QFont(fam));
            m_fontSizeSpin->setValue(GET_SETTINGS_WITH("Editor/FontSize", int, sysPt));
            m_tabWidthSpin->setValue(GET_SETTINGS_WITH("Editor/TabWidth", int, 4));
            m_chkUseTabs->setChecked(GET_SETTINGS_WITH("Editor/UseTabs", bool, false));
            m_chkAutoIndent->setChecked(GET_SETTINGS_WITH("Editor/AutoIndent", bool, true));
            m_chkWordWrap->setChecked(GET_SETTINGS_WITH("Editor/WordWrap", bool, false));
            m_chkLineNumbers->setChecked(GET_SETTINGS_WITH("Editor/LineNumbers", bool, true));
            m_chkWhitespace->setChecked(GET_SETTINGS_WITH("Editor/Whitespace", bool, false));
            m_chkIndentGuides->setChecked(GET_SETTINGS_WITH("Editor/IndentGuides", bool, true));
            m_chkCaretLine->setChecked(GET_SETTINGS_WITH("Editor/CaretLineVisible", bool, true));
            m_braceMatchCombo->setCurrentIndex(
                qMax(0, m_braceMatchCombo->findData(GET_SETTINGS_WITH("Editor/BraceMatch", int, 2))));
            m_foldStyleCombo->setCurrentIndex(
                qMax(0, m_foldStyleCombo->findData(GET_SETTINGS_WITH("Editor/FoldStyle", int, 1))));
            m_edgeColSpin->setValue(GET_SETTINGS_WITH("Editor/EdgeColumn", int, 0));
            m_eolCombo->setCurrentIndex(
                qMax(0, m_eolCombo->findData(GET_SETTINGS_WITH("Editor/EolMode", int, 0))));
        },

        [this]() {
            DEF_SETTINGS;
            SET_SETTINGS("Editor/FontFamily", m_fontCombo->currentFont().family());
            SET_SETTINGS("Editor/FontSize", m_fontSizeSpin->value());
            SET_SETTINGS("Editor/TabWidth", m_tabWidthSpin->value());
            SET_SETTINGS("Editor/UseTabs", m_chkUseTabs->isChecked());
            SET_SETTINGS("Editor/AutoIndent", m_chkAutoIndent->isChecked());
            SET_SETTINGS("Editor/WordWrap", m_chkWordWrap->isChecked());
            SET_SETTINGS("Editor/LineNumbers", m_chkLineNumbers->isChecked());
            SET_SETTINGS("Editor/Whitespace", m_chkWhitespace->isChecked());
            SET_SETTINGS("Editor/IndentGuides", m_chkIndentGuides->isChecked());
            SET_SETTINGS("Editor/CaretLineVisible", m_chkCaretLine->isChecked());
            SET_SETTINGS("Editor/BraceMatch", m_braceMatchCombo->currentData().toInt());
            SET_SETTINGS("Editor/FoldStyle", m_foldStyleCombo->currentData().toInt());
            SET_SETTINGS("Editor/EdgeColumn", m_edgeColSpin->value());
            SET_SETTINGS("Editor/EolMode", m_eolCombo->currentData().toInt());
        },

        [this, sysFixed, sysPt]() {
            m_fontCombo->setCurrentFont(sysFixed);
            m_fontSizeSpin->setValue(sysPt);
            m_tabWidthSpin->setValue(4);
            m_chkUseTabs->setChecked(false);
            m_chkAutoIndent->setChecked(true);
            m_chkWordWrap->setChecked(false);
            m_chkLineNumbers->setChecked(true);
            m_chkWhitespace->setChecked(false);
            m_chkIndentGuides->setChecked(true);
            m_chkCaretLine->setChecked(true);
            m_braceMatchCombo->setCurrentIndex(m_braceMatchCombo->findData(2));
            m_foldStyleCombo->setCurrentIndex(m_foldStyleCombo->findData(1));
            m_edgeColSpin->setValue(0);
            m_eolCombo->setCurrentIndex(0);
    });
}

void LtxPreferencesDialog::buildEditingCompletionPage()
{
    auto *page = new QWidget();
    auto *root = new QVBoxLayout(page);

    auto *pairBox = new QGroupBox(tr("Smart Delimiters & Environments"), page);
    auto *pairLayout = new QVBoxLayout(pairBox);
    m_chkAutoPair = new QCheckBox(
        tr("Auto-close {}, [], (), \"\", and $...$ (including selection wrapping & smart backspace)"), pairBox);
    m_chkAutoBeginEnd = new QCheckBox(
        tr("Auto-insert \\end{env} when pressing Enter after \\begin{env}"), pairBox);
    pairLayout->addWidget(m_chkAutoPair);
    pairLayout->addWidget(m_chkAutoBeginEnd);

    auto *acBox = new QGroupBox(tr("Autocompletion & Hover Reference"), page);
    auto *acForm = new QFormLayout(acBox);

    m_chkAutoComplete = new QCheckBox(tr("Enable CWL command, environment, \\ref, and \\cite popups"), acBox);
    m_acThresholdSpin = new QSpinBox(acBox);
    m_acThresholdSpin->setRange(1, 6);
    m_acThresholdSpin->setSuffix(tr(" chars"));
    m_chkAcCase = new QCheckBox(tr("Case-sensitive autocompletion"), acBox);

    m_chkHoverDocs = new QCheckBox(tr("Show hover documentation tooltip on mouse dwell"), acBox);
    m_hoverDwellSpin = new QSpinBox(acBox);
    m_hoverDwellSpin->setRange(100, 2000);
    m_hoverDwellSpin->setSingleStep(50);
    m_hoverDwellSpin->setSuffix(tr(" ms"));

    acForm->addRow(m_chkAutoComplete);
    acForm->addRow(tr("Popup Trigger Threshold:"), m_acThresholdSpin);
    acForm->addRow(m_chkAcCase);
    acForm->addRow(m_chkHoverDocs);
    acForm->addRow(tr("Hover Dwell Delay:"), m_hoverDwellSpin);

    root->addWidget(pairBox);
    root->addWidget(acBox);
    root->addStretch();

    registerPage(
        tr("Editing & Completion"), page,
        [this]() {
            DEF_SETTINGS;
            m_chkAutoPair->setChecked(GET_SETTINGS_WITH("Editor/AutoPair", bool, true));
            m_chkAutoBeginEnd->setChecked(GET_SETTINGS_WITH("Editor/AutoBeginEnd", bool, true));
            m_chkAutoComplete->setChecked(GET_SETTINGS_WITH("Editor/AutoCompleteEnabled", bool, true));
            m_acThresholdSpin->setValue(GET_SETTINGS_WITH("Editor/AutoCompleteThreshold", int, 2));
            m_chkAcCase->setChecked(GET_SETTINGS_WITH("Editor/AutoCompleteCaseSensitive", bool, false));
            m_chkHoverDocs->setChecked(GET_SETTINGS_WITH("Editor/HoverDocsEnabled", bool, true));
            m_hoverDwellSpin->setValue(GET_SETTINGS_WITH("Editor/HoverDwellMs", int, 450));
        },

        [this]() {
            DEF_SETTINGS;
            SET_SETTINGS("Editor/AutoPair", m_chkAutoPair->isChecked());
            SET_SETTINGS("Editor/AutoBeginEnd", m_chkAutoBeginEnd->isChecked());
            SET_SETTINGS("Editor/AutoCompleteEnabled", m_chkAutoComplete->isChecked());
            SET_SETTINGS("Editor/AutoCompleteThreshold", m_acThresholdSpin->value());
            SET_SETTINGS("Editor/AutoCompleteCaseSensitive", m_chkAcCase->isChecked());
            SET_SETTINGS("Editor/HoverDocsEnabled", m_chkHoverDocs->isChecked());
            SET_SETTINGS("Editor/HoverDwellMs", m_hoverDwellSpin->value());
        },

        [this]() {
            m_chkAutoPair->setChecked(true);
            m_chkAutoBeginEnd->setChecked(true);
            m_chkAutoComplete->setChecked(true);
            m_acThresholdSpin->setValue(2);
            m_chkAcCase->setChecked(false);
            m_chkHoverDocs->setChecked(true);
            m_hoverDwellSpin->setValue(450);
    });
}

void LtxPreferencesDialog::buildAppearancePage()
{
    auto *page = new QWidget();
    auto *root = new QVBoxLayout(page);

    auto *themeRow = new QHBoxLayout();
    themeRow->addWidget(new QLabel(tr("Base Theme:"), page));
    m_themeModeCombo = new QComboBox(page);
    m_themeModeCombo->addItem(tr("System Default"), static_cast<int>(LtxColorScheme::System));
    m_themeModeCombo->addItem(tr("Light"), static_cast<int>(LtxColorScheme::Light));
    m_themeModeCombo->addItem(tr("Dark"), static_cast<int>(LtxColorScheme::Dark));

    m_chkCustomColors = new QCheckBox(tr("Use custom syntax & editor colors"), page);

    auto *btnLoadLight = new QPushButton(tr("Load Light Preset"), page);
    auto *btnLoadDark = new QPushButton(tr("Load Dark Preset"), page);

    themeRow->addWidget(m_themeModeCombo);
    themeRow->addWidget(m_chkCustomColors);
    themeRow->addStretch();
    themeRow->addWidget(btnLoadLight);
    themeRow->addWidget(btnLoadDark);

    m_colorTable = new QTableWidget(colorSlots().size(), 2, page);
    m_colorTable->setHorizontalHeaderLabels({tr("Token / Element"), tr("Color (double-click to edit)")});
    m_colorTable->verticalHeader()->hide();
    m_colorTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_colorTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_colorTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_colorTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_colorTable->setColumnWidth(1, 180);

    root->addLayout(themeRow);
    root->addWidget(m_colorTable, 1);

    connect(m_chkCustomColors, &QCheckBox::toggled, m_colorTable, &QTableWidget::setEnabled);
    connect(btnLoadLight, &QPushButton::clicked, this, [this]() {
        m_editingScheme = LtxColorScheme::lightPreset();
        m_chkCustomColors->setChecked(true);
        refreshColorSwatches();
    });

    connect(btnLoadDark, &QPushButton::clicked, this, [this]() {
        m_editingScheme = LtxColorScheme::darkPreset();
        m_chkCustomColors->setChecked(true);
        refreshColorSwatches();
    });

    connect(m_colorTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row < 0 || row >= colorSlots().size()) return;
        const auto member = colorSlots().at(row).member;
        const QColor chosen = QColorDialog::getColor(
            m_editingScheme.*member, this,
            tr("Choose Color — %1").arg(QString::fromLatin1(colorSlots().at(row).label)));
        if (chosen.isValid()) {
            m_editingScheme.*member = chosen;
            m_chkCustomColors->setChecked(true);
            refreshColorSwatches();
        }
    });

    registerPage(
        tr("Appearance & Colors"), page,
        [this]() {
            const auto mode = LtxColorScheme::modeFromSettings();
            m_themeModeCombo->setCurrentIndex(qMax(0, m_themeModeCombo->findData(static_cast<int>(mode))));
            const bool custom = LtxColorScheme::useCustomFromSettings();
            m_chkCustomColors->setChecked(custom);
            m_editingScheme = LtxColorScheme::forMode(mode);
            m_editingScheme.readFromSettings();
            m_colorTable->setEnabled(custom);
            refreshColorSwatches();
        },

        [this]() {
            const auto mode = static_cast<LtxColorScheme::ThemeMode>(m_themeModeCombo->currentData().toInt());
            LtxColorScheme::saveModeToSettings(mode);
            LtxColorScheme::setUseCustomInSettings(m_chkCustomColors->isChecked());
            m_editingScheme.writeToSettings();
        },

        [this]() {
            m_themeModeCombo->setCurrentIndex(m_themeModeCombo->findData(static_cast<int>(LtxColorScheme::System)));
            m_chkCustomColors->setChecked(false);
            m_editingScheme = LtxColorScheme::forMode(LtxColorScheme::System);
            refreshColorSwatches();
    });
}

void LtxPreferencesDialog::refreshColorSwatches()
{
    const auto &slots_ = colorSlots();
    for (int i = 0; i < slots_.size(); ++i) {
        const QColor c = m_editingScheme.*(slots_.at(i).member);
        if (!m_colorTable->item(i, 0)) {
            m_colorTable->setItem(i, 0, new QTableWidgetItem(QString::fromLatin1(slots_.at(i).label)));
        }

        auto *valItem = new QTableWidgetItem(c.name(QColor::HexRgb).toUpper());
        QPixmap px(16, 16);
        px.fill(c);
        valItem->setIcon(QIcon(px));
        m_colorTable->setItem(i, 1, valItem);
    }
}

void LtxPreferencesDialog::buildToolchainPage()
{
    auto *page = new QWidget();
    auto *root = new QVBoxLayout(page);

    auto *buildBox = new QGroupBox(tr("LaTeX Compilation"), page);
    auto *buildForm = new QFormLayout(buildBox);

    m_defaultEngineCombo = new QComboBox(buildBox);
    m_defaultEngineCombo->addItems({QStringLiteral("pdfLaTeX"), QStringLiteral("XeLaTeX"),
        QStringLiteral("LuaLaTeX"), QStringLiteral("LaTeX")});

    m_chkAutoCompile = new QCheckBox(tr("Auto-compile active project on save"), buildBox);
    m_chkAutoShowLog = new QCheckBox(tr("Open Compile Log drawer automatically on build errors"), buildBox);
    m_chkShellEscape = new QCheckBox(tr("Enable -shell-escape (required for minted; run only on trusted projects)"), buildBox);

    m_extraLatexmkEdit = new QLineEdit(buildBox);
    m_extraLatexmkEdit->setPlaceholderText(tr("Optional extra latexmk flags (e.g. -bibtex -f)"));

    buildForm->addRow(tr("Default Engine:"), m_defaultEngineCombo);
    buildForm->addRow(m_chkAutoCompile);
    buildForm->addRow(m_chkAutoShowLog);
    buildForm->addRow(m_chkShellEscape);
    buildForm->addRow(tr("Extra latexmk Flags:"), m_extraLatexmkEdit);

    auto *texBox = new QGroupBox(tr("TeX Distribution & Packages"), page);
    auto *texForm = new QFormLayout(texBox);

    m_chkPreferSystemTex = new QCheckBox(
        tr("Prefer system TeX binaries on PATH over bundled TinyTeX"), texBox);

    auto *binRow = new QHBoxLayout();
    m_customTexBinEdit = new QLineEdit(texBox);
    m_customTexBinEdit->setPlaceholderText(tr("Optional custom TeX bin/ directory override..."));
    auto *btnBrowseBin = new QPushButton(tr("Browse..."), texBox);
    binRow->addWidget(m_customTexBinEdit, 1);
    binRow->addWidget(btnBrowseBin);

    auto *extRow = new QHBoxLayout();
    auto *btnPkgMgr = new QPushButton(tr("Open TeX Package & Storage Manager..."), texBox);
    auto *btnGitMgr = new QPushButton(tr("Open Local Git History & Setup..."), texBox);
    extRow->addWidget(btnPkgMgr);
    extRow->addWidget(btnGitMgr);
    extRow->addStretch();

    texForm->addRow(m_chkPreferSystemTex);
    texForm->addRow(tr("Custom TeX bin/:"), binRow);
    texForm->addRow(extRow);

    root->addWidget(buildBox);
    root->addWidget(texBox);
    root->addStretch();

    connect(btnBrowseBin, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(
            this, tr("Select TeX Binary Directory"),
            m_customTexBinEdit->text().isEmpty() ? QDir::homePath() : m_customTexBinEdit->text());

        if (!dir.isEmpty()) {
            m_customTexBinEdit->setText(dir);
        }

    });
    connect(btnPkgMgr, &QPushButton::clicked, this, &LtxPreferencesDialog::openPackageManagerRequested);
    connect(btnGitMgr, &QPushButton::clicked, this, &LtxPreferencesDialog::openGitManagerRequested);

    registerPage(
        tr("Build & Toolchain"), page,
        [this]() {
            DEF_SETTINGS;
            const QString eng = GET_SETTINGS_WITH("Build/Engine", QString, QStringLiteral("pdfLaTeX"));
            m_defaultEngineCombo->setCurrentIndex(qMax(0, m_defaultEngineCombo->findText(eng)));
            m_chkAutoCompile->setChecked(GET_SETTINGS_WITH("Build/AutoCompileOnSave", bool, false));
            m_chkAutoShowLog->setChecked(GET_SETTINGS_WITH("Build/AutoShowLogOnFail", bool, true));
            m_chkShellEscape->setChecked(GET_SETTINGS_WITH("Build/ShellEscape", bool, false));
            m_extraLatexmkEdit->setText(GET_SETTINGS_WITH("Build/ExtraLatexmkArgs", QString, QString()));
            m_chkPreferSystemTex->setChecked(GET_SETTINGS_WITH("TeX/PreferSystemTex", bool, false));
            m_customTexBinEdit->setText(GET_SETTINGS_WITH("TeX/CustomBinDir", QString, QString()));
        },

        [this]() {
            DEF_SETTINGS;
            SET_SETTINGS("Build/Engine", m_defaultEngineCombo->currentText());
            SET_SETTINGS("Build/AutoCompileOnSave", m_chkAutoCompile->isChecked());
            SET_SETTINGS("Build/AutoShowLogOnFail", m_chkAutoShowLog->isChecked());
            SET_SETTINGS("Build/ShellEscape", m_chkShellEscape->isChecked());
            SET_SETTINGS("Build/ExtraLatexmkArgs", m_extraLatexmkEdit->text().trimmed());
            SET_SETTINGS("TeX/PreferSystemTex", m_chkPreferSystemTex->isChecked());
            SET_SETTINGS("TeX/CustomBinDir", m_customTexBinEdit->text().trimmed());
        },

        [this]() {
            m_defaultEngineCombo->setCurrentIndex(0);
            m_chkAutoCompile->setChecked(false);
            m_chkAutoShowLog->setChecked(true);
            m_chkShellEscape->setChecked(false);
            m_extraLatexmkEdit->clear();
            m_chkPreferSystemTex->setChecked(false);
            m_customTexBinEdit->clear();
    });
}

void LtxPreferencesDialog::buildSpellingIndexingPage()
{
    auto *page = new QWidget();
    auto *root = new QVBoxLayout(page);

    auto *spellBox = new QGroupBox(tr("LaTeX-Aware Spellchecker (Hunspell)"), page);
    auto *spellForm = new QFormLayout(spellBox);

    m_chkInlineSpell = new QCheckBox(tr("Highlight spelling errors inline while editing"), spellBox);
    m_dictCombo = new QComboBox(spellBox);
    const QStringList dicts = LtxSpellChecker::instance().availableDictionaries();
    if (dicts.isEmpty()) {
        m_dictCombo->addItem(tr("(No dictionaries found)"), QString());
        m_dictCombo->setEnabled(false);
    } else {
        for (const QString &d : dicts) {
            m_dictCombo->addItem(d, d);
        }
    }

    m_spellDebounceSpin = new QSpinBox(spellBox);
    m_spellDebounceSpin->setRange(100, 2000);
    m_spellDebounceSpin->setSingleStep(50);
    m_spellDebounceSpin->setSuffix(tr(" ms"));

    auto *btnUserDict = new QPushButton(tr("Manage User Dictionary..."), spellBox);

    spellForm->addRow(m_chkInlineSpell);
    spellForm->addRow(tr("Dictionary:"), m_dictCombo);
    spellForm->addRow(tr("Scan Debounce:"), m_spellDebounceSpin);
    spellForm->addRow(btnUserDict);

    auto *idxBox = new QGroupBox(tr("Project Indexer (Labels & BibTeX)"), page);
    auto *idxForm = new QFormLayout(idxBox);

    m_indexDebounceSpin = new QSpinBox(idxBox);
    m_indexDebounceSpin->setRange(100, 3000);
    m_indexDebounceSpin->setSingleStep(50);
    m_indexDebounceSpin->setSuffix(tr(" ms"));

    m_ignoredDirsEdit = new QLineEdit(idxBox);
    m_ignoredDirsEdit->setPlaceholderText(QStringLiteral("build, out, _minted-"));

    idxForm->addRow(tr("Live Re-index Delay:"), m_indexDebounceSpin);
    idxForm->addRow(tr("Ignored Directory Prefixes:"), m_ignoredDirsEdit);

    root->addWidget(spellBox);
    root->addWidget(idxBox);
    root->addStretch();

    connect(btnUserDict, &QPushButton::clicked, this, &LtxPreferencesDialog::openUserDictionaryRequested);

    registerPage(
        tr("Spelling & Indexing"), page,
        [this]() {
            DEF_SETTINGS;
            m_chkInlineSpell->setChecked(GET_SETTINGS_WITH("Tools/InlineSpellcheck", bool, true));
            const QString curDict = LtxSpellChecker::instance().currentDictionary();
            const int idx = m_dictCombo->findData(curDict);
            if (idx >= 0) m_dictCombo->setCurrentIndex(idx);
            m_spellDebounceSpin->setValue(GET_SETTINGS_WITH("Tools/SpellcheckDebounceMs", int, 300));
            m_indexDebounceSpin->setValue(GET_SETTINGS_WITH("Indexer/BufferDebounceMs", int, 350));
            m_ignoredDirsEdit->setText(
                GET_SETTINGS_WITH("Indexer/IgnoredDirs", QString, QStringLiteral("build, out, _minted-")));
        },

        [this]() {
            DEF_SETTINGS;
            SET_SETTINGS("Tools/InlineSpellcheck", m_chkInlineSpell->isChecked());
            SET_SETTINGS("Tools/SpellcheckDebounceMs", m_spellDebounceSpin->value());
            SET_SETTINGS("Indexer/BufferDebounceMs", m_indexDebounceSpin->value());
            SET_SETTINGS("Indexer/IgnoredDirs", m_ignoredDirsEdit->text().trimmed());
            const QString chosenDict = m_dictCombo->currentData().toString();
            if (!chosenDict.isEmpty() && chosenDict != LtxSpellChecker::instance().currentDictionary()) {
                LtxSpellChecker::instance().loadDictionary(chosenDict);
            }
        },

        [this]() {
            m_chkInlineSpell->setChecked(true);
            m_spellDebounceSpin->setValue(300);
            m_indexDebounceSpin->setValue(350);
            m_ignoredDirsEdit->setText(QStringLiteral("build, out, _minted-"));
    });
}

void LtxPreferencesDialog::buildSessionFilesPage()
{
    auto *page = new QWidget();
    auto *root = new QVBoxLayout(page);

    auto *sessBox = new QGroupBox(tr("Session & Recovery"), page);
    auto *sessForm = new QFormLayout(sessBox);

    m_chkRestoreSession = new QCheckBox(tr("Restore open projects and tabs on startup"), sessBox);
    m_chkRestoreUnsaved = new QCheckBox(tr("Restore unsaved buffer edits on startup"), sessBox);
    m_sessionIntervalSpin = new QSpinBox(sessBox);
    m_sessionIntervalSpin->setRange(500, 30000);
    m_sessionIntervalSpin->setSingleStep(500);
    m_sessionIntervalSpin->setSuffix(tr(" ms"));

    m_chkAutoReloadExternal = new QCheckBox(
        tr("Automatically reload unmodified files when changed on disk"), sessBox);

    m_maxRecentSpin = new QSpinBox(sessBox);
    m_maxRecentSpin->setRange(3, 25);

    sessForm->addRow(m_chkRestoreSession);
    sessForm->addRow(m_chkRestoreUnsaved);
    sessForm->addRow(tr("Session Autosave Delay:"), m_sessionIntervalSpin);
    sessForm->addRow(m_chkAutoReloadExternal);
    sessForm->addRow(tr("Recent Projects Limit:"), m_maxRecentSpin);

    root->addWidget(sessBox);
    root->addStretch();

    registerPage(
        tr("Session & Files"), page,
        [this]() {
            DEF_SETTINGS;
            m_chkRestoreSession->setChecked(GET_SETTINGS_WITH("Session/RestoreOnStartup", bool, true));
            m_chkRestoreUnsaved->setChecked(GET_SETTINGS_WITH("Session/RestoreUnsavedBuffers", bool, true));
            m_sessionIntervalSpin->setValue(GET_SETTINGS_WITH("Session/SaveIntervalMs", int, 1500));
            m_chkAutoReloadExternal->setChecked(GET_SETTINGS_WITH("Files/AutoReloadExternal", bool, true));
            m_maxRecentSpin->setValue(GET_SETTINGS_WITH("Project/MaxRecent", int, 10));
        },

        [this]() {
            DEF_SETTINGS;
            SET_SETTINGS("Session/RestoreOnStartup", m_chkRestoreSession->isChecked());
            SET_SETTINGS("Session/RestoreUnsavedBuffers", m_chkRestoreUnsaved->isChecked());
            SET_SETTINGS("Session/SaveIntervalMs", m_sessionIntervalSpin->value());
            SET_SETTINGS("Files/AutoReloadExternal", m_chkAutoReloadExternal->isChecked());
            SET_SETTINGS("Project/MaxRecent", m_maxRecentSpin->value());
        },

        [this]() {
            m_chkRestoreSession->setChecked(true);
            m_chkRestoreUnsaved->setChecked(true);
            m_sessionIntervalSpin->setValue(1500);
            m_chkAutoReloadExternal->setChecked(true);
            m_maxRecentSpin->setValue(10);
    });
}

void LtxPreferencesDialog::buildInputSyncPage()
{
    auto *page = new QWidget();
    auto *root = new QVBoxLayout(page);

    auto *inputBox = new QGroupBox(tr("Touch, Trackpad & SyncTeX"), page);
    auto *form = new QFormLayout(inputBox);

    m_chkTrackpadInertia = new QCheckBox(tr("Enable synthetic kinetic inertia on trackpad scroll"), inputBox);
    m_longPressSpin = new QSpinBox(inputBox);
    m_longPressSpin->setRange(250, 1500);
    m_longPressSpin->setSingleStep(50);
    m_longPressSpin->setSuffix(tr(" ms"));

    m_chkTouchHandles = new QCheckBox(tr("Show touch drag-handles on touch word/line selection"), inputBox);

    m_syncFlashSpin = new QSpinBox(inputBox);
    m_syncFlashSpin->setRange(300, 3000);
    m_syncFlashSpin->setSingleStep(100);
    m_syncFlashSpin->setSuffix(tr(" ms"));

    form->addRow(m_chkTrackpadInertia);
    form->addRow(tr("Touch Long-Press Delay:"), m_longPressSpin);
    form->addRow(m_chkTouchHandles);
    form->addRow(tr("Forward-Sync Flash Duration:"), m_syncFlashSpin);

    root->addWidget(inputBox);
    root->addStretch();

    registerPage(
        tr("Input & SyncTeX"), page,
        [this]() {
            DEF_SETTINGS;
            m_chkTrackpadInertia->setChecked(GET_SETTINGS_WITH("Input/TrackpadInertia", bool, true));
            m_longPressSpin->setValue(GET_SETTINGS_WITH("Input/TouchLongPressMs", int, 550));
            m_chkTouchHandles->setChecked(GET_SETTINGS_WITH("Input/TouchSelectionHandles", bool, true));
            m_syncFlashSpin->setValue(GET_SETTINGS_WITH("SyncTeX/FlashDurationMs", int, 1100));
        },

        [this]() {
            DEF_SETTINGS;
            SET_SETTINGS("Input/TrackpadInertia", m_chkTrackpadInertia->isChecked());
            SET_SETTINGS("Input/TouchLongPressMs", m_longPressSpin->value());
            SET_SETTINGS("Input/TouchSelectionHandles", m_chkTouchHandles->isChecked());
            SET_SETTINGS("SyncTeX/FlashDurationMs", m_syncFlashSpin->value());
        },

        [this]() {
            m_chkTrackpadInertia->setChecked(true);
            m_longPressSpin->setValue(550);
            m_chkTouchHandles->setChecked(true);
            m_syncFlashSpin->setValue(1100);
    });
}

void LtxPreferencesDialog::buildShortcutsPage()
{
    auto *page = new QWidget();
    auto *root = new QVBoxLayout(page);

    auto *topRow = new QHBoxLayout();
    m_shortcutSearchEdit = new QLineEdit(page);
    m_shortcutSearchEdit->setPlaceholderText(tr("Filter actions or shortcuts..."));
    m_shortcutSearchEdit->setClearButtonEnabled(true);

    auto *btnResetOne = new QPushButton(tr("Reset Selected"), page);
    auto *btnClearOne = new QPushButton(tr("Clear Selected"), page);
    auto *presetCombo = new QComboBox(page);
    presetCombo->addItem(tr("Preset..."), QString());
    presetCombo->addItem(tr("Shipped Defaults"), QStringLiteral("default"));
    presetCombo->addItem(tr("Overleaf-Style"), QStringLiteral("overleaf"));

    topRow->addWidget(m_shortcutSearchEdit, 1);
    topRow->addWidget(btnResetOne);
    topRow->addWidget(btnClearOne);
    topRow->addWidget(presetCombo);

    m_shortcutActions = collectConfigurableActions(m_menuBar);

    m_shortcutTable = new QTableWidget(m_shortcutActions.size(), 3, page);
    m_shortcutTable->setHorizontalHeaderLabels({tr("Action"), tr("Shortcut"), tr("Default")});
    m_shortcutTable->verticalHeader()->hide();
    m_shortcutTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_shortcutTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_shortcutTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_shortcutTable->setColumnWidth(1, 180);
    m_shortcutTable->setColumnWidth(2, 130);

    for (int i = 0; i < m_shortcutActions.size(); ++i) {
        QAction *act = m_shortcutActions.at(i);
        const QString cleanText = QString(act->text()).remove(QLatin1Char('&'));
        auto *nameItem = new QTableWidgetItem(cleanText);
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        nameItem->setToolTip(act->objectName());

        auto *seqEdit = new QKeySequenceEdit(act->shortcut(), m_shortcutTable);
        seqEdit->setClearButtonEnabled(true);

        const QKeySequence defSeq = QKeySequence::fromString(
            act->property("_ltxDefaultShortcut").toString(), QKeySequence::PortableText);
        auto *defItem = new QTableWidgetItem(defSeq.toString(QKeySequence::NativeText));
        defItem->setFlags(defItem->flags() & ~Qt::ItemIsEditable);

        m_shortcutTable->setItem(i, 0, nameItem);
        m_shortcutTable->setCellWidget(i, 1, seqEdit);
        m_shortcutTable->setItem(i, 2, defItem);

        connect(seqEdit, &QKeySequenceEdit::keySequenceChanged, this, [this, i, seqEdit](const QKeySequence &seq) {
            if (seq.isEmpty()) {
                return;
            }

            for (int r = 0; r < m_shortcutTable->rowCount(); ++r) {
                if (r == i) continue;
                auto *other = qobject_cast<QKeySequenceEdit *>(m_shortcutTable->cellWidget(r, 1));
                if (other && other->keySequence() == seq) {
                    const QString otherName = m_shortcutTable->item(r, 0)->text();
                    const auto ans = QMessageBox::question(
                        this,
                        tr("Shortcut Conflict"),
                        tr("'%1' is already assigned to '%2'.\nClear the existing binding and assign it here?")
                            .arg(seq.toString(QKeySequence::NativeText), otherName));

                    if (ans == QMessageBox::Yes) {
                        QSignalBlocker b(other);
                        other->clear();
                    } else {
                        QSignalBlocker b(seqEdit);
                        seqEdit->setKeySequence(m_shortcutActions.at(i)->shortcut());
                    }

                    break;
                }
            }
        });
    }

    root->addLayout(topRow);
    root->addWidget(m_shortcutTable, 1);

    connect(m_shortcutSearchEdit, &QLineEdit::textChanged,
            this, &LtxPreferencesDialog::filterShortcutsTable);

    connect(btnResetOne, &QPushButton::clicked, this, [this]() {
        const int r = m_shortcutTable->currentRow();
        if (r < 0 || r >= m_shortcutActions.size()) return;
        const QKeySequence defSeq = QKeySequence::fromString(
            m_shortcutActions.at(r)->property("_ltxDefaultShortcut").toString(), QKeySequence::PortableText);
        if (auto *edit = qobject_cast<QKeySequenceEdit *>(m_shortcutTable->cellWidget(r, 1))) {
            edit->setKeySequence(defSeq);
        }
    });

    connect(btnClearOne, &QPushButton::clicked, this, [this]() {
        const int r = m_shortcutTable->currentRow();
        if (r < 0) return;
        if (auto *edit = qobject_cast<QKeySequenceEdit *>(m_shortcutTable->cellWidget(r, 1))) {
            edit->clear();
        }
    });

    connect(presetCombo, &QComboBox::currentIndexChanged, this, [this, presetCombo]() {
        const QString id = presetCombo->currentData().toString();
        if (!id.isEmpty()) {
            applyShortcutPreset(id);
            QSignalBlocker b(presetCombo);
            presetCombo->setCurrentIndex(0);
        }
    });

    registerPage(
        tr("Shortcuts"), page,
        [this]() {
            for (int i = 0; i < m_shortcutActions.size(); ++i) {
                if (auto *edit = qobject_cast<QKeySequenceEdit *>(m_shortcutTable->cellWidget(i, 1))) {
                    QSignalBlocker b(edit);
                    edit->setKeySequence(m_shortcutActions.at(i)->shortcut());
                }
            }
        },

        [this]() {
            DEF_SETTINGS;
            settings.beginGroup(QStringLiteral("Shortcuts"));
            for (int i = 0; i < m_shortcutActions.size(); ++i) {
                QAction *act = m_shortcutActions.at(i);
                auto *edit = qobject_cast<QKeySequenceEdit *>(m_shortcutTable->cellWidget(i, 1));
                if (!edit) continue;
                const QKeySequence seq = edit->keySequence();
                act->setShortcut(seq);
                const QString defPort = act->property("_ltxDefaultShortcut").toString();
                const QString curPort = seq.toString(QKeySequence::PortableText);
                if (curPort == defPort) {
                    settings.remove(act->objectName());
                } else {
                    settings.setValue(act->objectName(), curPort);
                }
            }
            settings.endGroup();
        },

        [this]() {
            applyShortcutPreset(QStringLiteral("default"));
    });
}

void LtxPreferencesDialog::filterShortcutsTable(const QString &needle)
{
    const QString q = needle.trimmed();
    for (int r = 0; r < m_shortcutTable->rowCount(); ++r) {
        const QString name = m_shortcutTable->item(r, 0)->text();
        auto *edit = qobject_cast<QKeySequenceEdit *>(m_shortcutTable->cellWidget(r, 1));
        const QString seqStr = edit ? edit->keySequence().toString(QKeySequence::NativeText) : QString();
        const bool match = q.isEmpty()
            || name.contains(q, Qt::CaseInsensitive)
            || seqStr.contains(q, Qt::CaseInsensitive);
        m_shortcutTable->setRowHidden(r, !match);
    }
}

void LtxPreferencesDialog::applyShortcutPreset(const QString &preset)
{
    for (int i = 0; i < m_shortcutActions.size(); ++i) {
        QAction *act = m_shortcutActions.at(i);
        auto *edit = qobject_cast<QKeySequenceEdit *>(m_shortcutTable->cellWidget(i, 1));
        if (!edit) continue;

        QKeySequence seq = QKeySequence::fromString(
            act->property("_ltxDefaultShortcut").toString(), QKeySequence::PortableText);

        if (preset == QLatin1String("overleaf") && m_menuBar) {
            if (act == m_menuBar->B_R) seq = QKeySequence(Qt::CTRL | Qt::Key_S);
            else if (act == m_menuBar->E_M) seq = QKeySequence(Qt::CTRL | Qt::Key_Slash);
            else if (act == m_menuBar->E_F) seq = QKeySequence(Qt::CTRL | Qt::Key_F);
        }

        QSignalBlocker b(edit);
        edit->setKeySequence(seq);
    }
}

/*!
    Applies any persisted shortcut overrides in the \c Shortcuts settings group
    to the configurable actions inside \a menuBar.
*/
void LtxPreferencesDialog::applySavedShortcuts(LtxMenuBar *menuBar)
{
    if (!menuBar) {
        return;
    }

    const QList<QAction *> actions = collectConfigurableActions(menuBar);
    DEF_SETTINGS;
    settings.beginGroup(QStringLiteral("Shortcuts"));
    for (QAction *act : actions) {
        if (settings.contains(act->objectName())) {
            const QString port = settings.value(act->objectName()).toString();
            act->setShortcut(QKeySequence::fromString(port, QKeySequence::PortableText));
        }
    }

    settings.endGroup();
}

void LtxPreferencesDialog::onApply()
{
    for (const PageEntry &p : std::as_const(m_pages)) {
        if (p.save) {
            p.save();
        }
    }

    emit preferencesApplied();
}

void LtxPreferencesDialog::onAccept()
{
    onApply();
    accept();
}

void LtxPreferencesDialog::onRestoreDefaults()
{
    const int idx = m_navList->currentRow();
    if (idx < 0 || idx >= m_pages.size()) {
        return;
    }

    if (QMessageBox::question(
            this, tr("Restore Defaults"),
            tr("Restore default values for '%1'?").arg(m_pages.at(idx).title))
        != QMessageBox::Yes) {
        return;
    }

    if (m_pages.at(idx).resetDefaults) {
        m_pages.at(idx).resetDefaults();
    }
}

LTX_END_NAMESPACE
