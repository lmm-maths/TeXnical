#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

#include <compile/LtxCompiler>
#include <compile/LtxPackageManager>

LTX_NAMESPACE

/*!
    \class LtxPackageManager
    \inmodule TeXnical
    \brief Wraps \c tlmgr and \c mktexlsr to resolve and manage TeX Live packages.

    LtxPackageManager runs \c tlmgr and \c mktexlsr asynchronously via QProcess
    to search for, install, remove, list, and update TeX Live packages. It
    supports installing directly into the bundled \c texmf-dist tree (when
    writable), a user-writable tree under QStandardPaths::AppDataLocation, or a
    custom directory configured in application settings.

    When operating on a non-bundled tree, LtxPackageManager automatically passes
    \c{--usermode --usertree} to \c tlmgr and initializes the user tree with
    \c{init-usertree} if \c{tlpkg/texlive.tlpdb} is absent.

    \sa LtxCompiler, LtxLogParser
*/

/*!
    \enum LtxPackageManager::InstallMode

    This enum specifies the target tree used when installing, removing, or
    updating TeX packages.

    \value BundledTexmf
           Uses the bundled \c texmf-dist tree returned by bundledTexmfRoot().
    \value UserDataTree
           Uses the per-user tree returned by defaultUserTexmfDir().
    \value CustomDir
           Uses the directory stored under \c TeX/CustomPackageDir.
*/

/*!
    \fn void LtxPackageManager::installStarted(const QStringList &packages, const QString &targetDir)

    This signal is emitted when installation of \a packages into \a targetDir
    begins.
*/

/*!
    \fn void LtxPackageManager::installOutput(const QString &chunk)

    This signal is emitted when human-readable progress or error text \a chunk
    is produced by the package manager or its underlying subprocess.
*/

/*!
    \fn void LtxPackageManager::packageResolved(const QString &missingFile, const QStringList &candidates)

    This signal is emitted after \c{tlmgr search --file} resolves
    \a missingFile to the ordered list of candidate package names
    \a candidates. If a candidate matches the file's complete base name, it is
    moved to the front of the list.
*/

/*!
    \fn void LtxPackageManager::installFinished(bool success, const QStringList &installedPackages)

    This signal is emitted when a resolve-and-install or direct install
    operation completes. \a success is \c true if the installation succeeded,
    and \a installedPackages contains the installed package names.
*/

/*!
    \fn void LtxPackageManager::installedListReady(const QList<QPair<QString, QString>> &packages)

    This signal is emitted when listInstalled() completes, providing
    \c{(name, description)} pairs in \a packages.
*/

/*!
    \fn void LtxPackageManager::searchResultsReady(const QList<QPair<QString, QString>> &packages)

    This signal is emitted when searchPackages() completes, providing
    \c{(name, description)} pairs in \a packages.
*/

/*!
    \fn void LtxPackageManager::operationFinished(bool success, const QString &summary)

    This signal is emitted when a management operation such as listInstalled(),
    searchPackages(), removePackages(), updateAll(), or runMktexlsr()
    completes. \a summary contains a brief status message suitable for display.
*/

/*!
    Constructs a package manager with the given \a parent.
*/
LtxPackageManager::LtxPackageManager(QObject *parent)
    : QObject(parent)
{
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &LtxPackageManager::onReadyRead);
    connect(m_process, &QProcess::finished,
            this, &LtxPackageManager::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred,
            this, &LtxPackageManager::onProcessError);
}

/*!
    Destroys the package manager and requests termination of any running
    subprocess via stop().
*/
LtxPackageManager::~LtxPackageManager()
{
    stop();
}

/*!
    Returns \c true if an operation is in progress or the underlying subprocess
    is still running; otherwise returns \c false.
*/
bool LtxPackageManager::isBusy() const
{
    return m_step != Step::Idle || (m_process && m_process->state() != QProcess::NotRunning);
}

/*!
    Returns the root directory of the bundled \c texmf tree derived from
    LtxCompiler::bundledTexBinDir(), or an empty string if unavailable.
*/
QString LtxPackageManager::bundledTexmfRoot()
{
    const QString binDir = LtxCompiler::bundledTexBinDir();

    if (binDir.isEmpty()) {
        return QString();
    }

    return QDir::cleanPath(QDir(binDir).filePath(QStringLiteral("../..")));
}

/*!
    Returns \c true if bundledTexmfRoot() exists and is writable by the current
    user; otherwise returns \c false.
*/
bool LtxPackageManager::isBundledTexmfWritable()
{
    const QString root = bundledTexmfRoot();

    if (root.isEmpty()) {
        return false;
    }

    const QFileInfo fi(root);
    return fi.exists() && fi.isDir() && fi.isWritable();
}

/*!
    Returns the default per-user package directory (\c{texmf-user} inside
    QStandardPaths::AppDataLocation).
*/
QString LtxPackageManager::defaultUserTexmfDir()
{
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(appData).filePath(QStringLiteral("texmf-user"));
}

/*!
    Returns the persisted install mode stored under \c TeX/PackageInstallMode.

    If no value is stored, defaults to BundledTexmf when
    isBundledTexmfWritable() is \c true, and to UserDataTree otherwise.
*/
LtxPackageManager::InstallMode LtxPackageManager::configuredInstallMode()
{
    DEF_SETTINGS;
    const int defaultVal = isBundledTexmfWritable()
        ? static_cast<int>(InstallMode::BundledTexmf)
        : static_cast<int>(InstallMode::UserDataTree);
    const int val = GET_SETTINGS_WITH("TeX/PackageInstallMode", int, defaultVal);

    if (val >= 0 && val <= 2) {
        return static_cast<InstallMode>(val);
    }

    return InstallMode::UserDataTree;
}

/*!
    Returns the install mode that will actually be used for operations.

    Falls back to UserDataTree if BundledTexmf is configured but not writable,
    or if CustomDir is configured with an empty path.
*/
LtxPackageManager::InstallMode LtxPackageManager::effectiveInstallMode()
{
    const InstallMode mode = configuredInstallMode();
    if (mode == InstallMode::BundledTexmf && !isBundledTexmfWritable()) {
        return InstallMode::UserDataTree;
    }

    if (mode == InstallMode::CustomDir && customPackageDir().isEmpty()) {
        return InstallMode::UserDataTree;
    }

    return mode;
}

/*!
    Persists \a mode under \c TeX/PackageInstallMode.

    \sa configuredInstallMode(), effectiveInstallMode()
*/
void LtxPackageManager::setConfiguredInstallMode(InstallMode mode)
{
    DEF_SETTINGS;
    SET_SETTINGS("TeX/PackageInstallMode", static_cast<int>(mode));
}

/*!
    Returns the trimmed custom package directory path stored under
    \c TeX/CustomPackageDir.
*/
QString LtxPackageManager::customPackageDir()
{
    DEF_SETTINGS;
    return GET_SETTINGS_WITH("TeX/CustomPackageDir", QString, QString()).trimmed();
}

/*!
    Stores the trimmed \a dirPath under \c TeX/CustomPackageDir.
*/
void LtxPackageManager::setCustomPackageDir(const QString &dirPath)
{
    DEF_SETTINGS;
    SET_SETTINGS("TeX/CustomPackageDir", dirPath.trimmed());
}

/*!
    Returns \c true if automatic installation of missing packages is enabled
    under \c TeX/AutoInstallPackages; otherwise returns \c false.
*/
bool LtxPackageManager::autoInstallEnabled()
{
    DEF_SETTINGS;
    return GET_SETTINGS_WITH("TeX/AutoInstallPackages", bool, false);
}

/*!
    Enables or disables automatic package installation under
    \c TeX/AutoInstallPackages according to \a enabled.
*/
void LtxPackageManager::setAutoInstallEnabled(bool enabled)
{
    DEF_SETTINGS;
    SET_SETTINGS("TeX/AutoInstallPackages", enabled);
}

/*!
    Returns the absolute directory path corresponding to
    effectiveInstallMode().
*/
QString LtxPackageManager::resolvedTargetDir()
{
    switch (effectiveInstallMode()) {
    case InstallMode::BundledTexmf: {
        const QString root = bundledTexmfRoot();
        return root.isEmpty() ? defaultUserTexmfDir()
            : QDir(root).filePath(QStringLiteral("texmf-dist"));
    }

    case InstallMode::CustomDir:
        return QFileInfo(customPackageDir()).absoluteFilePath();

    case InstallMode::UserDataTree:
    default:
        return defaultUserTexmfDir();
    }
}

/*!
    Returns the directory to expose as \c TEXMFHOME to TeX subprocesses, or an
    empty string when effectiveInstallMode() is BundledTexmf.
*/
QString LtxPackageManager::activeUserTexmfHome()
{
    if (effectiveInstallMode() == InstallMode::BundledTexmf) {
        return QString();
    }
    return resolvedTargetDir();
}

/*!
    Locates and returns the path to the \c tlmgr executable, preferring the
    bundled TeX binary directory before falling back to the system \c PATH.
*/
QString LtxPackageManager::findTlmgrExecutable()
{
    const QString bundledBin = LtxCompiler::bundledTexBinDir();
    if (!bundledBin.isEmpty()) {
#ifdef Q_OS_WIN
        const QString bat = QDir(bundledBin).filePath(QStringLiteral("tlmgr.bat"));
        if (QFileInfo::exists(bat)) {
            return bat;
        }

        const QString exe = QDir(bundledBin).filePath(QStringLiteral("tlmgr.exe"));
        if (QFileInfo::exists(exe)) {
            return exe;
        }

#else
        const QString exe = QDir(bundledBin).filePath(QStringLiteral("tlmgr"));
        if (QFileInfo::exists(exe)) {
            return exe;
        }
#endif
    }

    return QStandardPaths::findExecutable(QStringLiteral("tlmgr"));
}

/*!
    Returns a QProcessEnvironment suitable for running \c tlmgr and
    \c mktexlsr, with the bundled binary directory prepended to \c PATH and
    \c TEXMFHOME set when activeUserTexmfHome() is non-empty.
*/
QProcessEnvironment LtxPackageManager::buildTlmgrEnvironment() const
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString bundledBin = LtxCompiler::bundledTexBinDir();
    if (!bundledBin.isEmpty()) {
        const QString sep = QString(QDir::listSeparator());
        const QString curPath = env.value(QStringLiteral("PATH"));
        env.insert(QStringLiteral("PATH"), curPath.isEmpty() ? bundledBin
            : (bundledBin + sep + curPath));
    }

    const QString userTexmf = activeUserTexmfHome();
    if (!userTexmf.isEmpty()) {
        env.insert(QStringLiteral("TEXMFHOME"), userTexmf);
    }
    return env;
}

/*!
    Resolves each filename in \a missingFiles to a TeX Live package via
    \c{tlmgr search --global --file} and installs the resulting packages into
    resolvedTargetDir().

    Does nothing if isBusy() is \c true or \a missingFiles is empty. If
    \c tlmgr cannot be located, installOutput() and installFinished() are
    emitted with failure status.

    \sa installPackages()
*/
void LtxPackageManager::resolveAndInstall(const QStringList &missingFiles)
{
    if (isBusy() || missingFiles.isEmpty()) {
        return;
    }

    if (findTlmgrExecutable().isEmpty()) {
        emit installOutput(tr("Error: could not locate 'tlmgr' in bundled texmf/ or system PATH.\n"));
        emit installFinished(false, {});
        return;
    }

    m_pendingFiles = missingFiles;
    m_packagesToInstall.clear();
    m_step = Step::ResolvingFiles;
    startNextResolve();
}

/*!
    Installs the deduplicated list of TeX Live \a packages directly into
    resolvedTargetDir(), initializing the user tree first if required.

    Does nothing if isBusy() is \c true or \a packages is empty. When
    installing into BundledTexmf, \c mktexlsr is run automatically after
    installation succeeds.

    \sa resolveAndInstall()
*/
void LtxPackageManager::installPackages(const QStringList &packages)
{
    if (isBusy() || packages.isEmpty()) {
        return;
    }

    if (findTlmgrExecutable().isEmpty()) {
        emit installOutput(tr("Error: could not locate 'tlmgr' in bundled texmf/ or system PATH.\n"));
        emit installFinished(false, {});
        return;
    }

    m_pendingFiles.clear();
    m_packagesToInstall = packages;
    m_packagesToInstall.removeDuplicates();
    beginUserTreeOrInstall();
}

/*!
    Requests termination of the active subprocess and resets the internal step
    state to idle. If the subprocess is still running after 1500 milliseconds,
    it is forcefully killed.
*/
void LtxPackageManager::stop()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        QTimer::singleShot(1500, this, [this]() {
            if (m_process && m_process->state() != QProcess::NotRunning) {
                m_process->kill();
            }
        });
    }

    m_step = Step::Idle;
}

void LtxPackageManager::startNextResolve()
{
    if (m_pendingFiles.isEmpty()) {
        if (m_packagesToInstall.isEmpty()) {
            m_step = Step::Idle;
            emit installOutput(tr("No matching TeX Live packages found for the missing file(s).\n"));
            emit installFinished(false, {});
            return;
        }

        beginUserTreeOrInstall();
        return;
    }

    m_currentResolvingFile = m_pendingFiles.takeFirst();
    m_resolveBuffer.clear();

    const QString tlmgr = findTlmgrExecutable();
    const QString query = QLatin1Char('/') + m_currentResolvingFile;
    emit installOutput(tr("Searching TeX Live for '%1'...\n").arg(m_currentResolvingFile));

    m_process->setProcessEnvironment(buildTlmgrEnvironment());
    m_process->start(tlmgr, {QStringLiteral("search"), QStringLiteral("--global"), QStringLiteral("--file"), query});
}

void LtxPackageManager::beginUserTreeOrInstall()
{
    const QString targetDir = resolvedTargetDir();
    emit installStarted(m_packagesToInstall, targetDir);

    if (effectiveInstallMode() != InstallMode::BundledTexmf) {
        QDir().mkpath(targetDir);
        const QString tlpdb = QDir(targetDir).filePath(QStringLiteral("tlpkg/texlive.tlpdb"));
        if (!QFileInfo::exists(tlpdb)) {
            m_step = Step::InitUserTree;
            emit installOutput(tr("Initializing user TeX tree at %1...\n").arg(targetDir));
            m_process->setProcessEnvironment(buildTlmgrEnvironment());
            m_process->start(findTlmgrExecutable(), {
                QStringLiteral("--usermode"),
                QStringLiteral("--usertree"),
                targetDir,
                QStringLiteral("init-usertree")
            });

            return;
        }
    }

    startInstallProcess();
}

void LtxPackageManager::startInstallProcess()
{
    m_step = Step::Installing;
    const QString targetDir = resolvedTargetDir();
    emit installOutput(tr("Installing [%1] into %2...\n")
        .arg(m_packagesToInstall.join(QStringLiteral(", ")), targetDir));

    QStringList args;
    if (effectiveInstallMode() != InstallMode::BundledTexmf) {
        args << QStringLiteral("--usermode")
        << QStringLiteral("--usertree")
        << targetDir;
    }

    args << QStringLiteral("install") << m_packagesToInstall;

    m_process->setProcessEnvironment(buildTlmgrEnvironment());
    m_process->start(findTlmgrExecutable(), args);
}

QStringList LtxPackageManager::parseSearchOutput(const QString &stdoutText, const QString &missingFile)
{
    QStringList candidates;
    const QStringList lines = stdoutText.split(QLatin1Char('\n'));

    for (const QString &rawLine : lines) {
        if (rawLine.isEmpty() || rawLine.at(0).isSpace()) {
            continue;
        }

        const QString trimmed = rawLine.trimmed();
        if (trimmed.endsWith(QLatin1Char(':'))) {
            const QString pkg = trimmed.left(trimmed.size() - 1).trimmed();
            if (!pkg.isEmpty() && !pkg.startsWith(QLatin1String("tlmgr")) && !candidates.contains(pkg)) {
                candidates.append(pkg);
            }
        }
    }

    // prefer exact match
    const QString stem = QFileInfo(missingFile).completeBaseName();
    const int stemIdx = candidates.indexOf(stem);
    if (stemIdx > 0) {
        candidates.move(stemIdx, 0);
    }

    return candidates;
}

void LtxPackageManager::onReadyRead()
{
    const QByteArray data = m_process->readAllStandardOutput();
    if (data.isEmpty()) {
        return;
    }

    const QString text = QString::fromUtf8(data);
    if (m_step == Step::ResolvingFiles
        || m_step == Step::ListingInstalled
        || m_step == Step::Searching) {
        m_resolveBuffer.append(text);
    } else {
        emit installOutput(text);
    }
}

void LtxPackageManager::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    onReadyRead();
    const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);

    if (m_step == Step::ResolvingFiles) {
        if (!m_resolveBuffer.isEmpty()) {
            emit installOutput(m_resolveBuffer);
        }

        const QStringList candidates = parseSearchOutput(m_resolveBuffer, m_currentResolvingFile);
        emit packageResolved(m_currentResolvingFile, candidates);
        if (!candidates.isEmpty() && !m_packagesToInstall.contains(candidates.first())) {
            m_packagesToInstall.append(candidates.first());
        }

        startNextResolve();
        return;
    }

    if (m_step == Step::InitUserTree) {
        if (!ok) {
            m_step = Step::Idle;
            emit installFinished(false, {});
            return;
        }

        startInstallProcess();
        return;
    }

    if (m_step == Step::Installing) {
        if (ok && effectiveInstallMode() == InstallMode::BundledTexmf) {
            startMktexlsr();
            return;
        }

        const QStringList installed = ok ? m_packagesToInstall : QStringList();
        m_step = Step::Idle;
        emit installFinished(ok, installed);
        return;
    }

    if (m_step == Step::RefreshLsR) {
        const QStringList installed = m_packagesToInstall;
        m_step = Step::Idle;
        if (installed.isEmpty()) {
            emit operationFinished(ok, ok ? tr("Filename database refreshed") : tr("mktexlsr failed"));
        } else {
            emit installFinished(true, installed);
        }

        return;
    }

    if (m_step == Step::ListingInstalled) {
        const auto list = ok ? parsePackageListOutput(m_resolveBuffer, true)
                             : QList<QPair<QString, QString>>{};
        m_step = Step::Idle;
        emit installedListReady(list);
        emit operationFinished(ok, ok ? tr("Loaded %1 installed packages").arg(list.size())
            : tr("Failed to list installed packages"));
        return;
    }

    if (m_step == Step::Searching) {
        const auto list = ok ? parsePackageListOutput(m_resolveBuffer, false)
            : QList<QPair<QString, QString>>{};
        m_step = Step::Idle;
        emit searchResultsReady(list);
        emit operationFinished(ok, ok ? tr("Found %1 matching packages").arg(list.size())
            : tr("Package search failed"));
        return;
    }

    if (m_step == Step::Removing) {
        m_step = Step::Idle;
        emit operationFinished(ok, ok ? tr("Removed selected package(s)") : tr("Remove failed"));
        return;
    }

    if (m_step == Step::Updating) {
        m_step = Step::Idle;
        emit operationFinished(ok, ok ? tr("TeX packages updated") : tr("Update failed"));
        return;
    }
}

void LtxPackageManager::onProcessError(QProcess::ProcessError error)
{
    Q_UNUSED(error);
    if (m_step == Step::Idle) {
        return;
    }

    const Step prevStep = m_step;
    m_step = Step::Idle;
    const QString msg = tr("Package manager process error: %1\n").arg(m_process->errorString());
    emit installOutput(msg);
    if (prevStep == Step::ListingInstalled || prevStep == Step::Searching
        || prevStep == Step::Removing || prevStep == Step::Updating
        || (prevStep == Step::RefreshLsR && m_packagesToInstall.isEmpty())) {
        emit operationFinished(false, msg.trimmed());
    } else {
        emit installFinished(false, {});
    }
}

/*!
    Locates and returns the path to the \c mktexlsr executable, preferring the
    bundled TeX binary directory before falling back to the system \c PATH.
*/
QString LtxPackageManager::findMktexlsrExecutable()
{
    const QString bundledBin = LtxCompiler::bundledTexBinDir();
    if (!bundledBin.isEmpty()) {
#ifdef Q_OS_WIN
        const QString exe = QDir(bundledBin).filePath(QStringLiteral("mktexlsr.exe"));
#else
        const QString exe = QDir(bundledBin).filePath(QStringLiteral("mktexlsr"));
#endif
        if (QFileInfo::exists(exe)) {
            return exe;
        }
    }

    return QStandardPaths::findExecutable(QStringLiteral("mktexlsr"));
}

void LtxPackageManager::startMktexlsr()
{
    const QString mktexlsr = findMktexlsrExecutable();
    if (mktexlsr.isEmpty()) {
        const QStringList installed = m_packagesToInstall;
        m_step = Step::Idle;
        if (installed.isEmpty()) {
            emit operationFinished(false, tr("mktexlsr not found"));
        } else {
            emit installFinished(true, installed);
        }

        return;
    }

    m_step = Step::RefreshLsR;
    emit installOutput(tr("Refreshing TeX filename database (mktexlsr)...\n"));

    QStringList args;
    if (effectiveInstallMode() == InstallMode::BundledTexmf) {
        const QString distDir = QDir(bundledTexmfRoot()).filePath(QStringLiteral("texmf-dist"));
        if (QFileInfo::exists(distDir)) {
            args << distDir;
        }
    } else {
        args << resolvedTargetDir();
    }

    m_process->setProcessEnvironment(buildTlmgrEnvironment());
    m_process->start(mktexlsr, args);
}

/*!
    Queries the active TeX tree for installed packages using
    \c{tlmgr list --only-installed}.

    When complete, installedListReady() and operationFinished() are emitted. If
    a non-bundled tree has not yet been initialized, emits an empty list and
    returns immediately without starting a process.
*/
void LtxPackageManager::listInstalled()
{
    if (isBusy()) {
        return;
    }

    const QString tlmgr = findTlmgrExecutable();
    if (tlmgr.isEmpty()) {
        emit installOutput(tr("Error: could not locate 'tlmgr'.\n"));
        emit operationFinished(false, tr("tlmgr not found"));
        return;
    }

    m_resolveBuffer.clear();
    m_step = Step::ListingInstalled;

    QStringList args;
    if (effectiveInstallMode() != InstallMode::BundledTexmf) {
        const QString targetDir = resolvedTargetDir();
        if (!QFileInfo::exists(QDir(targetDir).filePath(QStringLiteral("tlpkg/texlive.tlpdb")))) {
            m_step = Step::Idle;
            emit installedListReady({});
            emit operationFinished(true, tr("User TeX tree not initialized yet"));
            return;
        }

        args << QStringLiteral("--usermode") << QStringLiteral("--usertree") << targetDir;
    }
    args << QStringLiteral("list") << QStringLiteral("--only-installed");

    m_process->setProcessEnvironment(buildTlmgrEnvironment());
    m_process->start(tlmgr, args);
}

/*!
    Searches TeX Live globally for \a query. If \a query contains a period
    (\c{.}), a file search (\c{--file}) is performed; otherwise, a package
    name and description search is run.

    Results are delivered via searchResultsReady(), followed by
    operationFinished().
*/
void LtxPackageManager::searchPackages(const QString &query)
{
    const QString trimmed = query.trimmed();
    if (isBusy() || trimmed.isEmpty()) {
        return;
    }

    const QString tlmgr = findTlmgrExecutable();
    if (tlmgr.isEmpty()) {
        emit installOutput(tr("Error: could not locate 'tlmgr'.\n"));
        emit operationFinished(false, tr("tlmgr not found"));
        return;
    }

    m_resolveBuffer.clear();
    m_step = Step::Searching;

    QStringList args{QStringLiteral("search"), QStringLiteral("--global")};
    if (trimmed.contains(QLatin1Char('.'))) {
        args << QStringLiteral("--file") << (trimmed.startsWith(QLatin1Char('/')) ? trimmed : (QLatin1Char('/') + trimmed));
    } else {
        args << trimmed;
    }

    emit installOutput(tr("Searching TeX Live for '%1'...\n").arg(trimmed));
    m_process->setProcessEnvironment(buildTlmgrEnvironment());
    m_process->start(tlmgr, args);
}

/*!
    Removes the specified \a packages from the active TeX tree using
    \c{tlmgr remove --force}. Emits operationFinished() upon completion.
*/
void LtxPackageManager::removePackages(const QStringList &packages)
{
    if (isBusy() || packages.isEmpty()) {
        return;
    }
    const QString tlmgr = findTlmgrExecutable();
    if (tlmgr.isEmpty()) {
        emit operationFinished(false, tr("tlmgr not found"));
        return;
    }

    m_packagesToInstall = packages;
    m_step = Step::Removing;

    QStringList args;
    if (effectiveInstallMode() != InstallMode::BundledTexmf) {
        args << QStringLiteral("--usermode") << QStringLiteral("--usertree") << resolvedTargetDir();
    }
    args << QStringLiteral("remove") << QStringLiteral("--force") << packages;

    emit installOutput(tr("Removing [%1]...\n").arg(packages.join(QStringLiteral(", "))));
    m_process->setProcessEnvironment(buildTlmgrEnvironment());
    m_process->start(tlmgr, args);
}

/*!
    Updates installed TeX Live packages. In BundledTexmf mode, runs
    \c{tlmgr update --self --all}; otherwise, runs \c{tlmgr update --all}
    against the active user tree.
*/
void LtxPackageManager::updateAll()
{
    if (isBusy()) {
        return;
    }
    const QString tlmgr = findTlmgrExecutable();
    if (tlmgr.isEmpty()) {
        emit operationFinished(false, tr("tlmgr not found"));
        return;
    }

    m_step = Step::Updating;
    QStringList args;
    if (effectiveInstallMode() != InstallMode::BundledTexmf) {
        args << QStringLiteral("--usermode") << QStringLiteral("--usertree") << resolvedTargetDir()
        << QStringLiteral("update") << QStringLiteral("--all");
    } else {
        args << QStringLiteral("update") << QStringLiteral("--self") << QStringLiteral("--all");
    }

    emit installOutput(tr("Updating TeX Live packages...\n"));
    m_process->setProcessEnvironment(buildTlmgrEnvironment());
    m_process->start(tlmgr, args);
}

/*!
    Refreshes the TeX filename database by running \c mktexlsr against the
    active target directory. Emits operationFinished() upon completion.
*/
void LtxPackageManager::runMktexlsr()
{
    if (isBusy()) {
        return;
    }

    m_packagesToInstall.clear();
    startMktexlsr();
}

QList<QPair<QString, QString>> LtxPackageManager::parsePackageListOutput(const QString &stdoutText, bool installedFormat)
{
    QList<QPair<QString, QString>> results;
    const QStringList lines = stdoutText.split(QLatin1Char('\n'));

    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1String("tlmgr:"))) {
            continue;
        }

        if (installedFormat) {
            if (!line.startsWith(QLatin1String("i "))) {
                continue;
            }

            const QString rest = line.mid(2);
            const int colon = rest.indexOf(QLatin1Char(':'));
            if (colon > 0) {
                results.append({rest.left(colon).trimmed(), rest.mid(colon + 1).trimmed()});
            }
        } else {
            if (!raw.isEmpty() && raw.at(0).isSpace()) {
                continue;
            }

            const int dash = line.indexOf(QStringLiteral(" - "));
            if (dash > 0) {
                results.append({line.left(dash).trimmed(), line.mid(dash + 3).trimmed()});
            } else if (line.endsWith(QLatin1Char(':'))) {
                const QString pkg = line.left(line.size() - 1).trimmed();
                if (!pkg.isEmpty()) {
                    results.append({pkg, tr("Provides matching file")});
                }
            }
        }
    }
    return results;
}

LTX_END_NAMESPACE
