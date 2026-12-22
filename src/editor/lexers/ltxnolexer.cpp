#include <editor/lexers/LtxNoLexer>

#include <QFontDatabase>

LTX_NAMESPACE

/*!
    \class LtxNoLexer
    \inmodule TeXnical
    \brief The LtxNoLexer class provides a plain-text lexer that applies base
    editor colors without syntax highlighting.

    Technically this is achievable by using \c QsciScintilla::setLexer(nullptr),
    but it would otherwise be a catastrophe to get the style back right. (This is
    a well-known Scintilla bug that got inherited by QScintilla). Hence we may as
    well just delegate this by using a "dummy" lexer etc. et, voilà, il est arrivé
    ici.
*/

/*!
    Constructs a plain-text lexer with the given \a parent and sets the system
    fixed-pitch font as the default.
*/
LtxNoLexer::LtxNoLexer(QObject *parent)
    : QsciLexerCustom(parent)
{
    setDefaultFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
}

/*!
    \reimp
*/
const char *LtxNoLexer::language() const
{
    return "Plain Text";
}

/*!
    \reimp
*/
QString LtxNoLexer::description(int style) const
{
    return (style == 0) ? tr("Default") : QString();
}

/*!
    \reimp
*/
QColor LtxNoLexer::defaultColor(int style) const
{
    Q_UNUSED(style);
    return m_scheme.styleDefault;
}

/*!
    \reimp
*/
QColor LtxNoLexer::defaultPaper(int style) const
{
    Q_UNUSED(style);
    return m_scheme.paper;
}

/*!
    \reimp
*/
void LtxNoLexer::styleText(int start, int end)
{
    if (end <= start) {
        return;
    }

    startStyling(start);
    setStyling(end - start, 0);
}

/*!
    Replaces the active color scheme with \a scheme and updates the foreground
    and background colors for style \c 0.

    This is even more crucial given that Scintilla would often f**k the exquisitely
    set styles off \b every single time after you've reverted the lexer to the
    default \c nullptr one, which is quite annoying. As a result we may as well just
    follow the previous patterns also appearing in the multiple authentic and
    actually working lexers like the LaTeX and BibTeX one, imitate their machinery,
    and set the styles accordingly.

    Not sure if this bug has ever been reported as issue by the way; I am quite lazy
    about checking GitHub on a regular basis.
*/
void LtxNoLexer::applyColorScheme(const LtxColorScheme &scheme)
{
    m_scheme = scheme;
    setDefaultColor(m_scheme.styleDefault);
    setDefaultPaper(m_scheme.paper);
    setColor(m_scheme.styleDefault, 0);
    setPaper(m_scheme.paper, 0);
}

LTX_END_NAMESPACE
