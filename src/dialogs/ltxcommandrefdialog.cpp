#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

#include <dialogs/LtxCommandRefDialog>
#include <editor/LtxCwlDatabase>

LTX_NAMESPACE

/*!
    \class LtxCommandRefDialog
    \inmodule TeXnical
    \brief The LtxCommandRefDialog class provides an offline reference browser for
    LaTeX commands and environments.

    LtxCommandRefDialog indexes commands and environments from
    \l LtxCwlDatabase and allows users to filter entries by search text,
    providing package, or editing mode (text, math, tabular, or environments
    only). Selecting an entry displays its scope badges, syntax signatures,
    associated packages, and extended documentation.

    Internal documentation links use the custom \c ltx:// URL scheme, with
    \c ltx://cmd/ navigating to another command and \c ltx://pkg/ filtering the
    list by package.

    \sa LtxCwlDatabase
*/

/*!
    \fn void LtxCommandRefDialog::insertSnippetRequested(const QString &snippet, bool isEnvironment)

    This signal is emitted when the user requests to insert the currently
    selected entry into the editor. If \a isEnvironment is \c true, \a snippet
    refers to an environment name; otherwise, it refers to a command.
*/

/*!
    Constructs a command reference dialog with the given \a parent.

    The dialog builds its package index from \l LtxCwlDatabase, populates the
    entry list, and opens on the overview page.
*/
LtxCommandRefDialog::LtxCommandRefDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("LaTeX Command & Environment Reference"));
    resize(860, 560);

    buildPackageIndex();
    setupUi();
    rebuildList();
    showOverviewPage();
}

void LtxCommandRefDialog::buildPackageIndex()
{
    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    for (const QString &cmd : db.allCommands()) {
        const QStringList pkgs = db.commandPackages(cmd);
        for (const QString &pkg : pkgs) {
            m_packageCommands[pkg].append(cmd);
        }
    }
}

void LtxCommandRefDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    auto *filterRow = new QHBoxLayout();
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Type to filter..."));
    m_searchEdit->setClearButtonEnabled(true);

    m_pkgFilter = new QComboBox(this);
    m_pkgFilter->addItem(tr("All Packages"), QString());
    m_pkgFilter->addItem(tr("Core LaTeX2e / Essentials"), QStringLiteral("__CORE__"));
    QStringList pkgs = m_packageCommands.keys();
    pkgs.sort(Qt::CaseInsensitive);
    for (const QString &p : std::as_const(pkgs)) {
        m_pkgFilter->addItem(p, p);
    }

    m_scopeFilter = new QComboBox(this);
    m_scopeFilter->addItem(tr("All Modes"), QStringLiteral("all"));
    m_scopeFilter->addItem(tr("Text Mode"), QStringLiteral("text"));
    m_scopeFilter->addItem(tr("Math Mode"), QStringLiteral("math"));
    m_scopeFilter->addItem(tr("Tabular"), QStringLiteral("tabular"));
    m_scopeFilter->addItem(tr("Environments Only"), QStringLiteral("env"));

    filterRow->addWidget(m_searchEdit, 2);
    filterRow->addWidget(m_pkgFilter, 1);
    filterRow->addWidget(m_scopeFilter);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    m_list = new QListWidget(splitter);
    m_list->setUniformItemSizes(true);

    m_browser = new QTextBrowser(splitter);
    m_browser->setOpenLinks(false);

    splitter->addWidget(m_list);
    splitter->addWidget(m_browser);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);

    auto *bottomRow = new QHBoxLayout();
    m_btnInsert = new QPushButton(tr("Insert into Editor"), this);
    m_btnInsert->setEnabled(false);

    auto *btnHome = new QPushButton(tr("Overview"), this);
    auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(closeBox, &QDialogButtonBox::rejected, this, &QDialog::accept);

    bottomRow->addWidget(btnHome);
    bottomRow->addWidget(m_btnInsert);
    bottomRow->addStretch();
    bottomRow->addWidget(closeBox);

    root->addLayout(filterRow);
    root->addWidget(splitter, 1);
    root->addLayout(bottomRow);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &LtxCommandRefDialog::rebuildList);
    connect(m_pkgFilter, &QComboBox::currentIndexChanged, this, &LtxCommandRefDialog::rebuildList);
    connect(m_scopeFilter, &QComboBox::currentIndexChanged, this, &LtxCommandRefDialog::rebuildList);
    connect(m_list, &QListWidget::currentItemChanged, this, &LtxCommandRefDialog::onItemSelected);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this]() { onInsertClicked(); });
    connect(m_browser, &QTextBrowser::anchorClicked, this, &LtxCommandRefDialog::onAnchorClicked);
    connect(m_btnInsert, &QPushButton::clicked, this, &LtxCommandRefDialog::onInsertClicked);
    connect(btnHome, &QPushButton::clicked, this, &LtxCommandRefDialog::openOverview);
}

void LtxCommandRefDialog::rebuildList()
{
    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    const QString needle = m_searchEdit->text().trimmed();
    const QString pkg = m_pkgFilter->currentData().toString();
    const QString scope = m_scopeFilter->currentData().toString();

    m_list->setUpdatesEnabled(false);
    m_list->clear();

    constexpr int kMaxItems = 600;
    int added = 0;

    if (scope != QLatin1String("env")) {
        for (const QString &cmd : db.allCommands()) {
            if (added >= kMaxItems) {
                break;
            }
            if (pkg == QLatin1String("__CORE__")) {
                if (!db.isCoreCommand(cmd)) continue;
            } else if (!pkg.isEmpty()) {
                if (!db.commandPackages(cmd).contains(pkg)) continue;
            }

            if (scope != QLatin1String("all")) {
                const auto flags = db.commandScope(cmd.toUtf8());
                if (scope == QLatin1String("math") && !(flags & LtxCwlDatabase::ScopeMath)) continue;
                if (scope == QLatin1String("text") && !(flags & LtxCwlDatabase::ScopeText)) continue;
                if (scope == QLatin1String("tabular") && !(flags & LtxCwlDatabase::ScopeTabular)) continue;
            }

            if (!needle.isEmpty()) {
                const bool matchName = cmd.contains(needle, Qt::CaseInsensitive);
                const bool matchDoc = !matchName && db.commandDoc(cmd).contains(needle, Qt::CaseInsensitive);
                if (!matchName && !matchDoc) {
                    continue;
                }
            }

            auto *item = new QListWidgetItem(cmd, m_list);
            item->setData(Qt::UserRole, cmd);
            item->setData(Qt::UserRole + 1, false);
            ++added;
        }
    }

    if (pkg.isEmpty() && (scope == QLatin1String("all") || scope == QLatin1String("env"))) {
        for (const QString &env : db.allEnvironments()) {
            if (added >= kMaxItems) {
                break;
            }

            if (!needle.isEmpty() && !env.contains(needle, Qt::CaseInsensitive)) {
                continue;
            }

            auto *item = new QListWidgetItem(tr("%1 (env)").arg(env), m_list);
            item->setData(Qt::UserRole, env);
            item->setData(Qt::UserRole + 1, true);
            ++added;
        }
    }

    m_list->setUpdatesEnabled(true);
}

/*!
    Clears all active filters, disables the insert button, displays the
    overview page, and moves keyboard focus to the search field.
*/
void LtxCommandRefDialog::openOverview()
{
    m_searchEdit->clear();
    m_pkgFilter->setCurrentIndex(0);
    m_scopeFilter->setCurrentIndex(0);
    m_selectedToken.clear();
    m_btnInsert->setEnabled(false);
    showOverviewPage();
    m_searchEdit->setFocus();
}

/*!
    Opens the reference page matching \a rawToken.

    Resolution is attempted in the following order:
    \list 1
        \li Exact command match (retrying without a trailing \c * if needed).
        \li Exact environment name match.
        \li Exact package name match, which applies the corresponding package filter.
        \li Substring fallback search in the entry list.
    \endlist

    If \a rawToken is empty or whitespace only, openOverview() is called.
*/
void LtxCommandRefDialog::openForToken(const QString &rawToken)
{
    const QString tok = rawToken.trimmed();
    if (tok.isEmpty()) {
        openOverview();
        return;
    }

    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    m_pkgFilter->setCurrentIndex(0);
    m_scopeFilter->setCurrentIndex(0);

    // Exact command match (or without trailing '*')
    QString cmdCandidate = tok;
    if (cmdCandidate.startsWith(QLatin1Char('\\'))) {
        if (!db.isKnownCommand(cmdCandidate.toUtf8()) && cmdCandidate.endsWith(QLatin1Char('*'))) {
            cmdCandidate.chop(1);
        }

        if (db.isKnownCommand(cmdCandidate.toUtf8())) {
            m_searchEdit->setText(cmdCandidate);
            for (int i = 0; i < m_list->count(); ++i) {
                QListWidgetItem *it = m_list->item(i);
                if (!it->data(Qt::UserRole + 1).toBool()
                    && it->data(Qt::UserRole).toString() == cmdCandidate) {
                    m_list->setCurrentItem(it);
                    return;
                }
            }

            showCommandPage(cmdCandidate);
            return;
        }
    }

    // Environment match
    if (db.allEnvironments().contains(tok)) {
        m_searchEdit->setText(tok);
        for (int i = 0; i < m_list->count(); ++i) {
            QListWidgetItem *it = m_list->item(i);
            if (it->data(Qt::UserRole + 1).toBool()
                && it->data(Qt::UserRole).toString() == tok) {
                m_list->setCurrentItem(it);
                return;
            }
        }

        showEnvironmentPage(tok);
        return;
    }

    // Package name match (e.g. from log diagnostic "Package biblatex Warning")
    const int pkgIdx = m_pkgFilter->findData(tok);
    if (pkgIdx >= 0) {
        m_searchEdit->clear();
        m_pkgFilter->setCurrentIndex(pkgIdx);
        if (m_list->count() > 0) {
            m_list->setCurrentRow(0);
        }

        return;
    }

    // Fallback substring filter
    m_searchEdit->setText(tok);
    if (m_list->count() > 0) {
        m_list->setCurrentRow(0);
    } else {
        showOverviewPage();
    }

    m_searchEdit->setFocus();
}

void LtxCommandRefDialog::onItemSelected(QListWidgetItem *current, QListWidgetItem *previous)
{
    Q_UNUSED(previous);
    if (!current) {
        m_selectedToken.clear();
        m_btnInsert->setEnabled(false);
        return;
    }

    m_selectedToken = current->data(Qt::UserRole).toString();
    m_selectedIsEnv = current->data(Qt::UserRole + 1).toBool();
    m_btnInsert->setEnabled(!m_selectedToken.isEmpty());

    if (m_selectedIsEnv) {
        showEnvironmentPage(m_selectedToken);
    } else {
        showCommandPage(m_selectedToken);
    }
}

void LtxCommandRefDialog::onAnchorClicked(const QUrl &url)
{
    if (url.scheme() == QLatin1String("ltx")) {
        if (url.host() == QLatin1String("cmd")) {
            openForToken(url.path().mid(1));
        } else if (url.host() == QLatin1String("pkg")) {
            const QString pkg = url.path().mid(1);
            const int idx = m_pkgFilter->findData(pkg);
            if (idx >= 0) {
                m_searchEdit->clear();
                m_pkgFilter->setCurrentIndex(idx);
                if (m_list->count() > 0) {
                    m_list->setCurrentRow(0);
                }
            }
        }
    }
}

void LtxCommandRefDialog::onInsertClicked()
{
    if (m_selectedToken.isEmpty()) {
        return;
    }

    emit insertSnippetRequested(m_selectedToken, m_selectedIsEnv);
}

void LtxCommandRefDialog::showOverviewPage()
{
    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    const QString html = QStringLiteral(
        "<h2>LaTeX2e &amp; Package Command Reference</h2>"
        "<p>Offline reference indexed from <b>%1</b> commands and <b>%2</b> environments.</p>"
        "<h3>Quick Tips</h3>"
        "<ul>"
        "<li><b>F1</b> on a <code>\\command</code> or <code>\\begin{env}</code> opens its reference page.</li>"
        "<li><b>Ctrl+F1</b> peeks the signature tooltip directly at the text caret.</li>"
        "<li><b>Shift+F1</b> enters interactive <i>What's This?</i> inspection mode.</li>"
        "</ul>"
        "<h3>Common Starting Points</h3>"
        "<p>"
        "<a href='ltx://cmd/\\documentclass'>\\documentclass</a> &bull; "
        "<a href='ltx://cmd/\\usepackage'>\\usepackage</a> &bull; "
        "<a href='ltx://cmd/\\section'>\\section</a> &bull; "
        "<a href='ltx://cmd/\\label'>\\label</a> &bull; "
        "<a href='ltx://cmd/\\ref'>\\ref</a> &bull; "
        "<a href='ltx://cmd/\\cite'>\\cite</a> &bull; "
        "<a href='ltx://cmd/\\includegraphics'>\\includegraphics</a> &bull; "
        "<a href='ltx://cmd/\\frac'>\\frac</a>"
        "</p>")
        .arg(db.allCommands().size())
        .arg(db.allEnvironments().size());
    m_browser->setHtml(html);
}

void LtxCommandRefDialog::showCommandPage(const QString &cmd)
{
    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    const QStringList sigs = db.commandSignatures(cmd);
    const QStringList pkgs = db.commandPackages(cmd);
    const QString doc = db.commandDoc(cmd);
    const auto scope = db.commandScope(cmd.toUtf8());

    QStringList scopeBadges;
    if (scope & LtxCwlDatabase::ScopeText) scopeBadges << tr("Text");
    if (scope & LtxCwlDatabase::ScopeMath) scopeBadges << tr("Math");
    if (scope & LtxCwlDatabase::ScopeTabular) scopeBadges << tr("Tabular");
    if (db.isCoreCommand(cmd)) scopeBadges << tr("Core");
    if (db.isUnusualCommand(cmd)) scopeBadges << tr("Unusual");

    QString html = QStringLiteral("<h2><code>%1</code></h2>").arg(cmd.toHtmlEscaped());
    if (!scopeBadges.isEmpty()) {
        html += QStringLiteral("<p><b>Scope:</b> %1</p>")
        .arg(scopeBadges.join(QStringLiteral(" &bull; ")).toHtmlEscaped());
    }

    if (!sigs.isEmpty()) {
        html += QStringLiteral("<h3>Signatures</h3><pre style='padding:8px;border:1px solid palette(mid);border-radius:"
            "4px;'>");
        for (int i = 0; i < sigs.size(); ++i) {
            if (i > 0) html += QLatin1Char('\n');
            html += sigs.at(i).toHtmlEscaped();
        }

        html += QStringLiteral("</pre>");
    }

    if (!pkgs.isEmpty()) {
        QStringList links;
        for (const QString &p : pkgs) {
            links << QStringLiteral("<a href='ltx://pkg/%1'>%1</a>").arg(p.toHtmlEscaped());
        }

        html += QStringLiteral("<p><b>Packages:</b> %1</p>").arg(links.join(QStringLiteral(", ")));
    }

    if (!doc.isEmpty()) {
        html += QStringLiteral("<h3>Documentation</h3><div>%1</div>").arg(doc);
    } else {
        html += QStringLiteral("<p><i>No extended prose documentation available for this command.</i></p>");
    }

    if (!pkgs.isEmpty()) {
        const QString primaryPkg = pkgs.first();
        const QStringList related = m_packageCommands.value(primaryPkg);
        if (related.size() > 1) {
            QStringList relLinks;
            const int limit = qMin(16, related.size());
            for (int i = 0; i < limit; ++i) {
                if (related.at(i) != cmd) {
                    relLinks << QStringLiteral("<a href='ltx://cmd/%1'>%1</a>").arg(related.at(i).toHtmlEscaped());
                }
            }

            if (!relLinks.isEmpty()) {
                html += QStringLiteral("<h3>Related in <code>%1</code></h3><p>%2</p>")
                .arg(primaryPkg.toHtmlEscaped(), relLinks.join(QStringLiteral(" &bull; ")));
            }
        }
    }

    m_browser->setHtml(html);
}

void LtxCommandRefDialog::showEnvironmentPage(const QString &envName)
{
    const LtxCwlDatabase &db = LtxCwlDatabase::instance();
    const bool isMath = db.isMathEnvironment(envName.toUtf8());
    const bool isVerb = db.isVerbatimEnvironment(envName.toUtf8());

    QStringList props;
    if (isMath) props << tr("Math environment");
    if (isVerb) props << tr("Verbatim / code environment");
    if (props.isEmpty()) props << tr("Standard LaTeX environment");

    const QString html = QStringLiteral(
        "<h2>Environment: <code>%1</code></h2>"
        "<p><b>Type:</b> %2</p>"
        "<h3>Usage</h3>"
        "<pre style='padding:8px;border:1px solid palette(mid);border-radius:4px;'>"
        "\\begin{%1}\n    ...\n\\end{%1}</pre>")
        .arg(envName.toHtmlEscaped(), props.join(QStringLiteral(" &bull; ")));

    m_browser->setHtml(html);
}

LTX_END_NAMESPACE
