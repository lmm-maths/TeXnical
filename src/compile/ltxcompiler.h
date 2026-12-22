#ifndef LTXCOMPILER_H
#define LTXCOMPILER_H

#include <QObject>
#include <QProcess>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxCompiler : public QObject
{
    Q_OBJECT

public:
    enum class Engine
    {
        PdfLaTeX = 0,
        XeLaTeX = 1,
        LuaLaTeX = 2,
        LaTeX = 3
    };

public:
    explicit LtxCompiler(QObject *parent = nullptr);
    ~LtxCompiler() override;

public:
    bool isRunning() const;
    QString activeMainTex() const;

    static QString bundledTexBinDir();
    static QString findLatexmkExecutable();

public slots:
    bool compile(const QString &mainTexPath, Engine engine = Engine::PdfLaTeX);
    void stop();
    bool cleanAux(const QString &mainTexPath);

signals:
    void compileStarted(const QString &mainTexPath);
    void outputReceived(const QString &chunk);
    void compileFinished(bool success, int exitCode, const QString &pdfPath, const QString &logPath);

private slots:
    void onReadyRead();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);

private:
    QProcessEnvironment buildScopedEnvironment() const;

private:
    QProcess *m_process = nullptr;
    QString m_mainTexPath;
    bool m_isCleaning = false;
};

LTX_END_NAMESPACE

#endif // LTXCOMPILER_H
