#include <QFontDatabase>

#include <Qsci/qsciscintilla.h>

#include <editor/lexers/LtxBibLexer>
#include <editor/LtxBibApis>

LTX_NAMESPACE

namespace
{

enum BibMode
{
    BibOutside = 0,
    BibExpectOpen = 1,
    BibExpectKey = 2,
    BibExpectField = 3,
    BibInValue = 4,
    BibInCommentEntry = 5
};

struct BibLineState
{
    int mode = BibOutside;    // bits 0..2
    int braceDepth = 0;       // bits 3..14 (0..4095)
    bool inQuote = false;     // bit 15
    bool parenEntry = false;  // bit 16 (@type(...) instead of @type{...})
};

int packBibState(const BibLineState &s)
{
    const int d = qBound(0, s.braceDepth, 4095);
    return (s.mode & 0x7)
           | (d << 3)
           | ((s.inQuote ? 1 : 0) << 15)
           | ((s.parenEntry ? 1 : 0) << 16);
}

BibLineState unpackBibState(int raw)
{
    BibLineState s;
    s.mode = raw & 0x7;
    s.braceDepth = (raw >> 3) & 0xFFF;
    s.inQuote = ((raw >> 15) & 0x1) != 0;
    s.parenEntry = ((raw >> 16) & 0x1) != 0;
    return s;
}

bool isIdentChar(char c)
{
    return (c >= 'a' && c <= 'z')
    || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9')
        || c == '_' || c == '-' || c == ':' || c == '.' || c == '/' || c == '+';
}

bool isAsciiLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isAsciiDigit(char c)
{
    return (c >= '0' && c <= '9');
}

}

/*!
    \class LtxBibLexer
    \inmodule TeXnical
    \brief The LtxBibLexer class implements a syntax highlighter and folder for
    BibTeX (\c .bib) bibliography files.

    LtxBibLexer subclasses QsciLexerCustom and performs single-pass, line-state
    driven tokenization covering entry types (\c @article, \c @comment, and
    others), citation keys, field names, quoted and nested-brace values,
    embedded LaTeX commands, numeric literals, string macros, and comments.
    Entry blocks delimited by braces or parentheses are exposed as collapsible
    fold regions.

    On construction, the lexer attaches an \l LtxBibApis instance for
    autocompletion.

    \sa LtxLatexLexer, LtxBibApis
*/

/*!
    Constructs a BibTeX lexer with the given \a parent, attaches an
    \l LtxBibApis completion provider, and selects the system fixed-pitch font
    as the default.
*/
LtxBibLexer::LtxBibLexer(QObject *parent)
    : QsciLexerCustom(parent)
{
    setAPIs(new LtxBibApis(this));
    setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
}

/*!
    \reimp
*/
const char *LtxBibLexer::language() const
{
    return "BibTeX";
}

/*!
    \reimp
*/
QString LtxBibLexer::description(int style) const
{
    switch (style) {
    case Default:      return tr("Default");
    case Comment:      return tr("Comment");
    case EntryType:    return tr("Entry Type");
    case CiteKey:      return tr("Citation Key");
    case FieldName:    return tr("Field Name");
    case Operator:     return tr("Operator");
    case Delimiter:    return tr("Delimiter");
    case String:       return tr("String / Value");
    case Number:       return tr("Number");
    case Macro:        return tr("String Macro");
    case LatexCommand: return tr("LaTeX Command");
    default:           return QString();
    }
}

/*!
    \reimp
*/
QColor LtxBibLexer::defaultColor(int style) const
{
    switch (style) {
    case Default:      return m_scheme.styleDefault;
    case Comment:      return m_scheme.styleComment;
    case EntryType:    return m_scheme.styleSectioning;
    case CiteKey:      return m_scheme.styleReference;
    case FieldName:    return m_scheme.styleCommand;
    case Operator:     return m_scheme.styleDelimiter;
    case Delimiter:    return m_scheme.styleDelimiter;
    case String:       return m_scheme.styleVerbatim;
    case Number:       return m_scheme.styleDimension;
    case Macro:        return m_scheme.styleEnvironment;
    case LatexCommand: return m_scheme.styleCommand;
    default:           return m_scheme.styleDefault;
    }
}

/*!
    \reimp
*/
QColor LtxBibLexer::defaultPaper(int style) const
{
    Q_UNUSED(style);
    return m_scheme.paper;
}

/*!
    \reimp
*/
QFont LtxBibLexer::defaultFont(int style) const
{
    QFont f = QsciLexerCustom::defaultFont(style);

    if (style == Comment) {
        f.setItalic(true);
    } else if (style == EntryType || style == CiteKey) {
        f.setBold(true);
    }

    return f;
}

/*!
    \reimp
*/
const char *LtxBibLexer::wordCharacters() const
{
    return "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@_:-";
}

/*!
    \reimp
*/
QStringList LtxBibLexer::autoCompletionWordSeparators() const
{
    return {
        QStringLiteral("{"), QStringLiteral("}"),
        QStringLiteral("("), QStringLiteral(")"),
        QStringLiteral(" "), QStringLiteral("\t"),
        QStringLiteral("\n"), QStringLiteral("\r"),
        QStringLiteral(","), QStringLiteral("="),
        QStringLiteral("\""), QStringLiteral("#")
    };
}

/*!
    \reimp
    Tokenizes and styles the document range from the start of the line
    containing \a start through \a end, updating Scintilla line state and fold
    levels as it advances.
*/
void LtxBibLexer::styleText(int start, int end)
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

    BibLineState state;
    if (startLine > 0) {
        state = unpackBibState(ed->SendScintilla(QsciScintillaBase::SCI_GETLINESTATE, startLine - 1));
    }

    startStyling(lineStartPos);

    int pos = 0;
    int curLine = startLine;
    int lineStartDepth = (state.mode == BibOutside) ? 0 : 1;

    auto finishLine = [&](int eolLen) {
        if (eolLen > 0) {
            setStyling(eolLen, Default);
        }

        const int nextDepth = (state.mode == BibOutside) ? 0 : 1;
        int foldLevel = QsciScintillaBase::SC_FOLDLEVELBASE + lineStartDepth;
        if (nextDepth > lineStartDepth) {
            foldLevel |= QsciScintillaBase::SC_FOLDLEVELHEADERFLAG;
        }

        ed->SendScintilla(QsciScintillaBase::SCI_SETLINESTATE, curLine, packBibState(state));
        ed->SendScintilla(QsciScintillaBase::SCI_SETFOLDLEVEL, curLine, foldLevel);

        ++curLine;
        lineStartDepth = nextDepth;
    };

    while (pos < len) {
        const char ch = text.at(pos);

        if (ch == '\r' || ch == '\n') {
            int eolLen = 1;
            if (ch == '\r' && pos + 1 < len && text.at(pos + 1) == '\n') {
                eolLen = 2;
            }

            pos += eolLen;
            finishLine(eolLen);
            continue;
        }

        // @comment{...}
        if (state.mode == BibInCommentEntry) {
            const char closeCh = state.parenEntry ? ')' : '}';
            const char openCh = state.parenEntry ? '(' : '{';
            if (ch == openCh) {
                ++state.braceDepth;
                setStyling(1, Delimiter);
                ++pos;
            } else if (ch == closeCh) {
                --state.braceDepth;
                setStyling(1, state.braceDepth <= 0 ? Delimiter : Comment);
                ++pos;
                if (state.braceDepth <= 0) {
                    state.mode = BibOutside;
                    state.braceDepth = 0;
                    state.parenEntry = false;
                }
            } else {
                int runEnd = pos + 1;
                while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n'
                       && text.at(runEnd) != openCh && text.at(runEnd) != closeCh) {
                    ++runEnd;
                }

                setStyling(runEnd - pos, Comment);
                pos = runEnd;
            }

            continue;
        }

        // Inside "..." or nested {...} field value
        if (state.mode == BibInValue && (state.inQuote || state.braceDepth > 1)) {
            if (ch == '\\' && pos + 1 < len && text.at(pos + 1) != '\r' && text.at(pos + 1) != '\n') {
                int cmdEnd = pos + 1;
                if (isAsciiLetter(text.at(cmdEnd))) {
                    while (cmdEnd < len && isAsciiLetter(text.at(cmdEnd))) {
                        ++cmdEnd;
                    }
                } else {
                    ++cmdEnd;
                }

                setStyling(cmdEnd - pos, LatexCommand);
                pos = cmdEnd;
                continue;
            }

            if (ch == '{') {
                ++state.braceDepth;
                setStyling(1, (state.braceDepth == 2 && !state.inQuote) ? Delimiter : String);
                ++pos;
                continue;
            }

            if (ch == '}') {
                const bool closingTopBrace = (state.braceDepth == 2 && !state.inQuote);
                --state.braceDepth;
                setStyling(1, closingTopBrace ? Delimiter : String);
                ++pos;
                if (state.braceDepth == 0) {
                    state.mode = BibOutside;
                    state.inQuote = false;
                    state.parenEntry = false;
                }

                continue;
            }

            if (ch == '"' && state.braceDepth == 1) {
                state.inQuote = !state.inQuote;
                setStyling(1, Delimiter);
                ++pos;
                continue;
            }

            int runEnd = pos + 1;
            while (runEnd < len) {
                const char c = text.at(runEnd);
                if (c == '\r' || c == '\n' || c == '\\' || c == '{' || c == '}'
                    || (c == '"' && state.braceDepth == 1)) {
                    break;
                }

                ++runEnd;
            }

            setStyling(runEnd - pos, String);
            pos = runEnd;
            continue;
        }

        // % comments + @entrytype
        if (state.mode == BibOutside) {
            if (ch == '@') {
                int typeEnd = pos + 1;
                while (typeEnd < len && isAsciiLetter(text.at(typeEnd))) {
                    ++typeEnd;
                }

                const QByteArray entryType = text.mid(pos + 1, typeEnd - (pos + 1)).toLower();
                setStyling(typeEnd - pos, EntryType);
                pos = typeEnd;
                if (entryType == "comment") {
                    state.mode = BibInCommentEntry;
                    state.braceDepth = 0;
                } else {
                    state.mode = BibExpectOpen;
                }

                continue;
            }

            if (ch == ' ' || ch == '\t') {
                int runEnd = pos + 1;
                while (runEnd < len && (text.at(runEnd) == ' ' || text.at(runEnd) == '\t')) {
                    ++runEnd;
                }

                setStyling(runEnd - pos, Default);
                pos = runEnd;
                continue;
            }

            int runEnd = pos + 1;
            while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n' && text.at(runEnd) != '@') {
                ++runEnd;
            }

            setStyling(runEnd - pos, Comment);
            pos = runEnd;
            continue;
        }

        // opening { or ( after @type
        if (state.mode == BibExpectOpen) {
            if (ch == '{' || ch == '(') {
                state.parenEntry = (ch == '(');
                state.braceDepth = 1;
                state.mode = BibExpectKey;
                setStyling(1, Delimiter);
                ++pos;
                continue;
            }

            if (ch == ' ' || ch == '\t') {
                setStyling(1, Default);
                ++pos;
                continue;
            }

            state.mode = BibOutside;
            setStyling(1, Default);
            ++pos;
            continue;
        }

        // closing entry delimiter
        if ((ch == '}' && !state.parenEntry && state.braceDepth == 1)
            || (ch == ')' && state.parenEntry && state.braceDepth == 1)) {
            setStyling(1, Delimiter);
            ++pos;
            state.mode = BibOutside;
            state.braceDepth = 0;
            state.inQuote = false;
            state.parenEntry = false;
            continue;
        }

        // field value { or "
        if (state.mode == BibInValue && ch == '{') {
            ++state.braceDepth;
            setStyling(1, Delimiter);
            ++pos;
            continue;
        }

        if (state.mode == BibInValue && ch == '"') {
            state.inQuote = true;
            setStyling(1, Delimiter);
            ++pos;
            continue;
        }

        // % comment inside entry
        if (ch == '%') {
            int runEnd = pos + 1;
            while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n') {
                ++runEnd;
            }

            setStyling(runEnd - pos, Comment);
            pos = runEnd;
            continue;
        }

        // = and # and ,
        if (ch == '=' || ch == '#' || ch == ',') {
            setStyling(1, Operator);
            ++pos;
            if (ch == '=') {
                state.mode = BibInValue;
            } else if (ch == ',') {
                state.mode = BibExpectField;
            }

            continue;
        }

        // @type{
        if (state.mode == BibExpectKey) {
            if (ch == ' ' || ch == '\t') {
                setStyling(1, Default);
                ++pos;
                continue;
            }

            int keyEnd = pos + 1;
            while (keyEnd < len) {
                const char c = text.at(keyEnd);
                if (c == ',' || c == '=' || c == '}' || c == ')' || c == ' ' || c == '\t'
                    || c == '\r' || c == '\n') {
                    break;
                }

                ++keyEnd;
            }

            setStyling(keyEnd - pos, CiteKey);
            pos = keyEnd;
            continue;
        }

        // before '='
        if (state.mode == BibExpectField) {
            if (isIdentChar(ch)) {
                int idEnd = pos + 1;
                while (idEnd < len && isIdentChar(text.at(idEnd))) {
                    ++idEnd;
                }

                setStyling(idEnd - pos, FieldName);
                pos = idEnd;
                continue;
            }
        }

        if (state.mode == BibInValue) {
            if (isAsciiDigit(ch)) {
                int numEnd = pos + 1;
                while (numEnd < len && isAsciiDigit(text.at(numEnd))) {
                    ++numEnd;
                }

                setStyling(numEnd - pos, Number);
                pos = numEnd;
                continue;
            }

            if (isIdentChar(ch)) {
                int idEnd = pos + 1;
                while (idEnd < len && isIdentChar(text.at(idEnd))) {
                    ++idEnd;
                }

                setStyling(idEnd - pos, Macro);
                pos = idEnd;
                continue;
            }
        }

        setStyling(1, Default);
        ++pos;
    }

    if (len > 0 && text.at(len - 1) != '\r' && text.at(len - 1) != '\n') {
        finishLine(0);
    }
}

/*!
    Replaces the active color scheme with \a scheme and updates the foreground
    and background colors for every style from \c Default through
    \c LatexCommand.
*/
void LtxBibLexer::applyColorScheme(const LtxColorScheme &scheme)
{
    m_scheme = scheme;
    setDefaultColor(m_scheme.styleDefault);
    setDefaultPaper(m_scheme.paper);
    for (int s = Default; s <= LatexCommand; ++s) {
        setColor(defaultColor(s), s);
        setPaper(defaultPaper(s), s);
    }
}

LTX_END_NAMESPACE
