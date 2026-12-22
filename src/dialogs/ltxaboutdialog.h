#ifndef LTXABOUTDIALOG_H
#define LTXABOUTDIALOG_H

#include <QDialog>

#include <LtxGlobals>

class QLabel;

LTX_NAMESPACE

class LtxAboutDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LtxAboutDialog(QWidget *parent = nullptr);

private:
    void setupUi();
    void updateLogo();

private:
    QLabel *m_titleLabel;
};

LTX_END_NAMESPACE

#endif // lTXLICENSEDIALOG_H
