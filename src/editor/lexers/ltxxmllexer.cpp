#include <editor/lexers/LtxXmlLexer>

#include <QFontDatabase>
#include <Qsci/qsciscintilla.h>
#include <Qsci/qsciscintillabase.h>

LTX_NAMESPACE

namespace
{

enum XmlMode
{
    XmlText = 0,
    XmlComment = 1,
    XmlCData = 2,
    XmlTag = 3,
    XmlPI = 4,
    XmlDocType = 5,
    XmlAttrDQuote = 6,
    XmlAttrSQuote = 7
};

struct XmlLineState
{
    int mode = XmlText;  // bits 0..2
    int depth = 0;       // bits 3..14
};

int packXmlState(const XmlLineState &s)
{
    return (s.mode & 0x7) | (qBound(0, s.depth, 4095) << 3);
}

XmlLineState unpackXmlState(int raw)
{
    XmlLineState s;
    s.mode = raw & 0x7;
    s.depth = (raw >> 3) & 0xFFF;
    return s;
}

bool isXmlNameStart(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
    || c == '_' || c == ':';
}

bool isXmlNameChar(char c)
{
    return isXmlNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

}

/*!
    \class LtxXmlLexer
    \inmodule TeXnical
    \brief The LtxXmlLexer class implements a stateful syntax highlighter and
    folder for XML files.

    LtxXmlLexer highlights comments (\c <!--...-->), \c CDATA sections,
    processing instructions (\c <?...?>), \c DOCTYPE declarations, start/end
    and self-closing tags, attributes, single- and double-quoted attribute
    values, and entity references. Tag nesting depth is tracked across lines
    for Scintilla code folding.
*/

/*!
    Constructs an XML lexer with the given \a parent and sets the system
    fixed-pitch font as the default.
*/
LtxXmlLexer::LtxXmlLexer(QObject *parent)
    : QsciLexerCustom(parent)
{
    setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
}

/*!
    \reimp
*/
const char *LtxXmlLexer::language() const
{
    return "XML";
}

/*!
    \reimp
*/
QString LtxXmlLexer::description(int style) const
{
    switch (style) {
    case Default:        return tr("Default");
    case Comment:        return tr("Comment");
    case Tag:            return tr("Tag");
    case Attribute:      return tr("Attribute");
    case AttrValue:      return tr("Attribute Value");
    case Entity:         return tr("Entity");
    case ProcessingInst: return tr("Processing Instruction");
    case CData:          return tr("CDATA Section");
    case DocType:        return tr("DOCTYPE");
    default:             return QString();
    }
}

/*!
    \reimp
*/
QColor LtxXmlLexer::defaultColor(int style) const
{
    switch (style) {
    case Default:        return m_scheme.styleDefault;
    case Comment:        return m_scheme.styleComment;
    case Tag:            return m_scheme.styleCommand;
    case Attribute:      return m_scheme.styleEnvironment;
    case AttrValue:      return m_scheme.styleVerbatim;
    case Entity:         return m_scheme.styleEscapedChar;
    case ProcessingInst: return m_scheme.styleSectioning;
    case CData:          return m_scheme.styleVerbatim;
    case DocType:        return m_scheme.styleReference;
    default:             return m_scheme.styleDefault;
    }
}

/*!
    \reimp
*/
QColor LtxXmlLexer::defaultPaper(int style) const
{
    if (style == CData) {
        return m_scheme.styleVerbatimPaper;
    }

    return m_scheme.paper;
}

/*!
    \reimp
*/
QFont LtxXmlLexer::defaultFont(int style) const
{
    QFont f = QsciLexerCustom::defaultFont(style);

    if (style == Comment) {
        f.setItalic(true);
    } else if (style == Tag || style == ProcessingInst) {
        f.setBold(true);
    }

    return f;
}

/*!
    \reimp
    Tokenizes and styles the document range from the start of the line
    containing \a start through \a end, preserving multi-line lexical state and
    nesting depth for Scintilla folding.
*/
void LtxXmlLexer::styleText(int start, int end)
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

    XmlLineState state;
    if (startLine > 0) {
        state = unpackXmlState(ed->SendScintilla(QsciScintillaBase::SCI_GETLINESTATE, startLine - 1));
    }

    startStyling(lineStartPos);

    int pos = 0;
    int curLine = startLine;
    int lineStartDepth = state.depth;

    auto finishLine = [&](int eolLen) {
        if (eolLen > 0) {
            setStyling(eolLen, Default);
        }

        int foldLevel = QsciScintillaBase::SC_FOLDLEVELBASE + lineStartDepth;
        if (state.depth > lineStartDepth) {
            foldLevel |= QsciScintillaBase::SC_FOLDLEVELHEADERFLAG;
        }

        ed->SendScintilla(QsciScintillaBase::SCI_SETLINESTATE, curLine, packXmlState(state));
        ed->SendScintilla(QsciScintillaBase::SCI_SETFOLDLEVEL, curLine, foldLevel);

        ++curLine;
        lineStartDepth = state.depth;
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

        if (state.mode == XmlComment) {
            if (pos + 2 < len && text.mid(pos, 3) == "-->") {
                setStyling(3, Comment);
                pos += 3;
                state.mode = XmlText;
            } else {
                int runEnd = pos + 1;
                while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n'
                    && text.at(runEnd) != '-') {
                    ++runEnd;
                }

                setStyling(runEnd - pos, Comment);
                pos = runEnd;
            }

            continue;
        }

        if (state.mode == XmlCData) {
            if (pos + 2 < len && text.mid(pos, 3) == "]]>") {
                setStyling(3, CData);
                pos += 3;
                state.mode = XmlText;
            } else {
                int runEnd = pos + 1;
                while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n'
                    && text.at(runEnd) != ']') {
                    ++runEnd;
                }

                setStyling(runEnd - pos, CData);
                pos = runEnd;
            }

            continue;
        }

        if (state.mode == XmlPI) {
            if (pos + 1 < len && text.mid(pos, 2) == "?>") {
                setStyling(2, ProcessingInst);
                pos += 2;
                state.mode = XmlText;
            } else {
                int runEnd = pos + 1;
                while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n'
                    && text.at(runEnd) != '?') {
                    ++runEnd;
                }

                setStyling(runEnd - pos, ProcessingInst);
                pos = runEnd;
            }

            continue;
        }

        if (state.mode == XmlDocType) {
            if (ch == '>') {
                setStyling(1, DocType);
                ++pos;
                state.mode = XmlText;
            } else {
                int runEnd = pos + 1;
                while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n'
                    && text.at(runEnd) != '>') {
                    ++runEnd;
                }

                setStyling(runEnd - pos, DocType);
                pos = runEnd;
            }

            continue;
        }

        if (state.mode == XmlAttrDQuote || state.mode == XmlAttrSQuote) {
            const char quote = (state.mode == XmlAttrDQuote) ? '"' : '\'';
            if (ch == quote) {
                setStyling(1, AttrValue);
                ++pos;
                state.mode = XmlTag;
            } else if (ch == '&') {
                int ampEnd = pos + 1;
                while (ampEnd < len && ampEnd - pos < 16 && text.at(ampEnd) != ';'
                       && text.at(ampEnd) != quote && text.at(ampEnd) != '\r' && text.at(ampEnd) != '\n') {
                    ++ampEnd;
                }

                if (ampEnd < len && text.at(ampEnd) == ';') {
                    setStyling((ampEnd + 1) - pos, Entity);
                    pos = ampEnd + 1;
                } else {
                    setStyling(1, AttrValue);
                    ++pos;
                }
            } else {
                int runEnd = pos + 1;
                while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n'
                    && text.at(runEnd) != quote && text.at(runEnd) != '&') {
                    ++runEnd;
                }

                setStyling(runEnd - pos, AttrValue);
                pos = runEnd;
            }

            continue;
        }

        if (state.mode == XmlTag) {
            if (pos + 1 < len && text.mid(pos, 2) == "/>") {
                setStyling(2, Tag);
                pos += 2;
                state.depth = qMax(0, state.depth - 1);
                state.mode = XmlText;
                continue;
            }

            if (ch == '>') {
                setStyling(1, Tag);
                ++pos;
                state.mode = XmlText;
                continue;
            }

            if (ch == '"') {
                setStyling(1, AttrValue);
                ++pos;
                state.mode = XmlAttrDQuote;
                continue;
            }

            if (ch == '\'') {
                setStyling(1, AttrValue);
                ++pos;
                state.mode = XmlAttrSQuote;
                continue;
            }

            if (isXmlNameStart(ch)) {
                int idEnd = pos + 1;
                while (idEnd < len && isXmlNameChar(text.at(idEnd))) {
                    ++idEnd;
                }

                setStyling(idEnd - pos, Attribute);
                pos = idEnd;
                continue;
            }

            setStyling(1, Tag);
            ++pos;
            continue;
        }

        // XmlText
        if (ch == '<') {
            if (pos + 3 < len && text.mid(pos, 4) == "<!--") {
                setStyling(4, Comment);
                pos += 4;
                state.mode = XmlComment;
                continue;
            }

            if (pos + 8 < len && text.mid(pos, 9) == "<![CDATA[") {
                setStyling(9, CData);
                pos += 9;
                state.mode = XmlCData;
                continue;
            }

            if (pos + 1 < len && text.at(pos + 1) == '?') {
                setStyling(2, ProcessingInst);
                pos += 2;
                state.mode = XmlPI;
                continue;
            }

            if (pos + 1 < len && text.at(pos + 1) == '!') {
                setStyling(2, DocType);
                pos += 2;
                state.mode = XmlDocType;
                continue;
            }

            if (pos + 1 < len && text.at(pos + 1) == '/') {
                int tagEnd = pos + 2;
                while (tagEnd < len && isXmlNameChar(text.at(tagEnd))) {
                    ++tagEnd;
                }

                setStyling(tagEnd - pos, Tag);
                pos = tagEnd;
                state.depth = qMax(0, state.depth - 1);
                state.mode = XmlTag;
                continue;
            }

            if (pos + 1 < len && isXmlNameStart(text.at(pos + 1))) {
                int tagEnd = pos + 2;
                while (tagEnd < len && isXmlNameChar(text.at(tagEnd))) {
                    ++tagEnd;
                }

                setStyling(tagEnd - pos, Tag);
                pos = tagEnd;
                ++state.depth;
                state.mode = XmlTag;
                continue;
            }

            setStyling(1, Default);
            ++pos;
            continue;
        }

        if (ch == '&') {
            int ampEnd = pos + 1;
            while (ampEnd < len && ampEnd - pos < 16 && text.at(ampEnd) != ';'
                && text.at(ampEnd) != '<' && text.at(ampEnd) != '\r' && text.at(ampEnd) != '\n') {
                ++ampEnd;
            }

            if (ampEnd < len && text.at(ampEnd) == ';') {
                setStyling((ampEnd + 1) - pos, Entity);
                pos = ampEnd + 1;
                continue;
            }
        }

        int runEnd = pos + 1;
        while (runEnd < len && text.at(runEnd) != '\r' && text.at(runEnd) != '\n'
            && text.at(runEnd) != '<' && text.at(runEnd) != '&') {
            ++runEnd;
        }

        setStyling(runEnd - pos, Default);
        pos = runEnd;
    }

    if (len > 0 && text.at(len - 1) != '\r' && text.at(len - 1) != '\n') {
        finishLine(0);
    }
}

/*!
    Replaces the active color scheme with \a scheme and updates the foreground
    and background colors for every style from \c Default through \c DocType.
*/
void LtxXmlLexer::applyColorScheme(const LtxColorScheme &scheme)
{
    m_scheme = scheme;
    setDefaultColor(m_scheme.styleDefault);
    setDefaultPaper(m_scheme.paper);
    for (int s = Default; s <= DocType; ++s) {
        setColor(defaultColor(s), s);
        setPaper(defaultPaper(s), s);
    }
}

LTX_END_NAMESPACE
