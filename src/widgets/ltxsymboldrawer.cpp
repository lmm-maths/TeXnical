#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

#include <widgets/LtxSymbolDrawer>

LTX_NAMESPACE

/*!
    \struct LtxSymbolEntry
    \inmodule TeXnical
    \brief Describes a LaTeX symbol displayed in the symbol drawer grid.
*/

/*!
    \struct LtxSnippetEntry
    \inmodule TeXnical
    \brief Describes a built-in or user-defined LaTeX snippet.

    \a body may contain a \c {$CURSOR$} marker indicating the desired caret
    position after insertion.
*/

/*!
    \class LtxSymbolDrawer
    \inmodule TeXnical
    \brief Provides a searchable drawer of LaTeX symbols and reusable snippets.

    LtxSymbolDrawer organizes built-in math and text symbols by category,
    persists up to 18 recently used symbols in application settings
    (\c {Tools/RecentSymbols}), and lets users create, edit, and delete custom
    snippets stored under \c {Snippets/Custom}.
*/

/*!
    \fn void LtxSymbolDrawer::insertRequested(const QString &latex, const QString &requiredPackage, bool wrapMathIfRequested)

    This signal is emitted when the user activates a symbol or snippet. \a latex
    holds the text to insert, \a requiredPackage holds the optional package name
    to ensure when auto-package checking is enabled, and
    \a wrapMathIfRequested is \c true for math-mode symbols when the user has
    enabled wrapping outside math mode.
*/

/*!
    \fn void LtxSymbolDrawer::closeRequested()

    This signal is emitted when the user clicks the drawer's close button.
*/

/*!
    Constructs an LtxSymbolDrawer with the given \a parent, loading built-in
    symbols, user snippets, and recent symbol history.
*/
LtxSymbolDrawer::LtxSymbolDrawer(QWidget *parent)
    : QWidget(parent)
{
    setObjectName("symbolDrawer");
    setMinimumWidth(220);

    loadBuiltinData();
    loadUserSnippets();
    setupUi();

    DEF_SETTINGS;
    m_recentSymbols = GET_SETTINGS_WITH("Tools/RecentSymbols", QStringList, QStringList());

    rebuildSymbolGrid();
    rebuildSnippetList();
}

void LtxSymbolDrawer::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);
    root->setSpacing(4);

    // first header
    auto *header = new QHBoxLayout();
    auto *title = new QLabel(tr("Symbols & Snippets"), this);
    QFont bf = title->font();
    bf.setBold(true);
    title->setFont(bf);
    auto *btnClose = new QPushButton(QStringLiteral("×"), this);
    btnClose->setFlat(true);
    btnClose->setFixedWidth(24);
    btnClose->setToolTip(tr("Hide Symbol Drawer"));
    header->addWidget(title);
    header->addStretch();
    header->addWidget(btnClose);

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Search symbols or snippets..."));
    m_searchEdit->setClearButtonEnabled(true);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);

    // first tab are the Symbols
    auto *symTab = new QWidget(m_tabs);
    auto *symLayout = new QVBoxLayout(symTab);
    symLayout->setContentsMargins(2, 4, 2, 2);
    symLayout->setSpacing(4);

    m_categoryCombo = new QComboBox(symTab);
    m_categoryCombo->addItems({
        tr("All Symbols"),
        tr("Recently Used"),
        tr("Greek"),
        tr("Operators"),
        tr("Relations"),
        tr("Arrows"),
        tr("Delimiters"),
        tr("Logic & Sets"),
        tr("Blackboard & Misc"),
        tr("Accents & Text")
    });

    m_symbolGrid = new QListWidget(symTab);
    m_symbolGrid->setViewMode(QListView::IconMode);
    m_symbolGrid->setResizeMode(QListView::Adjust);
    m_symbolGrid->setMovement(QListView::Static);
    m_symbolGrid->setWrapping(true);
    m_symbolGrid->setSpacing(3);
    m_symbolGrid->setGridSize(QSize(46, 42));
    QFont gridFont = m_symbolGrid->font();
    gridFont.setPointSize(qMax(13, gridFont.pointSize() + 3));
    m_symbolGrid->setFont(gridFont);

    m_chkWrapMath = new QCheckBox(tr("Wrap $...$ outside math mode"), symTab);
    m_chkWrapMath->setChecked(false);
    m_chkEnsurePkg = new QCheckBox(tr("Ensure required \\usepackage"), symTab);
    m_chkEnsurePkg->setChecked(true);

    symLayout->addWidget(m_categoryCombo);
    symLayout->addWidget(m_symbolGrid, 1);
    symLayout->addWidget(m_chkWrapMath);
    symLayout->addWidget(m_chkEnsurePkg);

    // the second are the Snippets
    auto *snipTab = new QWidget(m_tabs);
    auto *snipLayout = new QVBoxLayout(snipTab);
    snipLayout->setContentsMargins(2, 4, 2, 2);
    snipLayout->setSpacing(4);

    auto *snipBar = new QHBoxLayout();
    auto *btnAddSnip = new QPushButton(tr("+ New"), snipTab);
    m_btnEditSnippet = new QPushButton(tr("Edit"), snipTab);
    m_btnDelSnippet = new QPushButton(tr("Delete"), snipTab);
    m_btnEditSnippet->setEnabled(false);
    m_btnDelSnippet->setEnabled(false);
    snipBar->addWidget(btnAddSnip);
    snipBar->addWidget(m_btnEditSnippet);
    snipBar->addWidget(m_btnDelSnippet);
    snipBar->addStretch();

    m_snippetList = new QListWidget(snipTab);
    m_snippetList->setUniformItemSizes(true);

    snipLayout->addLayout(snipBar);
    snipLayout->addWidget(m_snippetList, 1);

    m_tabs->addTab(symTab, tr("Symbols"));
    m_tabs->addTab(snipTab, tr("Snippets"));

    root->addLayout(header);
    root->addWidget(m_searchEdit);
    root->addWidget(m_tabs, 1);

    connect(btnClose, &QPushButton::clicked, this, &LtxSymbolDrawer::closeRequested);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() {
        rebuildSymbolGrid();
        rebuildSnippetList();
    });

    connect(m_categoryCombo, &QComboBox::currentIndexChanged, this, &LtxSymbolDrawer::rebuildSymbolGrid);
    connect(m_symbolGrid, &QListWidget::itemClicked, this, &LtxSymbolDrawer::onSymbolActivated);
    connect(m_symbolGrid, &QListWidget::itemActivated, this, &LtxSymbolDrawer::onSymbolActivated);

    connect(m_snippetList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *cur) {
        const bool isCustom = cur && cur->data(Qt::UserRole + 2).toBool();
        m_btnEditSnippet->setEnabled(isCustom);
        m_btnDelSnippet->setEnabled(isCustom);
    });

    connect(m_snippetList, &QListWidget::itemDoubleClicked, this, &LtxSymbolDrawer::onSnippetActivated);
    connect(m_snippetList, &QListWidget::itemActivated, this, &LtxSymbolDrawer::onSnippetActivated);
    connect(btnAddSnip, &QPushButton::clicked, this, &LtxSymbolDrawer::onAddCustomSnippet);
    connect(m_btnEditSnippet, &QPushButton::clicked, this, &LtxSymbolDrawer::onEditCustomSnippet);
    connect(m_btnDelSnippet, &QPushButton::clicked, this, &LtxSymbolDrawer::onDeleteCustomSnippet);
}

/*!
    Moves keyboard focus to the search input and selects its current text.
*/
void LtxSymbolDrawer::focusSearch()
{
    m_searchEdit->setFocus();
    m_searchEdit->selectAll();
}

void LtxSymbolDrawer::loadBuiltinData()
{
    auto add = [&](const QString &g, const QString &tex, const QString &cat,
        const QString &pkg = QString(), bool math = true) {
        m_symbols.append({g, tex, cat, pkg, math});
    };

    // Greek (pisteuo-ego oti kaneis den tha to chrisimopoiouse logo tou volikou latex, einai?)
    add("α", "\\alpha", "Greek"); add("β", "\\beta", "Greek"); add("γ", "\\gamma", "Greek");
    add("δ", "\\delta", "Greek"); add("ϵ", "\\epsilon", "Greek"); add("ε", "\\varepsilon", "Greek");
    add("ζ", "\\zeta", "Greek"); add("η", "\\eta", "Greek"); add("θ", "\\theta", "Greek");
    add("ϑ", "\\vartheta", "Greek"); add("ι", "\\iota", "Greek"); add("κ", "\\kappa", "Greek");
    add("λ", "\\lambda", "Greek"); add("μ", "\\mu", "Greek"); add("ν", "\\nu", "Greek");
    add("ξ", "\\xi", "Greek"); add("π", "\\pi", "Greek"); add("ρ", "\\rho", "Greek");
    add("σ", "\\sigma", "Greek"); add("τ", "\\tau", "Greek"); add("υ", "\\upsilon", "Greek");
    add("ϕ", "\\phi", "Greek"); add("φ", "\\varphi", "Greek"); add("χ", "\\chi", "Greek");
    add("ψ", "\\psi", "Greek"); add("ω", "\\omega", "Greek");
    add("Γ", "\\Gamma", "Greek"); add("Δ", "\\Delta", "Greek"); add("Θ", "\\Theta", "Greek");
    add("Λ", "\\Lambda", "Greek"); add("Ξ", "\\Xi", "Greek"); add("Π", "\\Pi", "Greek");
    add("Σ", "\\Sigma", "Greek"); add("Υ", "\\Upsilon", "Greek"); add("Φ", "\\Phi", "Greek");
    add("Ψ", "\\Psi", "Greek"); add("Ω", "\\Omega", "Greek");

    // ops
    add("±", "\\pm", "Operators"); add("∓", "\\mp", "Operators"); add("×", "\\times", "Operators");
    add("÷", "\\div", "Operators"); add("·", "\\cdot", "Operators"); add("∗", "\\ast", "Operators");
    add("∘", "\\circ", "Operators"); add("•", "\\bullet", "Operators"); add("⊕", "\\oplus", "Operators");
    add("⊗", "\\otimes", "Operators"); add("∑", "\\sum", "Operators"); add("∏", "\\prod", "Operators");
    add("∫", "\\int", "Operators"); add("∮", "\\oint", "Operators"); add("∬", "\\iint", "Operators", "amsmath");
    add("∂", "\\partial", "Operators"); add("∇", "\\nabla", "Operators"); add("√", "\\sqrt{$CURSOR$}", "Operators");
    add("a/b", "\\frac{$CURSOR$}{}", "Operators");

    // rels
    add("≤", "\\leq", "Relations"); add("≥", "\\geq", "Relations"); add("≠", "\\neq", "Relations");
    add("≈", "\\approx", "Relations"); add("≡", "\\equiv", "Relations"); add("∼", "\\sim", "Relations");
    add("≃", "\\simeq", "Relations"); add("≅", "\\cong", "Relations"); add("∝", "\\propto", "Relations");
    add("≪", "\\ll", "Relations"); add("≫", "\\gg", "Relations"); add("⊥", "\\perp", "Relations");
    add("∥", "\\parallel", "Relations"); add("⊢", "\\vdash", "Relations"); add("⊨", "\\models", "Relations");
    add("≜", "\\triangleq", "Relations", "amssymb"); add("≔", "\\coloneqq", "Relations", "mathtools");

    // arrows
    add("←", "\\leftarrow", "Arrows"); add("→", "\\rightarrow", "Arrows"); add("↔", "\\leftrightarrow", "Arrows");
    add("⇐", "\\Leftarrow", "Arrows"); add("⇒", "\\Rightarrow", "Arrows"); add("⇔", "\\Leftrightarrow", "Arrows");
    add("↦", "\\mapsto", "Arrows"); add("↑", "\\uparrow", "Arrows"); add("↓", "\\downarrow", "Arrows");
    add("↗", "\\nearrow", "Arrows"); add("↘", "\\searrow", "Arrows"); add("↪", "\\hookrightarrow", "Arrows");
    add("⟶", "\\longrightarrow", "Arrows"); add("⟹", "\\Longrightarrow", "Arrows");

    // delims
    add("⟨", "\\langle", "Delimiters"); add("⟩", "\\rangle", "Delimiters");
    add("⌊", "\\lfloor", "Delimiters"); add("⌋", "\\rfloor", "Delimiters");
    add("⌈", "\\lceil", "Delimiters"); add("⌉", "\\rceil", "Delimiters");
    add("‖", "\\|", "Delimiters"); add("()", "\\left( $CURSOR$ \\right)", "Delimiters");
    add("[]", "\\left[ $CURSOR$ \\right]", "Delimiters"); add("{}", "\\left\\{ $CURSOR$ \\right\\}", "Delimiters");

    // set theory
    add("∀", "\\forall", "Logic & Sets"); add("∃", "\\exists", "Logic & Sets");
    add("∄", "\\nexists", "Logic & Sets", "amssymb"); add("¬", "\\neg", "Logic & Sets");
    add("∧", "\\land", "Logic & Sets"); add("∨", "\\lor", "Logic & Sets");
    add("∈", "\\in", "Logic & Sets"); add("∉", "\\notin", "Logic & Sets");
    add("⊂", "\\subset", "Logic & Sets"); add("⊆", "\\subseteq", "Logic & Sets");
    add("∪", "\\cup", "Logic & Sets"); add("∩", "\\cap", "Logic & Sets");
    add("∅", "\\emptyset", "Logic & Sets"); add("∅", "\\varnothing", "Logic & Sets", "amssymb");
    add("∖", "\\setminus", "Logic & Sets");

    // common mathbb (up to complex is right, i guess)
    add("ℝ", "\\mathbb{R}", "Blackboard & Misc", "amssymb");
    add("ℤ", "\\mathbb{Z}", "Blackboard & Misc", "amssymb");
    add("ℕ", "\\mathbb{N}", "Blackboard & Misc", "amssymb");
    add("ℚ", "\\mathbb{Q}", "Blackboard & Misc", "amssymb");
    add("ℂ", "\\mathbb{C}", "Blackboard & Misc", "amssymb");
    add("𝔼", "\\mathbb{E}", "Blackboard & Misc", "amssymb");
    add("𝒫", "\\mathcal{P}", "Blackboard & Misc");
    add("∞", "\\infty", "Blackboard & Misc");
    add("ℏ", "\\hbar", "Blackboard & Misc");
    add("ℓ", "\\ell", "Blackboard & Misc");
    add("⋯", "\\cdots", "Blackboard & Misc");
    add("…", "\\ldots", "Blackboard & Misc");
    add("⋮", "\\vdots", "Blackboard & Misc");
    add("⋱", "\\ddots", "Blackboard & Misc");

    // good accents (in fact im pretty sure not all latex users have heard of this stacking tool)
    // better than unicode stacking imo
    add("x̂", "\\hat{$CURSOR$}", "Accents & Text");
    add("x̄", "\\bar{$CURSOR$}", "Accents & Text");
    add("x̃", "\\tilde{$CURSOR$}", "Accents & Text");
    add("x⃗", "\\vec{$CURSOR$}", "Accents & Text");
    add("ẋ", "\\dot{$CURSOR$}", "Accents & Text");
    add("ẍ", "\\ddot{$CURSOR$}", "Accents & Text");
    add("§", "\\S", "Accents & Text", "", false);
    add("¶", "\\P", "Accents & Text", "", false);
    add("†", "\\dagger", "Accents & Text", "", false);
    add("°", "\\textdegree{}", "Accents & Text", "textcomp", false);
    add("—", "---", "Accents & Text", "", false);
    add("–", "--", "Accents & Text", "", false);

    //! \todo can insert more + can add editor integration in the (foreseeable) future
    m_builtinSnippets = {
        {tr("Align* Block"), QStringLiteral("\\begin{align*}\n    $CURSOR$\n\\end{align*}"), QStringLiteral("amsmath"), false},
        {tr("Cases Block"), QStringLiteral("\\begin{cases}\n    $CURSOR$ & \\text{if } \\\\\n     & \\text{otherwise}\n\\end{cases}"), QStringLiteral("amsmath"), false},
        {tr("Theorem / Proof"), QStringLiteral("\\begin{theorem}\n    $CURSOR$\n\\end{theorem}\n\\begin{proof}\n    \n\\end{proof}"), QStringLiteral("amsthm"), false},
        {tr("Derivative d/dx"), QStringLiteral("\\frac{\\mathrm{d}$CURSOR$}{\\mathrm{d}x}"), QString(), false},
        {tr("Partial Derivative"), QStringLiteral("\\frac{\\partial $CURSOR$}{\\partial x}"), QString(), false},
        {tr("Definite Integral"), QStringLiteral("\\int_{$CURSOR$}^{} \\,\\mathrm{d}x"), QString(), false},
        {tr("Summation"), QStringLiteral("\\sum_{i=1}^{n} $CURSOR$"), QString(), false},
        {tr("Limit"), QStringLiteral("\\lim_{x \\to \\infty} $CURSOR$"), QString(), false},
        {tr("Hyperlink (\\href)"), QStringLiteral("\\href{$CURSOR$}{}"), QStringLiteral("hyperref"), false},
        {tr("Code Listing (lstlisting)"), QStringLiteral("\\begin{lstlisting}[language=Python]\n$CURSOR$\n\\end{lstlisting}"), QStringLiteral("listings"), false}
    };
}

void LtxSymbolDrawer::loadUserSnippets()
{
    m_customSnippets.clear();
    DEF_SETTINGS;
    const int n = settings.beginReadArray(QStringLiteral("Snippets/Custom"));

    for (int i = 0; i < n; ++i) {
        settings.setArrayIndex(i);
        LtxSnippetEntry s;
        s.name = settings.value(QStringLiteral("name")).toString();
        s.body = settings.value(QStringLiteral("body")).toString();
        s.package = settings.value(QStringLiteral("package")).toString();
        s.isCustom = true;
        if (!s.name.isEmpty() && !s.body.isEmpty()) {
            m_customSnippets.append(s);
        }
    }

    settings.endArray();
}

void LtxSymbolDrawer::saveUserSnippets() const
{
    DEF_SETTINGS;
    settings.beginWriteArray(QStringLiteral("Snippets/Custom"), m_customSnippets.size());

    for (int i = 0; i < m_customSnippets.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("name"), m_customSnippets.at(i).name);
        settings.setValue(QStringLiteral("body"), m_customSnippets.at(i).body);
        settings.setValue(QStringLiteral("package"), m_customSnippets.at(i).package);
    }

    settings.endArray();
}

void LtxSymbolDrawer::recordRecentSymbol(const QString &latex)
{
    m_recentSymbols.removeAll(latex);
    m_recentSymbols.prepend(latex);
    while (m_recentSymbols.size() > 18) {
        m_recentSymbols.removeLast();
    }

    DEF_SETTINGS;
    SET_SETTINGS("Tools/RecentSymbols", m_recentSymbols);
    if (m_categoryCombo->currentIndex() == 1) {
        rebuildSymbolGrid();
    }
}

void LtxSymbolDrawer::rebuildSymbolGrid()
{
    const QString needle = m_searchEdit->text().trimmed();
    const int catIdx = m_categoryCombo->currentIndex();
    const QString catName = m_categoryCombo->currentText();

    m_symbolGrid->setUpdatesEnabled(false);
    m_symbolGrid->clear();

    auto matchesSearch = [&](const LtxSymbolEntry &sym) {
        if (needle.isEmpty()) return true;
        return sym.latex.contains(needle, Qt::CaseInsensitive)
            || sym.glyph.contains(needle, Qt::CaseInsensitive)
            || sym.category.contains(needle, Qt::CaseInsensitive)
            || sym.package.contains(needle, Qt::CaseInsensitive);
    };

    auto addItem = [&](const LtxSymbolEntry &sym) {
        auto *item = new QListWidgetItem(sym.glyph, m_symbolGrid);
        item->setTextAlignment(Qt::AlignCenter);
        item->setData(Qt::UserRole, sym.latex);
        item->setData(Qt::UserRole + 1, sym.package);
        item->setData(Qt::UserRole + 2, sym.mathMode);

        QString tip = sym.latex;
        if (!sym.package.isEmpty()) {
            tip += tr("\nPackage: %1").arg(sym.package);
        }
        if (sym.mathMode) {
            tip += tr("\n(Math mode)");
        }
        item->setToolTip(tip);
    };

    // the recents
    if (catIdx == 1) {
        for (const QString &tex : std::as_const(m_recentSymbols)) {
            for (const LtxSymbolEntry &sym : std::as_const(m_symbols)) {
                if (sym.latex == tex && matchesSearch(sym)) {
                    addItem(sym);
                    break;
                }
            }
        }
    } else {
        for (const LtxSymbolEntry &sym : std::as_const(m_symbols)) {
            if (catIdx != 0 && sym.category != catName) {
                continue;
            }

            if (matchesSearch(sym)) {
                addItem(sym);
            }
        }
    }

    m_symbolGrid->setUpdatesEnabled(true);
}

void LtxSymbolDrawer::rebuildSnippetList()
{
    const QString needle = m_searchEdit->text().trimmed();
    m_snippetList->clear();

    auto addSnip = [&](const LtxSnippetEntry &s, int customIdx) {
        if (!needle.isEmpty()
            && !s.name.contains(needle, Qt::CaseInsensitive)
            && !s.body.contains(needle, Qt::CaseInsensitive)) {
            return;
        }

        const QString title = s.isCustom ? tr("[Custom] %1").arg(s.name) : s.name;
        auto *item = new QListWidgetItem(title, m_snippetList);
        item->setData(Qt::UserRole, s.body);
        item->setData(Qt::UserRole + 1, s.package);
        item->setData(Qt::UserRole + 2, s.isCustom);
        item->setData(Qt::UserRole + 3, customIdx);
        QString tip = s.body;
        if (!s.package.isEmpty()) {
            tip += tr("\n\nPackage: %1").arg(s.package);
        }

        item->setToolTip(tip);
    };

    for (int i = 0; i < m_customSnippets.size(); ++i) {
        addSnip(m_customSnippets.at(i), i);
    }

    for (const LtxSnippetEntry &s : std::as_const(m_builtinSnippets)) {
        addSnip(s, -1);
    }
}

void LtxSymbolDrawer::onSymbolActivated(QListWidgetItem *item)
{
    if (!item) return;
    const QString tex = item->data(Qt::UserRole).toString();
    const QString pkg = m_chkEnsurePkg->isChecked() ? item->data(Qt::UserRole + 1).toString() : QString();
    const bool isMath = item->data(Qt::UserRole + 2).toBool();
    recordRecentSymbol(tex);
    emit insertRequested(tex, pkg, isMath && m_chkWrapMath->isChecked());
}

void LtxSymbolDrawer::onSnippetActivated(QListWidgetItem *item)
{
    if (!item) return;
    const QString body = item->data(Qt::UserRole).toString();
    const QString pkg = m_chkEnsurePkg->isChecked() ? item->data(Qt::UserRole + 1).toString() : QString();
    emit insertRequested(body, pkg, false);
}

static bool editSnippetDialog(QWidget *parent, LtxSnippetEntry &entry, bool isNew)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(isNew ? QObject::tr("New Custom Snippet") : QObject::tr("Edit Custom Snippet"));
    dlg.resize(440, 300);

    auto *layout = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout();
    auto *nameEdit = new QLineEdit(entry.name, &dlg);
    auto *pkgEdit = new QLineEdit(entry.package, &dlg);
    pkgEdit->setPlaceholderText(QObject::tr("Optional (e.g. amsmath, tikz)"));
    auto *bodyEdit = new QPlainTextEdit(entry.body, &dlg);
    bodyEdit->setPlaceholderText(QObject::tr("LaTeX body (use $CURSOR$ for caret placement)..."));

    form->addRow(QObject::tr("Name:"), nameEdit);
    form->addRow(QObject::tr("Package:"), pkgEdit);
    layout->addLayout(form);
    layout->addWidget(bodyEdit, 1);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(bb);

    if (dlg.exec() != QDialog::Accepted) return false;
    if (nameEdit->text().trimmed().isEmpty() || bodyEdit->toPlainText().isEmpty()) return false;

    entry.name = nameEdit->text().trimmed();
    entry.package = pkgEdit->text().trimmed();
    entry.body = bodyEdit->toPlainText();
    entry.isCustom = true;
    return true;
}

void LtxSymbolDrawer::onAddCustomSnippet()
{
    LtxSnippetEntry entry;
    if (editSnippetDialog(this, entry, true)) {
        m_customSnippets.prepend(entry);
        saveUserSnippets();
        rebuildSnippetList();
    }
}

void LtxSymbolDrawer::onEditCustomSnippet()
{
    QListWidgetItem *cur = m_snippetList->currentItem();
    if (!cur || !cur->data(Qt::UserRole + 2).toBool()) return;
    const int idx = cur->data(Qt::UserRole + 3).toInt();
    if (idx < 0 || idx >= m_customSnippets.size()) return;

    LtxSnippetEntry entry = m_customSnippets.at(idx);
    if (editSnippetDialog(this, entry, false)) {
        m_customSnippets[idx] = entry;
        saveUserSnippets();
        rebuildSnippetList();
    }
}

void LtxSymbolDrawer::onDeleteCustomSnippet()
{
    QListWidgetItem *cur = m_snippetList->currentItem();
    if (!cur || !cur->data(Qt::UserRole + 2).toBool()) return;
    const int idx = cur->data(Qt::UserRole + 3).toInt();
    if (idx < 0 || idx >= m_customSnippets.size()) return;

    if (QMessageBox::question(this, tr("Delete Snippet"),
        tr("Delete custom snippet '%1'?").arg(m_customSnippets.at(idx).name))
        == QMessageBox::Yes) {
        m_customSnippets.removeAt(idx);
        saveUserSnippets();
        rebuildSnippetList();
    }
}

LTX_END_NAMESPACE
