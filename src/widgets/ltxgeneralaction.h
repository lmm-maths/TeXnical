#ifndef LTXGENERALACTION_H
#define LTXGENERALACTION_H

#include <QAction>
#include <QKeySequence>
#include <QList>

#include <LtxGlobals>

class QMenu;
class QToolBar;

LTX_NAMESPACE

class LtxGeneralAction : public QAction
{
    Q_OBJECT

public:
    LtxGeneralAction(QMenu *parent, const QString &text, QKeySequence::StandardKey shortcut,
        bool enabled = false, bool checkable = false, bool checked = false);
    LtxGeneralAction(QMenu *parent, const QString &text = QString(), const QKeySequence &shortcut = QKeySequence(),
        bool enabled = false, bool checkable = false, bool checked = false);
    LtxGeneralAction(QToolBar *parent, const QString &text = QString(), const QKeySequence &shortcut = QKeySequence());

private:
    void initialize(QWidget *parent, const QString &text, const QKeySequence &shortcut,
        bool enabled, bool checkable, bool checked);
};

typedef QList<LtxGeneralAction *> LtxActionList;

LTX_END_NAMESPACE

#endif // LTXGENERALACTION_H
