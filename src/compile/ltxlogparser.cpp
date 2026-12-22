#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <compile/LtxLogParser>

LTX_NAMESPACE

namespace
{

QString resolveLogFilePath(const QString &rawPath, const QString &projectDir)
{
    QString p = rawPath.trimmed();
    if (p.isEmpty()) {
        return QString();
    }

    if (p.startsWith(QLatin1Char('"'))) {
        p.remove(0, 1);
    }

    if (p.endsWith(QLatin1Char('"'))) {
        p.chop(1);
    }

    QFileInfo fi(p);
    if (fi.isAbsolute()) {
        return fi.absoluteFilePath();
    }

    if (!projectDir.isEmpty()) {
        return QFileInfo(QDir(projectDir).filePath(p)).absoluteFilePath();
    }

    return p;
}

bool looksLikeTexFileToken(const QString &tok)
{
    if (tok.isEmpty()) {
        return false;
    }

    return tok.startsWith(QLatin1String("./"))
        || tok.startsWith(QLatin1String("../"))
        || tok.startsWith(QLatin1Char('/'))
        || (tok.size() > 2 && tok.at(1) == QLatin1Char(':') && tok.at(2) == QLatin1Char('/'))
        || tok.endsWith(QLatin1String(".tex"), Qt::CaseInsensitive)
        || tok.endsWith(QLatin1String(".ltx"), Qt::CaseInsensitive)
        || tok.endsWith(QLatin1String(".sty"), Qt::CaseInsensitive)
        || tok.endsWith(QLatin1String(".cls"), Qt::CaseInsensitive)
        || tok.endsWith(QLatin1String(".bib"), Qt::CaseInsensitive)
        || tok.endsWith(QLatin1String(".bbl"), Qt::CaseInsensitive)
        || tok.endsWith(QLatin1String(".aux"), Qt::CaseInsensitive);
}

QStringList unwrapLogLines(const QByteArray &rawBytes)
{
    QList<QByteArray> rawLines = rawBytes.split('\n');
    for (QByteArray &l : rawLines) {
        if (l.endsWith('\r')) {
            l.chop(1);
        }
    }

    QStringList unwrapped;
    unwrapped.reserve(rawLines.size());

    int i = 0;
    while (i < rawLines.size()) {
        QByteArray combined = rawLines.at(i);

        // TeX wraps at 79 bytes
        while (rawLines.at(i).size() == 79 && i + 1 < rawLines.size()) {
            const QByteArray &next = rawLines.at(i + 1);
            if (next.isEmpty()) {
                break;
            }

            combined.append(next);
            ++i;
            if (next.size() < 79) {
                break;
            }
        }

        unwrapped.append(QString::fromUtf8(combined));
        ++i;
    }

    return unwrapped;
}

int parseTrailingIntAfter(const QString &text, const QString &marker)
{
    const int idx = text.lastIndexOf(marker);
    if (idx < 0) {
        return 0;
    }

    int p = idx + marker.size();
    while (p < text.size() && text.at(p).isSpace()) {
        ++p;
    }

    int numEnd = p;
    while (numEnd < text.size() && text.at(numEnd).isDigit()) {
        ++numEnd;
    }

    if (numEnd == p) {
        return 0;
    }

    bool ok = false;
    const int val = QStringView{text}.sliced(p, numEnd - p).toInt(&ok);
    return ok ? val : 0;
}

void updateFileStack(const QString &line, QStringList &fileStack)
{
    const int n = line.size();
    for (int i = 0; i < n; ++i) {
        const QChar c = line.at(i);
        if (c == QLatin1Char('(')) {
            int j = i + 1;
            while (j < n && !line.at(j).isSpace() && line.at(j) != QLatin1Char(')')
                   && line.at(j) != QLatin1Char('(')) {
                ++j;
            }

            const QString tok = line.mid(i + 1, j - (i + 1));
            if (looksLikeTexFileToken(tok)) {
                fileStack.append(tok);
            } else {
                fileStack.append(QString()); // Non-file paren placeholder to keep balance
            }
        } else if (c == QLatin1Char(')')) {
            if (!fileStack.isEmpty()) {
                fileStack.removeLast();
            }
        }
    }
}

QString currentTopFile(const QStringList &fileStack, const QString &projectDir)
{
    for (int i = fileStack.size() - 1; i >= 0; --i) {
        if (!fileStack.at(i).isEmpty()) {
            return resolveLogFilePath(fileStack.at(i), projectDir);
        }
    }

    return QString();
}

}

/*!
    \class LtxLogParser
    \inmodule TeXnical
    \brief Extracts diagnostics and missing-file references from TeX log files.

    LtxLogParser parses raw \c .log output produced by pdfTeX, XeTeX, or LuaTeX
    without using regular expressions. It unwraps 79-byte TeX line breaks and
    tracks the active source file stack using balanced parentheses in the log
    stream.

    \sa LtxCompiler, LtxPackageManager
*/

/*!
    Parses the TeX log file at \a logPath and returns a list of extracted
    LtxLogEntry diagnostics. Relative paths are resolved against \a projectDir.

    Returns an empty list if \a logPath cannot be opened for reading.

    \sa parseContent()
*/
QList<LtxLogEntry> LtxLogParser::parseFile(const QString &logPath, const QString &projectDir)
{
    QFile f(logPath);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return parseContent(f.readAll(), projectDir);
}

/*!
    Parses raw log data from \a rawBytes and returns a list of extracted
    LtxLogEntry diagnostics. Relative file paths are resolved against
    \a projectDir.

    The parser recognizes the following diagnostic formats:
    \list
    \li \c{-file-line-error} entries of the form \c{<path>:<line>: <message>}.
    \li Classic TeX error lines prefixed with \c{"! "}, scanning forward up to
        eight lines for an \c{l.<line>} indicator.
    \li LaTeX, font, package, and class warnings, including indented
        continuation lines and trailing \c{"on input line <n>"} markers.
    \li Overfull and underfull \c{\hbox} and \c{\vbox} bad-box notices.
    \endlist

    \sa parseFile(), extractMissingFiles()
*/
QList<LtxLogEntry> LtxLogParser::parseContent(const QByteArray &rawBytes, const QString &projectDir)
{
    QList<LtxLogEntry> entries;
    const QStringList lines = unwrapLogLines(rawBytes);
    QStringList fileStack;

    for (int i = 0; i < lines.size(); ++i) {
        const QString &line = lines.at(i);

        // -file-line-error format <path>:<line>: <message>
        const int colon1 = line.indexOf(QLatin1Char(':'));
        if (colon1 > 0) {
            // Windows drive letters
            const int searchFrom = (colon1 == 1 && line.size() > 2 && line.at(2) == QLatin1Char('/'))
                ? line.indexOf(QLatin1Char(':'), 2) : colon1;

            if (searchFrom > 0) {
                const int colon2 = line.indexOf(QLatin1Char(':'), searchFrom + 1);
                if (colon2 > searchFrom + 1) {
                    const QString filePart = line.left(searchFrom);
                    const QString linePart = line.mid(searchFrom + 1, colon2 - (searchFrom + 1));
                    bool ok = false;
                    const int lineNum = linePart.toInt(&ok);
                    if (ok && lineNum > 0 && looksLikeTexFileToken(filePart)) {
                        QString msg = line.mid(colon2 + 1).trimmed();
                        QString raw = line;
                        // Capture l.<line> context
                        if (i + 1 < lines.size() && lines.at(i + 1).startsWith(QLatin1String("l."))) {
                            raw += QLatin1Char('\n') + lines.at(i + 1);
                            ++i;
                        }

                        entries.append({
                            LtxLogEntry::Error,
                            resolveLogFilePath(filePart, projectDir),
                            lineNum,
                            msg
                        });

                        continue;
                    }
                }
            }
        }

        // TeX error ! <message>
        if (line.startsWith(QLatin1String("! "))) {
            const QString msg = line.mid(2).trimmed();
            QString raw = line;
            int errLine = 0;

            const int scanLimit = qMin(lines.size(), i + 8);
            for (int k = i + 1; k < scanLimit; ++k) {
                const QString &sub = lines.at(k);
                raw += QLatin1Char('\n') + sub;
                if (sub.startsWith(QLatin1String("l."))) {
                    int p = 2;
                    while (p < sub.size() && sub.at(p).isDigit()) {
                        ++p;
                    }

                    errLine = QStringView{sub}.sliced(2, p - 2).toInt();
                    i = k;
                    break;
                }

                if (sub.isEmpty()) {
                    i = k;
                    break;
                }
            }

            entries.append({
                LtxLogEntry::Error,
                currentTopFile(fileStack, projectDir),
                errLine,
                msg
            });

            continue;
        }

        // misc stuff
        if (line.startsWith(QLatin1String("LaTeX Warning:"))
            || line.startsWith(QLatin1String("LaTeX Font Warning:"))
            || (line.startsWith(QLatin1String("Package ")) && line.contains(QLatin1String(" Warning:")))
            || (line.startsWith(QLatin1String("Class ")) && line.contains(QLatin1String(" Warning:")))) {
            QString msg = line;
            QString raw = line;

            // indented continued lines
            while (i + 1 < lines.size()) {
                const QString &next = lines.at(i + 1);
                if (next.startsWith(QLatin1Char('(')) || next.startsWith(QLatin1String("               "))) {
                    msg += QLatin1Char(' ') + next.trimmed();
                    raw += QLatin1Char('\n') + next;
                    ++i;
                } else {
                    break;
                }
            }

            const int warnLine = parseTrailingIntAfter(msg, QStringLiteral("on input line "));
            entries.append({
                LtxLogEntry::Warning,
                currentTopFile(fileStack, projectDir),
                warnLine,
                msg
            });

            continue;
        }

        // layout stuff
        if (line.startsWith(QLatin1String("Overfull \\hbox"))
            || line.startsWith(QLatin1String("Underfull \\hbox"))
            || line.startsWith(QLatin1String("Overfull \\vbox"))
            || line.startsWith(QLatin1String("Underfull \\vbox"))) {
            int boxLine = parseTrailingIntAfter(line, QStringLiteral("at lines "));
            if (boxLine == 0) {
                boxLine = parseTrailingIntAfter(line, QStringLiteral("at line "));
            }

            entries.append({
                LtxLogEntry::BadBox,
                currentTopFile(fileStack, projectDir),
                boxLine,
                line
            });

            continue;
        }

        updateFileStack(line, fileStack);
    }

    return entries;
}

/*!
    Scans \a rawBytes for missing-file errors and returns a deduplicated list
    of missing file names suitable for passing to
    LtxPackageManager::resolveAndInstall().

    The following error forms are recognized:
    \list
    \li \c{! LaTeX Error: File `<name>' not found.}
    \li \c{! I can't find file `<name>'.}
    \li \c{Package biblatex Error: Style '<style>' not found.}, which is mapped
        to \c{<style>.bbx}.
    \li \c{! Font ...=<fontname> ...: Metric (TFM) file not found.}, which is
        mapped to \c{<fontname>.tfm}.
    \endlist
*/
QStringList LtxLogParser::extractMissingFiles(const QByteArray &rawBytes)
{
    QStringList missing;
    const QStringList lines = unwrapLogLines(rawBytes);

    static const QString errPrefix = QStringLiteral("! LaTeX Error: File `");
    static const QString errSuffix = QStringLiteral("' not found.");
    static const QString altPrefix = QStringLiteral("! I can't find file `");
    static const QString altSuffix = QStringLiteral("'.");
    static const QString blxStyleMarker = QStringLiteral("Package biblatex Error: Style '");
    static const QString blxStyleSuffix = QStringLiteral("' not found.");
    static const QString tfmPrefix = QStringLiteral("! Font ");
    static const QString tfmSuffix = QStringLiteral(": Metric (TFM) file not found.");

    auto appendUnique = [&missing](const QString &name) {
        const QString trimmed = name.trimmed();
        if (!trimmed.isEmpty() && !missing.contains(trimmed)) {
            missing.append(trimmed);
        }
    };

    for (const QString &line : lines) {
        if (line.startsWith(errPrefix)) {
            const int endIdx = line.indexOf(errSuffix, errPrefix.size());
            if (endIdx > errPrefix.size()) {
                appendUnique(line.mid(errPrefix.size(), endIdx - errPrefix.size()));
            }
        } else if (line.startsWith(altPrefix)) {
            const int endIdx = line.indexOf(altSuffix, altPrefix.size());
            if (endIdx > altPrefix.size()) {
                appendUnique(line.mid(altPrefix.size(), endIdx - altPrefix.size()));
            }
        } else if (line.contains(blxStyleMarker)) {
            const int startIdx = line.indexOf(blxStyleMarker) + blxStyleMarker.size();
            const int endIdx = line.indexOf(blxStyleSuffix, startIdx);
            if (endIdx > startIdx) {
                const QString style = line.mid(startIdx, endIdx - startIdx).trimmed();
                if (!style.isEmpty()) {
                    appendUnique(style + QStringLiteral(".bbx"));
                }
            }
        } else if (line.startsWith(tfmPrefix) && line.endsWith(tfmSuffix)) {
            const int eqIdx = line.indexOf(QLatin1Char('='));
            if (eqIdx > tfmPrefix.size()) {
                int endFont = line.indexOf(QLatin1Char(' '), eqIdx + 1);
                if (endFont < 0) {
                    endFont = line.indexOf(QLatin1String(" not loadable"), eqIdx + 1);
                }
                if (endFont > eqIdx + 1) {
                    appendUnique(line.mid(eqIdx + 1, endFont - (eqIdx + 1)) + QStringLiteral(".tfm"));
                }
            }
        }
    }

    return missing;
}

LTX_END_NAMESPACE
