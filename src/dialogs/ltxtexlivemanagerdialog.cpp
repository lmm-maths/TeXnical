#include <QAbstractItemView>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <compile/LtxPackageManager>
#include <dialogs/LtxTexLiveManagerDialog>

LTX_NAMESPACE

/*!
    \class LtxTexLiveManagerDialog
    \inmodule TeXnical
    \brief Provides a dialog for inspecting and maintaining a TinyTeX or TeX Live installation.

    LtxTexLiveManagerDialog presents a two-tab interface backed by an
    LtxTexLiveManager instance: an \e {Overview & Diagnostics} tab displaying
    \c tlmgr version, active install tree, \c TEXMF paths, CTAN mirror controls,
    discovered executables, and a \c kpsewhich lookup bar; and a
    \e {Maintenance & Repair} tab exposing actions for \c {tlmgr update},
    \c mktexlsr, \c fmtutil, \c updmap, \c {tlmgr check all}, and arbitrary
    \c tlmgr commands.

    A live monospaced output console, task status bar, stop control, and
    contextual diagnostic hint banner sit below the tabs.

    \sa LtxTexLiveManager, LtxPackageManager
*/

/*!
    Constructs a TeX Live maintenance dialog backed by \a manager with the
    given \a parent.

    When \a manager is non-null, its signals are connected to the dialog's
    status, console, and diagnostic views, and
    LtxTexLiveManager::inspectEnvironment() is invoked immediately.
*/
LtxTexLiveManagerDialog::LtxTexLiveManagerDialog(LtxTexLiveManager *manager, QWidget *parent)
    : QDialog(parent),
      m_mgr(manager)
{
    setWindowTitle(tr("TinyTeX & TeX Live Maintenance"));
    resize(840, 640);

    setupUi();

    if (m_mgr) {
        connect(m_mgr, &LtxTexLiveManager::environmentInspected,
                this, &LtxTexLiveManagerDialog::onEnvironmentInspected);
        connect(m_mgr, &LtxTexLiveManager::outputReceived,
                this, &LtxTexLiveManagerDialog::appendConsole);
        connect(m_mgr, &LtxTexLiveManager::taskStarted,
                this, &LtxTexLiveManagerDialog::onTaskStarted);
        connect(m_mgr, &LtxTexLiveManager::taskFinished,
                this, &LtxTexLiveManagerDialog::onTaskFinished);
        connect(m_mgr, &LtxTexLiveManager::diagnosticHint,
                this, &LtxTexLiveManagerDialog::showHintBanner);

        m_mgr->inspectEnvironment();
    }
}

void LtxTexLiveManagerDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    m_hintBanner = new QLabel(this);
    m_hintBanner->setWordWrap(true);
    m_hintBanner->setStyleSheet(
        QStringLiteral("QLabel { padding: 8px; border: 1px solid #d97706; border-radius: 4px; "
            "background: rgba(245, 158, 11, 0.12); }"));
    m_hintBanner->hide();
    root->addWidget(m_hintBanner);

    auto *tabs = new QTabWidget(this);

    //******* tab 1 is Overview & Diagnostics

    auto *envTab = new QWidget(tabs);
    auto *envLayout = new QVBoxLayout(envTab);

    auto *infoBox = new QGroupBox(tr("Active TeX Distribution & Mirrors"), envTab);
    auto *infoForm = new QFormLayout(infoBox);

    m_tlmgrVerLabel = new QLabel(tr("Checking..."), infoBox);
    m_tlmgrVerLabel->setWordWrap(true);
    m_activeTreeLabel = new QLabel(tr("—"), infoBox);
    m_texmfVarsLabel = new QLabel(tr("—"), infoBox);
    m_texmfVarsLabel->setWordWrap(true);

    auto *repoRow = new QHBoxLayout();
    m_repoEdit = new QLineEdit(infoBox);
    m_repoEdit->setPlaceholderText(tr("https://mirror.ctan.org/systems/texlive/tlnet"));
    m_btnSetRepo = new QPushButton(tr("Apply Mirror"), infoBox);
    m_btnResetRepo = new QPushButton(tr("Reset Default CTAN"), infoBox);
    repoRow->addWidget(m_repoEdit, 1);
    repoRow->addWidget(m_btnSetRepo);
    repoRow->addWidget(m_btnResetRepo);

    infoForm->addRow(tr("tlmgr Version:"), m_tlmgrVerLabel);
    infoForm->addRow(tr("Install Tree:"), m_activeTreeLabel);
    infoForm->addRow(tr("TEXMF Paths:"), m_texmfVarsLabel);
    infoForm->addRow(tr("CTAN Mirror:"), repoRow);

    m_toolsTable = new QTableWidget(0, 3, envTab);
    m_toolsTable->setHorizontalHeaderLabels({tr("Tool"), tr("Status"), tr("Resolved Path")});
    m_toolsTable->verticalHeader()->hide();
    m_toolsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_toolsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_toolsTable->setColumnWidth(0, 110);
    m_toolsTable->setColumnWidth(1, 90);
    m_toolsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);

    auto *kpseRow = new QHBoxLayout();
    m_kpseLookupEdit = new QLineEdit(envTab);
    m_kpseLookupEdit->setPlaceholderText(tr("Test kpsewhich file lookup (e.g. biblatex.sty, apa.bbx)..."));
    m_btnKpseLookup = new QPushButton(tr("Lookup (kpsewhich)"), envTab);
    m_btnInspect = new QPushButton(tr("Re-Scan Environment"), envTab);
    auto *btnOpenTexmf = new QPushButton(tr("Open TeX Tree Folder"), envTab);
    kpseRow->addWidget(m_kpseLookupEdit, 1);
    kpseRow->addWidget(m_btnKpseLookup);
    kpseRow->addWidget(m_btnInspect);
    kpseRow->addWidget(btnOpenTexmf);

    envLayout->addWidget(infoBox);
    envLayout->addWidget(m_toolsTable, 1);
    envLayout->addLayout(kpseRow);

    //******* second tab is Maintenance & Repair

    auto *maintTab = new QWidget(tabs);
    auto *maintLayout = new QVBoxLayout(maintTab);

    auto *btnGrid = new QGridLayout();
    m_btnSelfUpdate = new QPushButton(tr("Update tlmgr Itself (update --self)"), maintTab);
    m_btnUpdateAll = new QPushButton(tr("Update All Packages (--self --all)"), maintTab);
    m_btnMktexlsr = new QPushButton(tr("Refresh Filename DB (mktexlsr)"), maintTab);
    m_btnFmtutil = new QPushButton(tr("Rebuild Formats (fmtutil --all)"), maintTab);
    m_btnUpdmap = new QPushButton(tr("Rebuild Font Maps (updmap)"), maintTab);
    m_btnCheckAll = new QPushButton(tr("Check Installation (tlmgr check all)"), maintTab);

    btnGrid->addWidget(m_btnSelfUpdate, 0, 0);
    btnGrid->addWidget(m_btnUpdateAll, 0, 1);
    btnGrid->addWidget(m_btnMktexlsr, 1, 0);
    btnGrid->addWidget(m_btnFmtutil, 1, 1);
    btnGrid->addWidget(m_btnUpdmap, 2, 0);
    btnGrid->addWidget(m_btnCheckAll, 2, 1);

    auto *customRow = new QHBoxLayout();
    m_customArgsEdit = new QLineEdit(maintTab);
    m_customArgsEdit->setPlaceholderText(tr("Run custom tlmgr args (e.g. info biblatex, conf texmf)..."));
    m_btnRunCustom = new QPushButton(tr("Run tlmgr"), maintTab);
    customRow->addWidget(m_customArgsEdit, 1);
    customRow->addWidget(m_btnRunCustom);

    maintLayout->addLayout(btnGrid);
    maintLayout->addLayout(customRow);
    maintLayout->addStretch();

    tabs->addTab(envTab, tr("Overview && Diagnostics"));
    tabs->addTab(maintTab, tr("Maintenance && Repair"));

    root->addWidget(tabs, 1);

    //******* Console + status

    auto *statusRow = new QHBoxLayout();
    m_statusLabel = new QLabel(tr("Ready"), this);
    m_btnStop = new QPushButton(tr("Stop"), this);
    m_btnStop->setEnabled(false);
    auto *btnClear = new QPushButton(tr("Clear Log"), this);
    statusRow->addWidget(m_statusLabel, 1);
    statusRow->addWidget(btnClear);
    statusRow->addWidget(m_btnStop);

    m_console = new QPlainTextEdit(this);
    m_console->setReadOnly(true);
    m_console->setMaximumHeight(165);
    m_console->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(closeBox, &QDialogButtonBox::rejected, this, &QDialog::accept);

    root->addLayout(statusRow);
    root->addWidget(m_console);
    root->addWidget(closeBox);

    connect(m_btnInspect, &QPushButton::clicked, m_mgr, &LtxTexLiveManager::inspectEnvironment);
    connect(btnOpenTexmf, &QPushButton::clicked, this, []() {
        const QString dir = LtxPackageManager::resolvedTargetDir();
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });

    connect(m_btnSetRepo, &QPushButton::clicked, this, [this]() {
        if (m_mgr) m_mgr->setRepositoryUrl(m_repoEdit->text());
    });

    connect(m_btnResetRepo, &QPushButton::clicked, this, [this]() {
        const QString defUrl = QStringLiteral("https://mirror.ctan.org/systems/texlive/tlnet");
        m_repoEdit->setText(defUrl);
        if (m_mgr) m_mgr->setRepositoryUrl(defUrl);
    });

    connect(m_btnKpseLookup, &QPushButton::clicked, this, [this]() {
        if (m_mgr) m_mgr->lookupFileKpsewhich(m_kpseLookupEdit->text());
    });

    connect(m_kpseLookupEdit, &QLineEdit::returnPressed, m_btnKpseLookup, &QPushButton::click);

    connect(m_btnSelfUpdate, &QPushButton::clicked, m_mgr, &LtxTexLiveManager::updateTlmgrSelf);
    connect(m_btnUpdateAll, &QPushButton::clicked, m_mgr, &LtxTexLiveManager::updateAllPackages);
    connect(m_btnMktexlsr, &QPushButton::clicked, m_mgr, &LtxTexLiveManager::refreshFilenameDb);
    connect(m_btnFmtutil, &QPushButton::clicked, m_mgr, &LtxTexLiveManager::rebuildFormats);
    connect(m_btnUpdmap, &QPushButton::clicked, m_mgr, &LtxTexLiveManager::rebuildFontMaps);
    connect(m_btnCheckAll, &QPushButton::clicked, m_mgr, &LtxTexLiveManager::runTlmgrCheckAll);

    connect(m_btnRunCustom, &QPushButton::clicked, this, [this]() {
        const QStringList args = QProcess::splitCommand(m_customArgsEdit->text().trimmed());
        if (m_mgr && !args.isEmpty()) m_mgr->runCustomTlmgr(args);
    });

    connect(m_customArgsEdit, &QLineEdit::returnPressed, m_btnRunCustom, &QPushButton::click);

    connect(m_btnStop, &QPushButton::clicked, m_mgr, &LtxTexLiveManager::stop);
    connect(btnClear, &QPushButton::clicked, m_console, &QPlainTextEdit::clear);
}

void LtxTexLiveManagerDialog::onEnvironmentInspected(const LtxTexLiveEnvironmentInfo &info)
{
    m_tlmgrVerLabel->setText(info.tlmgrVersionLine);
    m_activeTreeLabel->setText(
        QStringLiteral("%1  (%2)")
            .arg(info.activeTreeLabel,
                info.bundledWritable ? tr("bundled tree writable") : tr("bundled tree read-only"))
    );

    m_texmfVarsLabel->setText(
        QStringLiteral("TEXMFHOME=%1\nTEXMFVAR=%2\nTEXMFCONFIG=%3")
            .arg(info.texmfHome, info.texmfVar, info.texmfConfig)
    );

    m_repoEdit->setText(info.repositoryUrl);

    m_toolsTable->setRowCount(info.tools.size());
    for (int i = 0; i < info.tools.size(); ++i) {
        const LtxTexToolStatus &t = info.tools.at(i);
        auto *stItem = new QTableWidgetItem(t.found ? tr("Found") : tr("Missing"));
        stItem->setForeground(t.found ? QColor(0x16, 0xA3, 0x4A) : QColor(0xDC, 0x26, 0x26));
        m_toolsTable->setItem(i, 0, new QTableWidgetItem(t.name));
        m_toolsTable->setItem(i, 1, stItem);
        m_toolsTable->setItem(i, 2, new QTableWidgetItem(t.found ? t.path : tr("Not in bundled or PATH")));
    }
}

void LtxTexLiveManagerDialog::onTaskStarted(const QString &label)
{
    m_hintBanner->hide();
    setBusy(true);
    m_statusLabel->setText(label);
}

void LtxTexLiveManagerDialog::onTaskFinished(bool success, const QString &summary)
{
    Q_UNUSED(success);
    setBusy(false);
    m_statusLabel->setText(summary);
}

void LtxTexLiveManagerDialog::appendConsole(const QString &chunk)
{
    m_console->moveCursor(QTextCursor::End);
    m_console->insertPlainText(chunk);
    m_console->ensureCursorVisible();
}

void LtxTexLiveManagerDialog::showHintBanner(const QString &hint)
{
    m_hintBanner->setText(hint);
    m_hintBanner->show();
}

void LtxTexLiveManagerDialog::setBusy(bool busy)
{
    m_btnInspect->setEnabled(!busy);
    m_btnSetRepo->setEnabled(!busy);
    m_btnResetRepo->setEnabled(!busy);
    m_btnKpseLookup->setEnabled(!busy);
    m_btnSelfUpdate->setEnabled(!busy);
    m_btnUpdateAll->setEnabled(!busy);
    m_btnMktexlsr->setEnabled(!busy);
    m_btnFmtutil->setEnabled(!busy);
    m_btnUpdmap->setEnabled(!busy);
    m_btnCheckAll->setEnabled(!busy);
    m_btnRunCustom->setEnabled(!busy);
    m_btnStop->setEnabled(busy);
}

LTX_END_NAMESPACE
