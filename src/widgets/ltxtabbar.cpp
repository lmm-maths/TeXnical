#include <QMenu>
#include <QMouseEvent>

#include <widgets/LtxTabBar>

LTX_NAMESPACE

/*!
    \class LtxTabBar
    \inmodule TeXnical
    \brief Extends QTabBar with middle-click closing and a tab context menu.

    LtxTabBar enables document mode, right-elided titles, movable closable tabs,
    scroll buttons, and a context menu offering \gui Close, \gui {Close Others},
    \gui {Close All}, and \gui {Copy File Path}.
*/

/*!
    \fn void LtxTabBar::closeTabRequested(int index)

    This signal is emitted when the user requests to close the tab at \a index
    via middle-click or the context menu.
*/

/*!
    \fn void LtxTabBar::closeOtherTabsRequested(int keepIndex)

    This signal is emitted when the user chooses \gui {Close Others} from the
    context menu, keeping the tab at \a keepIndex.
*/

/*!
    \fn void LtxTabBar::closeAllTabsRequested()

    This signal is emitted when the user chooses \gui {Close All} from the
    context menu.
*/

/*!
    \fn void LtxTabBar::copyFilePathRequested(int index)

    This signal is emitted when the user chooses \gui {Copy File Path} for the
    tab at \a index.
*/

/*!
    Constructs an LtxTabBar with the given \a parent.
*/
LtxTabBar::LtxTabBar(QWidget *parent)
    : QTabBar(parent)
{
    setDocumentMode(true);
    setElideMode(Qt::ElideRight);
    setExpanding(false);
    setMovable(true);
    setObjectName("tabBar");
    setSelectionBehaviorOnRemove(QTabBar::SelectPreviousTab);
    setTabsClosable(true);
    setUsesScrollButtons(true);
    setContextMenuPolicy(Qt::CustomContextMenu);

    connect(this, &QTabBar::customContextMenuRequested,
            this, &LtxTabBar::onCustomContextMenuRequested);
}

/*!
    \reimp
*/
void LtxTabBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton) {
        const int idx = tabAt(event->position().toPoint());
        if (idx >= 0) {
            emit closeTabRequested(idx);
            event->accept();
            return;
        }
    }

    QTabBar::mousePressEvent(event);
}

void LtxTabBar::onCustomContextMenuRequested(const QPoint &point)
{
    const int idx = tabAt(point);
    if (idx < 0) {
        return;
    }

    QMenu menu(this);
    QAction *actClose = menu.addAction(tr("Close"));
    QAction *actCloseOthers = menu.addAction(tr("Close Others"));
    QAction *actCloseAll = menu.addAction(tr("Close All"));
    menu.addSeparator();
    QAction *actCopyPath = menu.addAction(tr("Copy File Path"));

    actCloseOthers->setEnabled(count() > 1);
    actCopyPath->setEnabled(!tabToolTip(idx).isEmpty());

    QAction *chosen = menu.exec(mapToGlobal(point));
    if (!chosen) {
        return;
    }

    if (chosen == actClose) {
        emit closeTabRequested(idx);
    } else if (chosen == actCloseOthers) {
        emit closeOtherTabsRequested(idx);
    } else if (chosen == actCloseAll) {
        emit closeAllTabsRequested();
    } else if (chosen == actCopyPath) {
        emit copyFilePathRequested(idx);
    }
}

LTX_END_NAMESPACE