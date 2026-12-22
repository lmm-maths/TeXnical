#ifndef LTXFILETREE_H
#define LTXFILETREE_H

#include <QDir>
#include <QElapsedTimer>
#include <QTreeView>

#include <LtxGlobals>

class QDragEnterEvent;
class QDropEvent;
class QEvent;
class QMouseEvent;
class QTimer;
class QWheelEvent;

LTX_NAMESPACE

class LtxFileModel;

class LtxFileTree : public QTreeView
{
    Q_OBJECT

public:
    explicit LtxFileTree(QWidget *parent = nullptr);

    void setProjectDirectory(const QString &dirPath);
    void clearProjectDirectory();
    QString projectDirectory() const;

    LtxFileModel *fileModel() const;

signals:
    void fileOpenRequested(const QString &filePath);
    void setMainTexRequested(const QString &filePath);
    void directoryDropped(const QString &dirPath);
    void fileRemoved(const QString &filePath);
    void fileRenamed(const QString &oldPath, const QString &newPath);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool viewportEvent(QEvent *event) override;

private slots:
    void onCustomContextMenuRequested(const QPoint &point);
    void onTouchLongPress();
    void onTrackpadIdle();
    void onInertiaTick();

private:
    QString nextUntitledName(const QDir &dir, const QString &prefix, const QString &ext) const;
    void stopTrackpadInertia();

private:
    LtxFileModel *m_model;
    QString m_projectDir;

    //******* Touch tap / long-press state

    QTimer *m_longPressTimer = nullptr;
    QPoint m_touchPressPos;
    bool m_touchMoved = false;
    bool m_touchLongPressed = false;
    QElapsedTimer m_touchTapTimer;
    QPoint m_lastTouchTapPos;
    int m_touchTapCount = 0;

    //******* Trackpad-only kinetic inertia

    QTimer *m_trackpadIdleTimer = nullptr;
    QTimer *m_inertiaTimer = nullptr;
    QElapsedTimer m_trackpadVelTimer;
    qreal m_trackpadVelX = 0.0;
    qreal m_trackpadVelY = 0.0;
};

LTX_END_NAMESPACE

#endif // LTXFILETREE_H
