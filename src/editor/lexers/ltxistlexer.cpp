#include <QFontDatabase>
#include <QSet>

#include <Qsci/qsciscintilla.h>

#include <editor/lexers/LtxIstLexer>

LTX_NAMESPACE

namespace
{

bool isIstKeyword(const QByteArray &tok)
{
    static const QSet<QByteArray> kKeywords = {
        "keyword", "arg_open", "arg_close", "range_open", "range_close",
        "level", "actual", "encap", "quote", "escape",
        "preamble", "postamble", "setpage_prefix", "setpage_suffix",
        "group_skip", "headings_flag", "heading_prefix", "heading_suffix",
        "symhead_positive", "symhead_negative", "numhead_positive", "numhead_negative",
        "lethead_prefix", "lethead_suffix", "lethead_flag",
        "item_0", "item_1", "item_2", "item_01", "item_12", "item_x1", "item_x2",
        "delim_0", "delim_1", "delim_2", "delim_n", "delim_r", "delim_t",
        "encap_0", "encap_1", "encap_2", "encap_infix", "encap_prefix", "encap_suffix",
        "line_max", "indent_space", "indent_length",
        "page_compositor", "page_precedence", "suffix_2p", "suffix_3p", "suffix_mp"
    };

    return kKeywords.contains(tok);
}

bool isIdentChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
    || (c >= '0' && c <= '9') || c == '_';
}

bool isAsciiDigit(char c)
{
    return (c >= '0' && c <= '9');
}

}

/*!
    \class LtxIstLexer
    \inmodule TeXnical
    \brief The LtxIstLexer class implements a syntax highlighter for MakeIndex
    style (\c .ist) files.

    LtxIstLexer highlights \c % comments, recognized MakeIndex configuration
    keywords, identifiers, multi-line double-quoted strings with backslash
    escapes, single-quoted character literals, and signed integer literals.
*/

/*!
    Constructs a MakeIndex style lexer with the given \a parent and sets the
    system fixed-pitch font as the default.
*/
LtxIstLexer::LtxIstLexer(QObject *parent)
    : QsciLexerCustom(parent)
{
    setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
}

/*!
    \reimp
*/
const char *LtxIstLexer::language() const
{
    return "MakeIndex";
}

/*!
    \reimp
*/
QString LtxIstLexer::description(int style) const
{
    switch (style) {
    case Default:    return tr("Default");
    case Comment:    return tr("Comment");
    case Keyword:    return tr("Keyword");
    case Identifier: return tr("Identifier");
    case String:     return tr("String");
    case Char:       return tr("Character Literal");
    case Number:     return tr("Number");
    default:         return QString();
    }
}

/*!
    \reimp
*/
QColor LtxIstLexer::defaultColor(int style) const
{
    switch (style) {
    case Default:    return m_scheme.styleDefault;
    case Comment:    return m_scheme.styleComment;
    case Keyword:    return m_scheme.styleCommand;
    case Identifier: return m_scheme.styleEnvironment;
    case String:     return m_scheme.styleVerbatim;
    case Char:       return m_scheme.styleEscapedChar;
    case Number:     return m_scheme.styleDimension;
    default:         return m_scheme.styleDefault;
    }
}

/*!
    \reimp
*/
QColor LtxIstLexer::defaultPaper(int style) const
{
    Q_UNUSED(style);
    return m_scheme.paper;
}

/*!
    \reimp
*/
QFont LtxIstLexer::defaultFont(int style) const
{
    QFont f = QsciLexerCustom::defaultFont(style);

    if (style == Comment) {
        f.setItalic(true);
    } else if (style == Keyword) {
        f.setBold(true);
    }

    return f;
}

/*!
    \reimp
    Tokenizes and styles the document range from the start of the line
    containing \a start through \a end, preserving multi-line string state in
    Scintilla line state.
*/
void LtxIstLexer::styleText(int start, int end)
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

    bool inString = (startLine > 0)
        && (ed->SendScintilla(QsciScintillaBase::SCI_GETLINESTATE, startLine - 1) != 0);

    startStyling(lineStartPos);

    int pos = 0;
    int curLine = startLine;

    auto finishLine = [&](int eolLen) {
        if (eolLen > 0) {
            setStyling(eolLen, Default);
        }

        ed->SendScintilla(QsciScintillaBase::SCI_SETLINESTATE, curLine, inString ? 1 : 0);
        ed->SendScintilla(QsciScintillaBase::SCI_SETFOLDLEVEL, curLine, QsciScintillaBase::SC_FOLDLEVELBASE);
        ++curLine;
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

        if (inString) {
            if (ch == '\\' && pos + 1 < len && text.at(pos + 1) != '\r' && text.at(pos + 1) != '\n') {
                setStyling(2, String);
                pos += 2;
                continue;
            }

            if (ch == '"') {
                setStyling(1, String);
                ++pos;
                inString = false;
                continue;
            }

            int runEnd = pos + 1;
            while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n'
                   && text.at(runEnd) != '\\' && text.at(runEnd) != '"') {
                ++runEnd;
            }

            setStyling(runEnd - pos, String);
            pos = runEnd;
            continue;
        }

        if (ch == '%') {
            int runEnd = pos + 1;
            while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n') {
                ++runEnd;
            }

            setStyling(runEnd - pos, Comment);
            pos = runEnd;
            continue;
        }

        if (ch == '"') {
            setStyling(1, String);
            ++pos;
            inString = true;
            continue;
        }

        if (ch == '\'') {
            int cEnd = pos + 1;
            if (cEnd < len && text.at(cEnd) == '\\' && cEnd + 1 < len) {
                cEnd += 2;
            } else if (cEnd < len && text.at(cEnd) != '\r' && text.at(cEnd) != '\n') {
                ++cEnd;
            }

            if (cEnd < len && text.at(cEnd) == '\'') {
                ++cEnd;
            }

            setStyling(cEnd - pos, Char);
            pos = cEnd;
            continue;
        }

        if (isAsciiDigit(ch) || (ch == '-' && pos + 1 < len && isAsciiDigit(text.at(pos + 1)))) {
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

            const QByteArray tok = text.mid(pos, idEnd - pos);
            setStyling(idEnd - pos, isIstKeyword(tok) ? Keyword : Identifier);
            pos = idEnd;
            continue;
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
    and background colors for every style from \c Default through \c Number.
*/
void LtxIstLexer::applyColorScheme(const LtxColorScheme &scheme)
{
    m_scheme = scheme;
    setDefaultColor(m_scheme.styleDefault);
    setDefaultPaper(m_scheme.paper);
    for (int s = Default; s <= Number; ++s) {
        setColor(defaultColor(s), s);
        setPaper(defaultPaper(s), s);
    }
}

LTX_END_NAMESPACE
