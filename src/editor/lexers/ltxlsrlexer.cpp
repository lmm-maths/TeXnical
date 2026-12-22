#include <QFontDatabase>

#include <Qsci/qsciscintilla.h>

#include <editor/lexers/LtxLsRLexer>

LTX_NAMESPACE

/*!
    \class LtxLsRLexer
    \inmodule TeXnical
    \brief The LtxLsRLexer class implements a syntax highlighter and folder for
    Kpathsea \c ls-R filename database files.

    LtxLsRLexer highlights \c % comments and directory header lines ending in
    \c :, exposing each directory listing block (terminated by an empty line)
    as a collapsible fold region.
*/

/*!
    Constructs a Kpathsea \c ls-R lexer with the given \a parent and sets the
    system fixed-pitch font as the default.
*/
LtxLsRLexer::LtxLsRLexer(QObject *parent)
    : QsciLexerCustom(parent)
{
    setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
}

/*!
    \reimp
*/
const char *LtxLsRLexer::language() const
{
    return "Kpathsea ls-R";
}

/*!
    \reimp
*/
QString LtxLsRLexer::description(int style) const
{
    switch (style) {
    case Default:   return tr("Filename");
    case Comment:   return tr("Comment");
    case DirHeader: return tr("Directory Path Header");
    default:        return QString();
    }
}

/*!
    \reimp
*/
QColor LtxLsRLexer::defaultColor(int style) const
{
    switch (style) {
    case Default:   return m_scheme.styleDefault;
    case Comment:   return m_scheme.styleComment;
    case DirHeader: return m_scheme.styleSectioning;
    default:        return m_scheme.styleDefault;
    }
}

/*!
    \reimp
*/
QColor LtxLsRLexer::defaultPaper(int style) const
{
    Q_UNUSED(style);
    return m_scheme.paper;
}

/*!
    \reimp
*/
QFont LtxLsRLexer::defaultFont(int style) const
{
    QFont f = QsciLexerCustom::defaultFont(style);

    if (style == Comment) {
        f.setItalic(true);
    } else if (style == DirHeader) {
        f.setBold(true);
    }

    return f;
}

/*!
    \reimp
    Tokenizes and styles the document range from the start of the line
    containing \a start through \a end, tracking active directory sections for
    folding via Scintilla line state.
*/
void LtxLsRLexer::styleText(int start, int end)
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

    bool inDir = (startLine > 0)
        && (ed->SendScintilla(QsciScintillaBase::SCI_GETLINESTATE, startLine - 1) != 0);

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
        bool isHeader = false;

        if (lineLen == 0) {
            inDir = false;
        } else if (text.at(pos) == '%') {
            setStyling(lineLen, Comment);
        } else if (text.at(lineEnd - 1) == ':') {
            setStyling(lineLen, DirHeader);
            isHeader = true;
            inDir = true;
        } else {
            setStyling(lineLen, Default);
        }

        if (eolLen > 0) {
            setStyling(eolLen, Default);
        }

        int foldLevel = QsciScintillaBase::SC_FOLDLEVELBASE + (isHeader ? 0 : (inDir ? 1 : 0));
        if (isHeader) {
            foldLevel |= QsciScintillaBase::SC_FOLDLEVELHEADERFLAG;
        }

        ed->SendScintilla(QsciScintillaBase::SCI_SETLINESTATE, curLine, inDir ? 1 : 0);
        ed->SendScintilla(QsciScintillaBase::SCI_SETFOLDLEVEL, curLine, foldLevel);

        ++curLine;
        pos = lineEnd + eolLen;
    }
}

/*!
    Replaces the active color scheme with \a scheme and updates the foreground
    and background colors for every style from \c Default through \c DirHeader.
*/
void LtxLsRLexer::applyColorScheme(const LtxColorScheme &scheme)
{
    m_scheme = scheme;
    setDefaultColor(m_scheme.styleDefault);
    setDefaultPaper(m_scheme.paper);
    for (int s = Default; s <= DirHeader; ++s) {
        setColor(defaultColor(s), s);
        setPaper(defaultPaper(s), s);
    }
}

LTX_END_NAMESPACE
