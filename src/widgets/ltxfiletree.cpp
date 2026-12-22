#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QUrl>
#include <QApplication>
#include <QInputDevice>
#include <QScrollBar>
#include <QScroller>
#include <QScrollerProperties>
#include <QTimer>
#include <QWheelEvent>

#include <models/LtxFileModel>
#include <widgets/LtxFileTree>

LTX_NAMESPACE

/*!
    \class LtxFileTree
    \inmodule TeXnical
    \brief Displays and manages the files and directories of the active project.

    LtxFileTree extends QTreeView with an internal \l LtxFileModel, inline
    creation and renaming of files and folders, trash-based deletion, external
    directory drag-and-drop, touch-friendly kinetic scrolling with long-press
    context menus, and trackpad inertial scrolling.
*/

/*!
    Constructs an LtxFileTree with the given \a parent.

    Configures single-row selection, drag-and-drop, per-pixel scrolling, touch
    gesture scrolling via QScroller, trackpad inertia timers, and a 550 ms
    long-press timer for opening the context menu on touchscreens.
*/
LtxFileTree::LtxFileTree(QWidget *parent)
    : QTreeView(parent),
      m_model(new LtxFileModel(this))
{
    setAcceptDrops(true);
    setAnimated(true);
    setAutoExpandDelay(250);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setDefaultDropAction(Qt::MoveAction);
    setDragEnabled(true);
    setEditTriggers(QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
    setExpandsOnDoubleClick(true);
    setHeaderHidden(true);
    setObjectName("fileTree");
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setUniformRowHeights(true);

    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);

    viewport()->setAttribute(Qt::WA_AcceptTouchEvents, true);
    QScroller::grabGesture(viewport(), QScroller::TouchGesture);
    QScroller *scroller = QScroller::scroller(viewport());
    QScrollerProperties props = scroller->scrollerProperties();
    props.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy,
        QScrollerProperties::OvershootAlwaysOff);
    props.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy,
        QScrollerProperties::OvershootAlwaysOff);
    scroller->setScrollerProperties(props);

    m_longPressTimer = new QTimer(this);
    m_longPressTimer->setSingleShot(true);
    m_longPressTimer->setInterval(550);
    connect(m_longPressTimer, &QTimer::timeout, this, &LtxFileTree::onTouchLongPress);

    m_trackpadIdleTimer = new QTimer(this);
    m_trackpadIdleTimer->setSingleShot(true);
    m_trackpadIdleTimer->setInterval(45);
    connect(m_trackpadIdleTimer, &QTimer::timeout, this, &LtxFileTree::onTrackpadIdle);

    m_inertiaTimer = new QTimer(this);
    m_inertiaTimer->setInterval(16);
    connect(m_inertiaTimer, &QTimer::timeout, this, &LtxFileTree::onInertiaTick);

    connect(this, &QTreeView::customContextMenuRequested,
            this, &LtxFileTree::onCustomContextMenuRequested);
    connect(m_model, &QFileSystemModel::fileRenamed,
            this, [this](const QString &path, const QString &oldName, const QString &newName) {
                const QDir dir(path);
                emit fileRenamed(dir.filePath(oldName), dir.filePath(newName));
    });
}

/*!
    Sets the displayed project root to \a dirPath if it exists and is a
    directory, attaching the internal \l LtxFileModel and hiding non-name
    columns.
*/
void LtxFileTree::setProjectDirectory(const QString &dirPath)
{
    QFileInfo info(dirPath);
    if (!info.exists() || !info.isDir()) {
        return;
    }

    m_projectDir = info.absoluteFilePath();
    if (model() != m_model) {
        setModel(m_model);
        for (int col = 1; col < m_model->columnCount(); ++col) {
            hideColumn(col);
        }
    }

    m_model->setRootPath(m_projectDir);
    setRootIndex(m_model->index(m_projectDir));
}

/*!
    Clears the active project directory and detaches the view model.
*/
void LtxFileTree::clearProjectDirectory()
{
    m_projectDir.clear();
    setModel(nullptr);
}

/*!
    Returns the absolute path of the currently displayed project directory, or
    an empty string if no project is open.
*/
QString LtxFileTree::projectDirectory() const
{
    return m_projectDir;
}

/*!
    Returns the internal \l LtxFileModel used by this view.
*/
LtxFileModel *LtxFileTree::fileModel() const
{
    return m_model;
}

QString LtxFileTree::nextUntitledName(const QDir &dir, const QString &prefix, const QString &ext) const
{
    const QDir::Filters filter = ext.isEmpty() ? QDir::Dirs | QDir::NoDotAndDotDot : QDir::Files;
    const QStringList entries = dir.entryList({prefix + "*"}, filter);

    int highest = 0;
    const QString pattern = ext.isEmpty()
        ? QString("^%1(\\d+)$").arg(QRegularExpression::escape(prefix))
        : QString("^%1(\\d+)\\.%2$").arg(QRegularExpression::escape(prefix), QRegularExpression::escape(ext));
    const QRegularExpression re(pattern);

    for (const QString &entry : entries) {
        const QRegularExpressionMatch match = re.match(entry);
        if (match.hasMatch()) {
            bool ok = false;
            const int n = match.captured(1).toInt(&ok);
            if (ok && n > highest) {
                highest = n;
            }
        }
    }

    return ext.isEmpty()
        ? QString("%1%2").arg(prefix).arg(highest + 1)
        : QString("%1%2.%3").arg(prefix).arg(highest + 1).arg(ext);
}

void LtxFileTree::onCustomContextMenuRequested(const QPoint &point)
{
    if (m_projectDir.isEmpty() || !model()) {
        return;
    }

    const QModelIndex index = indexAt(point);
    const bool hasIndex = index.isValid();
    const QString targetPath = hasIndex ? m_model->filePath(index) : m_projectDir;
    const QFileInfo info(targetPath);
    const bool isDir = info.isDir();

    QDir targetDir(isDir ? targetPath : info.absolutePath());

    QMenu menu(this);
    QAction *actNewFile = menu.addAction(isDir ? tr("&New File...") : tr("&New File Here..."));
    QAction *actNewFolder = menu.addAction(isDir ? tr("New &Folder...") : tr("New &Folder Here..."));

    QAction *actOpen = nullptr;
    QAction *actSetMain = nullptr;
    if (hasIndex && info.isFile()) {
        menu.addSeparator();
        actOpen = menu.addAction(tr("&Open"));
        if (info.suffix().compare("tex", Qt::CaseInsensitive) == 0) {
            actSetMain = menu.addAction(tr("Set as &Main .tex File"));
        }
    }

    menu.addSeparator();
    QAction *actReveal = menu.addAction(tr("&Reveal in File Manager"));
    QAction *actCopyRel = menu.addAction(tr("Copy &Relative Path"));
    QAction *actCopyAbs = menu.addAction(tr("Copy &Absolute Path"));

    QAction *actRename = nullptr;
    QAction *actDelete = nullptr;
    if (hasIndex) {
        menu.addSeparator();
        actRename = menu.addAction(tr("R&ename"));
        actDelete = menu.addAction(tr("&Delete"));
    }

    QAction *chosen = menu.exec(mapToGlobal(point));
    if (!chosen) {
        return;
    }

    if (chosen == actNewFile) {
        if (hasIndex && isDir) {
            expand(index);
        }
        const QString fileName = nextUntitledName(targetDir, "untitled_", "tex");
        const QString fullPath = targetDir.filePath(fileName);
        QFile file(fullPath);
        if (file.open(QIODevice::WriteOnly)) {
            file.close();
            emit fileOpenRequested(fullPath);
            edit(m_model->index(fullPath));
        }
    } else if (chosen == actNewFolder) {
        if (hasIndex && isDir) {
            expand(index);
        }

        const QString folderName = nextUntitledName(targetDir, "folder_", QString());
        if (targetDir.mkdir(folderName)) {
            edit(m_model->index(targetDir.filePath(folderName)));
        }
    } else if (chosen == actOpen) {
        emit fileOpenRequested(targetPath);
    } else if (chosen == actSetMain) {
        emit setMainTexRequested(targetPath);
    } else if (chosen == actReveal) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(isDir ? targetPath : info.absolutePath()));
    } else if (chosen == actCopyRel) {
        QGuiApplication::clipboard()->setText(QDir(m_projectDir).relativeFilePath(targetPath));
    } else if (chosen == actCopyAbs) {
        QGuiApplication::clipboard()->setText(targetPath);
    } else if (chosen == actRename) {
        edit(index);
    } else if (chosen == actDelete) {
        if (!QFile::moveToTrash(targetPath)) {
            QMessageBox::warning(this, tr("Delete Failed"),
                tr("Could not move to trash:\n%1").arg(targetPath));
        } else {
            emit fileRemoved(targetPath);
        }
    }
}

/*!
    \reimp
*/
void LtxFileTree::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }

    QTreeView::dragEnterEvent(event);
}

/*!
    \reimp
*/
void LtxFileTree::dropEvent(QDropEvent *event)
{
    const QMimeData *mimeData = event->mimeData();

    if (mimeData && mimeData->hasUrls()) {
        for (const QUrl &url : mimeData->urls()) {
            if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir()) {
                event->acceptProposedAction();
                emit directoryDropped(url.toLocalFile());
                return;
            }
        }
    }

    QTreeView::dropEvent(event);
}

void LtxFileTree::stopTrackpadInertia()
{
    m_trackpadIdleTimer->stop();
    m_inertiaTimer->stop();
    m_trackpadVelX = 0.0;
    m_trackpadVelY = 0.0;
}

void LtxFileTree::onTrackpadIdle()
{
    if (qAbs(m_trackpadVelX) > 0.3 || qAbs(m_trackpadVelY) > 0.3) {
        if (!m_inertiaTimer->isActive()) {
            m_inertiaTimer->start();
        }
    } else {
        stopTrackpadInertia();
    }
}

void LtxFileTree::onInertiaTick()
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

void LtxFileTree::onTouchLongPress()
{
    if (m_touchMoved || QScroller::scroller(viewport())->state() != QScroller::Inactive) {
        return;
    }

    m_touchLongPressed = true;
    m_touchTapCount = 0;
    onCustomContextMenuRequested(m_touchPressPos);
}

/*!
    \reimp
*/
bool LtxFileTree::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::TouchBegin) {
        stopTrackpadInertia();
    }

    return QTreeView::viewportEvent(event);
}

/*!
    \reimp
*/
void LtxFileTree::mousePressEvent(QMouseEvent *event)
{
    stopTrackpadInertia();

    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (event->button() == Qt::LeftButton) {
            m_touchPressPos = event->pos();
            m_touchMoved = false;
            m_touchLongPressed = false;
            m_longPressTimer->start();
            setFocus();
        }

        event->accept();
        return;
    }

    QTreeView::mousePressEvent(event);
}

/*!
    \reimp
*/
void LtxFileTree::mouseMoveEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (!m_touchMoved && (event->pos() - m_touchPressPos).manhattanLength() > 10) {
            m_touchMoved = true;
            m_longPressTimer->stop();
        }

        event->accept();
        return;
    }

    QTreeView::mouseMoveEvent(event);
}

/*!
    \reimp
*/
void LtxFileTree::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        m_longPressTimer->stop();
        if (!m_touchLongPressed && !m_touchMoved
            && QScroller::scroller(viewport())->state() == QScroller::Inactive
            && model()) {
            if (m_touchTapTimer.isValid()
                && m_touchTapTimer.elapsed() <= QApplication::doubleClickInterval()
                && (event->pos() - m_lastTouchTapPos).manhattanLength() <= 24) {
                m_touchTapCount = qMin(m_touchTapCount + 1, 2);
            } else {
                m_touchTapCount = 1;
            }

            m_touchTapTimer.restart();
            m_lastTouchTapPos = event->pos();

            const QModelIndex index = indexAt(event->pos());
            if (index.isValid()) {
                setCurrentIndex(index);
                if (m_model->isDir(index)) {
                    setExpanded(index, !isExpanded(index));
                } else if (m_touchTapCount >= 2) {
                    emit fileOpenRequested(m_model->filePath(index));
                    m_touchTapCount = 0;
                }
            }
        }

        m_touchLongPressed = false;
        event->accept();
        return;
    }

    QTreeView::mouseReleaseEvent(event);
}

/*!
    \reimp
*/
void LtxFileTree::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && model()) {
        const QModelIndex index = indexAt(event->position().toPoint());
        if (index.isValid() && !m_model->isDir(index)) {
            emit fileOpenRequested(m_model->filePath(index));
        }
    }

    QTreeView::mouseDoubleClickEvent(event);
}

/*!
    \reimp
*/
void LtxFileTree::wheelEvent(QWheelEvent *event)
{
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
    QTreeView::wheelEvent(event);
}

LTX_END_NAMESPACE
