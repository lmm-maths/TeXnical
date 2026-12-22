#ifndef LTXTABBAR_H
#define LTXTABBAR_H

#include <QTabBar>

#include <LtxGlobals>

class QMouseEvent;

LTX_NAMESPACE

class LtxTabBar : public QTabBar
{
    Q_OBJECT

public:
    explicit LtxTabBar(QWidget *parent = nullptr);

signals:
    void closeTabRequested(int index);
    void closeOtherTabsRequested(int index);
    void closeAllTabsRequested();
    void copyFilePathRequested(int index);

protected:
    void mousePressEvent(QMouseEvent *event) override;

private slots:
    void onCustomContextMenuRequested(const QPoint &point);
};

LTX_END_NAMESPACE

#endif // LTXTABBAR_H
