#include <widgets/LtxGeneralAction>

#include <QMenu>
#include <QToolBar>

LTX_NAMESPACE

/*!
    \class LtxGeneralAction
    \inmodule TeXnical
    \brief Convenience QAction subclass with standardized object naming and menu setup.

    LtxGeneralAction derives its \c iconText, \c toolTip, and \c objectName
    from the display text, assigns \c Qt::WindowShortcut context, disables menu
    icons and special macOS menu roles, and appends itself to its parent menu or
    toolbar.
*/

/*!
    Constructs an LtxGeneralAction added to \a parent with the given \a text,
    standard \a shortcut, \a enabled state, \a checkable flag, and initial
    \a checked state.
*/
LtxGeneralAction::LtxGeneralAction(QMenu *parent, const QString &text, QKeySequence::StandardKey shortcut,
    bool enabled, bool checkable, bool checked)
    : QAction(parent)
{
    initialize(parent, text, QKeySequence(shortcut), enabled, checkable, checked);
}

/*!
    Constructs an LtxGeneralAction added to \a parent with the given \a text,
    \a shortcut, \a enabled state, \a checkable flag, and initial \a checked
    state.
*/
LtxGeneralAction::LtxGeneralAction(QMenu *parent, const QString &text, const QKeySequence &shortcut,
    bool enabled, bool checkable, bool checked)
    : QAction(parent)
{
    initialize(parent, text, shortcut, enabled, checkable, checked);
}

/*!
    Constructs an enabled, non-checkable LtxGeneralAction added to toolbar
    \a parent with the given \a text and \a shortcut.
*/
LtxGeneralAction::LtxGeneralAction(QToolBar *parent, const QString &text, const QKeySequence &shortcut)
    : QAction(parent)
{
    initialize(parent, text, shortcut, true, false, false);
}

void LtxGeneralAction::initialize(QWidget *parent, const QString &text, const QKeySequence &shortcut,
    bool enabled, bool checkable, bool checked)
{
    const QString bareDot = QString(text).remove('&');
    const QString bareSpace = QString(bareDot).remove("...");
    const QString bare = QString(bareSpace).remove(' ');

    setText(text);
    setIconText(bareSpace);
    setToolTip(bareDot);
    setObjectName(parent->objectName() + "_" + bare);
    setIconVisibleInMenu(false);
    setMenuRole(QAction::NoRole);
    setShortcut(shortcut);
    setShortcutContext(Qt::WindowShortcut);
    setCheckable(checkable);
    setChecked(checked);
    setEnabled(enabled);

    parent->addAction(this);
}

LTX_END_NAMESPACE
