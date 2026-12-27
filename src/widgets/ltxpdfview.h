#ifndef LTXPDFVIEW_H
#define LTXPDFVIEW_H

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPdfView>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>

#include <LtxGlobals>

class QContextMenuEvent;
class QKeyEvent;
class QMouseEvent;
class QPaintEvent;
class QPdfDocument;
class QPdfSelection;
class QTimer;
class QVariantAnimation;
class QWheelEvent;

LTX_NAMESPACE

class LtxPdfView : public QPdfView
{
    Q_OBJECT

public:
    struct PdfViewportAnchor
    {
        bool valid = false;
        int page0 = 0;
        QPointF pdfPoint;
        int horizScroll = 0;
        int vertScroll = 0;
    };

public:
    explicit LtxPdfView(QWidget *parent = nullptr);

    void zoomInStep();
    void zoomOutStep();
    void setFitWidth();
    void setFitPage();
    void jumpToPdfLocation(int page0, const QPointF &pdfPoint);
    void flashHighlight(int page0, const QRectF &pdfRect);
    bool currentCenterPdfLocation(int &outPage0, QPointF &outPdfPoint) const;

    bool hasSelection() const;
    QString selectedText() const;
    void copySelection();
    void selectAllText();
    void clearSelection();

    PdfViewportAnchor captureViewportAnchor() const;
    void restoreViewportAnchor(const PdfViewportAnchor &anchor);

signals:
    void inverseSyncRequested(int page0, const QPointF &pdfPoint);

protected:
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    bool viewportEvent(QEvent *event) override;

private slots:
    void onAutoScrollTick();
    void onDocumentStatusChanged();
    void onTouchLongPress();
    void onTrackpadIdle();
    void onInertiaTick();

private:
    struct PageGeometry
    {
        qreal scale = 1.0;
        QPointF topLeftViewport;
        QSizeF pixelSize;
        bool valid = false;
    };

    struct PageSelection
    {
        QString text;
        QList<QPolygonF> bounds;
        int startIndex = -1;
        int endIndex = -1;

        bool isValid() const { return !bounds.isEmpty(); }
    };

    static PageSelection fromPdfSelection(const QPdfSelection &sel);

    qreal effectiveScaleForPage(int page0) const;
    PageGeometry pageGeometry(int page0) const;
    bool viewportPointToPdf(const QPoint &pos, int &outPage0, QPointF &outPdfPoint) const;
    QRectF pdfRectToViewport(int page0, const QRectF &pdfRect) const;
    QPolygonF pdfPolygonToViewport(int page0, const QPolygonF &pdfPoly) const;

    void ensureDocumentBound();
    const QString &cachedPageText(int page0);
    PageSelection probeCharAt(int page0, const QPointF &pdfPt) const;
    void updateDragSelection(const QPoint &viewportPos);
    void selectWordAt(int page0, const QPointF &pdfPt);
    void selectLineAt(int page0, const QPointF &pdfPt);
    void updateHoverCursor(const QPoint &viewportPos, Qt::KeyboardModifiers mods);
    void applySmoothZoom(qreal factor, const QPoint &anchorViewportPos);

private:
    enum class DragHandle
    {
        None,
        Start,
        End
    };

private:
    //******* Forward-sync highlight flash

    QVariantAnimation *m_flashAnim = nullptr;
    int m_flashPage = -1;
    QRectF m_flashPdfRect;
    qreal m_flashOpacity = 0.0;

    //******* Text selection state

    QPdfDocument *m_boundDoc = nullptr;
    QHash<int, PageSelection> m_selections;
    QHash<int, QString> m_pageTextCache;

    bool m_isDragging = false;
    bool m_didDrag = false;
    QPoint m_pressPos;
    QPoint m_lastDragPos;
    int m_anchorPage = -1;
    QPointF m_anchorPdfPt;

    //******* Triple-click detection (touchscreen yay!)

    QElapsedTimer m_doubleClickTimer;
    QPoint m_doubleClickPos;
    int m_doubleClickPage = -1;

    //******* Edge auto-scroll during drag (imitating firefox idk)

    QTimer *m_autoScrollTimer = nullptr;

    QTimer *m_longPressTimer = nullptr;
    QPoint m_touchPressPos;
    QPoint m_touchPressGlobalPos;
    bool m_touchMoved = false;
    bool m_touchLongPressed = false;
    QElapsedTimer m_touchTapTimer;
    QPoint m_lastTouchTapPos;
    int m_touchTapCount = 0;

    void selectBetween(int pageA, const QPointF &ptA, int pageB, const QPointF &ptB);
    void stopTrackpadInertia();
    bool selectionHandleCenters(QPointF &outStart, QPointF &outEnd) const;
    DragHandle hitTestHandle(const QPoint &pos) const;
    void updateHandleDrag(const QPoint &pos);

    //******* kinetic inertia (trackpad yay!)

    QTimer *m_trackpadIdleTimer = nullptr;
    QTimer *m_inertiaTimer = nullptr;
    QElapsedTimer m_trackpadVelTimer;
    qreal m_trackpadVelX = 0.0;
    qreal m_trackpadVelY = 0.0;

    //******* selection handles (touchscreen yay! *2)

    bool m_showTouchHandles = false;
    DragHandle m_draggingHandle = DragHandle::None;
    int m_handleFixedPage = -1;
    QPointF m_handleFixedPdfPt;
};

LTX_END_NAMESPACE

#endif // LTXPDFVIEW_H
