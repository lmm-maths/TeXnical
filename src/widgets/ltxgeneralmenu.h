#ifndef LTXGENERALMENU_H
#define LTXGENERALMENU_H

#include <QMenu>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxGeneralMenu : public QMenu
{
    Q_OBJECT

public:
    explicit LtxGeneralMenu(QWidget *parent, const QString &title = QString());
};

LTX_END_NAMESPACE

#endif // LTXGENERALMENU_H
