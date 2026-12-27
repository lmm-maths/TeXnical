#include <QtMath>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QGestureEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPdfDocument>
#include <QPdfPageNavigator>
#include <QPdfSelection>
#include <QPinchGesture>
#include <QPolygonF>
#include <QScreen>
#include <QScrollBar>
#include <QScroller>
#include <QScrollerProperties>
#include <QTimer>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <editor/LtxColorScheme>
#include <widgets/LtxPdfView>

LTX_NAMESPACE

namespace {

bool isWordChar(QChar ch)
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-');
}

}

/*!
    \class LtxPdfView
    \inmodule TeXnical
    \brief Extends QPdfView with text selection, SyncTeX support, and gesture scrolling.

    LtxPdfView adds multi-page mouse and touch text selection (including
    Android/Edge-style selection handles), word and line selection via double-
    and triple-click/tap, inverse SyncTeX navigation via \c Ctrl+click or the
    context menu, animated forward-sync highlight flashes, smooth anchor-based
    pinch and \c Ctrl+wheel zooming, kinetic touch scrolling via QScroller, and
    trackpad inertial scrolling.
*/

/*!
    \fn void LtxPdfView::inverseSyncRequested(int page0, const QPointF &pdfPt)

    This signal is emitted when the user triggers inverse SyncTeX navigation
    (via \c Ctrl+click or the context menu) at \a pdfPt on 0-based page
    \a page0.
*/

/*!
    Constructs an LtxPdfView with the given \a parent, defaulting to multi-page
    fit-to-width mode with pinch gestures, touch scrolling, trackpad inertia,
    and forward-sync flash animation configured.
*/
LtxPdfView::LtxPdfView(QWidget *parent)
    : QPdfView(parent)
{
    setObjectName("pdfView");
    setPageMode(QPdfView::PageMode::MultiPage);
    setZoomMode(QPdfView::ZoomMode::FitToWidth);
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);

    viewport()->setAttribute(Qt::WA_AcceptTouchEvents, true);
    viewport()->grabGesture(Qt::PinchGesture);

    QScroller::grabGesture(viewport(), QScroller::TouchGesture);
    QScroller *scroller = QScroller::scroller(viewport());
    QScrollerProperties props = scroller->scrollerProperties();
    props.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy,
        QScrollerProperties::OvershootAlwaysOff);
    props.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy,
        QScrollerProperties::OvershootAlwaysOff);
    scroller->setScrollerProperties(props);

    m_flashAnim = new QVariantAnimation(this);
    m_flashAnim->setDuration(1100);
    m_flashAnim->setStartValue(0.0);
    m_flashAnim->setKeyValueAt(0.12, 1.0);
    m_flashAnim->setKeyValueAt(0.45, 0.85);
    m_flashAnim->setEndValue(0.0);
    m_flashAnim->setEasingCurve(QEasingCurve::OutCubic);

    connect(m_flashAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_flashOpacity = v.toReal();
        viewport()->update();
    });

    connect(m_flashAnim, &QVariantAnimation::finished, this, [this]() {
        m_flashPage = -1;
        m_flashOpacity = 0.0;
        viewport()->update();
    });

    m_longPressTimer = new QTimer(this);
    m_longPressTimer->setSingleShot(true);
    m_longPressTimer->setInterval(550);
    connect(m_longPressTimer, &QTimer::timeout, this, &LtxPdfView::onTouchLongPress);

    m_autoScrollTimer = new QTimer(this);
    m_autoScrollTimer->setInterval(30);
    connect(m_autoScrollTimer, &QTimer::timeout, this, &LtxPdfView::onAutoScrollTick);

    m_trackpadIdleTimer = new QTimer(this);
    m_trackpadIdleTimer->setSingleShot(true);
    m_trackpadIdleTimer->setInterval(45);
    connect(m_trackpadIdleTimer, &QTimer::timeout, this, &LtxPdfView::onTrackpadIdle);

    m_inertiaTimer = new QTimer(this);
    m_inertiaTimer->setInterval(16);
    connect(m_inertiaTimer, &QTimer::timeout, this, &LtxPdfView::onInertiaTick);
}

/*!
    Switches to custom zoom mode and increases the zoom factor by 15%, clamped
    at 400%.
*/
void LtxPdfView::zoomInStep()
{
    setZoomMode(QPdfView::ZoomMode::Custom);
    setZoomFactor(qMin(4.0, zoomFactor() * 1.15));
}

/*!
    Switches to custom zoom mode and decreases the zoom factor by 15%, clamped
    at 25%.
*/
void LtxPdfView::zoomOutStep()
{
    setZoomMode(QPdfView::ZoomMode::Custom);
    setZoomFactor(qMax(0.25, zoomFactor() / 1.15));
}

/*!
    Sets the zoom mode to \c QPdfView::ZoomMode::FitToWidth.
*/
void LtxPdfView::setFitWidth()
{
    setZoomMode(QPdfView::ZoomMode::FitToWidth);
}

/*!
    Sets the zoom mode to \c QPdfView::ZoomMode::FitInView.
*/
void LtxPdfView::setFitPage()
{
    setZoomMode(QPdfView::ZoomMode::FitInView);
}

/*!
    Navigates to \a pdfPoint on 0-based page \a page0 if valid for the active
    document.
*/
void LtxPdfView::jumpToPdfLocation(int page0, const QPointF &pdfPoint)
{
    QPdfDocument *doc = document();

    if (!doc || page0 < 0 || page0 >= doc->pageCount()) {
        return;
    }

    pageNavigator()->jump(page0, pdfPoint);
}

/*!
    Animates a fading highlight rectangle over \a pdfRect on 0-based page
    \a page0 to indicate a forward SyncTeX jump target.
*/
void LtxPdfView::flashHighlight(int page0, const QRectF &pdfRect)
{
    QPdfDocument *doc = document();

    if (!doc || page0 < 0 || page0 >= doc->pageCount() || pdfRect.isEmpty()) {
        return;
    }

    m_flashPage = page0;
    m_flashPdfRect = pdfRect;
    m_flashAnim->stop();
    m_flashAnim->start();
}

/*!
    Converts the center of the viewport to PDF coordinates, storing the 0-based
    page index in \a outPage0 and point in \a outPdfPoint. Returns \c true on
    success; otherwise returns \c false.
*/
bool LtxPdfView::currentCenterPdfLocation(int &outPage0, QPointF &outPdfPoint) const
{
    return viewportPointToPdf(viewport()->rect().center(), outPage0, outPdfPoint);
}

/*!
    Returns \c true if any PDF text is currently selected; otherwise returns
    \c false.
*/
bool LtxPdfView::hasSelection() const
{
    return !m_selections.isEmpty();
}

/*!
    Returns the currently selected text joined across pages in page order with
    newline separators, or an empty string if nothing is selected.
*/
QString LtxPdfView::selectedText() const
{
    if (m_selections.isEmpty()) {
        return {};
    }

    QList<int> pages = m_selections.keys();
    std::sort(pages.begin(), pages.end());

    QStringList parts;
    parts.reserve(pages.size());
    for (int p : std::as_const(pages)) {
        const QString &txt = m_selections.value(p).text;
        if (!txt.isEmpty()) {
            parts.append(txt);
        }
    }
    return parts.join(QLatin1Char('\n'));
}

/*!
    Selects all text on every page of the active PDF document when ready.
*/
void LtxPdfView::selectAllText()
{
    ensureDocumentBound();
    QPdfDocument *doc = document();
    if (!doc || doc->status() != QPdfDocument::Status::Ready || doc->pageCount() <= 0) {
        return;
    }

    m_selections.clear();

    for (int p = 0; p < doc->pageCount(); ++p) {
        const PageSelection sel = fromPdfSelection(doc->getAllText(p));
        if (sel.isValid()) {
            m_selections.insert(p, sel);
        }
    }

    viewport()->update();
}

/*!
    Copies the currently selected text to the system clipboard if non-empty.
*/
void LtxPdfView::copySelection()
{
    const QString text = selectedText();
    if (!text.isEmpty()) {
        QGuiApplication::clipboard()->setText(text, QClipboard::Clipboard);
    }
}

/*!
    Clears the current text selection and hides any visible touch selection
    handles.
*/
void LtxPdfView::clearSelection()
{
    if (m_selections.isEmpty()) {
        return;
    }

    m_showTouchHandles = false;
    m_selections.clear();
    viewport()->update();
}

/*!
    It captures the current viewport anchor; this is helpful when we want to
    restore the PDF position

    \sa restoreViewportAnchor()
*/
LtxPdfView::PdfViewportAnchor LtxPdfView::captureViewportAnchor() const
{
    PdfViewportAnchor anchor;
    QPdfDocument *doc = document();
    if (!doc || doc->status() != QPdfDocument::Status::Ready || doc->pageCount() <= 0) {
        return anchor;
    }

    int page0 = 0;
    QPointF pdfPt;
    if (viewportPointToPdf(QPoint(viewport()->width() / 2, 0), page0, pdfPt)) {
        anchor.valid = true;
        anchor.page0 = page0;
        anchor.pdfPoint = pdfPt;
    } else {
        anchor.valid = true;
        anchor.page0 = qBound(0, pageNavigator()->currentPage(), doc->pageCount() - 1);
    }

    anchor.horizScroll = horizontalScrollBar() ? horizontalScrollBar()->value() : 0;
    anchor.vertScroll = verticalScrollBar() ? verticalScrollBar()->value() : 0;
    return anchor;
}

/*!
    It restores the previously captured viewport anchor via \a anchor.

    \sa captureViewportAnchor()
*/
void LtxPdfView::restoreViewportAnchor(const PdfViewportAnchor &anchor)
{
    QPdfDocument *doc = document();
    if (!anchor.valid || !doc || doc->status() != QPdfDocument::Status::Ready || doc->pageCount() <= 0) {
        return;
    }

    const int pageCount = doc->pageCount();
    const bool exceeded = (anchor.page0 >= pageCount);
    const int targetPage = exceeded ? (pageCount - 1) : qMax(0, anchor.page0);
    const QPointF targetPdfPt = exceeded ? QPointF(0.0, 0.0) : anchor.pdfPoint;

    if (pageMode() == QPdfView::PageMode::SinglePage) {
        pageNavigator()->jump(targetPage, QPointF(0.0, 0.0));
        if (!exceeded) {
            if (QScrollBar *vBar = verticalScrollBar()) {
                vBar->setValue(qBound(vBar->minimum(), anchor.vertScroll, vBar->maximum()));
            }
        }
    } else {
        const QMargins margins = documentMargins();
        qreal docY = margins.top();
        for (int p = 0; p < targetPage; ++p) {
            docY += doc->pagePointSize(p).height() * effectiveScaleForPage(p) + pageSpacing();
        }

        const qreal pageH = doc->pagePointSize(targetPage).height();
        docY += qBound<qreal>(0.0, targetPdfPt.y(), pageH) * effectiveScaleForPage(targetPage);

        if (QScrollBar *vBar = verticalScrollBar()) {
            vBar->setValue(qBound(vBar->minimum(), qRound(docY), vBar->maximum()));
        }
    }

    if (!exceeded) {
        if (QScrollBar *hBar = horizontalScrollBar()) {
            hBar->setValue(qBound(hBar->minimum(), anchor.horizScroll, hBar->maximum()));
        }
    }
}

void LtxPdfView::ensureDocumentBound()
{
    QPdfDocument *doc = document();
    if (m_boundDoc == doc) {
        return;
    }

    if (m_boundDoc) {
        disconnect(m_boundDoc, &QPdfDocument::statusChanged,
            this, &LtxPdfView::onDocumentStatusChanged);
    }

    m_boundDoc = doc;
    m_selections.clear();
    m_pageTextCache.clear();

    if (m_boundDoc) {
        connect(m_boundDoc, &QPdfDocument::statusChanged,
            this, &LtxPdfView::onDocumentStatusChanged);
    }
}

void LtxPdfView::onDocumentStatusChanged()
{
    m_selections.clear();
    m_pageTextCache.clear();
    viewport()->update();
}

qreal LtxPdfView::effectiveScaleForPage(int page0) const
{
    QPdfDocument *doc = document();
    if (!doc || page0 < 0 || page0 >= doc->pageCount()) {
        return 1.0;
    }

    const QSizeF ptSize = doc->pagePointSize(page0);
    if (ptSize.isEmpty()) {
        return 1.0;
    }

    const QMargins margins = documentMargins();
    const qreal availW = qMax<qreal>(1.0, viewport()->width() - margins.left() - margins.right());
    const qreal availH = qMax<qreal>(1.0, viewport()->height() - margins.top() - margins.bottom());

    if (zoomMode() == QPdfView::ZoomMode::FitToWidth) {
        return availW / ptSize.width();
    }

    if (zoomMode() == QPdfView::ZoomMode::FitInView) {
        return qMin(availW / ptSize.width(), availH / ptSize.height());
    }

    const qreal dpi = screen() ? screen()->logicalDotsPerInch() : 96.0;
    return zoomFactor() * (dpi / 72.0);
}

LtxPdfView::PageGeometry LtxPdfView::pageGeometry(int page0) const
{
    PageGeometry geom;
    QPdfDocument *doc = document();
    if (!doc || doc->status() != QPdfDocument::Status::Ready || page0 < 0 || page0 >= doc->pageCount()) {
        return geom;
    }

    const QMargins margins = documentMargins();
    const int scrollX = horizontalScrollBar() ? horizontalScrollBar()->value() : 0;
    const int scrollY = verticalScrollBar() ? verticalScrollBar()->value() : 0;

    if (pageMode() == QPdfView::PageMode::SinglePage) {
        if (page0 != pageNavigator()->currentPage()) {
            return geom;
        }

        const qreal scale = effectiveScaleForPage(page0);
        const QSizeF pxSize = doc->pagePointSize(page0) * scale;
        const qreal left = margins.left() + qMax<qreal>(0.0, (viewport()->width() - margins.left() - margins.right() - pxSize.width()) / 2.0);
        const qreal top = margins.top() + qMax<qreal>(0.0, (viewport()->height() - margins.top() - margins.bottom() - pxSize.height()) / 2.0);

        geom.scale = scale;
        geom.pixelSize = pxSize;
        geom.topLeftViewport = QPointF(left - scrollX, top - scrollY);
        geom.valid = true;
        return geom;
    }

    qreal curY = margins.top();
    for (int p = 0; p < page0; ++p) {
        curY += doc->pagePointSize(p).height() * effectiveScaleForPage(p) + pageSpacing();
    }

    const qreal scale = effectiveScaleForPage(page0);
    const QSizeF pxSize = doc->pagePointSize(page0) * scale;
    const qreal left = margins.left() + qMax<qreal>(0.0, (viewport()->width() - margins.left() - margins.right() - pxSize.width()) / 2.0);

    geom.scale = scale;
    geom.pixelSize = pxSize;
    geom.topLeftViewport = QPointF(left - scrollX, curY - scrollY);
    geom.valid = true;
    return geom;
}

bool LtxPdfView::viewportPointToPdf(const QPoint &pos, int &outPage0, QPointF &outPdfPoint) const
{
    QPdfDocument *doc = document();
    if (!doc || doc->status() != QPdfDocument::Status::Ready || doc->pageCount() <= 0) {
        return false;
    }

    if (pageMode() == QPdfView::PageMode::SinglePage) {
        const int page = pageNavigator()->currentPage();
        const PageGeometry geom = pageGeometry(page);

        if (!geom.valid) {
            return false;
        }

        const QSizeF ptSize = doc->pagePointSize(page);
        outPage0 = page;
        outPdfPoint = QPointF(
            qBound<qreal>(0.0, (pos.x() - geom.topLeftViewport.x()) / geom.scale, ptSize.width()),
            qBound<qreal>(0.0, (pos.y() - geom.topLeftViewport.y()) / geom.scale, ptSize.height()));
        return true;
    }

    const QMargins margins = documentMargins();
    const int scrollY = verticalScrollBar() ? verticalScrollBar()->value() : 0;
    const qreal docY = pos.y() + scrollY;

    qreal curY = margins.top();
    for (int p = 0; p < doc->pageCount(); ++p) {
        const qreal scale = effectiveScaleForPage(p);
        const QSizeF pxSize = doc->pagePointSize(p) * scale;
        if (docY <= curY + pxSize.height() || p == doc->pageCount() - 1) {
            const PageGeometry geom = pageGeometry(p);
            const QSizeF ptSize = doc->pagePointSize(p);
            outPage0 = p;
            outPdfPoint = QPointF(
                qBound<qreal>(0.0, (pos.x() - geom.topLeftViewport.x()) / geom.scale, ptSize.width()),
                qBound<qreal>(0.0, (pos.y() - geom.topLeftViewport.y()) / geom.scale, ptSize.height()));

            return true;
        }

        curY += pxSize.height() + pageSpacing();
    }

    return false;
}

QRectF LtxPdfView::pdfRectToViewport(int page0, const QRectF &pdfRect) const
{
    const PageGeometry geom = pageGeometry(page0);
    if (!geom.valid) {
        return {};
    }

    return QRectF(
        geom.topLeftViewport.x() + pdfRect.x() * geom.scale,
        geom.topLeftViewport.y() + pdfRect.y() * geom.scale,
        pdfRect.width() * geom.scale,
        pdfRect.height() * geom.scale
    );
}

QPolygonF LtxPdfView::pdfPolygonToViewport(int page0, const QPolygonF &pdfPoly) const
{
    const PageGeometry geom = pageGeometry(page0);
    if (!geom.valid) {
        return {};
    }

    QPolygonF out;
    out.reserve(pdfPoly.size());
    for (const QPointF &pt : pdfPoly) {
        out.append(QPointF(
            geom.topLeftViewport.x() + pt.x() * geom.scale,
            geom.topLeftViewport.y() + pt.y() * geom.scale));
    }
    return out;
}

const QString &LtxPdfView::cachedPageText(int page0)
{
    auto it = m_pageTextCache.constFind(page0);
    if (it != m_pageTextCache.constEnd()) {
        return it.value();
    }
    QPdfDocument *doc = document();
    QString text = (doc && page0 >= 0 && page0 < doc->pageCount())
        ? doc->getAllText(page0).text()
        : QString();
    return m_pageTextCache.insert(page0, text).value();
}

LtxPdfView::PageSelection LtxPdfView::fromPdfSelection(const QPdfSelection &sel)
{
    PageSelection out;

    if (sel.isValid()) {
        out.text = sel.text();
        out.bounds = sel.bounds();
        out.startIndex = sel.startIndex();
        out.endIndex = sel.endIndex();
    }

    return out;
}

LtxPdfView::PageSelection LtxPdfView::probeCharAt(int page0, const QPointF &pdfPt) const
{
    QPdfDocument *doc = document();
    if (!doc || page0 < 0 || page0 >= doc->pageCount()) {
        return {};
    }

    const QPdfSelection exact = doc->getSelection(page0, pdfPt, pdfPt);
    if (exact.isValid() && exact.startIndex() >= 0) {
        return fromPdfSelection(exact);
    }

    const QPointF delta(1.5, 1.5);
    return fromPdfSelection(doc->getSelection(page0, pdfPt - delta, pdfPt + delta));
}

void LtxPdfView::selectBetween(int pageA, const QPointF &ptA, int pageB, const QPointF &ptB)
{
    QPdfDocument *doc = document();
    if (!doc || pageA < 0 || pageB < 0) {
        return;
    }

    m_selections.clear();

    if (pageA == pageB) {
        const PageSelection sel = fromPdfSelection(doc->getSelection(pageA, ptA, ptB));

        if (sel.isValid()) {
            m_selections.insert(pageA, sel);
        }

        viewport()->update();
        return;
    }

    int startPage = pageA;
    QPointF startPt = ptA;
    int endPage = pageB;
    QPointF endPt = ptB;
    if (endPage < startPage) {
        std::swap(startPage, endPage);
        std::swap(startPt, endPt);
    }

    const PageSelection startProbe = probeCharAt(startPage, startPt);
    if (startProbe.isValid() && startProbe.startIndex >= 0) {
        const int totalLen = cachedPageText(startPage).size();
        const int len = qMax(0, totalLen - startProbe.startIndex);
        const PageSelection firstSel = fromPdfSelection(
            doc->getSelectionAtIndex(startPage, startProbe.startIndex, len));
        if (firstSel.isValid()) {
            m_selections.insert(startPage, firstSel);
        }
    } else {
        const QSizeF pageSz = doc->pagePointSize(startPage);
        const PageSelection firstSel = fromPdfSelection(
            doc->getSelection(startPage, startPt, QPointF(pageSz.width(), pageSz.height())));
        if (firstSel.isValid()) {
            m_selections.insert(startPage, firstSel);
        }
    }

    for (int p = startPage + 1; p < endPage; ++p) {
        const PageSelection midSel = fromPdfSelection(doc->getAllText(p));
        if (midSel.isValid()) {
            m_selections.insert(p, midSel);
        }
    }

    const PageSelection endProbe = probeCharAt(endPage, endPt);
    if (endProbe.isValid() && endProbe.endIndex >= 0) {
        const PageSelection lastSel = fromPdfSelection(
            doc->getSelectionAtIndex(endPage, 0, endProbe.endIndex));
        if (lastSel.isValid()) {
            m_selections.insert(endPage, lastSel);
        }
    } else {
        const PageSelection lastSel = fromPdfSelection(
            doc->getSelection(endPage, QPointF(0.0, 0.0), endPt));
        if (lastSel.isValid()) {
            m_selections.insert(endPage, lastSel);
        }
    }

    viewport()->update();
}

void LtxPdfView::updateDragSelection(const QPoint &viewportPos)
{
    int curPage = -1;
    QPointF curPt;
    if (viewportPointToPdf(viewportPos, curPage, curPt)) {
        selectBetween(m_anchorPage, m_anchorPdfPt, curPage, curPt);
    }
}

void LtxPdfView::stopTrackpadInertia()
{
    m_trackpadIdleTimer->stop();
    m_inertiaTimer->stop();
    m_trackpadVelX = 0.0;
    m_trackpadVelY = 0.0;
}

void LtxPdfView::onTrackpadIdle()
{
    if (qAbs(m_trackpadVelX) > 0.3 || qAbs(m_trackpadVelY) > 0.3) {
        if (!m_inertiaTimer->isActive()) {
            m_inertiaTimer->start();
        }
    } else {
        stopTrackpadInertia();
    }
}

void LtxPdfView::onInertiaTick()
{
    if (QScrollBar *hBar = horizontalScrollBar()) {
        hBar->setValue(hBar->value() - qRound(m_trackpadVelX));
    }

    if (QScrollBar *vBar = verticalScrollBar()) {
        vBar->setValue(vBar->value() - qRound(m_trackpadVelY));
    }

    m_trackpadVelX *= 0.91;
    m_trackpadVelY *= 0.91;

    if (qAbs(m_trackpadVelX) < 0.15 && qAbs(m_trackpadVelY) < 0.15) {
        stopTrackpadInertia();
    }
}

bool LtxPdfView::selectionHandleCenters(QPointF &outStart, QPointF &outEnd) const
{
    if (m_selections.isEmpty()) {
        return false;
    }

    QList<int> pages = m_selections.keys();
    std::sort(pages.begin(), pages.end());

    const int firstPage = pages.first();
    const int lastPage = pages.last();
    const PageSelection &firstSel = m_selections.value(firstPage);
    const PageSelection &lastSel = m_selections.value(lastPage);
    if (firstSel.bounds.isEmpty() || lastSel.bounds.isEmpty()) {
        return false;
    }

    const QRectF firstRect = pdfPolygonToViewport(firstPage, firstSel.bounds.first()).boundingRect();
    const QRectF lastRect = pdfPolygonToViewport(lastPage, lastSel.bounds.last()).boundingRect();
    if (firstRect.isEmpty() || lastRect.isEmpty()) {
        return false;
    }

    outStart = QPointF(firstRect.left(), firstRect.bottom() + 10.0);
    outEnd = QPointF(lastRect.right(), lastRect.bottom() + 10.0);
    return true;
}

LtxPdfView::DragHandle LtxPdfView::hitTestHandle(const QPoint &pos) const
{
    if (!m_showTouchHandles) {
        return DragHandle::None;
    }

    QPointF startCenter, endCenter;
    if (!selectionHandleCenters(startCenter, endCenter)) {
        return DragHandle::None;
    }

    const qreal dStart = QLineF(pos, startCenter).length();
    const qreal dEnd = QLineF(pos, endCenter).length();
    if (dStart <= 24.0 && dStart <= dEnd) {
        return DragHandle::Start;
    }

    if (dEnd <= 24.0) {
        return DragHandle::End;
    }
    return DragHandle::None;
}

void LtxPdfView::updateHandleDrag(const QPoint &pos)
{
    if (m_draggingHandle == DragHandle::None || m_handleFixedPage < 0) {
        return;
    }

    // offset ergonomically upward a lil bit so that the finger doenst cross the line
    int curPage = -1;
    QPointF curPt;
    if (viewportPointToPdf(pos - QPoint(0, 14), curPage, curPt)) {
        selectBetween(m_handleFixedPage, m_handleFixedPdfPt, curPage, curPt);
    }
}

void LtxPdfView::selectWordAt(int page0, const QPointF &pdfPt)
{
    QPdfDocument *doc = document();
    if (!doc) {
        return;
    }

    const PageSelection probe = probeCharAt(page0, pdfPt);
    if (!probe.isValid() || probe.startIndex < 0) {
        return;
    }

    const QString &pageText = cachedPageText(page0);
    if (pageText.isEmpty()) {
        return;
    }

    const int idx = qBound(0, probe.startIndex, pageText.size() - 1);
    int start = idx;
    int end = idx + 1;

    if (isWordChar(pageText.at(idx))) {
        while (start > 0 && isWordChar(pageText.at(start - 1))) {
            --start;
        }

        while (end < pageText.size() && isWordChar(pageText.at(end))) {
            ++end;
        }
    }

    const PageSelection wordSel = fromPdfSelection(doc->getSelectionAtIndex(page0, start, end - start));
    if (wordSel.isValid()) {
        m_selections.clear();
        m_selections.insert(page0, wordSel);
        viewport()->update();
    }
}

void LtxPdfView::selectLineAt(int page0, const QPointF &pdfPt)
{
    QPdfDocument *doc = document();
    if (!doc) {
        return;
    }

    const PageSelection probe = probeCharAt(page0, pdfPt);
    if (!probe.isValid() || probe.startIndex < 0) {
        return;
    }

    const QString &pageText = cachedPageText(page0);
    if (pageText.isEmpty()) {
        return;
    }

    const int idx = qBound(0, probe.startIndex, pageText.size() - 1);
    int start = idx;
    int end = idx + 1;

    while (start > 0 && pageText.at(start - 1) != QLatin1Char('\n') && pageText.at(start - 1) != QLatin1Char('\r')) {
        --start;
    }

    while (end < pageText.size() && pageText.at(end) != QLatin1Char('\n') && pageText.at(end) != QLatin1Char('\r')) {
        ++end;
    }

    const PageSelection lineSel = fromPdfSelection(doc->getSelectionAtIndex(page0, start, end - start));
    if (lineSel.isValid()) {
        m_selections.clear();
        m_selections.insert(page0, lineSel);
        viewport()->update();
    }
}

void LtxPdfView::updateHoverCursor(const QPoint &viewportPos, Qt::KeyboardModifiers mods)
{
    if (mods & Qt::ControlModifier) {
        viewport()->setCursor(Qt::PointingHandCursor);
        return;
    }

    int page0 = -1;
    QPointF pdfPt;
    if (viewportPointToPdf(viewportPos, page0, pdfPt)) {
        const PageGeometry geom = pageGeometry(page0);
        const QRectF pageRect(geom.topLeftViewport, geom.pixelSize);
        if (geom.valid && pageRect.contains(viewportPos)) {
            const PageSelection probe = probeCharAt(page0, pdfPt);
            if (probe.isValid()) {
                viewport()->setCursor(Qt::IBeamCursor);
                return;
            }
        }
    }

    viewport()->setCursor(Qt::ArrowCursor);
}

void LtxPdfView::onAutoScrollTick()
{
    if (!m_isDragging) {
        m_autoScrollTimer->stop();
        return;
    }

    QScrollBar *vBar = verticalScrollBar();
    if (!vBar) {
        return;
    }

    const int vh = viewport()->height();
    int delta = 0;
    if (m_lastDragPos.y() < 0) {
        delta = qMax(-36, m_lastDragPos.y() / 2 - 4);
    } else if (m_lastDragPos.y() > vh) {
        delta = qMin(36, (m_lastDragPos.y() - vh) / 2 + 4);
    }

    if (delta != 0) {
        vBar->setValue(vBar->value() + delta);
        updateDragSelection(m_lastDragPos);
    }
}

/*!
    \reimp
*/
void LtxPdfView::mousePressEvent(QMouseEvent *event)
{
    stopTrackpadInertia();
    ensureDocumentBound();

    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (event->button() == Qt::LeftButton) {
            m_showTouchHandles = false;
            m_touchPressPos = event->pos();
            m_touchPressGlobalPos = event->globalPosition().toPoint();
            m_touchMoved = false;
            m_touchLongPressed = false;
            m_longPressTimer->start();
            setFocus();
        }

        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        if (event->modifiers() & Qt::ControlModifier) {
            int page0 = -1;
            QPointF pdfPt;
            if (viewportPointToPdf(event->pos(), page0, pdfPt)) {
                emit inverseSyncRequested(page0, pdfPt);
                event->accept();
                return;
            }
        }

        // triple click check
        if (m_doubleClickTimer.isValid()
            && m_doubleClickTimer.elapsed() <= QApplication::doubleClickInterval()
            && (event->pos() - m_doubleClickPos).manhattanLength() <= QApplication::startDragDistance()) {
            int page0 = -1;
            QPointF pdfPt;
            if (viewportPointToPdf(event->pos(), page0, pdfPt) && page0 == m_doubleClickPage) {
                m_doubleClickTimer.invalidate();
                m_isDragging = false;
                selectLineAt(page0, pdfPt);
                event->accept();
                return;
            }
        }

        int page0 = -1;
        QPointF pdfPt;
        if (viewportPointToPdf(event->pos(), page0, pdfPt)) {
            m_isDragging = true;
            m_didDrag = false;
            m_pressPos = event->pos();
            m_lastDragPos = event->pos();
            m_anchorPage = page0;
            m_anchorPdfPt = pdfPt;
            setFocus();
            event->accept();
            return;
        }
    }

    QPdfView::mousePressEvent(event);
}

/*!
    \reimp
*/
void LtxPdfView::mouseMoveEvent(QMouseEvent *event)
{
    ensureDocumentBound();

    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (!m_touchMoved && (event->pos() - m_touchPressPos).manhattanLength() > 10) {
            m_touchMoved = true;
            m_longPressTimer->stop();
        }

        event->accept();
        return;
    }

    if (m_isDragging) {
        m_lastDragPos = event->pos();
        if (!m_didDrag && (event->pos() - m_pressPos).manhattanLength() >= 3) {
            m_didDrag = true;
        }

        if (m_didDrag) {
            updateDragSelection(event->pos());
            const int y = event->pos().y();
            if (y < 0 || y > viewport()->height()) {
                if (!m_autoScrollTimer->isActive()) {
                    m_autoScrollTimer->start();
                }
            } else {
                m_autoScrollTimer->stop();
            }
        }

        event->accept();
        return;
    }

    updateHoverCursor(event->pos(), event->modifiers());
    QPdfView::mouseMoveEvent(event);
}

void LtxPdfView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        m_longPressTimer->stop();
        if (!m_touchLongPressed && !m_touchMoved
            && QScroller::scroller(viewport())->state() == QScroller::Inactive) {
            if (m_touchTapTimer.isValid()
                && m_touchTapTimer.elapsed() <= QApplication::doubleClickInterval()
                && (event->pos() - m_lastTouchTapPos).manhattanLength() <= 24) {
                m_touchTapCount = qMin(m_touchTapCount + 1, 3);
            } else {
                m_touchTapCount = 1;
            }

            m_touchTapTimer.restart();
            m_lastTouchTapPos = event->pos();

            int page0 = -1;
            QPointF pdfPt;
            if (viewportPointToPdf(event->pos(), page0, pdfPt)) {
                if (m_touchTapCount == 1) {
                    clearSelection();
                    m_showTouchHandles = false;
                } else if (m_touchTapCount == 2) {
                    selectWordAt(page0, pdfPt);
                    m_showTouchHandles = true;
                } else if (m_touchTapCount >= 3) {
                    selectLineAt(page0, pdfPt);
                    m_showTouchHandles = true;
                }
            } else {
                clearSelection();
            }
        }

        m_touchLongPressed = false;
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_isDragging) {
        m_autoScrollTimer->stop();
        if (!m_didDrag) {
            clearSelection();
        }

        m_isDragging = false;
        m_didDrag = false;
        event->accept();
        return;
    }

    QPdfView::mouseReleaseEvent(event);
}

/*!
    \reimp
*/
void LtxPdfView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        event->accept();
        return;
    }

    ensureDocumentBound();

    if (event->button() == Qt::LeftButton && !(event->modifiers() & Qt::ControlModifier)) {
        m_isDragging = false;
        m_autoScrollTimer->stop();

        int page0 = -1;
        QPointF pdfPt;
        if (viewportPointToPdf(event->pos(), page0, pdfPt)) {
            selectWordAt(page0, pdfPt);
            m_doubleClickTimer.restart();
            m_doubleClickPos = event->pos();
            m_doubleClickPage = page0;
            event->accept();
            return;
        }
    }

    QPdfView::mouseDoubleClickEvent(event);
}

/*!
    \reimp
*/
void LtxPdfView::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Copy)) {
        if (hasSelection()) {
            copySelection();
            event->accept();
            return;
        }
    } else if (event->matches(QKeySequence::SelectAll)) {
        selectAllText();
        event->accept();
        return;
    } else if (event->key() == Qt::Key_Escape) {
        if (hasSelection()) {
            clearSelection();
            event->accept();
            return;
        }
    }

    QPdfView::keyPressEvent(event);
}

/*!
    \reimp
*/
void LtxPdfView::contextMenuEvent(QContextMenuEvent *event)
{
    ensureDocumentBound();

    QMenu menu(this);

    QAction *copyAct = menu.addAction(tr("Copy"), QKeySequence::Copy, this, &LtxPdfView::copySelection);
    copyAct->setEnabled(hasSelection());

    QAction *selectAllAct = menu.addAction(tr("Select All"), QKeySequence::SelectAll, this, &LtxPdfView::selectAllText);
    QPdfDocument *doc = document();
    selectAllAct->setEnabled(doc && doc->status() == QPdfDocument::Status::Ready && doc->pageCount() > 0);

    int page0 = -1;
    QPointF pdfPt;
    if (viewportPointToPdf(event->pos(), page0, pdfPt)) {
        menu.addSeparator();
        menu.addAction(tr("Jump to Source"), this, [this, page0, pdfPt]() {
            emit inverseSyncRequested(page0, pdfPt);
        });
    }

    menu.exec(event->globalPos());
}

/*!
    \reimp
*/
void LtxPdfView::paintEvent(QPaintEvent *event)
{
    QPdfView::paintEvent(event);
    ensureDocumentBound();

    if (m_selections.isEmpty() && (m_flashPage < 0 || m_flashOpacity <= 0.0)) {
        return;
    }

    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, true);

    // text selection overlay
    if (!m_selections.isEmpty()) {
        QColor selColor = LtxColorScheme::lightPreset().styleReference;
        selColor.setAlpha(70);
        painter.setPen(Qt::NoPen);
        painter.setBrush(selColor);

        for (auto it = m_selections.cbegin(); it != m_selections.cend(); ++it) {
            const int page0 = it.key();
            if (pageMode() == QPdfView::PageMode::SinglePage
                && page0 != pageNavigator()->currentPage()) {
                continue;
            }
            const QList<QPolygonF> &polys = it.value().bounds;
            for (const QPolygonF &pdfPoly : polys) {
                const QPolygonF vpPoly = pdfPolygonToViewport(page0, pdfPoly);
                if (!vpPoly.isEmpty()) {
                    painter.drawPolygon(vpPoly);
                }
            }
        }
    }

    // then forward-sync highlight flash
    if (m_flashPage >= 0 && m_flashOpacity > 0.0) {
        const QRectF vpRect = pdfRectToViewport(m_flashPage, m_flashPdfRect);
        if (!vpRect.isEmpty()) {
            const QColor accent = LtxColorScheme::lightPreset().styleReference;

            QColor fill = accent;
            fill.setAlphaF(0.22 * m_flashOpacity);

            QColor border = accent;
            border.setAlphaF(0.65 * m_flashOpacity);

            painter.setBrush(fill);
            painter.setPen(QPen(border, 1.5));
            painter.drawRoundedRect(vpRect.adjusted(-3.0, -2.0, 3.0, 2.0), 3.0, 3.0);
        }
    }

    // then touch selection handles (android sponsored, i presume)
    if (m_showTouchHandles && !m_selections.isEmpty()) {
        QPointF startCenter, endCenter;
        if (selectionHandleCenters(startCenter, endCenter)) {
            const QColor accent = LtxColorScheme::lightPreset().styleReference;
            auto drawHandle = [&](const QPointF &center, qreal stemTopY) {
                painter.setPen(QPen(accent, 2.0));
                painter.drawLine(QPointF(center.x(), stemTopY), QPointF(center.x(), center.y() - 7.0));
                painter.setPen(QPen(Qt::white, 1.5));
                painter.setBrush(accent);
                painter.drawEllipse(center, 8.0, 8.0);
            };
            drawHandle(startCenter, startCenter.y() - 20.0);
            drawHandle(endCenter, endCenter.y() - 20.0);
        }
    }
}

void LtxPdfView::applySmoothZoom(qreal factor, const QPoint &anchorViewportPos)
{
    if (factor <= 0.0 || qFuzzyCompare(factor, 1.0)) {
        return;
    }

    QPdfDocument *doc = document();
    int anchorPage = -1;
    QPointF anchorPdfPt;
    const bool hasAnchor = doc && doc->status() == QPdfDocument::Status::Ready
        && viewportPointToPdf(anchorViewportPos, anchorPage, anchorPdfPt);

    qreal currentZoom = zoomFactor();
    if (zoomMode() != QPdfView::ZoomMode::Custom && hasAnchor) {
        const qreal dpi = screen() ? screen()->logicalDotsPerInch() : 96.0;
        currentZoom = effectiveScaleForPage(anchorPage) / (dpi / 72.0);
    }

    const qreal nextZoom = qBound<qreal>(0.25, currentZoom * factor, 4.0);
    setZoomMode(QPdfView::ZoomMode::Custom);
    setZoomFactor(nextZoom);

    if (hasAnchor) {
        const QPointF newVp = pdfRectToViewport(anchorPage, QRectF(anchorPdfPt, QSizeF(0.0, 0.0))).topLeft();
        const QPointF delta = newVp - QPointF(anchorViewportPos);
        if (QScrollBar *hBar = horizontalScrollBar()) {
            hBar->setValue(hBar->value() + qRound(delta.x()));
        }

        if (QScrollBar *vBar = verticalScrollBar()) {
            vBar->setValue(vBar->value() + qRound(delta.y()));
        }
    }
}

/*!
    \reimp
*/
bool LtxPdfView::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::NativeGesture) {
        auto *ng = static_cast<QNativeGestureEvent *>(event);
        if (ng->gestureType() == Qt::ZoomNativeGesture) {
            const qreal factor = qBound<qreal>(0.5, 1.0 + ng->value(), 2.0);
            applySmoothZoom(factor, ng->position().toPoint());
            event->accept();
            return true;
        }

        if (ng->gestureType() == Qt::SmartZoomNativeGesture) {
            if (zoomMode() == QPdfView::ZoomMode::FitToWidth) {
                setZoomMode(QPdfView::ZoomMode::Custom);
                setZoomFactor(1.0);
            } else {
                setFitWidth();
            }

            event->accept();
            return true;
        }
    } else if (event->type() == QEvent::Gesture) {
        auto *ge = static_cast<QGestureEvent *>(event);
        if (QGesture *g = ge->gesture(Qt::PinchGesture)) {
            auto *pinch = static_cast<QPinchGesture *>(g);
            if (pinch->changeFlags() & QPinchGesture::ScaleFactorChanged) {
                const QPoint anchor = viewport()->mapFromGlobal(pinch->centerPoint().toPoint());
                applySmoothZoom(pinch->scaleFactor(), anchor);
            }

            event->accept();
            return true;
        }
    }

    if (event->type() == QEvent::TouchBegin) {
        stopTrackpadInertia();
        auto *te = static_cast<QTouchEvent *>(event);
        if (!te->points().isEmpty()) {
            const QPoint pos = te->points().first().position().toPoint();
            const DragHandle hit = hitTestHandle(pos);
            if (hit != DragHandle::None) {
                m_draggingHandle = hit;
                QList<int> pages = m_selections.keys();
                std::sort(pages.begin(), pages.end());
                if (hit == DragHandle::Start) {
                    m_handleFixedPage = pages.last();
                    const QRectF r = m_selections.value(m_handleFixedPage).bounds.last().boundingRect();
                    m_handleFixedPdfPt = QPointF(r.right(), r.center().y());
                } else {
                    m_handleFixedPage = pages.first();
                    const QRectF r = m_selections.value(m_handleFixedPage).bounds.first().boundingRect();
                    m_handleFixedPdfPt = QPointF(r.left(), r.center().y());
                }

                te->accept();
                return true;
            }
        }
    } else if (event->type() == QEvent::TouchUpdate && m_draggingHandle != DragHandle::None) {
        auto *te = static_cast<QTouchEvent *>(event);

        if (!te->points().isEmpty()) {
            updateHandleDrag(te->points().first().position().toPoint());
        }

        te->accept();
        return true;
    } else if ((event->type() == QEvent::TouchEnd || event->type() == QEvent::TouchCancel)
        && m_draggingHandle != DragHandle::None) {
        m_draggingHandle = DragHandle::None;
        m_handleFixedPage = -1;
        event->accept();
        return true;
    }

    return QPdfView::viewportEvent(event);
}

/*!
    \reimp
*/
void LtxPdfView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        stopTrackpadInertia();
        const int dy = event->angleDelta().y();
        if (dy != 0) {
            const qreal factor = (qAbs(dy) >= 120)
            ? (dy > 0 ? 1.15 : (1.0 / 1.15))
            : qPow(1.0015, dy);
            applySmoothZoom(factor, event->position().toPoint());
        }

        event->accept();
        return;
    }

    const bool isTrackpad = (event->deviceType() == QInputDevice::DeviceType::TouchPad)
        || !event->pixelDelta().isNull();
    if (isTrackpad) {
        QPoint delta = event->pixelDelta();
        if (delta.isNull()) {
            delta = event->angleDelta() / 4;
        }

        if (QScrollBar *hBar = horizontalScrollBar()) {
            hBar->setValue(hBar->value() - delta.x());
        }

        if (QScrollBar *vBar = verticalScrollBar()) {
            vBar->setValue(vBar->value() - delta.y());
        }

        if (event->phase() == Qt::ScrollMomentum) {
            stopTrackpadInertia();
        } else if (event->phase() == Qt::ScrollEnd) {
            onTrackpadIdle();
        } else {
            m_inertiaTimer->stop();
            const qint64 elapsedMs = m_trackpadVelTimer.isValid()
                ? qMax<qint64>(4, m_trackpadVelTimer.restart())
                : 16;

            m_trackpadVelTimer.start();
            const qreal scale = 16.0 / qreal(elapsedMs);
            m_trackpadVelX = m_trackpadVelX * 0.4 + (delta.x() * scale) * 0.6;
            m_trackpadVelY = m_trackpadVelY * 0.4 + (delta.y() * scale) * 0.6;
            m_trackpadIdleTimer->start();
        }

        event->accept();
        return;
    }

    stopTrackpadInertia();
    QPdfView::wheelEvent(event);
}

void LtxPdfView::onTouchLongPress()
{
    if (m_touchMoved || QScroller::scroller(viewport())->state() != QScroller::Inactive) {
        return;
    }

    m_touchLongPressed = true;
    m_touchTapCount = 0;
    QContextMenuEvent ctxEvent(QContextMenuEvent::Mouse, m_touchPressPos, m_touchPressGlobalPos);
    contextMenuEvent(&ctxEvent);
}

LTX_END_NAMESPACE
