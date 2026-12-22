#if QT_VERSION_MAJOR <= 5
#include <QElapsedTimer>
#endif

#include <QEvent>
#include <QFileOpenEvent>

#include <LtxApplication>
#include <LtxSingleApplication>

LTX_NAMESPACE

/*!
    \class LtxApplication
    \inmodule TeXnical
    \brief Provides single-instance enforcement, inter-process messaging, and
    file-open event dispatch for TeXnical.

    LtxApplication subclasses QApplication to enforce single-instance execution
    semantics via a shared-memory lock block (\c QSharedMemory) and a local
    domain socket server (\c QLocalServer) managed by \l LtxSingleApplication.
    When an instance starts, it derives a deterministic IPC key from the
    application metadata and selected \l Mode flags, acquires or attaches to
    the shared memory segment, and elects itself either the primary instance
    (listening for incoming connections) or a secondary instance.

    If \a allowSecondary is \c false and a primary instance is already active,
    the newly launched process transmits a \c {NewInstance} handshake to the
    primary instance and terminates immediately with exit code \c 0. When
    \a allowSecondary is \c true, the secondary instance remains alive and may
    exchange framed messages with the primary instance via \l sendMessage().

    \note On Android and iOS (\c Q_OS_ANDROID, \c Q_OS_IOS), single-instance
    enforcement is unavailable; the constructor emits a warning and returns
    without initializing IPC resources.

    \sa LtxSingleApplication, QApplication
*/

/*!
    \enum LtxApplication::Mode

    This enum defines the scoping and naming flags used to derive the
    single-instance IPC identifier and control secondary-instance
    notifications.

    \value User
           Restricts the instance scope and \c QLocalServer socket permissions
           to the current operating system user (\c QLocalServer::UserAccessOption).
    \value System
           Scales the instance scope system-wide across user accounts
           (\c QLocalServer::WorldAccessOption).
    \value SecondaryNotification
           Causes a secondary instance started with \a allowSecondary set to
           \c true to connect to the primary instance and trigger
           \l instanceStarted().
    \value ExcludeAppVersion
           Omits \c QCoreApplication::applicationVersion() from the IPC key
           derivation hash, allowing different versions to share a single instance.
    \value ExcludeAppPath
           Omits the executable file path (or \c APPIMAGE environment variable
           on Linux) from the IPC key derivation hash.

    \sa Options
*/

/*!
    \typedef LtxApplication::Options
    \relates LtxApplication

    Typedef for \c {QFlags<Mode>}. Stores an OR combination of \l Mode values.
*/

/*!
    \enum LtxApplication::SendMode

    This enum specifies the blocking semantics of \l sendMessage() after a
    secondary instance receives frame acknowledgment from the primary instance.

    \value NonBlocking
           Returns immediately once the message payload is acknowledged by the
           primary instance.
    \value BlockUntilPrimaryExit
           Blocks indefinitely in \c QLocalSocket::waitForDisconnected() until
           the primary instance closes the connection or exits.
*/

/*!
    \fn void LtxApplication::instanceStarted()

    This signal is emitted by the primary instance when a new instance connects
    with \c NewInstance semantics, or when a secondary instance connects while
    \l {Mode::SecondaryNotification} is enabled.
*/

/*!
    \fn void LtxApplication::messageReceived(qint32 instanceId, QByteArray message)

    This signal is emitted by the primary instance when a complete framed
    \a message is received from the secondary instance identified by
    \a instanceId.
*/

/*!
    \fn void LtxApplication::fileOpenRequested(const QString &filePath)

    This signal is emitted when the platform delivers a \c QEvent::FileOpen
    request for \a filePath while a receiver is connected.
*/

/*!
    Constructs an LtxApplication object using command-line arguments \a argc
    and \a argv, configures application identity metadata, and initializes the
    single-instance coordination layer.

    If a primary instance is already running and \a allowSecondary is \c false,
    this constructor notifies the primary instance (waiting up to \a timeout
    milliseconds) and terminates the process with \c {::exit(0)}. If
    \a allowSecondary is \c true, this instance registers itself as a secondary
    instance and optionally notifies the primary instance when
    \l {Mode::SecondaryNotification} is set in \a options.

    If \a userData is non-empty, it is appended to the hash input used to
    generate the IPC server name so distinct application groups can run
    independently.

    \warning If the shared memory block cannot be created, attached, or locked,
    the process logs a critical error and terminates with \c {::exit(1)}.

    \note On Unix platforms, the constructor performs a transient attach-and-delete
    cycle prior to creation to reclaim stale System V / POSIX shared memory
    segments left behind by abnormal termination. If an existing block remains
    checksum-inconsistent for more than 5,000 ms, primary failure is assumed
    and the block is reinitialized.
*/
LtxApplication::LtxApplication(int &argc, char *argv[], bool allowSecondary, Options options, int timeout,
    const QString &userData)
    : QApplication(argc, argv),
      m_app(new LtxSingleApplication(this))
{
    setApplicationDisplayName(tr("TeXnical"));
    setApplicationName("TeXnical");
    setApplicationVersion(tr("%1.%2.%3").arg(LTX_VERSION_MAJOR).arg(LTX_VERSION_MINOR).arg(LTX_VERSION_PATCH));
    setObjectName("application");
    setOrganizationName(tr("Jason Cai"));
    setOrganizationDomain("lmm-maths.github.io");

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    qWarning() << "LtxApplication: the app may lack singleton features on Android or iOS.";
    return;
#endif

    m_app->appOptions = options;

    if (!userData.isEmpty())
        m_app->addAppData(userData);

    m_app->generateBlockServerName();
    LtxSingleApplication::randomSleep();

#ifdef Q_OS_UNIX
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    m_app->appMemory = new QSharedMemory(QNativeIpcKey(m_app->appBlockServerName));
#else
    m_app->appMemory = new QSharedMemory(m_app->appBlockServerName);
#endif
    m_app->appMemory->attach();
    delete m_app->appMemory;
#endif

#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    m_app->appMemory = new QSharedMemory(QNativeIpcKey(m_app->appBlockServerName));
#else
    m_app->appMemory = new QSharedMemory(m_app->appBlockServerName);
#endif

    if (m_app->appMemory->create(sizeof(LtxAppInstanceInfo))) {
        if (!m_app->appMemory->lock()) {
            qCritical() << "LtxApplication: Unable to lock memory block after create.";
            abortSafely();
        }

        m_app->initializeMemoryBlock();
    } else {
        if (m_app->appMemory->error() == QSharedMemory::AlreadyExists) {
            if (!m_app->appMemory->attach()) {
                qCritical() << "LtxApplication: Unable to attach to shared memory block.";
                abortSafely();
            }

            if (!m_app->appMemory->lock()) {
                qCritical() << "LtxApplication: Unable to lock memory block after attach.";
                abortSafely();
            }
        } else {
            qCritical() << "LtxApplication: Unable to create block.";
            abortSafely();
        }
    }

    auto *instance = static_cast<LtxAppInstanceInfo*>(m_app->appMemory->data());
    QElapsedTimer timer;
    timer.start();

    while (true) {
        if (m_app->blockChecksum() == instance->checksum)
            break;

        if (timer.elapsed() > 5000) {
            qWarning() << "LtxApplication: Shared memory block has been in an inconsistent state from"
                "more than 5s. Assuming primary instance failure.";
            m_app->initializeMemoryBlock();
        }

        if (!m_app->appMemory->unlock()) {
            qDebug() << "LtxApplication: Unable to unlock memory for random wait.";
            qDebug() << m_app->appMemory->errorString();
        }

        LtxSingleApplication::randomSleep();

        if (!m_app->appMemory->lock()) {
            qCritical() << "LtxApplication: Unable to lock memory after random wait.";
            abortSafely();
        }
    }

    if (!instance->primary) {
        m_app->startPrimary();

        if (!m_app->appMemory->unlock()) {
            qDebug() << "LtxApplication: Unable to unlock memory after primary start.";
            qDebug() << m_app->appMemory->errorString();
        }

        return;
    }

    if (allowSecondary) {
        m_app->startSecondary();

        if (m_app->appOptions & SecondaryNotification) {
            m_app->connectToPrimary(timeout, LtxSingleApplication::SecondaryInstance);
        }

        if (!m_app->appMemory->unlock()) {
            qDebug() << "LtxApplication: Unable to unlock memory after secondary start.";
            qDebug() << m_app->appMemory->errorString();
        }

        return;
    }

    if (!m_app->appMemory->unlock()) {
        qDebug() << "LtxApplication: Unable to unlock memory at the end of execution.";
        qDebug() << m_app->appMemory->errorString();
    }

    m_app->connectToPrimary(timeout, LtxSingleApplication::NewInstance);

    ::exit(0);
}

/*!
    Destroys the LtxApplication and releases its internal
    \l LtxSingleApplication coordinator. If this is the primary instance, the
    local socket server is closed and primary ownership flags in shared memory
    are cleared atomically under the shared-memory lock.
*/
LtxApplication::~LtxApplication()
{
    delete m_app;
}

/*!
    Returns \c true if this process is the primary application instance holding
    the active \c QLocalServer; otherwise returns \c false.
*/
bool LtxApplication::isPrimary() const
{
    return m_app->appServer != nullptr;
}

/*!
    Returns \c true if this process is a secondary application instance without
    an active \c QLocalServer; otherwise returns \c false.
*/
bool LtxApplication::isSecondary() const
{
    return m_app->appServer == nullptr;
}

/*!
    Returns the numeric instance identifier assigned to this process. The
    primary instance is always assigned \c 0; secondary instances receive
    monotonically incremented identifiers starting from \c 1.
*/
quint32 LtxApplication::instanceId() const
{
    return m_app->appInstanceNumber;
}

/*!
    Returns the operating system process identifier (PID) of the currently
    registered primary instance, or \c -1 if no primary instance is recorded in
    shared memory.
*/
qint64 LtxApplication::primaryPid() const
{
    return m_app->primaryPid();
}

/*!
    Returns the operating system username recorded for the primary instance in
    shared memory.
*/
QString LtxApplication::primaryUser() const
{
    return m_app->primaryUser();
}

/*!
    Returns the operating system username of the current process as resolved by
    \l LtxSingleApplication::getUsername().
*/
QString LtxApplication::currentUser() const
{
    return LtxSingleApplication::getUsername();
}

/*!
    Returns the list of custom user data strings supplied during IPC name
    generation.
*/
QStringList LtxApplication::userData() const
{
    return m_app->appData();
}

/*!
    Returns and clears the list of file paths received via
    \c QEvent::FileOpen before any receiver was connected to
    \l fileOpenRequested().
*/
QStringList LtxApplication::takePendingOpenFiles()
{
    QStringList out = m_pendingOpenFiles;
    m_pendingOpenFiles.clear();
    return out;
}

/*!
    \overload

    Encodes \a message as UTF-8 and forwards it to the primary instance with
    the given \a timeout in milliseconds and \a sendMode. Returns \c true if
    the message is delivered and acknowledged; otherwise returns \c false.
*/
bool LtxApplication::sendMessage(QString message, int timeout, LtxApplication::SendMode sendMode)
{
    return sendMessage(message.toUtf8(), timeout, sendMode);
}

/*!
    Transmits \a message to the primary instance over the local socket, waiting
    up to \a timeout milliseconds for connection and acknowledgment frames.

    Returns \c false immediately if called on the primary instance or if
    connection to the primary instance fails. \a sendMode controls whether the
    call returns upon acknowledgment or blocks until the primary disconnects.

    \sa messageReceived()
*/
bool LtxApplication::sendMessage(const QByteArray &message, int timeout, LtxApplication::SendMode sendMode)
{
    if (isPrimary())
        return false;
    if (!m_app->connectToPrimary(timeout, LtxSingleApplication::Reconnect))
        return false;

    return m_app->writeConfirmedMessage(timeout, message, sendMode);
}

/*!
    \reimp
*/
bool LtxApplication::event(QEvent *event)
{
    if (event->type() == QEvent::FileOpen) {
        auto *openEvent = static_cast<QFileOpenEvent *>(event);
        const QString filePath = openEvent->file();

        if (!filePath.isEmpty()) {
            if (receivers(SIGNAL(fileOpenRequested(QString))) > 0) {
                emit fileOpenRequested(filePath);
            } else if (!m_pendingOpenFiles.contains(filePath)) {
                m_pendingOpenFiles.append(filePath);
            }
        }

        return true;
    }

    return QApplication::event(event);
}

void LtxApplication::abortSafely()
{
    qCritical() << "LtxApplication: " << m_app->appMemory->error() << m_app->appMemory->errorString();
    ::exit(1);
}

LTX_END_NAMESPACE
