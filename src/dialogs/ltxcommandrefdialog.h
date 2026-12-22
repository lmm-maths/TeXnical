#ifndef LTXCOMMANDREFDIALOG_H
#define LTXCOMMANDREFDIALOG_H

#include <QDialog>
#include <QHash>
#include <QStringList>

#include <LtxGlobals>

class QComboBox;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QTextBrowser;
class QUrl;

LTX_NAMESPACE

class LtxCommandRefDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LtxCommandRefDialog(QWidget *parent = nullptr);

    void openForToken(const QString &rawToken);
    void openOverview();

signals:
    void insertSnippetRequested(const QString &snippet, bool isEnvironment);

private slots:
    void rebuildList();
    void onItemSelected(QListWidgetItem *current, QListWidgetItem *previous);
    void onAnchorClicked(const QUrl &url);
    void onInsertClicked();

private:
    void setupUi();
    void buildPackageIndex();
    void showOverviewPage();
    void showCommandPage(const QString &cmd);
    void showEnvironmentPage(const QString &envName);

private:
    QLineEdit *m_searchEdit = nullptr;
    QComboBox *m_pkgFilter = nullptr;
    QComboBox *m_scopeFilter = nullptr;
    QListWidget *m_list = nullptr;
    QTextBrowser *m_browser = nullptr;
    QPushButton *m_btnInsert = nullptr;

    QHash<QString, QStringList> m_packageCommands;
    QString m_selectedToken;
    bool m_selectedIsEnv = false;
};

LTX_END_NAMESPACE

#endif // LTXCOMMANDREFDIALOG_H
