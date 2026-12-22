#include <QFontDatabase>

#include <Qsci/qsciscintilla.h>

#include <editor/lexers/LtxLatexLexer>
#include <editor/LtxCwlApis>
#include <editor/LtxCwlDatabase>

LTX_NAMESPACE

namespace
{

enum LexMode
{
    ModeText = 0,
    ModeInlineMathDollar = 1,
    ModeInlineMathParen = 2,
    ModeDisplayMathDollar = 3,
    ModeDisplayMathBracket = 4,
    ModeMathEnv = 5,
    ModeVerbatimEnv = 6
};

enum VerbatimId
{
    VerbNone = 0,
    VerbVerbatim = 1,
    VerbVerbatimStar = 2,
    VerbLstlisting = 3,
    VerbMinted = 4,
    VerbComment = 5,
    VerbFilecontents = 6,
    VerbFilecontentsStar = 7,
    VerbOther = 8
};

struct LineState
{
    //! bits 0~2
    int mode = ModeText;
    //! bits 3~6
    int verbId = VerbNone;
    //! bits 7
    bool atIsLetter = false;
    //! bits 8
    bool expl3Mode = false;
    //! bits 9~16 (or 0~255, I guess)
    int envDepth = 0;
    //! bits 17~19 (or 0~7, maybe)
    int sectionRank = 0;
};

int packState(const LineState &s)
{
    const int clampedDepth = qBound(0, s.envDepth, 255);
    const int clampedRank = qBound(0, s.sectionRank, 7);
    return (s.mode & 0x7)
        | ((s.verbId & 0xF) << 3)
        | ((s.atIsLetter ? 1 : 0) << 7)
        | ((s.expl3Mode ? 1 : 0) << 8)
        | (clampedDepth << 9)
        | (clampedRank << 17);
}

LineState unpackState(int raw)
{
    LineState s;
    s.mode = raw & 0x7;
    s.verbId = (raw >> 3) & 0xF;
    s.atIsLetter = ((raw >> 7) & 0x1) != 0;
    s.expl3Mode = ((raw >> 8) & 0x1) != 0;
    s.envDepth = (raw >> 9) & 0xFF;
    s.sectionRank = (raw >> 17) & 0x7;
    return s;
}

bool isMathMode(int mode)
{
    return mode >= ModeInlineMathDollar && mode <= ModeMathEnv;
}

bool isAsciiLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isCommandLetter(char c, const LineState &state)
{
    if (isAsciiLetter(c)) {
        return true;
    }

    if (state.atIsLetter && c == '@') {
        return true;
    }

    if (state.expl3Mode && (c == '_' || c == ':')) {
        return true;
    }

    return false;
}

bool isAsciiDigit(char c)
{
    return (c >= '0' && c <= '9');
}

int verbatimIdFromName(const QByteArray &name)
{
    if (name == "verbatim")          return VerbVerbatim;
    if (name == "verbatim*")         return VerbVerbatimStar;
    if (name == "lstlisting")        return VerbLstlisting;
    if (name == "minted")            return VerbMinted;
    if (name == "comment")           return VerbComment;
    if (name == "filecontents")      return VerbFilecontents;
    if (name == "filecontents*")     return VerbFilecontentsStar;
    return VerbOther;
}

int sectionRankFromCommand(const QByteArray &cmd)
{
    if (cmd == "\\part" || cmd == "\\part*")                       return 1;
    if (cmd == "\\chapter" || cmd == "\\chapter*")                 return 2;
    if (cmd == "\\section" || cmd == "\\section*")                 return 3;
    if (cmd == "\\subsection" || cmd == "\\subsection*")           return 4;
    if (cmd == "\\subsubsection" || cmd == "\\subsubsection*")     return 5;
    if (cmd == "\\paragraph" || cmd == "\\paragraph*")             return 6;
    if (cmd == "\\subparagraph" || cmd == "\\subparagraph*")       return 7;
    return 0;
}

bool isDimensionUnit(const QByteArray &unit)
{
    return unit == "pt" || unit == "pc" || unit == "in" || unit == "bp"
        || unit == "cm" || unit == "mm" || unit == "dd" || unit == "cc"
        || unit == "sp" || unit == "ex" || unit == "em" || unit == "mu";
}

bool isReferenceCommand(const QByteArray &cmd)
{
    if (cmd == "\\usetikzlibrary"
        || cmd == "\\usepgfplotslibrary"
        || cmd == "\\RequirePackage"
        || cmd == "\\PassOptionsToPackage") {
        return true;
    }
    const LtxCwlDatabase::RoleFlags roles = LtxCwlDatabase::instance().commandRoles(cmd);
    return (roles & (LtxCwlDatabase::RoleRef
        | LtxCwlDatabase::RoleLabel
        | LtxCwlDatabase::RoleCite
        | LtxCwlDatabase::RolePackage
        | LtxCwlDatabase::RoleInclude
        | LtxCwlDatabase::RoleGraphics
        | LtxCwlDatabase::RoleBib)) != 0;
}

}

/*!
    \class LtxLatexLexer
    \inmodule TeXnical
    \brief The LtxLatexLexer class implements a stateful syntax highlighter and
    folder for LaTeX source, class, and style files.

    LtxLatexLexer subclasses QsciLexerCustom and tracks math modes
    (\c $...$, \c $$...$$, \c \(...\), \c \[...\], and math environments from
    \l LtxCwlDatabase), verbatim environments (\c verbatim, \c lstlisting,
    \c minted, \c comment, \c filecontents, and \c \\verb), \c \\makeatletter
    and \c \\ExplSyntaxOn state, environment nesting, and sectioning fold
    levels across lines. Math-only commands used outside math mode are flagged
    with the \c MathError style.

    On construction, the lexer attaches an \l LtxCwlApis completion provider.

    \sa LtxCwlDatabase, LtxCwlApis, LtxBibLexer
*/

/*!
    Constructs a LaTeX lexer with the given \a parent, attaches an
    \l LtxCwlApis completion provider, and selects the system fixed-pitch font
    as the default.
*/
LtxLatexLexer::LtxLatexLexer(QObject *parent)
    : QsciLexerCustom(parent)
{
    setAPIs(new LtxCwlApis(this));
    setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
}

/*!
    \reimp
*/
const char *LtxLatexLexer::language() const
{
    return "LaTeX";
}

/*!
    \reimp
*/
QString LtxLatexLexer::description(int style) const
{
    switch (style) {
    case Default:       return tr("Default");
    case Comment:       return tr("Comment");
    case Command:       return tr("Command");
    case Sectioning:    return tr("Sectioning");
    case Environment:   return tr("Environment");
    case MathDelimiter: return tr("Math Delimiter");
    case MathContent:   return tr("Math Content");
    case MathError:     return tr("Math Command Outside Math");
    case Delimiter:     return tr("Brace / Bracket");
    case EscapedChar:   return tr("Escaped Character");
    case Verbatim:      return tr("Verbatim / Code");
    case Reference:     return tr("Reference / Citation / Package");
    case Parameter:     return tr("Macro Parameter");
    case Dimension:     return tr("Dimension");
    case Ligature:      return tr("Ligature / Tie");
    default:            return QString();
    }
}

/*!
    \reimp
*/
QColor LtxLatexLexer::defaultColor(int style) const
{
    switch (style) {
    case Default:       return m_scheme.styleDefault;
    case Comment:       return m_scheme.styleComment;
    case Command:       return m_scheme.styleCommand;
    case Sectioning:    return m_scheme.styleSectioning;
    case Environment:   return m_scheme.styleEnvironment;
    case MathDelimiter: return m_scheme.styleMathDelimiter;
    case MathContent:   return m_scheme.styleMathContent;
    case MathError:     return m_scheme.styleMathError;
    case Delimiter:     return m_scheme.styleDelimiter;
    case EscapedChar:   return m_scheme.styleEscapedChar;
    case Verbatim:      return m_scheme.styleVerbatim;
    case Reference:     return m_scheme.styleReference;
    case Parameter:     return m_scheme.styleParameter;
    case Dimension:     return m_scheme.styleDimension;
    case Ligature:      return m_scheme.styleLigature;
    default:            return m_scheme.styleDefault;
    }
}

/*!
    \reimp
*/
QColor LtxLatexLexer::defaultPaper(int style) const
{
    if (style == Verbatim) {
        return m_scheme.styleVerbatimPaper;
    }

    return m_scheme.paper;
}

/*!
    \reimp
*/
QFont LtxLatexLexer::defaultFont(int style) const
{
    QFont f = QsciLexerCustom::defaultFont(style);

    if (style == Comment) {
        f.setItalic(true);
    } else if (style == Sectioning || style == Environment || style == MathDelimiter) {
        f.setBold(true);
    }

    return f;
}

/*!
    When \a enabled is \c true, treats \c @ as a command-name letter from the
    start of the document (as in \c .sty and \c .cls files), and restores it on
    \c \\makeatother.
*/
void LtxLatexLexer::setStyleFileMode(bool enabled)
{
    m_styleFileMode = enabled;
}

/*!
    \reimp
    Tokenizes and styles the document range from the start of the line
    containing \a start through \a end.

    Line state and Scintilla fold levels are updated for each processed line.
    Blank lines reset an unclosed inline \c $...$ math state to text mode.
*/
void LtxLatexLexer::styleText(int start, int end)
{
    QsciScintilla *ed = editor();
    if (!ed || end <= start) {
        return;
    }

    const int startLine = ed->SendScintilla(QsciScintillaBase::SCI_LINEFROMPOSITION, start);
    const int lineStartPos = ed->SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, startLine);
    const int len = end - lineStartPos;
    if (len <= 0) {
        return;
    }

    QByteArray text(len + 1, '\0');
    ed->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, lineStartPos, end);
    ed->SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, text.data());
    text.truncate(len);

    LineState state;
    if (startLine > 0) {
        const int prevRaw = ed->SendScintilla(QsciScintillaBase::SCI_GETLINESTATE, startLine - 1);
        state = unpackState(prevRaw);
    } else if (m_styleFileMode) {
        state.atIsLetter = true;
    }

    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    startStyling(lineStartPos);

    int pos = 0;
    int curLine = startLine;
    int lineHeaderSectionRank = 0;
    int lineStartEnvDepth = state.envDepth;
    int lineStartSectionRank = state.sectionRank;
    bool lineHasContent = false;
    bool highlightNextBraceAsRef = false;
    bool highlightNextBraceAsEnv = false;

    auto finishLine = [&](int eolLen) {
        if (eolLen > 0) {
            setStyling(eolLen, isMathMode(state.mode) ? MathContent : Default);
        }

        // \\n resets unclosed inline $...$
        if (!lineHasContent && state.mode == ModeInlineMathDollar) {
            state.mode = ModeText;
        }

        const int headerRank = lineHasContent ? lineHeaderSectionRank : 0;
        const int curFold = (headerRank > 0)
            ? (lineStartEnvDepth + headerRank - 1)
            : (lineStartEnvDepth + lineStartSectionRank);
        const int nextFold = state.envDepth + state.sectionRank;

        int foldLevel = QsciScintillaBase::SC_FOLDLEVELBASE + curFold;
        if (nextFold > curFold) {
            foldLevel |= QsciScintillaBase::SC_FOLDLEVELHEADERFLAG;
        }

        ed->SendScintilla(QsciScintillaBase::SCI_SETLINESTATE, curLine, packState(state));
        ed->SendScintilla(QsciScintillaBase::SCI_SETFOLDLEVEL, curLine, foldLevel);

        ++curLine;
        lineHeaderSectionRank = 0;
        lineStartEnvDepth = state.envDepth;
        lineStartSectionRank = state.sectionRank;
        lineHasContent = false;
        highlightNextBraceAsRef = false;
        highlightNextBraceAsEnv = false;
    };

    while (pos < len) {
        const char ch = text.at(pos);

        // eol
        if (ch == '\r' || ch == '\n') {
            int eolLen = 1;
            if (ch == '\r' && pos + 1 < len && text.at(pos + 1) == '\n') {
                eolLen = 2;
            }
            pos += eolLen;
            finishLine(eolLen);
            continue;
        }

        if (ch != ' ' && ch != '\t') {
            lineHasContent = true;
        }

        // in verb we only scan for \end{<matching_env>}
        if (state.mode == ModeVerbatimEnv) {
            if (ch == '\\' && pos + 5 < len && text.mid(pos, 5) == "\\end{") {
                const int closeBrace = text.indexOf('}', pos + 5);
                const int eolPos = text.indexOf('\n', pos + 5);
                if (closeBrace > pos + 5 && (eolPos < 0 || closeBrace < eolPos)) {
                    const QByteArray envName = text.mid(pos + 5, closeBrace - (pos + 5)).trimmed();
                    if (verbatimIdFromName(envName) == state.verbId) {
                        setStyling(4, Environment); // \end
                        setStyling(1, Delimiter);   // {
                        setStyling(closeBrace - (pos + 5), Environment);
                        setStyling(1, Delimiter);   // }
                        pos = closeBrace + 1;
                        state.mode = ModeText;
                        state.verbId = VerbNone;
                        state.envDepth = qMax(0, state.envDepth - 1);
                        continue;
                    }
                }
            }

            int runEnd = pos + 1;
            while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n' && text.at(runEnd) != '\\') {
                ++runEnd;
            }

            setStyling(runEnd - pos, Verbatim);
            pos = runEnd;
            continue;
        }

        // % comments \\n
        if (ch == '%') {
            int runEnd = pos + 1;
            while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n') {
                ++runEnd;
            }

            setStyling(runEnd - pos, Comment);
            pos = runEnd;
            continue;
        }

        // $$math$$ and $math$
        if (ch == '$') {
            if (pos + 1 < len && text.at(pos + 1) == '$') {
                setStyling(2, MathDelimiter);
                pos += 2;
                state.mode = (state.mode == ModeDisplayMathDollar) ? ModeText : ModeDisplayMathDollar;
            } else {
                setStyling(1, MathDelimiter);
                ++pos;
                if (state.mode == ModeInlineMathDollar) {
                    state.mode = ModeText;
                } else if (state.mode == ModeText) {
                    state.mode = ModeInlineMathDollar;
                }
            }

            continue;
        }

        // different \\sequences
        if (ch == '\\') {
            if (pos + 1 >= len || text.at(pos + 1) == '\r' || text.at(pos + 1) == '\n') {
                setStyling(1, Command);
                ++pos;
                continue;
            }

            const char next = text.at(pos + 1);

            // \(, \), \[, \] math delims
            if (next == '(' && state.mode == ModeText) {
                setStyling(2, MathDelimiter);
                pos += 2;
                state.mode = ModeInlineMathParen;
                continue;
            }

            if (next == ')' && state.mode == ModeInlineMathParen) {
                setStyling(2, MathDelimiter);
                pos += 2;
                state.mode = ModeText;
                continue;
            }

            if (next == '[' && state.mode == ModeText) {
                setStyling(2, MathDelimiter);
                pos += 2;
                state.mode = ModeDisplayMathBracket;
                continue;
            }

            if (next == ']' && state.mode == ModeDisplayMathBracket) {
                setStyling(2, MathDelimiter);
                pos += 2;
                state.mode = ModeText;
                continue;
            }

            // escapes like \%, \$, \\, \{, \}
            if (!isCommandLetter(next, state)) {
                setStyling(2, EscapedChar);
                pos += 2;
                continue;
            }

            // command name
            int cmdEnd = pos + 1;
            while (cmdEnd < len && isCommandLetter(text.at(cmdEnd), state)) {
                ++cmdEnd;
            }

            if (!state.expl3Mode && cmdEnd < len && text.at(cmdEnd) == '*') {
                ++cmdEnd;
            }

            const QByteArray cmd = text.mid(pos, cmdEnd - pos);

            // \verb or \verb*
            if (cmd == "\\verb" || cmd == "\\verb*") {
                setStyling(cmdEnd - pos, Command);
                pos = cmdEnd;
                if (pos < len && text.at(pos) != '\r' && text.at(pos) != '\n') {
                    const char delim = text.at(pos);
                    int vEnd = pos + 1;
                    while (vEnd < len && text.at(vEnd) != delim && text.at(vEnd) != '\r' && text.at(vEnd) != '\n') {
                        ++vEnd;
                    }

                    if (vEnd < len && text.at(vEnd) == delim) {
                        ++vEnd;
                    }

                    setStyling(vEnd - pos, Verbatim);
                    pos = vEnd;
                }

                continue;
            }

            if (cmd == "\\makeatletter") {
                state.atIsLetter = true;
            } else if (cmd == "\\makeatother") {
                state.atIsLetter = m_styleFileMode;
            } else if (cmd == "\\ExplSyntaxOn") {
                state.expl3Mode = true;
            } else if (cmd == "\\ExplSyntaxOff") {
                state.expl3Mode = false;
            }

            // cmd style
            int cmdStyle = Command;
            const int secRank = sectionRankFromCommand(cmd);
            if (secRank > 0) {
                cmdStyle = Sectioning;
                state.sectionRank = secRank;
                if (lineHeaderSectionRank == 0 || secRank < lineHeaderSectionRank) {
                    lineHeaderSectionRank = secRank;
                }
            } else if (cmd == "\\begin" || cmd == "\\end") {
                cmdStyle = Environment;
                highlightNextBraceAsEnv = true;
            } else if (isReferenceCommand(cmd)) {
                cmdStyle = Reference;
                highlightNextBraceAsRef = true;
            } else if (!isMathMode(state.mode) && !state.expl3Mode) {
                const LtxCwlDatabase::ScopeFlags scope = db.commandScope(cmd);
                if (scope == LtxCwlDatabase::ScopeMath) {
                    cmdStyle = MathError;
                }
            }

            setStyling(cmdEnd - pos, cmdStyle);
            pos = cmdEnd;

            // \begin{env} / \end{env}
            if (highlightNextBraceAsEnv && pos < len && text.at(pos) == '{') {
                const int closeBrace = text.indexOf('}', pos + 1);
                const int eolPos = text.indexOf('\n', pos + 1);
                if (closeBrace > pos && (eolPos < 0 || closeBrace < eolPos)) {
                    const QByteArray envName = text.mid(pos + 1, closeBrace - (pos + 1)).trimmed();
                    setStyling(1, Delimiter);
                    setStyling(closeBrace - (pos + 1), Environment);
                    setStyling(1, Delimiter);
                    pos = closeBrace + 1;
                    highlightNextBraceAsEnv = false;

                    if (cmd == "\\begin") {
                        ++state.envDepth;
                        if (db.isVerbatimEnvironment(envName)) {
                            state.mode = ModeVerbatimEnv;
                            state.verbId = verbatimIdFromName(envName);
                        } else if (db.isMathEnvironment(envName)) {
                            state.mode = ModeMathEnv;
                        }
                    } else { // \end
                        state.envDepth = qMax(0, state.envDepth - 1);
                        if (state.envDepth == 0) {
                            state.sectionRank = 0;
                        }

                        if (state.mode == ModeMathEnv && db.isMathEnvironment(envName)) {
                            state.mode = ModeText;
                        }
                    }
                }
            }

            continue;
        }

        // {} and []
        if (ch == '{' || ch == '}' || ch == '[' || ch == ']') {
            setStyling(1, Delimiter);
            ++pos;

            if (ch == '{' && highlightNextBraceAsRef) {
                const int closeBrace = text.indexOf('}', pos);
                const int eolPos = text.indexOf('\n', pos);
                if (closeBrace >= pos && (eolPos < 0 || closeBrace < eolPos)) {
                    setStyling(closeBrace - pos, Reference);
                    setStyling(1, Delimiter);
                    pos = closeBrace + 1;
                }

                highlightNextBraceAsRef = false;
            } else if (ch != '[' && ch != ']') {
                highlightNextBraceAsRef = false;
                highlightNextBraceAsEnv = false;
            }

            continue;
        }

        // macro cmd params #1~#9
        if (ch == '#' && pos + 1 < len && text.at(pos + 1) >= '1' && text.at(pos + 1) <= '9') {
            setStyling(2, Parameter);
            pos += 2;
            continue;
        }

        // dim like 12pt, 0.5cm
        if (isAsciiDigit(ch)) {
            int numEnd = pos + 1;
            bool hasDot = false;
            while (numEnd < len) {
                const char c = text.at(numEnd);
                if (isAsciiDigit(c)) {
                    ++numEnd;
                } else if (c == '.' && !hasDot) {
                    hasDot = true;
                    ++numEnd;
                } else {
                    break;
                }
            }

            if (numEnd + 2 <= len && isDimensionUnit(text.mid(numEnd, 2))) {
                setStyling((numEnd + 2) - pos, Dimension);
                pos = numEnd + 2;
                continue;
            }
        }

        // tie ~ (expl3Mode) and dashes -- / ---
        if (ch == '~' && !isMathMode(state.mode) && !state.expl3Mode) {
            setStyling(1, Ligature);
            ++pos;
            continue;
        }

        if (ch == '-' && !isMathMode(state.mode) && pos + 1 < len && text.at(pos + 1) == '-') {
            const int dashLen = (pos + 2 < len && text.at(pos + 2) == '-') ? 3 : 2;
            setStyling(dashLen, Ligature);
            pos += dashLen;
            continue;
        }

        // runs
        const int baseStyle = isMathMode(state.mode) ? MathContent : Default;
        int runEnd = pos + 1;
        while (runEnd < len) {
            const char c = text.at(runEnd);
            if (c == '\r' || c == '\n' || c == '%' || c == '$' || c == '\\'
                || c == '{' || c == '}' || c == '[' || c == ']' || c == '#'
                || c == '~' || c == '-' || isAsciiDigit(c)) {
                break;
            }

            ++runEnd;
        }

        setStyling(runEnd - pos, baseStyle);
        pos = runEnd;
    }

    if (len > 0 && text.at(len - 1) != '\r' && text.at(len - 1) != '\n') {
        finishLine(0);
    }
}

/*!
    \reimp
    Tokenizes and styles the document range from the start of the line
    containing \a start through \a end.

    Line state and Scintilla fold levels are updated for each processed line.
    Blank lines reset an unclosed inline \c $...$ math state to text mode.
*/
void LtxLatexLexer::applyColorScheme(const LtxColorScheme &scheme)
{
    m_scheme = scheme;
    setDefaultColor(m_scheme.styleDefault);
    setDefaultPaper(m_scheme.paper);
    for (int s = Default; s <= Ligature; ++s) {
        setColor(defaultColor(s), s);
        setPaper(defaultPaper(s), s);
    }
}

/*!
    \reimp
*/
const char *LtxLatexLexer::wordCharacters() const
{
    return "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789\\@_:*";
}

/*!
    \reimp
*/
QStringList LtxLatexLexer::autoCompletionWordSeparators() const
{
    return {
        QStringLiteral("{"), QStringLiteral("}"),
        QStringLiteral("["), QStringLiteral("]"),
        QStringLiteral(" "), QStringLiteral("\t"),
        QStringLiteral("\n"), QStringLiteral("\r"),
        QStringLiteral(","), QStringLiteral("."),
        QStringLiteral("("), QStringLiteral(")")
    };
}

LTX_END_NAMESPACE
