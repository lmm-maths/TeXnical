#include <LtxApplication>
#include <LtxCommandLine>
#include <LtxMainWindow>

#include <QDebug>
#include <QFileInfo>

#ifdef LTX_USE_NAMESPACE
using namespace LTX_NAMESPACE_NAME;
#endif

namespace
{

LtxCommandLine::Result buildOpenTargetCommand(const QString &path)
{
    LtxCommandLine::Result res;
    const QFileInfo fi(path);
    const QString absPath = fi.absoluteFilePath();
    if (fi.isDir()) {
        res.projectDir = absPath;
    } else {
        LtxCommandLine::FileTarget ft;
        ft.path = absPath;
        res.files.append(ft);
    }
    return res;
}

} // namespace

int main(int argc, char *argv[])
{
    LtxApplication app(argc, argv, true);

    qSetMessagePattern("[%{time HH:mm:ss.zzz}][%{function}:%{line}] %{message}");

    const LtxCommandLine::Result cmd = LtxCommandLine::parse(app);
    if (cmd.status != LtxCommandLine::Status::Continue) {
        return cmd.exitCode;
    }

    if (!cmd.newInstance && app.isSecondary()) {
        const bool sent = app.sendMessage(LtxCommandLine::toJson(cmd), 1500);
        if (!sent) {
            qWarning() << "TeXnical: Primary instance did not respond (PID:" << app.primaryPid()
            << "user:" << app.primaryUser() << ").";
#ifdef Q_OS_UNIX
            qWarning() << "If this persists after a crash, check /dev/shm for stale TeXnical IPC files.";
#endif
            return 1;
        }
        return 0;
    }

    LtxMainWindow *mainWindow = new LtxMainWindow(cmd.noSession);

    if (!cmd.newInstance) {
        QObject::connect(&app, &LtxApplication::messageReceived, mainWindow,
                         [mainWindow](quint32, const QByteArray &payload) {
                             bool ok = false;
                             const LtxCommandLine::Result incoming = LtxCommandLine::fromJson(payload, &ok);
                             if (ok) {
                                 mainWindow->applyCommandLine(incoming);
                             }
                         });
        QObject::connect(&app, &LtxApplication::instanceStarted, mainWindow, [mainWindow]() {
            mainWindow->setWindowState((mainWindow->windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
            mainWindow->raise();
            mainWindow->activateWindow();
        });
    }

    QObject::connect(&app, &LtxApplication::fileOpenRequested, mainWindow,
                     [mainWindow](const QString &filePath) {
                         mainWindow->applyCommandLine(buildOpenTargetCommand(filePath));
                     });

    mainWindow->showMaximized();
    mainWindow->applyCommandLine(cmd);

    for (const QString &pendingPath : app.takePendingOpenFiles()) {
        mainWindow->applyCommandLine(buildOpenTargetCommand(pendingPath));
    }

    return app.exec();
}
