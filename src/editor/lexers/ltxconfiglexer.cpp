#include <QFontDatabase>

#include <Qsci/qsciscintilla.h>

#include <editor/lexers/LtxConfigLexer>

LTX_NAMESPACE

namespace
{

bool isVarChar(char c)
{
    return (c >= 'a' && c <= 'z')
        || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9')
        || c == '_';
}

}

/*!
    \class LtxConfigLexer
    \inmodule TeXnical
    \brief The LtxConfigLexer class implements a syntax highlighter and folder
    for TeX and INI-style configuration files.

    LtxConfigLexer highlights \c % and \c # comments, \c [section] headers,
    \c key=value and \c key+=value assignments, space-delimited directives,
    \c $VAR / \c ${VAR} variable expansions, path separators, and trailing
    backslash line continuations. Each INI section header opens a collapsible
    fold region.
*/

/*!
    Constructs a configuration lexer with the given \a parent and sets the
    system fixed-pitch font as the default.
*/
LtxConfigLexer::LtxConfigLexer(QObject *parent)
    : QsciLexerCustom(parent)
{
    setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
}

/*!
    \reimp
*/
const char *LtxConfigLexer::language() const
{
    return "Config";
}

/*!
    \reimp
*/
QString LtxConfigLexer::description(int style) const
{
    switch (style) {
    case Default:  return tr("Default");
    case Comment:  return tr("Comment");
    case Section:  return tr("Section Header");
    case Key:      return tr("Key / Directive");
    case Operator: return tr("Assignment Operator");
    case Value:    return tr("Value");
    case Variable: return tr("Variable Expansion");
    case PathSep:  return tr("Path Separator / Continuation");
    default:       return QString();
    }
}

/*!
    \reimp
*/
QColor LtxConfigLexer::defaultColor(int style) const
{
    switch (style) {
    case Default:  return m_scheme.styleDefault;
    case Comment:  return m_scheme.styleComment;
    case Section:  return m_scheme.styleSectioning;
    case Key:      return m_scheme.styleCommand;
    case Operator: return m_scheme.styleDelimiter;
    case Value:    return m_scheme.styleVerbatim;
    case Variable: return m_scheme.styleParameter;
    case PathSep:  return m_scheme.styleEnvironment;
    default:       return m_scheme.styleDefault;
    }
}

/*!
    \reimp
*/
QColor LtxConfigLexer::defaultPaper(int style) const
{
    Q_UNUSED(style);
    return m_scheme.paper;
}

/*!
    \reimp
*/
QFont LtxConfigLexer::defaultFont(int style) const
{
    QFont f = QsciLexerCustom::defaultFont(style);

    if (style == Comment) {
        f.setItalic(true);
    } else if (style == Section || style == Key) {
        f.setBold(true);
    }

    return f;
}

/*!
    \reimp
    Tokenizes and styles the document range from the start of the line
    containing \a start through \a end, tracking line continuations and active
    \c [section] fold levels via Scintilla line state.
*/
void LtxConfigLexer::styleText(int start, int end)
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

    // State: bit 0 = line continuation from previous line, bit 1 = inside [section]
    int prevState = (startLine > 0)
        ? ed->SendScintilla(QsciScintillaBase::SCI_GETLINESTATE, startLine - 1)
        : 0;
    bool continued = (prevState & 0x1) != 0;
    bool inSection = (prevState & 0x2) != 0;

    startStyling(lineStartPos);

    int pos = 0;
    int curLine = startLine;

    while (pos < len) {
        int lineEnd = pos;
        while (lineEnd < len && text.at(lineEnd) != '\r' && text.at(lineEnd) != '\n') {
            ++lineEnd;
        }

        int eolLen = 0;
        if (lineEnd < len) {
            eolLen = (text.at(lineEnd) == '\r' && lineEnd + 1 < len && text.at(lineEnd + 1) == '\n') ? 2 : 1;
        }

        const int lineLen = lineEnd - pos;
        const int lineStartFold = inSection ? 1 : 0;
        bool nextContinued = false;
        bool isSectionHeader = false;

        int p = pos;
        while (p < lineEnd && (text.at(p) == ' ' || text.at(p) == '\t')) {
            ++p;
        }

        if (p > pos) {
            setStyling(p - pos, Default);
        }

        if (p < lineEnd) {
            const char first = text.at(p);

            // % or #
            if (first == '%' || first == '#') {
                setStyling(lineEnd - p, Comment);
                p = lineEnd;
            } else if (!continued && first == '[') {
                // INI [section] header
                const int closeIdx = text.indexOf(']', p + 1);
                if (closeIdx > p && closeIdx < lineEnd) {
                    setStyling((closeIdx + 1) - p, Section);
                    p = closeIdx + 1;
                    isSectionHeader = true;
                    inSection = true;
                    if (p < lineEnd) {
                        const int commentIdx = text.indexOf('#', p);
                        const int pctIdx = text.indexOf('%', p);
                        int cStart = -1;
                        if (commentIdx >= 0 && commentIdx < lineEnd) cStart = commentIdx;
                        if (pctIdx >= 0 && pctIdx < lineEnd && (cStart < 0 || pctIdx < cStart)) cStart = pctIdx;
                        if (cStart >= 0) {
                            setStyling(cStart - p, Default);
                            setStyling(lineEnd - cStart, Comment);
                        } else {
                            setStyling(lineEnd - p, Default);
                        }

                        p = lineEnd;
                    }
                }
            } else {
                // trailing backslash continuation
                int trimEnd = lineEnd;
                while (trimEnd > p && (text.at(trimEnd - 1) == ' ' || text.at(trimEnd - 1) == '\t')) {
                    --trimEnd;
                }

                if (trimEnd > p && text.at(trimEnd - 1) == '\\') {
                    nextContinued = true;
                }

                // key directive pair
                if (!continued) {
                    int eqPos = -1;
                    for (int k = p; k < lineEnd; ++k) {
                        const char c = text.at(k);
                        if (c == '%' || c == '#') {
                            break;
                        }

                        if (c == '=') {
                            eqPos = k;
                            break;
                        }
                    }

                    if (eqPos >= 0) {
                        int keyEnd = eqPos;
                        if (keyEnd > p && text.at(keyEnd - 1) == '+') {
                            --keyEnd;
                        }

                        while (keyEnd > p && (text.at(keyEnd - 1) == ' ' || text.at(keyEnd - 1) == '\t')) {
                            --keyEnd;
                        }

                        if (keyEnd > p) {
                            setStyling(keyEnd - p, Key);
                            p = keyEnd;
                        }

                        if (eqPos > p && text.at(eqPos - 1) == '+') {
                            if (eqPos - 1 > p) {
                                setStyling((eqPos - 1) - p, Default);
                            }

                            setStyling(2, Operator);
                        } else {
                            if (eqPos > p) {
                                setStyling(eqPos - p, Default);
                            }

                            setStyling(1, Operator);
                        }

                        p = eqPos + 1;
                    } else {
                        // space delimited directives
                        int keyEnd = p;
                        while (keyEnd < lineEnd && text.at(keyEnd) != ' ' && text.at(keyEnd) != '\t'
                            && text.at(keyEnd) != '%' && text.at(keyEnd) != '#') {
                            ++keyEnd;
                        }

                        if (keyEnd > p) {
                            setStyling(keyEnd - p, Key);
                            p = keyEnd;
                        }
                    }
                }

                // remaining stuff
                while (p < lineEnd) {
                    const char c = text.at(p);
                    if (c == '%' || c == '#') {
                        setStyling(lineEnd - p, Comment);
                        p = lineEnd;
                        break;
                    }

                    if (c == '$') {
                        int vEnd = p + 1;
                        if (vEnd < lineEnd && text.at(vEnd) == '{') {
                            const int closeB = text.indexOf('}', vEnd + 1);
                            if (closeB > vEnd && closeB < lineEnd) {
                                setStyling((closeB + 1) - p, Variable);
                                p = closeB + 1;
                                continue;
                            }
                        } else if (vEnd < lineEnd && isVarChar(text.at(vEnd))) {
                            while (vEnd < lineEnd && isVarChar(text.at(vEnd))) {
                                ++vEnd;
                            }

                            setStyling(vEnd - p, Variable);
                            p = vEnd;
                            continue;
                        }
                    }

                    if (c == ':' || c == ';' || (c == '\\' && p + 1 == trimEnd)) {
                        setStyling(1, PathSep);
                        ++p;
                        continue;
                    }

                    if (c == ' ' || c == '\t') {
                        setStyling(1, Default);
                        ++p;
                        continue;
                    }

                    int runEnd = p + 1;
                    while (runEnd < lineEnd) {
                        const char rc = text.at(runEnd);
                        if (rc == '%' || rc == '#' || rc == '$' || rc == ':' || rc == ';'
                            || rc == ' ' || rc == '\t' || (rc == '\\' && runEnd + 1 == trimEnd)) {
                            break;
                        }

                        ++runEnd;
                    }

                    setStyling(runEnd - p, Value);
                    p = runEnd;
                }
            }
        }

        if (eolLen > 0) {
            setStyling(eolLen, Default);
        }

        const int nextState = (nextContinued ? 0x1 : 0) | (inSection ? 0x2 : 0);
        int foldLevel = QsciScintillaBase::SC_FOLDLEVELBASE + (isSectionHeader ? 0 : lineStartFold);
        if (isSectionHeader) {
            foldLevel |= QsciScintillaBase::SC_FOLDLEVELHEADERFLAG;
        }

        ed->SendScintilla(QsciScintillaBase::SCI_SETLINESTATE, curLine, nextState);
        ed->SendScintilla(QsciScintillaBase::SCI_SETFOLDLEVEL, curLine, foldLevel);

        continued = nextContinued;
        ++curLine;
        pos = lineEnd + eolLen;
        Q_UNUSED(lineLen);
    }
}

/*!
    Replaces the active color scheme with \a scheme and updates the foreground
    and background colors for every style from \c Default through \c PathSep.
*/
void LtxConfigLexer::applyColorScheme(const LtxColorScheme &scheme)
{
    m_scheme = scheme;
    setDefaultColor(m_scheme.styleDefault);
    setDefaultPaper(m_scheme.paper);
    for (int s = Default; s <= PathSep; ++s) {
        setColor(defaultColor(s), s);
        setPaper(defaultPaper(s), s);
    }
}

LTX_END_NAMESPACE
