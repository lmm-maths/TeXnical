#include <QLabel>
#include <QSignalBlocker>
#include <QToolButton>

#include <widgets/LtxStatusBar>

LTX_NAMESPACE

/*!
    \class LtxStatusBar
    \inmodule TeXnical
    \brief Displays sidebar toggle, build status, cursor, word count, and encoding info.
*/

/*!
    \fn void LtxStatusBar::sidebarToggled(bool checked)

    This signal is emitted when the Sidebar toggle button changes to \a checked.
*/

/*!
    Constructs an LtxStatusBar with the given \a parent, enabling the size grip
    and initializing all status indicators.
*/
LtxStatusBar::LtxStatusBar(QWidget *parent)
    : QStatusBar(parent)
{
    setObjectName("statusBar");
    setSizeGripEnabled(true);
    setupUi();
}

void LtxStatusBar::setupUi()
{
    m_btnSidebar = new QToolButton(this);
    m_btnSidebar->setText(tr("Sidebar"));
    m_btnSidebar->setCheckable(true);
    m_btnSidebar->setChecked(true);
    m_btnSidebar->setAutoRaise(true);
    m_btnSidebar->setToolTip(tr("Toggle Project Sidebar"));

    m_statusLabel = new QLabel(tr("Ready"), this);

    m_readOnlyLabel = new QLabel(tr("Read-Only"), this);
    QFont roFont = m_readOnlyLabel->font();
    roFont.setBold(true);
    m_readOnlyLabel->setFont(roFont);
    m_readOnlyLabel->setAlignment(Qt::AlignCenter);
    m_readOnlyLabel->setContentsMargins(6, 0, 6, 0);
    m_readOnlyLabel->hide();

    m_wordCountLabel = new QLabel(tr("Words: —"), this);
    m_wordCountLabel->setMinimumWidth(90);
    m_wordCountLabel->setAlignment(Qt::AlignCenter);

    m_cursorLabel = new QLabel(tr("—"), this);
    m_cursorLabel->setMinimumWidth(90);
    m_cursorLabel->setAlignment(Qt::AlignCenter);

    m_encodingLabel = new QLabel(tr("UTF-8"), this);
    m_encodingLabel->setMinimumWidth(52);
    m_encodingLabel->setAlignment(Qt::AlignCenter);

    addWidget(m_btnSidebar);
    addWidget(m_statusLabel, 1);

    addPermanentWidget(m_readOnlyLabel);
    addPermanentWidget(m_wordCountLabel);
    addPermanentWidget(m_cursorLabel);
    addPermanentWidget(m_encodingLabel);

    connect(m_btnSidebar, &QToolButton::toggled,
            this, &LtxStatusBar::sidebarToggled);
}

/*!
    Updates the Sidebar toggle button to \a checked without emitting signals.
*/
void LtxStatusBar::setSidebarChecked(bool checked)
{
    QSignalBlocker blocker(m_btnSidebar);
    m_btnSidebar->setChecked(checked);
}

/*!
    Sets the build status text to \a status, or \c "Ready" if \a status is
    empty.
*/
void LtxStatusBar::setBuildStatus(const QString &status)
{
    m_statusLabel->setText(status.isEmpty() ? tr("Ready") : status);
}

/*!
    Updates the word count indicator to \a words, or displays an em dash when
    \a words is negative.
*/
void LtxStatusBar::setWordCount(int words)
{
    if (words < 0) {
        m_wordCountLabel->setText(tr("Words: —"));
    } else {
        m_wordCountLabel->setText(tr("Words: %1").arg(words));
    }
}

/*!
    Updates the cursor position indicator to 1-based \a line and \a column, or
    displays an em dash when either value is less than or equal to zero.
*/
void LtxStatusBar::setCursorPosition(int line, int column)
{
    if (line <= 0 || column <= 0) {
        m_cursorLabel->setText(tr("—"));
    } else {
        m_cursorLabel->setText(tr("Ln %1, Col %2").arg(line).arg(column));
    }
}

/*!
    Shows or hides the \gui Read-Only indicator according to \a readOnly.
*/
void LtxStatusBar::setReadOnly(bool readOnly)
{
    m_readOnlyLabel->setVisible(readOnly);
}

/*!
    Hides the read-only badge and resets the word count and cursor position
    indicators.
*/
void LtxStatusBar::clearEditorInfo()
{
    setReadOnly(false);
    setWordCount(-1);
    setCursorPosition(0, 0);
}

LTX_END_NAMESPACE
