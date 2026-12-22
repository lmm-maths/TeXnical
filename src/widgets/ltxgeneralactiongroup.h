#ifndef LTXGENERALACTIONGROUP_H
#define LTXGENERALACTIONGROUP_H

#include <initializer_list>

#include <QActionGroup>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxGeneralAction;

class LtxGeneralActionGroup : public QActionGroup
{
    Q_OBJECT

public:
    LtxGeneralActionGroup(QObject *parent, std::initializer_list<LtxGeneralAction *> actions,
        QActionGroup::ExclusionPolicy policy = QActionGroup::ExclusionPolicy::Exclusive);
};

LTX_END_NAMESPACE

#endif // LTXGENERALACTIONGROUP_H
