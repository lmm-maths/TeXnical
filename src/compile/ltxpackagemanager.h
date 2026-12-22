#ifndef LTXPACKAGEMANAGER_H
#define LTXPACKAGEMANAGER_H

#include <QObject>
#include <QProcess>
#include <QStringList>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxPackageManager : public QObject
{
    Q_OBJECT

public:
    enum class InstallMode
    {
        BundledTexmf = 0, // assets/texmf/ (when writable)
        UserDataTree = 1, // QStandardPaths::AppDataLocation + "/texmf-user"
        CustomDir    = 2  // User-chosen directory
    };

    explicit LtxPackageManager(QObject *parent = nullptr);
    ~LtxPackageManager() override;

    bool isBusy() const;

    static QString bundledTexmfRoot();
    static bool isBundledTexmfWritable();
    static QString defaultUserTexmfDir();

    static InstallMode configuredInstallMode();
    static InstallMode effectiveInstallMode();
    static void setConfiguredInstallMode(InstallMode mode);

    static QString customPackageDir();
    static void setCustomPackageDir(const QString &dirPath);

    static bool autoInstallEnabled();
    static void setAutoInstallEnabled(bool enabled);

    static QString resolvedTargetDir();
    static QString activeUserTexmfHome();
    static QString findTlmgrExecutable();

public slots:
    void resolveAndInstall(const QStringList &missingFiles);
    void installPackages(const QStringList &packages);
    void stop();
    void listInstalled();
    void searchPackages(const QString &query);
    void removePackages(const QStringList &packages);
    void updateAll();
    void runMktexlsr();

signals:
    void packageResolved(const QString &missingFile, const QStringList &candidatePackages);
    void installStarted(const QStringList &packages, const QString &targetDir);
    void installOutput(const QString &chunk);
    void installFinished(bool success, const QStringList &installedPackages);
    void installedListReady(const QList<QPair<QString, QString>> &packages);
    void searchResultsReady(const QList<QPair<QString, QString>> &packages);
    void operationFinished(bool success, const QString &summary);

private slots:
    void onReadyRead();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);

private:
    enum class Step
    {
        Idle,
        ResolvingFiles,
        InitUserTree,
        Installing,
        RefreshLsR,
        ListingInstalled,
        Searching,
        Removing,
        Updating
    };

    void startNextResolve();
    void beginUserTreeOrInstall();
    void startInstallProcess();
    QProcessEnvironment buildTlmgrEnvironment() const;
    static QStringList parseSearchOutput(const QString &stdoutText, const QString &missingFile);
    void startMktexlsr();
    static QString findMktexlsrExecutable();

private:
    QProcess *m_process = nullptr;
    Step m_step = Step::Idle;
    QStringList m_pendingFiles;
    QString m_currentResolvingFile;
    QString m_resolveBuffer;
    QStringList m_packagesToInstall;
    static QList<QPair<QString, QString>> parsePackageListOutput(const QString &stdoutText, bool installedFormat);
};

LTX_END_NAMESPACE

#endif // LTXPACKAGEMANAGER_H
