#ifndef LTXMAINWINDOW_H
#define LTXMAINWINDOW_H

#include <LtxCommandLine>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QMainWindow>
#include <QPointer>

#include <git/LtxGitManager>
#include <widgets/LtxLogDrawer>

class QSplitter;

LTX_NAMESPACE

class LtxAboutDialog;
class LtxCommandPalette;
class LtxCommandRefDialog;
class LtxCompiler;
class LtxEditor;
class LtxFindBar;
class LtxGitManager;
class LtxHistoryDialog;
class LtxLicenseDialog;
class LtxLogDrawer;
class LtxMenuBar;
class LtxPackageManager;
class LtxPdfPane;
class LtxProjectIndexer;
class LtxSidebar;
class LtxStackedWidget;
class LtxStatusBar;
class LtxSymbolDrawer;
class LtxTabWidget;
class LtxTexLiveManager;

class LtxMainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit LtxMainWindow(bool skipSessionRestore = false, QWidget *parent = nullptr);
    ~LtxMainWindow();

public:
    void applyCommandLine(const LtxCommandLine::Result &cmd);

protected:
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setupUi();
    void connectSignals();
    void connectSignalsForRecent();
    void loadProject(const QString &dirPath);
    void updateMenuAndTitle();
    LtxEditor *currentEditor() const;
    void applyDiagnosticsToEditor(LtxEditor *ed) const;
    void applyDiagnosticsToOpenEditors() const;

    QString detectMainTexFile(const QString &dirPath) const;
    void saveSession();
    void restoreSession(bool restoreProjects = true);
    void scheduleSessionSave();
    LtxEditor *findEditorByPath(const QString &filePath) const;
    LtxTabWidget *tabWidgetForPath(const QString &filePath) const;
    void watchFile(const QString &filePath);
    void unwatchFile(const QString &filePath);
    void onExternalFileChanged(const QString &path);
    void refreshProjectPdfPreview();
    void refreshGitRepositoryContext();
    void insertWizardLatex(LtxEditor *ed,
        const QString &latex,
        const QStringList &packages,
        bool ensurePreamblePackages);

    void autoDetectMainTexIfEmpty(const QString &candidateTexPath = QString());
    void routeEditAction(unsigned int sciMsg);
    void updateEditActionsForFocus();

private slots:
    void onAction_F_N();
    void onAction_F_F();
    void onAction_F_O();
    void onAction_F_T();
    void onAction_F_R_C();
    void onAction_F_R_L();
    void onAction_F_S();
    void onAction_F_S_assistant(LtxEditor *ed);
    void onAction_F_A();
    void onAction_F_L();
    void onAction_F_E();
    void onAction_F_M();
    void onAction_F_D_F();
    void onAction_F_D_T();
    void onAction_F_C();
    void onAction_F_H();
    void onAction_F_B();
    void onAction_F_P();
    void onAction_F_Q();
    void onAction_I_T();
    void onAction_I_F();
    void onAction_I_Z();
    void onAction_E_M();
    void onAction_T_W();
    void onAction_T_V_E(bool checked);
    void onAction_T_V_C();
    void onAction_T_V_B();
    void onAction_T_C();
    void onAction_T_P();
    void onAction_T_M();
    void onAction_H_L();
    void onAction_W_S(bool checked);

    void onFileOpenRequested(const QString &filePath);
    void onSetMainTexRequested(const QString &filePath);
    void onDirectoryDropped(const QString &dirPath);
    void onFilesDropped(const QStringList &filePaths);
    void onTabStateChanged();
    void onActiveProjectChanged(const QString &dirPath);
    void onCloseProjectRequested(const QString &dirPath);
    void onFileRenamed(const QString &oldPath, const QString &newPath);
    void onNavigateToLocation(const QString &filePath, int line, int column);
    void onEditorWordCountChanged(int count);

    void compileCurrentProject();
    void setLogDrawerVisible(bool visible);
    void onCompileStarted(const QString &mainTexPath);
    void onCompileOutput(const QString &chunk);
    void onCompileFinished(bool success, int exitCode, const QString &pdfPath, const QString &logPath);
    void onForwardSyncRequested();
    void onInverseSyncRequested(int page0, const QPointF &pdfPoint);
    void onLogIssueActivated(const QString &filePath, int line);
    void onInstallPackagesRequested(const QStringList &files);
    void onChangePackageLocationRequested();
    void onPackageInstallStarted(const QStringList &packages, const QString &targetDir);
    void onPackageInstallOutput(const QString &chunk);
    void onPackageInstallFinished(bool success, const QStringList &installedPackages);
    void startCompile(bool resetAutoInstall);

    void onGitRepositoryChanged(const LtxGitRepoInfo &info);
    void onGitFilesModified(const QStringList &absFilePaths);

    void openCommandPalette(const QString &prefix = QString());

private:
    bool m_noSession = false;

    LtxMenuBar *m_menuBar;
    QSplitter *m_mainSplitter;
    LtxSidebar *m_sidebar;
    LtxFindBar *m_findBar = nullptr;
    LtxStackedWidget *m_stackedWidget;
    LtxTabWidget *m_tabWidget;
    LtxPdfPane *m_pdfPane;
    LtxLogDrawer *m_logDrawer;
    QSplitter *m_centerSplitter;
    LtxStatusBar *m_statusBar;

    QString m_projectDir;
    QString m_mainTexFile;
    QHash<QString, QString> m_projectMainFiles;
    QHash<QString, qint64> m_lastSelfSaveMs;
    LtxTexLiveManager *m_texLiveManager = nullptr;

    QFileSystemWatcher *m_fileWatcher;
    QTimer *m_sessionSaveTimer;
    QSet<QString> m_savingPaths;
    QSet<QString> m_pendingWatchPaths;
    bool m_restoringSession = false;
    QHash<QString, LtxProjectIndexer *> m_projectIndexers;
    LtxCompiler *m_compiler = nullptr;
    QString m_compileOutput;
    LtxPackageManager *m_pkgManager = nullptr;
    QStringList m_lastMissingFiles;
    QList<LtxLogEntry> m_lastDiagnostics;
    int m_autoInstallAttempts = 0;
    QString m_lastInstallLog;

    LtxSymbolDrawer *m_symbolDrawer = nullptr;
    LtxCommandPalette *m_commandPalette = nullptr;
    QElapsedTimer m_doubleShiftTimer;
    bool m_shiftPressedAlone = false;

    LtxGitManager *m_gitManager = nullptr;
    QPointer<LtxHistoryDialog> m_historyDialog;
    QPointer<LtxCommandRefDialog> m_commandRefDialog;
    QPointer<LtxLicenseDialog> m_licenseDialog;
    QPointer<LtxAboutDialog> m_aboutDialog;
};

LTX_END_NAMESPACE

#endif // LTXMAINWINDOW_H
