#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QThread>
#include <QElapsedTimer>

#include <LtxSingleApplication>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#include <windows.h>
#include <lmcons.h>
#endif

#ifdef Q_OS_UNIX
#include <unistd.h>
#include <sys/types.h>
#include <pwd.h>
#endif

#if QT_VERSION_MAJOR <= 5
#include <QDataStream>
#endif

LTX_NAMESPACE

/*!
    \struct LtxAppConnectionInfo
    \inmodule TeXnical
    \brief Tracks per-socket framing state on the primary instance's local server.

    Each accepted \c QLocalSocket is associated with an LtxAppConnectionInfo
    record in \c appConnectionMap storing the expected payload length in bytes
    (\a messageLength), the authenticated peer's numeric \a instanceId, and
    the current protocol state machine \a stage (\l LtxSingleApplication::ConnectionStage).
*/

/*!
    \struct LtxAppInstanceInfo
    \inmodule TeXnical
    \brief Defines the fixed-layout shared memory coordination block.

    This POD structure resides inside the \c QSharedMemory segment shared by
    all instances sharing the same IPC key. Access must be serialized with
    \c QSharedMemory::lock() and \c QSharedMemory::unlock().

    \list
        \li \a primary indicates whether a primary instance currently owns the
            local socket server.
        \li \a primaryPid stores the process identifier of the primary instance,
            or \c -1 when no primary is active.
        \li \a primaryUser stores a null-terminated UTF-8 username buffer
            (maximum 128 bytes) identifying the owner of the primary process.
        \li \a secondary tracks the highest assigned secondary instance counter.
        \li \a checksum stores the CRC-16 checksum (\c qChecksum()) computed over
            all preceding bytes up to \c {offsetof(LtxAppInstanceInfo, checksum)}.
    \endlist
*/

/*!
    \class LtxSingleApplication
    \inmodule TeXnical
    \brief Implements the shared-memory election and framed local-socket IPC
    protocol backing \l LtxApplication.

    LtxSingleApplication encapsulates the low-level Qt IPC primitives required
    to enforce single-instance execution across Windows and Unix-like operating
    systems. It coordinates process roles via \c QSharedMemory guarded by a
    CRC-16 integrity checksum (\c qChecksum()), derives a collision-resistant
    local server name via \c QCryptographicHash, and implements a two-phase
    length-prefixed, acknowledgment-confirmed message protocol over
    \c QLocalServer and \c QLocalSocket using \c QDataStream (version
    \c QDataStream::Qt_5_6).

    The handshake and message exchange follow a strict four-stage state machine
    defined by \l ConnectionStage:
    \list 1
        \li \l StageInitHeader: Reads an 8-byte \c quint64 length prefix for
            the initialization frame and replies with a single-byte \c {'\n'}
            acknowledgment.
        \li \l StageInitBody: Validates the server name, \l ConnectionType,
            instance ID, and trailing CRC-16 checksum. Emits
            \l LtxApplication::instanceStarted() when applicable and replies
            with an acknowledgment.
        \li \l StageConnectedHeader: Reads an 8-byte \c quint64 length prefix
            for a subsequent payload frame and replies with an acknowledgment.
        \li \l StageConnectedBody: Reads the complete payload, emits
            \l LtxApplication::messageReceived(), replies with an
            acknowledgment, and transitions back to \l StageConnectedHeader.
    \endlist

    \note On Qt 6.3 and later, \l generateBlockServerName() seeds the hash with
    the literal \c {"SingleApplication"} domain salt (and \c {"LtxApplication"}
    on earlier Qt versions) to maintain wire-level server-name derivation
    consistency. SHA-256 is used on Windows and Linux; MD5 is used on macOS to
    stay within platform Unix-domain socket path limits.

    \sa LtxApplication, QSharedMemory, QLocalServer, QLocalSocket
*/

/*!
    \enum LtxSingleApplication::ConnectionType

    This enum identifies the intent declared by a client process in the
    initialization handshake frame.

    \value InvalidConnection
           Sentinel value representing an uninitialized or malformed connection type.
    \value NewInstance
           A newly started process requesting primary notification before exiting.
    \value SecondaryInstance
           A permitted secondary instance registering its startup when
           \l {LtxApplication::SecondaryNotification} is enabled.
    \value Reconnect
           An existing secondary instance reconnecting to deliver an IPC payload
           via \l LtxApplication::sendMessage().
*/

/*!
    \enum LtxSingleApplication::ConnectionStage

    This enum represents the current receive state of a connected client socket
    in the primary instance's framing state machine.

    \value StageInitHeader
           Awaiting the 64-bit length prefix of the initialization message.
    \value StageInitBody
           Awaiting the serialized initialization message body and checksum.
    \value StageConnectedHeader
           Handshake complete; awaiting the 64-bit length prefix of the next
           application message.
    \value StageConnectedBody
           Awaiting the full application message payload specified by the header.
*/

/*!
    Constructs an LtxSingleApplication coordinator bound to \a parent,
    initializing all IPC handles to \c nullptr and \c appInstanceNumber to \c 0.
*/
LtxSingleApplication::LtxSingleApplication(LtxApplication *parent)
    : m_parent(parent)
{
    appServer = nullptr;
    appSocket = nullptr;
    appMemory = nullptr;
    appInstanceNumber = 0;
}

/*!
    Destroys the LtxSingleApplication coordinator.

    Closes and deletes any active client socket. If a shared-memory block is
    attached, locks the segment, clears primary ownership metadata and updates
    the block checksum when this instance owns \c appServer, then unlocks and
    releases the shared-memory handle.
*/
LtxSingleApplication::~LtxSingleApplication()
{
    if (appSocket != nullptr) {
        appSocket->close();
        delete appSocket;
    }

    if (appMemory != nullptr) {
        appMemory->lock();
        auto *instance = static_cast<LtxAppInstanceInfo*>(appMemory->data());

        if (appServer != nullptr) {
            appServer->close();
            delete appServer;
            instance->primary = false;
            instance->primaryPid = -1;
            instance->primaryUser[0] = '\0';
            instance->checksum = blockChecksum();
        }

        appMemory->unlock();
        delete appMemory;
    }
}

/*!
    Returns the operating system username of the calling process.

    On Windows, queries \c GetUserNameW() and falls back to the \c USERNAME
    environment variable. On Unix platforms, queries \c getpwuid() for the
    effective user ID (\c geteuid()) and falls back to the \c USER environment
    variable.
*/
QString LtxSingleApplication::getUsername()
{
#ifdef Q_OS_WIN
    wchar_t username[UNLEN + 1];
    DWORD usernameLength = UNLEN + 1;
    if (GetUserNameW(username, &usernameLength))
        return QString::fromWCharArray(username);
#if QT_VERSION < QT_VERSION_CHECK(5, 10, 0)
    return QString::fromLocal8Bit(qgetenv("USERNAME"));
#else
    return qEnvironmentVariable("USERNAME");
#endif
#endif

#ifdef Q_OS_UNIX
    QString username;
    uid_t uid = geteuid();
    struct passwd *password = getpwuid(uid);

    if (password)
        username = QString::fromLocal8Bit(password->pw_name);

    if (username.isEmpty()) {
#if QT_VERSION < QT_VERSION_CHECK(5, 10, 0)
        username = QString::fromLocal8Bit(qgetenv("USER"));
#else
        username = qEnvironmentVariable("USER");
#endif
    }

    return username;
#endif
}

/*!
    Suspends the calling thread for a pseudo-random interval between 8 ms and
    17 ms inclusive to reduce contention during shared-memory election and
    local-socket connection retries.
*/
void LtxSingleApplication::randomSleep()
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
    QThread::msleep(QRandomGenerator::global()->bounded(8u, 18u));
#else
    qsrand(QDateTime::currentMSecsSinceEpoch() % std::numeric_limits<uint>::max());
    QThread::msleep(qrand() % 11 + 8);
#endif
}

/*!
    Appends \a data to the internal list of custom discriminator strings folded
    into the IPC server name by \l generateBlockServerName().
*/
void LtxSingleApplication::addAppData(const QString &data)
{
    appDataList.push_back(data);
}

/*!
    Returns the list of custom discriminator strings previously registered via
    \l addAppData().
*/
QStringList LtxSingleApplication::appData() const
{
    return appDataList;
}

/*!
    Computes and returns the CRC-16 checksum (\c qChecksum()) over the
    \l LtxAppInstanceInfo header fields preceding \c checksum. The caller must
    hold the shared-memory lock while invoking this method.
*/
quint16 LtxSingleApplication::blockChecksum() const
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    quint16 checksum =
        qChecksum(QByteArray(static_cast<const char*>(appMemory->constData()), offsetof(LtxAppInstanceInfo, checksum)));
#else
    quint16 checksum =
        qChecksum(static_cast<const char*>(appMemory->constData()), offsetof(TpAppInstanceInfo, checksum));
#endif

    return checksum;
}

/*!
    Establishes a local-socket connection to the primary instance and transmits
    a checksum-verified initialization frame declaring \a connectionType.

    Retries with randomized backoff until connected or until \a millisecs
    milliseconds have elapsed. Returns \c true if the connection is established
    and the initialization frame is acknowledged; otherwise returns \c false.
*/
bool LtxSingleApplication::connectToPrimary(int millisecs, LtxSingleApplication::ConnectionType connectionType)
{
    QElapsedTimer timer;
    timer.start();

    if (appSocket == nullptr)
        appSocket = new QLocalSocket();
    if (appSocket->state() == QLocalSocket::ConnectedState)
        return true;
    if (appSocket->state() != QLocalSocket::ConnectedState) {
        while (true) {
            randomSleep();
            if (appSocket->state() != QLocalSocket::ConnectingState)
                appSocket->connectToServer(appBlockServerName);
            if (appSocket->state() == QLocalSocket::ConnectingState)
                appSocket->waitForConnected(static_cast<int>(millisecs - timer.elapsed()));
            if (appSocket->state() == QLocalSocket::ConnectedState)
                break;
            if (timer.elapsed() >= millisecs)
                return false;
        }
    }

    QByteArray initMessage;
    QDataStream writeStream(&initMessage, QIODevice::WriteOnly);

#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
    writeStream.setVersion(QDataStream::Qt_5_6);
#endif

    writeStream << appBlockServerName.toLatin1();
    writeStream << static_cast<quint8>(connectionType);
    writeStream << appInstanceNumber;

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    quint16 checksum = qChecksum(QByteArray(initMessage.constData(), static_cast<quint32>(initMessage.length())));
#else
    quint16 checksum = qChecksum(initMessage.constData(), static_cast<quint32>(initMessage.length()));
#endif
    writeStream << checksum;

    return writeConfirmedMessage(static_cast<int>(millisecs - timer.elapsed()), initMessage);
}

/*!
    Computes and stores the URL-safe Base64-encoded IPC identifier in
    \c appBlockServerName (replacing \c {'/'} with \c {'_'}).

    The cryptographic digest incorporates the domain salt, application name,
    organization name and domain, optional \l appData() strings, and—unless
    excluded by \l LtxApplication::Options—the application version and
    executable path (normalized to lowercase on Windows, or replaced by
    \c APPIMAGE when set on Linux). When \l {LtxApplication::User} is enabled,
    the current username is also included.
*/
void LtxSingleApplication::generateBlockServerName()
{
#if defined(Q_OS_MACOS) || defined(Q_OS_DARWIN)
    QCryptographicHash appData(QCryptographicHash::Md5);
#else
    QCryptographicHash appData(QCryptographicHash::Sha256);
#endif

#if QT_VERSION < QT_VERSION_CHECK(6, 3, 0)
    appData.addData("LtxApplication", 17);
#else
    appData.addData(QByteArrayView{"SingleApplication"});
#endif

    appData.addData(LtxApplication::QApplication::applicationName().toUtf8());
    appData.addData(LtxApplication::QApplication::organizationName().toUtf8());
    appData.addData(LtxApplication::QApplication::organizationDomain().toUtf8());

    if (!appDataList.isEmpty())
        appData.addData(appDataList.join(QString()).toUtf8());

    if (!(appOptions & LtxApplication::ExcludeAppVersion)) {
        appData.addData(LtxApplication::QApplication::applicationVersion().toUtf8());
    }

    if (!(appOptions & LtxApplication::ExcludeAppPath)) {
#if defined(Q_OS_WIN)
        appData.addData(LtxApplication::QApplication::applicationFilePath().toLower().toUtf8());
#elif defined(Q_OS_LINUX)
        const QByteArray appImagePath = qgetenv("APPIMAGE");

        if (appImagePath.isEmpty())
            appData.addData(LtxApplication::QApplication::applicationFilePath().toUtf8());
        else
            appData.addData(appImagePath);
#else
        appData.addData(LtxApplication::QApplication::applicationFilePath().toUtf8());
#endif
    }

    if (appOptions & LtxApplication::User) {
        appData.addData(getUsername().toUtf8());
    }

    appBlockServerName = QString::fromUtf8(appData.result().toBase64().replace("/", "_"));
}

/*!
    Resets the \l LtxAppInstanceInfo shared-memory block to a clean state with
    no primary owner, a secondary counter of \c 0, an empty username, and a
    freshly computed checksum. The caller must hold the shared-memory lock.
*/
void LtxSingleApplication::initializeMemoryBlock() const
{
    auto *instance = static_cast<LtxAppInstanceInfo*>(appMemory->data());

    instance->primary = false;
    instance->secondary = 0;
    instance->primaryPid = -1;
    instance->primaryUser[0] = '\0';
    instance->checksum = blockChecksum();
}

/*!
    Returns \c true if \a socket is tracked in \c appConnectionMap and has at
    least the expected frame length of bytes available for reading; otherwise
    returns \c false.
*/
bool LtxSingleApplication::isFrameComplete(QLocalSocket *socket)
{
    if (!appConnectionMap.contains(socket))
        return false;

    LtxAppConnectionInfo &info = appConnectionMap[socket];
    if (socket->bytesAvailable() < (qint64)(info.messageLength))
        return false;
    return true;
}

/*!
    Locks the shared-memory segment, reads and returns the recorded primary
    process identifier, and releases the lock.
*/
qint64 LtxSingleApplication::primaryPid() const
{
    qint64 pid;

    appMemory->lock();
    auto *instance = static_cast<LtxAppInstanceInfo*>(appMemory->data());
    pid = instance->primaryPid;
    appMemory->unlock();

    return pid;
}

/*!
    Locks the shared-memory segment, reads and returns the recorded primary
    username as a UTF-8 QString, and releases the lock.
*/
QString LtxSingleApplication::primaryUser() const
{
    QByteArray username;

    appMemory->lock();
    auto *instance = static_cast<LtxAppInstanceInfo*>(appMemory->data());
    username = instance->primaryUser;
    appMemory->unlock();

    return QString::fromUtf8(username);
}

/*!
    Promotes this instance to primary ownership in the locked shared-memory
    block, removes any stale socket server with the same name, configures
    \c QLocalServer socket access permissions according to
    \l {LtxApplication::User}, starts listening on \c appBlockServerName, and
    connects \c QLocalServer::newConnection() to \l onConnectionEstablished().
*/
void LtxSingleApplication::startPrimary()
{
    auto *instance = static_cast<LtxAppInstanceInfo*>(appMemory->data());

    instance->primary = true;
    instance->primaryPid = QApplication::applicationPid();
    qstrncpy(instance->primaryUser, getUsername().toUtf8().data(), sizeof(instance->primaryUser));

    instance->checksum = blockChecksum();
    appInstanceNumber = 0;

    QLocalServer::removeServer(appBlockServerName);
    appServer = new QLocalServer();

    if (appOptions & LtxApplication::User)
        appServer->setSocketOptions(QLocalServer::UserAccessOption);
    else
        appServer->setSocketOptions(QLocalServer::WorldAccessOption);

    appServer->listen(appBlockServerName);

    connect(appServer, &QLocalServer::newConnection,
            this, &LtxSingleApplication::onConnectionEstablished);
}

/*!
    Increments the secondary instance counter in the locked shared-memory
    block, updates the block checksum, and assigns the resulting identifier to
    \c appInstanceNumber.
*/
void LtxSingleApplication::startSecondary()
{
    auto *instance = static_cast<LtxAppInstanceInfo*>(appMemory->data());

    instance->secondary++;
    instance->checksum = blockChecksum();
    appInstanceNumber = instance->secondary;
}

/*!
    Reads and validates the initialization frame from \a socket once complete.

    Verifies stream status, matching \c appBlockServerName, and CRC-16 checksum;
    closes \a socket if validation fails. On success, records the peer's
    \c instanceId, transitions the connection to \l StageConnectedHeader, emits
    \l LtxApplication::instanceStarted() when required by \l ConnectionType and
    \l LtxApplication::Options, and sends an acknowledgment byte.
*/
void LtxSingleApplication::readInitMessageBody(QLocalSocket *socket)
{
    if (!isFrameComplete(socket))
        return;

    QByteArray messageBytes = socket->readAll();
    QDataStream readStream(messageBytes);

#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
    readStream.setVersion(QDataStream::Qt_5_6);
#endif

    QByteArray latin1Name;
    readStream >> latin1Name;

    ConnectionType connectionType = InvalidConnection;
    quint8 connectionTypeValue = InvalidConnection;
    readStream >> connectionTypeValue;
    connectionType = static_cast<ConnectionType>(connectionTypeValue);

    quint32 instanceId = 0;
    readStream >> instanceId;

    quint16 messageChecksum = 0;
    readStream >> messageChecksum;

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const quint16 actualChecksum =
        qChecksum(QByteArray(messageBytes.constData(), static_cast<quint32>(messageBytes.length() - sizeof(quint16))));
#else
    const quint16 actualChecksum =
        qChecksum(messageBytes.constData(), static_cast<quint32>(messageBytes.length() - sizeof(quint16)));
#endif

    bool isValid = readStream.status() == QDataStream::Ok && QLatin1String(latin1Name) == appBlockServerName &&
        messageChecksum == actualChecksum;

    if (!isValid) {
        socket->close();
        return;
    }

    LtxAppConnectionInfo &info = appConnectionMap[socket];
    info.instanceId = instanceId;
    info.stage = StageConnectedHeader;

    if (connectionType == NewInstance ||
        (connectionType == SecondaryInstance && appOptions & LtxApplication::SecondaryNotification))
        emit m_parent->instanceStarted();

    writeAcknowledgement(socket);
}

/*!
    Reads an 8-byte \c quint64 payload length prefix from \a socket if
    available, records the length, transitions the connection state to
    \a nextStage, and sends an acknowledgment byte.
*/
void LtxSingleApplication::readMessageHeader(QLocalSocket *socket, LtxSingleApplication::ConnectionStage nextStage)
{
    if (!appConnectionMap.contains(socket))
        return;
    if (socket->bytesAvailable() < (qint64)(sizeof(quint64)))
        return;

    QDataStream headerStream(socket);

#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
    headerStream.setVersion(QDataStream::Qt_5_6);
#endif

    quint64 messageLength = 0;
    headerStream >> messageLength;
    LtxAppConnectionInfo &info = appConnectionMap[socket];
    info.stage = nextStage;
    info.messageLength = messageLength;

    writeAcknowledgement(socket);
}

/*!
    Writes a single newline delimiter byte (\c {'\n'}) to \a socket to confirm
    receipt of a header or message frame.
*/
void LtxSingleApplication::writeAcknowledgement(QLocalSocket *socket)
{
    socket->putChar('\n');
}

/*!
    Writes \a message to \c appSocket, flushes the buffer, and waits up to
    \a millisecs milliseconds for a single-byte acknowledgment from the primary
    instance. Returns \c true if acknowledged; otherwise returns \c false.
*/
bool LtxSingleApplication::writeConfirmedFrame(int millisecs, const QByteArray &message)
{
    appSocket->write(message);
    appSocket->flush();

    bool result = appSocket->waitForReadyRead(millisecs);

    if (result) {
        appSocket->read(1);
        return true;
    }

    return false;
}

/*!
    Sends \a message prefixed with its 64-bit byte length using two
    acknowledgment-confirmed frames within a combined budget of \a millisecs
    milliseconds.

    If \a sendMode is \l {LtxApplication::BlockUntilPrimaryExit}, blocks after
    confirmation until the primary instance disconnects. Returns \c true if
    both header and payload frames are acknowledged; otherwise returns
    \c false.
*/
bool LtxSingleApplication::writeConfirmedMessage(int millisecs, const QByteArray& message,
    LtxApplication::SendMode sendMode)
{
    QElapsedTimer timer;
    timer.start();

    QByteArray header;
    QDataStream headerStream(&header, QIODevice::WriteOnly);

#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
    headerStream.setVersion(QDataStream::Qt_5_6);
#endif

    headerStream << static_cast<quint64>(message.length());

    if (!writeConfirmedFrame(static_cast<int>(millisecs - timer.elapsed()), header))
        return false;

    const bool result = writeConfirmedFrame(static_cast<int>(millisecs - timer.elapsed()), message);

    if (appSocket && sendMode == LtxApplication::BlockUntilPrimaryExit)
        appSocket->waitForDisconnected(-1);

    return result;
}

/*!
    Drains any remaining unread payload bytes from \a socket belonging to
    \a instanceId by forwarding to \l onDataAvailable() when the socket is
    about to close.
*/
void LtxSingleApplication::onClientConnectionClosed(QLocalSocket *socket, quint32 instanceId)
{
    if (socket->bytesAvailable() > 0)
        onDataAvailable(socket, instanceId);
}

/*!
    Accepts the next pending connection from \c appServer, registers an
    \l LtxAppConnectionInfo entry initialized to \l StageInitHeader, and
    connects socket lifecycle and \c readyRead() signals to drive the framing
    state machine and automatic cleanup on disconnect.
*/
void LtxSingleApplication::onConnectionEstablished()
{
    QLocalSocket *nextSocket = appServer->nextPendingConnection();
    appConnectionMap.insert(nextSocket, LtxAppConnectionInfo());

    connect(nextSocket,
            &QLocalSocket::aboutToClose,
            this,
            [nextSocket, this](){
                auto &info = appConnectionMap[nextSocket];
                onClientConnectionClosed(nextSocket, info.instanceId);
            });

    connect(nextSocket,
            &QLocalSocket::disconnected,
            nextSocket,
            &QLocalSocket::deleteLater);

    connect(nextSocket,
            &QLocalSocket::destroyed,
            this,
            [nextSocket, this](){
                appConnectionMap.remove(nextSocket);
            });

    connect(nextSocket,
            &QLocalSocket::readyRead,
            this,
            [nextSocket, this](){
                auto &info = appConnectionMap[nextSocket];

                switch (info.stage) {
                case StageInitHeader:
                    readMessageHeader(nextSocket, StageInitBody);
                    break;
                case StageInitBody:
                    readInitMessageBody(nextSocket);
                    break;
                case StageConnectedHeader:
                    readMessageHeader(nextSocket, StageConnectedBody);
                    break;
                case StageConnectedBody:
                    onDataAvailable(nextSocket, info.instanceId);
                    break;
                default:
                    break;
                }
            });
}

/*!
    Reads a completed payload frame from \a socket, sends an acknowledgment
    byte, resets the connection stage to \l StageConnectedHeader, and emits
    \l LtxApplication::messageReceived() with \a instanceId and the payload.
*/
void LtxSingleApplication::onDataAvailable(QLocalSocket *socket, quint32 instanceId)
{
    if (!isFrameComplete(socket))
        return;

    const QByteArray message = socket->readAll();

    writeAcknowledgement(socket);
    LtxAppConnectionInfo &info = appConnectionMap[socket];
    info.stage = StageConnectedHeader;
    emit m_parent->messageReceived(instanceId, message);
}

LTX_END_NAMESPACE
