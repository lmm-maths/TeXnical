#include <QAbstractItemView>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFontDatabase>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <compile/LtxPackageManager>
#include <dialogs/LtxPackageDialog>

LTX_NAMESPACE

/*!
    \class LtxPackageDialog
    \inmodule TeXnical
    \brief The LtxPackageDialog class provides a graphical interface for
    managing TeX packages and package storage locations.

    LtxPackageDialog wraps \l LtxPackageManager to let users choose between
    the bundled TinyTeX tree, the user data tree, or a custom directory; toggle
    automatic installation of missing packages; inspect installed packages;
    search CTAN; install, remove, or update packages; and refresh the filename
    database via \c mktexlsr.

    \sa LtxPackageManager
*/

/*!
    Constructs a package manager dialog backed by \a pkgManager with the given
    \a parent.

    If \c tlmgr cannot be found in the bundled \c texmf/ tree or system
    \c PATH, remote and modification buttons are disabled and an error status
    is shown; otherwise, the list of installed packages is loaded immediately.
*/
LtxPackageDialog::LtxPackageDialog(LtxPackageManager *pkgManager, QWidget *parent)
    : QDialog(parent),
      m_pkgManager(pkgManager)
{
    setWindowTitle(tr("TeX Package & Storage Manager"));
    resize(780, 620);

    setupUi();
    loadStorageSettings();

    if (m_pkgManager) {
        connect(m_pkgManager, &LtxPackageManager::installedListReady,
                this, &LtxPackageDialog::onInstalledListReady);
        connect(m_pkgManager, &LtxPackageManager::searchResultsReady,
                this, &LtxPackageDialog::onSearchResultsReady);
        connect(m_pkgManager, &LtxPackageManager::installOutput,
                this, &LtxPackageDialog::appendConsole);
        connect(m_pkgManager, &LtxPackageManager::operationFinished,
                this, &LtxPackageDialog::onOperationFinished);
        connect(m_pkgManager, &LtxPackageManager::installFinished,
                this, &LtxPackageDialog::onInstallFinished);
    }

    if (LtxPackageManager::findTlmgrExecutable().isEmpty()) {
        setBusyState(false, tr("Error: 'tlmgr' not found in bundled texmf/ or system PATH."));
        m_btnSearchRemote->setEnabled(false);
        m_btnShowInstalled->setEnabled(false);
        m_btnInstall->setEnabled(false);
        m_btnRemove->setEnabled(false);
        m_btnUpdateAll->setEnabled(false);
    } else {
        onRefreshInstalled();
    }
}

void LtxPackageDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);

    // Storage & Behavior Group
    auto *storageBox = new QGroupBox(tr("Package Storage Location"), this);
    auto *storageLayout = new QVBoxLayout(storageBox);

    m_rbBundled = new QRadioButton(storageBox);
    m_rbUser = new QRadioButton(storageBox);
    m_rbCustom = new QRadioButton(tr("Custom Folder:"), storageBox);

    auto *customRow = new QHBoxLayout();
    m_editCustomDir = new QLineEdit(storageBox);
    m_btnBrowseDir = new QPushButton(tr("Browse..."), storageBox);
    customRow->addSpacing(22);
    customRow->addWidget(m_editCustomDir, 1);
    customRow->addWidget(m_btnBrowseDir);

    m_chkAutoInstall = new QCheckBox(
        tr("Automatically install missing packages without asking"), storageBox);

    auto *storageActions = new QHBoxLayout();
    m_btnOpenTarget = new QPushButton(tr("Open Active Folder"), storageBox);
    m_btnApplyStorage = new QPushButton(tr("Apply Storage Settings"), storageBox);
    storageActions->addWidget(m_btnOpenTarget);
    storageActions->addStretch();
    storageActions->addWidget(m_btnApplyStorage);

    storageLayout->addWidget(m_rbBundled);
    storageLayout->addWidget(m_rbUser);
    storageLayout->addWidget(m_rbCustom);
    storageLayout->addLayout(customRow);
    storageLayout->addWidget(m_chkAutoInstall);
    storageLayout->addLayout(storageActions);
    root->addWidget(storageBox);

    // Package Search & Table
    auto *searchRow = new QHBoxLayout();
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Filter installed or search CTAN (e.g. biblatex-apa, apa.bbx)..."));
    m_btnSearchRemote = new QPushButton(tr("Search CTAN"), this);
    m_btnShowInstalled = new QPushButton(tr("Show Installed"), this);
    searchRow->addWidget(m_searchEdit, 1);
    searchRow->addWidget(m_btnSearchRemote);
    searchRow->addWidget(m_btnShowInstalled);
    root->addLayout(searchRow);

    m_pkgTable = new QTableWidget(0, 2, this);
    m_pkgTable->setHorizontalHeaderLabels({tr("Package"), tr("Description")});
    m_pkgTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_pkgTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_pkgTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_pkgTable->verticalHeader()->hide();
    m_pkgTable->setColumnWidth(0, 190);
    m_pkgTable->horizontalHeader()->setStretchLastSection(true);
    root->addWidget(m_pkgTable, 2);

    // Action Bar
    auto *actionRow = new QHBoxLayout();
    m_btnInstall = new QPushButton(tr("Install Selected"), this);
    m_btnRemove = new QPushButton(tr("Remove Selected"), this);
    m_btnUpdateAll = new QPushButton(tr("Update All"), this);
    m_btnMktexlsr = new QPushButton(tr("Refresh Database (mktexlsr)"), this);
    m_btnStop = new QPushButton(tr("Stop"), this);
    m_btnStop->setEnabled(false);

    actionRow->addWidget(m_btnInstall);
    actionRow->addWidget(m_btnRemove);
    actionRow->addWidget(m_btnUpdateAll);
    actionRow->addWidget(m_btnMktexlsr);
    actionRow->addStretch();
    actionRow->addWidget(m_btnStop);
    root->addLayout(actionRow);

    // Status + Console Output
    m_statusLabel = new QLabel(tr("Ready"), this);
    root->addWidget(m_statusLabel);

    m_console = new QPlainTextEdit(this);
    m_console->setReadOnly(true);
    m_console->setMaximumHeight(130);
    m_console->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    root->addWidget(m_console, 1);

    auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(closeBox, &QDialogButtonBox::rejected, this, &QDialog::accept);
    root->addWidget(closeBox);

    connect(m_rbCustom, &QRadioButton::toggled, m_editCustomDir, &QLineEdit::setEnabled);
    connect(m_rbCustom, &QRadioButton::toggled, m_btnBrowseDir, &QPushButton::setEnabled);
    connect(m_btnBrowseDir, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(
            this, tr("Select TeX Package Directory"),
            m_editCustomDir->text().isEmpty() ? QDir::homePath() : m_editCustomDir->text());

        if (!dir.isEmpty()) {
            m_editCustomDir->setText(dir);
        }
    });

    connect(m_btnOpenTarget, &QPushButton::clicked, this, []() {
        const QString dir = LtxPackageManager::resolvedTargetDir();
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });

    connect(m_btnApplyStorage, &QPushButton::clicked, this, &LtxPackageDialog::onApplyStorageSettings);

    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (!m_showingInstalled) {
            return;
        }

        const QString needle = text.trimmed();
        if (needle.isEmpty()) {
            populateTable(m_installedCache, true);
            return;
        }

        QList<QPair<QString, QString>> filtered;
        for (const auto &row : m_installedCache) {
            if (row.first.contains(needle, Qt::CaseInsensitive)
                || row.second.contains(needle, Qt::CaseInsensitive)) {
                filtered.append(row);
            }
        }

        populateTable(filtered, true);
    });

    connect(m_searchEdit, &QLineEdit::returnPressed, this, &LtxPackageDialog::onSearchRemote);
    connect(m_btnSearchRemote, &QPushButton::clicked, this, &LtxPackageDialog::onSearchRemote);
    connect(m_btnShowInstalled, &QPushButton::clicked, this, &LtxPackageDialog::onRefreshInstalled);
    connect(m_btnInstall, &QPushButton::clicked, this, &LtxPackageDialog::onInstallSelected);
    connect(m_btnRemove, &QPushButton::clicked, this, &LtxPackageDialog::onRemoveSelected);
    connect(m_btnUpdateAll, &QPushButton::clicked, this, &LtxPackageDialog::onUpdateAll);
    connect(m_btnMktexlsr, &QPushButton::clicked, this, &LtxPackageDialog::onRefreshDatabase);
    connect(m_btnStop, &QPushButton::clicked, this, [this]() {
        if (m_pkgManager) {
            m_pkgManager->stop();
        }

        setBusyState(false, tr("Cancelled."));
    });
}

void LtxPackageDialog::loadStorageSettings()
{
    const bool bundledWritable = LtxPackageManager::isBundledTexmfWritable();
    const QString bundledPath = LtxPackageManager::bundledTexmfRoot();
    m_rbBundled->setText(bundledWritable
        ? tr("Bundled TinyTeX (%1)").arg(bundledPath)
        : tr("Bundled TinyTeX (read-only: %1)").arg(bundledPath));
    m_rbBundled->setEnabled(bundledWritable);

    m_rbUser->setText(tr("User TeX Tree (%1)").arg(LtxPackageManager::defaultUserTexmfDir()));
    m_editCustomDir->setText(LtxPackageManager::customPackageDir());
    m_chkAutoInstall->setChecked(LtxPackageManager::autoInstallEnabled());

    const auto mode = LtxPackageManager::effectiveInstallMode();
    m_rbBundled->setChecked(mode == LtxPackageManager::InstallMode::BundledTexmf);
    m_rbUser->setChecked(mode == LtxPackageManager::InstallMode::UserDataTree);
    m_rbCustom->setChecked(mode == LtxPackageManager::InstallMode::CustomDir);
    m_editCustomDir->setEnabled(m_rbCustom->isChecked());
    m_btnBrowseDir->setEnabled(m_rbCustom->isChecked());
}

void LtxPackageDialog::onApplyStorageSettings()
{
    if (m_rbBundled->isChecked()) {
        LtxPackageManager::setConfiguredInstallMode(LtxPackageManager::InstallMode::BundledTexmf);
    } else if (m_rbCustom->isChecked()) {
        const QString custom = m_editCustomDir->text().trimmed();
        if (custom.isEmpty()) {
            QMessageBox::warning(this, tr("Custom Folder Required"),
                tr("Please choose a valid folder or select another storage mode."));
            return;
        }

        LtxPackageManager::setCustomPackageDir(custom);
        LtxPackageManager::setConfiguredInstallMode(LtxPackageManager::InstallMode::CustomDir);
    } else {
        LtxPackageManager::setConfiguredInstallMode(LtxPackageManager::InstallMode::UserDataTree);
    }

    LtxPackageManager::setAutoInstallEnabled(m_chkAutoInstall->isChecked());
    m_statusLabel->setText(tr("Active destination: %1").arg(LtxPackageManager::resolvedTargetDir()));
    onRefreshInstalled();
}

void LtxPackageDialog::onRefreshInstalled()
{
    if (!m_pkgManager || m_pkgManager->isBusy()) {
        return;
    }

    m_showingInstalled = true;
    setBusyState(true, tr("Loading installed packages..."));
    m_pkgManager->listInstalled();
}

void LtxPackageDialog::onSearchRemote()
{
    const QString query = m_searchEdit->text().trimmed();
    if (!m_pkgManager || m_pkgManager->isBusy() || query.isEmpty()) {
        return;
    }

    m_showingInstalled = false;
    setBusyState(true, tr("Searching CTAN for '%1'...").arg(query));
    m_pkgManager->searchPackages(query);
}

void LtxPackageDialog::onInstallSelected()
{
    const QStringList pkgs = selectedPackageNames();
    if (!m_pkgManager || m_pkgManager->isBusy() || pkgs.isEmpty()) {
        return;
    }

    setBusyState(true, tr("Installing [%1]...").arg(pkgs.join(QStringLiteral(", "))));
    m_pkgManager->installPackages(pkgs);
}

void LtxPackageDialog::onRemoveSelected()
{
    const QStringList pkgs = selectedPackageNames();
    if (!m_pkgManager || m_pkgManager->isBusy() || pkgs.isEmpty()) {
        return;
    }

    if (QMessageBox::question(this, tr("Remove Packages"),
                              tr("Remove selected package(s): %1?").arg(pkgs.join(QStringLiteral(", "))))
        != QMessageBox::Yes) {
        return;
    }

    setBusyState(true, tr("Removing [%1]...").arg(pkgs.join(QStringLiteral(", "))));
    m_pkgManager->removePackages(pkgs);
}

void LtxPackageDialog::onUpdateAll()
{
    if (!m_pkgManager || m_pkgManager->isBusy()) {
        return;
    }

    setBusyState(true, tr("Updating all packages..."));
    m_pkgManager->updateAll();
}

void LtxPackageDialog::onRefreshDatabase()
{
    if (!m_pkgManager || m_pkgManager->isBusy()) {
        return;
    }

    setBusyState(true, tr("Refreshing filename database (mktexlsr)..."));
    m_pkgManager->runMktexlsr();
}

void LtxPackageDialog::onInstalledListReady(const QList<QPair<QString, QString>> &packages)
{
    m_installedCache = packages;
    if (m_showingInstalled) {
        populateTable(packages, true);
    }
}

void LtxPackageDialog::onSearchResultsReady(const QList<QPair<QString, QString>> &packages)
{
    populateTable(packages, false);
}

void LtxPackageDialog::onOperationFinished(bool success, const QString &summary)
{
    setBusyState(false, summary);
    if (success && !m_showingInstalled && !summary.contains(tr("Found"))) {
        onRefreshInstalled();
    }
}

void LtxPackageDialog::onInstallFinished(bool success, const QStringList &installedPackages)
{
    setBusyState(false, success
        ? tr("Installed: %1").arg(installedPackages.join(QStringLiteral(", ")))
        : tr("Installation failed (see console output)."));
    if (success) {
        onRefreshInstalled();
    }
}

void LtxPackageDialog::appendConsole(const QString &chunk)
{
    m_console->moveCursor(QTextCursor::End);
    m_console->insertPlainText(chunk);
    m_console->ensureCursorVisible();
}

void LtxPackageDialog::setBusyState(bool busy, const QString &statusText)
{
    m_btnApplyStorage->setEnabled(!busy);
    m_btnSearchRemote->setEnabled(!busy);
    m_btnShowInstalled->setEnabled(!busy);
    m_btnInstall->setEnabled(!busy && !m_showingInstalled);
    m_btnRemove->setEnabled(!busy && m_showingInstalled);
    m_btnUpdateAll->setEnabled(!busy);
    m_btnMktexlsr->setEnabled(!busy);
    m_btnStop->setEnabled(busy);
    if (!statusText.isEmpty()) {
        m_statusLabel->setText(statusText);
    }
}

void LtxPackageDialog::populateTable(const QList<QPair<QString, QString>> &rows, bool installedView)
{
    m_pkgTable->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        m_pkgTable->setItem(i, 0, new QTableWidgetItem(rows.at(i).first));
        m_pkgTable->setItem(i, 1, new QTableWidgetItem(rows.at(i).second));
    }

    m_btnInstall->setEnabled(!installedView);
    m_btnRemove->setEnabled(installedView);
}

QStringList LtxPackageDialog::selectedPackageNames() const
{
    QStringList names;

    for (const QTableWidgetItem *item : m_pkgTable->selectedItems()) {
        if (item->column() == 0) {
            const QString pkg = item->text().trimmed();
            if (!pkg.isEmpty() && !names.contains(pkg)) {
                names.append(pkg);
            }
        }
    }

    return names;
}

LTX_END_NAMESPACE
