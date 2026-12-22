#ifndef LTXLOGDRAWER_H
#define LTXLOGDRAWER_H

#include <atomic>
#include <functional>
#include <memory>

#include <QFutureWatcher>
#include <QHash>
#include <QList>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <LtxGlobals>

class QFrame;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

LTX_NAMESPACE

struct LtxLogEntry
{
    enum Severity
    {
        Error,
        Warning,
        BadBox
    };

    Severity severity = Error;
    QString file;
    int line = 0;
    QString message;
};

struct LtxSearchHit
{
    int line0 = 0;
    int col0 = 0;
    int length = 0;
    QString preview;
};

struct LtxSearchFileResult
{
    QString filePath;
    QString relPath;
    QVector<LtxSearchHit> hits;
};

class LtxLogDrawer : public QWidget
{
    Q_OBJECT

public:
    using OpenBuffersProvider = std::function<QHash<QString, QString>()>;

    explicit LtxLogDrawer(QWidget *parent = nullptr);
    ~LtxLogDrawer() override;

    void setEntries(const QList<LtxLogEntry> &entries);
    void setRawLog(const QString &logText);
    void appendRawLog(const QString &chunk);
    void clear();

    void showMissingPackages(const QStringList &files, const QString &targetDir);
    void hidePackageBanner();
    void setInstallingPackage(bool installing);

    int errorCount() const;
    int warningCount() const;
    void showRawLogTab();

    void setProjectDirectory(const QString &projectDir);
    void setOpenBuffersProvider(OpenBuffersProvider provider);
    void focusProjectSearch(const QString &initialQuery = QString());

    QString selectedDiagnosticHelpHint() const;

signals:
    void issueActivated(const QString &filePath, int line);
    void closeRequested();
    void installPackagesRequested(const QStringList &files);
    void changePackageLocationRequested();
    void searchMatchActivated(const QString &filePath, int line0, int col0, int matchLen);

private slots:
    void onCellDoubleClicked(int row, int column);
    void startProjectSearch();
    void stopProjectSearch();
    void onSearchFinished();
    void onSearchItemActivated(QTreeWidgetItem *item, int column);

private:
    void setupUi();
    void connectSignals();
    void updateSummaryLabel();

private:
    QLabel *m_summaryLabel;
    QPushButton *m_btnClear;
    QPushButton *m_btnClose;

    QFrame *m_pkgBanner;
    QLabel *m_pkgLabel;
    QPushButton *m_btnChangeLocation;
    QPushButton *m_btnInstallPkg;
    QPushButton *m_btnDismissPkg;
    QStringList m_missingFiles;

    QTabWidget *m_tabs;
    QTableWidget *m_issuesTable;
    QPlainTextEdit *m_rawLogEdit;

    //******* Project search tab

    QWidget *m_searchTab = nullptr;
    QLineEdit *m_searchQueryEdit = nullptr;
    QLineEdit *m_searchFilterEdit = nullptr;
    QToolButton *m_btnSearchCase = nullptr;
    QToolButton *m_btnSearchWord = nullptr;
    QToolButton *m_btnSearchRegex = nullptr;
    QPushButton *m_btnRunSearch = nullptr;
    QPushButton *m_btnStopSearch = nullptr;
    QLabel *m_searchStatusLabel = nullptr;
    QTreeWidget *m_searchTree = nullptr;

    QString m_projectDir;
    OpenBuffersProvider m_openBuffersProvider;
    QFutureWatcher<QVector<LtxSearchFileResult>> *m_searchWatcher = nullptr;
    std::shared_ptr<std::atomic_bool> m_searchCancel;

    int m_errorCount;
    int m_warningCount;
};

LTX_END_NAMESPACE

#endif // LTXLOGDRAWER_H
