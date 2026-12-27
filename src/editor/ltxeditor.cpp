#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontDatabase>
#include <QGestureEvent>
#include <QGuiApplication>
#include <QHideEvent>
#include <QInputDevice>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPinchGesture>
#include <QScreen>
#include <QScrollBar>
#include <QScrollEvent>
#include <QScrollPrepareEvent>
#include <QScroller>
#include <QScrollerProperties>
#include <QTimer>
#include <QTouchEvent>
#include <QWheelEvent>

#include <editor/lexers/LtxLatexLexer>
#include <editor/lexers/LtxNoLexer>
#include <editor/LtxCwlApis>
#include <editor/LtxCwlDatabase>
#include <editor/LtxEditor>
#include <editor/LtxLexerFactory>
#include <editor/LtxSpellchecker>
#include <indexer/LtxProjectIndexer>

namespace
{

constexpr int kSpellIndicator = 8;
constexpr int kLinkIndicator = 9;
constexpr int kLinkTextIndicator = 10;
constexpr int kErrorAnnotationStyle = 200;
constexpr int kWarningAnnotationStyle = 201;

bool isWordChar(unsigned char c)
{
    return (c >= 'a' && c <= 'z')
        || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9')
        || (c >= 0x80)  // UTF-8 multibyte letters
        || c == '\'';
}

bool isNonProseCommand(const QByteArray &cmd)
{
    return cmd == "\\documentclass" || cmd == "\\LoadClass"
        || cmd == "\\usepackage" || cmd == "\\RequirePackage"
        || cmd == "\\PassOptionsToPackage" || cmd == "\\usetikzlibrary"
        || cmd == "\\usepgfplotslibrary" || cmd == "\\pagestyle"
        || cmd == "\\thispagestyle" || cmd == "\\bibliographystyle"
        || cmd == "\\theoremstyle" || cmd == "\\newenvironment"
        || cmd == "\\renewenvironment" || cmd == "\\color"
        || cmd == "\\textcolor" || cmd == "\\pagecolor"
        || cmd == "\\setcounter" || cmd == "\\addtocounter"
        || cmd == "\\setlength" || cmd == "\\newlength"
        || cmd == "\\hspace" || cmd == "\\vspace";
}

char matchingClose(char open, bool texMode)
{
    switch (open) {
    case '{': return '}';
    case '(': return ')';
    case '[': return ']';
    case '"': return '"';
    case '$': return texMode ? '$' : '\0';
    default:  return '\0';
    }
}

bool isClosingDelimiter(char ch, bool texMode)
{
    return ch == '}' || ch == ')' || ch == ']' || ch == '"' || (texMode && ch == '$');
}

bool canAutoCloseBefore(char nextCh)
{
    return nextCh == '\0' || nextCh == ' ' || nextCh == '\t' || nextCh == '\r' || nextCh == '\n'
        || nextCh == '}' || nextCh == ')' || nextCh == ']' || nextCh == ',' || nextCh == '.'
        || nextCh == ';' || nextCh == ':' || nextCh == '$';
}

struct CommentMarkers
{
    QByteArray prefix;
    QByteArray suffix;
};

CommentMarkers commentMarkersForEditor(const QsciLexer *lexer, const QString &filePath)
{
    if (lexer && QByteArray(lexer->language()) == "XML") {
        return {QByteArrayLiteral("<!-- "), QByteArrayLiteral(" -->")};
    }

    if (lexer && QByteArray(lexer->language()) == "TeX Config") {
        const QString name = QFileInfo(filePath).fileName().toLower();
        if (name != QLatin1String("texmf.cnf")) {
            return {QByteArrayLiteral("#"), QByteArray()};
        }
    }

    return {QByteArrayLiteral("%"), QByteArray()};
}

}

LTX_NAMESPACE

/*!
    \class LtxEditor
    \inmodule TeXnical
    \brief The LtxEditor class is the QScintilla-based source editor for
    TeXnical.

    LtxEditor adds LaTeX-aware editing features including automatic delimiter
    pairing and selection wrapping, automatic \c \\end{env} insertion,
    comment toggling, inline Hunspell spellchecking, live prose word counting,
    hover documentation and \c Ctrl+Click navigation for labels, citations, and
    project files, compiler diagnostic markers and boxed annotations, pinch
    zoom, trackpad kinetic inertia, and touch tap/long-press selection with
    draggable selection handles.

    \sa LtxLexerFactory, LtxColorScheme, LtxSpellChecker, LtxProjectIndexer
*/

/*!
    \struct LtxEditor::Misspelling
    \inmodule TeXnical
    \brief The Misspelling struct describes a single misspelled token located
    by scanSpellcheckRange().
*/

/*!
    \fn void LtxEditor::navigateToLocation(const QString &filePath, int line, int column)

    This signal is emitted when the user Ctrl+Clicks a navigable label,
    citation, or file link. \a filePath identifies the destination file, and
    \a line and \a column give the zero-based target position.
*/

/*!
    \fn void LtxEditor::wordCountChanged(int count)

    This signal is emitted when the computed prose word count changes. A value
    of \c -1 indicates that word counting does not apply to the current file
    type.
*/

/*!
    Constructs an editor widget with the given \a parent, configures default
    QScintilla margins, indicators, hover popups, touch/trackpad gestures,
    debounce timers, and applies persisted editor settings.
*/
LtxEditor::LtxEditor(QWidget *parent)
    : QsciScintilla(parent),
      m_lexer(new LtxNoLexer(this))
{
    setUtf8(true);
    setObjectName("editor");

    setLexer(m_lexer);
    setFolding(PlainFoldStyle);
    setBraceMatching(SloppyBraceMatch);
    setCaretLineVisible(true);
    setAutoIndent(true);
    setTabWidth(4);
    setIndentationsUseTabs(false);

    setAutoCompletionSource(AcsAPIs);
    setAutoCompletionThreshold(2);
    setAutoCompletionCaseSensitivity(false);
    setAutoCompletionReplaceWord(true);
    setAutoCompletionUseSingle(AcusNever);
    setCallTipsVisible(3);

    setCallTipsStyle(CallTipsNone);
    SendScintilla(QsciScintillaBase::SCI_SETMOUSEDWELLTIME, 450);

    //******* Vertical / Rectangular block selection & multi-cursor typing
    SendScintilla(QsciScintillaBase::SCI_SETRECTANGULARSELECTIONMODIFIER, QsciScintillaBase::SCMOD_ALT);
    SendScintilla(QsciScintillaBase::SCI_SETMULTIPLESELECTION, true);
    SendScintilla(QsciScintillaBase::SCI_SETADDITIONALSELECTIONTYPING, true);
    SendScintilla(QsciScintillaBase::SCI_SETMULTIPASTE, QsciScintillaBase::SC_MULTIPASTE_EACH);
    SendScintilla(QsciScintillaBase::SCI_SETVIRTUALSPACEOPTIONS, QsciScintillaBase::SCVS_RECTANGULARSELECTION);

    m_errorMarker = markerDefine(Circle);
    m_warningMarker = markerDefine(RightTriangle);

    setMarginType(1, SymbolMargin);
    setMarginWidth(1, 16);
    setMarginMarkerMask(1, (1 << m_errorMarker) | (1 << m_warningMarker));
    setAnnotationDisplay(AnnotationBoxed);

    m_hoverPopup = new QLabel(this, Qt::ToolTip | Qt::FramelessWindowHint);
    m_hoverPopup->setAttribute(Qt::WA_ShowWithoutActivating);
    m_hoverPopup->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_hoverPopup->setTextFormat(Qt::RichText);
    m_hoverPopup->setWordWrap(true);
    m_hoverPopup->setMaximumWidth(460);
    m_hoverPopup->hide();

    connect(this, &QsciScintillaBase::SCN_DWELLSTART, this, &LtxEditor::onDwellStart);
    connect(this, &QsciScintillaBase::SCN_DWELLEND, this, &LtxEditor::onDwellEnd);
    connect(this, &QsciScintilla::textChanged, this, [this]() {
        hideHoverPopup();
        if (m_projectIndexer && !m_filePath.isEmpty()
            && (LtxProjectIndexer::isTexFile(m_filePath) || LtxProjectIndexer::isBibFile(m_filePath))) {
            m_projectIndexer->scheduleBufferReindex(m_filePath, text());
        }
    });

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &LtxEditor::hideHoverPopup);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, &LtxEditor::hideHoverPopup);
    if (qApp) {
        connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state != Qt::ApplicationActive) {
                hideHoverPopup();
            }
        });
    }

    SendScintilla(QsciScintillaBase::SCI_INDICSETSTYLE, kSpellIndicator, QsciScintillaBase::INDIC_SQUIGGLEPIXMAP);
    SendScintilla(QsciScintillaBase::SCI_INDICSETFORE, kSpellIndicator, QColor(0xE5, 0x39, 0x35));
    SendScintilla(QsciScintillaBase::SCI_INDICSETUNDER, kSpellIndicator, true);
    SendScintilla(QsciScintillaBase::SCI_INDICSETSTYLE, kLinkIndicator, QsciScintillaBase::INDIC_PLAIN);
    SendScintilla(QsciScintillaBase::SCI_INDICSETUNDER, kLinkIndicator, true);
    SendScintilla(QsciScintillaBase::SCI_INDICSETSTYLE, kLinkTextIndicator, QsciScintillaBase::INDIC_TEXTFORE);
    viewport()->setMouseTracking(true);

    viewport()->setAttribute(Qt::WA_AcceptTouchEvents, true);
    viewport()->grabGesture(Qt::PinchGesture);

    QScroller::grabGesture(viewport(), QScroller::TouchGesture);
    QScroller *scroller = QScroller::scroller(viewport());
    QScrollerProperties props = scroller->scrollerProperties();
    props.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy,
        QScrollerProperties::OvershootAlwaysOff);
    props.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy,
        QScrollerProperties::OvershootAlwaysOff);
    scroller->setScrollerProperties(props);

    m_spellTimer = new QTimer(this);
    m_spellTimer->setSingleShot(true);
    m_spellTimer->setInterval(300);
    connect(m_spellTimer, &QTimer::timeout, this, &LtxEditor::runViewportSpellcheck);

    m_wordCountTimer = new QTimer(this);
    m_wordCountTimer->setSingleShot(true);
    m_wordCountTimer->setInterval(450);
    connect(m_wordCountTimer, &QTimer::timeout, this, &LtxEditor::recomputeWordCount);
    connect(this, &QsciScintilla::textChanged, this, &LtxEditor::scheduleWordCount);

    m_longPressTimer = new QTimer(this);
    m_longPressTimer->setSingleShot(true);
    m_longPressTimer->setInterval(550);
    connect(m_longPressTimer, &QTimer::timeout, this, &LtxEditor::onTouchLongPress);

    m_trackpadIdleTimer = new QTimer(this);
    m_trackpadIdleTimer->setSingleShot(true);
    m_trackpadIdleTimer->setInterval(45);
    connect(m_trackpadIdleTimer, &QTimer::timeout, this, &LtxEditor::onTrackpadIdle);

    m_inertiaTimer = new QTimer(this);
    m_inertiaTimer->setInterval(16);
    connect(m_inertiaTimer, &QTimer::timeout, this, &LtxEditor::onInertiaTick);

    connect(this, &QsciScintilla::textChanged, this, &LtxEditor::scheduleViewportSpellcheck);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &LtxEditor::scheduleViewportSpellcheck);
    connect(&LtxSpellChecker::instance(), &LtxSpellChecker::dictionaryChanged,
            this, &LtxEditor::scheduleViewportSpellcheck);
    connect(&LtxSpellChecker::instance(), &LtxSpellChecker::userDictionaryChanged,
            this, &LtxEditor::scheduleViewportSpellcheck);

    applyDefaultSettings();
}

/*!
    Loads UTF-8 text from \a filePath, assigns an appropriate lexer via
    \l LtxLexerFactory, connects any \l LtxCwlApis provider to the active
    project indexer, applies default settings, and triggers spellcheck and word
    counting.

    Returns \c true on success; otherwise returns \c false.
*/
bool LtxEditor::openFile(const QString &filePath, bool preservePosition)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    int savedFirstVis = 0;
    int savedXOff = 0;
    int savedLine = 0;
    int savedCol = 0;
    if (preservePosition) {
        savedFirstVis = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETFIRSTVISIBLELINE));
        savedXOff = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETXOFFSET));
        getCursorPosition(&savedLine, &savedCol);
    }

    m_filePath = QFileInfo(filePath).absoluteFilePath();
    setText(QString::fromUtf8(file.readAll()));
    setModified(false);

    QsciLexer *nextLexer = LtxLexerFactory::createForFile(m_filePath, this);
    QsciLexer *oldLexer = m_lexer;
    m_lexer = nextLexer;
    setLexer(m_lexer);
    if (oldLexer && oldLexer != m_lexer) {
        oldLexer->deleteLater();
    }

    if (auto *apis = qobject_cast<LtxCwlApis *>(m_lexer ? m_lexer->apis() : nullptr)) {
        apis->setProjectIndexer(m_projectIndexer);
    }

    applyDefaultSettings();
    scheduleViewportSpellcheck();
    recomputeWordCount();

    if (preservePosition && lines() > 0) {
        const int targetLine = qBound(0, savedLine, lines() - 1);
        const int lineLenBytes = text(targetLine).toUtf8().size();
        setCursorPosition(targetLine, qBound(0, savedCol, lineLenBytes));
        SendScintilla(QsciScintillaBase::SCI_SETFIRSTVISIBLELINE,
            qBound(0, savedFirstVis, lines() - 1));
        SendScintilla(QsciScintillaBase::SCI_SETXOFFSET, savedXOff);
    }

    return true;
}

/*!
    Reloads font, indentation, wrapping, margins, folding, brace matching,
    line ending, autocompletion, hover dwell, spellcheck, touch long-press, and
    color scheme settings from QSettings.
*/
void LtxEditor::applyDefaultSettings()
{
    DEF_SETTINGS;
    const QFont sysFixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    const int sysPt = qMax(9, sysFixed.pointSize());
    QFont editorFont(
        GET_SETTINGS_WITH("Editor/FontFamily", QString, sysFixed.family()),
        GET_SETTINGS_WITH("Editor/FontSize", int, sysPt));

    const bool wrap = GET_SETTINGS_WITH("Editor/WordWrap", bool, true);
    const bool lineNums = GET_SETTINGS_WITH("Editor/LineNumbers", bool, true);
    const bool ws = GET_SETTINGS_WITH("Editor/Whitespace", bool, false);
    const bool guides = GET_SETTINGS_WITH("Editor/IndentGuides", bool, true);
    const bool spellcheck = GET_SETTINGS_WITH("Tools/InlineSpellcheck", bool, true);

    setTabWidth(GET_SETTINGS_WITH("Editor/TabWidth", int, 4));
    setIndentationsUseTabs(GET_SETTINGS_WITH("Editor/UseTabs", bool, false));
    setAutoIndent(GET_SETTINGS_WITH("Editor/AutoIndent", bool, true));
    setCaretLineVisible(GET_SETTINGS_WITH("Editor/CaretLineVisible", bool, true));

    const int braceMode = GET_SETTINGS_WITH("Editor/BraceMatch", int, 2);
    setBraceMatching(braceMode == 0 ? NoBraceMatch : (braceMode == 1 ? StrictBraceMatch : SloppyBraceMatch));

    const int foldMode = GET_SETTINGS_WITH("Editor/FoldStyle", int, 1);
    setFolding(foldMode == 0 ? NoFoldStyle
        : (foldMode == 2 ? CircledTreeFoldStyle
            : (foldMode == 3 ? BoxedTreeFoldStyle : PlainFoldStyle)));

    const int edgeCol = GET_SETTINGS_WITH("Editor/EdgeColumn", int, 0);
    setEdgeMode(edgeCol > 0 ? EdgeLine : EdgeNone);
    if (edgeCol > 0) {
        setEdgeColumn(edgeCol);
    }

    const int eolMode = GET_SETTINGS_WITH("Editor/EolMode", int, 0);
    if (eolMode == 1) setEolMode(EolUnix);
    else if (eolMode == 2) setEolMode(EolWindows);

    const bool acEnabled = GET_SETTINGS_WITH("Editor/AutoCompleteEnabled", bool, true);
    setAutoCompletionSource(acEnabled ? AcsAPIs : AcsNone);
    setAutoCompletionThreshold(GET_SETTINGS_WITH("Editor/AutoCompleteThreshold", int, 2));
    setAutoCompletionCaseSensitivity(GET_SETTINGS_WITH("Editor/AutoCompleteCaseSensitive", bool, false));

    SendScintilla(QsciScintillaBase::SCI_SETMOUSEDWELLTIME,
        GET_SETTINGS_WITH("Editor/HoverDwellMs", int, 450));

    if (m_spellTimer) {
        m_spellTimer->setInterval(GET_SETTINGS_WITH("Tools/SpellcheckDebounceMs", int, 300));
    }

    if (m_longPressTimer) {
        m_longPressTimer->setInterval(GET_SETTINGS_WITH("Input/TouchLongPressMs", int, 550));
    }

    setWrapMode(wrap ? WrapWord : WrapNone);
    setMarginLineNumbers(0, lineNums);
    setMarginWidth(0, lineNums ? QStringLiteral("00000") : QString());
    setWhitespaceVisibility(ws ? WsVisible : WsInvisible);
    setIndentationGuides(guides);
    setInlineSpellcheckEnabled(spellcheck);

    applyColorScheme(LtxColorScheme::effectiveScheme());

    setFont(editorFont);
    setMarginsFont(editorFont);
    if (m_lexer) {
        m_lexer->setDefaultFont(editorFont);
        for (int s = 0; s < 128; ++s) {
            if (!m_lexer->description(s).isEmpty()) {
                QFont sf = m_lexer->defaultFont(s);
                sf.setFamily(editorFont.family());
                sf.setPointSize(editorFont.pointSize());
                m_lexer->setFont(sf, s);
            }
        }
    }
}

/*!
    Toggles the fold state of the line containing the caret.
*/
void LtxEditor::foldHere()
{
    int line = 0, col = 0;
    getCursorPosition(&line, &col);
    foldLine(line);
}

/*!
    Collapses all foldable regions in the document.
*/
void LtxEditor::foldAllLines()
{
    foldAll(true);
}

/*!
    Expands all foldable regions in the document.
*/
void LtxEditor::expandAllLines()
{
    foldAll(false);
}

/*!
    Returns the absolute file path associated with the editor buffer.
*/
const QString &LtxEditor::filePath() const
{
    return m_filePath;
}

/*!
    Sets the editor's associated file path to \a filePath.
*/
void LtxEditor::setFilePath(const QString &filePath)
{
    m_filePath = filePath;
}

/*!
    Applies \a scheme to the active lexer, editor surface, margins, folding
    markers, link indicators, hover popup, and diagnostic annotations.
*/
void LtxEditor::applyColorScheme(const LtxColorScheme &scheme)
{
    if (m_lexer) {
        LtxLexerFactory::applyColorScheme(m_lexer, scheme);
    }

    setColor(scheme.styleDefault);
    setPaper(scheme.paper);
    setCaretForegroundColor(scheme.caret);
    setCaretLineBackgroundColor(scheme.caretLine);
    setMarginsForegroundColor(scheme.marginFg);
    setMarginsBackgroundColor(scheme.marginBg);
    setFoldMarginColors(scheme.foldMarginBg, scheme.foldMarginBg);
    setIndentationGuidesForegroundColor(scheme.indentGuide);
    setIndentationGuidesBackgroundColor(scheme.paper);
    setWhitespaceForegroundColor(scheme.indentGuide);
    setSelectionForegroundColor(scheme.selectionFg);
    setSelectionBackgroundColor(scheme.selectionBg);
    setMatchedBraceForegroundColor(scheme.matchedBraceFg);
    setMatchedBraceBackgroundColor(scheme.matchedBraceBg);

    static constexpr int foldMarkers[] = {
        QsciScintillaBase::SC_MARKNUM_FOLDEREND,
        QsciScintillaBase::SC_MARKNUM_FOLDEROPENMID,
        QsciScintillaBase::SC_MARKNUM_FOLDERMIDTAIL,
        QsciScintillaBase::SC_MARKNUM_FOLDERTAIL,
        QsciScintillaBase::SC_MARKNUM_FOLDERSUB,
        QsciScintillaBase::SC_MARKNUM_FOLDER,
        QsciScintillaBase::SC_MARKNUM_FOLDEROPEN
    };

    for (int marker : foldMarkers) {
        SendScintilla(QsciScintillaBase::SCI_MARKERSETFORE, marker, scheme.foldMarginBg);
        SendScintilla(QsciScintillaBase::SCI_MARKERSETBACK, marker, scheme.marginFg);
    }

    const QColor linkColor = (scheme.paper.lightness() < 128)
        ? QColor(QStringLiteral("#64B5F6"))
        : QColor(QStringLiteral("#1565C0"));
    SendScintilla(QsciScintillaBase::SCI_INDICSETFORE, kLinkIndicator, linkColor);
    SendScintilla(QsciScintillaBase::SCI_INDICSETFORE, kLinkTextIndicator, linkColor);

    m_scheme = scheme;
    if (m_hoverPopup) {
        m_hoverPopup->setStyleSheet(
            QStringLiteral("QLabel {"
                "  background-color: %1;"
                "  color: %2;"
                "  border: 1px solid %3;"
                "  border-radius: 6px;"
                "  padding: 8px 10px;"
                "}").arg(scheme.caretLine.name(),
                scheme.styleDefault.name(),
                scheme.indentGuide.name())
        );
    }

    const QColor errColor(0xE5, 0x39, 0x35);
    const QColor warnColor(0xFB, 0x8C, 0x00);

    setMarkerForegroundColor(Qt::white, m_errorMarker);
    setMarkerBackgroundColor(errColor, m_errorMarker);
    setMarkerForegroundColor(Qt::white, m_warningMarker);
    setMarkerBackgroundColor(warnColor, m_warningMarker);

    const bool isDark = scheme.paper.lightness() < 128;
    const QColor errBg = isDark ? QColor(0x4A, 0x1E, 0x1E) : QColor(0xFD, 0xEC, 0xEA);
    const QColor warnBg = isDark ? QColor(0x47, 0x32, 0x12) : QColor(0xFF, 0xF4, 0xE5);

    SendScintilla(QsciScintillaBase::SCI_STYLESETFORE, kErrorAnnotationStyle, errColor);
    SendScintilla(QsciScintillaBase::SCI_STYLESETBACK, kErrorAnnotationStyle, errBg);
    SendScintilla(QsciScintillaBase::SCI_STYLESETFORE, kWarningAnnotationStyle, warnColor);
    SendScintilla(QsciScintillaBase::SCI_STYLESETBACK, kWarningAnnotationStyle, warnBg);
}

/*!
    Returns \c true if the current file path has a TeX extension (\c .tex,
    \c .ltx, \c .sty, \c .cls, or \c .dtx); otherwise returns \c false.
*/
bool LtxEditor::isTexFile() const
{
    if (m_filePath.isEmpty()) {
        return false;
    }

    const QString ext = QFileInfo(m_filePath).suffix().toLower();
    return ext == QLatin1String("tex")
        || ext == QLatin1String("ltx")
        || ext == QLatin1String("sty")
        || ext == QLatin1String("cls")
        || ext == QLatin1String("dtx");
}

/*!
    Enables or disables inline spellcheck squiggle indicators according to
    \a enabled. Disabling immediately clears existing indicators.
*/
void LtxEditor::setInlineSpellcheckEnabled(bool enabled)
{
    m_inlineSpellcheck = enabled;
    if (!enabled) {
        SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kSpellIndicator);
        SendScintilla(QsciScintillaBase::SCI_INDICATORCLEARRANGE, 0, length());
    } else {
        scheduleViewportSpellcheck();
    }
}

/*!
    Returns \c true if inline spellchecking is enabled; otherwise returns
    \c false.
*/
bool LtxEditor::isInlineSpellcheckEnabled() const
{
    return m_inlineSpellcheck;
}

/*!
    Restarts the debounced viewport spellcheck timer if inline spellchecking is
    enabled and a dictionary is loaded.
*/
void LtxEditor::scheduleViewportSpellcheck()
{
    if (m_inlineSpellcheck && m_spellTimer && LtxSpellChecker::instance().isLoaded()) {
        m_spellTimer->start();
    }
}

/*!
    Attaches \a indexer for navigation links, hover previews, and \c \\ref /
    \c \\cite autocompletion.
*/
void LtxEditor::setProjectIndexer(LtxProjectIndexer *indexer)
{
    m_projectIndexer = indexer;
    if (auto *apis = qobject_cast<LtxCwlApis *>(m_lexer ? m_lexer->apis() : nullptr)) {
        apis->setProjectIndexer(indexer);
    }
}

void LtxEditor::runViewportSpellcheck()
{
    if (!m_inlineSpellcheck || !LtxSpellChecker::instance().isLoaded() || length() == 0) {
        return;
    }

    const int firstVis = SendScintilla(QsciScintillaBase::SCI_GETFIRSTVISIBLELINE);
    const int visCount = SendScintilla(QsciScintillaBase::SCI_LINESONSCREEN);
    const int firstDoc = SendScintilla(QsciScintillaBase::SCI_DOCLINEFROMVISIBLE, firstVis);
    const int lastDoc = SendScintilla(QsciScintillaBase::SCI_DOCLINEFROMVISIBLE, firstVis + visCount);

    const int startLine = qMax(0, firstDoc - 15);
    const int endLine = qMin(lines() - 1, lastDoc + 15);

    const int startPos = SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, startLine);
    const int endPos = SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, endLine);
    if (endPos <= startPos) {
        return;
    }

    const QVector<Misspelling> misses = scanSpellcheckRange(startPos, endPos);

    SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kSpellIndicator);
    SendScintilla(QsciScintillaBase::SCI_INDICATORCLEARRANGE, startPos, endPos - startPos);
    for (const Misspelling &m : misses) {
        SendScintilla(QsciScintillaBase::SCI_INDICATORFILLRANGE, m.startPos, m.endPos - m.startPos);
    }
}

/*!
    Scans UTF-8 byte offsets [\a startPos, \a endPos) for misspelled prose words
    using \l LtxSpellChecker.

    In TeX files, non-prose commands, math, verbatim, and URL tokens are
    skipped. Returns an empty vector for unsupported file types or when no
    dictionary is loaded.
*/
QVector<LtxEditor::Misspelling> LtxEditor::scanSpellcheckRange(int startPos, int endPos)
{
    QVector<Misspelling> out;
    if (endPos <= startPos || !LtxSpellChecker::instance().isLoaded()) {
        return out;
    }

    const QString ext = QFileInfo(m_filePath).suffix().toLower();
    if (!isTexFile() && ext != QLatin1String("txt") && ext != QLatin1String("md") && ext != QLatin1String("markdown")) {
        return out;
    }

    const bool tex = isTexFile();
    if (tex) {
        recolor(0, endPos);
    }

    const int len = endPos - startPos;
    QByteArray buf(len + 1, '\0');
    SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, startPos, endPos);
    SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, buf.data());
    buf.truncate(len);

    const LtxSpellChecker &speller = LtxSpellChecker::instance();

    int i = 0;
    bool skipNextBraceArg = false;

    while (i < len) {
        const int docPos = startPos + i;
        const int style = tex ? static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, docPos))
            : LtxLatexLexer::Default;

        if (tex && (style == LtxLatexLexer::Command || style == LtxLatexLexer::Environment
            || style == LtxLatexLexer::Sectioning || style == LtxLatexLexer::Reference)) {
            int cmdStart = i;
            while (i < len) {
                const int st = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, startPos + i));
                if (st != style) {
                    break;
                }

                ++i;
            }
            const QByteArray cmd = buf.mid(cmdStart, i - cmdStart);
            if (isNonProseCommand(cmd)) {
                skipNextBraceArg = true;
            }

            continue;
        }

        if (style != LtxLatexLexer::Default && style != LtxLatexLexer::Comment) {
            if (tex && style == LtxLatexLexer::Delimiter && buf.at(i) == '[') {
                int depth = 1;
                ++i;
                while (i < len && depth > 0) {
                    if (buf.at(i) == '[') ++depth;
                    else if (buf.at(i) == ']') --depth;
                    ++i;
                }

                continue;
            }

            if (tex && style == LtxLatexLexer::Delimiter && buf.at(i) == '{' && skipNextBraceArg) {
                int depth = 1;
                ++i;
                while (i < len && depth > 0) {
                    if (buf.at(i) == '{') ++depth;
                    else if (buf.at(i) == '}') --depth;
                    ++i;
                }

                skipNextBraceArg = false;
                continue;
            }

            ++i;
            continue;
        }

        skipNextBraceArg = false;
        const unsigned char c = static_cast<unsigned char>(buf.at(i));

        if ((c == 'h' || c == 'w')
            && (buf.mid(i, 7) == "http://" || buf.mid(i, 8) == "https://" || buf.mid(i, 4) == "www.")) {
            while (i < len && !QChar(buf.at(i)).isSpace() && buf.at(i) != '}' && buf.at(i) != ')') {
                ++i;
            }

            continue;
        }

        if (!isWordChar(c) || c == '\'') {
            ++i;
            continue;
        }

        const int wordStart = i;
        while (i < len) {
            const int st = tex ? static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, startPos + i))
                : LtxLatexLexer::Default;
            if (st != style) {
                break;
            }

            const unsigned char wc = static_cast<unsigned char>(buf.at(i));
            if (!isWordChar(wc)) {
                break;
            }

            ++i;
        }

        int wordEnd = i;
        while (wordEnd > wordStart && buf.at(wordEnd - 1) == '\'') {
            --wordEnd;
        }

        if (wordEnd <= wordStart) {
            continue;
        }

        if (i < len && buf.at(i) == '@') {
            while (i < len && !QChar(buf.at(i)).isSpace() && buf.at(i) != '}') {
                ++i;
            }

            continue;
        }

        const QString word = QString::fromUtf8(buf.mid(wordStart, wordEnd - wordStart));
        if (!speller.checkWord(word)) {
            out.append({startPos + wordStart, startPos + wordEnd, word});
        }
    }

    return out;
}

/*!
    \reimp
*/
void LtxEditor::contextMenuEvent(QContextMenuEvent *event)
{
    hideHoverPopup();
    QMenu *menu = createStandardContextMenu();

    const int pos = SendScintilla(QsciScintillaBase::SCI_POSITIONFROMPOINTCLOSE,
        event->pos().x(), event->pos().y());
    if (pos >= 0 && SendScintilla(QsciScintillaBase::SCI_INDICATORVALUEAT, kSpellIndicator, pos) != 0) {
        const int wordStart = SendScintilla(QsciScintillaBase::SCI_INDICATORSTART, kSpellIndicator, pos);
        const int wordEnd = SendScintilla(QsciScintillaBase::SCI_INDICATOREND, kSpellIndicator, pos);

        QByteArray raw(wordEnd - wordStart + 1, '\0');
        SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, wordStart, wordEnd);
        SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, raw.data());
        raw.truncate(wordEnd - wordStart);
        const QString word = QString::fromUtf8(raw);

        QAction *firstAction = menu->actions().isEmpty() ? nullptr : menu->actions().at(0);
        const QStringList suggestions = LtxSpellChecker::instance().suggest(word);

        if (suggestions.isEmpty()) {
            QAction *noSug = new QAction(tr("(No spelling suggestions)"), menu);
            noSug->setEnabled(false);
            menu->insertAction(firstAction, noSug);
        } else {
            const int limit = qMin(6, suggestions.size());
            for (int s = 0; s < limit; ++s) {
                const QString sug = suggestions.at(s);
                QAction *act = new QAction(sug, menu);
                QFont f = act->font();
                f.setBold(true);
                act->setFont(f);

                connect(act, &QAction::triggered, this, [this, wordStart, wordEnd, sug]() {
                    beginUndoAction();
                    const QByteArray utf8 = sug.toUtf8();
                    SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, wordStart, wordEnd);
                    SendScintilla(QsciScintillaBase::SCI_REPLACETARGET, utf8.size(), utf8.constData());
                    endUndoAction();
                    scheduleViewportSpellcheck();
                });

                menu->insertAction(firstAction, act);
            }
        }

        menu->insertSeparator(firstAction);

        QAction *addDictAct = new QAction(tr("Add \"%1\" to Dictionary").arg(word), menu);
        connect(addDictAct, &QAction::triggered, this, [word]() {
            LtxSpellChecker::instance().addToUserDictionary(word);
        });

        menu->insertAction(firstAction, addDictAct);

        QAction *ignoreAct = new QAction(tr("Ignore \"%1\"").arg(word), menu);
        connect(ignoreAct, &QAction::triggered, this, [word]() {
            LtxSpellChecker::instance().ignoreWord(word);
        });

        menu->insertAction(firstAction, ignoreAct);
        menu->insertSeparator(firstAction);
    }

    menu->exec(event->globalPos());
    delete menu;
}

/*!
    \reimp
*/
void LtxEditor::keyPressEvent(QKeyEvent *event)
{
    hideHoverPopup();

    if (event->key() == Qt::Key_F1 && (event->modifiers() & Qt::ControlModifier)) {
        event->accept();
        showQuickHelpAtCaret();
        return;
    }

    if (SendScintilla(QsciScintillaBase::SCI_AUTOCACTIVE) != 0) {
        QsciScintilla::keyPressEvent(event);
        return;
    }

    const bool isRectOrMulti =
        (SendScintilla(QsciScintillaBase::SCI_GETSELECTIONS) > 1)
        || (SendScintilla(QsciScintillaBase::SCI_SELECTIONISRECTANGLE) != 0);

    if (!isRectOrMulti) {
        DEF_SETTINGS;
        const bool autoPair = GET_SETTINGS_WITH("Editor/AutoPair", bool, true);
        const bool autoBeginEnd = GET_SETTINGS_WITH("Editor/AutoBeginEnd", bool, true);

        if (autoPair && toSelectionWrap(event)) return;
        if (autoPair && toSmartBackspace(event)) return;
        if (autoPair && toSmartDelete(event)) return;
        if (autoBeginEnd && toAutoBeginEndOnEnter(event)) return;
        if (autoPair && toAutoIndentOnEnter(event)) return;
        if (autoPair && toAutoPair(event)) return;
    }

    if (event->key() == Qt::Key_Space && (event->modifiers() & Qt::ControlModifier)) {
        event->accept();
        autoCompleteFromAPIs();
        return;
    }

    if (m_showTouchHandles) {
        m_showTouchHandles = false;
        viewport()->update();
    }

    QsciScintilla::keyPressEvent(event);
    if (event->text() == QLatin1String(",")) {
        QTimer::singleShot(0, this, &LtxEditor::triggerCompletionIfInRefOrCite);
    }
}

char LtxEditor::byteAt(int pos) const
{
    if (pos < 0 || pos >= length()) {
        return '\0';
    }

    return static_cast<char>(SendScintilla(QsciScintillaBase::SCI_GETCHARAT, pos));
}

int LtxEditor::currentPos() const
{
    return static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
}

bool LtxEditor::toSelectionWrap(QKeyEvent *event)
{
    if (!hasSelectedText() || (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
        return false;
    }

    const QString text = event->text();
    if (text.size() != 1 || text.at(0).unicode() >= 128) {
        return false;
    }

    const char open = static_cast<char>(text.at(0).toLatin1());
    const char close = matchingClose(open, isTexFile());
    if (close == '\0') {
        return false;
    }

    int start = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));
    int end = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));
    if (start > end) {
        qSwap(start, end);
    }

    const char openStr[2] = {open, '\0'};
    const char closeStr[2] = {close, '\0'};

    event->accept();
    beginUndoAction();
    SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, end, closeStr);
    SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, start, openStr);
    SendScintilla(QsciScintillaBase::SCI_SETSEL, start + 1, end + 1);
    endUndoAction();
    return true;
}

bool LtxEditor::toSmartBackspace(QKeyEvent *event)
{
    if (event->key() != Qt::Key_Backspace || hasSelectedText()) {
        return false;
    }

    const int pos = currentPos();
    if (pos <= 0 || pos >= length()) {
        return false;
    }

    const char left = byteAt(pos - 1);
    const char right = byteAt(pos);
    const char expected = matchingClose(left, isTexFile());
    if (expected != '\0' && expected == right) {
        event->accept();
        beginUndoAction();
        SendScintilla(QsciScintillaBase::SCI_DELETERANGE, pos - 1, 2);
        endUndoAction();
        return true;
    }

    return false;
}

bool LtxEditor::toSmartDelete(QKeyEvent *event)
{
    if (event->key() != Qt::Key_Delete || hasSelectedText()) {
        return false;
    }

    const int pos = currentPos();
    if (pos < 0 || pos >= length() - 1) {
        return false;
    }

    const char left = byteAt(pos);
    const char right = byteAt(pos + 1);
    const char expected = matchingClose(left, isTexFile());
    if (expected != '\0' && expected == right) {
        event->accept();
        beginUndoAction();
        SendScintilla(QsciScintillaBase::SCI_DELETERANGE, pos, 2);
        endUndoAction();
        return true;
    }

    return false;
}

bool LtxEditor::toAutoBeginEndOnEnter(QKeyEvent *event)
{
    if (!isTexFile() || hasSelectedText()) {
        return false;
    }

    if (event->key() != Qt::Key_Return && event->key() != Qt::Key_Enter) {
        return false;
    }

    if (event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier)) {
        return false;
    }

    const int pos = currentPos();
    const int line = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_LINEFROMPOSITION, pos));
    const int lineStart = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, line));
    const int lineEnd = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, line));

    for (int p = pos; p < lineEnd; ++p) {
        const char c = byteAt(p);
        if (c != ' ' && c != '\t') {
            return false;
        }
    }

    const int beforeLen = pos - lineStart;
    if (beforeLen < 8) {
        return false;
    }

    QByteArray lineBefore(beforeLen + 1, '\0');
    SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, lineStart, pos);
    SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, lineBefore.data());
    lineBefore.truncate(beforeLen);

    const int beginIdx = lineBefore.lastIndexOf("\\begin{");
    if (beginIdx < 0) {
        return false;
    }

    const int nameStart = beginIdx + 7;
    const int nameEnd = lineBefore.indexOf('}', nameStart);
    if (nameEnd <= nameStart) {
        return false;
    }

    const QByteArray envName = lineBefore.mid(nameStart, nameEnd - nameStart).trimmed();
    if (envName.isEmpty() || envName.contains('{') || envName.contains('}')) {
        return false;
    }

    int tail = nameEnd + 1;
    while (tail < beforeLen) {
        const char c = lineBefore.at(tail);
        if (c == ' ' || c == '\t') {
            ++tail;
        } else if (c == '[' || c == '{') {
            const char closeCh = (c == '[') ? ']' : '}';
            int depth = 1;
            ++tail;
            while (tail < beforeLen && depth > 0) {
                if (lineBefore.at(tail) == c) ++depth;
                else if (lineBefore.at(tail) == closeCh) --depth;
                ++tail;
            }

            if (depth != 0) {
                return false;
            }
        } else {
            return false;
        }
    }

    const QByteArray beginTag = "\\begin{" + envName + "}";
    const QByteArray endTag = "\\end{" + envName + "}";
    const int scanEndLine = qMin(lines() - 1, line + 200);
    const int scanEndPos = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, scanEndLine));
    if (scanEndPos > pos) {
        const int scanLen = scanEndPos - pos;
        QByteArray ahead(scanLen + 1, '\0');
        SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, pos, scanEndPos);
        SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, ahead.data());
        ahead.truncate(scanLen);

        int depth = 1;
        int idx = 0;
        while (idx < scanLen && depth > 0) {
            const int nextBegin = ahead.indexOf(beginTag, idx);
            const int nextEnd = ahead.indexOf(endTag, idx);
            if (nextEnd < 0) {
                break;
            }

            if (nextBegin >= 0 && nextBegin < nextEnd) {
                ++depth;
                idx = nextBegin + beginTag.size();
            } else {
                --depth;
                idx = nextEnd + endTag.size();
            }
        }

        if (depth == 0) {
            return false;
        }
    }

    const int baseIndent = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEINDENTATION, line));
    const int indentSize = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETINDENT)));

    event->accept();
    beginUndoAction();
    SendScintilla(QsciScintillaBase::SCI_NEWLINE);
    SendScintilla(QsciScintillaBase::SCI_NEWLINE);

    const int innerLine = line + 1;
    const int closeLine = line + 2;
    SendScintilla(QsciScintillaBase::SCI_SETLINEINDENTATION, innerLine, baseIndent + indentSize);
    SendScintilla(QsciScintillaBase::SCI_SETLINEINDENTATION, closeLine, baseIndent);

    const int closeEndPos = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, closeLine));
    SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, closeEndPos, endTag.constData());

    const int targetPos = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEINDENTPOSITION, innerLine));
    SendScintilla(QsciScintillaBase::SCI_GOTOPOS, targetPos);
    endUndoAction();
    return true;
}

bool LtxEditor::toAutoIndentOnEnter(QKeyEvent *event)
{
    if (hasSelectedText() || (event->key() != Qt::Key_Return && event->key() != Qt::Key_Enter)) {
        return false;
    }

    const int pos = currentPos();
    if (pos <= 0 || pos >= length()) {
        return false;
    }

    const char left = byteAt(pos - 1);
    const char right = byteAt(pos);
    if (!((left == '{' && right == '}') || (left == '[' && right == ']') || (left == '(' && right == ')'))) {
        return false;
    }

    const int line = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_LINEFROMPOSITION, pos));
    const int baseIndent = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEINDENTATION, line));
    const int indentSize = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETINDENT)));

    event->accept();
    beginUndoAction();
    SendScintilla(QsciScintillaBase::SCI_NEWLINE);
    SendScintilla(QsciScintillaBase::SCI_NEWLINE);
    const int innerLine = line + 1;
    const int closeLine = line + 2;
    SendScintilla(QsciScintillaBase::SCI_SETLINEINDENTATION, innerLine, baseIndent + indentSize);
    SendScintilla(QsciScintillaBase::SCI_SETLINEINDENTATION, closeLine, baseIndent);
    const int targetPos = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEINDENTPOSITION, innerLine));
    SendScintilla(QsciScintillaBase::SCI_GOTOPOS, targetPos);
    endUndoAction();
    return true;
}

bool LtxEditor::toAutoPair(QKeyEvent *event)
{
    if (hasSelectedText() || (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
        return false;
    }

    const QString text = event->text();
    if (text.size() != 1 || text.at(0).unicode() >= 128) {
        return false;
    }

    const char ch = static_cast<char>(text.at(0).toLatin1());
    const bool tex = isTexFile();
    const int pos = currentPos();
    const char next = byteAt(pos);
    const char prev = byteAt(pos - 1);

    if (prev == '\\') {
        return false;
    }

    if (tex && ch == '$' && prev == '$' && next == '$') {
        event->accept();
        beginUndoAction();
        SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, "$$");
        SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
        endUndoAction();
        return true;
    }

    if (isClosingDelimiter(ch, tex) && next == ch) {
        if (ch != '"' && ch != '$') {
            event->accept();
            SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
            return true;
        }

        if (ch == '"' || (ch == '$' && prev != '$')) {
            event->accept();
            SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
            return true;
        }
    }

    const char close = matchingClose(ch, tex);
    if (close == '\0' || !canAutoCloseBefore(next)) {
        return false;
    }

    const char pair[3] = {ch, close, '\0'};
    event->accept();
    beginUndoAction();
    SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, pair);
    SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
    endUndoAction();
    if (ch == '{') {
        QTimer::singleShot(0, this, &LtxEditor::triggerCompletionIfInRefOrCite);
    }

    return true;
}

void LtxEditor::hideHoverPopup()
{
    m_hoverTokenStart = -1;
    m_hoverTokenEnd = -1;
    m_hoverAnchorPos = QPoint();
    if (m_hoverPopup && m_hoverPopup->isVisible()) {
        m_hoverPopup->hide();
    }
}

void LtxEditor::onDwellEnd(int pos, int x, int y)
{
    Q_UNUSED(pos);
    Q_UNUSED(x);
    Q_UNUSED(y);
    hideHoverPopup();
}

void LtxEditor::showHoverPopup(const QString &html, int x, int y)
{
    if (!m_hoverPopup || html.isEmpty()) {
        return;
    }

    m_hoverAnchorPos = QPoint(x, y);
    m_hoverPopup->setText(html);
    m_hoverPopup->adjustSize();

    QPoint globalPos = viewport()->mapToGlobal(QPoint(x, y));
    globalPos += QPoint(12, 18);

    if (QScreen *screen = QGuiApplication::screenAt(globalPos)) {
        const QRect avail = screen->availableGeometry();
        const QSize sz = m_hoverPopup->sizeHint();
        if (globalPos.x() + sz.width() > avail.right()) {
            globalPos.setX(qMax(avail.left(), avail.right() - sz.width() - 8));
        }

        if (globalPos.y() + sz.height() > avail.bottom()) {
            globalPos.setY(qMax(avail.top(), globalPos.y() - sz.height() - 28));
        }
    }

    m_hoverPopup->move(globalPos);
    m_hoverPopup->show();
}

void LtxEditor::onDwellStart(int pos, int x, int y)
{
    DEF_SETTINGS;
    if (!GET_SETTINGS_WITH("Editor/HoverDocsEnabled", bool, true)) {
        return;
    }

    hideHoverPopup();

    if (!isTexFile() || pos < 0 || !m_hoverPopup) {
        return;
    }

    // no dwell popups when the cursor isnt currently inside the viewport
    if (!viewport()->rect().contains(viewport()->mapFromGlobal(QCursor::pos()))) {
        return;
    }

    if (m_projectIndexer) {
        LinkTargetType type = LinkTargetType::None;
        QString key;
        QString cmd;
        int tokStart = -1;
        int tokEnd = -1;
        if (resolveNavigableKeyAtPos(pos, type, key, &tokStart, &tokEnd, &cmd)) {
            if (type == LinkTargetType::LabelRef && m_projectIndexer->hasLabel(key)) {
                const LtxLabelEntry entry = m_projectIndexer->findLabel(key);
                const QString fileName = QFileInfo(entry.filePath).fileName();
                QString html = QStringLiteral("<b>Label:</b> <code>%1</code><br>"
                    "<i>Defined at %2:%3</i>")
                    .arg(key.toHtmlEscaped(),
                        fileName.toHtmlEscaped())
                    .arg(entry.line + 1);
                if (!entry.context.isEmpty()) {
                    html += QStringLiteral("<br><br>%1").arg(entry.context.toHtmlEscaped());
                }

                m_hoverTokenStart = tokStart;
                m_hoverTokenEnd = tokEnd;
                showHoverPopup(html, x, y);
                return;
            }

            if (type == LinkTargetType::FileLink) {
                const QString targetPath = resolveFileLinkPath(cmd, key);
                if (!targetPath.isEmpty()) {
                    const QString root = m_projectIndexer->rootPath();
                    const QString displayPath = (!root.isEmpty())
                        ? QDir(root).relativeFilePath(targetPath)
                        : QFileInfo(targetPath).fileName();
                    const QString html = QStringLiteral("<b>File:</b> <code>%1</code><br>"
                        "<i>Ctrl+Click to open</i>")
                        .arg(displayPath.toHtmlEscaped());
                    m_hoverTokenStart = tokStart;
                    m_hoverTokenEnd = tokEnd;
                    showHoverPopup(html, x, y);
                    return;
                }
            }

            if (type == LinkTargetType::BibCite && m_projectIndexer->hasBibEntry(key)) {
                const LtxBibEntry entry = m_projectIndexer->findBibEntry(key);
                const QString fileName = QFileInfo(entry.filePath).fileName();
                QString html = QStringLiteral("<b>@%1{%2}</b> <i>(%3:%4)</i>")
                    .arg(entry.entryType.toHtmlEscaped(),
                        entry.key.toHtmlEscaped(),
                        fileName.toHtmlEscaped())
                    .arg(entry.line + 1);
                if (!entry.title.isEmpty()) {
                    html += QStringLiteral("<br><b>Title:</b> %1").arg(entry.title.toHtmlEscaped());
                }

                if (!entry.author.isEmpty()) {
                    html += QStringLiteral("<br><b>Author:</b> %1").arg(entry.author.toHtmlEscaped());
                }

                if (!entry.venue.isEmpty() || !entry.year.isEmpty()) {
                    html += QStringLiteral("<br><b>Published:</b> %1 %2")
                    .arg(entry.venue.toHtmlEscaped(), entry.year.toHtmlEscaped());
                }

                m_hoverTokenStart = tokStart;
                m_hoverTokenEnd = tokEnd;
                showHoverPopup(html, x, y);
                return;
            }
        }
    }

    int style = 0;
    int tokStart = -1;
    int tokEnd = -1;
    const QString token = extractTokenAt(pos, style, &tokStart, &tokEnd);
    if (token.isEmpty()) {
        return;
    }

    const QString html = buildHoverHtml(token, style);
    if (!html.isEmpty()) {
        m_hoverTokenStart = tokStart;
        m_hoverTokenEnd = tokEnd;
        showHoverPopup(html, x, y);
    }
}

QString LtxEditor::extractTokenAt(int pos, int &outStyle, int *outStartPos, int *outEndPos) const
{
    if (outStartPos) *outStartPos = -1;
    if (outEndPos) *outEndPos = -1;

    outStyle = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, pos));
    if (outStyle != LtxLatexLexer::Command
        && outStyle != LtxLatexLexer::Sectioning
        && outStyle != LtxLatexLexer::Environment
        && outStyle != LtxLatexLexer::Reference
        && outStyle != LtxLatexLexer::MathError) {
        return QString();
    }

    const int docLen = length();
    int start = pos;
    while (start > 0) {
        const int st = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, start - 1));
        if (st != outStyle) {
            break;
        }

        --start;
    }

    int end = pos + 1;
    while (end < docLen) {
        const int st = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, end));
        if (st != outStyle) {
            break;
        }

        ++end;
    }

    if (end <= start) {
        return QString();
    }

    if (outStartPos) *outStartPos = start;
    if (outEndPos) *outEndPos = end;

    QByteArray raw(end - start + 1, '\0');
    SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, start, end);
    SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, raw.data());
    raw.truncate(end - start);
    return QString::fromUtf8(raw).trimmed();
}

QString LtxEditor::buildHoverHtml(const QString &token, int style) const
{
    const LtxCwlDatabase &db = LtxCwlDatabase::instance();

    if (style == LtxLatexLexer::Environment && !token.startsWith(QLatin1Char('\\'))) {
        return QStringLiteral("<div style='font-family:monospace;color:%1;'><b>Environment:</b> %2</div>")
        .arg(m_scheme.styleEnvironment.name(), token.toHtmlEscaped());
    }

    if (!token.startsWith(QLatin1Char('\\'))) {
        return QString();
    }

    const QStringList sigs = db.commandSignatures(token);
    const QStringList pkgs = db.commandPackages(token);
    const QString doc = db.commandDoc(token);
    const LtxCwlDatabase::ScopeFlags scope = db.commandScope(token.toUtf8());

    if (sigs.isEmpty() && pkgs.isEmpty() && doc.isEmpty()) {
        return QString();
    }

    QString html;
    if (!sigs.isEmpty()) {
        html += QStringLiteral("<div style='font-family:monospace;font-weight:bold;color:%1;'>")
        .arg(m_scheme.styleCommand.name());
        const int limit = qMin(4, sigs.size());
        for (int i = 0; i < limit; ++i) {
            if (i > 0) html += QStringLiteral("<br>");
            html += sigs.at(i).toHtmlEscaped();
        }

        if (sigs.size() > limit) {
            html += QStringLiteral("<br><span style='color:%1;'>+%2 more</span>")
            .arg(m_scheme.marginFg.name())
                .arg(sigs.size() - limit);
        }

        html += QStringLiteral("</div>");
    }

    QStringList meta;
    if (scope == LtxCwlDatabase::ScopeMath) {
        meta << tr("Math mode");
    } else if (scope == LtxCwlDatabase::ScopeText) {
        meta << tr("Text mode");
    }

    if (!pkgs.isEmpty()) {
        const int pkgLimit = qMin(4, pkgs.size());
        QString pkgText = pkgs.mid(0, pkgLimit).join(QStringLiteral(", "));
        if (pkgs.size() > pkgLimit) {
            pkgText += QStringLiteral(" (+%1)").arg(pkgs.size() - pkgLimit);
        }

        meta << tr("Packages: %1").arg(pkgText.toHtmlEscaped());
    }

    if (!meta.isEmpty()) {
        html += QStringLiteral("<div style='font-size:small;color:%1;margin-top:3px;'>%2</div>")
        .arg(m_scheme.marginFg.name(), meta.join(QStringLiteral(" &bull; ")));
    }

    if (!doc.isEmpty()) {
        html += QStringLiteral("<div style='margin-top:5px;'>%1</div>").arg(doc);
    }

    return html;
}

void LtxEditor::triggerCompletionIfInRefOrCite()
{
    if (!m_projectIndexer || !isTexFile())
        return;

    int line = 0;
    int byteCol = 0;
    getCursorPosition(&line, &byteCol);
    const QString lineText = text(line);
    const QByteArray utf8 = lineText.toUtf8();
    const int charCol = QString::fromUtf8(utf8.left(qBound(0, byteCol, utf8.size()))).length();
    const QString before = lineText.left(charCol);

    int brace = before.lastIndexOf(QLatin1Char('{'));
    if (brace < 0)
        return;
    if (before.indexOf(QLatin1Char('}'), brace) >= 0)
        return;

    int p = brace - 1;
    while (p >= 0 && before.at(p).isSpace())
        --p;
    while (p >= 0 && before.at(p) == QLatin1Char(']')) {
        int d = 1;
        --p;
        while (p >= 0 && d > 0) {
            if (before.at(p) == QLatin1Char(']'))
                ++d;
            else if (before.at(p) == QLatin1Char('['))
                --d;
            --p;
        }

        while (p >= 0 && before.at(p).isSpace())
            --p;
    }

    if (p >= 0 && before.at(p) == QLatin1Char('*'))
        --p;

    const int nameEnd = p + 1;
    while (p >= 0 && before.at(p).isLetter())
        --p;
    if (p < 0 || before.at(p) != QLatin1Char('\\'))
        return;

    const QString cmd = before.mid(p + 1, nameEnd - (p + 1));
    if (cmd.endsWith(QLatin1String("ref"), Qt::CaseInsensitive)
        || cmd.contains(QLatin1String("cite"), Qt::CaseInsensitive)) {
        autoCompleteFromAPIs();
    }
}

bool LtxEditor::resolveNavigableKeyAtPos(int pos, LinkTargetType &outType, QString &outKey, int *outStartPos,
    int *outEndPos, QString *outCmd) const
{
    outType = LinkTargetType::None;
    outKey.clear();
    if (outStartPos) *outStartPos = -1;
    if (outEndPos) *outEndPos = -1;
    if (outCmd) outCmd->clear();

    if (pos < 0 || !isTexFile()) {
        return false;
    }

    int line = 0;
    int byteCol = 0;
    lineIndexFromPosition(pos, &line, &byteCol);
    const QString lineText = text(line);
    const QByteArray utf8 = lineText.toUtf8();
    const int charCol = QString::fromUtf8(utf8.left(qBound(0, byteCol, utf8.size()))).length();
    if (charCol < 0 || charCol >= lineText.size()) {
        return false;
    }

    int openBrace = -1;
    int depth = 0;
    for (int i = charCol; i >= 0; --i) {
        QChar ch = lineText.at(i);
        if (ch == QLatin1Char('}') && i != charCol) {
            ++depth;
        } else if (ch == QLatin1Char('{')) {
            if (depth == 0) {
                openBrace = i;
                break;
            }

            --depth;
        }
    }

    if (openBrace < 0) {
        return false;
    }

    int closeBrace = -1;
    depth = 1;
    for (int i = openBrace + 1; i < lineText.size(); ++i) {
        QChar ch = lineText.at(i);
        if (ch == QLatin1Char('{')) {
            ++depth;
        } else if (ch == QLatin1Char('}')) {
            --depth;
            if (depth == 0) {
                closeBrace = i;
                break;
            }
        }
    }

    if (closeBrace < 0 || charCol <= openBrace || charCol >= closeBrace) {
        return false;
    }

    int keyStart = charCol;
    while (keyStart > openBrace + 1 && lineText.at(keyStart - 1) != QLatin1Char(',')) {
        --keyStart;
    }

    int keyEnd = charCol;
    while (keyEnd < closeBrace && lineText.at(keyEnd) != QLatin1Char(',')) {
        ++keyEnd;
    }

    while (keyStart < keyEnd && lineText.at(keyStart).isSpace()) {
        ++keyStart;
    }

    while (keyEnd > keyStart && lineText.at(keyEnd - 1).isSpace()) {
        --keyEnd;
    }

    outKey = lineText.mid(keyStart, keyEnd - keyStart);
    if (outKey.isEmpty()) {
        return false;
    }

    int p = openBrace - 1;
    while (p >= 0 && lineText.at(p).isSpace()) {
        --p;
    }

    while (p >= 0 && lineText.at(p) == QLatin1Char(']')) {
        int d = 1;
        --p;
        while (p >= 0 && d > 0) {
            if (lineText.at(p) == QLatin1Char(']')) ++d;
            else if (lineText.at(p) == QLatin1Char('[')) --d;
            --p;
        }

        while (p >= 0 && lineText.at(p).isSpace()) {
            --p;
        }
    }

    if (p >= 0 && lineText.at(p) == QLatin1Char('*')) {
        --p;
    }

    const int nameEnd = p + 1;
    while (p >= 0 && lineText.at(p).isLetter()) {
        --p;
    }

    if (p < 0 || lineText.at(p) != QLatin1Char('\\')) {
        return false;
    }

    const QString cmd = lineText.mid(p + 1, nameEnd - (p + 1));
    if (outCmd) {
        *outCmd = cmd;
    }

    if (cmd.endsWith(QLatin1String("ref"), Qt::CaseInsensitive)) {
        outType = LinkTargetType::LabelRef;
    } else if (cmd.contains(QLatin1String("cite"), Qt::CaseInsensitive)) {
        outType = LinkTargetType::BibCite;
    } else if (cmd == QLatin1String("input")
               || cmd == QLatin1String("include")
               || cmd == QLatin1String("subfile")
               || cmd == QLatin1String("bibliography")
               || cmd == QLatin1String("addbibresource")
               || cmd == QLatin1String("nobibliography")
               || cmd == QLatin1String("usepackage")
               || cmd == QLatin1String("RequirePackage")
               || cmd == QLatin1String("documentclass")
               || cmd == QLatin1String("LoadClass")) {
        outType = LinkTargetType::FileLink;
    } else {
        outKey.clear();
        if (outCmd) outCmd->clear();
        return false;
    }

    if (outStartPos || outEndPos) {
        const int lineStartPos = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, line));
        if (outStartPos) {
            *outStartPos = lineStartPos + lineText.left(keyStart).toUtf8().size();
        }
        if (outEndPos) {
            *outEndPos = lineStartPos + lineText.left(keyEnd).toUtf8().size();
        }
    }

    return true;
}

QString LtxEditor::resolveFileLinkPath(const QString &cmd, const QString &key) const
{
    if (!m_projectIndexer) {
        return QString();
    }

    QStringList exts;
    if (cmd == QLatin1String("bibliography")
        || cmd == QLatin1String("addbibresource")
        || cmd == QLatin1String("nobibliography")) {
        exts = {QStringLiteral(".bib")};
    } else if (cmd == QLatin1String("usepackage") || cmd == QLatin1String("RequirePackage")) {
        exts = {QStringLiteral(".sty")};
    } else if (cmd == QLatin1String("documentclass") || cmd == QLatin1String("LoadClass")) {
        exts = {QStringLiteral(".cls")};
    } else {
        exts = {QStringLiteral(".tex")};
    }

    return m_projectIndexer->resolveProjectFile(key, m_filePath, exts);
}

void LtxEditor::setLinkHighlight(int startPos, int endPos)
{
    if (m_activeLinkStart == startPos && m_activeLinkEnd == endPos) {
        return;
    }

    clearLinkHighlight();
    if (startPos >= 0 && endPos > startPos) {
        const int len = endPos - startPos;
        SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kLinkIndicator);
        SendScintilla(QsciScintillaBase::SCI_INDICATORFILLRANGE, startPos, len);
        SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kLinkTextIndicator);
        SendScintilla(QsciScintillaBase::SCI_INDICATORFILLRANGE, startPos, len);
        m_activeLinkStart = startPos;
        m_activeLinkEnd = endPos;
    }
}

void LtxEditor::clearLinkHighlight()
{
    if (m_activeLinkStart >= 0 && m_activeLinkEnd > m_activeLinkStart) {
        SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kLinkIndicator);
        SendScintilla(QsciScintillaBase::SCI_INDICATORCLEARRANGE, 0, length());
        SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kLinkTextIndicator);
        SendScintilla(QsciScintillaBase::SCI_INDICATORCLEARRANGE, 0, length());
    }
    m_activeLinkStart = -1;
    m_activeLinkEnd = -1;
}

/*!
    \reimp
*/
void LtxEditor::mouseMoveEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (!m_touchMoved && (event->pos() - m_touchPressPos).manhattanLength() > 10) {
            m_touchMoved = true;
            m_longPressTimer->stop();
        }
        event->accept();
        return;
    }

    const int pos = SendScintilla(SCI_POSITIONFROMPOINTCLOSE,
        static_cast<int>(event->position().x()),
        static_cast<int>(event->position().y()));

    if (m_hoverPopup && m_hoverPopup->isVisible()) {
        const bool outsideToken = (pos < 0)
            || (m_hoverTokenStart >= 0 && (pos < m_hoverTokenStart || pos >= m_hoverTokenEnd))
            || (m_hoverTokenStart < 0 && (event->pos() - m_hoverAnchorPos).manhattanLength() > 10);

        if (outsideToken) {
            hideHoverPopup();
        }
    }

    if (m_projectIndexer && (event->modifiers() & Qt::ControlModifier)) {
        LinkTargetType type = LinkTargetType::None;
        QString key;
        QString cmd;
        int startPos = -1;
        int endPos = -1;
        if (resolveNavigableKeyAtPos(pos, type, key, &startPos, &endPos, &cmd)) {
            bool exists = false;
            if (type == LinkTargetType::LabelRef) {
                exists = m_projectIndexer->hasLabel(key);
            } else if (type == LinkTargetType::BibCite) {
                exists = m_projectIndexer->hasBibEntry(key);
            } else if (type == LinkTargetType::FileLink) {
                exists = !resolveFileLinkPath(cmd, key).isEmpty();
            }

            if (exists) {
                setLinkHighlight(startPos, endPos);
                viewport()->setCursor(Qt::PointingHandCursor);
                QsciScintilla::mouseMoveEvent(event);
                return;
            }
        }
    }

    clearLinkHighlight();
    viewport()->unsetCursor();
    QsciScintilla::mouseMoveEvent(event);
}

/*!
    \reimp
*/
void LtxEditor::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        m_longPressTimer->stop();
        if (!m_touchLongPressed && !m_touchMoved
            && QScroller::scroller(viewport())->state() == QScroller::Inactive) {
            if (m_touchTapTimer.isValid()
                && m_touchTapTimer.elapsed() <= QApplication::doubleClickInterval()
                && (event->pos() - m_lastTouchTapPos).manhattanLength() <= 24) {
                m_touchTapCount = qMin(m_touchTapCount + 1, 3);
            } else {
                m_touchTapCount = 1;
            }

            m_touchTapTimer.restart();
            m_lastTouchTapPos = event->pos();

            const int pos = static_cast<int>(SendScintilla(
                QsciScintillaBase::SCI_POSITIONFROMPOINT,
                static_cast<int>(event->position().x()),
                static_cast<int>(event->position().y())));

            if (pos >= 0) {
                if (m_touchTapCount == 1) {
                    SendScintilla(QsciScintillaBase::SCI_SETEMPTYSELECTION, pos);
                } else if (m_touchTapCount == 2) {
                    const int wStart = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_WORDSTARTPOSITION, pos, 1));
                    const int wEnd = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_WORDENDPOSITION, pos, 1));
                    SendScintilla(QsciScintillaBase::SCI_SETSEL, wStart, wEnd);
                } else if (m_touchTapCount >= 3) {
                    const int line = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_LINEFROMPOSITION, pos));
                    const int lStart = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, line));
                    const int lEnd = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, line));
                    SendScintilla(QsciScintillaBase::SCI_SETSEL, lStart, lEnd);
                }

                setFocus();
            }
        }

        m_touchLongPressed = false;
        event->accept();
        return;
    }

    QsciScintilla::mouseReleaseEvent(event);
}

/*!
    \reimp
*/
void LtxEditor::mouseDoubleClickEvent(QMouseEvent *event)
{
    hideHoverPopup();
    if (event->source() != Qt::MouseEventNotSynthesized) {
        event->accept();
        return;
    }

    QsciScintilla::mouseDoubleClickEvent(event);
}

/*!
    \reimp
*/
void LtxEditor::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Control) {
        clearLinkHighlight();
        viewport()->unsetCursor();
    }

    QsciScintilla::keyReleaseEvent(event);
}

/*!
    \reimp
*/
void LtxEditor::leaveEvent(QEvent *event)
{
    hideHoverPopup();
    clearLinkHighlight();
    viewport()->unsetCursor();
    QsciScintilla::leaveEvent(event);
}

/*!
    \reimp
*/
void LtxEditor::focusOutEvent(QFocusEvent *event)
{
    hideHoverPopup();
    QsciScintilla::focusOutEvent(event);
}

/*!
    \reimp
*/
void LtxEditor::hideEvent(QHideEvent *event)
{
    hideHoverPopup();
    QsciScintilla::hideEvent(event);
}

/*!
    \reimp
*/
void LtxEditor::mousePressEvent(QMouseEvent *event)
{
    hideHoverPopup();
    stopTrackpadInertia();

    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (event->button() == Qt::LeftButton) {
            m_showTouchHandles = false;
            viewport()->update();
            m_touchPressPos = event->pos();
            m_touchPressGlobalPos = event->globalPosition().toPoint();
            m_touchMoved = false;
            m_touchLongPressed = false;
            m_longPressTimer->start();
            setFocus();
        }

        event->accept();
        return;
    }

    if (m_projectIndexer && event->button() == Qt::LeftButton
        && (event->modifiers() & Qt::ControlModifier)) {
        const int pos = SendScintilla(SCI_POSITIONFROMPOINTCLOSE,
            static_cast<int>(event->position().x()),
            static_cast<int>(event->position().y()));

        LinkTargetType type = LinkTargetType::None;
        QString key;
        QString cmd;
        if (resolveNavigableKeyAtPos(pos, type, key, nullptr, nullptr, &cmd)) {
            if (type == LinkTargetType::LabelRef && m_projectIndexer->hasLabel(key)) {
                const LtxLabelEntry target = m_projectIndexer->findLabel(key);
                emit navigateToLocation(target.filePath, target.line, target.column);
                event->accept();
                return;
            }

            if (type == LinkTargetType::BibCite && m_projectIndexer->hasBibEntry(key)) {
                const LtxBibEntry target = m_projectIndexer->findBibEntry(key);
                emit navigateToLocation(target.filePath, target.line, target.column);
                event->accept();
                return;
            }

            if (type == LinkTargetType::FileLink) {
                const QString targetPath = resolveFileLinkPath(cmd, key);
                if (!targetPath.isEmpty()) {
                    emit navigateToLocation(targetPath, 0, 0);
                    event->accept();
                    return;
                }
            }
        }
    }

    QsciScintilla::mousePressEvent(event);
}

/*!
    Returns the latest prose word count, or \c -1 if word counting does not
    apply to the current file type.
*/
int LtxEditor::wordCount() const
{
    return m_wordCount;
}

void LtxEditor::scheduleWordCount()
{
    if (m_wordCountTimer) {
        m_wordCountTimer->start();
    }
}

void LtxEditor::recomputeWordCount()
{
    const QString ext = QFileInfo(m_filePath).suffix().toLower();
    const bool tex = isTexFile();
    const bool plainProse = (ext == QLatin1String("txt")
        || ext == QLatin1String("md")
        || ext == QLatin1String("markdown"));

    if (!tex && !plainProse) {
        if (m_wordCount != -1) {
            m_wordCount = -1;
            emit wordCountChanged(m_wordCount);
        }

        return;
    }

    const int docLen = length();
    if (docLen <= 0) {
        if (m_wordCount != 0) {
            m_wordCount = 0;
            emit wordCountChanged(0);
        }

        return;
    }

    QByteArray buf(docLen + 1, '\0');
    SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, 0, docLen);
    SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, buf.data());
    buf.truncate(docLen);

    int count = 0;
    if (!tex) {
        int i = 0;
        while (i < docLen) {
            const unsigned char c = static_cast<unsigned char>(buf.at(i));
            if (isWordChar(c) || c == '-') {
                bool hasAlphaNum = false;
                while (i < docLen) {
                    const unsigned char wc = static_cast<unsigned char>(buf.at(i));
                    if (!isWordChar(wc) && wc != '-') {
                        break;
                    }

                    if (wc != '\'' && wc != '-') {
                        hasAlphaNum = true;
                    }

                    ++i;
                }

                if (hasAlphaNum) {
                    ++count;
                }
            } else {
                ++i;
            }
        }
    } else {
        recolor(0, docLen);

        int startIdx = 0;
        int endIdx = docLen;

        int searchFrom = 0;
        while (true) {
            const int idx = buf.indexOf("\\begin{document}", searchFrom);
            if (idx < 0) {
                break;
            }

            const int st = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, idx));
            if (st != LtxLatexLexer::Comment && st != LtxLatexLexer::Verbatim) {
                startIdx = idx + 16;
                break;
            }

            searchFrom = idx + 16;
        }

        searchFrom = startIdx;
        while (true) {
            const int idx = buf.indexOf("\\end{document}", searchFrom);
            if (idx < 0) {
                break;
            }

            const int st = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, idx));
            if (st != LtxLatexLexer::Comment && st != LtxLatexLexer::Verbatim) {
                endIdx = idx;
                break;
            }

            searchFrom = idx + 14;
        }

        int i = startIdx;
        bool skipNextBraceArg = false;

        while (i < endIdx) {
            const int style = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, i));

            if (style == LtxLatexLexer::Command
                || style == LtxLatexLexer::Environment
                || style == LtxLatexLexer::Sectioning
                || style == LtxLatexLexer::Reference) {
                const int cmdStart = i;
                while (i < endIdx) {
                    const int st = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, i));
                    if (st != style) {
                        break;
                    }

                    ++i;
                }

                const QByteArray cmd = buf.mid(cmdStart, i - cmdStart);
                if (isNonProseCommand(cmd)) {
                    skipNextBraceArg = true;
                }

                continue;
            }

            if (style != LtxLatexLexer::Default) {
                if (style == LtxLatexLexer::Delimiter && buf.at(i) == '[') {
                    int depth = 1;
                    ++i;
                    while (i < endIdx && depth > 0) {
                        if (buf.at(i) == '[') ++depth;
                        else if (buf.at(i) == ']') --depth;
                        ++i;
                    }

                    continue;
                }

                if (style == LtxLatexLexer::Delimiter && buf.at(i) == '{' && skipNextBraceArg) {
                    int depth = 1;
                    ++i;
                    while (i < endIdx && depth > 0) {
                        if (buf.at(i) == '{') ++depth;
                        else if (buf.at(i) == '}') --depth;
                        ++i;
                    }

                    skipNextBraceArg = false;
                    continue;
                }

                ++i;
                continue;
            }

            skipNextBraceArg = false;
            const unsigned char c = static_cast<unsigned char>(buf.at(i));

            if ((c == 'h' || c == 'w')
                && (buf.mid(i, 7) == "http://" || buf.mid(i, 8) == "https://" || buf.mid(i, 4) == "www.")) {
                while (i < endIdx && !QChar(buf.at(i)).isSpace() && buf.at(i) != '}' && buf.at(i) != ')') {
                    ++i;
                }

                continue;
            }

            if (!isWordChar(c) && c != '-') {
                ++i;
                continue;
            }

            bool hasAlphaNum = false;
            while (i < endIdx) {
                const int st = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, i));
                if (st != LtxLatexLexer::Default) {
                    break;
                }

                const unsigned char wc = static_cast<unsigned char>(buf.at(i));
                if (!isWordChar(wc) && wc != '-') {
                    break;
                }

                if (wc != '\'' && wc != '-') {
                    hasAlphaNum = true;
                }

                ++i;
            }

            if (hasAlphaNum) {
                ++count;
            }
        }
    }

    if (m_wordCount != count) {
        m_wordCount = count;
        emit wordCountChanged(m_wordCount);
    }
}

/*!
    Counts prose words inside the \c document environment of the raw TeX buffer
    \a utf8, skipping comments, math regions, control sequences, optional
    bracket arguments, and non-prose command arguments.
*/
int LtxEditor::countTexProseWords(const QByteArray &utf8)
{
    const int n = utf8.size();
    if (n <= 0) {
        return 0;
    }

    int startIdx = 0;
    int endIdx = n;
    const int docBegin = utf8.indexOf("\\begin{document}");
    if (docBegin >= 0) {
        startIdx = docBegin + 16;
    }

    const int docEnd = utf8.indexOf("\\end{document}", startIdx);
    if (docEnd >= 0) {
        endIdx = docEnd;
    }

    auto isNonProseArgCmd = [](const QByteArray &cmd) {
        return isNonProseCommand(cmd)
            || cmd == "\\label" || cmd == "\\ref" || cmd == "\\eqref"
            || cmd == "\\pageref" || cmd == "\\autoref" || cmd == "\\nameref"
            || cmd == "\\cref" || cmd == "\\Cref" || cmd == "\\cite"
            || cmd == "\\citep" || cmd == "\\citet" || cmd == "\\autocite"
            || cmd == "\\parencite" || cmd == "\\textcite" || cmd == "\\nocite"
            || cmd == "\\bibliography" || cmd == "\\addbibresource"
            || cmd == "\\input" || cmd == "\\include" || cmd == "\\subfile"
            || cmd == "\\includegraphics" || cmd == "\\url" || cmd == "\\href"
            || cmd == "\\begin" || cmd == "\\end";
    };

    int count = 0;
    int i = startIdx;
    bool inInlineMath = false;
    bool inDisplayMath = false;
    bool skipNextBraceArg = false;

    while (i < endIdx) {
        const char ch = utf8.at(i);

        if (ch == '%') {
            while (i < endIdx && utf8.at(i) != '\n') {
                ++i;
            }

            continue;
        }

        if (ch == '$') {
            if (i + 1 < endIdx && utf8.at(i + 1) == '$') {
                inDisplayMath = !inDisplayMath;
                i += 2;
            } else {
                inInlineMath = !inInlineMath;
                ++i;
            }

            continue;
        }

        if (ch == '\\') {
            if (i + 1 >= endIdx) {
                break;
            }

            const char next = utf8.at(i + 1);
            if (next == '(') {
                inInlineMath = true;
                i += 2;
                continue;
            }

            if (next == ')') {
                inInlineMath = false;
                i += 2;
                continue;
            }

            if (next == '[') {
                inDisplayMath = true;
                i += 2;
                continue;
            }

            if (next == ']') {
                inDisplayMath = false;
                i += 2;
                continue;
            }

            if (!((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') || next == '@')) {
                i += 2;
                continue;
            }

            const int cmdStart = i;
            i += 2;
            while (i < endIdx) {
                const char c = utf8.at(i);
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '@')) {
                    break;
                }
                ++i;
            }

            if (i < endIdx && utf8.at(i) == '*') {
                ++i;
            }

            const QByteArray cmd = utf8.mid(cmdStart, i - cmdStart);
            skipNextBraceArg = isNonProseArgCmd(cmd);
            continue;
        }

        if (inInlineMath || inDisplayMath) {
            ++i;
            continue;
        }

        if (ch == '[') {
            int depth = 1;
            ++i;
            while (i < endIdx && depth > 0) {
                if (utf8.at(i) == '\\') {
                    i += 2;
                    continue;
                }

                if (utf8.at(i) == '[') ++depth;
                else if (utf8.at(i) == ']') --depth;
                ++i;
            }

            continue;
        }

        if (ch == '{' && skipNextBraceArg) {
            int depth = 1;
            ++i;
            while (i < endIdx && depth > 0) {
                if (utf8.at(i) == '\\') {
                    i += 2;
                    continue;
                }

                if (utf8.at(i) == '{') ++depth;
                else if (utf8.at(i) == '}') --depth;
                ++i;
            }

            skipNextBraceArg = false;
            continue;
        }

        if (ch == '{' || ch == '}') {
            skipNextBraceArg = false;
            ++i;
            continue;
        }

        skipNextBraceArg = false;
        const unsigned char uc = static_cast<unsigned char>(ch);
        if (!isWordChar(uc) && uc != '-') {
            ++i;
            continue;
        }

        bool hasAlphaNum = false;
        while (i < endIdx) {
            const unsigned char wc = static_cast<unsigned char>(utf8.at(i));
            if (!isWordChar(wc) && wc != '-') {
                break;
            }

            if (wc != '\'' && wc != '-') {
                hasAlphaNum = true;
            }

            ++i;
        }

        if (hasAlphaNum) {
            ++count;
        }
    }

    return count;
}

/*!
    Comments or uncomments the current line or selected line range using the
    active lexer's comment syntax (\c %, \c #, or \c <!-- ... -->).
*/
void LtxEditor::toggleComment()
{
    const CommentMarkers markers = commentMarkersForEditor(m_lexer, m_filePath);

    int startLine = 0;
    int endLine = 0;
    bool hadSelection = hasSelectedText();

    if (hadSelection) {
        int lineFrom = 0, indexFrom = 0, lineTo = 0, indexTo = 0;
        getSelection(&lineFrom, &indexFrom, &lineTo, &indexTo);
        if (lineFrom > lineTo) {
            qSwap(lineFrom, lineTo);
            qSwap(indexFrom, indexTo);
        }

        startLine = lineFrom;
        endLine = (lineTo > lineFrom && indexTo == 0) ? (lineTo - 1) : lineTo;
    } else {
        int col = 0;
        getCursorPosition(&startLine, &col);
        endLine = startLine;
    }

    auto readLineBytes = [this](int line) -> QByteArray {
        const int lineStart = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, line));
        const int lineEnd = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, line));
        const int len = lineEnd - lineStart;
        if (len <= 0) {
            return QByteArray();
        }

        QByteArray buf(len + 1, '\0');
        SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, lineStart, lineEnd);
        SendScintilla(QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, buf.data());
        buf.truncate(len);
        return buf;
    };

    auto firstNonWs = [](const QByteArray &lineBytes) -> int {
        int i = 0;
        while (i < lineBytes.size() && (lineBytes.at(i) == ' ' || lineBytes.at(i) == '\t')) {
            ++i;
        }

        return i;
    };

    if (!markers.suffix.isEmpty()) {
        const QByteArray openTok = QByteArrayLiteral("<!--");
        const QByteArray closeTok = QByteArrayLiteral("-->");

        bool allCommented = true;
        bool hasNonEmpty = false;
        for (int line = startLine; line <= endLine; ++line) {
            const QByteArray lb = readLineBytes(line);
            const int ws = firstNonWs(lb);
            if (ws >= lb.size()) {
                continue;
            }

            hasNonEmpty = true;
            const QByteArray trimmed = lb.mid(ws).trimmed();
            if (!trimmed.startsWith(openTok) || !trimmed.endsWith(closeTok)) {
                allCommented = false;
                break;
            }
        }

        if (!hasNonEmpty) {
            allCommented = false;
        }

        beginUndoAction();
        for (int line = startLine; line <= endLine; ++line) {
            const QByteArray lb = readLineBytes(line);
            const int ws = firstNonWs(lb);
            if (ws >= lb.size() && startLine != endLine) {
                continue;
            }

            const int lineStart = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, line));

            if (allCommented) {
                int tail = lb.size();
                while (tail > ws && (lb.at(tail - 1) == ' ' || lb.at(tail - 1) == '\t')) {
                    --tail;
                }

                if (tail - closeTok.size() >= ws + openTok.size()
                    && lb.mid(ws, openTok.size()) == openTok
                    && lb.mid(tail - closeTok.size(), closeTok.size()) == closeTok) {
                    int closeStart = tail - closeTok.size();
                    int closeLen = closeTok.size();
                    if (closeStart > ws + openTok.size() && lb.at(closeStart - 1) == ' ') {
                        --closeStart;
                        ++closeLen;
                    }

                    SendScintilla(QsciScintillaBase::SCI_DELETERANGE, lineStart + closeStart, closeLen);

                    int openLen = openTok.size();
                    if (ws + openLen < closeStart && lb.at(ws + openLen) == ' ') {
                        ++openLen;
                    }

                    SendScintilla(QsciScintillaBase::SCI_DELETERANGE, lineStart + ws, openLen);
                }
            } else {
                const int lineEnd = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, line));
                SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, lineEnd, markers.suffix.constData());
                SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, lineStart + ws, markers.prefix.constData());
            }
        }

        endUndoAction();

        if (hadSelection) {
            const int selStart = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, startLine));
            const int selEnd = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, endLine));
            SendScintilla(QsciScintillaBase::SCI_SETSEL, selStart, selEnd);
        }

        return;
    }

    const QByteArray tok = markers.prefix;
    bool allCommented = true;
    bool hasNonEmpty = false;
    int minIndent = -1;

    for (int line = startLine; line <= endLine; ++line) {
        const QByteArray lb = readLineBytes(line);
        const int ws = firstNonWs(lb);
        if (ws >= lb.size()) {
            continue;
        }

        hasNonEmpty = true;
        if (minIndent < 0 || ws < minIndent) {
            minIndent = ws;
        }

        if (lb.mid(ws, tok.size()) != tok) {
            allCommented = false;
        }
    }

    if (!hasNonEmpty) {
        allCommented = false;
        minIndent = 0;
    } else if (minIndent < 0) {
        minIndent = 0;
    }

    int origLine = 0;
    int origCol = 0;
    if (!hadSelection) {
        getCursorPosition(&origLine, &origCol);
    }

    beginUndoAction();
    int singleLineDelta = 0;
    for (int line = startLine; line <= endLine; ++line) {
        const QByteArray lb = readLineBytes(line);
        const int ws = firstNonWs(lb);
        if (ws >= lb.size() && startLine != endLine) {
            continue;
        }

        const int lineStart = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, line));

        if (allCommented) {
            if (lb.mid(ws, tok.size()) == tok) {
                int delLen = tok.size();
                if (ws + delLen < lb.size() && lb.at(ws + delLen) == ' ') {
                    ++delLen;
                }

                SendScintilla(QsciScintillaBase::SCI_DELETERANGE, lineStart + ws, delLen);
                if (!hadSelection && origCol > ws) {
                    singleLineDelta = -qMin(delLen, origCol - ws);
                }
            }
        } else {
            const int insertOffset = (ws >= lb.size()) ? lb.size() : minIndent;
            const QByteArray insertText = tok + ' ';
            SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, lineStart + insertOffset, insertText.constData());
            if (!hadSelection && origCol >= insertOffset) {
                singleLineDelta = insertText.size();
            }
        }
    }
    endUndoAction();

    if (hadSelection) {
        const int selStart = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, startLine));
        const int selEnd = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEENDPOSITION, endLine));
        SendScintilla(QsciScintillaBase::SCI_SETSEL, selStart, selEnd);
    } else {
        setCursorPosition(origLine, qMax(0, origCol + singleLineDelta));
    }
}

/*!
    Removes all error/warning gutter markers and inline annotations.
*/
void LtxEditor::clearDiagnostics()
{
    if (m_errorMarker >= 0) {
        markerDeleteAll(m_errorMarker);
    }

    if (m_warningMarker >= 0) {
        markerDeleteAll(m_warningMarker);
    }
    clearAnnotations();
}

/*!
    Replaces editor gutter markers and boxed line annotations from \a entries.
    \c BadBox entries and entries without a valid line number are ignored.
*/
void LtxEditor::setDiagnostics(const QList<LtxLogEntry> &entries)
{
    clearDiagnostics();
    if (entries.isEmpty() || lines() <= 0) {
        return;
    }

    struct LineDiag
    {
        bool hasError = false;
        QStringList messages;
    };

    QMap<int, LineDiag> byLine;

    for (const LtxLogEntry &entry : entries) {
        if (entry.severity == LtxLogEntry::BadBox || entry.line <= 0) {
            continue;
        }

        const int line0 = qBound(0, entry.line - 1, lines() - 1);
        LineDiag &diag = byLine[line0];
        if (entry.severity == LtxLogEntry::Error) {
            diag.hasError = true;
        }

        if (!entry.message.isEmpty() && !diag.messages.contains(entry.message)) {
            diag.messages.append(entry.message);
        }
    }

    for (auto it = byLine.cbegin(); it != byLine.cend(); ++it) {
        const int line0 = it.key();
        const LineDiag &diag = it.value();

        const int marker = diag.hasError ? m_errorMarker : m_warningMarker;
        if (marker >= 0) {
            markerAdd(line0, marker);
        }

        if (!diag.messages.isEmpty()) {
            const int style = diag.hasError ? kErrorAnnotationStyle : kWarningAnnotationStyle;
            annotate(line0, diag.messages.join(QLatin1Char('\n')), style);
        }
    }
}

/*!
    \reimp
*/
bool LtxEditor::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::Leave || event->type() == QEvent::HoverLeave) {
        hideHoverPopup();
    }

    if (event->type() == QEvent::TouchBegin) {
        hideHoverPopup();
        stopTrackpadInertia();
        auto *te = static_cast<QTouchEvent *>(event);
        if (!te->points().isEmpty()) {
            const QPoint pos = te->points().first().position().toPoint();
            const DragHandle hit = hitTestHandle(pos);
            if (hit != DragHandle::None) {
                m_draggingHandle = hit;
                int s = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));
                int e = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));
                if (s > e) {
                    qSwap(s, e);
                }

                m_handleFixedPos = (hit == DragHandle::Start) ? e : s;
                te->accept();
                return true;
            }
        }
    } else if (event->type() == QEvent::TouchUpdate && m_draggingHandle != DragHandle::None) {
        auto *te = static_cast<QTouchEvent *>(event);
        if (!te->points().isEmpty()) {
            updateHandleDrag(te->points().first().position().toPoint());
        }

        te->accept();
        return true;
    } else if ((event->type() == QEvent::TouchEnd || event->type() == QEvent::TouchCancel)
        && m_draggingHandle != DragHandle::None) {
        m_draggingHandle = DragHandle::None;
        event->accept();
        return true;
    }

    if (event->type() == QEvent::ScrollPrepare) {
        auto *se = static_cast<QScrollPrepareEvent *>(event);
        const int lineH = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_TEXTHEIGHT, 0)));
        const QScrollBar *hBar = horizontalScrollBar();
        const QScrollBar *vBar = verticalScrollBar();

        se->setViewportSize(QSizeF(viewport()->size()));
        se->setContentPosRange(QRectF(
            0.0,
            0.0,
            hBar ? qreal(hBar->maximum()) : 0.0,
            vBar ? qreal(vBar->maximum()) * lineH : 0.0));

        se->setContentPos(QPointF(
            hBar ? qreal(hBar->value()) : 0.0,
            vBar ? qreal(vBar->value()) * lineH : 0.0));

        se->accept();
        return true;
    }

    if (event->type() == QEvent::Scroll) {
        auto *se = static_cast<QScrollEvent *>(event);
        const int lineH = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_TEXTHEIGHT, 0)));
        if (QScrollBar *hBar = horizontalScrollBar()) {
            hBar->setValue(qRound(se->contentPos().x()));
        }

        if (QScrollBar *vBar = verticalScrollBar()) {
            vBar->setValue(qRound(se->contentPos().y() / lineH));
        }

        se->accept();
        return true;
    }

    if (event->type() == QEvent::NativeGesture) {
        auto *ng = static_cast<QNativeGestureEvent *>(event);
        if (ng->gestureType() == Qt::ZoomNativeGesture) {
            hideHoverPopup();
            m_pinchZoomAccum += ng->value();
            while (m_pinchZoomAccum >= 0.08) {
                zoomIn();
                m_pinchZoomAccum -= 0.08;
            }

            while (m_pinchZoomAccum <= -0.08) {
                zoomOut();
                m_pinchZoomAccum += 0.08;
            }

            event->accept();
            return true;
        }
    } else if (event->type() == QEvent::Gesture) {
        auto *ge = static_cast<QGestureEvent *>(event);
        if (QGesture *g = ge->gesture(Qt::PinchGesture)) {
            hideHoverPopup();
            auto *pinch = static_cast<QPinchGesture *>(g);
            if (pinch->state() == Qt::GestureStarted) {
                m_pinchZoomAccum = 0.0;
            } else if (pinch->changeFlags() & QPinchGesture::ScaleFactorChanged) {
                m_pinchZoomAccum += (pinch->scaleFactor() - 1.0);
                while (m_pinchZoomAccum >= 0.08) {
                    zoomIn();
                    m_pinchZoomAccum -= 0.08;
                }

                while (m_pinchZoomAccum <= -0.08) {
                    zoomOut();
                    m_pinchZoomAccum += 0.08;
                }
            }

            event->accept();
            return true;
        }
    }

    return QsciScintilla::viewportEvent(event);
}

/*!
    \reimp
*/
void LtxEditor::wheelEvent(QWheelEvent *event)
{
    hideHoverPopup();

    if (event->modifiers() & Qt::ControlModifier) {
        stopTrackpadInertia();
        m_wheelZoomAccum += event->angleDelta().y();
        while (m_wheelZoomAccum >= 60) {
            zoomIn();
            m_wheelZoomAccum -= 60;
        }

        while (m_wheelZoomAccum <= -60) {
            zoomOut();
            m_wheelZoomAccum += 60;
        }

        event->accept();
        return;
    }

    const bool isTrackpad = (event->deviceType() == QInputDevice::DeviceType::TouchPad)
        || !event->pixelDelta().isNull();
    if (isTrackpad) {
        QPoint delta = event->pixelDelta();
        if (delta.isNull()) {
            delta = event->angleDelta() / 4;
        }

        if (QScrollBar *hBar = horizontalScrollBar()) {
            hBar->setValue(hBar->value() - delta.x());
        }

        if (QScrollBar *vBar = verticalScrollBar()) {
            const int lineH = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_TEXTHEIGHT, 0)));
            m_smoothScrollY -= delta.y();
            const int lineSteps = m_smoothScrollY / lineH;
            if (lineSteps != 0) {
                vBar->setValue(vBar->value() + lineSteps);
                m_smoothScrollY %= lineH;
            }
        }

        if (event->phase() == Qt::ScrollMomentum) {
            stopTrackpadInertia();
        } else if (event->phase() == Qt::ScrollEnd) {
            onTrackpadIdle();
        } else {
            m_inertiaTimer->stop();
            const qint64 elapsedMs = m_trackpadVelTimer.isValid()
                ? qMax<qint64>(4, m_trackpadVelTimer.restart())
                : 16;
            m_trackpadVelTimer.start();
            const qreal scale = 16.0 / qreal(elapsedMs);
            m_trackpadVelX = m_trackpadVelX * 0.4 + (delta.x() * scale) * 0.6;
            m_trackpadVelY = m_trackpadVelY * 0.4 + (delta.y() * scale) * 0.6;
            m_trackpadIdleTimer->start();
        }

        event->accept();
        return;
    }

    stopTrackpadInertia();
    QsciScintilla::wheelEvent(event);
}

void LtxEditor::onTouchLongPress()
{
    if (m_touchMoved || QScroller::scroller(viewport())->state() != QScroller::Inactive) {
        return;
    }

    m_touchLongPressed = true;
    m_touchTapCount = 0;
    QContextMenuEvent ctxEvent(QContextMenuEvent::Mouse, m_touchPressPos, m_touchPressGlobalPos);
    contextMenuEvent(&ctxEvent);
}

void LtxEditor::stopTrackpadInertia()
{
    m_trackpadIdleTimer->stop();
    m_inertiaTimer->stop();
    m_trackpadVelX = 0.0;
    m_trackpadVelY = 0.0;
}

void LtxEditor::onTrackpadIdle()
{
    if (qAbs(m_trackpadVelX) > 0.3 || qAbs(m_trackpadVelY) > 0.3) {
        if (!m_inertiaTimer->isActive()) {
            m_inertiaTimer->start();
        }
    } else {
        stopTrackpadInertia();
    }
}

void LtxEditor::onInertiaTick()
{
    if (QScrollBar *hBar = horizontalScrollBar()) {
        hBar->setValue(hBar->value() - qRound(m_trackpadVelX));
    }
    if (QScrollBar *vBar = verticalScrollBar()) {
        const int lineH = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_TEXTHEIGHT, 0)));
        m_smoothScrollY -= qRound(m_trackpadVelY);
        const int lineSteps = m_smoothScrollY / lineH;
        if (lineSteps != 0) {
            vBar->setValue(vBar->value() + lineSteps);
            m_smoothScrollY %= lineH;
        }
    }

    m_trackpadVelX *= 0.91;
    m_trackpadVelY *= 0.91;

    if (qAbs(m_trackpadVelX) < 0.15 && qAbs(m_trackpadVelY) < 0.15) {
        stopTrackpadInertia();
    }
}

bool LtxEditor::selectionHandleCenters(QPointF &outStart, QPointF &outEnd, int &outLineH) const
{
    if (!hasSelectedText()) {
        return false;
    }

    int startPos = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));
    int endPos = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));
    if (startPos > endPos) {
        qSwap(startPos, endPos);
    }

    const int sx = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POINTXFROMPOSITION, (uintptr_t)0, startPos));
    const int sy = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POINTYFROMPOSITION, (uintptr_t)0, startPos));
    const int ex = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POINTXFROMPOSITION, (uintptr_t)0, endPos));
    const int ey = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POINTYFROMPOSITION, (uintptr_t)0, endPos));

    outLineH = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_TEXTHEIGHT, 0)));
    outStart = QPointF(sx, sy + outLineH + 10.0);
    outEnd = QPointF(ex, ey + outLineH + 10.0);
    return true;
}

LtxEditor::DragHandle LtxEditor::hitTestHandle(const QPoint &pos) const
{
    if (!m_showTouchHandles || !hasSelectedText()) {
        return DragHandle::None;
    }

    QPointF startCenter, endCenter;
    int lineH = 0;
    if (!selectionHandleCenters(startCenter, endCenter, lineH)) {
        return DragHandle::None;
    }

    const qreal dStart = QLineF(pos, startCenter).length();
    const qreal dEnd = QLineF(pos, endCenter).length();
    if (dStart <= 24.0 && dStart <= dEnd) {
        return DragHandle::Start;
    }

    if (dEnd <= 24.0) {
        return DragHandle::End;
    }

    return DragHandle::None;
}

void LtxEditor::updateHandleDrag(const QPoint &pos)
{
    if (m_draggingHandle == DragHandle::None) {
        return;
    }

    const QPoint target = pos - QPoint(0, 14);
    const int curPos = static_cast<int>(SendScintilla(
        QsciScintillaBase::SCI_POSITIONFROMPOINT,
        target.x(), target.y()));

    if (curPos >= 0) {
        SendScintilla(QsciScintillaBase::SCI_SETSEL, m_handleFixedPos, curPos);
        viewport()->update();
    }
}

/*!
    \reimp
*/
void LtxEditor::paintEvent(QPaintEvent *event)
{
    QsciScintilla::paintEvent(event);

    if (!m_showTouchHandles || !hasSelectedText()) {
        return;
    }

    QPointF startCenter, endCenter;
    int lineH = 0;
    if (!selectionHandleCenters(startCenter, endCenter, lineH)) {
        return;
    }

    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QColor accent = LtxColorScheme::lightPreset().styleReference;
    auto drawHandle = [&](const QPointF &center) {
        painter.setPen(QPen(accent, 2.0));
        painter.drawLine(QPointF(center.x(), center.y() - 10.0), QPointF(center.x(), center.y() - 7.0));
        painter.setPen(QPen(Qt::white, 1.5));
        painter.setBrush(accent);
        painter.drawEllipse(center, 8.0, 8.0);
    };

    drawHandle(startCenter);
    drawHandle(endCenter);
}

/*!
    Returns the LaTeX command or environment token for contextual help lookup.

    If \a preferHover is \c true and a hover tooltip is currently visible, the
    hovered token takes priority. Otherwise the token at the caret is inspected
    (resolving the environment name after \c \\begin or \c \\end), falling back
    to a single-line selection.
*/
QString LtxEditor::contextHelpToken(bool preferHover) const
{
    if (!isTexFile()) {
        return selectedText().trimmed();
    }

    // first active hover tooltip takes priority when F1 pressed while hovering
    if (preferHover && m_hoverPopup && m_hoverPopup->isVisible() && m_hoverTokenStart >= 0) {
        const int len = m_hoverTokenEnd - m_hoverTokenStart;
        if (len > 0) {
            QByteArray raw(len + 1, '\0');
            const_cast<LtxEditor *>(this)->SendScintilla(
                QsciScintillaBase::SCI_SETTARGETRANGE, m_hoverTokenStart, m_hoverTokenEnd);
            const_cast<LtxEditor *>(this)->SendScintilla(
                QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, raw.data());
            raw.truncate(len);
            const QString hovered = QString::fromUtf8(raw).trimmed();
            if (!hovered.isEmpty()) {
                return hovered;
            }
        }
    }

    // then let's inspect text caret position (pos, or pos - 1 [caret sits after a command])
    const int docLen = length();
    const int caret = currentPos();
    int style = 0;
    QString tok = extractTokenAt(caret, style);
    if (tok.isEmpty() && caret > 0) {
        tok = extractTokenAt(caret - 1, style);
    }

    if (!tok.isEmpty()) {
        // caret is on \begin or \end => resolve the env name inside {} if present
        if (tok == QLatin1String("\\begin") || tok == QLatin1String("\\end")) {
            int p = caret;
            while (p < docLen && byteAt(p) != '{' && byteAt(p) != '\n') ++p;
            if (p < docLen && byteAt(p) == '{') {
                int close = p + 1;
                while (close < docLen && byteAt(close) != '}' && byteAt(close) != '\n') ++close;
                if (close > p + 1 && byteAt(close) == '}') {
                    QByteArray envBuf(close - (p + 1) + 1, '\0');
                    const_cast<LtxEditor *>(this)->SendScintilla(
                        QsciScintillaBase::SCI_SETTARGETRANGE, p + 1, close);
                    const_cast<LtxEditor *>(this)->SendScintilla(
                        QsciScintillaBase::SCI_GETTARGETTEXT, (int)0, envBuf.data());
                    envBuf.truncate(close - (p + 1));
                    return QString::fromUtf8(envBuf).trimmed();
                }
            }
        }

        return tok;
    }

    // lastly fallback via single-line selection
    const QString sel = selectedText().trimmed();
    if (!sel.isEmpty() && !sel.contains(QLatin1Char('\n'))) {
        return sel;
    }

    return QString();
}

/*!
    Displays the hover documentation popup directly at the caret for the
    command or environment under the cursor.
*/
void LtxEditor::showQuickHelpAtCaret()
{
    if (!isTexFile()) {
        return;
    }

    const int caret = currentPos();
    int style = 0;
    int tokStart = -1;
    int tokEnd = -1;
    QString token = extractTokenAt(caret, style, &tokStart, &tokEnd);
    if (token.isEmpty() && caret > 0) {
        token = extractTokenAt(caret - 1, style, &tokStart, &tokEnd);
    }

    if (token.isEmpty()) {
        return;
    }

    const QString html = buildHoverHtml(token, style);
    if (html.isEmpty()) {
        return;
    }

    const int cx = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POINTXFROMPOSITION, (uintptr_t)0, caret));
    const int cy = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_POINTYFROMPOSITION, (uintptr_t)0, caret));
    m_hoverTokenStart = tokStart;
    m_hoverTokenEnd = tokEnd;
    showHoverPopup(html, cx, cy);
}

/*!
    Inserts \a cmd around the active selection, or inserts \c \\cmd{} at the
    caret and moves inside the braces. If \a triggerCompletion is \c true and
    no text was selected, autocompletion is triggered afterward.
*/
void LtxEditor::insertCommandWrapper(const QString &cmd, bool triggerCompletion)
{
    if (isReadOnly() || cmd.isEmpty()) {
        return;
    }

    const QString cleanCmd = cmd.startsWith(QLatin1Char('\\')) ? cmd : (QLatin1Char('\\') + cmd);

    if (hasSelectedText()) {
        int s = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));
        int e = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));
        if (s > e) qSwap(s, e);

        const QByteArray prefix = (cleanCmd + QLatin1Char('{')).toUtf8();
        beginUndoAction();
        SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, e, "}");
        SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, s, prefix.constData());
        SendScintilla(QsciScintillaBase::SCI_GOTOPOS, (int)(e + prefix.size() + 1));
        endUndoAction();
        setFocus();
        return;
    }

    const int pos = currentPos();
    const QByteArray snippet = (cleanCmd + QStringLiteral("{}")).toUtf8();
    beginUndoAction();
    SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, snippet.constData());
    SendScintilla(QsciScintillaBase::SCI_GOTOPOS, (int)(pos + snippet.size() - 1));
    endUndoAction();
    setFocus();

    if (triggerCompletion) {
        autoCompleteFromAPIs();
    }
}

/*!
    Inserts a formatted \c \\begin{\a envName} ... \c \\end{\a envName} block
    at the caret (wrapping the current selection if any). Special templates are
    used for \c itemize, \c enumerate, \c figure, and \c table.
*/
void LtxEditor::insertEnvironmentSnippet(const QString &envName)
{
    if (isReadOnly() || envName.isEmpty()) {
        return;
    }

    const int pos = currentPos();
    const int line = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_LINEFROMPOSITION, pos));
    const int indentCols = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETLINEINDENTATION, line));
    const int tabW = qMax(1, tabWidth());
    const QString baseIndent(indentCols, QLatin1Char(' '));
    const QString innerIndent = baseIndent + QString(tabW, QLatin1Char(' '));

    QString body;
    int caretOffsetInBody = 0;

    if (hasSelectedText()) {
        body = innerIndent + selectedText().trimmed();
        caretOffsetInBody = body.size();
    } else if (envName == QLatin1String("itemize") || envName == QLatin1String("enumerate")) {
        body = innerIndent + QStringLiteral("\\item ");
        caretOffsetInBody = body.size();
    } else if (envName == QLatin1String("figure")) {
        body = innerIndent + QStringLiteral("\\centering\n")
            + innerIndent + QStringLiteral("\\includegraphics[width=0.8\\textwidth]{}\n")
            + innerIndent + QStringLiteral("\\caption{}\n")
            + innerIndent + QStringLiteral("\\label{fig:}");
        caretOffsetInBody = body.indexOf(QLatin1String("{}") ) + 1;
    } else if (envName == QLatin1String("table")) {
        body = innerIndent + QStringLiteral("\\centering\n")
            + innerIndent + QStringLiteral("\\caption{}\n")
            + innerIndent + QStringLiteral("\\label{tab:}\n")
            + innerIndent + QStringLiteral("\\begin{tabular}{ll}\n")
            + innerIndent + QString(tabW, QLatin1Char(' ')) + QStringLiteral(" &  \\\\\n")
            + innerIndent + QStringLiteral("\\end{tabular}");
        caretOffsetInBody = body.indexOf(QLatin1String("{}")) + 1;
    } else {
        body = innerIndent;
        caretOffsetInBody = body.size();
    }

    const QString header = QStringLiteral("\\begin{%1}\n").arg(envName);
    const QString footer = QStringLiteral("\n%1\\end{%2}").arg(baseIndent, envName);
    const QString full = header + body + footer;
    const QByteArray fullUtf8 = full.toUtf8();
    const int caretByteOffset = (header + body.left(caretOffsetInBody)).toUtf8().size();

    beginUndoAction();
    if (hasSelectedText()) {
        int s = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));
        int e = static_cast<int>(SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));
        if (s > e) qSwap(s, e);
        SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, s, e);
        SendScintilla(QsciScintillaBase::SCI_REPLACETARGET, fullUtf8.size(), fullUtf8.constData());
        SendScintilla(QsciScintillaBase::SCI_GOTOPOS, s + caretByteOffset);
    } else {
        SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, fullUtf8.constData());
        SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + caretByteOffset);
    }
    endUndoAction();
    setFocus();
}

LTX_END_NAMESPACE
