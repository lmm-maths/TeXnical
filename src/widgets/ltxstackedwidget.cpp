#include <QDir>
#include <QFileInfo>

#include <widgets/LtxStackedWidget>
#include <widgets/LtxTabWidget>
#include <widgets/LtxWelcomeWidget>

LTX_NAMESPACE

/*!
    \class LtxStackedWidget
    \inmodule TeXnical
    \brief Manages per-project \l LtxTabWidget stacks alongside the welcome view.

    LtxStackedWidget displays \l LtxWelcomeWidget when no project is open and
    switches between dedicated \l LtxTabWidget instances keyed by normalized
    project directory path as projects are opened and activated.
*/

/*!
    \fn void LtxStackedWidget::tabCountChanged(int count)

    This signal is emitted when the active project's open tab \a count changes.
*/

/*!
    \fn void LtxStackedWidget::currentEditorChanged(LtxEditor *editor)

    This signal is emitted when the active \a editor changes, or with
    \c nullptr when no editor is active.
*/

/*!
    \fn void LtxStackedWidget::filesDropped(const QStringList &filePaths)

    This signal is forwarded when local \a filePaths are dropped onto a project
    tab widget.
*/

/*!
    \fn void LtxStackedWidget::cursorPositionChanged(int line, int column)

    This signal is forwarded with the 1-based \a line and \a column of the
    active editor's cursor.
*/

/*!
    \fn void LtxStackedWidget::editorModificationChanged(bool modified)

    This signal is forwarded when the active editor's \a modified state changes.
*/

/*!
    \fn void LtxStackedWidget::editorOpened(const QString &filePath)

    This signal is forwarded when an editor tab is opened for \a filePath.
*/

/*!
    \fn void LtxStackedWidget::editorClosed(const QString &filePath)

    This signal is forwarded when an editor tab for \a filePath is closed.
*/

/*!
    \fn void LtxStackedWidget::editorTextChanged()

    This signal is forwarded whenever text changes in any open editor tab.
*/

/*!
    \fn void LtxStackedWidget::saveEditorRequested(LtxEditor *editor)

    This signal is forwarded when closing a dirty tab requests saving
    \a editor.
*/

QString LtxStackedWidget::normalizeKey(const QString &projectDir)
{
    if (projectDir.isEmpty()) {
        return QString();
    }

    return QDir::cleanPath(QFileInfo(projectDir).absoluteFilePath());
}

/*!
    Constructs an LtxStackedWidget with the given \a parent, initially showing
    the embedded \l LtxWelcomeWidget.
*/
LtxStackedWidget::LtxStackedWidget(QWidget *parent)
    : QStackedWidget(parent),
      m_welcomeWidget(new LtxWelcomeWidget(this))
{
    addWidget(m_welcomeWidget);
    setCurrentIndex(0);
    setObjectName("stackedWidget");
}

/*!
    Returns the embedded \l LtxWelcomeWidget displayed when no project is open.
*/
LtxWelcomeWidget *LtxStackedWidget::welcomeWidget() const
{
    return m_welcomeWidget;
}

/*!
    Returns \c true if at least one project tab stack is registered; otherwise
    returns \c false.
*/
bool LtxStackedWidget::hasAnyProject() const
{
    return !m_projectTabs.isEmpty();
}

/*!
    Returns \c true if any registered project tab stack has at least one open
    tab; otherwise returns \c false.
*/
bool LtxStackedWidget::hasAnyOpenFiles() const
{
    for (auto it = m_projectTabs.cbegin(); it != m_projectTabs.cend(); ++it) {
        if (it.value() && it.value()->count() > 0) {
            return true;
        }
    }
    return false;
}

/*!
    Ensures a valid project \l LtxTabWidget is visible if one exists (preferring
    a stack with open tabs), or falls back to showing \l welcomeWidget() and
    emitting \l currentEditorChanged() with \c nullptr and \l tabCountChanged()
    with \c 0.
*/
void LtxStackedWidget::updatePage()
{
    if (LtxTabWidget *curTabs = qobject_cast<LtxTabWidget *>(currentWidget())) {
        if (m_projectTabs.values().contains(curTabs)) {
            m_welcomeWidget->hide();
            return;
        }
    }

    LtxTabWidget *fallbackTabs = nullptr;
    for (auto it = m_projectTabs.cbegin(); it != m_projectTabs.cend(); ++it) {
        LtxTabWidget *tabs = it.value();
        if (!tabs) {
            continue;
        }

        if (tabs->count() > 0) {
            fallbackTabs = tabs;
            break;
        }

        if (!fallbackTabs) {
            fallbackTabs = tabs;
        }
    }

    if (fallbackTabs) {
        m_welcomeWidget->hide();
        setCurrentWidget(fallbackTabs);
        emit currentEditorChanged(fallbackTabs->currentEditor());
        emit tabCountChanged(fallbackTabs->count());
        return;
    }

    m_welcomeWidget->show();
    setCurrentWidget(m_welcomeWidget);
    emit currentEditorChanged(nullptr);
    emit tabCountChanged(0);
}

/*!
    Returns the \l LtxTabWidget associated with \a projectDir, creating and
    connecting a new one if needed, and makes it the current page.
*/
LtxTabWidget *LtxStackedWidget::ensureProjectTabs(const QString &projectDir)
{
    const QString key = normalizeKey(projectDir);
    if (m_projectTabs.contains(key)) {
        LtxTabWidget *existing = m_projectTabs.value(key);
        m_welcomeWidget->hide();
        setCurrentWidget(existing);
        return existing;
    }

    auto *tabs = new LtxTabWidget(this);
    m_projectTabs.insert(key, tabs);
    addWidget(tabs);
    m_welcomeWidget->hide();
    setCurrentWidget(tabs);

    connect(tabs, &LtxTabWidget::tabCountChanged, this, [this, tabs](int count) {
        if (count > 0 && currentWidget() == m_welcomeWidget) {
            m_welcomeWidget->hide();
            setCurrentWidget(tabs);
        }

        if (currentWidget() == tabs) {
            emit tabCountChanged(count);
        }
    });

    connect(tabs, &LtxTabWidget::currentEditorChanged, this, [this, tabs](LtxEditor *editor) {
        if (currentWidget() == tabs) {
            emit currentEditorChanged(editor);
        }
    });

    connect(tabs, &LtxTabWidget::filesDropped,
            this, &LtxStackedWidget::filesDropped);
    connect(tabs, &LtxTabWidget::cursorPositionChanged,
            this, &LtxStackedWidget::cursorPositionChanged);
    connect(tabs, &LtxTabWidget::editorModificationChanged,
            this, &LtxStackedWidget::editorModificationChanged);
    connect(tabs, &LtxTabWidget::editorOpened,
            this, &LtxStackedWidget::editorOpened);
    connect(tabs, &LtxTabWidget::editorClosed,
            this, &LtxStackedWidget::editorClosed);
    connect(tabs, &LtxTabWidget::editorTextChanged,
            this, &LtxStackedWidget::editorTextChanged);
    connect(tabs, &LtxTabWidget::saveEditorRequested,
            this, &LtxStackedWidget::saveEditorRequested);

    return tabs;
}

/*!
    Activates the \l LtxTabWidget for \a projectDir if present, emitting
    \l currentEditorChanged() and \l tabCountChanged(). Falls back to
    \l updatePage() when other projects exist, or shows \l welcomeWidget() when
    none are open.
*/
void LtxStackedWidget::setCurrentProject(const QString &projectDir)
{
    const QString key = normalizeKey(projectDir);
    if (LtxTabWidget *tabs = m_projectTabs.value(key, nullptr)) {
        m_welcomeWidget->hide();
        setCurrentWidget(tabs);
        emit currentEditorChanged(tabs->currentEditor());
        emit tabCountChanged(tabs->count());
        return;
    }

    if (hasAnyProject() || hasAnyOpenFiles()) {
        updatePage();
        return;
    }

    m_welcomeWidget->show();
    setCurrentWidget(m_welcomeWidget);
    emit currentEditorChanged(nullptr);
    emit tabCountChanged(0);
}

/*!
    Attempts to close all tabs in the \l LtxTabWidget for \a projectDir and
    removes the stack if all tabs close. Returns \c false if the user cancels
    closing an unsaved tab; otherwise returns \c true.
*/
bool LtxStackedWidget::removeProject(const QString &projectDir)
{
    const QString key = normalizeKey(projectDir);
    LtxTabWidget *tabs = m_projectTabs.value(key, nullptr);
    if (!tabs) {
        return true;
    }

    tabs->closeAllTabs();
    if (tabs->count() > 0) {
        // user canceled
        return false;
    }

    m_projectTabs.remove(key);
    removeWidget(tabs);
    tabs->deleteLater();

    updatePage();
    return true;
}

/*!
    Returns the currently displayed \l LtxTabWidget, or \c nullptr if the
    welcome page is active.
*/
LtxTabWidget *LtxStackedWidget::currentTabWidget() const
{
    return qobject_cast<LtxTabWidget *>(currentWidget());
}

/*!
    Returns the normalized directory paths of all registered project tab stacks.
*/
QStringList LtxStackedWidget::projectDirectories() const
{
    return m_projectTabs.keys();
}

/*!
    Returns the \l LtxTabWidget registered for \a projectDir, or \c nullptr if
    none exists.
*/
LtxTabWidget *LtxStackedWidget::tabWidgetForProject(const QString &projectDir) const
{
    return m_projectTabs.value(normalizeKey(projectDir), nullptr);
}

LTX_END_NAMESPACE
