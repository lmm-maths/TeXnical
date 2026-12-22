#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

#include <compile/LtxCompiler>
#include <compile/LtxPackageManager>

LTX_NAMESPACE

/*!
    \class LtxCompiler
    \inmodule TeXnical
    \brief Manages asynchronous LaTeX compilation using \c latexmk.

    LtxCompiler wraps a QProcess configured to run \c latexmk with merged
    standard output and error channels. It resolves the TeX executable using
    the configured custom binary directory, system \c PATH, or the bundled
    TinyTeX distribution under \c assets/texmf/.

    Before invoking \c latexmk, LtxCompiler constructs a scoped process
    environment that prepends the resolved binary directory to \c PATH and sets
    \c TEXMFHOME when a user-writable package tree is active.

    \sa LtxLogParser, LtxPackageManager
*/

/*!
    \enum LtxCompiler::Engine

    This enum describes the TeX engine passed to \c latexmk when compiling a
    document.

    \value PdfLaTeX
           Compiles the document using pdfLaTeX (\c{-pdf}).
    \value XeLaTeX
           Compiles the document using XeLaTeX (\c{-xelatex}).
    \value LuaLaTeX
           Compiles the document using LuaLaTeX (\c{-lualatex}).
    \value LaTeX
           Compiles the document through DVI output (\c{-pdfdvi}).
*/

/*!
    \fn void LtxCompiler::compileStarted(const QString &mainTexPath)

    This signal is emitted immediately before the compilation process for
    \a mainTexPath is started.

    \sa compile(), compileFinished()
*/

/*!
    \fn void LtxCompiler::outputReceived(const QString &chunk)

    This signal is emitted whenever merged output data \a chunk is read from
    the running \c latexmk process, or when a process startup error occurs.
*/

/*!
    \fn void LtxCompiler::compileFinished(bool success, int exitCode, const QString &pdfPath, const QString &logPath)

    This signal is emitted when a compilation run finishes. \a success is
    \c true if the process exited normally with \a exitCode equal to \c 0 and
    the output file at \a pdfPath exists; otherwise, \a success is \c false.
    \a logPath contains the expected path to the generated \c .log file.

    \note This signal is not emitted when a clean operation initiated by
    cleanAux() finishes.

    \sa compile(), compileStarted()
*/

/*!
    Constructs a compiler object with the given \a parent.
*/
LtxCompiler::LtxCompiler(QObject *parent)
    : QObject(parent)
{
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &LtxCompiler::onReadyRead);
    connect(m_process, &QProcess::finished,
            this, &LtxCompiler::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred,
            this, &LtxCompiler::onProcessError);
}

/*!
    Destroys the compiler object and requests termination of any running
    process via stop().
*/
LtxCompiler::~LtxCompiler()
{
    stop();
}

/*!
    Returns \c true if a compilation or clean process is currently running;
    otherwise returns \c false.
*/
bool LtxCompiler::isRunning() const
{
    return m_process && m_process->state() != QProcess::NotRunning;
}

/*!
    Returns the absolute path of the main \c .tex file associated with the most
    recent compile() or cleanAux() call, or an empty string if none has been
    started.
*/
QString LtxCompiler::activeMainTex() const
{
    return m_mainTexPath;
}

/*!
    Returns the absolute path to the bundled TeX binary directory for the
    current platform, or an empty string if the directory does not exist.
*/
QString LtxCompiler::bundledTexBinDir()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
#ifdef Q_OS_WIN
        QDir(appDir).filePath(QStringLiteral("assets/texmf/bin/windows")),
        QDir(appDir).filePath(QStringLiteral("../../assets/texmf/bin/windows"))
#elif defined(Q_OS_MAC)
        QDir(appDir).filePath(QStringLiteral("../Resources/assets/texmf/bin/universal-darwin")),
        QDir(appDir).filePath(QStringLiteral("assets/texmf/bin/universal-darwin")),
        QDir(appDir).filePath(QStringLiteral("../../assets/texmf/bin/universal-darwin"))
#else
        QDir(appDir).filePath(QStringLiteral("assets/texmf/bin/x86_64-linux")),
        QDir(appDir).filePath(QStringLiteral("../../assets/texmf/bin/x86_64-linux"))
#endif
    };

    for (const QString &dir : candidates) {
        const QString abs = QFileInfo(dir).absoluteFilePath();
        if (QFileInfo::exists(abs) && QFileInfo(abs).isDir()) {
            return abs;
        }
    }

    return QString();
}


/*!
    Locates and returns the path to the \c latexmk executable, or an empty
    string if it cannot be found.

    The search checks the following locations in order:
    \list 1
    \li The custom binary directory stored under \c TeX/CustomBinDir.
    \li The system \c PATH, if \c TeX/PreferSystemTex is enabled.
    \li The bundled binary directory returned by bundledTexBinDir().
    \li The system \c PATH as a final fallback.
    \endlist
*/
QString LtxCompiler::findLatexmkExecutable()
{
    DEF_SETTINGS;
    const QString customBin = GET_SETTINGS_WITH("TeX/CustomBinDir", QString, QString()).trimmed();
    const bool preferSystem = GET_SETTINGS_WITH("TeX/PreferSystemTex", bool, false);

#ifdef Q_OS_WIN
    const QString exeName = QStringLiteral("latexmk.exe");
#else
    const QString exeName = QStringLiteral("latexmk");
#endif

    if (!customBin.isEmpty()) {
        const QString customExe = QDir(customBin).filePath(exeName);
        if (QFileInfo::exists(customExe)) {
            return customExe;
        }
    }

    if (preferSystem) {
        const QString sysExe = QStandardPaths::findExecutable(QStringLiteral("latexmk"));
        if (!sysExe.isEmpty()) {
            return sysExe;
        }
    }

    const QString bundledBin = bundledTexBinDir();
    if (!bundledBin.isEmpty()) {
        const QString exe = QDir(bundledBin).filePath(exeName);
        if (QFileInfo::exists(exe)) {
            return exe;
        }
    }

    return QStandardPaths::findExecutable(QStringLiteral("latexmk"));
}

/*!
    Returns a copy of the system environment configured for TeX subprocesses.

    The returned environment updates \c PATH according to \c TeX/CustomBinDir,
    \c TeX/PreferSystemTex, and bundledTexBinDir(). If
    LtxPackageManager::activeUserTexmfHome() returns a non-empty path, it is
    assigned to \c TEXMFHOME.
*/
QProcessEnvironment LtxCompiler::buildScopedEnvironment() const
{
    DEF_SETTINGS;
    const QString customBin = GET_SETTINGS_WITH("TeX/CustomBinDir", QString, QString()).trimmed();
    const bool preferSystem = GET_SETTINGS_WITH("TeX/PreferSystemTex", bool, false);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString sep = QString(QDir::listSeparator());
    const QString bundledBin = bundledTexBinDir();
    QString curPath = env.value(QStringLiteral("PATH"));

    if (!bundledBin.isEmpty()) {
        if (preferSystem) {
            curPath = curPath.isEmpty() ? bundledBin : (curPath + sep + bundledBin);
        } else {
            curPath = curPath.isEmpty() ? bundledBin : (bundledBin + sep + curPath);
        }
    }

    if (!customBin.isEmpty()) {
        curPath = curPath.isEmpty() ? customBin : (customBin + sep + curPath);
    }

    env.insert(QStringLiteral("PATH"), curPath);

    const QString userTexmf = LtxPackageManager::activeUserTexmfHome();
    if (!userTexmf.isEmpty()) {
        env.insert(QStringLiteral("TEXMFHOME"), userTexmf);
    }

    return env;
}

/*!
    Starts an asynchronous \c latexmk build for \a mainTexPath using the
    specified \a engine, and returns \c true if the process was started.

    Returns \c false immediately if another process is already running or if
    \a mainTexPath is empty. If \c latexmk cannot be located, outputReceived()
    and compileFinished() are emitted with failure status and \c false is
    returned.

    The command line always includes \c{-synctex=1},
    \c{-interaction=nonstopmode}, and \c{-file-line-error}. If
    \c Build/ShellEscape is enabled, \c{-shell-escape} is appended. Additional
    flags from \c Build/ExtraLatexmkArgs are split with
    QProcess::splitCommand(). When the expected PDF file does not yet exist,
    \c{-g} is passed to force a rebuild.

    \sa stop(), cleanAux(), compileFinished()
*/
bool LtxCompiler::compile(const QString &mainTexPath, Engine engine)
{
    if (isRunning() || mainTexPath.isEmpty()) {
        return false;
    }

    const QString latexmk = findLatexmkExecutable();
    if (latexmk.isEmpty()) {
        emit outputReceived(tr("Error: could not locate 'latexmk' in bundled texmf/ or system PATH.\n"));
        emit compileFinished(false, -1, QString(), QString());
        return false;
    }

    const QFileInfo fi(mainTexPath);
    m_mainTexPath = fi.absoluteFilePath();
    m_isCleaning = false;

    QString engineFlag = QStringLiteral("-pdf");
    if (engine == Engine::XeLaTeX) {
        engineFlag = QStringLiteral("-xelatex");
    } else if (engine == Engine::LuaLaTeX) {
        engineFlag = QStringLiteral("-lualatex");
    } else if (engine == Engine::LaTeX) {
        engineFlag = QStringLiteral("-pdfdvi");
    }

    const QString expectedPdf = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() + QStringLiteral(".pdf");

    DEF_SETTINGS;
    const bool shellEscape = GET_SETTINGS_WITH("Build/ShellEscape", bool, false);
    const QString extraRaw = GET_SETTINGS_WITH("Build/ExtraLatexmkArgs", QString, QString()).trimmed();

    QStringList args = {
        engineFlag,
        QStringLiteral("-synctex=1"),
        QStringLiteral("-interaction=nonstopmode"),
        QStringLiteral("-file-line-error")
    };

    if (shellEscape) {
        args << QStringLiteral("-shell-escape");
    }

    if (!extraRaw.isEmpty()) {
        args.append(QProcess::splitCommand(extraRaw));
    }

    if (!QFileInfo::exists(expectedPdf)) {
        args << QStringLiteral("-g");
    }

    args << fi.fileName();

    m_process->setWorkingDirectory(fi.absolutePath());
    m_process->setProcessEnvironment(buildScopedEnvironment());
    emit compileStarted(m_mainTexPath);
    m_process->start(latexmk, args);
    return true;
}

/*!
    Requests termination of the running process. If the process is still
    running after 1500 milliseconds, it is forcefully killed.

    Does nothing if isRunning() returns \c false.
*/
void LtxCompiler::stop()
{
    if (!isRunning()) {
        return;
    }

    m_process->terminate();
    QTimer::singleShot(1500, this, [this]() {
        if (isRunning()) {
            m_process->kill();
        }
    });
}

/*!
    Removes auxiliary build files generated for \a mainTexPath by running
    \c{latexmk -c}. Returns \c true if the process was started; otherwise
    returns \c false.

    Returns \c false if another process is currently running, \a mainTexPath is
    empty, or \c latexmk cannot be found.
*/
bool LtxCompiler::cleanAux(const QString &mainTexPath)
{
    if (isRunning() || mainTexPath.isEmpty()) {
        return false;
    }

    const QString latexmk = findLatexmkExecutable();
    if (latexmk.isEmpty()) {
        return false;
    }

    const QFileInfo fi(mainTexPath);
    m_mainTexPath = fi.absoluteFilePath();
    m_isCleaning = true;

    m_process->setWorkingDirectory(fi.absolutePath());
    m_process->setProcessEnvironment(buildScopedEnvironment());
    m_process->start(latexmk, {QStringLiteral("-c"), fi.fileName()});
    return true;
}

/*!
    Reads all available merged output from the subprocess and emits
    outputReceived() if any data was read.
*/
void LtxCompiler::onReadyRead()
{
    const QByteArray data = m_process->readAllStandardOutput();
    if (!data.isEmpty()) {
        emit outputReceived(QString::fromUtf8(data));
    }
}

/*!
    Handles completion of the subprocess with \a exitCode and \a exitStatus.
    Flushes any buffered output and emits compileFinished() for compilation
    runs.
*/
void LtxCompiler::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    onReadyRead();
    if (m_isCleaning) {
        m_isCleaning = false;
        return;
    }

    const QFileInfo fi(m_mainTexPath);
    const QString base = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName();
    const QString pdfPath = base + QStringLiteral(".pdf");
    const QString logPath = base + QStringLiteral(".log");

    const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0 && QFileInfo::exists(pdfPath));
    emit compileFinished(ok, exitCode, pdfPath, logPath);
}

/*!
    Handles subprocess errors reported via QProcess::errorOccurred(). Emits a
    formatted error message via outputReceived() followed by compileFinished()
    with failure status unless a clean operation is active.
*/
void LtxCompiler::onProcessError(QProcess::ProcessError error)
{
    Q_UNUSED(error);

    if (m_isCleaning) {
        m_isCleaning = false;
        return;
    }

    emit outputReceived(tr("Process error: %1\n").arg(m_process->errorString()));
    emit compileFinished(false, -1, QString(), QString());
}

LTX_END_NAMESPACE
