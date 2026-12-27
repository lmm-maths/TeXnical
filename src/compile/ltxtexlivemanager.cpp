#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

#include <compile/LtxTexLiveManager>
#include <compile/LtxCompiler>
#include <compile/LtxPackageManager>

LTX_NAMESPACE

/*!
    \struct LtxTexToolStatus
    \inmodule TeXnical
    \brief Represents the discovery status of a single TeX Live executable.

    Instances are populated by \l LtxTexLiveManager::inspectEnvironment() and
    delivered inside \l LtxTexLiveEnvironmentInfo::tools.
*/

/*!
    \struct LtxTexLiveEnvironmentInfo
    \inmodule TeXnical
    \brief Holds diagnostic information gathered from the active TeX distribution.

    \sa LtxTexLiveManager::inspectEnvironment(), LtxTexLiveManager::environmentInspected()
*/

/*!
    \class LtxTexLiveManager
    \inmodule TeXnical
    \brief Runs asynchronous TinyTeX and TeX Live inspection and maintenance tasks.

    LtxTexLiveManager executes command-line tools such as \c tlmgr, \c kpsewhich,
    \c mktexlsr, \c fmtutil, and \c updmap through a single managed QProcess with
    merged standard output and error channels. Only one task runs at a time; calls
    that start a new operation return immediately while isBusy() is \c true.

    For each invocation, the manager prepends \c TeX/CustomBinDir (if set) to
    \c PATH, places LtxCompiler::bundledTexBinDir() ahead of or behind the system
    \c PATH according to \c TeX/PreferSystemTex, and exports \c TEXMFHOME when
    LtxPackageManager::activeUserTexmfHome() is non-empty.

    \sa LtxTexLiveManagerDialog, LtxPackageManager, LtxCompiler
*/

/*!
    \fn void LtxTexLiveManager::environmentInspected(const LtxTexLiveEnvironmentInfo &info)

    This signal is emitted after inspectEnvironment() finishes collecting
    environment metadata and tool paths in \a info.
*/

/*!
    \fn void LtxTexLiveManager::outputReceived(const QString &chunk)

    This signal is emitted with each UTF-8 text \a chunk produced by a
    non-captured task, as well as the echoed command line and error messages.
*/

/*!
    \fn void LtxTexLiveManager::taskStarted(const QString &label)

    This signal is emitted when an asynchronous task begins, with a
    human-readable description in \a label.
*/

/*!
    \fn void LtxTexLiveManager::taskFinished(bool success, const QString &summary)

    This signal is emitted when a task completes or fails to start. \a success
    is \c true for a normal exit with status code \c 0, and \a summary
    describes the outcome.
*/

/*!
    \fn void LtxTexLiveManager::diagnosticHint(const QString &hintMessage)

    This signal is emitted with actionable guidance in \a hintMessage when live
    task output indicates a TeX Live year mismatch, a required \c tlmgr
    self-update, or an unreachable CTAN mirror.
*/

/*!
    Constructs a TeX Live manager with the given \a parent.

    Output and error channels of the internal QProcess are merged so that tool
    diagnostics arrive sequentially through outputReceived().
*/
LtxTexLiveManager::LtxTexLiveManager(QObject *parent)
    : QObject(parent)
{
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &LtxTexLiveManager::onReadyRead);
    connect(m_process, &QProcess::finished,
            this, &LtxTexLiveManager::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred,
            this, &LtxTexLiveManager::onProcessError);
}

/*!
    Destroys the TeX Live manager after calling stop() to terminate any running
    process.
*/
LtxTexLiveManager::~LtxTexLiveManager()
{
    stop();
}

/*!
    Returns \c true if a maintenance or inspection task is active or the
    underlying process has not yet stopped; otherwise returns \c false.
*/
bool LtxTexLiveManager::isBusy() const
{
    return m_task != Task::Idle || (m_process && m_process->state() != QProcess::NotRunning);
}

/*!
    Resolves the absolute path of the TeX executable named \a baseName.

    The lookup checks \c TeX/CustomBinDir first. When \c TeX/PreferSystemTex is
    \c true, the system \c PATH is searched via QStandardPaths::findExecutable()
    before LtxCompiler::bundledTexBinDir(); otherwise the bundled directory is
    checked first and \c PATH is used as the fallback. On Windows, \c .exe,
    \c .bat, and \c .cmd extensions are tried inside explicit directories.

    Returns an empty string if the executable cannot be found.
*/
QString LtxTexLiveManager::findTexTool(const QString &baseName)
{
    DEF_SETTINGS;
    const QString customBin = GET_SETTINGS_WITH("TeX/CustomBinDir", QString, QString()).trimmed();
    const bool preferSystem = GET_SETTINGS_WITH("TeX/PreferSystemTex", bool, false);
    const QString bundledBin = LtxCompiler::bundledTexBinDir();

    auto findInDir = [&](const QString &dir) -> QString {
        if (dir.isEmpty()) return QString();
#ifdef Q_OS_WIN
        for (const QString &ext : {QStringLiteral(".exe"), QStringLiteral(".bat"), QStringLiteral(".cmd"), QString()}) {
#else
        for (const QString &ext : {QString()}) {
#endif
            const QString cand = QDir(dir).filePath(baseName + ext);
            if (QFileInfo::exists(cand)) return cand;
        }

        return QString();
    };

    if (const QString p = findInDir(customBin); !p.isEmpty()) return p;

    if (preferSystem) {
        if (const QString sys = QStandardPaths::findExecutable(baseName); !sys.isEmpty()) return sys;
    }

    if (const QString bun = findInDir(bundledBin); !bun.isEmpty()) return bun;
    return QStandardPaths::findExecutable(baseName);
}

QProcessEnvironment LtxTexLiveManager::buildEnvironment() const
{
    DEF_SETTINGS;
    const QString customBin = GET_SETTINGS_WITH("TeX/CustomBinDir", QString, QString()).trimmed();
    const bool preferSystem = GET_SETTINGS_WITH("TeX/PreferSystemTex", bool, false);
    const QString bundledBin = LtxCompiler::bundledTexBinDir();

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString sep = QString(QDir::listSeparator());
    QString path = env.value(QStringLiteral("PATH"));

    if (!bundledBin.isEmpty()) {
        path = preferSystem
            ? (path.isEmpty() ? bundledBin : (path + sep + bundledBin))
            : (path.isEmpty() ? bundledBin : (bundledBin + sep + path));
    }

    if (!customBin.isEmpty()) {
        path = path.isEmpty() ? customBin : (customBin + sep + path);
    }

    env.insert(QStringLiteral("PATH"), path);

    const QString userTexmf = LtxPackageManager::activeUserTexmfHome();

    if (!userTexmf.isEmpty()) {
        env.insert(QStringLiteral("TEXMFHOME"), userTexmf);
    }

    return env;
}

void LtxTexLiveManager::startTask(Task task, const QString &label, const QString &exe, const QStringList &args,
    bool captureStdout)
{
    if (isBusy()) return;
    if (exe.isEmpty()) {
        emit outputReceived(tr("Error: could not locate required TeX tool for '%1'.\n").arg(label));
        emit taskFinished(false, tr("Tool executable not found"));
        return;
    }

    m_task = task;
    m_captureMode = captureStdout;
    m_captureBuffer.clear();

    emit taskStarted(label);
    if (!captureStdout) {
        emit outputReceived(QStringLiteral("$ %1 %2\n").arg(exe, args.join(QLatin1Char(' '))));
    }

    m_process->setProcessEnvironment(buildEnvironment());
    m_process->start(exe, args);
}

/*!
    Probes the active TeX installation asynchronously and emits
    environmentInspected() with the collected results.

    The inspection records tool availability for \c tlmgr, \c latexmk,
    \c pdflatex, \c xelatex, \c lualatex, \c kpsewhich, \c mktexlsr,
    \c fmtutil, and \c updmap, then sequentially queries \c {tlmgr --version},
    \c {tlmgr option repository}, and \c kpsewhich for \c TEXMFHOME,
    \c TEXMFVAR, and \c TEXMFCONFIG.

    If \c tlmgr is unavailable, \c kpsewhich is still queried when present. If
    neither tool is found, environmentInspected() is emitted immediately
    followed by taskFinished() with \c success set to \c false.
*/
void LtxTexLiveManager::inspectEnvironment()
{
    if (isBusy()) return;

    m_pendingInfo = LtxTexLiveEnvironmentInfo();
    m_pendingInfo.bundledRoot = LtxPackageManager::bundledTexmfRoot();
    m_pendingInfo.bundledWritable = LtxPackageManager::isBundledTexmfWritable();

    const auto mode = LtxPackageManager::effectiveInstallMode();
    m_pendingInfo.activeTreeLabel =
        (mode == LtxPackageManager::InstallMode::BundledTexmf)
            ? tr("Bundled TinyTeX (%1)").arg(LtxPackageManager::resolvedTargetDir())
            : (mode == LtxPackageManager::InstallMode::CustomDir
                ? tr("Custom User Tree (%1)").arg(LtxPackageManager::resolvedTargetDir())
                : tr("AppData User Tree (%1)").arg(LtxPackageManager::resolvedTargetDir()));

    static const QStringList kTools = {
        QStringLiteral("tlmgr"), QStringLiteral("latexmk"), QStringLiteral("pdflatex"),
        QStringLiteral("xelatex"), QStringLiteral("lualatex"), QStringLiteral("kpsewhich"),
        QStringLiteral("mktexlsr"), QStringLiteral("fmtutil"), QStringLiteral("updmap")
    };

    for (const QString &t : kTools) {
        const QString p = findTexTool(t);
        m_pendingInfo.tools.append({t, p, !p.isEmpty()});
    }

    const QString tlmgr = findTexTool(QStringLiteral("tlmgr"));
    if (!tlmgr.isEmpty()) {
        startTask(Task::InspectTlmgrVersion, tr("Inspecting tlmgr..."),
            tlmgr, {QStringLiteral("--version")}, true);
    } else {
        m_pendingInfo.tlmgrVersionLine = tr("tlmgr not found");
        const QString kpse = findTexTool(QStringLiteral("kpsewhich"));
        if (!kpse.isEmpty()) {
            m_kpseVarIdx = 0;
            startTask(Task::InspectKpseVars, tr("Querying kpsewhich..."),
                kpse, {QStringLiteral("-var-value=TEXMFHOME")}, true);
        } else {
            emit environmentInspected(m_pendingInfo);
            emit taskFinished(false, tr("tlmgr and kpsewhich not found"));
        }
    }
}

/*!
    Runs \c {tlmgr update --self} asynchronously to update the \c tlmgr
    package manager itself.
*/
void LtxTexLiveManager::updateTlmgrSelf()
{
    startTask(Task::TlmgrSelfUpdate, tr("Updating tlmgr itself..."),
        findTexTool(QStringLiteral("tlmgr")),
        {QStringLiteral("update"), QStringLiteral("--self")}, false);
}

/*!
    Updates installed TeX Live packages asynchronously.

    When LtxPackageManager::effectiveInstallMode() is not
    LtxPackageManager::InstallMode::BundledTexmf, this runs \c tlmgr with
    \c {--usermode --usertree <dir> update --all}. In bundled mode, it runs
    \c {tlmgr update --self --all}.
*/
void LtxTexLiveManager::updateAllPackages()
{
    QStringList args;

    if (LtxPackageManager::effectiveInstallMode() != LtxPackageManager::InstallMode::BundledTexmf) {
        args << QStringLiteral("--usermode")
        << QStringLiteral("--usertree")
        << LtxPackageManager::resolvedTargetDir()
        << QStringLiteral("update") << QStringLiteral("--all");
    } else {
        args << QStringLiteral("update") << QStringLiteral("--self") << QStringLiteral("--all");
    }

    startTask(Task::TlmgrUpdateAll, tr("Updating TeX Live packages..."),
        findTexTool(QStringLiteral("tlmgr")), args, false);
}

/*!
    Configures the default CTAN mirror by running
    \c {tlmgr option repository <repoUrl>}.

    Leading and trailing whitespace is trimmed from \a repoUrl; empty strings
    are ignored. On success, inspectEnvironment() is automatically triggered to
    refresh the cached environment snapshot.
*/
void LtxTexLiveManager::setRepositoryUrl(const QString &repoUrl)
{
    const QString trimmed = repoUrl.trimmed();
    if (trimmed.isEmpty()) return;
    startTask(Task::SetRepo, tr("Setting CTAN repository..."),
        findTexTool(QStringLiteral("tlmgr")),
        {QStringLiteral("option"), QStringLiteral("repository"), trimmed}, false);
}

/*!
    Rebuilds the TeX filename database by running \c mktexlsr.

    In bundled mode, \c {<bundledTexmfRoot>/texmf-dist} is passed when it
    exists; otherwise LtxPackageManager::resolvedTargetDir() is passed.
*/
void LtxTexLiveManager::refreshFilenameDb()
{
    QStringList args;

    if (LtxPackageManager::effectiveInstallMode() == LtxPackageManager::InstallMode::BundledTexmf) {
        const QString dist = QDir(LtxPackageManager::bundledTexmfRoot()).filePath(QStringLiteral("texmf-dist"));
        if (QFileInfo::exists(dist)) args << dist;
    } else {
        args << LtxPackageManager::resolvedTargetDir();
    }

    startTask(Task::Mktexlsr, tr("Refreshing filename database (mktexlsr)..."),
        findTexTool(QStringLiteral("mktexlsr")), args, false);
}

/*!
    Rebuilds TeX format files asynchronously with \c {--all}.

    Uses \c fmtutil-sys in bundled mode and \c fmtutil-user otherwise, falling
    back to \c fmtutil if the mode-specific wrapper is not found.
*/
void LtxTexLiveManager::rebuildFormats()
{
    const bool userMode = (LtxPackageManager::effectiveInstallMode() != LtxPackageManager::InstallMode::BundledTexmf);
    const QString exe = findTexTool(userMode ? QStringLiteral("fmtutil-user") : QStringLiteral("fmtutil-sys"));
    const QString fallback = exe.isEmpty() ? findTexTool(QStringLiteral("fmtutil")) : exe;
    startTask(Task::Fmtutil, tr("Rebuilding TeX formats (fmtutil --all)..."),
        fallback, {QStringLiteral("--all")}, false);
}

/*!
    Rebuilds font map files asynchronously.

    Uses \c updmap-sys in bundled mode and \c updmap-user otherwise, falling
    back to \c updmap if the mode-specific wrapper is not found.
*/
void LtxTexLiveManager::rebuildFontMaps()
{
    const bool userMode = (LtxPackageManager::effectiveInstallMode() != LtxPackageManager::InstallMode::BundledTexmf);
    const QString exe = findTexTool(userMode ? QStringLiteral("updmap-user") : QStringLiteral("updmap-sys"));
    const QString fallback = exe.isEmpty() ? findTexTool(QStringLiteral("updmap")) : exe;
    startTask(Task::Updmap, tr("Rebuilding font maps (updmap)..."),
        fallback, {}, false);
}

/*!
    Runs \c {tlmgr check all} asynchronously to verify the consistency of the
    TeX Live installation.
*/
void LtxTexLiveManager::runTlmgrCheckAll()
{
    startTask(Task::TlmgrCheck, tr("Checking TeX Live installation..."),
        findTexTool(QStringLiteral("tlmgr")),
        {QStringLiteral("check"), QStringLiteral("all")}, false);
}

/*!
    Resolves \a filename asynchronously using \c kpsewhich and streams the
    result through outputReceived().

    Leading and trailing whitespace is trimmed; empty names are ignored.
*/
void LtxTexLiveManager::lookupFileKpsewhich(const QString &filename)
{
    const QString trimmed = filename.trimmed();
    if (trimmed.isEmpty()) return;
    startTask(Task::KpsewhichLookup, tr("Looking up '%1' via kpsewhich...").arg(trimmed),
        findTexTool(QStringLiteral("kpsewhich")), {trimmed}, false);
}

/*!
    Executes \c tlmgr asynchronously with the custom argument list \a args.

    Does nothing if \a args is empty.
*/
void LtxTexLiveManager::runCustomTlmgr(const QStringList &args)
{
    if (args.isEmpty()) return;
    startTask(Task::CustomTlmgr, tr("Running tlmgr %1...").arg(args.join(QLatin1Char(' '))),
        findTexTool(QStringLiteral("tlmgr")), args, false);
}

/*!
    Terminates the currently running process, if any, and resets the manager to
    the idle state.

    If the process is still running after 1,500 milliseconds, it is forcibly
    killed.
*/
void LtxTexLiveManager::stop()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        QTimer::singleShot(1500, this, [this]() {
            if (m_process && m_process->state() != QProcess::NotRunning) {
                m_process->kill();
            }
        });
    }

    m_task = Task::Idle;
}

void LtxTexLiveManager::analyzeOutputForHints(const QString &text)
{
    if (text.contains(QStringLiteral("older than remote repository"), Qt::CaseInsensitive)) {
        emit diagnosticHint(
            tr("TeX Live year mismatch: your local TinyTeX is older than the remote CTAN mirror. "
                "Point repository to a matching historic archive (e.g. ftp://tug.org/historic/systems/texlive/<year>/tlnet-final) or update TinyTeX."));
    } else if (text.contains(QStringLiteral("tlmgr itself needs to be updated"), Qt::CaseInsensitive)
                || text.contains(QStringLiteral("critical updates"), Qt::CaseInsensitive)) {
        emit diagnosticHint(
            tr("tlmgr requires a self-update first. Click 'Update tlmgr Itself (update --self)' before installing packages."));
    } else if (text.contains(QStringLiteral("cannot contact"), Qt::CaseInsensitive)
                || text.contains(QStringLiteral("download failed"), Qt::CaseInsensitive)) {
        emit diagnosticHint(
            tr("CTAN mirror unreachable. Try setting an explicit mirror URL in Overview & Diagnostics."));
    }
}

void LtxTexLiveManager::onReadyRead()
{
    const QByteArray data = m_process->readAllStandardOutput();
    if (data.isEmpty()) return;
    const QString text = QString::fromUtf8(data);
    if (m_captureMode) {
        m_captureBuffer.append(text);
    } else {
        emit outputReceived(text);
        analyzeOutputForHints(text);
    }
}

void LtxTexLiveManager::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    onReadyRead();
    const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
    const Task completed = m_task;
    m_task = Task::Idle;

    if (completed == Task::InspectTlmgrVersion) {
        const QStringList lines = m_captureBuffer.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        m_pendingInfo.tlmgrVersionLine = lines.isEmpty() ? tr("Unknown") : lines.first().trimmed();
        startTask(Task::InspectRepo, tr("Checking CTAN repository..."),
            findTexTool(QStringLiteral("tlmgr")),
            {QStringLiteral("option"), QStringLiteral("repository")}, true);
        return;
    }

    if (completed == Task::InspectRepo) {
        const QString trimmed = m_captureBuffer.trimmed();
        const int colon = trimmed.indexOf(QLatin1Char(':'));
        m_pendingInfo.repositoryUrl = (colon > 0) ? trimmed.mid(colon + 1).trimmed() : trimmed;
        const QString kpse = findTexTool(QStringLiteral("kpsewhich"));
        if (!kpse.isEmpty()) {
            m_kpseVarIdx = 0;
            startTask(Task::InspectKpseVars, tr("Querying kpsewhich..."),
                kpse, {QStringLiteral("-var-value=TEXMFHOME")}, true);
            return;
        }

        emit environmentInspected(m_pendingInfo);
        emit taskFinished(ok, tr("Environment inspected"));
        return;
    }

    if (completed == Task::InspectKpseVars) {
        const QString val = m_captureBuffer.trimmed();
        if (m_kpseVarIdx == 0) {
            m_pendingInfo.texmfHome = val;
            m_kpseVarIdx = 1;
            startTask(Task::InspectKpseVars, tr("Querying kpsewhich..."),
                findTexTool(QStringLiteral("kpsewhich")),
                {QStringLiteral("-var-value=TEXMFVAR")}, true);

            return;
        }

        if (m_kpseVarIdx == 1) {
            m_pendingInfo.texmfVar = val;
            m_kpseVarIdx = 2;
            startTask(Task::InspectKpseVars, tr("Querying kpsewhich..."),
                findTexTool(QStringLiteral("kpsewhich")),
                {QStringLiteral("-var-value=TEXMFCONFIG")}, true);

            return;
        }

        m_pendingInfo.texmfConfig = val;
        emit environmentInspected(m_pendingInfo);
        emit taskFinished(true, tr("Environment inspected"));
        return;
    }

    if (completed == Task::SetRepo && ok) {
        inspectEnvironment();
        return;
    }

    emit taskFinished(ok, ok ? tr("Completed successfully") : tr("Exited with code %1").arg(exitCode));
}

void LtxTexLiveManager::onProcessError(QProcess::ProcessError error)
{
    Q_UNUSED(error);
    if (m_task == Task::Idle) return;
    m_task = Task::Idle;
    const QString msg = m_process->errorString();
    emit outputReceived(tr("Process error: %1\n").arg(msg));
    emit taskFinished(false, msg);
}

LTX_END_NAMESPACE
