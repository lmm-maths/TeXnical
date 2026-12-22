#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPdfDocument>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include <Qsci/qsciscintilla.h>

#include <dialogs/LtxFigureWizardDialog>
#include <compile/LtxCompiler>
#include <compile/LtxPackageManager>
#include <editor/lexers/LtxLatexLexer>
#include <editor/LtxColorScheme>
#include <editor/LtxLexerFactory>

LTX_NAMESPACE

class FigurePreviewCanvas : public QWidget
{
public:
    explicit FigurePreviewCanvas(LtxFigureWizardDialog *owner, QWidget *parent = nullptr)
        : QWidget(parent),
          m_owner(owner)
    {
        setMinimumSize(280, 220);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.fillRect(rect(), Qt::white);
        if (m_owner) {
            m_owner->drawInstantFigurePreview(painter, rect().adjusted(16, 16, -16, -16));
        }
    }

private:
    LtxFigureWizardDialog *m_owner = nullptr;
};

/*!
    \class LtxFigureWizardDialog
    \inmodule TeXnical
    \brief The LtxFigureWizardDialog class provides an interactive wizard for
    generating LaTeX figure and image inclusion code.

    The dialog supports standard \c figure, two-column \c figure*, wrapped
    \c wrapfigure, multi-panel \c subcaption layouts, and inline
    \c \\includegraphics statements. It provides both an instant schematic
    preview canvas and on-demand PDF compilation via \l LtxCompiler.

    \sa LtxTableWizardDialog, LtxTikzWizardDialog
*/

/*!
    \struct LtxFigureWizardDialog::SubfigureItem
    \inmodule TeXnical
    \brief The SubfigureItem struct describes a single panel in a multi-panel
    \c subcaption figure layout.
*/

/*!
    Constructs a figure wizard dialog for the project located at \a projectDir
    and the active document directory \a currentDocDir, with the given
    \a parent.

    If \a projectDir is non-empty, the dialog recursively scans it for
    supported image files (\c .png, \c .jpg, \c .jpeg, \c .pdf, \c .svg, and
    \c .eps) and selects the first discovered file.
*/
LtxFigureWizardDialog::LtxFigureWizardDialog(const QString &projectDir, const QString &currentDocDir, QWidget *parent)
    : QDialog(parent),
      m_projectDir(projectDir),
      m_currentDocDir(currentDocDir.isEmpty() ? projectDir : currentDocDir)
{
    setWindowTitle(tr("Interactive LaTeX Figure / Image Wizard"));
    resize(1100, 720);

    setupUi();
    setupShortcuts();

    if (!m_projectDir.isEmpty()) {
        QDirIterator it(m_projectDir,
            {QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
                QStringLiteral("*.pdf"), QStringLiteral("*.svg"), QStringLiteral("*.eps")},
            QDir::Files, QDirIterator::Subdirectories);

        const QDir base(m_projectDir);
        while (it.hasNext()) {
            const QString abs = QFileInfo(it.next()).absoluteFilePath();
            m_existingImagesCombo->addItem(base.relativeFilePath(abs), abs);
        }
    }

    if (m_existingImagesCombo->count() > 1) {
        m_existingImagesCombo->setCurrentIndex(1);
    }

    rebuildPreview();
}

/*!
    Destroys the dialog, terminating any running preview compilation process and
    deleting the temporary build directory.
*/
LtxFigureWizardDialog::~LtxFigureWizardDialog()
{
    if (m_previewProc && m_previewProc->state() != QProcess::NotRunning) {
        m_previewProc->kill();
        m_previewProc->waitForFinished(500);
    }

    delete m_tempDir;
}

void LtxFigureWizardDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    auto *mainSplit = new QSplitter(Qt::Horizontal, this);
    mainSplit->setChildrenCollapsible(false);

    // --- Left: Figure Controls ---
    auto *leftPane = new QWidget(mainSplit);
    auto *leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(6);

    auto *srcBox = new QGroupBox(tr("Image Source & Placement Mode"), leftPane);
    auto *srcForm = new QFormLayout(srcBox);

    m_floatModeCombo = new QComboBox(srcBox);
    m_floatModeCombo->addItem(tr("Standard Figure (figure)"), QStringLiteral("figure"));
    m_floatModeCombo->addItem(tr("Two-Column Figure (figure*)"), QStringLiteral("figure*"));
    m_floatModeCombo->addItem(tr("Wrapped Text Figure (wrapfigure)"), QStringLiteral("wrapfigure"));
    m_floatModeCombo->addItem(tr("Multi-Panel Subfigures (subcaption)"), QStringLiteral("subfigures"));
    m_floatModeCombo->addItem(tr("Inline (\\includegraphics only)"), QStringLiteral("inline"));

    m_existingImagesCombo = new QComboBox(srcBox);
    m_existingImagesCombo->addItem(tr("(Choose project image or browse...)"), QString());

    auto *fileRow = new QHBoxLayout();
    m_imagePathEdit = new QLineEdit(srcBox);
    m_imagePathEdit->setPlaceholderText(tr("Path to image (.png, .jpg, .pdf, .svg, .eps)..."));
    auto *btnBrowse = new QPushButton(tr("Browse..."), srcBox);
    fileRow->addWidget(m_imagePathEdit, 1);
    fileRow->addWidget(btnBrowse);

    m_imageInfoLabel = new QLabel(tr("No image selected"), srcBox);
    m_imageInfoLabel->setEnabled(false);

    auto *copyRow = new QHBoxLayout();
    m_chkCopyToFigures = new QCheckBox(tr("Copy external images into project folder:"), srcBox);
    m_chkCopyToFigures->setChecked(true);
    m_figuresFolderEdit = new QLineEdit(QStringLiteral("figures"), srcBox);
    m_figuresFolderEdit->setMaximumWidth(110);
    copyRow->addWidget(m_chkCopyToFigures);
    copyRow->addWidget(m_figuresFolderEdit);
    copyRow->addStretch();

    srcForm->addRow(tr("Mode:"), m_floatModeCombo);
    srcForm->addRow(tr("Project Images:"), m_existingImagesCombo);
    srcForm->addRow(tr("Image File:"), fileRow);
    srcForm->addRow(tr("Dimensions:"), m_imageInfoLabel);
    srcForm->addRow(copyRow);

    // Sizing & Transform
    auto *geomBox = new QGroupBox(tr("Dimensions, Rotation & Trim"), leftPane);
    auto *geomForm = new QFormLayout(geomBox);

    auto *sizeRow = new QHBoxLayout();
    m_sizeValueSpin = new QDoubleSpinBox(geomBox);
    m_sizeValueSpin->setRange(0.05, 50.0);
    m_sizeValueSpin->setSingleStep(0.05);
    m_sizeValueSpin->setValue(0.80);

    m_sizeModeCombo = new QComboBox(geomBox);
    m_sizeModeCombo->addItem(tr("× \\textwidth"), QStringLiteral("textwidth"));
    m_sizeModeCombo->addItem(tr("× \\linewidth"), QStringLiteral("linewidth"));
    m_sizeModeCombo->addItem(tr("Width (cm)"), QStringLiteral("width_cm"));
    m_sizeModeCombo->addItem(tr("Height (cm)"), QStringLiteral("height_cm"));
    m_sizeModeCombo->addItem(tr("Scale factor"), QStringLiteral("scale"));

    m_angleSpin = new QSpinBox(geomBox);
    m_angleSpin->setRange(-360, 360);
    m_angleSpin->setSingleStep(15);
    m_angleSpin->setSuffix(QStringLiteral("°"));

    sizeRow->addWidget(m_sizeValueSpin);
    sizeRow->addWidget(m_sizeModeCombo);
    sizeRow->addWidget(new QLabel(tr("Rotate:")));
    sizeRow->addWidget(m_angleSpin);

    auto *extraOptRow = new QHBoxLayout();
    m_chkKeepAspect = new QCheckBox(tr("keepaspectratio"), geomBox);
    m_chkKeepAspect->setChecked(true);
    m_chkFbox = new QCheckBox(tr("Frame (\\fbox)"), geomBox);
    m_chkUseTrim = new QCheckBox(tr("Trim/Clip:"), geomBox);
    m_trimEdit = new QLineEdit(QStringLiteral("0 0 0 0"), geomBox);
    m_trimEdit->setPlaceholderText(tr("L B R T (e.g. 1cm 0 1cm 0)"));
    m_trimEdit->setEnabled(false);
    extraOptRow->addWidget(m_chkKeepAspect);
    extraOptRow->addWidget(m_chkFbox);
    extraOptRow->addWidget(m_chkUseTrim);
    extraOptRow->addWidget(m_trimEdit, 1);

    geomForm->addRow(tr("Size:"), sizeRow);
    geomForm->addRow(extraOptRow);

    // Float & Caption
    auto *floatBox = new QGroupBox(tr("Float, Placement & Caption"), leftPane);
    auto *floatForm = new QFormLayout(floatBox);

    auto *placeRow = new QHBoxLayout();
    m_chkCentering = new QCheckBox(tr("\\centering"), floatBox);
    m_chkCentering->setChecked(true);
    m_chkPlaceH = new QCheckBox(QStringLiteral("h"), floatBox); m_chkPlaceH->setChecked(true);
    m_chkPlaceT = new QCheckBox(QStringLiteral("t"), floatBox); m_chkPlaceT->setChecked(true);
    m_chkPlaceB = new QCheckBox(QStringLiteral("b"), floatBox);
    m_chkPlaceP = new QCheckBox(QStringLiteral("p"), floatBox);
    m_wrapSideCombo = new QComboBox(floatBox);
    m_wrapSideCombo->addItem(tr("Wrap Right (r)"), QStringLiteral("r"));
    m_wrapSideCombo->addItem(tr("Wrap Left (l)"), QStringLiteral("l"));
    m_wrapSideCombo->setEnabled(false);
    m_wrapWidthEdit = new QLineEdit(QStringLiteral("0.45\\textwidth"), floatBox);
    m_wrapWidthEdit->setMaximumWidth(100);
    m_wrapWidthEdit->setEnabled(false);

    placeRow->addWidget(m_chkCentering);
    placeRow->addWidget(m_chkPlaceH);
    placeRow->addWidget(m_chkPlaceT);
    placeRow->addWidget(m_chkPlaceB);
    placeRow->addWidget(m_chkPlaceP);
    placeRow->addWidget(m_wrapSideCombo);
    placeRow->addWidget(m_wrapWidthEdit);

    m_captionEdit = new QLineEdit(floatBox);
    m_captionEdit->setPlaceholderText(tr("Figure caption..."));

    auto *metaRow = new QHBoxLayout();
    m_shortCaptionEdit = new QLineEdit(floatBox);
    m_shortCaptionEdit->setPlaceholderText(tr("Optional short caption for LoF..."));
    m_captionPosCombo = new QComboBox(floatBox);
    m_captionPosCombo->addItem(tr("Caption Below"), QStringLiteral("below"));
    m_captionPosCombo->addItem(tr("Caption Above"), QStringLiteral("above"));
    m_labelEdit = new QLineEdit(QStringLiteral("fig:"), floatBox);
    m_labelEdit->setMaximumWidth(135);
    metaRow->addWidget(m_shortCaptionEdit, 1);
    metaRow->addWidget(m_captionPosCombo);
    metaRow->addWidget(new QLabel(tr("Label:")));
    metaRow->addWidget(m_labelEdit);

    floatForm->addRow(tr("Placement:"), placeRow);
    floatForm->addRow(tr("Caption:"), m_captionEdit);
    floatForm->addRow(tr("Short / Label:"), metaRow);

    // Subfigures panel
    m_subfigBox = new QGroupBox(tr("Subfigure Panels (subcaption)"), leftPane);
    auto *subLayout = new QVBoxLayout(m_subfigBox);
    auto *subBar = new QHBoxLayout();
    auto *btnAddSub = new QPushButton(tr("+ Add Panel (Ctrl+Shift+A)"), m_subfigBox);
    auto *btnRemSub = new QPushButton(tr("- Remove Panel"), m_subfigBox);
    m_subfigColsSpin = new QSpinBox(m_subfigBox);
    m_subfigColsSpin->setRange(1, 4);
    m_subfigColsSpin->setValue(2);
    subBar->addWidget(btnAddSub);
    subBar->addWidget(btnRemSub);
    subBar->addStretch();
    subBar->addWidget(new QLabel(tr("Panels per row:")));
    subBar->addWidget(m_subfigColsSpin);

    m_subfigTable = new QTableWidget(0, 4, m_subfigBox);
    m_subfigTable->setHorizontalHeaderLabels({tr("Image Path"), tr("Width"), tr("Subcaption"), tr("Sublabel")});
    m_subfigTable->verticalHeader()->hide();
    m_subfigTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_subfigTable->setColumnWidth(1, 100);
    m_subfigTable->setColumnWidth(2, 120);
    m_subfigTable->setColumnWidth(3, 95);

    subLayout->addLayout(subBar);
    subLayout->addWidget(m_subfigTable, 1);
    m_subfigBox->hide();

    leftLayout->addWidget(srcBox);
    leftLayout->addWidget(geomBox);
    leftLayout->addWidget(floatBox);
    leftLayout->addWidget(m_subfigBox, 1);
    leftLayout->addStretch();

    // --- Right: Visual Preview + Code Preview ---
    auto *rightSplit = new QSplitter(Qt::Vertical, mainSplit);
    rightSplit->setChildrenCollapsible(false);

    m_previewTabs = new QTabWidget(rightSplit);
    m_instantCanvas = new FigurePreviewCanvas(this, m_previewTabs);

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
    mainSplit->setStretchFactor(0, 1);
    mainSplit->setStretchFactor(1, 1);

    auto *bottomRow = new QHBoxLayout();
    m_pkgHintLabel = new QLabel(this);
    m_chkAddPackages = new QCheckBox(tr("Ensure required \\usepackage in preamble"), this);
    m_chkAddPackages->setChecked(true);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto *btnInsert = buttons->addButton(tr("Insert Figure (Ctrl+Enter)"), QDialogButtonBox::AcceptRole);
    btnInsert->setDefault(true);

    bottomRow->addWidget(m_pkgHintLabel, 1);
    bottomRow->addWidget(m_chkAddPackages);
    bottomRow->addWidget(buttons);

    root->addWidget(mainSplit, 1);
    root->addLayout(bottomRow);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(btnCopyCode, &QPushButton::clicked, this, &LtxFigureWizardDialog::onCopyCode);
    connect(m_btnCompilePdf, &QPushButton::clicked, this, &LtxFigureWizardDialog::compileRealPdfPreview);

    connect(btnBrowse, &QPushButton::clicked, this, &LtxFigureWizardDialog::onBrowseMainImage);
    connect(btnAddSub, &QPushButton::clicked, this, &LtxFigureWizardDialog::onAddSubfigure);
    connect(btnRemSub, &QPushButton::clicked, this, &LtxFigureWizardDialog::onRemoveSubfigure);

    connect(m_existingImagesCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        const QString p = m_existingImagesCombo->itemData(idx).toString();
        if (!p.isEmpty()) {
            m_imagePathEdit->setText(p);
        }
    });
    connect(m_imagePathEdit, &QLineEdit::textChanged, this, [this](const QString &path) {
        loadImageMetadata(path.trimmed());
        rebuildPreview();
    });
    connect(m_floatModeCombo, &QComboBox::currentIndexChanged, this, [this]() {
        const QString mode = m_floatModeCombo->currentData().toString();
        const bool isWrap = (mode == QLatin1String("wrapfigure"));
        const bool isSub = (mode == QLatin1String("subfigures"));
        m_wrapSideCombo->setEnabled(isWrap);
        m_wrapWidthEdit->setEnabled(isWrap);
        m_subfigBox->setVisible(isSub);
        if (isSub && m_subfigTable->rowCount() == 0) {
            onAddSubfigure();
            onAddSubfigure();
        }
        rebuildPreview();
    });

    connect(m_chkUseTrim, &QCheckBox::toggled, this, [this](bool on) {
        m_trimEdit->setEnabled(on);
        rebuildPreview();
    });

    auto hook = [this]() { rebuildPreview(); };
    connect(m_sizeValueSpin, &QDoubleSpinBox::valueChanged, this, hook);
    connect(m_sizeModeCombo, &QComboBox::currentIndexChanged, this, hook);
    connect(m_angleSpin, &QSpinBox::valueChanged, this, hook);
    connect(m_chkKeepAspect, &QCheckBox::toggled, this, hook);
    connect(m_chkFbox, &QCheckBox::toggled, this, hook);
    connect(m_trimEdit, &QLineEdit::textChanged, this, hook);
    connect(m_chkCopyToFigures, &QCheckBox::toggled, this, hook);
    connect(m_figuresFolderEdit, &QLineEdit::textChanged, this, hook);
    connect(m_chkCentering, &QCheckBox::toggled, this, hook);
    connect(m_chkPlaceH, &QCheckBox::toggled, this, hook);
    connect(m_chkPlaceT, &QCheckBox::toggled, this, hook);
    connect(m_chkPlaceB, &QCheckBox::toggled, this, hook);
    connect(m_chkPlaceP, &QCheckBox::toggled, this, hook);
    connect(m_wrapSideCombo, &QComboBox::currentIndexChanged, this, hook);
    connect(m_wrapWidthEdit, &QLineEdit::textChanged, this, hook);
    connect(m_captionEdit, &QLineEdit::textChanged, this, hook);
    connect(m_shortCaptionEdit, &QLineEdit::textChanged, this, hook);
    connect(m_captionPosCombo, &QComboBox::currentIndexChanged, this, hook);
    connect(m_labelEdit, &QLineEdit::textChanged, this, hook);
    connect(m_subfigColsSpin, &QSpinBox::valueChanged, this, hook);
    connect(m_subfigTable, &QTableWidget::cellChanged, this, hook);
}

void LtxFigureWizardDialog::setupShortcuts()
{
    auto addSc = [this](const QKeySequence &seq, auto fn) {
        auto *sc = new QShortcut(seq, this);
        connect(sc, &QShortcut::activated, this, fn);
    };
    addSc(QKeySequence(Qt::CTRL | Qt::Key_Return), [this]() { accept(); });
    addSc(QKeySequence(Qt::Key_F5), [this]() { compileRealPdfPreview(); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_O), [this]() { onBrowseMainImage(); });
    addSc(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A), [this]() { onAddSubfigure(); });
    addSc(QKeySequence(Qt::CTRL | Qt::Key_R), [this]() {
        m_angleSpin->setValue((m_angleSpin->value() + 90) % 360);
    });
}

void LtxFigureWizardDialog::loadImageMetadata(const QString &absPath)
{
    m_previewImage = QImage();
    m_naturalImageSize = QSize();
    if (absPath.isEmpty() || !QFileInfo::exists(absPath)) {
        m_imageInfoLabel->setText(tr("File not on disk yet (path used verbatim)"));
        return;
    }

    if (QFileInfo(absPath).suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0) {
        QPdfDocument pdf;
        if (pdf.load(absPath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
            const QSizeF pt = pdf.pagePointSize(0);
            m_naturalImageSize = pt.toSize();
            m_previewImage = pdf.render(0, QSize(360, qMax(120, qRound(360.0 * pt.height() / qMax(1.0, pt.width())))));
            m_imageInfoLabel->setText(tr("PDF: %1 × %2 pt (%3 pages)")
                .arg(pt.width(), 0, 'f', 0)
                .arg(pt.height(), 0, 'f', 0)
                .arg(pdf.pageCount()));
            return;
        }
    }

    QImageReader reader(absPath);
    m_naturalImageSize = reader.size();
    m_previewImage = reader.read();
    if (!m_previewImage.isNull()) {
        m_imageInfoLabel->setText(tr("%1 × %2 px (%3)")
            .arg(m_naturalImageSize.width())
            .arg(m_naturalImageSize.height())
            .arg(QFileInfo(absPath).suffix().toUpper()));
    } else {
        m_imageInfoLabel->setText(tr("Preview unavailable for %1").arg(QFileInfo(absPath).fileName()));
    }
}

QString LtxFigureWizardDialog::resolveLatexPathForImage(const QString &rawPath) const
{
    const QString cleaned = rawPath.trimmed();
    if (cleaned.isEmpty()) {
        return QString();
    }

    const QFileInfo fi(cleaned);
    if (!fi.isAbsolute()) {
        return cleaned;
    }

    const QString abs = QDir::cleanPath(fi.absoluteFilePath());
    if (!m_projectDir.isEmpty()) {
        const QString cleanProj = QDir::cleanPath(m_projectDir);
        if (abs.startsWith(cleanProj + QLatin1Char('/'))) {
            return QDir(m_currentDocDir).relativeFilePath(abs);
        }

        if (m_chkCopyToFigures->isChecked()) {
            const QString sub = m_figuresFolderEdit->text().trimmed().isEmpty()
            ? QStringLiteral("figures")
            : m_figuresFolderEdit->text().trimmed();
            const QString destAbs = QDir(QDir(cleanProj).filePath(sub)).filePath(fi.fileName());
            return QDir(m_currentDocDir).relativeFilePath(destAbs);
        }
    }
    return abs;
}

void LtxFigureWizardDialog::onBrowseMainImage()
{
    const QString startDir = m_projectDir.isEmpty() ? QDir::homePath() : m_projectDir;
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Select Figure / Image"), startDir,
        tr("Images & Vector Graphics (*.png *.jpg *.jpeg *.pdf *.svg *.eps);;All Files (*)"));

    if (!file.isEmpty()) {
        m_imagePathEdit->setText(file);
    }
}

void LtxFigureWizardDialog::onAddSubfigure()
{
    const int r = m_subfigTable->rowCount();
    m_subfigTable->blockSignals(true);
    m_subfigTable->insertRow(r);
    m_subfigTable->setItem(r, 0, new QTableWidgetItem(m_imagePathEdit->text().trimmed()));
    m_subfigTable->setItem(r, 1, new QTableWidgetItem(QStringLiteral("0.48\\textwidth")));
    m_subfigTable->setItem(r, 2, new QTableWidgetItem(tr("Subfigure %1").arg(r + 1)));
    m_subfigTable->setItem(r, 3, new QTableWidgetItem(QStringLiteral("fig:sub%1").arg(r + 1)));
    m_subfigTable->blockSignals(false);
    rebuildPreview();
}

void LtxFigureWizardDialog::onRemoveSubfigure()
{
    if (m_subfigTable->rowCount() <= 0) return;
    const int r = qMax(0, m_subfigTable->currentRow());
    m_subfigTable->blockSignals(true);
    m_subfigTable->removeRow(r);
    m_subfigTable->blockSignals(false);
    rebuildPreview();
}

void LtxFigureWizardDialog::rebuildPreview()
{
    const QString mode = m_floatModeCombo->currentData().toString();
    QSet<QString> pkgs;
    pkgs.insert(QStringLiteral("graphicx"));
    if (mode == QLatin1String("wrapfigure")) pkgs.insert(QStringLiteral("wrapfig"));
    if (mode == QLatin1String("subfigures")) pkgs.insert(QStringLiteral("subcaption"));

    QStringList opts;
    const QString sizeMode = m_sizeModeCombo->currentData().toString();
    const double val = m_sizeValueSpin->value();
    if (sizeMode == QLatin1String("textwidth")) {
        opts << QStringLiteral("width=%1\\textwidth").arg(val, 0, 'f', 2);
    } else if (sizeMode == QLatin1String("linewidth")) {
        opts << QStringLiteral("width=%1\\linewidth").arg(val, 0, 'f', 2);
    } else if (sizeMode == QLatin1String("width_cm")) {
        opts << QStringLiteral("width=%1cm").arg(val, 0, 'f', 2);
    } else if (sizeMode == QLatin1String("height_cm")) {
        opts << QStringLiteral("height=%1cm").arg(val, 0, 'f', 2);
    } else if (sizeMode == QLatin1String("scale")) {
        opts << QStringLiteral("scale=%1").arg(val, 0, 'f', 2);
    }

    if (m_chkKeepAspect->isChecked() && sizeMode != QLatin1String("scale")) {
        opts << QStringLiteral("keepaspectratio");
    }

    if (m_angleSpin->value() != 0) {
        opts << QStringLiteral("angle=%1").arg(m_angleSpin->value());
    }

    if (m_chkUseTrim->isChecked() && !m_trimEdit->text().trimmed().isEmpty()) {
        opts << QStringLiteral("trim={%1}, clip").arg(m_trimEdit->text().trimmed());
    }

    const QString texPath = resolveLatexPathForImage(m_imagePathEdit->text());
    QString incCmd = QStringLiteral("\\includegraphics[%1]{%2}")
        .arg(opts.join(QStringLiteral(", ")),
            texPath.isEmpty() ? QStringLiteral("example-image") : texPath);
    if (m_chkFbox->isChecked()) {
        incCmd = QStringLiteral("\\fbox{%1}").arg(incCmd);
    }

    QString out;
    if (mode == QLatin1String("inline")) {
        out = incCmd;
    } else {
        QString placement;
        if (m_chkPlaceH->isChecked()) placement += QLatin1Char('h');
        if (m_chkPlaceT->isChecked()) placement += QLatin1Char('t');
        if (m_chkPlaceB->isChecked()) placement += QLatin1Char('b');
        if (m_chkPlaceP->isChecked()) placement += QLatin1Char('p');

        if (mode == QLatin1String("wrapfigure")) {
            out += QStringLiteral("\\begin{wrapfigure}{%1}{%2}\n")
            .arg(m_wrapSideCombo->currentData().toString(), m_wrapWidthEdit->text().trimmed());
        } else {
            const QString env = (mode == QLatin1String("figure*")) ? QStringLiteral("figure*") : QStringLiteral("figure");
            out += placement.isEmpty()
                ? QStringLiteral("\\begin{%1}\n").arg(env)
                : QStringLiteral("\\begin{%1}[%2]\n").arg(env, placement);
        }

        if (m_chkCentering->isChecked()) {
            out += QStringLiteral("    \\centering\n");
        }

        const QString capText = m_captionEdit->text().trimmed();
        const QString shortCap = m_shortCaptionEdit->text().trimmed();
        const QString lblText = m_labelEdit->text().trimmed();
        const bool capAbove = (m_captionPosCombo->currentData().toString() == QLatin1String("above"));

        auto emitCaption = [&]() {
            if (!capText.isEmpty()) {
                if (shortCap.isEmpty()) {
                    out += QStringLiteral("    \\caption{%1}\n").arg(capText);
                } else {
                    out += QStringLiteral("    \\caption[%1]{%2}\n").arg(shortCap, capText);
                }
            }

            if (!lblText.isEmpty() && lblText != QLatin1String("fig:")) {
                out += QStringLiteral("    \\label{%1}\n").arg(lblText);
            }
        };

        if (capAbove) emitCaption();

        if (mode == QLatin1String("subfigures")) {
            const int perRow = qMax(1, m_subfigColsSpin->value());
            for (int r = 0; r < m_subfigTable->rowCount(); ++r) {
                const QString pRaw = m_subfigTable->item(r, 0) ? m_subfigTable->item(r, 0)->text() : QString();
                const QString wRaw = m_subfigTable->item(r, 1) ? m_subfigTable->item(r, 1)->text().trimmed() : QStringLiteral("0.48\\textwidth");
                const QString cRaw = m_subfigTable->item(r, 2) ? m_subfigTable->item(r, 2)->text().trimmed() : QString();
                const QString lRaw = m_subfigTable->item(r, 3) ? m_subfigTable->item(r, 3)->text().trimmed() : QString();
                const QString rel = resolveLatexPathForImage(pRaw);

                out += QStringLiteral("    \\begin{subfigure}[b]{%1}\n").arg(wRaw);
                out += QStringLiteral("        \\centering\n");
                out += QStringLiteral("        \\includegraphics[width=\\linewidth]{%1}\n")
                           .arg(rel.isEmpty() ? QStringLiteral("example-image") : rel);
                if (!cRaw.isEmpty()) out += QStringLiteral("        \\caption{%1}\n").arg(cRaw);
                if (!lRaw.isEmpty()) out += QStringLiteral("        \\label{%1}\n").arg(lRaw);
                out += QStringLiteral("    \\end{subfigure}");
                if ((r + 1) % perRow == 0 && r + 1 < m_subfigTable->rowCount()) {
                    out += QStringLiteral("\n    \\par\\medskip\n");
                } else if (r + 1 < m_subfigTable->rowCount()) {
                    out += QStringLiteral("\n    \\hfill\n");
                } else {
                    out += QLatin1Char('\n');
                }
            }
        } else {
            out += QStringLiteral("    ") + incCmd + QLatin1Char('\n');
        }

        if (!capAbove) emitCaption();

        if (mode == QLatin1String("wrapfigure")) out += QStringLiteral("\\end{wrapfigure}");
        else if (mode == QLatin1String("figure*")) out += QStringLiteral("\\end{figure*}");
        else out += QStringLiteral("\\end{figure}");
    }

    m_cachedLatex = out.trimmed();
    m_cachedPackages = pkgs.values();
    m_cachedPackages.sort();

    m_codePreview->setReadOnly(false);
    m_codePreview->setText(m_cachedLatex);
    m_codePreview->setReadOnly(true);

    m_pkgHintLabel->setText(tr("Requires: %1").arg(m_cachedPackages.join(QStringLiteral(", "))));
    m_instantCanvas->update();
}

void LtxFigureWizardDialog::drawInstantFigurePreview(QPainter &painter, const QRect &bounds) const
{
    if (bounds.width() < 60 || bounds.height() < 60) return;

    // Draw schematic page column outline
    painter.setPen(QPen(QColor(0xD0, 0xD5, 0xDD), 1, Qt::DashLine));
    painter.drawRect(bounds);

    const QString capText = m_captionEdit->text().trimmed();
    const bool capAbove = (m_captionPosCombo->currentData().toString() == QLatin1String("above"));
    const int capReserve = capText.isEmpty() ? 0 : 26;

    const QRect imgArea = bounds.adjusted(
        10, capAbove ? (10 + capReserve) : 10,
        -10, capAbove ? -10 : -(10 + capReserve));

    double frac = 0.8;
    if (m_sizeModeCombo->currentData().toString() == QLatin1String("textwidth")
        || m_sizeModeCombo->currentData().toString() == QLatin1String("linewidth")) {
        frac = qBound(0.1, m_sizeValueSpin->value(), 1.0);
    }

    const int targetW = qMax(30, qRound(imgArea.width() * frac));
    const int targetH = qMax(30, imgArea.height());

    QRect box(imgArea.left() + (imgArea.width() - targetW) / 2, imgArea.top(), targetW, targetH);

    if (m_floatModeCombo->currentData().toString() == QLatin1String("subfigures") && m_subfigTable->rowCount() > 0) {
        const int n = m_subfigTable->rowCount();
        const int cols = qMax(1, m_subfigColsSpin->value());
        const int rows = (n + cols - 1) / cols;
        const int cellW = imgArea.width() / cols;
        const int cellH = imgArea.height() / qMax(1, rows);
        for (int i = 0; i < n; ++i) {
            const int r = i / cols;
            const int c = i % cols;
            const QRect cell(imgArea.left() + c * cellW + 4, imgArea.top() + r * cellH + 4, cellW - 8, cellH - 8);
            painter.setPen(QPen(QColor(0x64, 0x74, 0x8B), 1));
            painter.fillRect(cell.adjusted(0, 0, 0, -18), QColor(0xF1, 0xF5, 0xF9));
            painter.drawRect(cell.adjusted(0, 0, 0, -18));
            const QString subCap = m_subfigTable->item(i, 2) ? m_subfigTable->item(i, 2)->text() : QString();
            painter.setPen(Qt::black);
            painter.drawText(QRect(cell.left(), cell.bottom() - 16, cell.width(), 16),
                             Qt::AlignCenter, QStringLiteral("(%1) %2").arg(QChar('a' + i)).arg(subCap));
        }
    } else if (!m_previewImage.isNull()) {
        QTransform trf;
        trf.rotate(-m_angleSpin->value());
        const QImage rotated = (m_angleSpin->value() != 0) ? m_previewImage.transformed(trf, Qt::SmoothTransformation)
            : m_previewImage;
        const QSize scaledSz = rotated.size().scaled(box.size(), Qt::KeepAspectRatio);
        const QRect drawRect(
            box.left() + (box.width() - scaledSz.width()) / 2,
            imgArea.top() + (imgArea.height() - scaledSz.height()) / 2,
            scaledSz.width(), scaledSz.height());
        painter.drawImage(drawRect, rotated);
        if (m_chkFbox->isChecked()) {
            painter.setPen(QPen(Qt::black, 1.5));
            painter.drawRect(drawRect);
        }
    } else {
        const QRect ph(box.left(), imgArea.top() + imgArea.height() / 4, box.width(), qMax(60, imgArea.height() / 2));
        painter.fillRect(ph, QColor(0xF1, 0xF5, 0xF9));
        painter.setPen(QPen(QColor(0x94, 0xA3, 0xB8), 1));
        painter.drawRect(ph);
        painter.drawText(ph, Qt::AlignCenter, tr("Image Preview"));
    }

    if (!capText.isEmpty()) {
        painter.setPen(Qt::black);
        const QRect capRect(bounds.left() + 8,
            capAbove ? bounds.top() + 4 : bounds.bottom() - 24,
            bounds.width() - 16, 20);
        painter.drawText(capRect, Qt::AlignCenter, tr("Figure 1: %1").arg(capText));
    }
}

void LtxFigureWizardDialog::compileRealPdfPreview()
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

    QString body = m_cachedLatex;
    const QString rawImg = m_imagePathEdit->text().trimmed();
    if (!rawImg.isEmpty() && QFileInfo::exists(rawImg)) {
        const QString relImg = resolveLatexPathForImage(rawImg);
        if (!relImg.isEmpty()) {
            body.replace(relImg, QFileInfo(rawImg).absoluteFilePath());
        }
    }

    doc += QStringLiteral("\\begin{document}\n") + body + QStringLiteral("\n\\end{document}\n");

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

void LtxFigureWizardDialog::onCopyCode()
{
    QApplication::clipboard()->setText(m_cachedLatex);
}

/*!
    Returns the generated LaTeX figure snippet.
*/
QString LtxFigureWizardDialog::generatedLatex() const
{
    return m_cachedLatex;
}

/*!
    Returns the sorted list of LaTeX packages required by the generated code.
*/
QStringList LtxFigureWizardDialog::requiredPackages() const
{
    return m_cachedPackages;
}

/*!
    Returns \c true if the user requested missing required packages to be added
    to the document preamble; otherwise returns \c false.
*/
bool LtxFigureWizardDialog::shouldAddPackagesToPreamble() const
{
    return m_chkAddPackages->isChecked();
}

/*!
    Copies any external images referenced by the main image or subfigure rows
    into the configured figures subfolder under the project directory.

    Existing destination files are not overwritten. Returns the list of
    destination paths that were successfully copied.
*/
QStringList LtxFigureWizardDialog::performCopyToProjectFigures()
{
    QStringList copied;
    if (!m_chkCopyToFigures->isChecked() || m_projectDir.isEmpty()) {
        return copied;
    }

    const QString cleanProj = QDir::cleanPath(m_projectDir);
    const QString sub = m_figuresFolderEdit->text().trimmed().isEmpty()
                            ? QStringLiteral("figures")
                            : m_figuresFolderEdit->text().trimmed();
    const QDir destDir(QDir(cleanProj).filePath(sub));

    auto copyOne = [&](const QString &raw) {
        const QFileInfo fi(raw.trimmed());
        if (!fi.exists() || !fi.isAbsolute()) return;
        const QString abs = QDir::cleanPath(fi.absoluteFilePath());
        if (abs.startsWith(cleanProj + QLatin1Char('/'))) return;
        QDir().mkpath(destDir.absolutePath());
        const QString destPath = destDir.filePath(fi.fileName());
        if (!QFileInfo::exists(destPath)) {
            if (QFile::copy(abs, destPath)) {
                copied.append(destPath);
            }
        }
    };

    copyOne(m_imagePathEdit->text());
    for (int r = 0; r < m_subfigTable->rowCount(); ++r) {
        if (auto *it = m_subfigTable->item(r, 0)) {
            copyOne(it->text());
        }
    }

    return copied;
}

LTX_END_NAMESPACE
