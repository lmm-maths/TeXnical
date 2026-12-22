#include <QMenuBar>

#include <widgets/LtxGeneralMenu>

LTX_NAMESPACE

/*!
    \class LtxGeneralMenu
    \inmodule TeXnical
    \brief Convenience QMenu subclass with standardized object naming and attachment.
*/

/*!
    Constructs an LtxGeneralMenu with the given \a title and \a parent, sets a
    sanitized \c objectName prefixed with the parent's object name, disables
    drops, and attaches it to \a parent if it is a QMenu or QMenuBar.
*/
LtxGeneralMenu::LtxGeneralMenu(QWidget *parent, const QString &title)
    : QMenu(parent)
{
    const QString cleanName = QString(title).remove('&').remove("...").remove(' ');
    const QString prefix = parent->objectName();
    setObjectName(prefix.isEmpty() ? cleanName : prefix + "_" + cleanName);
    setTitle(title);
    setAcceptDrops(false);

    if (QMenu *menu = qobject_cast<QMenu *>(parent)) {
        menu->addMenu(this);
    } else if (QMenuBar *menuBar = qobject_cast<QMenuBar *>(parent)) {
        menuBar->addMenu(this);
    }
}

LTX_END_NAMESPACE
