#ifndef LTXCOMMANDLINE_H
#define LTXCOMMANDLINE_H

#include <QDir>
#include <QList>
#include <QString>
#include <QStringList>

#include <LtxGlobals>

class QCoreApplication;

LTX_NAMESPACE

class LtxCommandLine
{
public:
    enum class Status
    {
        Continue,
        ExitOk,
        ExitError
    };

    struct FileTarget
    {
        QString path;
        //! Codeforces convention
        int line = -1;
        //! Codeforces convention
        int column = -1;
    };

    struct Result
    {
        Status status = Status::Continue;
        int exitCode = 0;

        QString workingDirectory;
        QList<FileTarget> files;
        QString projectDir;

        bool newInstance = false;
        bool readOnly = false;
        bool noSession = false;
        bool readStdin = false;
        QString stdinContent;

        bool buildOnOpen = false;
        bool cleanAux = false;
        bool openPackages = false;
        //! pdflatex, xelatx, lualatex, latex
        QString engine;
        //! light, dark, system
        QString theme;
    };

    static Result parse(const QCoreApplication &app);
    static QByteArray toJson(const Result &result);
    static Result fromJson(const QByteArray &data, bool *ok = nullptr);

private:
    static FileTarget parseFileTarget(const QString &rawArg, const QDir &cwd,
        int defaultLine, int defaultColumn);
};

LTX_END_NAMESPACE

#endif // LTXCOMMANDLINE_H
