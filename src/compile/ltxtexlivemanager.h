#ifndef LTXTEXLIVEMANAGER_H
#define LTXTEXLIVEMANAGER_H

#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <LtxGlobals>

LTX_NAMESPACE

struct LtxTexToolStatus
{
    QString name;
    QString path;
    bool found = false;
};

struct LtxTexLiveEnvironmentInfo
{
    QString tlmgrVersionLine;
    QString repositoryUrl;
    QString activeTreeLabel;
    QString bundledRoot;
    bool bundledWritable = false;
    QString texmfHome;
    QString texmfVar;
    QString texmfConfig;
    QList<LtxTexToolStatus> tools;
};

class LtxTexLiveManager : public QObject
{
    Q_OBJECT

public:
    explicit LtxTexLiveManager(QObject *parent = nullptr);
    ~LtxTexLiveManager() override;

    bool isBusy() const;
    static QString findTexTool(const QString &baseName);

public slots:
    void inspectEnvironment();
    void updateTlmgrSelf();
    void updateAllPackages();
    void setRepositoryUrl(const QString &repoUrl);
    void refreshFilenameDb();
    void rebuildFormats();
    void rebuildFontMaps();
    void runTlmgrCheckAll();
    void lookupFileKpsewhich(const QString &filename);
    void runCustomTlmgr(const QStringList &args);
    void stop();

signals:
    void environmentInspected(const LtxTexLiveEnvironmentInfo &info);
    void outputReceived(const QString &chunk);
    void taskStarted(const QString &label);
    void taskFinished(bool success, const QString &summary);
    void diagnosticHint(const QString &hintMessage);

private slots:
    void onReadyRead();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);

private:
    enum class Task
    {
        Idle,
        InspectTlmgrVersion,
        InspectRepo,
        InspectKpseVars,
        TlmgrSelfUpdate,
        TlmgrUpdateAll,
        SetRepo,
        Mktexlsr,
        Fmtutil,
        Updmap,
        TlmgrCheck,
        KpsewhichLookup,
        CustomTlmgr
    };

    QProcessEnvironment buildEnvironment() const;
    void startTask(Task task, const QString &label, const QString &exe, const QStringList &args, bool captureStdout);
    void analyzeOutputForHints(const QString &text);

    QProcess *m_process = nullptr;
    Task m_task = Task::Idle;
    QString m_captureBuffer;
    bool m_captureMode = false;
    LtxTexLiveEnvironmentInfo m_pendingInfo;
    int m_kpseVarIdx = 0;
};

LTX_END_NAMESPACE

#endif // LTXTEXLIVEMANAGER_H
