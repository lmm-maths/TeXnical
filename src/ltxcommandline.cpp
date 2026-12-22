#include <LtxCommandLine>

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

LTX_NAMESPACE

namespace {

int parsePositiveInt(const QString &str, bool *ok = nullptr)
{
    bool valid = false;
    const int val = str.toInt(&valid);
    if (!valid || val <= 0) {
        if (ok) *ok = false;
        return -1;
    }
    if (ok) *ok = true;
    return val;
}

}

/*!
    \class LtxCommandLine
    \inmodule TeXnical
    \brief Parses and serializes command-line arguments for TeXnical.

    LtxCommandLine handles Kate/Vim-style \c {+<line>} positional offsets,
    standard flags (including \c --line, \c --column, \c --new-instance,
    \c --read-only, \c --no-session, \c --stdin, \c --project, \c --build,
    \c --engine, \c --clean, \c --theme, and \c --packages), and compact JSON
    serialization for forwarding invocations from secondary instances to the
    primary instance.
*/

/*!
    \enum LtxCommandLine::Status

    This enum indicates whether application startup should proceed after
    parsing command-line arguments.

    \value Continue
           Parsing succeeded and the application should continue launching.
    \value ExitOk
           A terminal informational option (\c --help or \c --version) was
           handled and the process should exit with code \c 0.
    \value ExitError
           Invalid arguments or option values were supplied and the process
           should exit with a non-zero error code.
*/

/*!
    \struct LtxCommandLine::FileTarget
    \inmodule TeXnical
    \brief Represents a file argument with optional 1-based cursor coordinates.

    \a line and \a column default to \c -1 when unspecified. Trailing
    \c {:line} and \c {:line:col} suffixes are parsed without breaking Windows
    drive letter prefixes.
*/

/*!
    \struct LtxCommandLine::Result
    \inmodule TeXnical
    \brief Holds the complete parsed state of a command-line invocation.
*/

LtxCommandLine::FileTarget LtxCommandLine::parseFileTarget(
    const QString &rawArg, const QDir &cwd, int defaultLine, int defaultColumn)
{
    FileTarget target;
    target.line = defaultLine;
    target.column = defaultColumn;

    const QString directPath = cwd.absoluteFilePath(rawArg);
    if (QFileInfo::exists(directPath)) {
        target.path = QFileInfo(directPath).absoluteFilePath();
        return target;
    }

    // parse trailing :line or :line:col (without breaking Windows C:\... drive letters)
    QString base = rawArg;
    const int lastColon = base.lastIndexOf(QLatin1Char(':'));
    if (lastColon > 1) {
        bool ok1 = false;
        const int num1 = parsePositiveInt(base.mid(lastColon + 1), &ok1);
        if (ok1) {
            const QString prefix = base.left(lastColon);
            const int prevColon = prefix.lastIndexOf(QLatin1Char(':'));
            if (prevColon > 1) {
                bool ok2 = false;
                const int num2 = parsePositiveInt(prefix.mid(prevColon + 1), &ok2);
                if (ok2) {
                    const QString candidate = cwd.absoluteFilePath(prefix.left(prevColon));
                    if (QFileInfo::exists(candidate) || !prefix.left(prevColon).isEmpty()) {
                        target.path = QFileInfo(candidate).absoluteFilePath();
                        target.line = num2;
                        target.column = num1;
                        return target;
                    }
                }
            }

            const QString candidate = cwd.absoluteFilePath(prefix);
            target.path = QFileInfo(candidate).absoluteFilePath();
            target.line = num1;
            return target;
        }
    }

    target.path = QFileInfo(directPath).absoluteFilePath();
    return target;
}

/*!
    Parses the arguments of \a app and returns a \l Result structure.

    Pre-extracts \c {+<line>} tokens prior to invoking QCommandLineParser,
    validates engine and theme names, separates directory arguments into
    \c projectDir and file arguments into \c files, and reads standard input
    when \c --stdin is set.
*/
LtxCommandLine::Result LtxCommandLine::parse(const QCoreApplication &app)
{
    Result res;
    res.workingDirectory = QDir::currentPath();

    // extract some args before `QCommandLineParser` sees them
    QStringList filteredArgs;
    int plusLine = -1;
    const QStringList rawArgs = app.arguments();
    for (int i = 0; i < rawArgs.size(); ++i) {
        const QString &arg = rawArgs.at(i);
        if (i > 0 && arg.startsWith(QLatin1Char('+')) && arg.size() > 1) {
            bool ok = false;
            const int parsed = parsePositiveInt(arg.mid(1), &ok);
            if (ok) {
                plusLine = parsed;
                continue;
            }
        }

        filteredArgs.append(arg);
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QCoreApplication::translate("LtxCommandLine", "TeXnical — Offline-first LaTeX IDE"));
    const QCommandLineOption helpOpt = parser.addHelpOption();
    const QCommandLineOption verOpt = parser.addVersionOption();

    const QCommandLineOption lineOpt(
        {QStringLiteral("l"), QStringLiteral("line")},
        QCoreApplication::translate("LtxCommandLine", "Navigate to 1-based line number."),
        QStringLiteral("line"));
    const QCommandLineOption colOpt(
        {QStringLiteral("c"), QStringLiteral("column")},
        QCoreApplication::translate("LtxCommandLine", "Navigate to 1-based column number."),
        QStringLiteral("column"));
    const QCommandLineOption newInstOpt(
        {QStringLiteral("n"), QStringLiteral("new-instance")},
        QCoreApplication::translate("LtxCommandLine", "Open a new independent TeXnical window."));
    const QCommandLineOption readOnlyOpt(
        {QStringLiteral("r"), QStringLiteral("read-only")},
        QCoreApplication::translate("LtxCommandLine", "Open specified file(s) in read-only mode."));
    const QCommandLineOption noSessionOpt(
        QStringLiteral("no-session"),
        QCoreApplication::translate("LtxCommandLine", "Start without restoring the previous session."));
    const QCommandLineOption stdinOpt(
        {QStringLiteral("i"), QStringLiteral("stdin")},
        QCoreApplication::translate("LtxCommandLine", "Read document content from standard input."));
    const QCommandLineOption projectOpt(
        {QStringLiteral("p"), QStringLiteral("project")},
        QCoreApplication::translate("LtxCommandLine", "Open directory as active project."),
        QStringLiteral("dir"));
    const QCommandLineOption buildOpt(
        {QStringLiteral("b"), QStringLiteral("build")},
        QCoreApplication::translate("LtxCommandLine", "Compile the project after opening."));
    const QCommandLineOption engineOpt(
        {QStringLiteral("e"), QStringLiteral("engine")},
        QCoreApplication::translate("LtxCommandLine", "LaTeX engine (pdflatex, xelatex, lualatex)."),
        QStringLiteral("engine"));
    const QCommandLineOption cleanOpt(
        QStringLiteral("clean"),
        QCoreApplication::translate("LtxCommandLine", "Clean auxiliary build files."));
    const QCommandLineOption themeOpt(
        QStringLiteral("theme"),
        QCoreApplication::translate("LtxCommandLine", "Color scheme (light, dark, system)."),
        QStringLiteral("mode"));
    const QCommandLineOption pkgOpt(
        QStringLiteral("packages"),
        QCoreApplication::translate("LtxCommandLine", "Open the TeX Package Manager dialog."));

    parser.addOptions({
        lineOpt, colOpt, newInstOpt, readOnlyOpt, noSessionOpt,
        stdinOpt, projectOpt, buildOpt, engineOpt, cleanOpt, themeOpt, pkgOpt
    });

    parser.addPositionalArgument(
        QStringLiteral("paths"),
        QCoreApplication::translate("LtxCommandLine", "Files (with optional :line[:col]) or project folders to open."),
        QStringLiteral("[paths...]"));

    QTextStream out(stdout);
    QTextStream err(stderr);

    if (!parser.parse(filteredArgs)) {
        err << parser.errorText() << Qt::endl << Qt::endl << parser.helpText();
        res.status = Status::ExitError;
        res.exitCode = 1;
        return res;
    }

    if (parser.isSet(helpOpt)) {
        out << parser.helpText();
        res.status = Status::ExitOk;
        res.exitCode = 0;
        return res;
    }

    if (parser.isSet(verOpt)) {
        out << QCoreApplication::applicationName() << QLatin1Char(' ')
        << QCoreApplication::applicationVersion() << Qt::endl;
        res.status = Status::ExitOk;
        res.exitCode = 0;
        return res;
    }

    int defaultLine = plusLine;
    if (parser.isSet(lineOpt)) {
        bool ok = false;
        defaultLine = parsePositiveInt(parser.value(lineOpt), &ok);
        if (!ok) {
            err << QCoreApplication::translate("LtxCommandLine", "Invalid --line value.") << Qt::endl;
            res.status = Status::ExitError;
            res.exitCode = 1;
            return res;
        }
    }

    int defaultCol = -1;
    if (parser.isSet(colOpt)) {
        bool ok = false;
        defaultCol = parsePositiveInt(parser.value(colOpt), &ok);
        if (!ok) {
            err << QCoreApplication::translate("LtxCommandLine", "Invalid --column value.") << Qt::endl;
            res.status = Status::ExitError;
            res.exitCode = 1;
            return res;
        }
    }

    if (parser.isSet(engineOpt)) {
        const QString eng = parser.value(engineOpt).trimmed().toLower();
        if (eng != QLatin1String("pdflatex")
            && eng != QLatin1String("xelatex")
            && eng != QLatin1String("lualatex")) {
            err << QCoreApplication::translate("LtxCommandLine",
                "Unknown engine '%1'. Expected pdflatex, xelatex, or lualatex.")
                    .arg(eng)
                << Qt::endl;
            res.status = Status::ExitError;
            res.exitCode = 1;
            return res;
        }

        res.engine = eng;
    }

    if (parser.isSet(themeOpt)) {
        const QString th = parser.value(themeOpt).trimmed().toLower();
        if (th != QLatin1String("light")
            && th != QLatin1String("dark")
            && th != QLatin1String("system")) {
            err << QCoreApplication::translate("LtxCommandLine",
                "Unknown theme '%1'. Expected light, dark, or system.")
                    .arg(th)
                << Qt::endl;
            res.status = Status::ExitError;
            res.exitCode = 1;
            return res;
        }

        res.theme = th;
    }

    const QDir cwd(res.workingDirectory);
    if (parser.isSet(projectOpt)) {
        res.projectDir = QFileInfo(cwd.absoluteFilePath(parser.value(projectOpt))).absoluteFilePath();
    }

    res.newInstance = parser.isSet(newInstOpt);
    res.readOnly = parser.isSet(readOnlyOpt);
    res.noSession = parser.isSet(noSessionOpt);
    res.readStdin = parser.isSet(stdinOpt);
    res.buildOnOpen = parser.isSet(buildOpt);
    res.cleanAux = parser.isSet(cleanOpt);
    res.openPackages = parser.isSet(pkgOpt);

    for (const QString &posArg : parser.positionalArguments()) {
        const QString absCandidate = QFileInfo(cwd.absoluteFilePath(posArg)).absoluteFilePath();
        if (QFileInfo(absCandidate).isDir()) {
            if (res.projectDir.isEmpty()) {
                res.projectDir = absCandidate;
            }
        } else {
            res.files.append(parseFileTarget(posArg, cwd, defaultLine, defaultCol));
        }
    }

    if (res.readStdin) {
        QFile inFile;
        if (inFile.open(stdin, QIODevice::ReadOnly)) {
            res.stdinContent = QString::fromUtf8(inFile.readAll());
        }
    }

    return res;
}

/*!
    Serializes \a result into a compact UTF-8 JSON payload suitable for IPC
    forwarding between secondary and primary instances.
*/
QByteArray LtxCommandLine::toJson(const Result &result)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("v"), 1);
    obj.insert(QStringLiteral("cwd"), result.workingDirectory);
    obj.insert(QStringLiteral("projectDir"), result.projectDir);
    obj.insert(QStringLiteral("readOnly"), result.readOnly);
    obj.insert(QStringLiteral("readStdin"), result.readStdin);

    if (result.readStdin) {
        obj.insert(QStringLiteral("stdinContent"), result.stdinContent);
    }

    obj.insert(QStringLiteral("buildOnOpen"), result.buildOnOpen);
    obj.insert(QStringLiteral("cleanAux"), result.cleanAux);
    obj.insert(QStringLiteral("openPackages"), result.openPackages);
    obj.insert(QStringLiteral("engine"), result.engine);
    obj.insert(QStringLiteral("theme"), result.theme);

    QJsonArray filesArr;

    for (const FileTarget &ft : result.files) {
        QJsonObject fObj;
        fObj.insert(QStringLiteral("path"), ft.path);
        fObj.insert(QStringLiteral("line"), ft.line);
        fObj.insert(QStringLiteral("column"), ft.column);
        filesArr.append(fObj);
    }

    obj.insert(QStringLiteral("files"), filesArr);

    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

/*!
    Deserializes a \l Result from compact JSON \a data. If \a ok is non-null,
    sets \c {*ok} to \c true on success or \c false if \a data is malformed or
    not a JSON object.
*/
LtxCommandLine::Result LtxCommandLine::fromJson(const QByteArray &data, bool *ok)
{
    Result res;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (ok) *ok = false;
        return res;
    }

    const QJsonObject obj = doc.object();
    res.workingDirectory = obj.value(QStringLiteral("cwd")).toString();
    res.projectDir = obj.value(QStringLiteral("projectDir")).toString();
    res.readOnly = obj.value(QStringLiteral("readOnly")).toBool();
    res.readStdin = obj.value(QStringLiteral("readStdin")).toBool();
    res.stdinContent = obj.value(QStringLiteral("stdinContent")).toString();
    res.buildOnOpen = obj.value(QStringLiteral("buildOnOpen")).toBool();
    res.cleanAux = obj.value(QStringLiteral("cleanAux")).toBool();
    res.openPackages = obj.value(QStringLiteral("openPackages")).toBool();
    res.engine = obj.value(QStringLiteral("engine")).toString();
    res.theme = obj.value(QStringLiteral("theme")).toString();

    const QJsonArray filesArr = obj.value(QStringLiteral("files")).toArray();
    for (const QJsonValue &v : filesArr) {
        const QJsonObject fObj = v.toObject();
        FileTarget ft;
        ft.path = fObj.value(QStringLiteral("path")).toString();
        ft.line = fObj.value(QStringLiteral("line")).toInt(-1);
        ft.column = fObj.value(QStringLiteral("column")).toInt(-1);
        if (!ft.path.isEmpty()) {
            res.files.append(ft);
        }
    }

    if (ok) *ok = true;
    return res;
}

LTX_END_NAMESPACE
