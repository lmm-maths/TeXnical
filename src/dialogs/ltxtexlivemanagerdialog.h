#ifndef LTXTEXLIVEMANAGERDIALOG_H
#define LTXTEXLIVEMANAGERDIALOG_H

#include <QDialog>

#include <compile/LtxTexLiveManager>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

LTX_NAMESPACE

class LtxTexLiveManagerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LtxTexLiveManagerDialog(LtxTexLiveManager *manager, QWidget *parent = nullptr);

private slots:
    void onEnvironmentInspected(const LtxTexLiveEnvironmentInfo &info);
    void onTaskStarted(const QString &label);
    void onTaskFinished(bool success, const QString &summary);
    void appendConsole(const QString &chunk);
    void showHintBanner(const QString &hint);

private:
    void setupUi();
    void setBusy(bool busy);

    LtxTexLiveManager *m_mgr = nullptr;

    QLabel *m_tlmgrVerLabel = nullptr;
    QLabel *m_activeTreeLabel = nullptr;
    QLabel *m_texmfVarsLabel = nullptr;
    QLineEdit *m_repoEdit = nullptr;
    QTableWidget *m_toolsTable = nullptr;
    QLineEdit *m_kpseLookupEdit = nullptr;

    QLabel *m_hintBanner = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPlainTextEdit *m_console = nullptr;

    QPushButton *m_btnInspect = nullptr;
    QPushButton *m_btnSetRepo = nullptr;
    QPushButton *m_btnResetRepo = nullptr;
    QPushButton *m_btnKpseLookup = nullptr;
    QPushButton *m_btnSelfUpdate = nullptr;
    QPushButton *m_btnUpdateAll = nullptr;
    QPushButton *m_btnMktexlsr = nullptr;
    QPushButton *m_btnFmtutil = nullptr;
    QPushButton *m_btnUpdmap = nullptr;
    QPushButton *m_btnCheckAll = nullptr;
    QLineEdit *m_customArgsEdit = nullptr;
    QPushButton *m_btnRunCustom = nullptr;
    QPushButton *m_btnStop = nullptr;
};

LTX_END_NAMESPACE

#endif // LTXTEXLIVEMANAGERDIALOG_H
