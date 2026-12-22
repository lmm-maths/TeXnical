#ifndef LTXLICENSEDIALOG_H
#define LTXLICENSEDIALOG_H

#include <QDialog>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxLicenseDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LtxLicenseDialog(QWidget *parent = nullptr);

private:
    void setupUi();
};

LTX_END_NAMESPACE

#endif // lTXLICENSEDIALOG_H
