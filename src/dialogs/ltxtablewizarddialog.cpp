#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPdfDocument>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <Qsci/qsciscintilla.h>

#include <dialogs/LtxTableWizardDialog>
#include <compile/LtxCompiler>
#include <compile/LtxPackageManager>
#include <editor/lexers/LtxLatexLexer>
#include <editor/LtxColorScheme>
#include <editor/LtxLexerFactory>

LTX_NAMESPACE

class TablePreviewCanvas : public QWidget
{
public:
    explicit TablePreviewCanvas(LtxTableWizardDialog *owner, QWidget *parent = nullptr)
        : QWidget(parent),
          m_owner(owner)
    {
        setMinimumSize(280, 180);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillRect(rect(), Qt::white);
        if (m_owner) {
            m_owner->drawInstantTablePreview(painter, rect().adjusted(16, 16, -16, -16));
        }
    }

private:
    LtxTableWizardDialog *m_owner = nullptr;
};

namespace
{

QString escapeLatexCell(const QString &raw)
{
    QString out;
    out.reserve(raw.size() + 8);
    for (const QChar c : raw) {
        if (c == QLatin1Char('&') || c == QLatin1Char('%') || c == QLatin1Char('#') || c == QLatin1Char('_')) {
            out.append(QLatin1Char('\\'));
            out.append(c);
        } else {
            out.append(c);
        }
    }
    return out;
}

}

/*!
    \class LtxTableWizardDialog
    \inmodule TeXnical
    \brief The LtxTableWizardDialog class provides an interactive grid editor
    and previewer for generating LaTeX tables.

    Supported environments include \c tabular, \c tabularx, \c longtable, and
    \c array, with \c booktabs, \c \\hline, or borderless styling, per-column
    alignment and vertical borders, horizontal cell merging via
    \c \\multicolumn, CSV/TSV/`&` clipboard pasting, cell wrapping shortcuts,
    an instant schematic preview, and on-demand PDF compilation.

    \sa LtxFigureWizardDialog, LtxTikzWizardDialog
*/

/*!
    \struct LtxTableWizardDialog::ColumnSpec
    \inmodule TeXnical
    \brief The ColumnSpec struct describes the alignment, width, and vertical
    border rules for a single table column.
*/

/*!
    \struct LtxTableWizardDialog::MergeSpan
    \inmodule TeXnical
    \brief The MergeSpan struct records a horizontal \c \\multicolumn merge
    spanning multiple columns in a row.
*/

/*!
    Constructs a table wizard dialog with a default 4×3 sample table and the
    given \a parent.
*/
LtxTableWizardDialog::LtxTableWizardDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Interactive LaTeX Table Wizard"));
    resize(1120, 740);

    m_colSpecs.resize(3);
    m_colSpecs[0].align = QStringLiteral("l");
    m_colSpecs[1].align = QStringLiteral("c");
    m_colSpecs[2].align = QStringLiteral("r");
    m_rowRulesAfter = {true, false, false, false};

    setupUi();
    setupShortcuts();

    m_grid->setItem(0, 0, new QTableWidgetItem(tr("Item")));
    m_grid->setItem(0, 1, new QTableWidgetItem(tr("Quantity")));
    m_grid->setItem(0, 2, new QTableWidgetItem(tr("Value")));
    m_grid->setItem(1, 0, new QTableWidgetItem(tr("Alpha")));
    m_grid->setItem(1, 1, new QTableWidgetItem(QStringLiteral("4")));
    m_grid->setItem(1, 2, new QTableWidgetItem(QStringLiteral("12.50")));
    m_grid->setItem(2, 0, new QTableWidgetItem(tr("Beta")));
    m_grid->setItem(2, 1, new QTableWidgetItem(QStringLiteral("9")));
    m_grid->setItem(2, 2, new QTableWidgetItem(QStringLiteral("27.10")));

    applyColumnControlsFromSpec(0);
    rebuildPreview();
}

/*!
    Destroys the dialog, terminating any running preview compilation process and
    deleting the temporary build directory.
*/
LtxTableWizardDialog::~LtxTableWizardDialog()
{
    if (m_previewProc && m_previewProc->state() != QProcess::NotRunning) {
        m_previewProc->kill();
        m_previewProc->waitForFinished(500);
    }

    delete m_tempDir;
}

void LtxTableWizardDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    auto *mainSplit = new QSplitter(Qt::Horizontal, this);
    mainSplit->setChildrenCollapsible(false);

    // Left -> Editable Grid + Column/Table Settings ---
    auto *leftPane = new QWidget(mainSplit);
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(6);

    // Quick edit toolbar
    auto *toolRow = new QHBoxLayout();
    auto *btnAddRow = new QPushButton(tr("+ Row"), leftPane);
    auto *btnDelRow = new QPushButton(tr("- Row"), leftPane);
    auto *btnAddCol = new QPushButton(tr("+ Col"), leftPane);
    auto *btnDelCol = new QPushButton(tr("- Col"), leftPane);
    auto *btnPaste = new QPushButton(tr("Paste CSV/TSV"), leftPane);
    auto *btnBold = new QPushButton(tr("B"), leftPane);
    btnBold->setFixedWidth(28);
    btnBold->setToolTip(tr("Bold cell (Ctrl+B)"));
    auto *btnItalic = new QPushButton(tr("I"), leftPane);
    btnItalic->setFixedWidth(28);
    btnItalic->setToolTip(tr("Italic cell (Ctrl+I)"));
    auto *btnMath = new QPushButton(QStringLiteral("$x$"), leftPane);
    btnMath->setFixedWidth(34);
    btnMath->setToolTip(tr("Math wrap cell (Ctrl+M)"));
    auto *btnMerge = new QPushButton(tr("Merge/Split"), leftPane);
    btnMerge->setToolTip(tr("Merge selected cells horizontally (Ctrl+Shift+M)"));
    auto *btnRuleAfter = new QPushButton(tr("Rule Below"), leftPane);
    btnRuleAfter->setToolTip(tr("Toggle horizontal rule after current row (Ctrl+Alt+H)"));

    toolRow->addWidget(btnAddRow);
    toolRow->addWidget(btnDelRow);
    toolRow->addWidget(btnAddCol);
    toolRow->addWidget(btnDelCol);
    toolRow->addWidget(btnPaste);
    toolRow->addWidget(btnBold);
    toolRow->addWidget(btnItalic);
    toolRow->addWidget(btnMath);
    toolRow->addWidget(btnMerge);
    toolRow->addWidget(btnRuleAfter);
    toolRow->addStretch();

    m_grid = new QTableWidget(4, 3, leftPane);
    m_grid->installEventFilter(this);
    m_grid->setSelectionMode(QAbstractItemView::ContiguousSelection);
    m_grid->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_grid->horizontalHeader()->setDefaultSectionSize(110);

    // Active Column inspector
    auto *colBox = new QGroupBox(tr("Active Column Properties"), leftPane);
    auto *colRow = new QHBoxLayout(colBox);
    m_activeColLabel = new QLabel(tr("Col 1:"), colBox);
    m_colAlignCombo = new QComboBox(colBox);
    m_colAlignCombo->addItem(tr("Left (l)"), QStringLiteral("l"));
    m_colAlignCombo->addItem(tr("Center (c)"), QStringLiteral("c"));
    m_colAlignCombo->addItem(tr("Right (r)"), QStringLiteral("r"));
    m_colAlignCombo->addItem(tr("Paragraph Top (p{w})"), QStringLiteral("p"));
    m_colAlignCombo->addItem(tr("Paragraph Mid (m{w})"), QStringLiteral("m"));
    m_colAlignCombo->addItem(tr("Flexible (X)"), QStringLiteral("X"));
    m_colAlignCombo->addItem(tr("Decimal (S)"), QStringLiteral("S"));

    m_colWidthEdit = new QLineEdit(QStringLiteral("2.5cm"), colBox);
    m_colWidthEdit->setMaximumWidth(80);
    m_colWidthEdit->setEnabled(false);

    m_chkColLeftBar = new QCheckBox(tr("Left |"), colBox);
    m_chkColRightBar = new QCheckBox(tr("Right |"), colBox);

    colRow->addWidget(m_activeColLabel);
    colRow->addWidget(m_colAlignCombo);
    colRow->addWidget(new QLabel(tr("Width:"), colBox));
    colRow->addWidget(m_colWidthEdit);
    colRow->addWidget(m_chkColLeftBar);
    colRow->addWidget(m_chkColRightBar);
    colRow->addStretch();

    // Table Structure & Float Options
    auto *optBox = new QGroupBox(tr("Table Environment & Float Options"), leftPane);
    auto *optGrid = new QFormLayout(optBox);

    auto *dimRow = new QHBoxLayout();
    m_rowsSpin = new QSpinBox(optBox);
    m_rowsSpin->setRange(1, 100);
    m_rowsSpin->setValue(4);
    m_colsSpin = new QSpinBox(optBox);
    m_colsSpin->setRange(1, 30);
    m_colsSpin->setValue(3);
    m_envCombo = new QComboBox(optBox);
    m_envCombo->addItems({QStringLiteral("tabular"), QStringLiteral("tabularx"),
        QStringLiteral("longtable"), QStringLiteral("array")});
    m_tabularxWidthEdit = new QLineEdit(QStringLiteral("\\textwidth"), optBox);
    m_tabularxWidthEdit->setMaximumWidth(95);
    m_tabularxWidthEdit->setEnabled(false);
    dimRow->addWidget(new QLabel(tr("Rows:")));
    dimRow->addWidget(m_rowsSpin);
    dimRow->addWidget(new QLabel(tr("Cols:")));
    dimRow->addWidget(m_colsSpin);
    dimRow->addWidget(new QLabel(tr("Env:")));
    dimRow->addWidget(m_envCombo);
    dimRow->addWidget(m_tabularxWidthEdit);

    auto *styleRow = new QHBoxLayout();
    m_ruleStyleCombo = new QComboBox(optBox);
    m_ruleStyleCombo->addItem(tr("booktabs (\\toprule/\\midrule/\\bottomrule)"), QStringLiteral("booktabs"));
    m_ruleStyleCombo->addItem(tr("Classic (\\hline)"), QStringLiteral("hline"));
    m_ruleStyleCombo->addItem(tr("No Borders"), QStringLiteral("none"));

    m_fontSizeCombo = new QComboBox(optBox);
    m_fontSizeCombo->addItems({QStringLiteral("(Normal)"), QStringLiteral("\\small"),
        QStringLiteral("\\footnotesize"), QStringLiteral("\\scriptsize")});
    m_arrayStretchEdit = new QLineEdit(QStringLiteral("1.0"), optBox);
    m_arrayStretchEdit->setMaximumWidth(55);
    styleRow->addWidget(m_ruleStyleCombo, 1);
    styleRow->addWidget(new QLabel(tr("Size:")));
    styleRow->addWidget(m_fontSizeCombo);
    styleRow->addWidget(new QLabel(tr("Stretch:")));
    styleRow->addWidget(m_arrayStretchEdit);

    auto *flagsRow = new QHBoxLayout();
    m_chkBoldHeader = new QCheckBox(tr("Bold header row"), optBox);
    m_chkBoldHeader->setChecked(true);
    m_chkEscapeSpecials = new QCheckBox(tr("Auto-escape &, %, #, _"), optBox);
    m_chkEscapeSpecials->setChecked(false);
    m_chkResizeToTextWidth = new QCheckBox(tr("\\resizebox{\\textwidth}{!}"), optBox);
    flagsRow->addWidget(m_chkBoldHeader);
    flagsRow->addWidget(m_chkEscapeSpecials);
    flagsRow->addWidget(m_chkResizeToTextWidth);
    flagsRow->addStretch();

    auto *floatRow = new QHBoxLayout();
    m_chkWrapFloat = new QCheckBox(tr("Wrap in table float"), optBox);
    m_chkWrapFloat->setChecked(true);
    m_chkStarFloat = new QCheckBox(tr("table*"), optBox);
    m_chkCentering = new QCheckBox(tr("\\centering"), optBox);
    m_chkCentering->setChecked(true);
    m_chkPlaceH = new QCheckBox(QStringLiteral("h"), optBox); m_chkPlaceH->setChecked(true);
    m_chkPlaceT = new QCheckBox(QStringLiteral("t"), optBox); m_chkPlaceT->setChecked(true);
    m_chkPlaceB = new QCheckBox(QStringLiteral("b"), optBox);
    m_chkPlaceP = new QCheckBox(QStringLiteral("p"), optBox);
    floatRow->addWidget(m_chkWrapFloat);
    floatRow->addWidget(m_chkStarFloat);
    floatRow->addWidget(m_chkCentering);
    floatRow->addWidget(m_chkPlaceH);
    floatRow->addWidget(m_chkPlaceT);
    floatRow->addWidget(m_chkPlaceB);
    floatRow->addWidget(m_chkPlaceP);
    floatRow->addStretch();

    auto *capRow = new QHBoxLayout();
    m_captionEdit = new QLineEdit(optBox);
    m_captionEdit->setPlaceholderText(tr("Table caption..."));
    m_captionPosCombo = new QComboBox(optBox);
    m_captionPosCombo->addItem(tr("Caption Above"), QStringLiteral("above"));
    m_captionPosCombo->addItem(tr("Caption Below"), QStringLiteral("below"));
    m_labelEdit = new QLineEdit(QStringLiteral("tab:"), optBox);
    m_labelEdit->setMaximumWidth(140);
    capRow->addWidget(m_captionEdit, 1);
    capRow->addWidget(m_captionPosCombo);
    capRow->addWidget(new QLabel(tr("Label:")));
    capRow->addWidget(m_labelEdit);

    optGrid->addRow(tr("Size & Type:"), dimRow);
    optGrid->addRow(tr("Rules & Font:"), styleRow);
    optGrid->addRow(flagsRow);
    optGrid->addRow(floatRow);
    optGrid->addRow(tr("Caption:"), capRow);

    leftLayout->addLayout(toolRow);
    leftLayout->addWidget(m_grid, 1);
    leftLayout->addWidget(colBox);
    leftLayout->addWidget(optBox);

    // Right -> Vertical split of Live Visual Preview + Uneditable Code Preview ---
    auto *rightSplit = new QSplitter(Qt::Vertical, mainSplit);
    rightSplit->setChildrenCollapsible(false);

    m_previewTabs = new QTabWidget(rightSplit);
    m_instantCanvas = new TablePreviewCanvas(this, m_previewTabs);

    auto *pdfPage = new QWidget(m_previewTabs);
    auto *pdfLayout = new QVBoxLayout(pdfPage);
    pdfLayout->setContentsMargins(4, 4, 4, 4);
    auto *pdfBar = new QHBoxLayout();
    m_btnCompilePdf = new QPushButton(tr("Compile Real LaTeX Preview (F5)"), pdfPage);
    pdfBar->addWidget(m_btnCompilePdf);
    pdfBar->addStretch();
    auto *pdfScroll = new QScrollArea(pdfPage);
    pdfScroll->setWidgetResizable(true);
    m_pdfPreviewLabel = new QLabel(tr("Click 'Compile Real LaTeX Preview (F5)' to render with pdflatex."), pdfScroll);
    m_pdfPreviewLabel->setAlignment(Qt::AlignCenter);
    pdfScroll->setWidget(m_pdfPreviewLabel);
    pdfLayout->addLayout(pdfBar);
    pdfLayout->addWidget(pdfScroll, 1);

    m_previewTabs->addTab(m_instantCanvas, tr("Instant Visual Preview"));
    m_previewTabs->addTab(pdfPage, tr("LaTeX PDF Output"));

    auto *codeBox = new QWidget(rightSplit);
    auto *codeLayout = new QVBoxLayout(codeBox);
    codeLayout->setContentsMargins(0, 0, 0, 0);
    codeLayout->setSpacing(4);
    auto *codeHeader = new QHBoxLayout();
    codeHeader->addWidget(new QLabel(tr("Generated LaTeX Code (Read-Only)"), codeBox));
    auto *btnCopyCode = new QPushButton(tr("Copy Code"), codeBox);
    btnCopyCode->setFlat(true);
    codeHeader->addStretch();
    codeHeader->addWidget(btnCopyCode);

    m_codePreview = new QsciScintilla(codeBox);
    m_codePreview->setUtf8(true);
    m_codePreview->setReadOnly(true);
    m_codePreview->setWrapMode(QsciScintilla::WrapNone);
    m_codePreview->setMarginLineNumbers(0, true);
    m_codePreview->setMarginWidth(0, QStringLiteral("0000"));
    m_codePreview->setMarginWidth(1, 0);
    m_codeLexer = new LtxLatexLexer(m_codePreview);
    m_codePreview->setLexer(m_codeLexer);
    const LtxColorScheme scheme = LtxColorScheme::effectiveScheme();
    LtxLexerFactory::applyColorScheme(m_codeLexer, scheme);
    m_codePreview->setColor(scheme.styleDefault);
    m_codePreview->setPaper(scheme.paper);
    m_codePreview->setMarginsForegroundColor(scheme.marginFg);
    m_codePreview->setMarginsBackgroundColor(scheme.marginBg);

    codeLayout->addLayout(codeHeader);
    codeLayout->addWidget(m_codePreview, 1);

    rightSplit->addWidget(m_previewTabs);
    rightSplit->addWidget(codeBox);
    rightSplit->setStretchFactor(0, 1);
    rightSplit->setStretchFactor(1, 1);

    mainSplit->addWidget(leftPane);
    mainSplit->addWidget(rightSplit);
    mainSplit->setStretchFactor(0, 3);
    mainSplit->setStretchFactor(1, 2);

    // Bottom bar
    auto *bottomRow = new QHBoxLayout();
    m_pkgHintLabel = new QLabel(this);
    m_chkAddPackages = new QCheckBox(tr("Ensure required \\usepackage in preamble"), this);
    m_chkAddPackages->setChecked(true);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto *btnInsert = buttons->addButton(tr("Insert Table (Ctrl+Enter)"), QDialogButtonBox::AcceptRole);
    btnInsert->setDefault(true);

    bottomRow->addWidget(m_pkgHintLabel, 1);
    bottomRow->addWidget(m_chkAddPackages);
    bottomRow->addWidget(buttons);

    root->addWidget(mainSplit, 1);
    root->addLayout(bottomRow);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(btnCopyCode, &QPushButton::clicked, this, &LtxTableWizardDialog::onCopyCode);
    connect(m_btnCompilePdf, &QPushButton::clicked, this, &LtxTableWizardDialog::compileRealPdfPreview);

    connect(btnAddRow, &QPushButton::clicked, this, &LtxTableWizardDialog::onInsertRowBelow);
    connect(btnDelRow, &QPushButton::clicked, this, &LtxTableWizardDialog::onRemoveRow);
    connect(btnAddCol, &QPushButton::clicked, this, &LtxTableWizardDialog::onInsertColRight);
    connect(btnDelCol, &QPushButton::clicked, this, &LtxTableWizardDialog::onRemoveCol);
    connect(btnPaste, &QPushButton::clicked, this, &LtxTableWizardDialog::onPasteFromClipboard);
    connect(btnBold, &QPushButton::clicked, this, [this]() { onWrapSelection(QStringLiteral("\\textbf{"), QStringLiteral("}")); });
    connect(btnItalic, &QPushButton::clicked, this, [this]() { onWrapSelection(QStringLiteral("\\textit{"), QStringLiteral("}")); });
    connect(btnMath, &QPushButton::clicked, this, [this]() { onWrapSelection(QStringLiteral("$"), QStringLiteral("$")); });
    connect(btnMerge, &QPushButton::clicked, this, &LtxTableWizardDialog::onMergeOrSplitSelection);
    connect(btnRuleAfter, &QPushButton::clicked, this, &LtxTableWizardDialog::onToggleRowRuleAfter);

    connect(m_grid, &QTableWidget::cellChanged, this, &LtxTableWizardDialog::rebuildPreview);
    connect(m_grid, &QTableWidget::currentCellChanged, this, &LtxTableWizardDialog::onCurrentCellChanged);

    connect(m_rowsSpin, &QSpinBox::valueChanged, this, &LtxTableWizardDialog::onDimensionsChanged);
    connect(m_colsSpin, &QSpinBox::valueChanged, this, &LtxTableWizardDialog::onDimensionsChanged);

    connect(m_colAlignCombo, &QComboBox::currentIndexChanged, this, &LtxTableWizardDialog::onColumnSpecEdited);
    connect(m_colWidthEdit, &QLineEdit::textChanged, this, &LtxTableWizardDialog::onColumnSpecEdited);
    connect(m_chkColLeftBar, &QCheckBox::toggled, this, &LtxTableWizardDialog::onColumnSpecEdited);
    connect(m_chkColRightBar, &QCheckBox::toggled, this, &LtxTableWizardDialog::onColumnSpecEdited);

    auto hookRebuild = [this]() { rebuildPreview(); };
    connect(m_envCombo, &QComboBox::currentTextChanged, this, [this](const QString &env) {
        m_tabularxWidthEdit->setEnabled(env == QLatin1String("tabularx"));
        rebuildPreview();
    });

    connect(m_ruleStyleCombo, &QComboBox::currentIndexChanged, this, hookRebuild);
    connect(m_fontSizeCombo, &QComboBox::currentIndexChanged, this, hookRebuild);
    connect(m_captionPosCombo, &QComboBox::currentIndexChanged, this, hookRebuild);
    connect(m_chkBoldHeader, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkEscapeSpecials, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkWrapFloat, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkStarFloat, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkCentering, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkResizeToTextWidth, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkPlaceH, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkPlaceT, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkPlaceB, &QCheckBox::toggled, this, hookRebuild);
    connect(m_chkPlaceP, &QCheckBox::toggled, this, hookRebuild);
    connect(m_captionEdit, &QLineEdit::textChanged, this, hookRebuild);
    connect(m_labelEdit, &QLineEdit::textChanged, this, hookRebuild);
    connect(m_tabularxWidthEdit, &QLineEdit::textChanged, this, hookRebuild);
    connect(m_arrayStretchEdit, &QLineEdit::textChanged, this, hookRebuild);
}

void LtxTableWizardDialog::setupShortcuts()
{
    auto addSc = [this](const QKeySequence &seq, auto fn) {
        auto *sc = new QShortcut(seq, this);
        connect(sc, &QShortcut::activated, this, fn);
    };

    addSc(QKeySequence(Qt::CTRL | Qt::Key_Return), [this]() { accept(); });
    addSc(QKeySequence(Qt::Key_F5), [this]() { compileRealPdfPreview(); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_B), [this]() { onWrapSelection(QStringLiteral("\\textbf{"), QStringLiteral("}")); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_I), [this]() { onWrapSelection(QStringLiteral("\\textit{"), QStringLiteral("}")); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_M), [this]() { onWrapSelection(QStringLiteral("$"), QStringLiteral("$")); });
    addSc(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M), [this]() { onMergeOrSplitSelection(); });
    addSc(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V), [this]() { onPasteFromClipboard(); });
    addSc(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_H), [this]() { onToggleRowRuleAfter(); });
    addSc(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Down), [this]() { onInsertRowBelow(); });
    addSc(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Right), [this]() { onInsertColRight(); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_L), [this]() {
        m_colAlignCombo->setCurrentIndex(m_colAlignCombo->findData(QStringLiteral("l")));
    });

    addSc(QKeySequence(Qt::CTRL | Qt::Key_E), [this]() {
        m_colAlignCombo->setCurrentIndex(m_colAlignCombo->findData(QStringLiteral("c")));
    });

    addSc(QKeySequence(Qt::CTRL | Qt::Key_R), [this]() {
        m_colAlignCombo->setCurrentIndex(m_colAlignCombo->findData(QStringLiteral("r")));
    });
}

/*!
    \reimp
*/
bool LtxTableWizardDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_grid && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->matches(QKeySequence::Paste)) {
            const QString clip = QApplication::clipboard()->text();
            if (clip.contains(QLatin1Char('\t')) || clip.contains(QLatin1Char('\n'))) {
                onPasteFromClipboard();
                return true;
            }
        }
    }

    return QDialog::eventFilter(watched, event);
}

void LtxTableWizardDialog::onDimensionsChanged()
{
    const int r = m_rowsSpin->value();
    const int c = m_colsSpin->value();

    m_grid->blockSignals(true);
    m_grid->setRowCount(r);
    m_grid->setColumnCount(c);
    m_grid->blockSignals(false);

    while (m_colSpecs.size() < c) {
        m_colSpecs.append(ColumnSpec());
    }

    if (m_colSpecs.size() > c) {
        m_colSpecs.resize(c);
    }

    while (m_rowRulesAfter.size() < r) {
        m_rowRulesAfter.append(false);
    }

    if (m_rowRulesAfter.size() > r) {
        m_rowRulesAfter.resize(r);
    }

    rebuildPreview();
}

void LtxTableWizardDialog::onCurrentCellChanged(int row, int col)
{
    Q_UNUSED(row);
    if (col >= 0 && col < m_colSpecs.size()) {
        applyColumnControlsFromSpec(col);
    }
}

void LtxTableWizardDialog::applyColumnControlsFromSpec(int col)
{
    if (col < 0 || col >= m_colSpecs.size()) {
        return;
    }

    const ColumnSpec &spec = m_colSpecs.at(col);
    QSignalBlocker b1(m_colAlignCombo);
    QSignalBlocker b2(m_colWidthEdit);
    QSignalBlocker b3(m_chkColLeftBar);
    QSignalBlocker b4(m_chkColRightBar);

    m_activeColLabel->setText(tr("Col %1:").arg(col + 1));
    m_colAlignCombo->setCurrentIndex(qMax(0, m_colAlignCombo->findData(spec.align)));
    m_colWidthEdit->setText(spec.width);
    m_colWidthEdit->setEnabled(spec.align == QLatin1String("p") || spec.align == QLatin1String("m"));
    m_chkColLeftBar->setChecked(spec.leftBorder);
    m_chkColRightBar->setChecked(spec.rightBorder);
}

void LtxTableWizardDialog::onColumnSpecEdited()
{
    const int col = qBound(0, m_grid->currentColumn(), m_colSpecs.size() - 1);
    if (col < 0 || col >= m_colSpecs.size()) {
        return;
    }

    ColumnSpec &spec = m_colSpecs[col];
    spec.align = m_colAlignCombo->currentData().toString();
    spec.width = m_colWidthEdit->text().trimmed().isEmpty() ? QStringLiteral("2.5cm") : m_colWidthEdit->text().trimmed();
    spec.leftBorder = m_chkColLeftBar->isChecked();
    spec.rightBorder = m_chkColRightBar->isChecked();
    m_colWidthEdit->setEnabled(spec.align == QLatin1String("p") || spec.align == QLatin1String("m"));
    rebuildPreview();
}

void LtxTableWizardDialog::onInsertRowBelow()
{
    const int cur = qMax(0, m_grid->currentRow());
    const int next = cur + 1;
    m_grid->blockSignals(true);
    m_grid->insertRow(next);
    m_grid->blockSignals(false);
    m_rowRulesAfter.insert(next, false);
    QSignalBlocker b(m_rowsSpin);
    m_rowsSpin->setValue(m_grid->rowCount());
    rebuildPreview();
}

void LtxTableWizardDialog::onRemoveRow()
{
    if (m_grid->rowCount() <= 1) return;
    const int cur = qMax(0, m_grid->currentRow());
    m_grid->blockSignals(true);
    m_grid->removeRow(cur);
    m_grid->blockSignals(false);
    if (cur < m_rowRulesAfter.size()) m_rowRulesAfter.removeAt(cur);
    QSignalBlocker b(m_rowsSpin);
    m_rowsSpin->setValue(m_grid->rowCount());
    rebuildPreview();
}

void LtxTableWizardDialog::onInsertColRight()
{
    const int cur = qMax(0, m_grid->currentColumn());
    const int next = cur + 1;
    m_grid->blockSignals(true);
    m_grid->insertColumn(next);
    m_grid->blockSignals(false);
    m_colSpecs.insert(next, ColumnSpec());
    QSignalBlocker b(m_colsSpin);
    m_colsSpin->setValue(m_grid->columnCount());
    rebuildPreview();
}

void LtxTableWizardDialog::onRemoveCol()
{
    if (m_grid->columnCount() <= 1) return;
    const int cur = qMax(0, m_grid->currentColumn());
    m_grid->blockSignals(true);
    m_grid->removeColumn(cur);
    m_grid->blockSignals(false);
    if (cur < m_colSpecs.size()) m_colSpecs.removeAt(cur);
    QSignalBlocker b(m_colsSpin);
    m_colsSpin->setValue(m_grid->columnCount());
    rebuildPreview();
}

void LtxTableWizardDialog::onPasteFromClipboard()
{
    const QString text = QApplication::clipboard()->text();
    if (text.isEmpty()) return;

    QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.isEmpty()) return;

    QChar delim = QLatin1Char('\t');
    if (!lines.first().contains(QLatin1Char('\t'))) {
        if (lines.first().contains(QLatin1Char('&'))) delim = QLatin1Char('&');
        else if (lines.first().contains(QLatin1Char(','))) delim = QLatin1Char(',');
    }

    const int startR = qMax(0, m_grid->currentRow());
    const int startC = qMax(0, m_grid->currentColumn());
    int maxCols = m_grid->columnCount();

    QVector<QStringList> parsed;
    for (QString line : std::as_const(lines)) {
        if (line.endsWith(QLatin1Char('\r'))) line.chop(1);
        if (line.endsWith(QStringLiteral("\\\\"))) line.chop(2);
        QStringList cells = line.split(delim);
        for (QString &cell : cells) cell = cell.trimmed();
        maxCols = qMax(maxCols, startC + cells.size());
        parsed.append(cells);
    }

    const int neededRows = qMax(m_grid->rowCount(), startR + parsed.size());
    {
        QSignalBlocker b1(m_rowsSpin);
        QSignalBlocker b2(m_colsSpin);
        m_rowsSpin->setValue(neededRows);
        m_colsSpin->setValue(maxCols);
    }

    onDimensionsChanged();

    m_grid->blockSignals(true);
    for (int r = 0; r < parsed.size(); ++r) {
        const QStringList &cells = parsed.at(r);
        for (int c = 0; c < cells.size(); ++c) {
            m_grid->setItem(startR + r, startC + c, new QTableWidgetItem(cells.at(c)));
        }
    }

    m_grid->blockSignals(false);
    rebuildPreview();
}

void LtxTableWizardDialog::onWrapSelection(const QString &prefix, const QString &suffix)
{
    const QList<QTableWidgetSelectionRange> ranges = m_grid->selectedRanges();
    if (ranges.isEmpty()) return;

    m_grid->blockSignals(true);
    for (const auto &rng : ranges) {
        for (int r = rng.topRow(); r <= rng.bottomRow(); ++r) {
            for (int c = rng.leftColumn(); c <= rng.rightColumn(); ++c) {
                QTableWidgetItem *it = m_grid->item(r, c);
                if (!it) {
                    it = new QTableWidgetItem();
                    m_grid->setItem(r, c, it);
                }

                const QString cur = it->text();
                if (cur.startsWith(prefix) && cur.endsWith(suffix) && cur.size() >= prefix.size() + suffix.size()) {
                    it->setText(cur.mid(prefix.size(), cur.size() - prefix.size() - suffix.size()));
                } else {
                    it->setText(prefix + cur + suffix);
                }
            }
        }
    }

    m_grid->blockSignals(false);
    rebuildPreview();
}

void LtxTableWizardDialog::onMergeOrSplitSelection()
{
    const QList<QTableWidgetSelectionRange> ranges = m_grid->selectedRanges();
    if (ranges.isEmpty()) return;

    const auto rng = ranges.first();
    const int row = rng.topRow();
    const int col = rng.leftColumn();
    const int span = rng.rightColumn() - rng.leftColumn() + 1;

    if (m_grid->columnSpan(row, col) > 1) {
        m_grid->setSpan(row, col, 1, 1);
        for (int i = m_merges.size() - 1; i >= 0; --i) {
            if (m_merges.at(i).row == row && m_merges.at(i).col == col) {
                m_merges.removeAt(i);
            }
        }
    } else if (span > 1) {
        m_grid->setSpan(row, col, 1, span);
        m_merges.append({row, col, span, QStringLiteral("c")});
    }
    rebuildPreview();
}

void LtxTableWizardDialog::onToggleRowRuleAfter()
{
    const int row = m_grid->currentRow();
    if (row >= 0 && row < m_rowRulesAfter.size()) {
        m_rowRulesAfter[row] = !m_rowRulesAfter.at(row);
        rebuildPreview();
    }
}

QString LtxTableWizardDialog::buildColumnFormatString() const
{
    QString fmt;
    for (int c = 0; c < m_colSpecs.size(); ++c) {
        const ColumnSpec &spec = m_colSpecs.at(c);
        if (spec.leftBorder) fmt.append(QLatin1Char('|'));
        if (spec.align == QLatin1String("p") || spec.align == QLatin1String("m")) {
            fmt.append(QStringLiteral("%1{%2}").arg(spec.align, spec.width));
        } else {
            fmt.append(spec.align);
        }

        if (spec.rightBorder) fmt.append(QLatin1Char('|'));
    }
    return fmt;
}

QString LtxTableWizardDialog::escapeOrKeepCellText(const QString &raw) const
{
    return m_chkEscapeSpecials->isChecked() ? escapeLatexCell(raw) : raw;
}

void LtxTableWizardDialog::rebuildPreview()
{
    const int rows = m_grid->rowCount();
    const int cols = m_grid->columnCount();
    const QString env = m_envCombo->currentText();
    const QString ruleStyle = m_ruleStyleCombo->currentData().toString();
    const bool useBooktabs = (ruleStyle == QLatin1String("booktabs"));
    const bool useHline = (ruleStyle == QLatin1String("hline"));

    QSet<QString> pkgs;
    if (useBooktabs) pkgs.insert(QStringLiteral("booktabs"));
    if (env == QLatin1String("tabularx")) pkgs.insert(QStringLiteral("tabularx"));
    if (env == QLatin1String("longtable")) pkgs.insert(QStringLiteral("longtable"));
    if (m_chkResizeToTextWidth->isChecked()) pkgs.insert(QStringLiteral("graphicx"));
    for (const ColumnSpec &spec : std::as_const(m_colSpecs)) {
        if (spec.align == QLatin1String("m")) pkgs.insert(QStringLiteral("array"));
        if (spec.align == QLatin1String("S")) pkgs.insert(QStringLiteral("siunitx"));
    }

    QString out;
    const bool wrapFloat = m_chkWrapFloat->isChecked() && env != QLatin1String("longtable") && env != QLatin1String("array");
    const QString floatEnv = m_chkStarFloat->isChecked() ? QStringLiteral("table*") : QStringLiteral("table");

    QString placement;
    if (m_chkPlaceH->isChecked()) placement += QLatin1Char('h');
    if (m_chkPlaceT->isChecked()) placement += QLatin1Char('t');
    if (m_chkPlaceB->isChecked()) placement += QLatin1Char('b');
    if (m_chkPlaceP->isChecked()) placement += QLatin1Char('p');

    const QString capText = m_captionEdit->text().trimmed();
    const QString lblText = m_labelEdit->text().trimmed();
    const bool capAbove = (m_captionPosCombo->currentData().toString() == QLatin1String("above"));

    if (wrapFloat) {
        out += placement.isEmpty()
        ? QStringLiteral("\\begin{%1}\n").arg(floatEnv)
        : QStringLiteral("\\begin{%1}[%2]\n").arg(floatEnv, placement);
        if (m_chkCentering->isChecked()) {
            out += QStringLiteral("    \\centering\n");
        }

        if (m_fontSizeCombo->currentIndex() > 0) {
            out += QStringLiteral("    %1\n").arg(m_fontSizeCombo->currentText());
        }

        const QString stretch = m_arrayStretchEdit->text().trimmed();
        if (!stretch.isEmpty() && stretch != QLatin1String("1.0") && stretch != QLatin1String("1")) {
            out += QStringLiteral("    \\renewcommand{\\arraystretch}{%1}\n").arg(stretch);
        }

        if (capAbove && !capText.isEmpty()) {
            out += QStringLiteral("    \\caption{%1}\n").arg(capText);
            if (!lblText.isEmpty() && lblText != QLatin1String("tab:")) {
                out += QStringLiteral("    \\label{%1}\n").arg(lblText);
            }
        }
    }

    const QString indent = wrapFloat ? QStringLiteral("    ") : QString();
    if (m_chkResizeToTextWidth->isChecked() && env != QLatin1String("longtable")) {
        out += indent + QStringLiteral("\\resizebox{\\textwidth}{!}{%\n");
    }

    const QString colFmt = buildColumnFormatString();
    if (env == QLatin1String("tabularx")) {
        out += indent + QStringLiteral("\\begin{tabularx}{%1}{%2}\n")
        .arg(m_tabularxWidthEdit->text().trimmed(), colFmt);
    } else {
        out += indent + QStringLiteral("\\begin{%1}{%2}\n").arg(env, colFmt);
    }

    if (env == QLatin1String("longtable") && !capText.isEmpty()) {
        out += indent + QStringLiteral("    \\caption{%1}").arg(capText);
        if (!lblText.isEmpty() && lblText != QLatin1String("tab:")) {
            out += QStringLiteral(" \\label{%1}").arg(lblText);
        }

        out += QStringLiteral(" \\\\\n");
    }

    if (useBooktabs) out += indent + QStringLiteral("    \\toprule\n");
    else if (useHline) out += indent + QStringLiteral("    \\hline\n");

    for (int r = 0; r < rows; ++r) {
        QStringList rowCells;
        int c = 0;
        while (c < cols) {
            const int span = m_grid->columnSpan(r, c);
            QTableWidgetItem *it = m_grid->item(r, c);
            QString text = it ? escapeOrKeepCellText(it->text().trimmed()) : QString();
            if (r == 0 && m_chkBoldHeader->isChecked() && !text.isEmpty() && !text.startsWith(QLatin1String("\\textbf{"))) {
                text = QStringLiteral("\\textbf{%1}").arg(text);
            }

            if (span > 1) {
                rowCells.append(QStringLiteral("\\multicolumn{%1}{c}{%2}").arg(span).arg(text));
                c += span;
            } else {
                rowCells.append(text);
                ++c;
            }
        }
        out += indent + QStringLiteral("    ") + rowCells.join(QStringLiteral(" & ")) + QStringLiteral(" \\\\\n");

        if (r < m_rowRulesAfter.size() && m_rowRulesAfter.at(r)) {
            if (useBooktabs) out += indent + QStringLiteral("    \\midrule\n");
            else if (useHline) out += indent + QStringLiteral("    \\hline\n");
        }
    }

    if (useBooktabs) out += indent + QStringLiteral("    \\bottomrule\n");
    else if (useHline && (rows == 0 || !m_rowRulesAfter.value(rows - 1, false))) {
        out += indent + QStringLiteral("    \\hline\n");
    }

    out += indent + QStringLiteral("\\end{%1}\n").arg(env);
    if (m_chkResizeToTextWidth->isChecked() && env != QLatin1String("longtable")) {
        out += indent + QStringLiteral("}\n");
    }

    if (wrapFloat) {
        if (!capAbove && !capText.isEmpty()) {
            out += QStringLiteral("    \\caption{%1}\n").arg(capText);
            if (!lblText.isEmpty() && lblText != QLatin1String("tab:")) {
                out += QStringLiteral("    \\label{%1}\n").arg(lblText);
            }
        }

        out += QStringLiteral("\\end{%1}").arg(floatEnv);
    }

    m_cachedLatex = out.trimmed();
    m_cachedPackages = pkgs.values();
    m_cachedPackages.sort();

    m_codePreview->setReadOnly(false);
    m_codePreview->setText(m_cachedLatex);
    m_codePreview->setReadOnly(true);

    m_pkgHintLabel->setText(m_cachedPackages.isEmpty()
        ? tr("No extra packages required")
        : tr("Requires: %1").arg(m_cachedPackages.join(QStringLiteral(", "))));
    m_instantCanvas->update();
}

void LtxTableWizardDialog::drawInstantTablePreview(QPainter &painter, const QRect &bounds) const
{
    const int rows = m_grid->rowCount();
    const int cols = m_grid->columnCount();
    if (rows <= 0 || cols <= 0 || bounds.width() < 40) return;

    const QString ruleStyle = m_ruleStyleCombo->currentData().toString();
    const bool useBooktabs = (ruleStyle == QLatin1String("booktabs"));
    const bool useHline = (ruleStyle == QLatin1String("hline"));
    const QString capText = m_captionEdit->text().trimmed();
    const bool capAbove = (m_captionPosCombo->currentData().toString() == QLatin1String("above"));

    int topY = bounds.top();
    painter.setPen(Qt::black);

    if (m_chkWrapFloat->isChecked() && !capText.isEmpty() && capAbove) {
        const QRect capRect(bounds.left(), topY, bounds.width(), 22);
        painter.drawText(capRect, Qt::AlignCenter, tr("Table 1: %1").arg(capText));
        topY += 28;
    }

    const int availH = qMax(40, bounds.bottom() - topY - ((!capAbove && !capText.isEmpty()) ? 28 : 0));
    const int rowH = qBound(22, availH / rows, 34);
    const int colW = bounds.width() / cols;
    const int tableW = colW * cols;
    const int leftX = bounds.left() + (bounds.width() - tableW) / 2;

    if (useBooktabs || useHline) {
        painter.setPen(QPen(Qt::black, useBooktabs ? 2.0 : 1.0));
        painter.drawLine(leftX, topY, leftX + tableW, topY);
    }

    for (int r = 0; r < rows; ++r) {
        const int y = topY + r * rowH;
        int c = 0;
        while (c < cols) {
            const int span = m_grid->columnSpan(r, c);
            const QRect cellRect(leftX + c * colW, y, colW * span, rowH);
            QTableWidgetItem *it = m_grid->item(r, c);
            const QString txt = it ? it->text() : QString();

            QFont f = painter.font();
            f.setBold(r == 0 && m_chkBoldHeader->isChecked());
            painter.setFont(f);

            int alignFlag = Qt::AlignVCenter;
            const QString al = (c < m_colSpecs.size()) ? m_colSpecs.at(c).align : QStringLiteral("l");
            if (span > 1 || al == QLatin1String("c")) alignFlag |= Qt::AlignHCenter;
            else if (al == QLatin1String("r") || al == QLatin1String("S")) alignFlag |= Qt::AlignRight;
            else alignFlag |= Qt::AlignLeft;

            painter.setPen(Qt::black);
            painter.drawText(cellRect.adjusted(6, 0, -6, 0), alignFlag, txt);

            if (c < m_colSpecs.size()) {
                painter.setPen(QPen(Qt::black, 1.0));
                if (m_colSpecs.at(c).leftBorder) {
                    painter.drawLine(cellRect.topLeft(), cellRect.bottomLeft());
                }

                if (m_colSpecs.at(c).rightBorder) {
                    painter.drawLine(cellRect.topRight(), cellRect.bottomRight());
                }
            }

            c += span;
        }

        if (r < m_rowRulesAfter.size() && m_rowRulesAfter.at(r)) {
            painter.setPen(QPen(Qt::black, 1.0));
            painter.drawLine(leftX, y + rowH, leftX + tableW, y + rowH);
        }
    }

    if (useBooktabs || useHline) {
        const int botY = topY + rows * rowH;
        painter.setPen(QPen(Qt::black, useBooktabs ? 2.0 : 1.0));
        painter.drawLine(leftX, botY, leftX + tableW, botY);
    }

    if (m_chkWrapFloat->isChecked() && !capText.isEmpty() && !capAbove) {
        painter.setFont(QFont());
        painter.setPen(Qt::black);
        const QRect capRect(bounds.left(), topY + rows * rowH + 8, bounds.width(), 22);
        painter.drawText(capRect, Qt::AlignCenter, tr("Table 1: %1").arg(capText));
    }
}

void LtxTableWizardDialog::compileRealPdfPreview()
{
    const QString latexmk = LtxCompiler::findLatexmkExecutable();
    if (latexmk.isEmpty()) {
        m_pdfPreviewLabel->setText(tr("latexmk executable not found in bundled texmf/ or system PATH."));
        m_previewTabs->setCurrentIndex(1);
        return;
    }

    if (!m_tempDir) {
        m_tempDir = new QTemporaryDir();
    }

    if (!m_tempDir->isValid()) {
        return;
    }

    QString doc = QStringLiteral("\\documentclass[11pt]{article}\n"
        "\\usepackage[margin=1cm]{geometry}\n"
        "\\pagestyle{empty}\n");
    for (const QString &pkg : std::as_const(m_cachedPackages)) {
        doc += QStringLiteral("\\usepackage{%1}\n").arg(pkg);
    }

    doc += QStringLiteral("\\begin{document}\n") + m_cachedLatex + QStringLiteral("\n\\end{document}\n");

    const QString texPath = m_tempDir->filePath(QStringLiteral("preview.tex"));
    QFile f(texPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        f.write(doc.toUtf8());
        f.close();
    }

    m_btnCompilePdf->setEnabled(false);
    m_pdfPreviewLabel->setText(tr("Compiling with pdflatex..."));
    m_previewTabs->setCurrentIndex(1);

    if (!m_previewProc) {
        m_previewProc = new QProcess(this);
        m_previewProc->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_previewProc, &QProcess::finished, this, [this](int exitCode) {
            m_btnCompilePdf->setEnabled(true);
            const QString pdfPath = m_tempDir->filePath(QStringLiteral("preview.pdf"));
            if (exitCode == 0 && QFileInfo::exists(pdfPath)) {
                QPdfDocument pdf;
                if (pdf.load(pdfPath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
                    const QSizeF ptSz = pdf.pagePointSize(0);
                    const qreal scale = 1.6 * devicePixelRatio();
                    const QImage img = pdf.render(0, QSize(qRound(ptSz.width() * scale), qRound(ptSz.height() * scale)));
                    QPixmap pm = QPixmap::fromImage(img);
                    pm.setDevicePixelRatio(devicePixelRatio());
                    m_pdfPreviewLabel->setPixmap(pm);
                    return;
                }
            }

            m_pdfPreviewLabel->setText(tr("Preview compile failed:\n%1")
                                           .arg(QString::fromUtf8(m_previewProc->readAllStandardOutput()).right(600)));
        });
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString bundledBin = LtxCompiler::bundledTexBinDir();
    if (!bundledBin.isEmpty()) {
        env.insert(QStringLiteral("PATH"), bundledBin + QString(QDir::listSeparator()) + env.value(QStringLiteral("PATH")));
    }

    const QString userTexmf = LtxPackageManager::activeUserTexmfHome();
    if (!userTexmf.isEmpty()) {
        env.insert(QStringLiteral("TEXMFHOME"), userTexmf);
    }

    m_previewProc->setWorkingDirectory(m_tempDir->path());
    m_previewProc->setProcessEnvironment(env);
    m_previewProc->start(latexmk, {QStringLiteral("-pdf"), QStringLiteral("-interaction=nonstopmode"),
        QStringLiteral("preview.tex")});
}

void LtxTableWizardDialog::onCopyCode()
{
    QApplication::clipboard()->setText(m_cachedLatex);
}

/*!
    Returns the generated LaTeX table snippet.
*/
QString LtxTableWizardDialog::generatedLatex() const
{
    return m_cachedLatex;
}

/*!
    Returns the sorted list of LaTeX packages required by the generated table.
*/
QStringList LtxTableWizardDialog::requiredPackages() const
{
    return m_cachedPackages;
}

/*!
    Returns \c true if the user requested missing required packages to be added
    to the document preamble; otherwise returns \c false.
*/
bool LtxTableWizardDialog::shouldAddPackagesToPreamble() const
{
    return m_chkAddPackages->isChecked();
}

LTX_END_NAMESPACE
