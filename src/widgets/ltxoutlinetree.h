#ifndef LTXOUTLINETREE_H
#define LTXOUTLINETREE_H

#include <QElapsedTimer>
#include <QPointer>
#include <QTreeWidget>
#include <QVector>

#include <LtxGlobals>

class QEvent;
class QMouseEvent;
class QTimer;
class QWheelEvent;

LTX_NAMESPACE

class LtxEditor;

class LtxOutlineTree : public QTreeWidget
{
    Q_OBJECT

public:
    explicit LtxOutlineTree(QWidget *parent = nullptr);

    void setEditor(LtxEditor *editor);

public slots:
    void refresh();
    void syncCursorToLine(int line);

signals:
    void jumpToLineRequested(int line);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool viewportEvent(QEvent *event) override;

private slots:
    void onItemActivated(QTreeWidgetItem *item, int column);
    void onEditorCursorChanged(int line, int index);
    void onTrackpadIdle();
    void onInertiaTick();

private:
    struct LineEntry
    {
        int line = 0;
        QTreeWidgetItem *item = nullptr;
    };

    void populateTexOutline(const QString &text);
    void populateBibOutline(const QString &text);
    void populateXmlOutline(const QString &text);
    void populateConfigOutline(const QString &text);
    void populateLsROutline(const QString &text);

    QPointer<LtxEditor> m_editor;
    QTimer *m_debounceTimer = nullptr;
    QVector<LineEntry> m_lineIndex;

    void stopTrackpadInertia();

    QPoint m_touchPressPos;
    bool m_touchMoved = false;

    QTimer *m_trackpadIdleTimer = nullptr;
    QTimer *m_inertiaTimer = nullptr;
    QElapsedTimer m_trackpadVelTimer;
    qreal m_trackpadVelX = 0.0;
    qreal m_trackpadVelY = 0.0;
};

LTX_END_NAMESPACE

#endif // LTXOUTLINETREE_H
