#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <Qsci/qsciscintilla.h>

#include <editor/LtxEditor>
#include <widgets/LtxFindBar>

LTX_NAMESPACE

namespace
{

constexpr int kFindIndicator = 11;
constexpr int kMaxHighlightMatches = 5000;

}

/*!
    \class LtxFindBar
    \inmodule TeXnical
    \brief Provides an inline find-and-replace bar for the active \l LtxEditor.

    LtxFindBar highlights up to 5,000 matches using a Scintilla round-box
    indicator and supports case-sensitive, whole-word, and C++11 regular
    expression search and replacement.
*/

/*!
    Constructs a hidden LtxFindBar with the given \a parent.
*/
LtxFindBar::LtxFindBar(QWidget *parent)
    : QFrame(parent)
{
    setObjectName("findBar");
    setFrameShape(QFrame::StyledPanel);
    setupUi();
    hide();
}

void LtxFindBar::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(6, 4, 6, 4);
    root->setSpacing(4);

    // first row is Find
    auto *findRow = new QHBoxLayout();
    findRow->setContentsMargins(0, 0, 0, 0);
    findRow->setSpacing(4);

    m_btnToggleReplace = new QToolButton(this);
    m_btnToggleReplace->setText(QStringLiteral("▸"));
    m_btnToggleReplace->setCheckable(true);
    m_btnToggleReplace->setAutoRaise(true);
    m_btnToggleReplace->setToolTip(tr("Toggle Replace"));

    m_findEdit = new QLineEdit(this);
    m_findEdit->setPlaceholderText(tr("Find in current file..."));
    m_findEdit->installEventFilter(this);

    m_btnCase = new QToolButton(this);
    m_btnCase->setText(QStringLiteral("Aa"));
    m_btnCase->setCheckable(true);
    m_btnCase->setToolTip(tr("Match Case"));

    m_btnWord = new QToolButton(this);
    m_btnWord->setText(QStringLiteral("W"));
    m_btnWord->setCheckable(true);
    m_btnWord->setToolTip(tr("Match Whole Word"));

    m_btnRegex = new QToolButton(this);
    m_btnRegex->setText(QStringLiteral(".*"));
    m_btnRegex->setCheckable(true);
    m_btnRegex->setToolTip(tr("Regular Expression"));

    m_countLabel = new QLabel(tr("0 results"), this);
    m_countLabel->setMinimumWidth(78);
    m_countLabel->setAlignment(Qt::AlignCenter);

    m_btnPrev = new QToolButton(this);
    m_btnPrev->setText(QStringLiteral("↑"));
    m_btnPrev->setToolTip(tr("Previous Match (Shift+Enter)"));

    m_btnNext = new QToolButton(this);
    m_btnNext->setText(QStringLiteral("↓"));
    m_btnNext->setToolTip(tr("Next Match (Enter)"));

    m_btnClose = new QToolButton(this);
    m_btnClose->setText(QStringLiteral("×"));
    m_btnClose->setAutoRaise(true);
    m_btnClose->setToolTip(tr("Close (Esc)"));

    findRow->addWidget(m_btnToggleReplace);
    findRow->addWidget(m_findEdit, 1);
    findRow->addWidget(m_btnCase);
    findRow->addWidget(m_btnWord);
    findRow->addWidget(m_btnRegex);
    findRow->addWidget(m_countLabel);
    findRow->addWidget(m_btnPrev);
    findRow->addWidget(m_btnNext);
    findRow->addWidget(m_btnClose);

    // second (and optional) row is Replace
    m_replaceRow = new QWidget(this);
    auto *replaceLayout = new QHBoxLayout(m_replaceRow);
    replaceLayout->setContentsMargins(24, 0, 0, 0);
    replaceLayout->setSpacing(4);

    m_replaceEdit = new QLineEdit(m_replaceRow);
    m_replaceEdit->setPlaceholderText(tr("Replace with..."));
    m_replaceEdit->installEventFilter(this);

    m_btnReplace = new QPushButton(tr("Replace"), m_replaceRow);
    m_btnReplaceAll = new QPushButton(tr("Replace All"), m_replaceRow);

    replaceLayout->addWidget(m_replaceEdit, 1);
    replaceLayout->addWidget(m_btnReplace);
    replaceLayout->addWidget(m_btnReplaceAll);
    m_replaceRow->hide();

    root->addLayout(findRow);
    root->addWidget(m_replaceRow);

    //******* signal connection (too troublesome to have a dedicated method)

    connect(m_btnToggleReplace, &QToolButton::toggled,
            this, &LtxFindBar::updateReplaceVisibility);
    connect(m_findEdit, &QLineEdit::textChanged,
            this, &LtxFindBar::refreshMatches);
    connect(m_btnCase, &QToolButton::toggled,
            this, &LtxFindBar::refreshMatches);
    connect(m_btnWord, &QToolButton::toggled,
            this, &LtxFindBar::refreshMatches);
    connect(m_btnRegex, &QToolButton::toggled,
            this, &LtxFindBar::refreshMatches);

    connect(m_btnNext, &QToolButton::clicked,
            this, &LtxFindBar::findNext);
    connect(m_btnPrev, &QToolButton::clicked,
            this, &LtxFindBar::findPrevious);
    connect(m_btnClose, &QToolButton::clicked,
            this, &LtxFindBar::closeBar);
    connect(m_btnReplace, &QPushButton::clicked,
            this, &LtxFindBar::replaceCurrent);
    connect(m_btnReplaceAll, &QPushButton::clicked,
            this, &LtxFindBar::replaceAll);
}

/*!
    Attaches \a editor as the search target, clearing highlights on the previous
    editor and updating replace-button enabled state according to whether
    \a editor is read-only. If the bar is visible, refreshes match highlights
    immediately.
*/
void LtxFindBar::setEditor(LtxEditor *editor)
{
    if (m_editor == editor) {
        return;
    }

    if (m_editor) {
        clearMatchHighlights(m_editor);
        disconnect(m_editor, &QsciScintilla::textChanged,
            this, &LtxFindBar::onEditorTextChanged);
    }

    m_editor = editor;

    if (m_editor) {
        connect(m_editor, &QsciScintilla::textChanged,
            this, &LtxFindBar::onEditorTextChanged);
        const bool writable = !m_editor->isReadOnly();
        m_btnReplace->setEnabled(writable);
        m_btnReplaceAll->setEnabled(writable);
    }

    if (isVisible()) {
        refreshMatches();
    }
}

/*!
    Shows the find bar for the attached editor, pre-filling the query field with
    any single-line selection. Expands the replace row when \a showReplace is
    \c true or when already toggled open.
*/
void LtxFindBar::openFind(bool showReplace)
{
    if (!m_editor) {
        return;
    }

    show();
    updateReplaceVisibility(showReplace || m_btnToggleReplace->isChecked());

    {
        QSignalBlocker blocker(m_btnToggleReplace);
        m_btnToggleReplace->setChecked(m_replaceRow->isVisible());
    }

    const QString sel = m_editor->selectedText();
    if (!sel.isEmpty() && !sel.contains(QLatin1Char('\n')) && !sel.contains(QLatin1Char('\r'))) {
        m_findEdit->setText(sel);
    }

    const bool writable = !m_editor->isReadOnly();
    m_btnReplace->setEnabled(writable);
    m_btnReplaceAll->setEnabled(writable);

    m_findEdit->setFocus();
    m_findEdit->selectAll();
    refreshMatches();
}

/*!
    Clears all match highlights from the attached editor, hides the bar, and
    returns keyboard focus to the editor.
*/
void LtxFindBar::closeBar()
{
    clearMatchHighlights(m_editor);
    m_matches.clear();
    hide();
    if (m_editor) {
        m_editor->setFocus();
    }
}

void LtxFindBar::updateReplaceVisibility(bool visible)
{
    m_replaceRow->setVisible(visible);
    m_btnToggleReplace->setText(visible ? QStringLiteral("▾") : QStringLiteral("▸"));
}

int LtxFindBar::buildSearchFlags() const
{
    int flags = 0;
    if (m_btnCase->isChecked()) {
        flags |= QsciScintillaBase::SCFIND_MATCHCASE;
    }
    if (m_btnWord->isChecked()) {
        flags |= QsciScintillaBase::SCFIND_WHOLEWORD;
    }
    if (m_btnRegex->isChecked()) {
        flags |= QsciScintillaBase::SCFIND_REGEXP | QsciScintillaBase::SCFIND_CXX11REGEX;
    }
    return flags;
}

void LtxFindBar::clearMatchHighlights(LtxEditor *ed) const
{
    if (!ed) {
        return;
    }
    ed->SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kFindIndicator);
    ed->SendScintilla(QsciScintillaBase::SCI_INDICATORCLEARRANGE, 0, ed->length());
}

void LtxFindBar::onEditorTextChanged()
{
    if (isVisible()) {
        refreshMatches();
    }
}

void LtxFindBar::refreshMatches()
{
    m_matches.clear();
    if (!m_editor) {
        updateCountLabel();
        return;
    }

    clearMatchHighlights(m_editor);

    const QString query = m_findEdit->text();
    if (query.isEmpty()) {
        updateCountLabel();
        return;
    }

    const int docLen = m_editor->length();
    if (docLen <= 0) {
        updateCountLabel();
        return;
    }

    m_editor->SendScintilla(QsciScintillaBase::SCI_INDICSETSTYLE, kFindIndicator,
        QsciScintillaBase::INDIC_ROUNDBOX);
    m_editor->SendScintilla(QsciScintillaBase::SCI_INDICSETFORE, kFindIndicator,
        QColor(0xFF, 0xB3, 0x00));
    m_editor->SendScintilla(QsciScintillaBase::SCI_INDICSETALPHA, kFindIndicator, 75);
    m_editor->SendScintilla(QsciScintillaBase::SCI_INDICSETOUTLINEALPHA, kFindIndicator, 150);
    m_editor->SendScintilla(QsciScintillaBase::SCI_INDICSETUNDER, kFindIndicator, true);
    m_editor->SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kFindIndicator);

    const QByteArray utf8 = query.toUtf8();
    const int flags = buildSearchFlags();
    m_editor->SendScintilla(QsciScintillaBase::SCI_SETSEARCHFLAGS, flags);

    int searchFrom = 0;
    while (searchFrom <= docLen && m_matches.size() < kMaxHighlightMatches) {
        m_editor->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, searchFrom, docLen);
        const int found = static_cast<int>(m_editor->SendScintilla(
            QsciScintillaBase::SCI_SEARCHINTARGET, utf8.size(), utf8.constData()));
        if (found < 0) {
            break;
        }

        const int startPos = static_cast<int>(m_editor->SendScintilla(
            QsciScintillaBase::SCI_GETTARGETSTART));
        const int endPos = static_cast<int>(m_editor->SendScintilla(
            QsciScintillaBase::SCI_GETTARGETEND));
        if (endPos > startPos) {
            m_matches.append({startPos, endPos});
            m_editor->SendScintilla(QsciScintillaBase::SCI_INDICATORFILLRANGE,
                startPos, endPos - startPos);
            searchFrom = endPos;
        } else {
            searchFrom = startPos + 1;
        }
    }

    const int selStart = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));
    const int selEnd = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));
    int activeIdx = -1;

    for (int i = 0; i < m_matches.size(); ++i) {
        if (m_matches.at(i).first == selStart && m_matches.at(i).second == selEnd) {
            activeIdx = i;
            break;
        }
    }

    updateCountLabel(activeIdx);
}

void LtxFindBar::updateCountLabel(int activeIndex)
{
    if (m_findEdit->text().isEmpty()) {
        m_countLabel->setText(tr("0 results"));
        return;
    }

    if (m_matches.isEmpty()) {
        m_countLabel->setText(tr("No results"));
        return;
    }

    const QString suffix = (m_matches.size() >= kMaxHighlightMatches)
        ? QStringLiteral("+")
        : QString();

    if (activeIndex >= 0) {
        m_countLabel->setText(QStringLiteral("%1 / %2%3")
            .arg(activeIndex + 1)
            .arg(m_matches.size())
            .arg(suffix));
    } else {
        m_countLabel->setText(QStringLiteral("%1%2 results")
            .arg(m_matches.size())
            .arg(suffix));
    }
}

void LtxFindBar::selectMatchRange(int startPos, int endPos)
{
    if (!m_editor) {
        return;
    }

    const int line = static_cast<int>(m_editor->SendScintilla(
        QsciScintillaBase::SCI_LINEFROMPOSITION, startPos));

    m_editor->ensureLineVisible(line);
    m_editor->SendScintilla(QsciScintillaBase::SCI_SETSEL, startPos, endPos);
    m_editor->SendScintilla(QsciScintillaBase::SCI_SCROLLCARET);

    int activeIdx = -1;

    for (int i = 0; i < m_matches.size(); ++i) {
        if (m_matches.at(i).first == startPos && m_matches.at(i).second == endPos) {
            activeIdx = i;
            break;
        }
    }

    updateCountLabel(activeIdx);
}

/*!
    Selects and scrolls to the next occurrence matching the current query and
    search flags, wrapping around to the start of the document if needed.
*/
void LtxFindBar::findNext()
{
    if (!m_editor || m_findEdit->text().isEmpty()) {
        return;
    }

    const QByteArray utf8 = m_findEdit->text().toUtf8();
    const int docLen = m_editor->length();
    const int selEnd = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));

    m_editor->SendScintilla(QsciScintillaBase::SCI_SETSEARCHFLAGS, buildSearchFlags());
    m_editor->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, selEnd, docLen);
    int found = static_cast<int>(m_editor->SendScintilla(
        QsciScintillaBase::SCI_SEARCHINTARGET, utf8.size(), utf8.constData()));

    if (found < 0 && selEnd > 0) {
        m_editor->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, 0, docLen);
        found = static_cast<int>(m_editor->SendScintilla(
            QsciScintillaBase::SCI_SEARCHINTARGET, utf8.size(), utf8.constData()));
    }

    if (found >= 0) {
        const int s = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETTARGETSTART));
        const int e = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETTARGETEND));
        selectMatchRange(s, e);
    } else {
        updateCountLabel(-1);
    }
}

/*!
    Selects and scrolls to the previous occurrence matching the current query
    and search flags, wrapping around to the end of the document if needed.
*/
void LtxFindBar::findPrevious()
{
    if (!m_editor || m_findEdit->text().isEmpty()) {
        return;
    }

    const QByteArray utf8 = m_findEdit->text().toUtf8();
    const int docLen = m_editor->length();
    const int selStart = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));

    m_editor->SendScintilla(QsciScintillaBase::SCI_SETSEARCHFLAGS, buildSearchFlags());
    m_editor->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, (int)selStart, (int)0);
    int found = static_cast<int>(m_editor->SendScintilla(
        QsciScintillaBase::SCI_SEARCHINTARGET, utf8.size(), utf8.constData()));

    if (found < 0 && selStart < docLen) {
        m_editor->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, (int)docLen, (int)0);
        found = static_cast<int>(m_editor->SendScintilla(
            QsciScintillaBase::SCI_SEARCHINTARGET, utf8.size(), utf8.constData()));
    }

    if (found >= 0) {
        const int s = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETTARGETSTART));
        const int e = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETTARGETEND));
        selectMatchRange(s, e);
    } else {
        updateCountLabel(-1);
    }
}

/*!
    Replaces the current selection if it exactly matches the query and search
    flags, then advances to the next match. Does nothing if the editor is
    read-only.
*/
void LtxFindBar::replaceCurrent()
{
    if (!m_editor || m_editor->isReadOnly() || m_findEdit->text().isEmpty()) {
        return;
    }

    const int selStart = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETSELECTIONSTART));
    const int selEnd = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETSELECTIONEND));
    const QByteArray findUtf8 = m_findEdit->text().toUtf8();

    m_editor->SendScintilla(QsciScintillaBase::SCI_SETSEARCHFLAGS, buildSearchFlags());
    m_editor->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, selStart, selEnd);
    const int found = static_cast<int>(m_editor->SendScintilla(
        QsciScintillaBase::SCI_SEARCHINTARGET, findUtf8.size(), findUtf8.constData()));

    if (found < 0
            || static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETTARGETSTART)) != selStart
            || static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETTARGETEND)) != selEnd) {
        findNext();
        return;
    }

    const QByteArray replUtf8 = m_replaceEdit->text().toUtf8();
    const unsigned int replMsg = m_btnRegex->isChecked()
        ? QsciScintillaBase::SCI_REPLACETARGETRE
        : QsciScintillaBase::SCI_REPLACETARGET;

    m_editor->beginUndoAction();
    const int replacedLen = static_cast<int>(m_editor->SendScintilla(
        replMsg, replUtf8.size(), replUtf8.constData()));
    m_editor->endUndoAction();

    m_editor->SendScintilla(QsciScintillaBase::SCI_SETSEL, selStart, selStart + replacedLen);
    refreshMatches();
    findNext();
}

/*!
    Replaces all occurrences matching the current query and search flags inside
    a single undo action and displays the replacement count. Does nothing if
    the editor is read-only.
*/
void LtxFindBar::replaceAll()
{
    if (!m_editor || m_editor->isReadOnly() || m_findEdit->text().isEmpty()) {
        return;
    }

    const QByteArray findUtf8 = m_findEdit->text().toUtf8();
    const QByteArray replUtf8 = m_replaceEdit->text().toUtf8();
    const int flags = buildSearchFlags();
    const unsigned int replMsg = m_btnRegex->isChecked()
        ? QsciScintillaBase::SCI_REPLACETARGETRE
        : QsciScintillaBase::SCI_REPLACETARGET;

    int count = 0;
    int searchFrom = 0;
    m_editor->beginUndoAction();
    m_editor->SendScintilla(QsciScintillaBase::SCI_SETSEARCHFLAGS, flags);

    while (searchFrom <= m_editor->length()) {
        const int docLen = m_editor->length();
        m_editor->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, searchFrom, docLen);
        const int found = static_cast<int>(m_editor->SendScintilla(
            QsciScintillaBase::SCI_SEARCHINTARGET, findUtf8.size(), findUtf8.constData()));
        if (found < 0) {
            break;
        }

        const int s = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETTARGETSTART));
        const int e = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETTARGETEND));
        const int newLen = static_cast<int>(m_editor->SendScintilla(
            replMsg, replUtf8.size(), replUtf8.constData()));

        ++count;
        searchFrom = (e > s) ? (s + newLen) : (s + newLen + 1);
    }

    m_editor->endUndoAction();
    refreshMatches();
    m_countLabel->setText(tr("Replaced %1").arg(count));
}

/*!
    \reimp
*/
bool LtxFindBar::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_findEdit || watched == m_replaceEdit) && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
            closeBar();
            return true;
        }

        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (watched == m_findEdit) {
                if (ke->modifiers() & Qt::ShiftModifier) {
                    findPrevious();
                } else {
                    findNext();
                }
            } else {
                replaceCurrent();
            }

            return true;
        }
    }

    return QFrame::eventFilter(watched, event);
}

LTX_END_NAMESPACE
