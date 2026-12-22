#include <algorithm>

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QSet>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <widgets/LtxCommandPalette>
#include <widgets/LtxMenuBar>

LTX_NAMESPACE

namespace
{

bool shouldSkipPaletteDir(const QString &name)
{
    return name.startsWith(QLatin1Char('.'))
        || name == QLatin1String("build")
        || name == QLatin1String("out")
        || name.startsWith(QLatin1String("_minted-"));
}

// scoring system.
int fuzzySubsequenceScore(const QString &haystack, const QString &needle)
{
    if (needle.isEmpty()) return 1;
    const int idx = haystack.indexOf(needle, 0, Qt::CaseInsensitive);
    if (idx == 0) return 120;
    if (idx > 0) {
        const QChar prev = haystack.at(idx - 1);
        const bool wordBoundary = prev.isSpace() || prev == QLatin1Char('/') || prev == QLatin1Char('_')
            || prev == QLatin1Char('-') || prev == QLatin1Char('>');
        return wordBoundary ? 95 : 70;
    }

    // multichar space-separated match
    const QStringList tokens = needle.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tokens.size() > 1) {
        bool allFound = true;
        for (const QString &tok : tokens) {
            if (!haystack.contains(tok, Qt::CaseInsensitive)) {
                allFound = false;
                break;
            }
        }

        if (allFound) return 65;
    }

    // sequential subsequence match (e.g. "rcomp" -> "Recompile")
    int h = 0;
    int n = 0;
    while (h < haystack.size() && n < needle.size()) {
        if (haystack.at(h).toLower() == needle.at(n).toLower()) {
            ++n;
        }
        ++h;
    }

    return (n == needle.size()) ? 35 : -1;
}

}

/*!
    \struct LtxCommandPalette::OpenTabInfo
    \inmodule TeXnical
    \brief Describes an open editor tab supplied to the command palette.
*/

/*!
    \struct LtxCommandPalette::ContextSnapshot
    \inmodule TeXnical
    \brief Captures the IDE state used to populate command palette suggestions.
*/

/*!
    \typedef LtxCommandPalette::ContextProvider
    \brief Callback function returning a \l ContextSnapshot when the palette opens.
*/

/*!
    \class LtxCommandPalette
    \inmodule TeXnical
    \brief Provides a frameless quick-open and command palette popup.

    LtxCommandPalette searches open tabs, project files (up to 2,500 files,
    skipping hidden directories, \c build, \c out, and \c {_minted-*}), open
    and recent projects, indexed labels, bibliography entries, and menu bar
    actions using fuzzy subsequence and multi-token matching.

    Supported query prefixes:
    \list
        \li \c {>} Searches enabled menu bar actions.
        \li \c {@} Searches indexed LaTeX labels.
        \li \c {#} Searches indexed BibTeX citations.
        \li \c {:} Jumps to a 1-based line number in the active editor.
    \endlist
*/

/*!
    \fn void LtxCommandPalette::actionSelected(QAction *action)

    This signal is emitted when the user activates a menu bar \a action entry.
*/

/*!
    \fn void LtxCommandPalette::openFileSelected(const QString &filePath, int line0, int col0)

    This signal is emitted when the user selects a tab, project file, label, or
    citation entry pointing to \a filePath at 0-based coordinates \a line0 and
    \a col0. \a line0 is \c -1 when no specific line is requested.
*/

/*!
    \fn void LtxCommandPalette::openProjectSelected(const QString &dirPath)

    This signal is emitted when the user selects an open or recent project at
    \a dirPath.
*/

/*!
    \fn void LtxCommandPalette::gotoLineSelected(int line1Based)

    This signal is emitted when the user confirms a \c {:<line>} query with a
    valid 1-based line number \a line1Based.
*/

/*!
    Constructs an LtxCommandPalette popup that harvests actions from \a menuBar
    with the given \a parent widget.
*/
LtxCommandPalette::LtxCommandPalette(LtxMenuBar *menuBar, QWidget *parent)
    : QDialog(parent, Qt::Popup | Qt::FramelessWindowHint),
      m_menuBar(menuBar)
{
    setObjectName("commandPalette");
    setMinimumWidth(640);
    setMaximumWidth(760);
    setupUi();
}

void LtxCommandPalette::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(4);

    m_inputEdit = new QLineEdit(this);
    m_inputEdit->setPlaceholderText(
        tr("Search files, tabs, projects...  (> commands, @ labels, # citations, :line)"));
    m_inputEdit->setClearButtonEnabled(true);
    m_inputEdit->installEventFilter(this);

    m_hintLabel = new QLabel(
        tr("Prefixes: > Commands  •  @ Labels  •  # Citations  •  : Line"), this);
    m_hintLabel->setEnabled(false);

    m_resultsTree = new QTreeWidget(this);
    m_resultsTree->setColumnCount(2);
    m_resultsTree->header()->hide();
    m_resultsTree->header()->setStretchLastSection(false);
    m_resultsTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_resultsTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_resultsTree->setRootIsDecorated(false);
    m_resultsTree->setUniformRowHeights(true);
    m_resultsTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_resultsTree->setMinimumHeight(320);
    m_resultsTree->setMaximumHeight(420);

    root->addWidget(m_inputEdit);
    root->addWidget(m_hintLabel);
    root->addWidget(m_resultsTree, 1);

    connect(m_inputEdit, &QLineEdit::textChanged, this, &LtxCommandPalette::onQueryChanged);
    connect(m_resultsTree, &QTreeWidget::itemClicked, this, &LtxCommandPalette::onItemActivated);
    connect(m_resultsTree, &QTreeWidget::itemActivated, this, &LtxCommandPalette::onItemActivated);
}

/*!
    Installs \a provider as the callback used to fetch a fresh
    \l ContextSnapshot each time the palette is opened.
*/
void LtxCommandPalette::setContextProvider(ContextProvider provider)
{
    m_contextProvider = std::move(provider);
}

void LtxCommandPalette::collectActionsRecursive(QMenu *menu, const QString &breadcrumb, const LtxActionList &excluded)
{
    if (!menu) return;

    for (QAction *act : menu->actions()) {
        if (!act || act->isSeparator() || excluded.contains(act)) {
            continue;
        }

        const QString cleanText = QString(act->text()).remove(QLatin1Char('&')).trimmed();
        if (cleanText.isEmpty()) {
            continue;
        }

        if (QMenu *sub = act->menu()) {
            const QString nextCrumb = breadcrumb.isEmpty() ? cleanText : (breadcrumb + QStringLiteral(" › ") + cleanText);
            collectActionsRecursive(sub, nextCrumb, excluded);
            continue;
        }

        if (!act->isEnabled()) {
            continue;
        }

        PaletteItem item;
        item.kind = EntryKind::Action;
        item.category = tr("Command");
        item.title = cleanText;
        item.subtitle = breadcrumb;
        item.shortcutText = act->shortcut().toString(QKeySequence::NativeText);
        item.action = act;
        item.basePriority = 10;
        m_actionItems.append(item);
    }
}

void LtxCommandPalette::scanProjectFiles(const QString &projectDir)
{
    m_projectFileItems.clear();
    m_cachedProjectDir = projectDir;
    if (projectDir.isEmpty()) {
        return;
    }

    const QDir root(projectDir);
    QStringList dirs{QDir::cleanPath(projectDir)};
    constexpr int kMaxFiles = 2500;

    while (!dirs.isEmpty() && m_projectFileItems.size() < kMaxFiles) {
        const QString cur = dirs.takeFirst();
        QDir d(cur);
        const QFileInfoList entries = d.entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (const QFileInfo &fi : entries) {
            if (fi.isDir()) {
                if (!shouldSkipPaletteDir(fi.fileName())) {
                    dirs.append(QDir::cleanPath(fi.absoluteFilePath()));
                }

                continue;
            }

            const QString abs = QDir::cleanPath(fi.absoluteFilePath());
            const QString rel = root.relativeFilePath(abs);
            PaletteItem item;
            item.kind = EntryKind::ProjectFile;
            item.category = tr("File");
            item.title = fi.fileName();
            item.subtitle = rel;
            item.targetPath = abs;
            item.basePriority = 25;
            m_projectFileItems.append(item);
            if (m_projectFileItems.size() >= kMaxFiles) break;
        }
    }
}

void LtxCommandPalette::rebuildIndex()
{
    m_snapshot = m_contextProvider ? m_contextProvider() : ContextSnapshot();

    m_actionItems.clear();
    if (m_menuBar) {
        const LtxActionList excluded = m_menuBar->recentProjectActions();
        for (QAction *topAct : m_menuBar->actions()) {
            if (topAct && topAct->menu()) {
                const QString topTitle = QString(topAct->text()).remove(QLatin1Char('&')).trimmed();
                collectActionsRecursive(topAct->menu(), topTitle, excluded);
            }
        }
    }

    scanProjectFiles(m_snapshot.activeProjectDir);
}

void LtxCommandPalette::positionAtTopCenter()
{
    QWidget *p = parentWidget();
    if (!p) return;
    const QRect parentGeo = p->frameGeometry();
    const int w = qBound(480, p->width() / 2, 720);
    setFixedWidth(w);
    adjustSize();
    const int x = parentGeo.left() + (parentGeo.width() - width()) / 2;
    const int y = parentGeo.top() + 56;
    move(x, y);
}

/*!
    Rebuilds the palette index, centers the popup near the top of the parent
    window, pre-fills the input line with \a prefix, and displays the palette.
*/
void LtxCommandPalette::openWithPrefix(const QString &prefix)
{
    rebuildIndex();
    positionAtTopCenter();

    m_inputEdit->setText(prefix);
    onQueryChanged(prefix);
    show();
    m_inputEdit->setFocus();
    m_inputEdit->setCursorPosition(prefix.size());
}

int LtxCommandPalette::scoreMatch(const PaletteItem &item, const QString &needle) const
{
    if (needle.isEmpty()) {
        return item.basePriority;
    }

    const int sTitle = fuzzySubsequenceScore(item.title, needle);
    const int sSub = item.subtitle.isEmpty() ? -1 : fuzzySubsequenceScore(item.subtitle, needle);
    const int best = qMax(sTitle, (sSub >= 0) ? (sSub - 10) : -1);
    if (best < 0) return -1;
    return best + item.basePriority;
}

void LtxCommandPalette::onQueryChanged(const QString &text)
{
    const QString trimmed = text.trimmed();
    QList<PaletteItem> candidates;

    // either go to Line (:123)
    if (trimmed.startsWith(QLatin1Char(':'))) {
        bool ok = false;
        const int lineNum = trimmed.mid(1).trimmed().toInt(&ok);
        PaletteItem item;
        item.kind = EntryKind::GotoLine;
        item.category = tr("Go to Line");
        item.title = (ok && lineNum > 0)
            ? tr("Jump to line %1").arg(lineNum)
            : tr("Type a line number (1–%1)").arg(qMax(1, m_snapshot.currentEditorLineCount));
        item.line = ok ? lineNum : -1;
        candidates.append(item);
    }

    // or commands (>...)
    else if (trimmed.startsWith(QLatin1Char('>'))) {
        const QString needle = trimmed.mid(1).trimmed();
        for (const PaletteItem &act : std::as_const(m_actionItems)) {
            if (scoreMatch(act, needle) >= 0) {
                candidates.append(act);
            }
        }
    }

    // or labels (@...)
    else if (trimmed.startsWith(QLatin1Char('@'))) {
        const QString needle = trimmed.mid(1).trimmed();
        for (const LtxLabelEntry &lbl : std::as_const(m_snapshot.labels)) {
            PaletteItem item;
            item.kind = EntryKind::Label;
            item.category = tr("Label");
            item.title = lbl.key;
            item.subtitle = QStringLiteral("%1:%2  %3")
                                .arg(QFileInfo(lbl.filePath).fileName())
                                .arg(lbl.line + 1)
                                .arg(lbl.context);
            item.targetPath = lbl.filePath;
            item.line = lbl.line;
            item.col = lbl.column;
            item.basePriority = 30;
            if (scoreMatch(item, needle) >= 0) {
                candidates.append(item);
            }
        }
    }

    // or BibTeX Citations (#...)
    else if (trimmed.startsWith(QLatin1Char('#'))) {
        const QString needle = trimmed.mid(1).trimmed();
        for (const LtxBibEntry &bib : std::as_const(m_snapshot.bibEntries)) {
            PaletteItem item;
            item.kind = EntryKind::BibEntry;
            item.category = tr("Citation");
            item.title = bib.key;
            item.subtitle = QStringLiteral("%1  %2 (%3)").arg(bib.author, bib.title, bib.year).trimmed();
            item.targetPath = bib.filePath;
            item.line = bib.line;
            item.col = bib.column;
            item.basePriority = 30;
            if (scoreMatch(item, needle) >= 0) {
                candidates.append(item);
            }
        }
    }

    // or Search Everywhere (Open Tabs -> Project Files -> Open/Recent Projects -> Labels/Citations -> Actions)
    else {
        const QString needle = trimmed;
        QSet<QString> seenOpenPaths;

        for (const OpenTabInfo &tab : std::as_const(m_snapshot.openTabs)) {
            seenOpenPaths.insert(tab.filePath);
            PaletteItem item;
            item.kind = EntryKind::OpenTab;
            item.category = tr("Open Tab");
            item.title = (tab.modified ? QStringLiteral("* ") : QString()) + QFileInfo(tab.filePath).fileName();
            item.subtitle = tab.projectDir.isEmpty() ? tab.filePath : QDir(tab.projectDir).relativeFilePath(tab.filePath);
            item.targetPath = tab.filePath;
            item.basePriority = 45;
            if (scoreMatch(item, needle) >= 0) candidates.append(item);
        }

        for (const PaletteItem &pf : std::as_const(m_projectFileItems)) {
            if (seenOpenPaths.contains(pf.targetPath)) continue;
            if (scoreMatch(pf, needle) >= 0) candidates.append(pf);
        }

        for (const QString &proj : std::as_const(m_snapshot.openProjectDirs)) {
            PaletteItem item;
            item.kind = EntryKind::OpenProject;
            item.category = tr("Open Project");
            item.title = QFileInfo(proj).fileName();
            item.subtitle = proj;
            item.targetPath = proj;
            item.basePriority = 35;
            if (scoreMatch(item, needle) >= 0) candidates.append(item);
        }

        for (const QString &rec : std::as_const(m_snapshot.recentProjectDirs)) {
            if (m_snapshot.openProjectDirs.contains(rec)) continue;
            PaletteItem item;
            item.kind = EntryKind::RecentProject;
            item.category = tr("Recent Project");
            item.title = QFileInfo(rec).fileName();
            item.subtitle = rec;
            item.targetPath = rec;
            item.basePriority = 20;
            if (scoreMatch(item, needle) >= 0) candidates.append(item);
        }

        if (!needle.isEmpty()) {
            for (const LtxLabelEntry &lbl : std::as_const(m_snapshot.labels)) {
                PaletteItem item;
                item.kind = EntryKind::Label;
                item.category = tr("Label");
                item.title = lbl.key;
                item.subtitle = QStringLiteral("%1:%2").arg(QFileInfo(lbl.filePath).fileName()).arg(lbl.line + 1);
                item.targetPath = lbl.filePath;
                item.line = lbl.line;
                item.col = lbl.column;
                item.basePriority = 15;
                if (scoreMatch(item, needle) >= 0) candidates.append(item);
            }

            for (const LtxBibEntry &bib : std::as_const(m_snapshot.bibEntries)) {
                PaletteItem item;
                item.kind = EntryKind::BibEntry;
                item.category = tr("Citation");
                item.title = bib.key;
                item.subtitle = bib.title;
                item.targetPath = bib.filePath;
                item.line = bib.line;
                item.col = bib.column;
                item.basePriority = 15;
                if (scoreMatch(item, needle) >= 0) candidates.append(item);
            }

            for (const PaletteItem &act : std::as_const(m_actionItems)) {
                if (scoreMatch(act, needle) >= 0) candidates.append(act);
            }
        }
    }

    const QString scoreNeedle = (trimmed.startsWith(QLatin1Char('>'))
        || trimmed.startsWith(QLatin1Char('@'))
        || trimmed.startsWith(QLatin1Char('#')))
            ? trimmed.mid(1).trimmed()
            : trimmed;

    if (!scoreNeedle.isEmpty() && !trimmed.startsWith(QLatin1Char(':'))) {
        std::sort(candidates.begin(), candidates.end(), [this, &scoreNeedle](const PaletteItem &a, const PaletteItem &b) {
            const int sa = scoreMatch(a, scoreNeedle);
            const int sb = scoreMatch(b, scoreNeedle);
            if (sa != sb) return sa > sb;
            return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
        });
    }

    m_resultsTree->setUpdatesEnabled(false);
    m_resultsTree->clear();

    const int limit = qMin(80, candidates.size());
    for (int i = 0; i < limit; ++i) {
        const PaletteItem &it = candidates.at(i);
        const QString leftText = it.subtitle.isEmpty()
            ? QStringLiteral("[%1]  %2").arg(it.category, it.title)
            : QStringLiteral("[%1]  %2  —  %3").arg(it.category, it.title, it.subtitle);
        auto *row = new QTreeWidgetItem(m_resultsTree);
        row->setText(0, leftText);
        row->setText(1, it.shortcutText);
        row->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        row->setData(0, Qt::UserRole, static_cast<int>(it.kind));
        row->setData(0, Qt::UserRole + 1, it.targetPath);
        row->setData(0, Qt::UserRole + 2, it.line);
        row->setData(0, Qt::UserRole + 3, it.col);
        row->setData(0, Qt::UserRole + 4, QVariant::fromValue(reinterpret_cast<quintptr>(it.action)));
    }

    m_resultsTree->setUpdatesEnabled(true);
    if (m_resultsTree->topLevelItemCount() > 0) {
        m_resultsTree->setCurrentItem(m_resultsTree->topLevelItem(0));
    }
}

void LtxCommandPalette::onItemActivated(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!item) return;

    const auto kind = static_cast<EntryKind>(item->data(0, Qt::UserRole).toInt());
    const QString path = item->data(0, Qt::UserRole + 1).toString();
    const int line = item->data(0, Qt::UserRole + 2).toInt();
    const int col = item->data(0, Qt::UserRole + 3).toInt();
    QAction *act = reinterpret_cast<QAction *>(item->data(0, Qt::UserRole + 4).value<quintptr>());

    hide();

    switch (kind) {
    case EntryKind::Action:
        if (act) emit actionSelected(act);
        break;
    case EntryKind::OpenTab:
    case EntryKind::ProjectFile:
    case EntryKind::Label:
    case EntryKind::BibEntry:
        if (!path.isEmpty()) emit openFileSelected(path, line, col);
        break;
    case EntryKind::OpenProject:
    case EntryKind::RecentProject:
        if (!path.isEmpty()) emit openProjectSelected(path);
        break;
    case EntryKind::GotoLine:
        if (line > 0) emit gotoLineSelected(line);
        break;
    }
}

/*!
    \reimp
*/
bool LtxCommandPalette::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_inputEdit && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
            hide();
            return true;
        }

        if (ke->key() == Qt::Key_Down || ke->key() == Qt::Key_Up
            || ke->key() == Qt::Key_PageDown || ke->key() == Qt::Key_PageUp) {
            const int total = m_resultsTree->topLevelItemCount();

            if (total > 0) {
                int cur = m_resultsTree->indexOfTopLevelItem(m_resultsTree->currentItem());
                if (cur < 0) cur = 0;
                int step = (ke->key() == Qt::Key_Down) ? 1
                    : (ke->key() == Qt::Key_Up) ? -1
                    : (ke->key() == Qt::Key_PageDown) ? 8 : -8;
                const int next = qBound(0, cur + step, total - 1);
                m_resultsTree->setCurrentItem(m_resultsTree->topLevelItem(next));
                m_resultsTree->scrollToItem(m_resultsTree->topLevelItem(next));
            }

            return true;
        }

        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (QTreeWidgetItem *cur = m_resultsTree->currentItem()) {
                onItemActivated(cur, 0);
            }

            return true;
        }
    }

    return QDialog::eventFilter(watched, event);
}

LTX_END_NAMESPACE
