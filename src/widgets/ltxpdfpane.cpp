#include <QComboBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPdfPageNavigator>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <widgets/LtxPdfPane>
#include <widgets/LtxPdfView>

LTX_NAMESPACE

/*!
    \class LtxPdfPane
    \inmodule TeXnical
    \brief Combines the build toolbar and \l LtxPdfView preview pane.

    LtxPdfPane provides controls for recompiling, selecting the TeX engine,
    toggling the log drawer, triggering forward SyncTeX navigation, displaying
    the current page ratio, and adjusting PDF zoom while preserving vertical
    scroll position when reloading the same PDF file.
*/

/*!
    \fn void LtxPdfPane::recompileRequested()

    This signal is emitted when the user clicks the Recompile button.
*/

/*!
    \fn void LtxPdfPane::engineChanged(const QString &engine)

    This signal is emitted when the user selects a different TeX \a engine.
*/

/*!
    \fn void LtxPdfPane::logsToggled(bool checked)

    This signal is emitted when the Logs toggle button changes to \a checked.
*/

/*!
    \fn void LtxPdfPane::forwardSyncRequested()

    This signal is emitted when the user clicks the Sync button to jump from
    the editor cursor to the PDF preview.
*/

/*!
    Constructs an LtxPdfPane with the given \a parent and an empty preview
    placeholder.
*/
LtxPdfPane::LtxPdfPane(QWidget *parent)
    : QWidget(parent),
      m_document(new QPdfDocument(this)),
      m_pendingScrollRatio(-1.0)
{
    setObjectName("pdfPane");
    setupUi();
    connectSignals();
}

void LtxPdfPane::setupUi()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // the top toolbar
    QWidget *toolbar = new QWidget(this);
    QHBoxLayout *barLayout = new QHBoxLayout(toolbar);
    barLayout->setContentsMargins(6, 4, 6, 4);
    barLayout->setSpacing(4);

    m_btnRecompile = new QPushButton(tr("Recompile"), toolbar);
    m_btnRecompile->setToolTip(tr("Compile current project"));

    m_engineCombo = new QComboBox(toolbar);
    m_engineCombo->addItems({"pdfLaTeX", "XeLaTeX", "LuaLaTeX", "LaTeX"});
    m_engineCombo->setToolTip(tr("TeX Engine"));

    m_btnLogs = new QPushButton(tr("Logs"), toolbar);
    m_btnLogs->setCheckable(true);
    m_btnLogs->setToolTip(tr("Toggle build logs and errors"));

    m_btnSync = new QPushButton(tr("Sync"), toolbar);
    m_btnSync->setToolTip(tr("Jump from editor cursor to PDF"));

    m_pageLabel = new QLabel(tr("—"), toolbar);
    m_pageLabel->setMinimumWidth(48);
    m_pageLabel->setAlignment(Qt::AlignCenter);

    m_btnZoomOut = new QToolButton(toolbar);
    m_btnZoomOut->setText(tr("-"));
    m_btnZoomOut->setToolTip(tr("Zoom Out"));

    m_btnFitWidth = new QToolButton(toolbar);
    m_btnFitWidth->setText(tr("Fit"));
    m_btnFitWidth->setToolTip(tr("Fit to Width"));

    m_btnZoomIn = new QToolButton(toolbar);
    m_btnZoomIn->setText(tr("+"));
    m_btnZoomIn->setToolTip(tr("Zoom In"));

    barLayout->addWidget(m_btnRecompile);
    barLayout->addWidget(m_engineCombo);
    barLayout->addWidget(m_btnLogs);
    barLayout->addWidget(m_btnSync);
    barLayout->addStretch();
    barLayout->addWidget(m_pageLabel);
    barLayout->addWidget(m_btnZoomOut);
    barLayout->addWidget(m_btnFitWidth);
    barLayout->addWidget(m_btnZoomIn);

    // now the body that is an empty state vs PDF view
    m_stack = new QStackedWidget(this);
    m_emptyLabel = new QLabel(tr("Compile your project to preview the PDF"), m_stack);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setEnabled(false);

    m_pdfView = new LtxPdfView(m_stack);
    m_pdfView->setDocument(m_document);

    m_stack->addWidget(m_emptyLabel);
    m_stack->addWidget(m_pdfView);
    m_stack->setCurrentIndex(0);

    mainLayout->addWidget(toolbar);
    mainLayout->addWidget(m_stack, 1);
}

void LtxPdfPane::connectSignals()
{
    connect(m_btnRecompile, &QPushButton::clicked,
            this, &LtxPdfPane::recompileRequested);
    connect(m_engineCombo, &QComboBox::currentTextChanged,
            this, &LtxPdfPane::engineChanged);
    connect(m_btnLogs, &QPushButton::toggled,
            this, &LtxPdfPane::logsToggled);
    connect(m_btnSync, &QPushButton::clicked,
            this, &LtxPdfPane::forwardSyncRequested);

    connect(m_btnZoomOut, &QToolButton::clicked,
            m_pdfView, &LtxPdfView::zoomOutStep);
    connect(m_btnFitWidth, &QToolButton::clicked,
            m_pdfView, &LtxPdfView::setFitWidth);
    connect(m_btnZoomIn, &QToolButton::clicked,
            m_pdfView, &LtxPdfView::zoomInStep);

    connect(m_document, &QPdfDocument::statusChanged,
            this, &LtxPdfPane::onDocumentStatusChanged);
    connect(m_pdfView->pageNavigator(), &QPdfPageNavigator::currentPageChanged,
            this, &LtxPdfPane::updatePageLabel);
}

/*!
    Loads \a pdfPath into the internal QPdfDocument, or clears the preview if
    the file does not exist. Preserves the current vertical scroll ratio when
    reloading the same document.
*/
void LtxPdfPane::loadPdf(const QString &pdfPath)
{
    if (pdfPath.isEmpty() || !QFileInfo::exists(pdfPath)) {
        clearPdf();
        return;
    }

    // preserve the vert scroll ratio when reloading the same doc
    m_pendingScrollRatio = -1.0;
    if (pdfPath == m_pdfPath && m_document->status() == QPdfDocument::Status::Ready) {
        QScrollBar *vBar = m_pdfView->verticalScrollBar();
        if (vBar && vBar->maximum() > 0) {
            m_pendingScrollRatio = static_cast<qreal>(vBar->value()) / vBar->maximum();
        }
    }

    m_pdfPath = pdfPath;
    m_document->load(m_pdfPath);
}

/*!
    Closes the active PDF document, clears the stored path, switches back to
    the empty placeholder view, and resets the page indicator.
*/
void LtxPdfPane::clearPdf()
{
    m_pdfPath.clear();
    m_pendingScrollRatio = -1.0;
    m_document->close();
    m_stack->setCurrentIndex(0);
    m_pageLabel->setText(tr("—"));
}

/*!
    Returns the path of the currently loaded PDF document, or an empty string
    if none is loaded.
*/
QString LtxPdfPane::pdfPath() const
{
    return m_pdfPath;
}

/*!
    Returns the name of the TeX engine currently selected in the engine combo
    box.
*/
QString LtxPdfPane::selectedEngine() const
{
    return m_engineCombo->currentText();
}

/*!
    Returns the embedded \l LtxPdfView widget.
*/
LtxPdfView *LtxPdfPane::pdfView() const
{
    return m_pdfView;
}

/*!
    Updates the Recompile button text and enabled state according to
    \a compiling.
*/
void LtxPdfPane::setCompiling(bool compiling)
{
    m_isCompiling = compiling;
    m_btnRecompile->setEnabled(m_compileEnabled && !m_isCompiling);
    m_btnRecompile->setText(compiling ? tr("Compiling...") : tr("Recompile"));
}

/*!
    Sets the checked state of the Logs toggle button to \a checked without
    emitting signals.
*/
void LtxPdfPane::setLogsChecked(bool checked)
{
    QSignalBlocker blocker(m_btnLogs);
    m_btnLogs->setChecked(checked);
}

void LtxPdfPane::onDocumentStatusChanged(QPdfDocument::Status status)
{
    if (status == QPdfDocument::Status::Ready) {
        m_stack->setCurrentIndex(1);
        updatePageLabel();

        if (m_pendingScrollRatio >= 0.0) {
            QScrollBar *vBar = m_pdfView->verticalScrollBar();
            if (vBar && vBar->maximum() > 0) {
                vBar->setValue(qRound(m_pendingScrollRatio * vBar->maximum()));
            }
            m_pendingScrollRatio = -1.0;
        }
    } else if (status == QPdfDocument::Status::Error) {
        m_stack->setCurrentIndex(0);
        m_pageLabel->setText(tr("—"));
    }
}

void LtxPdfPane::updatePageLabel()
{
    const int total = m_document->pageCount();
    if (total <= 0) {
        m_pageLabel->setText(tr("—"));
        return;
    }

    const int current = m_pdfView->pageNavigator()->currentPage() + 1;
    m_pageLabel->setText(QString("%1 / %2").arg(current).arg(total));
}

/*!
    Enables or disables the Recompile and Sync buttons based on \a enabled and
    updates the Recompile button tooltip.
*/
void LtxPdfPane::setCompileEnabled(bool enabled)
{
    m_compileEnabled = enabled;
    m_btnRecompile->setEnabled(m_compileEnabled && !m_isCompiling);
    m_btnRecompile->setToolTip(
        enabled ? tr("Compile current project")
            : tr("Set a main .tex file to enable compilation")
    );

    m_btnSync->setEnabled(enabled);
}

/*!
    Selects \a engine in the engine combo box without emitting signals if it
    matches an available entry.
*/
void LtxPdfPane::setSelectedEngine(const QString &engine)
{
    QSignalBlocker blocker(m_engineCombo);
    const int idx = m_engineCombo->findText(engine);
    if (idx >= 0) {
        m_engineCombo->setCurrentIndex(idx);
    }
}

LTX_END_NAMESPACE
