#ifndef LTXSINGLEAPPLICATION_H
#define LTXSINGLEAPPLICATION_H

#include <QLocalServer>
#include <QLocalSocket>
#include <QSharedMemory>

#include <LtxApplication>

LTX_NAMESPACE

struct LtxAppConnectionInfo
{
    qint64 messageLength = 0;
    quint32 instanceId = 0;
    quint8 stage = 0;
};

struct LtxAppInstanceInfo
{
    bool primary;
    qint64 primaryPid;
    char primaryUser[128];
    quint32 secondary;
    quint16 checksum;
};

class LtxSingleApplication : public QObject
{
    Q_OBJECT

public:
    enum ConnectionType : quint8
    {
        InvalidConnection = 0,
        NewInstance = 1,
        SecondaryInstance = 2,
        Reconnect = 3
    };
    Q_ENUM(ConnectionType)

    enum ConnectionStage : quint8
    {
        StageInitHeader = 0,
        StageInitBody = 1,
        StageConnectedHeader = 2,
        StageConnectedBody = 3
    };
    Q_ENUM(ConnectionStage)

public:
    LtxSingleApplication(LtxApplication *parent);
    ~LtxSingleApplication() override;

public:
    static QString getUsername();
    static void randomSleep();

public:
    void addAppData(const QString &data);
    QStringList appData() const;
    quint16 blockChecksum() const;
    bool connectToPrimary(int millisecs, ConnectionType connectionType);
    void generateBlockServerName();
    void initializeMemoryBlock() const;
    bool isFrameComplete(QLocalSocket *socket);
    qint64 primaryPid() const;
    QString primaryUser() const;
    void startPrimary();
    void startSecondary();
    void readInitMessageBody(QLocalSocket *socket);
    void readMessageHeader(QLocalSocket *socket, ConnectionStage nextStage);
    void writeAcknowledgement(QLocalSocket *socket);
    bool writeConfirmedFrame(int millisecs, const QByteArray &message);
    bool writeConfirmedMessage(int millisecs, const QByteArray &message,
        LtxApplication::SendMode sendMode = LtxApplication::SendMode::NonBlocking);

public slots:
    void onClientConnectionClosed(QLocalSocket *socket, quint32 instanceId);
    void onConnectionEstablished();
    void onDataAvailable(QLocalSocket *socket, quint32 instanceId);

public:
    QSharedMemory *appMemory;
    QLocalSocket *appSocket;
    QLocalServer *appServer;
    quint32 appInstanceNumber;
    QString appBlockServerName;
    LtxApplication::Options appOptions;
    QMap<QLocalSocket*, LtxAppConnectionInfo> appConnectionMap;
    QStringList appDataList;

private:
    LtxApplication *m_parent;
};

LTX_END_NAMESPACE

#endif // LTXSINGLEAPPLICATION_H
