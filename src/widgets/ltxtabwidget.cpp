#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QMimeData>
#include <QUrl>

#include <widgets/LtxTabBar>
#include <widgets/LtxTabWidget>

LTX_NAMESPACE

/*!
    \class LtxTabWidget
    \inmodule TeXnical
    \brief Manages open \l LtxEditor tabs for a single project.

    LtxTabWidget wraps \l LtxTabBar, handles duplicate-tab detection, displays
    dirty-state indicators and file icons, prompts to save modified buffers on
    close, and accepts dropped local files.
*/

/*!
    \fn void LtxTabWidget::currentEditorChanged(LtxEditor *editor)

    This signal is emitted when the active tab's \a editor changes.
*/

/*!
    \fn void LtxTabWidget::cursorPositionChanged(int line, int column)

    This signal is emitted with the 1-based \a line and \a column when the
    cursor moves in the active editor.
*/

/*!
    \fn void LtxTabWidget::editorModificationChanged(bool modified)

    This signal is emitted when the active editor's \a modified state changes.
*/

/*!
    \fn void LtxTabWidget::editorTextChanged()

    This signal is emitted whenever text changes in any open editor tab.
*/

/*!
    \fn void LtxTabWidget::tabCountChanged(int count)

    This signal is emitted when the number of open tabs changes to \a count.
*/

/*!
    \fn void LtxTabWidget::editorOpened(const QString &filePath)

    This signal is emitted after a new tab is opened for \a filePath.
*/

/*!
    \fn void LtxTabWidget::editorClosed(const QString &filePath)

    This signal is emitted after the tab for \a filePath is closed.
*/

/*!
    \fn void LtxTabWidget::saveEditorRequested(LtxEditor *editor)

    This signal is emitted when the user chooses to save \a editor while
    closing a modified tab.
*/

/*!
    \fn void LtxTabWidget::filesDropped(const QStringList &filePaths)

    This signal is emitted when local \a filePaths are dropped onto the widget.
*/

/*!
    Constructs an LtxTabWidget with the given \a parent and installs an
    \l LtxTabBar.
*/
LtxTabWidget::LtxTabWidget(QWidget *parent)
    : QTabWidget(parent),
      m_bar(new LtxTabBar(this))
{
    setAcceptDrops(true);
    setObjectName("tabWidget");
    setTabBar(m_bar);

    connect(m_bar, &QTabBar::tabCloseRequested,
            this, &LtxTabWidget::closeTabAt);
    connect(m_bar, &LtxTabBar::closeTabRequested,
            this, &LtxTabWidget::closeTabAt);
    connect(m_bar, &LtxTabBar::closeOtherTabsRequested,
            this, &LtxTabWidget::closeOtherTabs);
    connect(m_bar, &LtxTabBar::closeAllTabsRequested,
            this, &LtxTabWidget::closeAllTabs);
    connect(m_bar, &LtxTabBar::copyFilePathRequested,
            this, &LtxTabWidget::onCopyFilePathRequested);
    connect(this, &QTabWidget::currentChanged, this, [this](int) {
        emit currentEditorChanged(currentEditor());
    });
}

/*!
    Opens \a filePath in a new tab with optional display \a title, or activates
    the existing tab if \a filePath is already open.

    Returns the opened or activated \l LtxEditor, or \c nullptr if opening
    \a filePath fails.
*/
LtxEditor *LtxTabWidget::openEditor(const QString &filePath, const QString &title)
{
    if (!filePath.isEmpty()) {
        const int existing = findTabByPath(filePath);
        if (existing >= 0) {
            setCurrentIndex(existing);
            widget(existing)->setFocus();
            return editorAt(existing);
        }
    }

    LtxEditor *editor = new LtxEditor(this);
    if (!filePath.isEmpty() && !editor->openFile(filePath)) {
        delete editor;
        return nullptr;
    }

    connect(editor, &QsciScintilla::cursorPositionChanged, this, [this, editor](int line, int col) {
        if (currentWidget() == editor) {
            emit cursorPositionChanged(line + 1, col + 1);
        }
    });

    connect(editor, &QsciScintilla::modificationChanged, this, [this, editor](bool modified) {
        const int idx = indexOf(editor);
        if (idx >= 0) {
            const QString baseName = QFileInfo(editor->filePath()).fileName();
            setTabText(idx, modified ? ("*" + baseName) : baseName);
        }

        if (currentWidget() == editor) {
            emit editorModificationChanged(modified);
        }
    });

    connect(editor, &QsciScintilla::textChanged,
            this, &LtxTabWidget::editorTextChanged);

    QString tabTitle = title;
    if (tabTitle.isEmpty()) {
        tabTitle = filePath.isEmpty() ? tr("Untitled") : QFileInfo(filePath).fileName();
    }

    QFileIconProvider provider;
    const QIcon icon = filePath.isEmpty()
        ? provider.icon(QFileIconProvider::File)
        : provider.icon(QFileInfo(filePath));

    const int idx = addTab(editor, icon, tabTitle);
    setTabToolTip(idx, editor->filePath());
    setCurrentIndex(idx);
    editor->setFocus();

    emit tabCountChanged(count());
    emit editorOpened(filePath);
    return editor;
}

/*!
    Returns the \l LtxEditor in the currently selected tab, or \c nullptr if
    no tab is open.
*/
LtxEditor *LtxTabWidget::currentEditor() const
{
    return qobject_cast<LtxEditor *>(currentWidget());
}

/*!
    Returns the \l LtxEditor at tab \a index, or \c nullptr if \a index is out
    of range.
*/
LtxEditor *LtxTabWidget::editorAt(int index) const
{
    return qobject_cast<LtxEditor *>(widget(index));
}

/*!
    Returns the index of the tab editing \a filePath (matched by absolute
    path), or \c -1 if no tab matches.
*/
int LtxTabWidget::findTabByPath(const QString &filePath) const
{
    if (filePath.isEmpty()) {
        return -1;
    }

    const QString absTarget = QFileInfo(filePath).absoluteFilePath();
    for (int i = 0; i < count(); ++i) {
        if (LtxEditor *ed = editorAt(i)) {
            if (ed->filePath() == absTarget) {
                return i;
            }
        }
    }

    return -1;
}

/*!
    Closes the tab matching \a filePath if it is currently open.
*/
void LtxTabWidget::closeTabByPath(const QString &filePath)
{
    const int idx = findTabByPath(filePath);
    if (idx >= 0) {
        closeTabAt(idx);
    }
}

/*!
    Prompts to save if modified and closes the tab at \a index. Aborts if the
    user cancels saving.
*/
void LtxTabWidget::closeTabAt(int index)
{
    if (index < 0 || index >= count()) {
        return;
    }

    auto *w = qobject_cast<LtxEditor*>(widget(index));
    const QString path = w->filePath();
    if (!confirmAndSaveIfDirty(w)) { return; }
    removeTab(index);
    delete w;

    emit tabCountChanged(count());
    emit editorClosed(path);
}

/*!
    Closes all tabs except the one at \a keepIndex, prompting to save modified
    tabs and aborting if the user cancels.
*/
void LtxTabWidget::closeOtherTabs(int keepIndex)
{
    if (keepIndex < 0 || keepIndex >= count()) {
        return;
    }

    QWidget *keep = widget(keepIndex);
    for (int i = count() - 1; i >= 0; --i) {
        if (widget(i) != keep) {
            auto *w = qobject_cast<LtxEditor*>(widget(i));
            const QString path = w->filePath();
            if (!confirmAndSaveIfDirty(w)) { return; }
            removeTab(i);
            delete w;
            emit editorClosed(path);
        }
    }

    emit tabCountChanged(count());
}

/*!
    Closes all open tabs, prompting to save modified tabs and aborting if the
    user cancels.
*/
void LtxTabWidget::closeAllTabs()
{
    while (count() > 0) {
        auto *w = qobject_cast<LtxEditor*>(widget(count() - 1));
        const QString path = w->filePath();
        if (!confirmAndSaveIfDirty(w)) { return; }
        removeTab(count() - 1);
        delete w;
        emit editorClosed(path);
    }

    emit tabCountChanged(count());
}

bool LtxTabWidget::confirmAndSaveIfDirty(LtxEditor *ed)
{
    if (!ed || !ed->isModified()) {
        return true;
    }

    const QString name = ed->filePath().isEmpty()
        ? tr("Untitled")
        : QFileInfo(ed->filePath()).fileName();
    const QMessageBox::StandardButton choice = QMessageBox::question(
        this,
        tr("Unsaved Changes"),
        tr("Save changes to '%1' before closing?").arg(name),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save
    );

    if (choice == QMessageBox::Cancel) {
        return false;
    }

    if (choice == QMessageBox::Save) {
        emit saveEditorRequested(ed);
        return !ed->isModified();
    }

    return true; // Discard, dont be fooled by the fact that (int)(true) == 1
}

/*!
    Returns a list of tab widgets selected according to \a mode relative to the
    current tab index.
*/
QList<QWidget *> LtxTabWidget::acquire(AcquireMode mode) const
{
    QList<QWidget *> result;
    const int n = count();
    const int cur = currentIndex();

    if (mode == AllTabs) {
        for (int i = 0; i < n; ++i) {
            result.append(widget(i));
        }
    } else if (mode == ToTheLeft) {
        for (int i = 0; i < cur; ++i) {
            result.append(widget(i));
        }
    } else if (mode == ToTheRight) {
        for (int i = cur + 1; i < n; ++i) {
            result.append(widget(i));
        }
    } else if (mode == ExceptCurrent) {
        for (int i = 0; i < n; ++i) {
            if (i != cur) {
                result.append(widget(i));
            }
        }
    }

    return result;
}

/*!
    \reimp
*/
void LtxTabWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

/*!
    \reimp
*/
void LtxTabWidget::dropEvent(QDropEvent *event)
{
    const QMimeData *mimeData = event->mimeData();
    if (!mimeData || !mimeData->hasUrls()) {
        QTabWidget::dropEvent(event);
        return;
    }

    QStringList files;
    for (const QUrl &url : mimeData->urls()) {
        if (url.isLocalFile()) {
            files << url.toLocalFile();
        }
    }

    if (!files.isEmpty()) {
        event->acceptProposedAction();
        emit filesDropped(files);
        return;
    }

    QTabWidget::dropEvent(event);
}

void LtxTabWidget::onCopyFilePathRequested(int index)
{
    if (index < 0 || index >= count()) {
        return;
    }

    LtxEditor *ed = editorAt(index);
    const QString path = ed->filePath();
    if (!path.isEmpty()) {
        QGuiApplication::clipboard()->setText(path);
    }
}

LTX_END_NAMESPACE
