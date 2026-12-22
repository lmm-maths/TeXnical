#include <dialogs/LtxLicenseDialog>
#include <QVBoxLayout>
#include <QPlainTextEdit>
#include <QDialogButtonBox>

LTX_NAMESPACE

/*!
    \class LtxLicenseDialog
    \inmodule TeXnical
    \brief Creates a License dialog for the user to view.

    TeXnical uses the GNU Public License (GPL) version 3.

    To let everybody be aware of this (as well as to make the app itself
    clear), we have intentionally implemented this dialog dedicated to
    displaying the license (in plain text form; see impl).
*/

/*!
    Constructs the dialog.
*/
LtxLicenseDialog::LtxLicenseDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("TeXnical License"));
    resize(400, 300);

    setupUi();
}

void LtxLicenseDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(0);
    setLayout(root);

    auto *textEdit = new QPlainTextEdit(this);
    textEdit->setReadOnly(true);
    root->addWidget(textEdit);

    auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Ok, this);
    connect(closeBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    root->addWidget(closeBox);

    QFile file(":/docs/gpl-3.0.txt");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    textEdit->setPlainText(file.readAll());
}

LTX_END_NAMESPACE
