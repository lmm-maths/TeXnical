#include <cmath>
#include <limits>

#include <QtMath>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPdfDocument>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include <Qsci/qsciscintilla.h>

#include <compile/LtxCompiler>
#include <compile/LtxPackageManager>
#include <dialogs/LtxTikzWizardDialog>
#include <editor/lexers/LtxLatexLexer>
#include <editor/LtxColorScheme>
#include <editor/LtxLexerFactory>

LTX_NAMESPACE

namespace
{

QColor colorFromTikzName(const QString &name)
{
    const QString lower = name.trimmed().toLower();
    if (lower == QLatin1String("red")) return QColor(0xD3, 0x2F, 0x2F);
    if (lower == QLatin1String("blue")) return QColor(0x19, 0x76, 0xD2);
    if (lower == QLatin1String("teal")) return QColor(0x00, 0x79, 0x6B);
    if (lower == QLatin1String("green")) return QColor(0x2E, 0x7D, 0x32);
    if (lower == QLatin1String("orange")) return QColor(0xEF, 0x6C, 0x00);
    if (lower == QLatin1String("purple")) return QColor(0x7B, 0x1F, 0xA2);
    if (lower == QLatin1String("gray")) return QColor(0x75, 0x75, 0x75);
    if (lower == QLatin1String("blue!15")) return QColor(0xDB, 0xEA, 0xFE);
    if (lower == QLatin1String("green!15")) return QColor(0xDC, 0xFC, 0xE7);
    if (lower == QLatin1String("orange!15")) return QColor(0xFF, 0xED, 0xD5);
    if (lower == QLatin1String("purple!15")) return QColor(0xF3, 0xE8, 0xFF);
    if (lower == QLatin1String("white") || lower == QLatin1String("none")) return Qt::white;
    QColor c(lower);
    return c.isValid() ? c : QColor(0x1E, 0x29, 0x3B);
}

// recursive-descent
class MathExprEval
{
public:
    static double eval(const QString &expr, double xVal, bool *ok = nullptr)
    {
        MathExprEval p(expr, xVal);
        const double res = p.parseExpr();
        p.skipWs();
        if (ok) {
            *ok = !p.m_err && (p.m_pos == p.m_s.size()) && std::isfinite(res);
        }

        return res;
    }

private:
    MathExprEval(const QString &s, double x) : m_s(s), m_x(x) {}

    void skipWs()
    {
        while (m_pos < m_s.size() && m_s.at(m_pos).isSpace()) ++m_pos;
    }

    double parseExpr()
    {
        double v = parseTerm();

        while (!m_err) {
            skipWs();
            if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char('+')) {
                ++m_pos;
                v += parseTerm();
            } else if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char('-')) {
                ++m_pos;
                v -= parseTerm();
            } else {
                break;
            }
        }

        return v;
    }

    double parseTerm()
    {
        double v = parsePower();

        while (!m_err) {
            skipWs();
            if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char('*')) {
                ++m_pos;
                v *= parsePower();
            } else if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char('/')) {
                ++m_pos;
                const double d = parsePower();
                v = (qFuzzyIsNull(d)) ? std::numeric_limits<double>::quiet_NaN() : (v / d);
            } else {
                break;
            }
        }

        return v;
    }

    double parsePower()
    {
        double base = parseUnary();
        skipWs();
        if (!m_err && m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char('^')) {
            ++m_pos;
            const double exp = parsePower();
            return std::pow(base, exp);
        }

        return base;
    }

    double parseUnary()
    {
        skipWs();
        if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char('-')) {
            ++m_pos;
            return -parseUnary();
        }

        if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char('+')) {
            ++m_pos;
            return parseUnary();
        }

        return parsePrimary();
    }

    double parsePrimary()
    {
        skipWs();
        if (m_pos >= m_s.size()) {
            m_err = true;
            return 0.0;
        }

        if (m_s.at(m_pos) == QLatin1Char('(')) {
            ++m_pos;
            const double v = parseExpr();
            skipWs();
            if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char(')')) ++m_pos;
            else m_err = true;
            return v;
        }

        if (m_s.at(m_pos).isDigit() || m_s.at(m_pos) == QLatin1Char('.')) {
            const int start = m_pos;
            while (m_pos < m_s.size() && (m_s.at(m_pos).isDigit() || m_s.at(m_pos) == QLatin1Char('.'))) {
                ++m_pos;
            }
            bool ok = false;
            const double v = QStringView{m_s}.sliced(start, m_pos - start).toDouble(&ok);
            if (!ok) m_err = true;
            return v;
        }

        if (m_s.at(m_pos).isLetter()) {
            const int start = m_pos;
            while (m_pos < m_s.size() && m_s.at(m_pos).isLetterOrNumber()) ++m_pos;
            const QString id = m_s.mid(start, m_pos - start).toLower();
            skipWs();
            if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char('(')) {
                ++m_pos;
                const double arg = parseExpr();
                skipWs();
                if (m_pos < m_s.size() && m_s.at(m_pos) == QLatin1Char(')')) ++m_pos;
                else m_err = true;

                if (id == QLatin1String("sin")) return std::sin(qDegreesToRadians(arg));
                if (id == QLatin1String("cos")) return std::cos(qDegreesToRadians(arg));
                if (id == QLatin1String("tan")) return std::tan(qDegreesToRadians(arg));
                if (id == QLatin1String("deg")) return qRadiansToDegrees(arg);
                if (id == QLatin1String("rad")) return qDegreesToRadians(arg);
                if (id == QLatin1String("exp")) return std::exp(arg);
                if (id == QLatin1String("ln")) return (arg > 0.0) ? std::log(arg) : std::numeric_limits<double>::quiet_NaN();
                if (id == QLatin1String("log10") || id == QLatin1String("log"))
                    return (arg > 0.0) ? std::log10(arg) : std::numeric_limits<double>::quiet_NaN();
                if (id == QLatin1String("sqrt")) return (arg >= 0.0) ? std::sqrt(arg) : std::numeric_limits<double>::quiet_NaN();
                if (id == QLatin1String("abs")) return std::abs(arg);
                m_err = true;
                return 0.0;
            }

            if (id == QLatin1String("x")) return m_x;
            if (id == QLatin1String("pi")) return M_PI;
            if (id == QLatin1String("e")) return M_E;
            m_err = true;
            return 0.0;
        }

        m_err = true;
        return 0.0;
    }

    QString m_s;
    double m_x = 0.0;
    int m_pos = 0;
    bool m_err = false;
};

}

class TikzInteractiveCanvas : public QWidget
{
public:
    explicit TikzInteractiveCanvas(LtxTikzWizardDialog *owner, QWidget *parent = nullptr)
        : QWidget(parent),
          m_owner(owner)
    {
        setMinimumSize(300, 230);
        setMouseTracking(true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillRect(rect(), Qt::white);
        if (m_owner) {
            m_owner->drawInstantPreview(painter, rect().adjusted(14, 14, -14, -14));
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_owner && event->button() == Qt::LeftButton) {
            m_owner->handleCanvasPress(event->pos(), rect().adjusted(14, 14, -14, -14), event->modifiers());
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_owner) {
            m_owner->handleCanvasMove(event->pos(), rect().adjusted(14, 14, -14, -14));
        }
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (m_owner) {
            m_owner->handleCanvasRelease();
        }
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (m_owner && event->button() == Qt::LeftButton) {
            m_owner->handleCanvasDoubleClick(event->pos(), rect().adjusted(14, 14, -14, -14));
        }
    }

private:
    LtxTikzWizardDialog *m_owner = nullptr;
};

/*!
    \class LtxTikzWizardDialog
    \inmodule TeXnical
    \brief The LtxTikzWizardDialog class provides an interactive wizard for
    generating TikZ diagrams, PGFPlots 2D plots, and LaTeX matrices.

    The dialog operates in three modes:
    \list
        \li TikZ diagram mode with draggable nodes, Shift+Click edge creation,
            and double-click node creation on the interactive canvas.
        \li PGFPlots mode supporting mathematical expressions and explicit
            coordinate series with instant recursive-descent curve plotting.
        \li Matrix and piecewise cases mode supporting \c amsmath and
            \c mathtools environments with quick-insert symbol buttons.
    \endlist

    \sa LtxFigureWizardDialog, LtxTableWizardDialog
*/

/*!
    Constructs a TikZ, plot, and math wizard dialog with the given \a parent,
    initialized with the flowchart diagram template.
*/
LtxTikzWizardDialog::LtxTikzWizardDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Interactive TikZ, Plot & Math Wizard"));
    resize(1160, 750);

    setupUi();
    setupShortcuts();

    onLoadTikzTemplate(0);
    rebuildPreview();
}

/*!
    Destroys the dialog, terminating any running preview compilation process and
    deleting the temporary build directory.
*/
LtxTikzWizardDialog::~LtxTikzWizardDialog()
{
    if (m_previewProc && m_previewProc->state() != QProcess::NotRunning) {
        m_previewProc->kill();
        m_previewProc->waitForFinished(500);
    }

    delete m_tempDir;
}

void LtxTikzWizardDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    auto *topModeRow = new QHBoxLayout();
    topModeRow->addWidget(new QLabel(tr("Wizard Mode:"), this));
    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItem(tr("TikZ Interactive Diagram (Ctrl+1)"), 0);
    m_modeCombo->addItem(tr("PGFPlots 2D Function / Data Plot (Ctrl+2)"), 1);
    m_modeCombo->addItem(tr("Math Matrix / Piecewise Cases (Ctrl+3)"), 2);
    topModeRow->addWidget(m_modeCombo);
    topModeRow->addStretch();

    auto *mainSplit = new QSplitter(Qt::Horizontal, this);
    mainSplit->setChildrenCollapsible(false);

    m_modeStack = new QStackedWidget(mainSplit);
    m_modeStack->addWidget(buildDiagramModePage());
    m_modeStack->addWidget(buildPlotModePage());
    m_modeStack->addWidget(buildMatrixModePage());

    // Right -> Live Visual Preview + Uneditable LaTeX Code Preview
    auto *rightSplit = new QSplitter(Qt::Vertical, mainSplit);
    rightSplit->setChildrenCollapsible(false);

    m_previewTabs = new QTabWidget(rightSplit);
    m_instantCanvas = new TikzInteractiveCanvas(this, m_previewTabs);

    auto *pdfPage = new QWidget(m_previewTabs);
    auto *pdfLayout = new QVBoxLayout(pdfPage);
    pdfLayout->setContentsMargins(4, 4, 4, 4);
    auto *pdfBar = new QHBoxLayout();
    m_btnCompilePdf = new QPushButton(tr("Compile LaTeX Preview (F5)"), pdfPage);
    pdfBar->addWidget(m_btnCompilePdf);
    pdfBar->addStretch();
    auto *pdfScroll = new QScrollArea(pdfPage);
    pdfScroll->setWidgetResizable(true);
    m_pdfPreviewLabel = new QLabel(tr("Click 'Compile LaTeX Preview' to render with pdflatex."), pdfScroll);
    m_pdfPreviewLabel->setAlignment(Qt::AlignCenter);
    pdfScroll->setWidget(m_pdfPreviewLabel);
    pdfLayout->addLayout(pdfBar);
    pdfLayout->addWidget(pdfScroll, 1);

    m_previewTabs->addTab(m_instantCanvas, tr("Instant Interactive Preview"));
    m_previewTabs->addTab(pdfPage, tr("LaTeX PDF Output"));

    auto *codeBox = new QWidget(rightSplit);
    auto *codeLayout = new QVBoxLayout(codeBox);
    codeLayout->setContentsMargins(0, 0, 0, 0);
    codeLayout->setSpacing(4);
    auto *codeHeader = new QHBoxLayout();
    codeHeader->addWidget(new QLabel(tr("Generated LaTeX Code (Read-Only)"), codeBox));
    auto *btnCopy = new QPushButton(tr("Copy Code"), codeBox);
    btnCopy->setFlat(true);
    codeHeader->addStretch();
    codeHeader->addWidget(btnCopy);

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

    mainSplit->addWidget(m_modeStack);
    mainSplit->addWidget(rightSplit);
    mainSplit->setStretchFactor(0, 1);
    mainSplit->setStretchFactor(1, 1);

    auto *bottomRow = new QHBoxLayout();
    m_pkgHintLabel = new QLabel(this);
    m_chkAddPackages = new QCheckBox(tr("Ensure required \\usepackage in preamble"), this);
    m_chkAddPackages->setChecked(true);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto *btnInsert = buttons->addButton(tr("Insert Code (Ctrl+Enter)"), QDialogButtonBox::AcceptRole);
    btnInsert->setDefault(true);

    bottomRow->addWidget(m_pkgHintLabel, 1);
    bottomRow->addWidget(m_chkAddPackages);
    bottomRow->addWidget(buttons);

    root->addLayout(topModeRow);
    root->addWidget(mainSplit, 1);
    root->addLayout(bottomRow);

    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, &LtxTikzWizardDialog::onModeChanged);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(btnCopy, &QPushButton::clicked, this, &LtxTikzWizardDialog::onCopyCode);
    connect(m_btnCompilePdf, &QPushButton::clicked, this, &LtxTikzWizardDialog::compileRealPdfPreview);
}

QWidget *LtxTikzWizardDialog::buildDiagramModePage()
{
    auto *page = new QWidget();
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    auto *optBox = new QGroupBox(tr("Diagram Settings & Templates"), page);
    auto *optForm = new QFormLayout(optBox);

    auto *topRow = new QHBoxLayout();
    m_tikzTemplateCombo = new QComboBox(optBox);
    m_tikzTemplateCombo->addItems({tr("Flowchart"), tr("State Machine"), tr("Neural Layer"), tr("Blank Canvas")});
    m_tikzScaleSpin = new QDoubleSpinBox(optBox);
    m_tikzScaleSpin->setRange(0.3, 3.0);
    m_tikzScaleSpin->setSingleStep(0.1);
    m_tikzScaleSpin->setValue(1.0);
    m_tikzArrowCombo = new QComboBox(optBox);
    m_tikzArrowCombo->addItems({QStringLiteral("stealth"), QStringLiteral("latex"), QStringLiteral("to")});
    topRow->addWidget(m_tikzTemplateCombo, 1);
    topRow->addWidget(new QLabel(tr("Scale:")));
    topRow->addWidget(m_tikzScaleSpin);
    topRow->addWidget(new QLabel(tr("Arrows:")));
    topRow->addWidget(m_tikzArrowCombo);

    auto *figRow = new QHBoxLayout();
    m_tikzWrapFigure = new QCheckBox(tr("Wrap in figure"), optBox);
    m_tikzCaptionEdit = new QLineEdit(optBox);
    m_tikzCaptionEdit->setPlaceholderText(tr("Caption..."));
    m_tikzLabelEdit = new QLineEdit(QStringLiteral("fig:tikz"), optBox);
    m_tikzLabelEdit->setMaximumWidth(120);
    figRow->addWidget(m_tikzWrapFigure);
    figRow->addWidget(m_tikzCaptionEdit, 1);
    figRow->addWidget(m_tikzLabelEdit);

    auto *hint = new QLabel(
        tr("Canvas Tip: Drag nodes to reposition, double-click empty space to add a node, Shift+Click two nodes to connect."),
        optBox);
    hint->setWordWrap(true);
    hint->setEnabled(false);

    optForm->addRow(tr("Template:"), topRow);
    optForm->addRow(tr("Float:"), figRow);
    optForm->addRow(hint);

    // Nodes table
    auto *nodeBar = new QHBoxLayout();
    nodeBar->addWidget(new QLabel(tr("Nodes (Ctrl+Shift+N):"), page));
    auto *btnAddNode = new QPushButton(tr("+ Node"), page);
    auto *btnRemNode = new QPushButton(tr("- Node"), page);
    nodeBar->addStretch();
    nodeBar->addWidget(btnAddNode);
    nodeBar->addWidget(btnRemNode);

    m_nodesTable = new QTableWidget(0, 7, page);
    m_nodesTable->setHorizontalHeaderLabels({tr("ID"), tr("X"), tr("Y"), tr("Label"), tr("Shape"), tr("Fill"), tr("Draw")});
    m_nodesTable->verticalHeader()->hide();
    m_nodesTable->setColumnWidth(0, 52);
    m_nodesTable->setColumnWidth(1, 52);
    m_nodesTable->setColumnWidth(2, 52);
    m_nodesTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_nodesTable->setColumnWidth(4, 80);
    m_nodesTable->setColumnWidth(5, 72);
    m_nodesTable->setColumnWidth(6, 65);

    // Edges table
    auto *edgeBar = new QHBoxLayout();
    edgeBar->addWidget(new QLabel(tr("Edges (Ctrl+Shift+E):"), page));
    auto *btnAddEdge = new QPushButton(tr("+ Edge"), page);
    auto *btnRemEdge = new QPushButton(tr("- Edge"), page);
    edgeBar->addStretch();
    edgeBar->addWidget(btnAddEdge);
    edgeBar->addWidget(btnRemEdge);

    m_edgesTable = new QTableWidget(0, 7, page);
    m_edgesTable->setHorizontalHeaderLabels({tr("From"), tr("To"), tr("Label"), tr("Arrow"), tr("Bend°"), tr("Style"), tr("Color")});
    m_edgesTable->verticalHeader()->hide();
    m_edgesTable->setColumnWidth(0, 56);
    m_edgesTable->setColumnWidth(1, 56);
    m_edgesTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_edgesTable->setColumnWidth(3, 55);
    m_edgesTable->setColumnWidth(4, 52);
    m_edgesTable->setColumnWidth(5, 68);
    m_edgesTable->setColumnWidth(6, 65);

    layout->addWidget(optBox);
    layout->addLayout(nodeBar);
    layout->addWidget(m_nodesTable, 1);
    layout->addLayout(edgeBar);
    layout->addWidget(m_edgesTable, 1);

    connect(m_tikzTemplateCombo, &QComboBox::currentIndexChanged, this, &LtxTikzWizardDialog::onLoadTikzTemplate);
    connect(m_tikzScaleSpin, &QDoubleSpinBox::valueChanged, this, &LtxTikzWizardDialog::rebuildPreview);
    connect(m_tikzArrowCombo, &QComboBox::currentIndexChanged, this, &LtxTikzWizardDialog::rebuildPreview);
    connect(m_tikzWrapFigure, &QCheckBox::toggled, this, &LtxTikzWizardDialog::rebuildPreview);
    connect(m_tikzCaptionEdit, &QLineEdit::textChanged, this, &LtxTikzWizardDialog::rebuildPreview);
    connect(m_tikzLabelEdit, &QLineEdit::textChanged, this, &LtxTikzWizardDialog::rebuildPreview);
    connect(m_nodesTable, &QTableWidget::cellChanged, this, &LtxTikzWizardDialog::rebuildPreview);
    connect(m_edgesTable, &QTableWidget::cellChanged, this, &LtxTikzWizardDialog::rebuildPreview);
    connect(btnAddNode, &QPushButton::clicked, this, &LtxTikzWizardDialog::onAddTikzNode);
    connect(btnRemNode, &QPushButton::clicked, this, &LtxTikzWizardDialog::onRemoveTikzNode);
    connect(btnAddEdge, &QPushButton::clicked, this, &LtxTikzWizardDialog::onAddTikzEdge);
    connect(btnRemEdge, &QPushButton::clicked, this, &LtxTikzWizardDialog::onRemoveTikzEdge);

    return page;
}

QWidget *LtxTikzWizardDialog::buildPlotModePage()
{
    auto *page = new QWidget();
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    auto *axisBox = new QGroupBox(tr("PGFPlots Axis Configuration"), page);
    auto *form = new QFormLayout(axisBox);

    m_plotTitleEdit = new QLineEdit(tr("Function Plot"), axisBox);
    auto *lblRow = new QHBoxLayout();
    m_plotXLabelEdit = new QLineEdit(QStringLiteral("$x$"), axisBox);
    m_plotYLabelEdit = new QLineEdit(QStringLiteral("$y$"), axisBox);
    lblRow->addWidget(new QLabel(tr("X:"))); lblRow->addWidget(m_plotXLabelEdit);
    lblRow->addWidget(new QLabel(tr("Y:"))); lblRow->addWidget(m_plotYLabelEdit);

    auto *rangeRow = new QHBoxLayout();
    m_plotXMinSpin = new QDoubleSpinBox(axisBox); m_plotXMinSpin->setRange(-1000, 1000); m_plotXMinSpin->setValue(-5.0);
    m_plotXMaxSpin = new QDoubleSpinBox(axisBox); m_plotXMaxSpin->setRange(-1000, 1000); m_plotXMaxSpin->setValue(5.0);
    m_plotYMinSpin = new QDoubleSpinBox(axisBox); m_plotYMinSpin->setRange(-1000, 1000); m_plotYMinSpin->setValue(-2.0);
    m_plotYMaxSpin = new QDoubleSpinBox(axisBox); m_plotYMaxSpin->setRange(-1000, 1000); m_plotYMaxSpin->setValue(2.0);
    m_chkPlotAutoY = new QCheckBox(tr("Auto Y"), axisBox);
    m_chkPlotAutoY->setChecked(true);
    m_plotYMinSpin->setEnabled(false);
    m_plotYMaxSpin->setEnabled(false);
    rangeRow->addWidget(new QLabel(tr("X:"))); rangeRow->addWidget(m_plotXMinSpin); rangeRow->addWidget(m_plotXMaxSpin);
    rangeRow->addWidget(m_chkPlotAutoY);
    rangeRow->addWidget(m_plotYMinSpin); rangeRow->addWidget(m_plotYMaxSpin);

    auto *styleRow = new QHBoxLayout();
    m_plotGridCombo = new QComboBox(axisBox);
    m_plotGridCombo->addItems({QStringLiteral("major"), QStringLiteral("both"), QStringLiteral("none")});
    m_plotLegendPosCombo = new QComboBox(axisBox);
    m_plotLegendPosCombo->addItems({QStringLiteral("north east"), QStringLiteral("north west"),
                                    QStringLiteral("south east"), QStringLiteral("outer north east")});
    m_plotAxisLinesCombo = new QComboBox(axisBox);
    m_plotAxisLinesCombo->addItems({QStringLiteral("box"), QStringLiteral("middle"), QStringLiteral("left")});
    m_plotWidthEdit = new QLineEdit(QStringLiteral("0.85\\textwidth"), axisBox);
    m_plotHeightEdit = new QLineEdit(QStringLiteral("6cm"), axisBox);
    styleRow->addWidget(new QLabel(tr("Grid:"))); styleRow->addWidget(m_plotGridCombo);
    styleRow->addWidget(new QLabel(tr("Legend:"))); styleRow->addWidget(m_plotLegendPosCombo);
    styleRow->addWidget(new QLabel(tr("Axes:"))); styleRow->addWidget(m_plotAxisLinesCombo);

    auto *dimRow = new QHBoxLayout();
    dimRow->addWidget(new QLabel(tr("Width:"))); dimRow->addWidget(m_plotWidthEdit);
    dimRow->addWidget(new QLabel(tr("Height:"))); dimRow->addWidget(m_plotHeightEdit);

    form->addRow(tr("Title:"), m_plotTitleEdit);
    form->addRow(tr("Labels:"), lblRow);
    form->addRow(tr("Bounds:"), rangeRow);
    form->addRow(tr("Style:"), styleRow);
    form->addRow(tr("Size:"), dimRow);

    auto *seriesBar = new QHBoxLayout();
    seriesBar->addWidget(new QLabel(tr("Plot Series (expressions use PGFPlots syntax, e.g. sin(deg(x)), x^2):"), page));
    auto *btnAddS = new QPushButton(tr("+ Series"), page);
    auto *btnRemS = new QPushButton(tr("- Series"), page);
    seriesBar->addStretch();
    seriesBar->addWidget(btnAddS);
    seriesBar->addWidget(btnRemS);

    m_seriesTable = new QTableWidget(2, 6, page);
    m_seriesTable->setHorizontalHeaderLabels({tr("Type"), tr("Expression or (x,y) coords"), tr("Color"), tr("Mark"), tr("Samples"), tr("Legend")});
    m_seriesTable->verticalHeader()->hide();
    m_seriesTable->setColumnWidth(0, 75);
    m_seriesTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_seriesTable->setColumnWidth(2, 65);
    m_seriesTable->setColumnWidth(3, 60);
    m_seriesTable->setColumnWidth(4, 62);
    m_seriesTable->setColumnWidth(5, 95);

    auto setSeriesRow = [&](int r, const QString &type, const QString &expr, const QString &color,
                            const QString &mark, const QString &samples, const QString &leg) {
        m_seriesTable->setItem(r, 0, new QTableWidgetItem(type));
        m_seriesTable->setItem(r, 1, new QTableWidgetItem(expr));
        m_seriesTable->setItem(r, 2, new QTableWidgetItem(color));
        m_seriesTable->setItem(r, 3, new QTableWidgetItem(mark));
        m_seriesTable->setItem(r, 4, new QTableWidgetItem(samples));
        m_seriesTable->setItem(r, 5, new QTableWidgetItem(leg));
    };

    setSeriesRow(0, QStringLiteral("func"), QStringLiteral("sin(deg(x))"), QStringLiteral("blue"), QStringLiteral("none"), QStringLiteral("100"), QStringLiteral("$\\sin(x)$"));
    setSeriesRow(1, QStringLiteral("func"), QStringLiteral("0.2*x^2 - 1"), QStringLiteral("red"), QStringLiteral("none"), QStringLiteral("100"), QStringLiteral("$0.2x^2 - 1$"));

    layout->addWidget(axisBox);
    layout->addLayout(seriesBar);
    layout->addWidget(m_seriesTable, 1);

    connect(m_chkPlotAutoY, &QCheckBox::toggled, this, [this](bool autoY) {
        m_plotYMinSpin->setEnabled(!autoY);
        m_plotYMaxSpin->setEnabled(!autoY);
        rebuildPreview();
    });

    auto hook = [this]() { rebuildPreview(); };
    connect(m_plotTitleEdit, &QLineEdit::textChanged, this, hook);
    connect(m_plotXLabelEdit, &QLineEdit::textChanged, this, hook);
    connect(m_plotYLabelEdit, &QLineEdit::textChanged, this, hook);
    connect(m_plotXMinSpin, &QDoubleSpinBox::valueChanged, this, hook);
    connect(m_plotXMaxSpin, &QDoubleSpinBox::valueChanged, this, hook);
    connect(m_plotYMinSpin, &QDoubleSpinBox::valueChanged, this, hook);
    connect(m_plotYMaxSpin, &QDoubleSpinBox::valueChanged, this, hook);
    connect(m_plotGridCombo, &QComboBox::currentIndexChanged, this, hook);
    connect(m_plotLegendPosCombo, &QComboBox::currentIndexChanged, this, hook);
    connect(m_plotAxisLinesCombo, &QComboBox::currentIndexChanged, this, hook);
    connect(m_plotWidthEdit, &QLineEdit::textChanged, this, hook);
    connect(m_plotHeightEdit, &QLineEdit::textChanged, this, hook);
    connect(m_seriesTable, &QTableWidget::cellChanged, this, hook);
    connect(btnAddS, &QPushButton::clicked, this, &LtxTikzWizardDialog::onAddPlotSeries);
    connect(btnRemS, &QPushButton::clicked, this, &LtxTikzWizardDialog::onRemovePlotSeries);

    return page;
}

QWidget *LtxTikzWizardDialog::buildMatrixModePage()
{
    auto *page = new QWidget();
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    auto *optBox = new QGroupBox(tr("Matrix / Cases Configuration"), page);
    auto *form = new QFormLayout(optBox);

    auto *row1 = new QHBoxLayout();
    m_matrixEnvCombo = new QComboBox(optBox);
    m_matrixEnvCombo->addItems({QStringLiteral("pmatrix"), QStringLiteral("bmatrix"), QStringLiteral("Bmatrix"),
        QStringLiteral("vmatrix"), QStringLiteral("Vmatrix"), QStringLiteral("matrix"),
        QStringLiteral("smallmatrix"), QStringLiteral("cases"), QStringLiteral("dcases"),
        QStringLiteral("align*")});
    m_matrixWrapCombo = new QComboBox(optBox);
    m_matrixWrapCombo->addItem(tr("Display Math (\\[ ... \\])"), QStringLiteral("display"));
    m_matrixWrapCombo->addItem(tr("equation Environment"), QStringLiteral("equation"));
    m_matrixWrapCombo->addItem(tr("equation* Environment"), QStringLiteral("equation*"));
    m_matrixWrapCombo->addItem(tr("Inline ($ ... $)"), QStringLiteral("inline"));
    m_matrixWrapCombo->addItem(tr("Raw Environment Only"), QStringLiteral("raw"));
    row1->addWidget(m_matrixEnvCombo);
    row1->addWidget(m_matrixWrapCombo);

    auto *row2 = new QHBoxLayout();
    m_matrixRowsSpin = new QSpinBox(optBox); m_matrixRowsSpin->setRange(1, 20); m_matrixRowsSpin->setValue(3);
    m_matrixColsSpin = new QSpinBox(optBox); m_matrixColsSpin->setRange(1, 20); m_matrixColsSpin->setValue(3);
    row2->addWidget(new QLabel(tr("Rows:"))); row2->addWidget(m_matrixRowsSpin);
    row2->addWidget(new QLabel(tr("Cols:"))); row2->addWidget(m_matrixColsSpin);
    row2->addStretch();

    auto *symBar = new QHBoxLayout();
    const QStringList quickSyms = {QStringLiteral("\\frac{}{}"), QStringLiteral("\\sqrt{}"), QStringLiteral("\\cdots"),
        QStringLiteral("\\vdots"), QStringLiteral("\\ddots"), QStringLiteral("\\alpha"),
        QStringLiteral("\\infty"), QStringLiteral("\\text{if } ")};
    for (const QString &sym : quickSyms) {
        auto *btn = new QPushButton(sym, optBox);
        btn->setFlat(true);
        connect(btn, &QPushButton::clicked, this, [this, sym]() {
            const int r = qMax(0, m_matrixGrid->currentRow());
            const int c = qMax(0, m_matrixGrid->currentColumn());
            QTableWidgetItem *it = m_matrixGrid->item(r, c);
            if (!it) {
                it = new QTableWidgetItem();
                m_matrixGrid->setItem(r, c, it);
            }

            it->setText(it->text() + sym);
            rebuildPreview();
        });

        symBar->addWidget(btn);
    }

    form->addRow(tr("Environment:"), row1);
    form->addRow(tr("Dimensions:"), row2);
    form->addRow(tr("Quick Insert:"), symBar);

    m_matrixGrid = new QTableWidget(3, 3, page);
    m_matrixGrid->horizontalHeader()->setDefaultSectionSize(95);
    m_matrixGrid->setItem(0, 0, new QTableWidgetItem(QStringLiteral("a_{11}")));
    m_matrixGrid->setItem(0, 1, new QTableWidgetItem(QStringLiteral("a_{12}")));
    m_matrixGrid->setItem(0, 2, new QTableWidgetItem(QStringLiteral("a_{13}")));
    m_matrixGrid->setItem(1, 0, new QTableWidgetItem(QStringLiteral("a_{21}")));
    m_matrixGrid->setItem(1, 1, new QTableWidgetItem(QStringLiteral("a_{22}")));
    m_matrixGrid->setItem(1, 2, new QTableWidgetItem(QStringLiteral("a_{23}")));
    m_matrixGrid->setItem(2, 0, new QTableWidgetItem(QStringLiteral("a_{31}")));
    m_matrixGrid->setItem(2, 1, new QTableWidgetItem(QStringLiteral("a_{32}")));
    m_matrixGrid->setItem(2, 2, new QTableWidgetItem(QStringLiteral("a_{33}")));

    layout->addWidget(optBox);
    layout->addWidget(m_matrixGrid, 1);

    connect(m_matrixEnvCombo, &QComboBox::currentTextChanged, this, [this](const QString &env) {
        if (env == QLatin1String("cases") || env == QLatin1String("dcases") || env == QLatin1String("align*")) {
            m_matrixColsSpin->setValue(2);
        }

        rebuildPreview();
    });

    connect(m_matrixWrapCombo, &QComboBox::currentIndexChanged, this, &LtxTikzWizardDialog::rebuildPreview);
    connect(m_matrixRowsSpin, &QSpinBox::valueChanged, this, &LtxTikzWizardDialog::onMatrixDimChanged);
    connect(m_matrixColsSpin, &QSpinBox::valueChanged, this, &LtxTikzWizardDialog::onMatrixDimChanged);
    connect(m_matrixGrid, &QTableWidget::cellChanged, this, &LtxTikzWizardDialog::rebuildPreview);

    return page;
}

void LtxTikzWizardDialog::setupShortcuts()
{
    auto addSc = [this](const QKeySequence &seq, auto fn) {
        auto *sc = new QShortcut(seq, this);
        connect(sc, &QShortcut::activated, this, fn);
    };

    addSc(QKeySequence(Qt::CTRL | Qt::Key_Return), [this]() { accept(); });
    addSc(QKeySequence(Qt::Key_F5), [this]() { compileRealPdfPreview(); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_1), [this]() { m_modeCombo->setCurrentIndex(0); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_2), [this]() { m_modeCombo->setCurrentIndex(1); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_3), [this]() { m_modeCombo->setCurrentIndex(2); });
    addSc(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this]() {
        if (m_modeCombo->currentIndex() == 0) onAddTikzNode();
        else if (m_modeCombo->currentIndex() == 1) onAddPlotSeries();
        else m_matrixRowsSpin->setValue(m_matrixRowsSpin->value() + 1);
    });

    addSc(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), [this]() {
        if (m_modeCombo->currentIndex() == 0) onAddTikzEdge();
        else if (m_modeCombo->currentIndex() == 2) m_matrixColsSpin->setValue(m_matrixColsSpin->value() + 1);
    });
}

void LtxTikzWizardDialog::onModeChanged(int idx)
{
    m_modeStack->setCurrentIndex(idx);
    rebuildPreview();
}

void LtxTikzWizardDialog::onLoadTikzTemplate(int idx)
{
    m_nodesTable->blockSignals(true);
    m_edgesTable->blockSignals(true);
    m_nodesTable->setRowCount(0);
    m_edgesTable->setRowCount(0);

    auto addN = [&](const QString &id, double x, double y, const QString &lbl,
        const QString &shape, const QString &fill, const QString &draw) {
        const int r = m_nodesTable->rowCount();
        m_nodesTable->insertRow(r);
        m_nodesTable->setItem(r, 0, new QTableWidgetItem(id));
        m_nodesTable->setItem(r, 1, new QTableWidgetItem(QString::number(x)));
        m_nodesTable->setItem(r, 2, new QTableWidgetItem(QString::number(y)));
        m_nodesTable->setItem(r, 3, new QTableWidgetItem(lbl));
        m_nodesTable->setItem(r, 4, new QTableWidgetItem(shape));
        m_nodesTable->setItem(r, 5, new QTableWidgetItem(fill));
        m_nodesTable->setItem(r, 6, new QTableWidgetItem(draw));
    };
    auto addE = [&](const QString &from, const QString &to, const QString &lbl,
        const QString &arrow, int bend, const QString &style, const QString &color) {
        const int r = m_edgesTable->rowCount();
        m_edgesTable->insertRow(r);
        m_edgesTable->setItem(r, 0, new QTableWidgetItem(from));
        m_edgesTable->setItem(r, 1, new QTableWidgetItem(to));
        m_edgesTable->setItem(r, 2, new QTableWidgetItem(lbl));
        m_edgesTable->setItem(r, 3, new QTableWidgetItem(arrow));
        m_edgesTable->setItem(r, 4, new QTableWidgetItem(QString::number(bend)));
        m_edgesTable->setItem(r, 5, new QTableWidgetItem(style));
        m_edgesTable->setItem(r, 6, new QTableWidgetItem(color));
    };

    if (idx == 0) {
        // Flowchart
        addN(QStringLiteral("n1"), 0.0, 2.0, QStringLiteral("Input"), QStringLiteral("rectangle"), QStringLiteral("blue!15"), QStringLiteral("blue"));
        addN(QStringLiteral("n2"), 3.0, 2.0, QStringLiteral("Process"), QStringLiteral("rectangle"), QStringLiteral("green!15"), QStringLiteral("green"));
        addN(QStringLiteral("n3"), 6.0, 2.0, QStringLiteral("Output"), QStringLiteral("rectangle"), QStringLiteral("orange!15"), QStringLiteral("orange"));
        addE(QStringLiteral("n1"), QStringLiteral("n2"), QStringLiteral("x"), QStringLiteral("->"), 0, QStringLiteral("solid"), QStringLiteral("black"));
        addE(QStringLiteral("n2"), QStringLiteral("n3"), QStringLiteral("y"), QStringLiteral("->"), 0, QStringLiteral("solid"), QStringLiteral("black"));
    } else if (idx == 1) {
        // State machine
        addN(QStringLiteral("q0"), 0.0, 2.0, QStringLiteral("$q_0$"), QStringLiteral("circle"), QStringLiteral("blue!15"), QStringLiteral("blue"));
        addN(QStringLiteral("q1"), 4.0, 2.0, QStringLiteral("$q_1$"), QStringLiteral("circle"), QStringLiteral("purple!15"), QStringLiteral("purple"));
        addE(QStringLiteral("q0"), QStringLiteral("q1"), QStringLiteral("a"), QStringLiteral("->"), 20, QStringLiteral("solid"), QStringLiteral("black"));
        addE(QStringLiteral("q1"), QStringLiteral("q0"), QStringLiteral("b"), QStringLiteral("->"), 20, QStringLiteral("dashed"), QStringLiteral("black"));
    } else if (idx == 2) {
        // Neural Layer
        addN(QStringLiteral("x1"), 0.0, 3.0, QStringLiteral("$x_1$"), QStringLiteral("circle"), QStringLiteral("blue!15"), QStringLiteral("blue"));
        addN(QStringLiteral("x2"), 0.0, 1.0, QStringLiteral("$x_2$"), QStringLiteral("circle"), QStringLiteral("blue!15"), QStringLiteral("blue"));
        addN(QStringLiteral("h1"), 3.5, 2.0, QStringLiteral("$h_1$"), QStringLiteral("circle"), QStringLiteral("green!15"), QStringLiteral("green"));
        addN(QStringLiteral("y1"), 6.5, 2.0, QStringLiteral("$\\hat{y}$"), QStringLiteral("circle"), QStringLiteral("orange!15"), QStringLiteral("orange"));
        addE(QStringLiteral("x1"), QStringLiteral("h1"), QStringLiteral("$w_1$"), QStringLiteral("->"), 0, QStringLiteral("solid"), QStringLiteral("black"));
        addE(QStringLiteral("x2"), QStringLiteral("h1"), QStringLiteral("$w_2$"), QStringLiteral("->"), 0, QStringLiteral("solid"), QStringLiteral("black"));
        addE(QStringLiteral("h1"), QStringLiteral("y1"), QString(), QStringLiteral("->"), 0, QStringLiteral("solid"), QStringLiteral("black"));
    }

    m_nodesTable->blockSignals(false);
    m_edgesTable->blockSignals(false);
    rebuildPreview();
}

void LtxTikzWizardDialog::onAddTikzNode()
{
    const int r = m_nodesTable->rowCount();
    m_nodesTable->blockSignals(true);
    m_nodesTable->insertRow(r);
    m_nodesTable->setItem(r, 0, new QTableWidgetItem(QStringLiteral("n%1").arg(r + 1)));
    m_nodesTable->setItem(r, 1, new QTableWidgetItem(QString::number((r % 4) * 2.0)));
    m_nodesTable->setItem(r, 2, new QTableWidgetItem(QString::number(2.0 - (r / 4) * 2.0)));
    m_nodesTable->setItem(r, 3, new QTableWidgetItem(tr("Node %1").arg(r + 1)));
    m_nodesTable->setItem(r, 4, new QTableWidgetItem(QStringLiteral("rectangle")));
    m_nodesTable->setItem(r, 5, new QTableWidgetItem(QStringLiteral("blue!15")));
    m_nodesTable->setItem(r, 6, new QTableWidgetItem(QStringLiteral("blue")));
    m_nodesTable->blockSignals(false);
    rebuildPreview();
}

void LtxTikzWizardDialog::onRemoveTikzNode()
{
    const int r = m_nodesTable->currentRow();
    if (r < 0) return;
    m_nodesTable->blockSignals(true);
    m_nodesTable->removeRow(r);
    m_nodesTable->blockSignals(false);
    rebuildPreview();
}

void LtxTikzWizardDialog::onAddTikzEdge()
{
    const int r = m_edgesTable->rowCount();
    const QString from = (m_nodesTable->rowCount() > 0 && m_nodesTable->item(0, 0))
        ? m_nodesTable->item(0, 0)->text()
        : QStringLiteral("n1");
    const QString to = (m_nodesTable->rowCount() > 1 && m_nodesTable->item(1, 0))
        ? m_nodesTable->item(1, 0)->text()
        : from;
    m_edgesTable->blockSignals(true);
    m_edgesTable->insertRow(r);
    m_edgesTable->setItem(r, 0, new QTableWidgetItem(from));
    m_edgesTable->setItem(r, 1, new QTableWidgetItem(to));
    m_edgesTable->setItem(r, 2, new QTableWidgetItem(QString()));
    m_edgesTable->setItem(r, 3, new QTableWidgetItem(QStringLiteral("->")));
    m_edgesTable->setItem(r, 4, new QTableWidgetItem(QStringLiteral("0")));
    m_edgesTable->setItem(r, 5, new QTableWidgetItem(QStringLiteral("solid")));
    m_edgesTable->setItem(r, 6, new QTableWidgetItem(QStringLiteral("black")));
    m_edgesTable->blockSignals(false);
    rebuildPreview();
}

void LtxTikzWizardDialog::onRemoveTikzEdge()
{
    const int r = m_edgesTable->currentRow();
    if (r < 0) return;
    m_edgesTable->blockSignals(true);
    m_edgesTable->removeRow(r);
    m_edgesTable->blockSignals(false);
    rebuildPreview();
}

void LtxTikzWizardDialog::onAddPlotSeries()
{
    const int r = m_seriesTable->rowCount();
    m_seriesTable->blockSignals(true);
    m_seriesTable->insertRow(r);
    m_seriesTable->setItem(r, 0, new QTableWidgetItem(QStringLiteral("func")));
    m_seriesTable->setItem(r, 1, new QTableWidgetItem(QStringLiteral("cos(deg(x))")));
    m_seriesTable->setItem(r, 2, new QTableWidgetItem(QStringLiteral("teal")));
    m_seriesTable->setItem(r, 3, new QTableWidgetItem(QStringLiteral("none")));
    m_seriesTable->setItem(r, 4, new QTableWidgetItem(QStringLiteral("100")));
    m_seriesTable->setItem(r, 5, new QTableWidgetItem(QStringLiteral("$\\cos(x)$")));
    m_seriesTable->blockSignals(false);
    rebuildPreview();
}

void LtxTikzWizardDialog::onRemovePlotSeries()
{
    if (m_seriesTable->rowCount() <= 1) return;
    const int r = qMax(0, m_seriesTable->currentRow());
    m_seriesTable->blockSignals(true);
    m_seriesTable->removeRow(r);
    m_seriesTable->blockSignals(false);
    rebuildPreview();
}

void LtxTikzWizardDialog::onMatrixDimChanged()
{
    m_matrixGrid->blockSignals(true);
    m_matrixGrid->setRowCount(m_matrixRowsSpin->value());
    m_matrixGrid->setColumnCount(m_matrixColsSpin->value());
    m_matrixGrid->blockSignals(false);
    rebuildPreview();
}

QString LtxTikzWizardDialog::generateDiagramLatex(QSet<QString> &pkgs) const
{
    pkgs.insert(QStringLiteral("tikz"));

    QString out;
    const bool wrapFig = m_tikzWrapFigure->isChecked();
    const QString ind = wrapFig ? QStringLiteral("    ") : QString();
    if (wrapFig) {
        out += QStringLiteral("\\begin{figure}[ht]\n    \\centering\n");
    }

    QStringList picOpts;
    if (!qFuzzyCompare(m_tikzScaleSpin->value(), 1.0)) {
        picOpts << QStringLiteral("scale=%1").arg(m_tikzScaleSpin->value(), 0, 'f', 2);
    }

    picOpts << QStringLiteral(">=%1").arg(m_tikzArrowCombo->currentText());

    out += ind + QStringLiteral("\\begin{tikzpicture}[%1]\n").arg(picOpts.join(QStringLiteral(", ")));

    auto cell = [&](QTableWidget *t, int r, int c) {
        return t->item(r, c) ? t->item(r, c)->text().trimmed() : QString();
    };

    for (int r = 0; r < m_nodesTable->rowCount(); ++r) {
        const QString id = cell(m_nodesTable, r, 0);
        const QString x = cell(m_nodesTable, r, 1);
        const QString y = cell(m_nodesTable, r, 2);
        const QString lbl = cell(m_nodesTable, r, 3);
        const QString shape = cell(m_nodesTable, r, 4);
        const QString fill = cell(m_nodesTable, r, 5);
        const QString draw = cell(m_nodesTable, r, 6);
        if (id.isEmpty()) continue;

        QStringList nOpts;
        if (!shape.isEmpty() && shape != QLatin1String("none")) {
            if (shape == QLatin1String("diamond")) {
                // Uses TikZ shapes.geometric if diamond is chosen
                nOpts << QStringLiteral("rectangle, rounded corners");
            } else {
                nOpts << shape;
            }
        }
        if (!draw.isEmpty() && draw != QLatin1String("none")) nOpts << QStringLiteral("draw=%1").arg(draw);
        if (!fill.isEmpty() && fill != QLatin1String("none")) nOpts << QStringLiteral("fill=%1").arg(fill);
        nOpts << QStringLiteral("minimum size=8mm");

        out += ind + QStringLiteral("    \\node[%1] (%2) at (%3,%4) {%5};\n")
            .arg(nOpts.join(QStringLiteral(", ")), id, x, y, lbl);
    }

    for (int r = 0; r < m_edgesTable->rowCount(); ++r) {
        const QString from = cell(m_edgesTable, r, 0);
        const QString to = cell(m_edgesTable, r, 1);
        const QString lbl = cell(m_edgesTable, r, 2);
        const QString arrow = cell(m_edgesTable, r, 3);
        const int bend = cell(m_edgesTable, r, 4).toInt();
        const QString style = cell(m_edgesTable, r, 5);
        const QString color = cell(m_edgesTable, r, 6);
        if (from.isEmpty() || to.isEmpty()) continue;

        QStringList eOpts;
        if (!arrow.isEmpty() && arrow != QLatin1String("-")) eOpts << arrow;
        if (!style.isEmpty() && style != QLatin1String("solid")) eOpts << style;
        if (!color.isEmpty() && color != QLatin1String("black")) eOpts << color;
        if (bend > 0) eOpts << QStringLiteral("bend left=%1").arg(bend);
        else if (bend < 0) eOpts << QStringLiteral("bend right=%1").arg(-bend);

        const QString optStr = eOpts.isEmpty() ? QString() : QStringLiteral("[%1]").arg(eOpts.join(QStringLiteral(", ")));
        if (lbl.isEmpty()) {
            out += ind + QStringLiteral("    \\draw%1 (%2) to (%3);\n").arg(optStr, from, to);
        } else {
            out += ind + QStringLiteral("    \\draw%1 (%2) to node[midway, above] {%3} (%4);\n")
            .arg(optStr, from, lbl, to);
        }
    }

    out += ind + QStringLiteral("\\end{tikzpicture}");
    if (wrapFig) {
        out += QLatin1Char('\n');
        const QString cap = m_tikzCaptionEdit->text().trimmed();
        const QString lbl = m_tikzLabelEdit->text().trimmed();
        if (!cap.isEmpty()) out += QStringLiteral("    \\caption{%1}\n").arg(cap);
        if (!lbl.isEmpty() && lbl != QLatin1String("fig:")) out += QStringLiteral("    \\label{%1}\n").arg(lbl);
        out += QStringLiteral("\\end{figure}");
    }

    return out;
}

QString LtxTikzWizardDialog::generatePlotLatex(QSet<QString> &pkgs) const
{
    pkgs.insert(QStringLiteral("pgfplots"));

    QString out = QStringLiteral("\\begin{tikzpicture}\n    \\begin{axis}[\n");
    out += QStringLiteral("        width=%1, height=%2,\n")
        .arg(m_plotWidthEdit->text().trimmed(), m_plotHeightEdit->text().trimmed());

    if (!m_plotTitleEdit->text().trimmed().isEmpty()) {
        out += QStringLiteral("        title={%1},\n").arg(m_plotTitleEdit->text().trimmed());
    }

    if (!m_plotXLabelEdit->text().trimmed().isEmpty()) {
        out += QStringLiteral("        xlabel={%1},\n").arg(m_plotXLabelEdit->text().trimmed());
    }

    if (!m_plotYLabelEdit->text().trimmed().isEmpty()) {
        out += QStringLiteral("        ylabel={%1},\n").arg(m_plotYLabelEdit->text().trimmed());
    }

    out += QStringLiteral("        xmin=%1, xmax=%2,\n")
        .arg(m_plotXMinSpin->value(), 0, 'g', 4)
        .arg(m_plotXMaxSpin->value(), 0, 'g', 4);
    if (!m_chkPlotAutoY->isChecked()) {
        out += QStringLiteral("        ymin=%1, ymax=%2,\n")
        .arg(m_plotYMinSpin->value(), 0, 'g', 4)
            .arg(m_plotYMaxSpin->value(), 0, 'g', 4);
    }

    if (m_plotGridCombo->currentText() != QLatin1String("none")) {
        out += QStringLiteral("        grid=%1,\n").arg(m_plotGridCombo->currentText());
    }

    out += QStringLiteral("        axis lines=%1,\n").arg(m_plotAxisLinesCombo->currentText());
    out += QStringLiteral("        legend pos=%1,\n").arg(m_plotLegendPosCombo->currentText());
    out += QStringLiteral("    ]\n");

    auto cell = [&](int r, int c) {
        return m_seriesTable->item(r, c) ? m_seriesTable->item(r, c)->text().trimmed() : QString();
    };

    for (int r = 0; r < m_seriesTable->rowCount(); ++r) {
        const QString type = cell(r, 0).toLower();
        const QString expr = cell(r, 1);
        const QString color = cell(r, 2);
        const QString mark = cell(r, 3);
        const QString samples = cell(r, 4);
        const QString leg = cell(r, 5);
        if (expr.isEmpty()) continue;

        QStringList opts;
        if (!color.isEmpty()) opts << color;
        opts << QStringLiteral("thick");
        if (!mark.isEmpty() && mark != QLatin1String("none")) opts << QStringLiteral("mark=%1").arg(mark);
        else opts << QStringLiteral("no markers");

        if (type == QLatin1String("coords") || type == QLatin1String("data")) {
            out += QStringLiteral("        \\addplot[%1] coordinates {%2};\n")
            .arg(opts.join(QStringLiteral(", ")), expr);
        } else {
            opts << QStringLiteral("domain=%1:%2")
            .arg(m_plotXMinSpin->value(), 0, 'g', 4)
                .arg(m_plotXMaxSpin->value(), 0, 'g', 4);
            if (!samples.isEmpty()) opts << QStringLiteral("samples=%1").arg(samples);
            out += QStringLiteral("        \\addplot[%1] {%2};\n")
                       .arg(opts.join(QStringLiteral(", ")), expr);
        }

        if (!leg.isEmpty()) {
            out += QStringLiteral("        \\addlegendentry{%1}\n").arg(leg);
        }
    }

    out += QStringLiteral("    \\end{axis}\n\\end{tikzpicture}");
    return out;
}

QString LtxTikzWizardDialog::generateMatrixLatex(QSet<QString> &pkgs) const
{
    pkgs.insert(QStringLiteral("amsmath"));
    const QString env = m_matrixEnvCombo->currentText();
    if (env == QLatin1String("dcases")) pkgs.insert(QStringLiteral("mathtools"));

    const int rows = m_matrixGrid->rowCount();
    const int cols = m_matrixGrid->columnCount();

    QString inner = QStringLiteral("\\begin{%1}\n").arg(env);
    for (int r = 0; r < rows; ++r) {
        QStringList cells;
        for (int c = 0; c < cols; ++c) {
            cells << (m_matrixGrid->item(r, c) ? m_matrixGrid->item(r, c)->text().trimmed() : QString());
        }

        inner += QStringLiteral("    ") + cells.join(QStringLiteral(" & "));
        if (r + 1 < rows) inner += QStringLiteral(" \\\\");
        inner += QLatin1Char('\n');
    }

    inner += QStringLiteral("\\end{%1}").arg(env);

    const QString wrap = m_matrixWrapCombo->currentData().toString();
    if (wrap == QLatin1String("display")) {
        return QStringLiteral("\\[\n%1\n\\]").arg(inner);
    }

    if (wrap == QLatin1String("equation") || wrap == QLatin1String("equation*")) {
        return QStringLiteral("\\begin{%1}\n%2\n\\end{%1}").arg(wrap, inner);
    }

    if (wrap == QLatin1String("inline")) {
        return QStringLiteral("$%1$").arg(inner);
    }

    return inner;
}

void LtxTikzWizardDialog::rebuildPreview()
{
    QSet<QString> pkgs;
    const int mode = m_modeCombo->currentIndex();
    if (mode == 0) m_cachedLatex = generateDiagramLatex(pkgs);
    else if (mode == 1) m_cachedLatex = generatePlotLatex(pkgs);
    else m_cachedLatex = generateMatrixLatex(pkgs);

    m_cachedPackages = pkgs.values();
    m_cachedPackages.sort();

    m_codePreview->setReadOnly(false);
    m_codePreview->setText(m_cachedLatex);
    m_codePreview->setReadOnly(true);

    m_pkgHintLabel->setText(tr("Requires: %1").arg(m_cachedPackages.join(QStringLiteral(", "))));
    m_instantCanvas->update();
}

/*!
    Draws the instant preview for the active wizard mode inside \a bounds using
    \a painter.
*/
void LtxTikzWizardDialog::drawInstantPreview(QPainter &painter, const QRect &bounds) const
{
    const int mode = m_modeCombo->currentIndex();
    if (mode == 0) drawDiagramCanvas(painter, bounds);
    else if (mode == 1) drawPlotCanvas(painter, bounds);
    else drawMatrixCanvas(painter, bounds);
}

QPointF LtxTikzWizardDialog::diagramToCanvas(double x, double y, const QRect &bounds) const
{
    // Map diagram coordinates [-2..8] x [-1..6] cleanly into canvas
    const double minX = -1.5, maxX = 8.5, minY = -1.0, maxY = 5.5;
    const double px = bounds.left() + ((x - minX) / (maxX - minX)) * bounds.width();
    const double py = bounds.bottom() - ((y - minY) / (maxY - minY)) * bounds.height();
    return QPointF(px, py);
}

QPointF LtxTikzWizardDialog::canvasToDiagram(const QPoint &pt, const QRect &bounds) const
{
    const double minX = -1.5, maxX = 8.5, minY = -1.0, maxY = 5.5;
    const double rx = qBound(0.0, double(pt.x() - bounds.left()) / qMax(1, bounds.width()), 1.0);
    const double ry = qBound(0.0, double(bounds.bottom() - pt.y()) / qMax(1, bounds.height()), 1.0);
    const double dx = qRound((minX + rx * (maxX - minX)) * 4.0) / 4.0;
    const double dy = qRound((minY + ry * (maxY - minY)) * 4.0) / 4.0;
    return QPointF(dx, dy);
}

int LtxTikzWizardDialog::hitTestDiagramNode(const QPoint &pt, const QRect &bounds) const
{
    for (int r = 0; r < m_nodesTable->rowCount(); ++r) {
        const double x = m_nodesTable->item(r, 1) ? m_nodesTable->item(r, 1)->text().toDouble() : 0.0;
        const double y = m_nodesTable->item(r, 2) ? m_nodesTable->item(r, 2)->text().toDouble() : 0.0;
        const QPointF center = diagramToCanvas(x, y, bounds);
        if (QLineF(pt, center).length() <= 26.0) {
            return r;
        }
    }

    return -1;
}

/*!
    Handles a left mouse press at \a pos inside \a bounds on the diagram canvas.

    When \c Qt::ShiftModifier is present in \a mods, clicking two distinct nodes
    creates an edge between them; otherwise, pressing a node begins dragging it.
*/
void LtxTikzWizardDialog::handleCanvasPress(const QPoint &pos, const QRect &bounds, Qt::KeyboardModifiers mods)
{
    if (m_modeCombo->currentIndex() != 0) return;

    const int hit = hitTestDiagramNode(pos, bounds);
    if ((mods & Qt::ShiftModifier) && hit >= 0) {
        if (m_connectFromRow < 0) {
            m_connectFromRow = hit;
            m_instantCanvas->update();
        } else if (m_connectFromRow != hit) {
            const QString fromId = m_nodesTable->item(m_connectFromRow, 0)->text();
            const QString toId = m_nodesTable->item(hit, 0)->text();
            const int r = m_edgesTable->rowCount();
            m_edgesTable->blockSignals(true);
            m_edgesTable->insertRow(r);
            m_edgesTable->setItem(r, 0, new QTableWidgetItem(fromId));
            m_edgesTable->setItem(r, 1, new QTableWidgetItem(toId));
            m_edgesTable->setItem(r, 2, new QTableWidgetItem(QString()));
            m_edgesTable->setItem(r, 3, new QTableWidgetItem(QStringLiteral("->")));
            m_edgesTable->setItem(r, 4, new QTableWidgetItem(QStringLiteral("0")));
            m_edgesTable->setItem(r, 5, new QTableWidgetItem(QStringLiteral("solid")));
            m_edgesTable->setItem(r, 6, new QTableWidgetItem(QStringLiteral("black")));
            m_edgesTable->blockSignals(false);
            m_connectFromRow = -1;
            rebuildPreview();
        } else {
            m_connectFromRow = -1;
            m_instantCanvas->update();
        }

        return;
    }

    m_connectFromRow = -1;
    m_draggingNodeRow = hit;
    if (hit >= 0) {
        m_nodesTable->selectRow(hit);
    }
}

/*!
    Handles mouse movement at \a pos inside \a bounds while dragging a diagram
    node, updating its snapped coordinates in the nodes table.
*/
void LtxTikzWizardDialog::handleCanvasMove(const QPoint &pos, const QRect &bounds)
{
    if (m_modeCombo->currentIndex() != 0 || m_draggingNodeRow < 0) return;

    const QPointF d = canvasToDiagram(pos, bounds);
    m_nodesTable->blockSignals(true);
    m_nodesTable->setItem(m_draggingNodeRow, 1, new QTableWidgetItem(QString::number(d.x(), 'f', 2)));
    m_nodesTable->setItem(m_draggingNodeRow, 2, new QTableWidgetItem(QString::number(d.y(), 'f', 2)));
    m_nodesTable->blockSignals(false);
    rebuildPreview();
}

/*!
    Completes any active diagram node drag operation.
*/
void LtxTikzWizardDialog::handleCanvasRelease()
{
    m_draggingNodeRow = -1;
}

/*!
    Handles a double-click at \a pos inside \a bounds on empty canvas space by
    inserting a new diagram node at that coordinate.
*/
void LtxTikzWizardDialog::handleCanvasDoubleClick(const QPoint &pos, const QRect &bounds)
{
    if (m_modeCombo->currentIndex() != 0) return;
    if (hitTestDiagramNode(pos, bounds) >= 0) return;

    const QPointF d = canvasToDiagram(pos, bounds);
    const int r = m_nodesTable->rowCount();
    m_nodesTable->blockSignals(true);
    m_nodesTable->insertRow(r);
    m_nodesTable->setItem(r, 0, new QTableWidgetItem(QStringLiteral("n%1").arg(r + 1)));
    m_nodesTable->setItem(r, 1, new QTableWidgetItem(QString::number(d.x(), 'f', 2)));
    m_nodesTable->setItem(r, 2, new QTableWidgetItem(QString::number(d.y(), 'f', 2)));
    m_nodesTable->setItem(r, 3, new QTableWidgetItem(tr("Node %1").arg(r + 1)));
    m_nodesTable->setItem(r, 4, new QTableWidgetItem(QStringLiteral("rectangle")));
    m_nodesTable->setItem(r, 5, new QTableWidgetItem(QStringLiteral("blue!15")));
    m_nodesTable->setItem(r, 6, new QTableWidgetItem(QStringLiteral("blue")));
    m_nodesTable->blockSignals(false);
    rebuildPreview();
}

void LtxTikzWizardDialog::drawDiagramCanvas(QPainter &painter, const QRect &bounds) const
{
    // Light coordinate grid
    painter.setPen(QPen(QColor(0xEB, 0xEF, 0xF5), 1));
    for (int gx = -1; gx <= 8; ++gx) {
        const QPointF p1 = diagramToCanvas(gx, -1.0, bounds);
        const QPointF p2 = diagramToCanvas(gx, 5.5, bounds);
        painter.drawLine(p1, p2);
    }

    for (int gy = -1; gy <= 5; ++gy) {
        const QPointF p1 = diagramToCanvas(-1.5, gy, bounds);
        const QPointF p2 = diagramToCanvas(8.5, gy, bounds);
        painter.drawLine(p1, p2);
    }

    QHash<QString, QPointF> nodeCenters;
    for (int r = 0; r < m_nodesTable->rowCount(); ++r) {
        const QString id = m_nodesTable->item(r, 0) ? m_nodesTable->item(r, 0)->text().trimmed() : QString();
        const double x = m_nodesTable->item(r, 1) ? m_nodesTable->item(r, 1)->text().toDouble() : 0.0;
        const double y = m_nodesTable->item(r, 2) ? m_nodesTable->item(r, 2)->text().toDouble() : 0.0;
        if (!id.isEmpty()) nodeCenters.insert(id, diagramToCanvas(x, y, bounds));
    }

    // Draw edges
    for (int r = 0; r < m_edgesTable->rowCount(); ++r) {
        const QString from = m_edgesTable->item(r, 0) ? m_edgesTable->item(r, 0)->text().trimmed() : QString();
        const QString to = m_edgesTable->item(r, 1) ? m_edgesTable->item(r, 1)->text().trimmed() : QString();
        if (!nodeCenters.contains(from) || !nodeCenters.contains(to)) continue;

        const QPointF p1 = nodeCenters.value(from);
        const QPointF p2 = nodeCenters.value(to);
        const QString lbl = m_edgesTable->item(r, 2) ? m_edgesTable->item(r, 2)->text().trimmed() : QString();
        const QString arrow = m_edgesTable->item(r, 3) ? m_edgesTable->item(r, 3)->text().trimmed() : QStringLiteral("->");
        const int bend = m_edgesTable->item(r, 4) ? m_edgesTable->item(r, 4)->text().toInt() : 0;
        const QString style = m_edgesTable->item(r, 5) ? m_edgesTable->item(r, 5)->text().trimmed() : QStringLiteral("solid");
        const QColor col = colorFromTikzName(m_edgesTable->item(r, 6) ? m_edgesTable->item(r, 6)->text() : QStringLiteral("black"));

        QPen pen(col, 1.5);
        if (style == QLatin1String("dashed")) pen.setStyle(Qt::DashLine);
        else if (style == QLatin1String("dotted")) pen.setStyle(Qt::DotLine);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);

        const QPointF mid = (p1 + p2) * 0.5;
        QPointF ctrl = mid;
        if (bend != 0) {
            const QPointF diff = p2 - p1;
            const QPointF perp(-diff.y(), diff.x());
            ctrl += perp * (bend / 90.0) * 0.45;
        }

        QPainterPath path(p1);
        path.quadTo(ctrl, p2);
        painter.drawPath(path);

        auto drawHead = [&](const QPointF &tip, const QPointF &dirSource) {
            const QLineF seg(dirSource, tip);
            if (seg.length() < 1.0) return;
            const qreal ang = std::atan2(-seg.dy(), seg.dx());
            const QPointF base = tip - QPointF(std::cos(ang) * 18.0, -std::sin(ang) * 18.0);
            const QPointF wing1 = base - QPointF(std::cos(ang - 0.45) * 9.0, -std::sin(ang - 0.45) * 9.0);
            const QPointF wing2 = base - QPointF(std::cos(ang + 0.45) * 9.0, -std::sin(ang + 0.45) * 9.0);
            const QPointF tipInset = base + QPointF(std::cos(ang) * 2.0, -std::sin(ang) * 2.0);
            painter.setBrush(col);
            painter.drawPolygon(QPolygonF({tipInset, wing1, wing2}));
        };

        if (arrow.contains(QLatin1Char('>'))) drawHead(p2, ctrl);
        if (arrow.contains(QLatin1Char('<'))) drawHead(p1, ctrl);

        if (!lbl.isEmpty()) {
            const QPointF lblPt = (mid + ctrl) * 0.5 + QPointF(0, -10);
            painter.setPen(col);
            painter.drawText(QRectF(lblPt.x() - 40, lblPt.y() - 10, 80, 20), Qt::AlignCenter, lbl);
        }
    }

    // Draw nodes
    for (int r = 0; r < m_nodesTable->rowCount(); ++r) {
        const QString id = m_nodesTable->item(r, 0) ? m_nodesTable->item(r, 0)->text().trimmed() : QString();
        if (!nodeCenters.contains(id)) continue;
        const QPointF c = nodeCenters.value(id);
        const QString lbl = m_nodesTable->item(r, 3) ? m_nodesTable->item(r, 3)->text() : id;
        const QString shape = m_nodesTable->item(r, 4) ? m_nodesTable->item(r, 4)->text().trimmed() : QStringLiteral("rectangle");
        const QColor fill = colorFromTikzName(m_nodesTable->item(r, 5) ? m_nodesTable->item(r, 5)->text() : QStringLiteral("white"));
        const QColor draw = colorFromTikzName(m_nodesTable->item(r, 6) ? m_nodesTable->item(r, 6)->text() : QStringLiteral("black"));

        painter.setPen(QPen(r == m_connectFromRow ? QColor(0xEF, 0x6C, 0x00) : draw, r == m_connectFromRow ? 2.5 : 1.5));
        painter.setBrush(fill);

        const QRectF box(c.x() - 28, c.y() - 15, 56, 30);
        if (shape == QLatin1String("circle")) {
            painter.drawEllipse(c, 20, 20);
        } else if (shape == QLatin1String("ellipse")) {
            painter.drawEllipse(box);
        } else {
            painter.drawRoundedRect(box, 4, 4);
        }
        painter.setPen(Qt::black);
        painter.drawText(box, Qt::AlignCenter, lbl);
    }
}

void LtxTikzWizardDialog::drawPlotCanvas(QPainter &painter, const QRect &bounds) const
{
    const QRect plotRect = bounds.adjusted(42, 26, -16, -32);
    if (plotRect.width() < 50 || plotRect.height() < 50) return;

    const double xMin = m_plotXMinSpin->value();
    const double xMax = qMax(xMin + 0.1, m_plotXMaxSpin->value());

    struct Curve
    {
        QVector<QPointF> pts;
        QColor color;
        QString mark;
    };

    QVector<Curve> curves;

    double yMin = m_plotYMinSpin->value();
    double yMax = qMax(yMin + 0.1, m_plotYMaxSpin->value());
    if (m_chkPlotAutoY->isChecked()) {
        yMin = std::numeric_limits<double>::max();
        yMax = std::numeric_limits<double>::lowest();
    }

    for (int r = 0; r < m_seriesTable->rowCount(); ++r) {
        const QString type = m_seriesTable->item(r, 0) ? m_seriesTable->item(r, 0)->text().trimmed().toLower() : QString();
        const QString expr = m_seriesTable->item(r, 1) ? m_seriesTable->item(r, 1)->text().trimmed() : QString();
        const QColor col = colorFromTikzName(m_seriesTable->item(r, 2) ? m_seriesTable->item(r, 2)->text() : QStringLiteral("blue"));
        const QString mark = m_seriesTable->item(r, 3) ? m_seriesTable->item(r, 3)->text().trimmed() : QStringLiteral("none");
        if (expr.isEmpty()) continue;

        Curve curve;
        curve.color = col;
        curve.mark = mark;

        if (type == QLatin1String("coords") || type == QLatin1String("data")) {
            const QStringList pairs = expr.split(QLatin1Char(')'), Qt::SkipEmptyParts);
            for (const QString &p : std::as_const(pairs)) {
                const int open = p.indexOf(QLatin1Char('('));
                if (open < 0) continue;
                const QStringList xy = p.mid(open + 1).split(QLatin1Char(','));
                if (xy.size() == 2) {
                    bool ok1 = false, ok2 = false;
                    const double xv = xy[0].trimmed().toDouble(&ok1);
                    const double yv = xy[1].trimmed().toDouble(&ok2);
                    if (ok1 && ok2) {
                        curve.pts.append(QPointF(xv, yv));
                        if (m_chkPlotAutoY->isChecked()) {
                            yMin = qMin(yMin, yv);
                            yMax = qMax(yMax, yv);
                        }
                    }
                }
            }
        } else {
            const int N = 120;
            for (int k = 0; k <= N; ++k) {
                const double xv = xMin + (xMax - xMin) * (double(k) / N);
                bool ok = false;
                const double yv = MathExprEval::eval(expr, xv, &ok);
                if (ok) {
                    curve.pts.append(QPointF(xv, yv));
                    if (m_chkPlotAutoY->isChecked()) {
                        yMin = qMin(yMin, yv);
                        yMax = qMax(yMax, yv);
                    }
                }
            }
        }

        curves.append(curve);
    }

    if (m_chkPlotAutoY->isChecked()) {
        if (yMin >= yMax) {
            yMin = -1.0;
            yMax = 1.0;
        } else {
            const double pad = (yMax - yMin) * 0.08;
            yMin -= pad;
            yMax += pad;
        }
    }

    // Grid
    if (m_plotGridCombo->currentText() != QLatin1String("none")) {
        painter.setPen(QPen(QColor(0xE5, 0xE7, 0xEB), 1));
        for (int i = 1; i < 5; ++i) {
            const int gx = plotRect.left() + (plotRect.width() * i) / 5;
            const int gy = plotRect.top() + (plotRect.height() * i) / 5;
            painter.drawLine(gx, plotRect.top(), gx, plotRect.bottom());
            painter.drawLine(plotRect.left(), gy, plotRect.right(), gy);
        }
    }

    painter.setPen(QPen(Qt::black, 1.2));
    painter.drawRect(plotRect);

    painter.drawText(QRect(plotRect.left(), bounds.top(), plotRect.width(), 22),
        Qt::AlignCenter, m_plotTitleEdit->text());
    painter.drawText(QRect(plotRect.left(), plotRect.bottom() + 6, plotRect.width(), 20),
        Qt::AlignCenter, m_plotXLabelEdit->text());
    painter.drawText(QRect(bounds.left(), plotRect.top(), 38, 20), Qt::AlignRight, QString::number(yMax, 'g', 3));
    painter.drawText(QRect(bounds.left(), plotRect.bottom() - 16, 38, 20), Qt::AlignRight, QString::number(yMin, 'g', 3));

    painter.save();
    painter.setClipRect(plotRect);
    for (const Curve &c : curves) {
        if (c.pts.size() < 2) continue;
        painter.setPen(QPen(c.color, 2.0));
        QPainterPath path;
        for (int i = 0; i < c.pts.size(); ++i) {
            const double nx = (c.pts[i].x() - xMin) / (xMax - xMin);
            const double ny = (c.pts[i].y() - yMin) / (yMax - yMin);
            const QPointF vp(plotRect.left() + nx * plotRect.width(),
                             plotRect.bottom() - ny * plotRect.height());
            if (i == 0) path.moveTo(vp);
            else path.lineTo(vp);
        }

        painter.drawPath(path);
    }

    painter.restore();
}

void LtxTikzWizardDialog::drawMatrixCanvas(QPainter &painter, const QRect &bounds) const
{
    const int rows = m_matrixGrid->rowCount();
    const int cols = m_matrixGrid->columnCount();
    if (rows <= 0 || cols <= 0) return;

    const int cellW = qMin(78, qMax(36, (bounds.width() - 60) / cols));
    const int cellH = qMin(34, qMax(24, (bounds.height() - 40) / rows));
    const int totalW = cellW * cols;
    const int totalH = cellH * rows;
    const int x0 = bounds.center().x() - totalW / 2;
    const int y0 = bounds.center().y() - totalH / 2;

    painter.setPen(Qt::black);
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const QRect cell(x0 + c * cellW, y0 + r * cellH, cellW, cellH);
            const QString txt = m_matrixGrid->item(r, c) ? m_matrixGrid->item(r, c)->text() : QString();
            painter.drawText(cell, Qt::AlignCenter, txt);
        }
    }

    const QString env = m_matrixEnvCombo->currentText();
    painter.setPen(QPen(Qt::black, 2.0));
    if (env == QLatin1String("pmatrix")) {
        painter.drawArc(x0 - 12, y0, 14, totalH, 90 * 16, 180 * 16);
        painter.drawArc(x0 + totalW - 2, y0, 14, totalH, -90 * 16, 180 * 16);
    } else if (env == QLatin1String("bmatrix")) {
        painter.drawLine(x0 - 4, y0, x0 - 10, y0);
        painter.drawLine(x0 - 10, y0, x0 - 10, y0 + totalH);
        painter.drawLine(x0 - 10, y0 + totalH, x0 - 4, y0 + totalH);
        painter.drawLine(x0 + totalW + 4, y0, x0 + totalW + 10, y0);
        painter.drawLine(x0 + totalW + 10, y0, x0 + totalW + 10, y0 + totalH);
        painter.drawLine(x0 + totalW + 10, y0 + totalH, x0 + totalW + 4, y0 + totalH);
    } else if (env == QLatin1String("vmatrix") || env == QLatin1String("Vmatrix")) {
        painter.drawLine(x0 - 6, y0, x0 - 6, y0 + totalH);
        painter.drawLine(x0 + totalW + 6, y0, x0 + totalW + 6, y0 + totalH);
        if (env == QLatin1String("Vmatrix")) {
            painter.drawLine(x0 - 11, y0, x0 - 11, y0 + totalH);
            painter.drawLine(x0 + totalW + 11, y0, x0 + totalW + 11, y0 + totalH);
        }
    } else if (env == QLatin1String("cases") || env == QLatin1String("dcases")) {
        painter.drawLine(x0 - 6, y0, x0 - 10, y0 + totalH / 2 - 4);
        painter.drawLine(x0 - 10, y0 + totalH / 2 - 4, x0 - 15, y0 + totalH / 2);
        painter.drawLine(x0 - 15, y0 + totalH / 2, x0 - 10, y0 + totalH / 2 + 4);
        painter.drawLine(x0 - 10, y0 + totalH / 2 + 4, x0 - 6, y0 + totalH);
    }
}

void LtxTikzWizardDialog::compileRealPdfPreview()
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
    if (m_cachedPackages.contains(QLatin1String("pgfplots"))) {
        doc += QStringLiteral("\\pgfplotsset{compat=1.18}\n");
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
                    const qreal scale = 1.5 * devicePixelRatio();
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

void LtxTikzWizardDialog::onCopyCode()
{
    QApplication::clipboard()->setText(m_cachedLatex);
}

/*!
    Returns the generated LaTeX snippet for the active mode.
*/
QString LtxTikzWizardDialog::generatedLatex() const
{
    return m_cachedLatex;
}

/*!
    Returns the sorted list of LaTeX packages required by the generated code.
*/
QStringList LtxTikzWizardDialog::requiredPackages() const
{
    return m_cachedPackages;
}

/*!
    Returns \c true if the user requested missing required packages to be added
    to the document preamble; otherwise returns \c false.
*/
bool LtxTikzWizardDialog::shouldAddPackagesToPreamble() const
{
    return m_chkAddPackages->isChecked();
}

LTX_END_NAMESPACE
