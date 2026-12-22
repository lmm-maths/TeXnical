#ifndef LTXPACKAGEDIALOG_H
#define LTXPACKAGEDIALOG_H

#include <QDialog>
#include <QPair>

#include <LtxGlobals>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;
class QTableWidget;

LTX_NAMESPACE

class LtxPackageManager;

class LtxPackageDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LtxPackageDialog(LtxPackageManager *pkgManager, QWidget *parent = nullptr);

private slots:
    void onApplyStorageSettings();
    void onRefreshInstalled();
    void onSearchRemote();
    void onInstallSelected();
    void onRemoveSelected();
    void onUpdateAll();
    void onRefreshDatabase();
    void onInstalledListReady(const QList<QPair<QString, QString>> &packages);
    void onSearchResultsReady(const QList<QPair<QString, QString>> &packages);
    void onOperationFinished(bool success, const QString &summary);
    void onInstallFinished(bool success, const QStringList &installedPackages);
    void appendConsole(const QString &chunk);

private:
    void setupUi();
    void loadStorageSettings();
    void setBusyState(bool busy, const QString &statusText = QString());
    void populateTable(const QList<QPair<QString, QString>> &rows, bool installedView);
    QStringList selectedPackageNames() const;

    LtxPackageManager *m_pkgManager = nullptr;

    QRadioButton *m_rbBundled = nullptr;
    QRadioButton *m_rbUser = nullptr;
    QRadioButton *m_rbCustom = nullptr;
    QLineEdit *m_editCustomDir = nullptr;
    QPushButton *m_btnBrowseDir = nullptr;
    QPushButton *m_btnOpenTarget = nullptr;
    QCheckBox *m_chkAutoInstall = nullptr;
    QPushButton *m_btnApplyStorage = nullptr;

    QLineEdit *m_searchEdit = nullptr;
    QPushButton *m_btnSearchRemote = nullptr;
    QPushButton *m_btnShowInstalled = nullptr;
    QTableWidget *m_pkgTable = nullptr;

    QPushButton *m_btnInstall = nullptr;
    QPushButton *m_btnRemove = nullptr;
    QPushButton *m_btnUpdateAll = nullptr;
    QPushButton *m_btnMktexlsr = nullptr;
    QPushButton *m_btnStop = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPlainTextEdit *m_console = nullptr;

    bool m_showingInstalled = true;
    QList<QPair<QString, QString>> m_installedCache;
};

LTX_END_NAMESPACE

#endif // LTXPACKAGEDIALOG_H
