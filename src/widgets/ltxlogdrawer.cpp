#include <QtConcurrentRun>
#include <QAbstractItemView>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QStringConverter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <widgets/LtxLogDrawer>

LTX_NAMESPACE

namespace
{

bool isWholeWordBoundary(const QString &line, int start, int len)
{
    auto isWord = [](QChar c) {
        return c.isLetterOrNumber() || c == QLatin1Char('_');
    };

    if (start > 0 && isWord(line.at(start - 1))) {
        return false;
    }

    const int end = start + len;

    if (end < line.size() && isWord(line.at(end))) {
        return false;
    }

    return true;
}

bool shouldSkipSearchDir(const QString &name)
{
    return name.startsWith(QLatin1Char('.'))
        || name == QLatin1String("build")
        || name == QLatin1String("out")
        || name.startsWith(QLatin1String("_minted-"));
}

bool isLikelyBinaryExtension(const QString &suffix)
{
    static const QSet<QString> kBinaryExts = {
        QStringLiteral("pdf"), QStringLiteral("png"), QStringLiteral("jpg"),
        QStringLiteral("jpeg"), QStringLiteral("gif"), QStringLiteral("bmp"),
        QStringLiteral("ico"), QStringLiteral("gz"), QStringLiteral("zip"),
        QStringLiteral("tar"), QStringLiteral("xz"), QStringLiteral("7z"),
        QStringLiteral("aux"), QStringLiteral("fdb_latexmk"), QStringLiteral("fls"),
        QStringLiteral("toc"), QStringLiteral("lof"), QStringLiteral("lot"),
        QStringLiteral("out"), QStringLiteral("xdv"), QStringLiteral("dvi"),
        QStringLiteral("ps"), QStringLiteral("eps"), QStringLiteral("pk"),
        QStringLiteral("tfm"), QStringLiteral("pfb"), QStringLiteral("otf"),
        QStringLiteral("ttf"), QStringLiteral("woff"), QStringLiteral("woff2"),
        QStringLiteral("exe"), QStringLiteral("dll"), QStringLiteral("so"),
        QStringLiteral("dylib"), QStringLiteral("o"), QStringLiteral("a")
    };

    return kBinaryExts.contains(suffix.toLower());
}

QVector<LtxSearchFileResult> executeProjectSearch(const QString &projectDir, const QString &query,
    const QString &filterText, bool caseSensitive, bool wholeWord, bool useRegex,
    const QHash<QString, QString> &openBuffers, const std::shared_ptr<std::atomic_bool> &cancelFlag)
{
    QVector<LtxSearchFileResult> results;
    if (projectDir.isEmpty() || query.isEmpty()) {
        return results;
    }

    QRegularExpression regex;
    if (useRegex) {
        regex = QRegularExpression(
            query,
            caseSensitive ? QRegularExpression::NoPatternOption
                : QRegularExpression::CaseInsensitiveOption);

        if (!regex.isValid()) {
            return results;
        }
    }

    QStringList filterGlobs;
    const QStringList rawGlobs = filterText.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &g : rawGlobs) {
        const QString trimmed = g.trimmed();
        if (!trimmed.isEmpty()) {
            filterGlobs.append(trimmed);
        }
    }

    constexpr int kMaxTotalHits = 2000;
    constexpr qint64 kMaxFileBytes = 4 * 1024 * 1024;
    int totalHits = 0;

    const QDir rootDir(projectDir);
    QStringList dirsToScan;
    dirsToScan.append(QDir::cleanPath(projectDir));

    while (!dirsToScan.isEmpty() && totalHits < kMaxTotalHits) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            break;
        }

        const QString curDirPath = dirsToScan.takeFirst();
        QDir curDir(curDirPath);
        const QFileInfoList entries = curDir.entryInfoList(
            QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);

        for (const QFileInfo &fi : entries) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                break;
            }

            if (totalHits >= kMaxTotalHits) {
                break;
            }

            const QString absPath = QDir::cleanPath(fi.absoluteFilePath());
            if (fi.isDir()) {
                if (!shouldSkipSearchDir(fi.fileName())) {
                    dirsToScan.append(absPath);
                }

                continue;
            }

            if (!filterGlobs.isEmpty() && !QDir::match(filterGlobs, fi.fileName())) {
                continue;
            }

            if (isLikelyBinaryExtension(fi.suffix())) {
                continue;
            }

            QString content;
            auto bufIt = openBuffers.constFind(absPath);
            if (bufIt != openBuffers.constEnd()) {
                content = bufIt.value();
            } else {
                if (fi.size() > kMaxFileBytes) {
                    continue;
                }

                QFile f(absPath);
                if (!f.open(QIODevice::ReadOnly)) {
                    continue;
                }

                const QByteArray raw = f.readAll();
                if (raw.left(1024).contains('\0')) {
                    continue;
                }

                auto toUtf16 = QStringDecoder(QStringDecoder::Utf8);
                content = toUtf16(raw);
            }

            const QStringList lines = content.split(QLatin1Char('\n'));
            LtxSearchFileResult fileRes;
            fileRes.filePath = absPath;
            fileRes.relPath = rootDir.relativeFilePath(absPath);

            const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;

            for (int lineIdx = 0; lineIdx < lines.size(); ++lineIdx) {
                QString lineText = lines.at(lineIdx);
                if (lineText.endsWith(QLatin1Char('\r'))) {
                    lineText.chop(1);
                }

                if (useRegex) {
                    QRegularExpressionMatchIterator it = regex.globalMatch(lineText);
                    while (it.hasNext()) {
                        const QRegularExpressionMatch m = it.next();
                        const int col = static_cast<int>(m.capturedStart());
                        const int len = static_cast<int>(m.capturedLength());
                        if (len <= 0) {
                            continue;
                        }

                        if (wholeWord && !isWholeWordBoundary(lineText, col, len)) {
                            continue;
                        }

                        fileRes.hits.append({lineIdx, col, len, lineText.trimmed()});
                        ++totalHits;
                        if (totalHits >= kMaxTotalHits) {
                            break;
                        }
                    }
                } else {
                    int from = 0;
                    while (from < lineText.size()) {
                        const int idx = lineText.indexOf(query, from, cs);
                        if (idx < 0) {
                            break;
                        }

                        const int len = query.size();
                        if (!wholeWord || isWholeWordBoundary(lineText, idx, len)) {
                            fileRes.hits.append({lineIdx, idx, len, lineText.trimmed()});
                            ++totalHits;
                            if (totalHits >= kMaxTotalHits) {
                                break;
                            }
                        }

                        from = idx + len;
                    }
                }

                if (totalHits >= kMaxTotalHits) {
                    break;
                }
            }

            if (!fileRes.hits.isEmpty()) {
                results.append(std::move(fileRes));
            }
        }
    }

    return results;
}

}

/*!
    \class LtxLogDrawer
    \inmodule TeXnical
    \brief Provides a tabbed drawer for build diagnostics, raw logs, and project search.

    LtxLogDrawer displays parsed \l LtxLogEntry items in a sortable-style
    table, streams raw compilation or package-installation output, presents a
    banner for missing LaTeX packages, and performs cancellable asynchronous
    text or regular-expression searches across the active project (up to 2,000
    matches, skipping binary extensions and files larger than 4 MiB).
*/

/*!
    \fn void LtxLogDrawer::closeRequested()

    This signal is emitted when the user clicks the drawer's close button.
*/

/*!
    \fn void LtxLogDrawer::issueActivated(const QString &file, int line)

    This signal is emitted when the user double-clicks a diagnostic row for
    \a file at \a line.
*/

/*!
    \fn void LtxLogDrawer::changePackageLocationRequested()

    This signal is emitted when the user clicks the button to change the
    package installation directory on the missing-packages banner.
*/

/*!
    \fn void LtxLogDrawer::installPackagesRequested(const QStringList &files)

    This signal is emitted when the user requests installation of the missing
    package \a files listed in the banner.
*/

/*!
    \fn void LtxLogDrawer::searchMatchActivated(const QString &filePath, int line0, int col0, int len)

    This signal is emitted when the user activates a search hit in \a filePath
    at 0-based coordinates (\a line0, \a col0) with length \a len.
*/

/*!
    Constructs an LtxLogDrawer with the given \a parent.
*/
LtxLogDrawer::LtxLogDrawer(QWidget *parent)
    : QWidget(parent),
      m_errorCount(0),
      m_warningCount(0)
{
    setObjectName("logDrawer");
    m_searchWatcher = new QFutureWatcher<QVector<LtxSearchFileResult>>(this);
    setupUi();
    connectSignals();
}

/*!
    Destroys the LtxLogDrawer, cancelling any active project search and waiting
    for its worker future to finish.
*/
LtxLogDrawer::~LtxLogDrawer()
{
    stopProjectSearch();
    if (m_searchWatcher->isRunning()) {
        m_searchWatcher->waitForFinished();
    }
}

void LtxLogDrawer::setupUi()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // first comes the header bar
    QWidget *header = new QWidget(this);
    QHBoxLayout *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(6, 2, 6, 2);
    headerLayout->setSpacing(6);

    QLabel *titleLabel = new QLabel(tr("Logs & Issues"), header);
    QFont boldFont = titleLabel->font();
    boldFont.setBold(true);
    titleLabel->setFont(boldFont);

    m_summaryLabel = new QLabel(tr("0 errors, 0 warnings"), header);
    m_summaryLabel->setEnabled(false);

    m_btnClear = new QPushButton(tr("Clear"), header);
    m_btnClear->setFlat(true);

    m_btnClose = new QPushButton(tr("×"), header);
    m_btnClose->setFlat(true);
    m_btnClose->setFixedWidth(24);
    m_btnClose->setToolTip(tr("Hide Drawer"));

    headerLayout->addWidget(titleLabel);
    headerLayout->addWidget(m_summaryLabel);
    headerLayout->addStretch();
    headerLayout->addWidget(m_btnClear);
    headerLayout->addWidget(m_btnClose);

    // then the missing packages banner
    m_pkgBanner = new QFrame(this);
    m_pkgBanner->setFrameShape(QFrame::StyledPanel);
    QHBoxLayout *pkgLayout = new QHBoxLayout(m_pkgBanner);
    pkgLayout->setContentsMargins(8, 4, 8, 4);
    pkgLayout->setSpacing(6);

    m_pkgLabel = new QLabel(m_pkgBanner);
    m_pkgLabel->setWordWrap(true);

    m_btnChangeLocation = new QPushButton(tr("Change Folder..."), m_pkgBanner);
    m_btnInstallPkg = new QPushButton(tr("Install && Recompile"), m_pkgBanner);
    m_btnDismissPkg = new QPushButton(tr("×"), m_pkgBanner);
    m_btnDismissPkg->setFlat(true);
    m_btnDismissPkg->setFixedWidth(24);
    m_btnDismissPkg->setToolTip(tr("Dismiss"));

    pkgLayout->addWidget(m_pkgLabel, 1);
    pkgLayout->addWidget(m_btnChangeLocation);
    pkgLayout->addWidget(m_btnInstallPkg);
    pkgLayout->addWidget(m_btnDismissPkg);

    m_pkgBanner->hide();

    // the the tabs such as Issues, Raw Log, Project Search
    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);

    m_issuesTable = new QTableWidget(0, 4, m_tabs);
    m_issuesTable->setHorizontalHeaderLabels({tr("Type"), tr("File"), tr("Line"), tr("Message")});
    m_issuesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_issuesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_issuesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_issuesTable->verticalHeader()->setVisible(false);
    m_issuesTable->horizontalHeader()->setStretchLastSection(true);
    m_issuesTable->setColumnWidth(0, 80);
    m_issuesTable->setColumnWidth(1, 160);
    m_issuesTable->setColumnWidth(2, 60);

    m_rawLogEdit = new QPlainTextEdit(m_tabs);
    m_rawLogEdit->setReadOnly(true);
    m_rawLogEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    // then the (currently last) tab Search in Project
    m_searchTab = new QWidget(m_tabs);
    auto *searchLayout = new QVBoxLayout(m_searchTab);
    searchLayout->setContentsMargins(6, 6, 6, 4);
    searchLayout->setSpacing(4);

    auto *controlsRow = new QHBoxLayout();
    controlsRow->setSpacing(4);

    m_searchQueryEdit = new QLineEdit(m_searchTab);
    m_searchQueryEdit->setPlaceholderText(tr("Search in project files..."));

    m_searchFilterEdit = new QLineEdit(m_searchTab);
    m_searchFilterEdit->setPlaceholderText(tr("Files (e.g. *.tex, *.bib)"));
    m_searchFilterEdit->setMaximumWidth(180);

    m_btnSearchCase = new QToolButton(m_searchTab);
    m_btnSearchCase->setText(QStringLiteral("Aa"));
    m_btnSearchCase->setCheckable(true);
    m_btnSearchCase->setToolTip(tr("Match Case"));

    m_btnSearchWord = new QToolButton(m_searchTab);
    m_btnSearchWord->setText(QStringLiteral("W"));
    m_btnSearchWord->setCheckable(true);
    m_btnSearchWord->setToolTip(tr("Match Whole Word"));

    m_btnSearchRegex = new QToolButton(m_searchTab);
    m_btnSearchRegex->setText(QStringLiteral(".*"));
    m_btnSearchRegex->setCheckable(true);
    m_btnSearchRegex->setToolTip(tr("Regular Expression"));

    m_btnRunSearch = new QPushButton(tr("Search"), m_searchTab);
    m_btnStopSearch = new QPushButton(tr("Stop"), m_searchTab);
    m_btnStopSearch->setEnabled(false);

    m_searchStatusLabel = new QLabel(m_searchTab);
    m_searchStatusLabel->setEnabled(false);

    controlsRow->addWidget(m_searchQueryEdit, 2);
    controlsRow->addWidget(m_searchFilterEdit, 1);
    controlsRow->addWidget(m_btnSearchCase);
    controlsRow->addWidget(m_btnSearchWord);
    controlsRow->addWidget(m_btnSearchRegex);
    controlsRow->addWidget(m_btnRunSearch);
    controlsRow->addWidget(m_btnStopSearch);
    controlsRow->addWidget(m_searchStatusLabel);

    m_searchTree = new QTreeWidget(m_searchTab);
    m_searchTree->setHeaderHidden(true);
    m_searchTree->setUniformRowHeights(true);
    m_searchTree->setSelectionMode(QAbstractItemView::SingleSelection);

    searchLayout->addLayout(controlsRow);
    searchLayout->addWidget(m_searchTree, 1);

    m_tabs->addTab(m_issuesTable, tr("Issues"));
    m_tabs->addTab(m_rawLogEdit, tr("Raw Log"));
    m_tabs->addTab(m_searchTab, tr("Search in Project"));

    mainLayout->addWidget(header);
    mainLayout->addWidget(m_pkgBanner);
    mainLayout->addWidget(m_tabs, 1);
}

void LtxLogDrawer::connectSignals()
{
    connect(m_btnClear, &QPushButton::clicked,
            this, &LtxLogDrawer::clear);
    connect(m_btnClose, &QPushButton::clicked,
            this, &LtxLogDrawer::closeRequested);
    connect(m_issuesTable, &QTableWidget::cellDoubleClicked,
            this, &LtxLogDrawer::onCellDoubleClicked);
    connect(m_btnChangeLocation, &QPushButton::clicked,
            this, &LtxLogDrawer::changePackageLocationRequested);
    connect(m_btnDismissPkg, &QPushButton::clicked,
            this, &LtxLogDrawer::hidePackageBanner);
    connect(m_btnInstallPkg, &QPushButton::clicked, this, [this]() {
        if (!m_missingFiles.isEmpty()) {
            emit installPackagesRequested(m_missingFiles);
        }
    });

    connect(m_searchQueryEdit, &QLineEdit::returnPressed,
            this, &LtxLogDrawer::startProjectSearch);
    connect(m_searchFilterEdit, &QLineEdit::returnPressed,
            this, &LtxLogDrawer::startProjectSearch);
    connect(m_btnRunSearch, &QPushButton::clicked,
            this, &LtxLogDrawer::startProjectSearch);
    connect(m_btnStopSearch, &QPushButton::clicked,
            this, &LtxLogDrawer::stopProjectSearch);
    connect(m_searchWatcher, &QFutureWatcher<QVector<LtxSearchFileResult>>::finished,
            this, &LtxLogDrawer::onSearchFinished);
    connect(m_searchTree, &QTreeWidget::itemClicked,
            this, &LtxLogDrawer::onSearchItemActivated);
    connect(m_searchTree, &QTreeWidget::itemActivated,
            this, &LtxLogDrawer::onSearchItemActivated);
}

/*!
    Replaces the Issues table with \a entries, recalculates error and warning
    counts, and updates the summary label.
*/
void LtxLogDrawer::setEntries(const QList<LtxLogEntry> &entries)
{
    m_issuesTable->setRowCount(0);
    m_errorCount = 0;
    m_warningCount = 0;

    m_issuesTable->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const LtxLogEntry &entry = entries.at(i);

        QString typeText;
        QColor typeColor;
        switch (entry.severity) {
        case LtxLogEntry::Error:
            typeText = tr("Error");
            typeColor = QColor(200, 45, 45);
            ++m_errorCount;
            break;
        case LtxLogEntry::Warning:
            typeText = tr("Warning");
            typeColor = QColor(195, 130, 20);
            ++m_warningCount;
            break;
        case LtxLogEntry::BadBox:
            typeText = tr("Bad Box");
            typeColor = palette().color(QPalette::PlaceholderText);
            break;
        }

        QTableWidgetItem *typeItem = new QTableWidgetItem(typeText);
        typeItem->setForeground(typeColor);
        typeItem->setData(Qt::UserRole, entry.file);
        typeItem->setData(Qt::UserRole + 1, entry.line);

        QTableWidgetItem *fileItem = new QTableWidgetItem(entry.file);
        QTableWidgetItem *lineItem = new QTableWidgetItem(entry.line > 0 ? QString::number(entry.line) : QString());
        lineItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        QTableWidgetItem *msgItem = new QTableWidgetItem(entry.message);

        m_issuesTable->setItem(i, 0, typeItem);
        m_issuesTable->setItem(i, 1, fileItem);
        m_issuesTable->setItem(i, 2, lineItem);
        m_issuesTable->setItem(i, 3, msgItem);
    }

    updateSummaryLabel();
}

/*!
    Replaces the contents of the Raw Log tab with \a logText.
*/
void LtxLogDrawer::setRawLog(const QString &logText)
{
    m_rawLogEdit->setPlainText(logText);
}

/*!
    Clears the Issues table, raw log text, error and warning counts, and hides
    the missing-packages banner.
*/
void LtxLogDrawer::clear()
{
    m_issuesTable->setRowCount(0);
    m_rawLogEdit->clear();
    m_errorCount = 0;
    m_warningCount = 0;
    updateSummaryLabel();
    hidePackageBanner();
}

/*!
    Returns the number of error entries currently displayed in the Issues table.
*/
int LtxLogDrawer::errorCount() const
{
    return m_errorCount;
}

/*!
    Returns the number of warning entries currently displayed in the Issues
    table.
*/
int LtxLogDrawer::warningCount() const
{
    return m_warningCount;
}

void LtxLogDrawer::onCellDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    QTableWidgetItem *typeItem = m_issuesTable->item(row, 0);
    if (!typeItem) {
        return;
    }

    const QString file = typeItem->data(Qt::UserRole).toString();
    const int line = typeItem->data(Qt::UserRole + 1).toInt();
    if (!file.isEmpty() || line > 0) {
        emit issueActivated(file, line);
    }
}

void LtxLogDrawer::updateSummaryLabel()
{
    m_summaryLabel->setText(tr("%1 errors, %2 warnings").arg(m_errorCount).arg(m_warningCount));
}

/*!
    Appends \a chunk to the end of the Raw Log view and scrolls to keep the
    cursor visible.
*/
void LtxLogDrawer::appendRawLog(const QString &chunk)
{
    if (chunk.isEmpty()) {
        return;
    }

    QTextCursor cursor = m_rawLogEdit->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(chunk);
    m_rawLogEdit->setTextCursor(cursor);
    m_rawLogEdit->ensureCursorVisible();
}

/*!
    Displays the missing-packages banner listing \a files and the installation
    destination \a targetDir. Hides the banner if \a files is empty.
*/
void LtxLogDrawer::showMissingPackages(const QStringList &files, const QString &targetDir)
{
    m_missingFiles = files;
    if (m_missingFiles.isEmpty()) {
        hidePackageBanner();
        return;
    }

    m_pkgLabel->setText(tr("Missing: %1  |  Install destination: %2")
        .arg(m_missingFiles.join(QStringLiteral(", ")), targetDir));
    m_btnInstallPkg->setEnabled(true);
    m_btnInstallPkg->setText(tr("Install && Recompile"));
    m_btnChangeLocation->setEnabled(true);
    m_pkgBanner->show();
}

/*!
    Clears the stored missing package list and hides the missing-packages
    banner.
*/
void LtxLogDrawer::hidePackageBanner()
{
    m_missingFiles.clear();
    m_pkgBanner->hide();
}

/*!
    Updates banner button states and label text to reflect whether a package
    installation is in progress (\a installing). Switches to the Raw Log tab
    when \a installing is \c true.
*/
void LtxLogDrawer::setInstallingPackage(bool installing)
{
    m_btnInstallPkg->setEnabled(!installing);
    m_btnDismissPkg->setEnabled(!installing);
    m_btnChangeLocation->setEnabled(!installing);
    m_btnInstallPkg->setText(installing ? tr("Installing...") : tr("Install && Recompile"));
    if (installing) {
        m_tabs->setCurrentWidget(m_rawLogEdit);
    }
}

/*!
    Activates the Raw Log tab.
*/
void LtxLogDrawer::showRawLogTab()
{
    m_tabs->setCurrentWidget(m_rawLogEdit);
}

/*!
    Sets \a projectDir as the root for project-wide searches. Passing an empty
    path stops any running search and clears the search results tree.
*/
void LtxLogDrawer::setProjectDirectory(const QString &projectDir)
{
    m_projectDir = projectDir;
    if (m_projectDir.isEmpty()) {
        stopProjectSearch();
        m_searchTree->clear();
        m_searchStatusLabel->clear();
    }
}

/*!
    Installs \a provider so project searches inspect unsaved in-memory buffer
    contents instead of stale on-disk copies for open files.
*/
void LtxLogDrawer::setOpenBuffersProvider(OpenBuffersProvider provider)
{
    m_openBuffersProvider = std::move(provider);
}

/*!
    Switches to the Search in Project tab, optionally populates the query field
    with \a initialQuery, focuses the input, and selects its text.
*/
void LtxLogDrawer::focusProjectSearch(const QString &initialQuery)
{
    m_tabs->setCurrentWidget(m_searchTab);

    if (!initialQuery.isEmpty()) {
        m_searchQueryEdit->setText(initialQuery);
    }

    m_searchQueryEdit->setFocus();
    m_searchQueryEdit->selectAll();
}

/*!
    Starts an asynchronous search across \l projectDirectory for the current
    query, filename filter globs, and search options. Cancels any prior search
    and validates regular expressions before starting.
*/
void LtxLogDrawer::startProjectSearch()
{
    const QString query = m_searchQueryEdit->text();
    if (m_projectDir.isEmpty() || query.isEmpty()) {
        return;
    }

    stopProjectSearch();
    if (m_searchWatcher->isRunning()) {
        m_searchWatcher->waitForFinished();
    }

    if (m_btnSearchRegex->isChecked()) {
        const QRegularExpression testRe(query);
        if (!testRe.isValid()) {
            m_searchStatusLabel->setText(tr("Invalid regex: %1").arg(testRe.errorString()));
            return;
        }
    }

    m_searchTree->clear();
    m_searchStatusLabel->setText(tr("Searching..."));
    m_btnRunSearch->setEnabled(false);
    m_btnStopSearch->setEnabled(true);

    const QHash<QString, QString> openBuffers = m_openBuffersProvider
        ? m_openBuffersProvider()
        : QHash<QString, QString>();

    m_searchCancel = std::make_shared<std::atomic_bool>(false);
    auto cancelToken = m_searchCancel;

    const QString projDir = m_projectDir;
    const QString filterText = m_searchFilterEdit->text();
    const bool cs = m_btnSearchCase->isChecked();
    const bool ww = m_btnSearchWord->isChecked();
    const bool rx = m_btnSearchRegex->isChecked();

    m_searchWatcher->setFuture(QtConcurrent::run([=]() {
        return executeProjectSearch(projDir, query, filterText, cs, ww, rx, openBuffers, cancelToken);
    }));
}

/*!
    Signals any active background project search to stop as soon as possible.
*/
void LtxLogDrawer::stopProjectSearch()
{
    if (m_searchCancel) {
        m_searchCancel->store(true, std::memory_order_relaxed);
    }
}

void LtxLogDrawer::onSearchFinished()
{
    m_btnRunSearch->setEnabled(true);
    m_btnStopSearch->setEnabled(false);

    const QVector<LtxSearchFileResult> results = m_searchWatcher->result();
    int totalHits = 0;

    m_searchTree->setUpdatesEnabled(false);
    m_searchTree->clear();

    for (const LtxSearchFileResult &fileRes : results) {
        auto *fileItem = new QTreeWidgetItem(m_searchTree);
        fileItem->setText(0, tr("%1 (%2)")
            .arg(fileRes.relPath)
            .arg(fileRes.hits.size()));
        QFont f = fileItem->font(0);
        f.setBold(true);
        fileItem->setFont(0, f);

        for (const LtxSearchHit &hit : fileRes.hits) {
            auto *hitItem = new QTreeWidgetItem(fileItem);
            hitItem->setText(0, QStringLiteral("Ln %1, Col %2:  %3")
                .arg(hit.line0 + 1)
                .arg(hit.col0 + 1)
                .arg(hit.preview));
            hitItem->setData(0, Qt::UserRole, fileRes.filePath);
            hitItem->setData(0, Qt::UserRole + 1, hit.line0);
            hitItem->setData(0, Qt::UserRole + 2, hit.col0);
            hitItem->setData(0, Qt::UserRole + 3, hit.length);
            ++totalHits;
        }

        fileItem->setExpanded(true);
    }

    m_searchTree->setUpdatesEnabled(true);
    m_searchStatusLabel->setText(
        tr("%1 matches in %2 files").arg(totalHits).arg(results.size()));
}

void LtxLogDrawer::onSearchItemActivated(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!item) {
        return;
    }
    const QString filePath = item->data(0, Qt::UserRole).toString();
    if (filePath.isEmpty()) {
        return;
    }
    const int line0 = item->data(0, Qt::UserRole + 1).toInt();
    const int col0 = item->data(0, Qt::UserRole + 2).toInt();
    const int len = item->data(0, Qt::UserRole + 3).toInt();
    emit searchMatchActivated(filePath, line0, col0, len);
}

/*!
    Returns a command name (such as \c {\foo}) or package name extracted from
    the currently selected diagnostic message in the Issues table, or an empty
    string if none can be identified.
*/
QString LtxLogDrawer::selectedDiagnosticHelpHint() const
{
    if (!m_issuesTable) {
        return QString();
    }

    const int row = m_issuesTable->currentRow();
    if (row < 0) {
        return QString();
    }

    QTableWidgetItem *msgItem = m_issuesTable->item(row, 3);
    if (!msgItem) {
        return QString();
    }

    const QString msg = msgItem->text();

    // prefer \\command mentioned in error message
    const int bsIdx = msg.indexOf(QLatin1Char('\\'));
    if (bsIdx >= 0 && bsIdx + 1 < msg.size()) {
        int end = bsIdx + 1;
        while (end < msg.size() && (msg.at(end).isLetter() || msg.at(end) == QLatin1Char('@'))) {
            ++end;
        }
        if (end > bsIdx + 1) {
            return msg.mid(bsIdx, end - bsIdx);
        }
    }

    // fallback is "Package <name> Warning:"
    static const QString pkgPrefix = QStringLiteral("Package ");
    if (msg.startsWith(pkgPrefix)) {
        const int sp = msg.indexOf(QLatin1Char(' '), pkgPrefix.size());
        if (sp > pkgPrefix.size()) {
            return msg.mid(pkgPrefix.size(), sp - pkgPrefix.size());
        }
    }
    return QString();
}

LTX_END_NAMESPACE
