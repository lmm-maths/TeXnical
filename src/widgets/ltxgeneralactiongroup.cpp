#include <widgets/LtxGeneralAction>
#include <widgets/LtxGeneralActionGroup>

LTX_NAMESPACE

/*!
    \class LtxGeneralActionGroup
    \inmodule TeXnical
    \brief Convenience QActionGroup subclass initialized from a list of actions.
*/

/*!
    Constructs an LtxGeneralActionGroup with the given \a parent and exclusion
    \a policy, adding each action in \a actions to the group.
*/
LtxGeneralActionGroup::LtxGeneralActionGroup(QObject *parent, std::initializer_list<LtxGeneralAction *> actions,
    QActionGroup::ExclusionPolicy policy)
    : QActionGroup(parent)
{
    setExclusionPolicy(policy);

    for (LtxGeneralAction *action : actions) {
        addAction(action);
    }
}

LTX_END_NAMESPACE
