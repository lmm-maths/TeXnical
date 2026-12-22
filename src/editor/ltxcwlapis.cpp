#include <algorithm>

#include <QSet>
#include <QTimer>
#include <Qsci/qsciscintilla.h>
#include <Qsci/qsciscintillabase.h>

#include <editor/lexers/LtxLatexLexer>
#include <editor/LtxCwlApis>
#include <editor/LtxCwlDatabase>
#include <indexer/LtxProjectIndexer>

namespace
{

bool isReferenceCommand(const QString &cmd)
{
    static const QSet<QString> refs = {
        QStringLiteral("ref"), QStringLiteral("eqref"), QStringLiteral("pageref"),
        QStringLiteral("autoref"), QStringLiteral("nameref"), QStringLiteral("vref"),
        QStringLiteral("Vref"), QStringLiteral("cref"), QStringLiteral("Cref"),
        QStringLiteral("cpageref"), QStringLiteral("Cpageref"), QStringLiteral("fref"),
        QStringLiteral("Fref"), QStringLiteral("tref"), QStringLiteral("labelcref")
    };

    return refs.contains(cmd);
}

bool isCitationCommand(const QString &cmd)
{
    static const QSet<QString> cites = {
        QStringLiteral("cite"), QStringLiteral("citep"), QStringLiteral("citet"),
        QStringLiteral("citealt"), QStringLiteral("citealp"), QStringLiteral("citeauthor"),
        QStringLiteral("citeyear"), QStringLiteral("autocite"), QStringLiteral("Autocite"),
        QStringLiteral("textcite"), QStringLiteral("Textcite"), QStringLiteral("parencite"),
        QStringLiteral("Parencite"), QStringLiteral("footcite"), QStringLiteral("fullcite"),
        QStringLiteral("nocite"), QStringLiteral("supercite"), QStringLiteral("smartcite"),
        QStringLiteral("cites"), QStringLiteral("parencites"), QStringLiteral("textcites")
    };

    return cites.contains(cmd);
}

//! inspects text before the cursor on the current line
//! if inside \cmd[...]{..., keyPrefix}, returns the command name (without '\') and keyPrefix
bool detectBraceArgumentContext(const QString &lineBeforeCursor, QString &outCmd, QString &outKeyPrefix)
{
    int i = lineBeforeCursor.size() - 1;
    int braceDepth = 0;
    int lastCommaOrOpen = -1;

    while (i >= 0) {
        QChar ch = lineBeforeCursor.at(i);
        if (ch == QLatin1Char('}')) {
            ++braceDepth;
        } else if (ch == QLatin1Char('{')) {
            if (braceDepth == 0) {
                if (lastCommaOrOpen < 0)
                    lastCommaOrOpen = i;
                break;
            }
            --braceDepth;
        } else if (ch == QLatin1Char(',') && braceDepth == 0 && lastCommaOrOpen < 0) {
            lastCommaOrOpen = i;
        }

        --i;
    }

    if (i < 0 || lineBeforeCursor.at(i) != QLatin1Char('{'))
        return false;

    outKeyPrefix = lineBeforeCursor.mid(lastCommaOrOpen + 1).trimmed();

    // walk backward past optional [...] arguments before '{'
    int p = i - 1;
    while (p >= 0 && lineBeforeCursor.at(p).isSpace())
        --p;

    while (p >= 0 && lineBeforeCursor.at(p) == QLatin1Char(']')) {
        int bracketDepth = 1;
        --p;
        while (p >= 0 && bracketDepth > 0) {
            if (lineBeforeCursor.at(p) == QLatin1Char(']'))
                ++bracketDepth;
            else if (lineBeforeCursor.at(p) == QLatin1Char('['))
                --bracketDepth;
            --p;
        }

        while (p >= 0 && lineBeforeCursor.at(p).isSpace())
            --p;
    }

    // optional '*'
    if (p >= 0 && lineBeforeCursor.at(p) == QLatin1Char('*'))
        --p;

    const int nameEnd = p + 1;
    while (p >= 0 && lineBeforeCursor.at(p).isLetter())
        --p;
    if (p < 0 || lineBeforeCursor.at(p) != QLatin1Char('\\'))
        return false;

    outCmd = lineBeforeCursor.mid(p + 1, nameEnd - (p + 1));
    return !outCmd.isEmpty();
}

bool isPreambleCommand(const QString &cmd)
{
    static const QSet<QString> kPreambleCmds = {
        QStringLiteral("\\documentclass"), QStringLiteral("\\usepackage"),
        QStringLiteral("\\RequirePackage"), QStringLiteral("\\newcommand"),
        QStringLiteral("\\renewcommand"), QStringLiteral("\\providecommand"),
        QStringLiteral("\\newenvironment"), QStringLiteral("\\newtheorem"),
        QStringLiteral("\\DeclareMathOperator"), QStringLiteral("\\usetikzlibrary"),
        QStringLiteral("\\geometry"), QStringLiteral("\\hypersetup"),
        QStringLiteral("\\title"), QStringLiteral("\\author"),
        QStringLiteral("\\date"), QStringLiteral("\\bibliographystyle")
    };

    return kPreambleCmds.contains(cmd);
}

QString findUnclosedBeginEnv(QsciScintilla *ed, int pos)
{
    const int scanStart = qMax(0, pos - 8192);
    const int len = pos - scanStart;
    if (len <= 0) {
        return QString();
    }

    QByteArray buf(len + 1, '\0');
    ed->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, scanStart, pos);
    ed->SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, buf.data());
    buf.truncate(len);

    QStringList stack;
    int idx = 0;
    while (idx < len) {
        const int b = buf.indexOf("\\begin{", idx);
        const int e = buf.indexOf("\\end{", idx);
        if (b < 0 && e < 0) {
            break;
        }

        const bool isBegin = (b >= 0 && (e < 0 || b < e));
        const int tagPos = isBegin ? (b + 7) : (e + 5);
        const int close = buf.indexOf('}', tagPos);
        if (close < 0) {
            break;
        }

        const QString env = QString::fromUtf8(buf.mid(tagPos, close - tagPos).trimmed());
        if (isBegin) {
            stack.append(env);
        } else {
            for (int i = stack.size() - 1; i >= 0; --i) {
                if (stack.at(i) == env) {
                    stack.resize(i);
                    break;
                }
            }
        }

        idx = close + 1;
    }
    return stack.isEmpty() ? QString() : stack.last();
}

bool isInPreamble(QsciScintilla *ed, int pos)
{
    const int scanLen = qMin(pos, 16384);
    if (scanLen <= 0) {
        return true;
    }

    QByteArray buf(scanLen + 1, '\0');
    ed->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, 0, scanLen);
    ed->SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, buf.data());
    buf.truncate(scanLen);
    return !buf.contains("\\begin{document}");
}

int countMandatoryBraceArgs(const QString &sig)
{
    int count = 0;
    int i = 0;
    while (i < sig.size()) {
        const QChar c = sig.at(i);
        if (c == QLatin1Char('[')) {
            int depth = 1;
            ++i;
            while (i < sig.size() && depth > 0) {
                if (sig.at(i) == QLatin1Char('[')) ++depth;
                else if (sig.at(i) == QLatin1Char(']')) --depth;
                ++i;
            }
        } else if (c == QLatin1Char('{')) {
            ++count;
            int depth = 1;
            ++i;
            while (i < sig.size() && depth > 0) {
                if (sig.at(i) == QLatin1Char('{')) ++depth;
                else if (sig.at(i) == QLatin1Char('}')) --depth;
                ++i;
            }
        } else {
            ++i;
        }
    }

    return count;
}

}

LTX_NAMESPACE

/*!
    \class LtxCwlApis
    \inmodule TeXnical
    \brief The LtxCwlApis class provides context-aware autocompletion and call
    tips for LaTeX files using \l LtxCwlDatabase and \l LtxProjectIndexer.

    Depending on the text preceding the caret, LtxCwlApis suggests cross-reference
    labels, bibliography citation keys, environment names after \c \\begin{ or
    \c \\end{ (prioritizing the innermost unclosed environment on \c \\end{),
    or LaTeX commands ranked by editing context (math mode, preamble, or body
    text).

    \sa LtxLatexLexer, LtxCwlDatabase, LtxProjectIndexer
*/

/*!
    Constructs a LaTeX CWL completion provider attached to \a lexer.
*/
LtxCwlApis::LtxCwlApis(LtxLatexLexer *lexer)
    : QsciAbstractAPIs(lexer)
{
}

/*!
    \reimp
    Populates \a list with up to 60 completion candidates matching \a context.

    Completion is suppressed inside verbatim regions. When a
    \l LtxProjectIndexer is attached and the caret sits inside a reference or
    citation command's brace argument, matching label or BibTeX keys are
    returned first.
*/
void LtxCwlApis::updateAutoCompletionList(const QStringList &context, QStringList &list)
{
    QsciScintilla *ed = lexer() ? lexer()->editor() : nullptr;
    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    constexpr int kMaxSuggestions = 60;

    // \ref and \cite completion from project indexer
    if (ed && m_projectIndexer) {
        int line = 0;
        int byteCol = 0;
        ed->getCursorPosition(&line, &byteCol);
        const QString lineText = ed->text(line);
        const QByteArray utf8 = lineText.toUtf8();
        const int charCol = QString::fromUtf8(utf8.left(qBound(0, byteCol, utf8.size()))).length();
        const QString beforeCursor = lineText.left(charCol);

        QString cmd;
        QString keyPrefix;
        if (detectBraceArgumentContext(beforeCursor, cmd, keyPrefix)) {
            if (isReferenceCommand(cmd)) {
                m_completionMode = CompletionMode::Label;
                QStringList prefixMatches;
                QStringList substrMatches;
                const QList<LtxLabelEntry> labels = m_projectIndexer->allLabels();
                for (const LtxLabelEntry &entry : labels) {
                    if (keyPrefix.isEmpty() || entry.key.startsWith(keyPrefix, Qt::CaseInsensitive)) {
                        prefixMatches.append(entry.key);
                    } else if (entry.key.contains(keyPrefix, Qt::CaseInsensitive)) {
                        substrMatches.append(entry.key);
                    }
                }

                prefixMatches.sort(Qt::CaseInsensitive);
                substrMatches.sort(Qt::CaseInsensitive);
                for (const QString &s : prefixMatches) {
                    if (list.size() >= kMaxSuggestions) break;
                    if (!list.contains(s)) list.append(s);
                }

                for (const QString &s : substrMatches) {
                    if (list.size() >= kMaxSuggestions) break;
                    if (!list.contains(s)) list.append(s);
                }

                return;
            }

            if (isCitationCommand(cmd)) {
                m_completionMode = CompletionMode::Citation;
                QStringList prefixMatches;
                QStringList substrMatches;
                const QList<LtxBibEntry> bibs = m_projectIndexer->allBibEntries();
                for (const LtxBibEntry &entry : bibs) {
                    if (keyPrefix.isEmpty() || entry.key.startsWith(keyPrefix, Qt::CaseInsensitive)) {
                        prefixMatches.append(entry.key);
                    } else if (entry.key.contains(keyPrefix, Qt::CaseInsensitive)
                               || entry.title.contains(keyPrefix, Qt::CaseInsensitive)
                               || entry.author.contains(keyPrefix, Qt::CaseInsensitive)) {
                        substrMatches.append(entry.key);
                    }
                }

                prefixMatches.sort(Qt::CaseInsensitive);
                substrMatches.sort(Qt::CaseInsensitive);
                for (const QString &s : prefixMatches) {
                    if (list.size() >= kMaxSuggestions) break;
                    if (!list.contains(s)) list.append(s);
                }

                for (const QString &s : substrMatches) {
                    if (list.size() >= kMaxSuggestions) break;
                    if (!list.contains(s)) list.append(s);
                }

                return;
            }
        }
    }

    if (context.isEmpty()) {
        return;
    }

    const QString &prefix = context.last();
    int pos = 0;
    bool inMath = false;
    bool inVerbatim = false;
    bool inPreamble = false;

    if (ed) {
        pos = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
        const int style = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, qMax(0, pos - 1)));
        inVerbatim = (style == LtxLatexLexer::Verbatim);
        inMath = (style == LtxLatexLexer::MathContent || style == LtxLatexLexer::MathDelimiter);
        if (!inMath) {
            const int line = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_LINEFROMPOSITION, pos));
            const int state = (line > 0)
                ? static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETLINESTATE, line - 1))
                : 0;
            const int mode = state & 0x7;
            inMath = (mode >= 1 && mode <= 5);
        }

        inPreamble = isInPreamble(ed, pos);
    }

    if (inVerbatim) {
        return;
    }

    // then env name completion after \begin{ or \end{
    if (context.size() >= 2) {
        const QString &prev = context.at(context.size() - 2);
        if (prev == QLatin1String("\\begin") || prev == QLatin1String("\\end")) {
            m_completionMode = CompletionMode::Environment;
            QString priorityEnv;
            if (prev == QLatin1String("\\end") && ed) {
                priorityEnv = findUnclosedBeginEnv(ed, pos);
                if (!priorityEnv.isEmpty() && (prefix.isEmpty() || priorityEnv.startsWith(prefix, Qt::CaseInsensitive))) {
                    list.append(priorityEnv);
                }
            }

            for (const QString &env : db.allEnvironments()) {
                if (env == priorityEnv) {
                    continue;
                }

                if (prefix.isEmpty() || env.startsWith(prefix, Qt::CaseInsensitive)) {
                    list.append(env);
                    if (list.size() >= kMaxSuggestions) {
                        break;
                    }
                }
            }
            return;
        }
    }

    // then LaTeX command completion (\...)
    const int bsIdx = prefix.lastIndexOf(QLatin1Char('\\'));
    if (bsIdx < 0) {
        return;
    }

    m_completionMode = CompletionMode::Command;
    const QString cmdPrefix = prefix.mid(bsIdx);
    QStringList highTier;
    QStringList midTier;
    QStringList lowTier;

    for (const QString &cmd : db.allCommands()) {
        if (!cmd.startsWith(cmdPrefix, Qt::CaseInsensitive)) {
            continue;
        }

        const LtxCwlDatabase::ScopeFlags scope = db.commandScope(cmd.toUtf8());
        const bool mathOnly = (scope == LtxCwlDatabase::ScopeMath);
        const bool textOnly = (scope == LtxCwlDatabase::ScopeText);
        const bool preambleOnly = isPreambleCommand(cmd);

        //! 0: high
        //! 1: mid
        //! 2: low
        int tier = 1;
        if (inMath) {
            if ((scope & LtxCwlDatabase::ScopeMath) != 0) {
                tier = 0;
            } else if (textOnly || preambleOnly) {
                tier = 2;
            }
        } else {
            if (inPreamble) {
                if (preambleOnly) {
                    tier = 0;
                } else if (mathOnly) {
                    tier = 2;
                }
            } else {
                if (mathOnly || preambleOnly) {
                    tier = 2;
                } else if (db.isCoreCommand(cmd)) {
                    tier = 0;
                }
            }
        }

        if (tier == 0) {
            highTier.append(cmd);
        } else if (tier == 1) {
            midTier.append(cmd);
        } else {
            lowTier.append(cmd);
        }
    }

    auto sortByLengthThenName = [](QStringList &bucket) {
        std::sort(bucket.begin(), bucket.end(), [](const QString &a, const QString &b) {
            if (a.size() != b.size()) {
                return a.size() < b.size();
            }

            return a.compare(b, Qt::CaseInsensitive) < 0;
        });
    };

    sortByLengthThenName(highTier);
    sortByLengthThenName(midTier);
    sortByLengthThenName(lowTier);

    for (const QString &s : std::as_const(highTier)) {
        if (list.size() >= kMaxSuggestions) break;
        list.append(s);
    }

    for (const QString &s : std::as_const(midTier)) {
        if (list.size() >= kMaxSuggestions) break;
        list.append(s);
    }

    for (const QString &s : std::as_const(lowTier)) {
        if (list.size() >= kMaxSuggestions) break;
        list.append(s);
    }
}

/*!
    \reimp
    Inserts empty mandatory brace argument pairs for the selected command
    \a selection based on its signature in \l LtxCwlDatabase, and places the
    caret inside the first pair.

    When \a selection is a single-argument reference or citation command,
    autocompletion is re-triggered immediately to offer project keys.
*/
void LtxCwlApis::autoCompletionSelected(const QString &selection)
{
    if (m_completionMode == CompletionMode::Label || m_completionMode == CompletionMode::Citation) {
        return;
    }

    QsciScintilla *ed = lexer() ? lexer()->editor() : nullptr;
    if (!ed || !selection.startsWith(QLatin1Char('\\'))) {
        return;
    }

    const QStringList sigs = LtxCwlDatabase::instance().commandSignatures(selection);
    if (sigs.isEmpty()) {
        return;
    }

    QString bestSig = sigs.first();
    for (const QString &s : sigs) {
        if (!s.contains(QLatin1Char('['))) {
            bestSig = s;
            break;
        }
    }

    const int argCount = countMandatoryBraceArgs(bestSig);
    if (argCount <= 0) {
        return;
    }

    const QString cmdName = selection.mid(1);
    const bool triggerKeyPopup = (argCount == 1)
        && (isReferenceCommand(cmdName) || isCitationCommand(cmdName));

    QTimer::singleShot(0, ed, [ed, argCount, triggerKeyPopup]() {
        const int pos = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
        if (pos < ed->length() && static_cast<char>(ed->SendScintilla(QsciScintillaBase::SCI_GETCHARAT, pos)) == '{') {
            ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
            if (triggerKeyPopup) {
                ed->autoCompleteFromAPIs();
            }

            return;
        }

        const QByteArray braces = QByteArray("{}").repeated(argCount);
        ed->beginUndoAction();
        ed->SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, braces.constData());
        ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
        ed->endUndoAction();
        if (triggerKeyPopup) {
            ed->autoCompleteFromAPIs();
        }
    });
}

/*!
    \reimp
    Returns command signatures from \l LtxCwlDatabase for the most recent
    backslash-prefixed token in \a context. The \a commas, \a style, and
    \a shifts parameters are unused.
*/
QStringList LtxCwlApis::callTips(const QStringList &context, int commas,
    QsciScintilla::CallTipsStyle style, QList<int> &shifts)
{
    Q_UNUSED(commas);
    Q_UNUSED(style);
    Q_UNUSED(shifts);

    if (context.isEmpty()) {
        return {};
    }

    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    for (int i = context.size() - 1; i >= 0; --i) {
        const QString &tok = context.at(i);
        if (tok.startsWith(QLatin1Char('\\'))) {
            return db.commandSignatures(tok);
        }
    }

    return {};
}

/*!
    Associates \a indexer with this completion provider to enable live
    \c \\ref and \c \\cite key completion.
*/
void LtxCwlApis::setProjectIndexer(LtxProjectIndexer *indexer)
{
    m_projectIndexer = indexer;
}

LTX_END_NAMESPACE
