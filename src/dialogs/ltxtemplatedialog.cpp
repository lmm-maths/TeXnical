#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPdfDocument>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include <Qsci/qsciscintilla.h>

#include <compile/LtxCompiler>
#include <compile/LtxPackageManager>
#include <dialogs/LtxTemplateDialog>
#include <editor/lexers/LtxLatexLexer>
#include <editor/LtxColorScheme>
#include <editor/LtxLexerFactory>

LTX_NAMESPACE

namespace
{

QString userTemplatesRoot()
{
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(appData).filePath(QStringLiteral("templates"));
}

QString categoryDisplayName(const QString &folder)
{
    const QString f = folder.toLower();
    if (f == QLatin1String("academic")) return QObject::tr("Academic & Research");
    if (f == QLatin1String("student")) return QObject::tr("Student & Theses");
    if (f == QLatin1String("career")) return QObject::tr("Career & Branding");
    if (f == QLatin1String("books")) return QObject::tr("Books & Long-form");
    if (f == QLatin1String("presentations")) return QObject::tr("Presentations & Posters");
    if (f == QLatin1String("business")) return QObject::tr("Business & Legal");
    if (f == QLatin1String("pedagogy")) return QObject::tr("Exams & Teaching");
    if (f == QLatin1String("generic")) return QObject::tr("Everyday");
    return folder;
}

QString prettifyStem(const QString &stem)
{
    QStringList parts = stem.split(QLatin1Char('_'), Qt::SkipEmptyParts);
    for (QString &p : parts) {
        if (!p.isEmpty()) {
            p[0] = p[0].toUpper();
        }
    }
    return parts.join(QLatin1Char(' '));
}

}

/*!
    \struct LtxTemplateInfo
    \inmodule TeXnical
    \brief The LtxTemplateInfo struct holds catalog metadata for a single
    built-in or user-imported LaTeX template.
*/

/*!
    \class LtxTemplateDialog
    \inmodule TeXnical
    \brief The LtxTemplateDialog class provides a template gallery for creating
    new LaTeX projects or files.

    The catalog combines a blank document skeleton, bundled Qt resource
    templates under \c :/templates, and custom user templates stored under the
    application data \c templates/ directory. Users can filter by category or
    search text, inspect read-only source code, compile a live PDF preview, and
    import \c .tex files as reusable user templates.
*/

/*!
    \enum LtxTemplateDialog::Mode

    This enum specifies whether the dialog creates a new project directory or a
    new file inside an existing project.

    \value NewProject
           Creates a new project folder and writes the selected template as its
           main \c .tex file.
    \value NewFileInProject
           Writes the selected template into an existing project directory or
           one of its subfolders.
*/

/*!
    Constructs a template dialog operating in \a mode for the given
    \a activeProjectDir (used when creating a file inside an existing project)
    and \a parent.
*/
LtxTemplateDialog::LtxTemplateDialog(Mode mode, const QString &activeProjectDir, QWidget *parent)
    : QDialog(parent),
      m_mode(mode),
      m_activeProjectDir(activeProjectDir)
{
    setWindowTitle(m_mode == Mode::NewProject
        ? tr("New Project from Template")
        : tr("New File from Template"));
    resize(1120, 720);

    loadCatalog();
    setupUi();
    setupShortcuts();

    if (m_categoryList->count() > 0) {
        m_categoryList->setCurrentRow(0);
    }

    validateInputs();
}

/*!
    Destroys the dialog, terminating any running preview compilation process and
    deleting the temporary build directory.
*/
LtxTemplateDialog::~LtxTemplateDialog()
{
    if (m_previewProc && m_previewProc->state() != QProcess::NotRunning) {
        m_previewProc->kill();
        m_previewProc->waitForFinished(500);
    }

    delete m_tempDir;
}

void LtxTemplateDialog::loadCatalog()
{
    m_templates.clear();

    m_templates.append({
        QStringLiteral("blank"),
        tr("Blank Document"),
        tr("Blank"),
        QString(),
        QStringLiteral("article"),
        QStringLiteral("pdfLaTeX"),
        tr("Minimal clean LaTeX article skeleton ready for your own preamble and content."),
        false
    });

    struct CatalogMeta
    {
        const char *qrcPath;
        const char *name;
        const char *category;
        const char *docClass;
        const char *engine;
        const char *desc;
    };

    static const CatalogMeta kBuiltins[] = {
        // Academic & Research
        {":/templates/academic/ieee.tex", "IEEE Transactions / Conference", "Academic & Research", "IEEEtran", "pdfLaTeX", "Two-column engineering and computer science standard layout."},
        {":/templates/academic/acm.tex", "ACM Proceedings", "Academic & Research", "acmart", "pdfLaTeX", "Association for Computing Machinery double/single-column template."},
        {":/templates/academic/elsevier.tex", "Elsevier Journal Article", "Academic & Research", "elsarticle", "pdfLaTeX", "Standard frontmatter & bibliography setup for Elsevier journals."},
        {":/templates/academic/springer.tex", "Springer Nature Journal", "Academic & Research", "sn-jnl", "pdfLaTeX", "Multi-disciplinary Springer Nature journal article layout."},
        {":/templates/academic/aps.tex", "APS / AIP Physics (REVTeX)", "Academic & Research", "revtex4-2", "pdfLaTeX", "American Physical Society two-column physics manuscript."},
        {":/templates/academic/ams.tex", "AMS Mathematics Article", "Academic & Research", "amsart", "pdfLaTeX", "American Mathematical Society layout with theorem/proof environments."},
        {":/templates/academic/ml.tex", "ML Conference Paper (NeurIPS/ICML Style)", "Academic & Research", "article", "pdfLaTeX", "Clean machine-learning paper layout with benchmark tables."},
        {":/templates/academic/nature.tex", "Nature / Science Style", "Academic & Research", "article", "pdfLaTeX", "High-density multi-column scientific summary layout."},

        // Student & Theses
        {":/templates/student/ib.tex", "IB Extended Essay / IA", "Student & Theses", "article", "pdfLaTeX", "Anonymous title page, word-count ignore tags, and citation hooks."},
        {":/templates/student/ap.tex", "AP Capstone / Research Paper", "Student & Theses", "article", "pdfLaTeX", "Structured secondary/undergraduate research paper template."},
        {":/templates/student/phd.tex", "PhD / Master's Thesis", "Student & Theses", "book", "pdfLaTeX", "Modular thesis layout with frontmatter, abstract, LoF/LoT, and chapters."},
        {":/templates/student/lab.tex", "Science Lab Report", "Student & Theses", "article", "pdfLaTeX", "Abstract, apparatus, procedure, data table, error propagation, conclusion."},
        {":/templates/student/problemset.tex", "Homework / Problem Set", "Student & Theses", "article", "pdfLaTeX", "Course header with shaded Problem and Solution boxes."},
        {":/templates/student/cornell.tex", "Cornell / Margin Lecture Notes", "Student & Theses", "article", "pdfLaTeX", "Asymmetric wide-margin layout with cue annotations and summary box."},
        {":/templates/student/cheatsheet.tex", "Exam Formula Cheatsheet", "Student & Theses", "article", "pdfLaTeX", "Ultra-compact 3-column landscape reference sheet."},

        // Career & Branding
        {":/templates/career/jakes.tex", "Jake's Resume (ATS-Friendly)", "Career & Branding", "article", "pdfLaTeX", "Single-page, high-density, clean horizontal-rule resume."},
        {":/templates/career/modern_cv.tex", "Modern Sidebar CV", "Career & Branding", "article", "pdfLaTeX", "Two-column visual CV with TikZ skill bars and photo slot."},
        {":/templates/career/cv.tex", "Academic Curriculum Vitae", "Career & Branding", "article", "pdfLaTeX", "Multi-page academic CV for publications, grants, and teaching."},
        {":/templates/career/cover_letter.tex", "Matching Cover Letter", "Career & Branding", "article", "pdfLaTeX", "Clean formal cover letter paired with resume header styling."},
        {":/templates/career/sop.tex", "Statement of Purpose (SOP)", "Career & Branding", "article", "pdfLaTeX", "Readable graduate-admissions essay layout."},

        // Books & Long-form
        {":/templates/books/crc.tex", "CRC Press / Monograph", "Books & Long-form", "book", "pdfLaTeX", "6.14x9.21 monograph & textbook layout."},
        {":/templates/books/springer_book.tex", "Springer Math Textbook", "Books & Long-form", "book", "pdfLaTeX", "Numbered theorem, definition, proof, and exercise layout."},
        {":/templates/books/oreilly.tex", "O'Reilly / Tech Programming Book", "Books & Long-form", "book", "pdfLaTeX", "Code listings, tip callout boxes, and terminal output blocks."},
        {":/templates/books/fiction.tex", "Fiction Novel / Paperback (6x9)", "Books & Long-form", "book", "pdfLaTeX", "6x9 trade paperback trim with scene breaks and frontmatter."},
        {":/templates/books/cookbook.tex", "Cookbook / Recipe Sheet", "Books & Long-form", "article", "pdfLaTeX", "Two-column ingredients + numbered steps with prep/cook badges."},
        {":/templates/books/rpg.tex", "Tabletop RPG Homebrew", "Books & Long-form", "article", "pdfLaTeX", "Parchment page color, crimson headers, and monster stat blocks."},

        // Presentations & Posters
        {":/templates/presentations/metropolis_beamer.tex", "Beamer — Minimalist (Metropolis)", "Presentations & Posters", "beamer", "XeLaTeX", "Modern 16:9 flat presentation deck."},
        {":/templates/presentations/academic_beamer.tex", "Beamer — Classic Academic (Madrid)", "Presentations & Posters", "beamer", "pdfLaTeX", "Traditional 16:9 university lecture slides with institution footer."},
        {":/templates/presentations/conference.tex", "Conference Poster (A0)", "Presentations & Posters", "tikzposter", "pdfLaTeX", "Multi-column A0 portrait academic poster."},
        {":/templates/presentations/infograph.tex", "One-Page Visual Infographic", "Presentations & Posters", "article", "pdfLaTeX", "KPI cards, TikZ workflow diagram, and colorful banner."},

        // Business & Legal
        {":/templates/business/business_letter.tex", "Formal Business Letter", "Business & Legal", "article", "pdfLaTeX", "Aligned sender/recipient blocks, date, subject, and signature."},
        {":/templates/business/invoice.tex", "Invoice / Receipt", "Business & Legal", "article", "pdfLaTeX", "Structured invoice with itemized line table and totals."},
        {":/templates/business/project.tex", "Project Proposal & Timeline", "Business & Legal", "article", "pdfLaTeX", "Executive summary, TikZ Gantt timeline, and budget table."},
        {":/templates/business/api.tex", "Technical / API Manual", "Business & Legal", "article", "pdfLaTeX", "Revision table, colored endpoint cards, and JSON code blocks."},
        {":/templates/business/meeting.tex", "Meeting Minutes & Action Items", "Business & Legal", "article", "pdfLaTeX", "Attendees, agenda notes, and owner/deadline action table."},
        {":/templates/business/nda.tex", "Non-Disclosure Agreement (NDA)", "Business & Legal", "article", "pdfLaTeX", "Numbered legal clauses, recitals, and dual signature blocks."},

        // Exams & Teaching
        {":/templates/pedagogy/exam.tex", "Multiple-Choice & Written Exam", "Exams & Teaching", "exam", "pdfLaTeX", "Automatic point totals, cover grading table, and [answers] toggle."},
        {":/templates/pedagogy/syllabus.tex", "Course Syllabus", "Exams & Teaching", "article", "pdfLaTeX", "Grading breakdown, weekly schedule grid, and policy callouts."},
        {":/templates/pedagogy/worksheet.tex", "Math / Practice Worksheet", "Exams & Teaching", "article", "pdfLaTeX", "Fill-in-the-blanks, TikZ coordinate grid, and matching columns."},
        {":/templates/pedagogy/flashcards.tex", "Printable Study Flashcards", "Exams & Teaching", "flashcards", "pdfLaTeX", "Double-sided printable Avery 5371 study card deck."},

        // Everyday
        {":/templates/generic/planner.tex", "Weekly Printable Planner", "Everyday", "article", "pdfLaTeX", "Landscape Monday–Sunday hourly time-grid schedule."},
        {":/templates/generic/cert.tex", "Certificate of Completion", "Everyday", "article", "pdfLaTeX", "Landscape ornamental TikZ border, seal slot, and signature lines."},
        {":/templates/generic/menu.tex", "Restaurant Menu / Event Programme", "Everyday", "article", "pdfLaTeX", "Two-column menu layout with dotted price leaders."},
        {":/templates/generic/newsletter.tex", "Community Newsletter / Bulletin", "Everyday", "article", "pdfLaTeX", "Three-column newspaper masthead with pull-quote callout."}
    };

    QSet<QString> knownPaths;
    for (const CatalogMeta &m : kBuiltins) {
        const QString p = QString::fromLatin1(m.qrcPath);
        knownPaths.insert(p);
        m_templates.append({
            QFileInfo(p).completeBaseName(),
            QString::fromUtf8(m.name),
            QString::fromUtf8(m.category),
            p,
            QString::fromLatin1(m.docClass),
            QString::fromLatin1(m.engine),
            QString::fromUtf8(m.desc),
            false
        });
    }

    // Auto-discover any extra QRC templates added in the future
    QDirIterator qrcIt(QStringLiteral(":/templates"), {QStringLiteral("*.tex")},
        QDir::Files, QDirIterator::Subdirectories);
    while (qrcIt.hasNext()) {
        const QString path = qrcIt.next();
        if (knownPaths.contains(path)) continue;
        const QFileInfo fi(path);
        const QString parentFolder = QFileInfo(fi.absolutePath()).fileName();
        m_templates.append({
            fi.completeBaseName(),
            prettifyStem(fi.completeBaseName()),
            categoryDisplayName(parentFolder),
            path,
            QStringLiteral("article"),
            QStringLiteral("pdfLaTeX"),
            tr("Bundled template (%1)").arg(path),
            false
        });
    }

    // Auto-discover user custom templates under AppDataLocation/templates/
    const QString userRoot = userTemplatesRoot();
    if (QFileInfo::exists(userRoot)) {
        QDirIterator userIt(userRoot, {QStringLiteral("*.tex")},
            QDir::Files, QDirIterator::Subdirectories);
        while (userIt.hasNext()) {
            const QFileInfo fi(userIt.next());
            m_templates.append({
                fi.completeBaseName(),
                prettifyStem(fi.completeBaseName()),
                tr("User Templates"),
                fi.absoluteFilePath(),
                QStringLiteral("custom"),
                QStringLiteral("pdfLaTeX"),
                tr("Custom user template at %1").arg(fi.absoluteFilePath()),
                true
            });
        }
    }
}

void LtxTemplateDialog::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // Search + Save User Template bar
    auto *topRow = new QHBoxLayout();
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Search templates by name, class (e.g. IEEEtran, beamer), or description..."));
    m_searchEdit->setClearButtonEnabled(true);
    auto *btnSaveUser = new QPushButton(tr("Import .tex as User Template..."), this);
    topRow->addWidget(m_searchEdit, 1);
    topRow->addWidget(btnSaveUser);

    // Gallery 3-pane splitter
    auto *mainSplit = new QSplitter(Qt::Horizontal, this);
    mainSplit->setChildrenCollapsible(false);

    // Categories
    m_categoryList = new QListWidget(mainSplit);
    m_categoryList->setMaximumWidth(195);
    m_categoryList->setUniformItemSizes(true);
    const QStringList categories = {
        tr("All Templates"),
        tr("Blank"),
        tr("Academic & Research"),
        tr("Student & Theses"),
        tr("Career & Branding"),
        tr("Books & Long-form"),
        tr("Presentations & Posters"),
        tr("Business & Legal"),
        tr("Exams & Teaching"),
        tr("Everyday"),
        tr("User Templates")
    };
    m_categoryList->addItems(categories);

    // Template List
    m_templateList = new QListWidget(mainSplit);
    m_templateList->setMinimumWidth(250);
    m_templateList->setUniformItemSizes(true);

    // Metadata + Preview
    auto *rightPane = new QWidget(mainSplit);
    auto *rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(6);

    m_metaHeaderLabel = new QLabel(rightPane);
    QFont hf = m_metaHeaderLabel->font();
    hf.setBold(true);
    hf.setPointSize(hf.pointSize() + 1);
    m_metaHeaderLabel->setFont(hf);

    m_metaDescLabel = new QLabel(rightPane);
    m_metaDescLabel->setWordWrap(true);
    m_metaDescLabel->setEnabled(false);

    m_previewTabs = new QTabWidget(rightPane);

    m_codePreview = new QsciScintilla(m_previewTabs);
    m_codePreview->setUtf8(true);
    m_codePreview->setReadOnly(true);
    m_codePreview->setWrapMode(QsciScintilla::WrapNone);
    m_codePreview->setMarginLineNumbers(0, true);
    m_codePreview->setMarginWidth(0, QStringLiteral("0000"));
    m_codePreview->setMarginWidth(1, 0);
    m_codeLexer = new LtxLatexLexer(m_codePreview);
    m_codePreview->setLexer(m_codeLexer);
    const LtxColorScheme scheme = LtxColorScheme::effectiveScheme();
    LtxLexerFactory::applyColorScheme(m_codeLexer, scheme);
    m_codePreview->setColor(scheme.styleDefault);
    m_codePreview->setPaper(scheme.paper);
    m_codePreview->setMarginsForegroundColor(scheme.marginFg);
    m_codePreview->setMarginsBackgroundColor(scheme.marginBg);

    auto *pdfPage = new QWidget(m_previewTabs);
    auto *pdfLayout = new QVBoxLayout(pdfPage);
    pdfLayout->setContentsMargins(4, 4, 4, 4);
    auto *pdfBar = new QHBoxLayout();
    m_btnCompilePdf = new QPushButton(tr("Render Live PDF Preview (F5)"), pdfPage);
    pdfBar->addWidget(m_btnCompilePdf);
    pdfBar->addStretch();
    auto *pdfScroll = new QScrollArea(pdfPage);
    pdfScroll->setWidgetResizable(true);
    m_pdfPreviewLabel = new QLabel(tr("Click 'Render Live PDF Preview (F5)' to compile this template."), pdfScroll);
    m_pdfPreviewLabel->setAlignment(Qt::AlignCenter);
    pdfScroll->setWidget(m_pdfPreviewLabel);
    pdfLayout->addLayout(pdfBar);
    pdfLayout->addWidget(pdfScroll, 1);

    m_previewTabs->addTab(m_codePreview, tr("Template Source (Read-Only)"));
    m_previewTabs->addTab(pdfPage, tr("PDF Preview"));

    rightLayout->addWidget(m_metaHeaderLabel);
    rightLayout->addWidget(m_metaDescLabel);
    rightLayout->addWidget(m_previewTabs, 1);

    mainSplit->addWidget(m_categoryList);
    mainSplit->addWidget(m_templateList);
    mainSplit->addWidget(rightPane);
    mainSplit->setStretchFactor(0, 0);
    mainSplit->setStretchFactor(1, 1);
    mainSplit->setStretchFactor(2, 2);

    // Destination setup box
    auto *destBox = new QGroupBox(
        m_mode == Mode::NewProject ? tr("New Project Location (creates new folder)")
            : tr("New File Location (inside active project)"),
        this);
    auto *destForm = new QFormLayout(destBox);

    if (m_mode == Mode::NewProject) {
        DEF_SETTINGS;
        const QString defaultBase = GET_SETTINGS_WITH("Project/LastParentDir", QString, QDir::homePath());

        auto *baseRow = new QHBoxLayout();
        m_baseDirEdit = new QLineEdit(QFileInfo::exists(defaultBase) ? defaultBase : QDir::homePath(), destBox);
        auto *btnBrowse = new QPushButton(tr("Browse..."), destBox);
        baseRow->addWidget(m_baseDirEdit, 1);
        baseRow->addWidget(btnBrowse);

        auto *nameRow = new QHBoxLayout();
        m_projectNameEdit = new QLineEdit(QStringLiteral("MyLatexProject"), destBox);
        m_fileNameEdit = new QLineEdit(QStringLiteral("main.tex"), destBox);
        m_fileNameEdit->setMaximumWidth(160);
        nameRow->addWidget(m_projectNameEdit, 1);
        nameRow->addWidget(new QLabel(tr("Main File:")));
        nameRow->addWidget(m_fileNameEdit);

        auto *optRow = new QHBoxLayout();
        m_chkCreateFiguresDir = new QCheckBox(tr("Create figures/ subfolder"), destBox);
        m_chkInitGit = new QCheckBox(tr("Initialize local Git repository"), destBox);
        optRow->addWidget(m_chkCreateFiguresDir);
        optRow->addWidget(m_chkInitGit);
        optRow->addStretch();

        destForm->addRow(tr("Parent Folder:"), baseRow);
        destForm->addRow(tr("Project Name:"), nameRow);
        destForm->addRow(optRow);

        connect(btnBrowse, &QPushButton::clicked, this, &LtxTemplateDialog::onBrowseParentOrSubdir);
        connect(m_baseDirEdit, &QLineEdit::textChanged, this, &LtxTemplateDialog::validateInputs);
        connect(m_projectNameEdit, &QLineEdit::textChanged, this, &LtxTemplateDialog::validateInputs);
        connect(m_fileNameEdit, &QLineEdit::textChanged, this, &LtxTemplateDialog::validateInputs);
    } else {
        auto *subRow = new QHBoxLayout();
        m_subDirCombo = new QComboBox(destBox);
        m_subDirCombo->setEditable(true);
        m_subDirCombo->addItem(QStringLiteral("."));
        if (!m_activeProjectDir.isEmpty()) {
            const QDir rootDir(m_activeProjectDir);
            QDirIterator dirIt(m_activeProjectDir, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (dirIt.hasNext()) {
                const QString d = dirIt.next();
                if (!QFileInfo(d).fileName().startsWith(QLatin1Char('.'))) {
                    m_subDirCombo->addItem(rootDir.relativeFilePath(d));
                }
            }
        }

        m_fileNameEdit = new QLineEdit(nextAvailableFileName(m_activeProjectDir), destBox);
        m_chkCopyInclude = new QCheckBox(tr("Copy \\input{...} snippet to clipboard"), destBox);
        m_chkCopyInclude->setChecked(true);

        subRow->addWidget(m_subDirCombo, 1);
        subRow->addWidget(new QLabel(tr("File Name:")));
        subRow->addWidget(m_fileNameEdit, 1);

        destForm->addRow(tr("Subfolder:"), subRow);
        destForm->addRow(m_chkCopyInclude);

        connect(m_subDirCombo, &QComboBox::currentTextChanged, this, &LtxTemplateDialog::validateInputs);
        connect(m_fileNameEdit, &QLineEdit::textChanged, this, &LtxTemplateDialog::validateInputs);
    }

    m_resolvedPathLabel = new QLabel(destBox);
    m_validationLabel = new QLabel(destBox);
    destForm->addRow(tr("Target Path:"), m_resolvedPathLabel);
    destForm->addRow(QString(), m_validationLabel);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_btnCreate = buttons->addButton(
        m_mode == Mode::NewProject ? tr("Create Project") : tr("Create File"),
        QDialogButtonBox::AcceptRole);
    m_btnCreate->setDefault(true);

    root->addLayout(topRow);
    root->addWidget(mainSplit, 1);
    root->addWidget(destBox);
    root->addWidget(buttons);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &LtxTemplateDialog::rebuildTemplateList);
    connect(m_categoryList, &QListWidget::currentRowChanged, this, &LtxTemplateDialog::rebuildTemplateList);
    connect(m_templateList, &QListWidget::currentItemChanged,
            this, [this](QListWidgetItem *cur, QListWidgetItem *) { onTemplateSelected(cur); });
    connect(m_templateList, &QListWidget::itemDoubleClicked, this, [this]() {
        if (m_btnCreate->isEnabled()) onAcceptClicked();
    });

    connect(m_btnCompilePdf, &QPushButton::clicked, this, &LtxTemplateDialog::compileRealPdfPreview);
    connect(btnSaveUser, &QPushButton::clicked, this, &LtxTemplateDialog::onSaveAsUserTemplate);
    connect(buttons, &QDialogButtonBox::accepted, this, &LtxTemplateDialog::onAcceptClicked);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void LtxTemplateDialog::setupShortcuts()
{
    auto *f5 = new QShortcut(QKeySequence(Qt::Key_F5), this);
    connect(f5, &QShortcut::activated, this, &LtxTemplateDialog::compileRealPdfPreview);
}

void LtxTemplateDialog::rebuildTemplateList()
{
    const QString needle = m_searchEdit->text().trimmed();
    const QString cat = m_categoryList->currentItem() ? m_categoryList->currentItem()->text() : tr("All Templates");
    const bool showAll = (cat == tr("All Templates"));

    m_templateList->clear();
    for (int i = 0; i < m_templates.size(); ++i) {
        const LtxTemplateInfo &t = m_templates.at(i);
        if (!showAll && t.category != cat) {
            continue;
        }
        if (!needle.isEmpty()) {
            const bool match = t.name.contains(needle, Qt::CaseInsensitive)
            || t.documentClass.contains(needle, Qt::CaseInsensitive)
                || t.category.contains(needle, Qt::CaseInsensitive)
                || t.description.contains(needle, Qt::CaseInsensitive);
            if (!match) continue;
        }

        auto *item = new QListWidgetItem(
            QStringLiteral("%1  [%2]").arg(t.name, t.documentClass),
            m_templateList);
        item->setData(Qt::UserRole, i);
        item->setToolTip(t.description);
    }

    if (m_templateList->count() > 0) {
        m_templateList->setCurrentRow(0);
    }
}

QString LtxTemplateDialog::readTemplateContent(const LtxTemplateInfo &info) const
{
    if (info.qrcOrFilePath.isEmpty()) {
        return QStringLiteral(
            "\\documentclass[11pt]{article}\n"
            "\\usepackage[utf8]{inputenc}\n"
            "\\usepackage{amsmath,amssymb,graphicx}\n\n"
            "\\title{[Document Title]}\n"
            "\\author{[Author Name]}\n"
            "\\date{\\today}\n\n"
            "\\begin{document}\n"
            "\\maketitle\n\n"
            "\\section{Introduction}\n\n"
            "\\end{document}\n");
    }

    QFile f(info.qrcOrFilePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QStringLiteral("% Could not load template: ") + info.qrcOrFilePath;
    }
    return QString::fromUtf8(f.readAll());
}

void LtxTemplateDialog::onTemplateSelected(QListWidgetItem *current)
{
    if (!current) {
        return;
    }

    const int idx = current->data(Qt::UserRole).toInt();
    if (idx < 0 || idx >= m_templates.size()) {
        return;
    }

    const LtxTemplateInfo &info = m_templates.at(idx);
    m_selectedEngine = info.engine;
    m_currentContent = readTemplateContent(info);

    m_metaHeaderLabel->setText(
        tr("%1  —  Class: %2  |  Engine: %3")
            .arg(info.name, info.documentClass, info.engine));
    m_metaDescLabel->setText(info.description);

    m_codePreview->setReadOnly(false);
    m_codePreview->setText(m_currentContent);
    m_codePreview->setReadOnly(true);
    m_pdfPreviewLabel->setText(tr("Click 'Render Live PDF Preview (F5)' to compile this template."));
}

QString LtxTemplateDialog::nextAvailableFileName(const QString &dirPath) const
{
    if (dirPath.isEmpty()) return QStringLiteral("section1.tex");
    const QDir dir(dirPath);
    for (int i = 1; i < 1000; ++i) {
        const QString cand = QStringLiteral("section%1.tex").arg(i);
        if (!QFileInfo::exists(dir.filePath(cand))) {
            return cand;
        }
    }

    return QStringLiteral("new_file.tex");
}

void LtxTemplateDialog::onBrowseParentOrSubdir()
{
    const QString cur = m_baseDirEdit->text().trimmed();
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Parent Folder"),
        QFileInfo::exists(cur) ? cur : QDir::homePath());

    if (!dir.isEmpty()) {
        m_baseDirEdit->setText(dir);
    }
}

void LtxTemplateDialog::validateInputs()
{
    QString err;
    bool valid = true;

    QString fileName = m_fileNameEdit->text().trimmed();
    if (!fileName.isEmpty() && !fileName.contains(QLatin1Char('.'))) {
        fileName += QStringLiteral(".tex");
    }

    if (m_mode == Mode::NewProject) {
        const QString parent = m_baseDirEdit->text().trimmed();
        const QString projName = m_projectNameEdit->text().trimmed();
        const QFileInfo parentInfo(parent);

        if (parent.isEmpty() || !parentInfo.exists() || !parentInfo.isDir()) {
            valid = false;
            err = tr("Parent folder does not exist.");
        } else if (projName.isEmpty() || projName.contains(QLatin1Char('/'))
                   || projName.contains(QLatin1Char('\\')) || projName == QLatin1String("..")
                   || projName == QLatin1String(".")) {
            valid = false;
            err = tr("Enter a valid project folder name.");
        } else if (fileName.isEmpty() || fileName.contains(QLatin1Char('/'))
                   || fileName.contains(QLatin1Char('\\'))) {
            valid = false;
            err = tr("Enter a valid main .tex filename.");
        } else {
            const QString targetProjDir = QDir::cleanPath(QDir(parent).filePath(projName));
            const QString targetFile = QDir(targetProjDir).filePath(fileName);
            m_resolvedPathLabel->setText(targetFile);

            if (QFileInfo::exists(targetProjDir)) {
                valid = false;
                err = tr("Folder already exists. Choose a new name or use 'Open Project Folder...'.");
            }
        }

        if (!valid && m_resolvedPathLabel->text().isEmpty()) {
            m_resolvedPathLabel->setText(QStringLiteral("—"));
        }
    } else {
        const QString sub = m_subDirCombo->currentText().trimmed();
        const QString cleanSub = (sub.isEmpty() || sub == QLatin1String(".")) ? QString() : sub;
        if (cleanSub.contains(QStringLiteral(".."))) {
            valid = false;
            err = tr("Subfolder cannot escape project root.");
        } else if (fileName.isEmpty() || fileName.contains(QLatin1Char('/'))
                   || fileName.contains(QLatin1Char('\\'))) {
            valid = false;
            err = tr("Enter a valid filename.");
        } else {
            const QString targetDir = cleanSub.isEmpty()
            ? m_activeProjectDir
            : QDir(m_activeProjectDir).filePath(cleanSub);
            const QString targetFile = QDir::cleanPath(QDir(targetDir).filePath(fileName));
            m_resolvedPathLabel->setText(targetFile);

            if (QFileInfo::exists(targetFile)) {
                valid = false;
                err = tr("A file with this name already exists.");
            }
        }
    }

    m_btnCreate->setEnabled(valid);
    if (valid) {
        m_validationLabel->setStyleSheet(QStringLiteral("color: #16a34a;"));
        m_validationLabel->setText(tr("Ready to create."));
    } else {
        m_validationLabel->setStyleSheet(QStringLiteral("color: #dc2626;"));
        m_validationLabel->setText(err);
    }
}

void LtxTemplateDialog::onSaveAsUserTemplate()
{
    const QString srcPath = QFileDialog::getOpenFileName(
        this, tr("Import .tex File as User Template"),
        m_activeProjectDir.isEmpty() ? QDir::homePath() : m_activeProjectDir,
        tr("LaTeX Files (*.tex);;All Files (*)"));
    if (srcPath.isEmpty()) return;

    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Template Name"), tr("Name for this user template:"),
        QLineEdit::Normal, QFileInfo(srcPath).completeBaseName(), &ok);

    if (!ok || name.trimmed().isEmpty()) return;

    QString safeName = name.trimmed().toLower().replace(QLatin1Char(' '), QLatin1Char('_'));
    if (!safeName.endsWith(QLatin1String(".tex"))) safeName += QStringLiteral(".tex");

    const QString destDir = userTemplatesRoot();
    QDir().mkpath(destDir);
    const QString destPath = QDir(destDir).filePath(safeName);
    QFile::remove(destPath);
    if (!QFile::copy(srcPath, destPath)) {
        QMessageBox::warning(this, tr("Import Failed"), tr("Could not copy template to:\n%1").arg(destPath));
        return;
    }

    loadCatalog();
    m_categoryList->setCurrentRow(m_categoryList->count() - 1);
    rebuildTemplateList();
}

void LtxTemplateDialog::onAcceptClicked()
{
    validateInputs();
    if (!m_btnCreate->isEnabled()) {
        return;
    }

    QString fileName = m_fileNameEdit->text().trimmed();
    if (!fileName.contains(QLatin1Char('.'))) {
        fileName += QStringLiteral(".tex");
    }

    if (m_mode == Mode::NewProject) {
        const QString projDir = QDir::cleanPath(
            QDir(m_baseDirEdit->text().trimmed()).filePath(m_projectNameEdit->text().trimmed()));

        if (!QDir().mkpath(projDir)) {
            QMessageBox::warning(this, tr("Create Project Failed"),
                tr("Could not create project folder:\n%1").arg(projDir));
            return;
        }

        if (m_chkCreateFiguresDir->isChecked()) {
            QDir(projDir).mkdir(QStringLiteral("figures"));
        }

        const QString filePath = QDir(projDir).filePath(fileName);
        QSaveFile sf(filePath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(this, tr("Write Failed"),
                tr("Could not write file:\n%1").arg(filePath));
            return;
        }

        sf.write(m_currentContent.toUtf8());
        if (!sf.commit()) {
            QMessageBox::warning(this, tr("Write Failed"),
                tr("Failed to save file:\n%1").arg(filePath));
            return;
        }

        DEF_SETTINGS;
        SET_SETTINGS("Project/LastParentDir", QFileInfo(m_baseDirEdit->text().trimmed()).absoluteFilePath());

        m_createdProjectDir = projDir;
        m_createdFilePath = filePath;
    } else {
        const QString sub = m_subDirCombo->currentText().trimmed();
        const QString cleanSub = (sub.isEmpty() || sub == QLatin1String(".")) ? QString() : sub;
        const QString targetDir = cleanSub.isEmpty()
            ? m_activeProjectDir
            : QDir(m_activeProjectDir).filePath(cleanSub);
        if (!QDir().mkpath(targetDir)) {
            QMessageBox::warning(this, tr("Create Folder Failed"),
                tr("Could not create subfolder:\n%1").arg(targetDir));
            return;
        }
        const QString filePath = QDir::cleanPath(QDir(targetDir).filePath(fileName));
        QSaveFile sf(filePath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(this, tr("Write Failed"),
                                 tr("Could not write file:\n%1").arg(filePath));
            return;
        }
        sf.write(m_currentContent.toUtf8());
        if (!sf.commit()) {
            QMessageBox::warning(this, tr("Write Failed"),
                tr("Failed to save file:\n%1").arg(filePath));
            return;
        }

        m_createdProjectDir = m_activeProjectDir;
        m_createdFilePath = filePath;
    }

    accept();
}

void LtxTemplateDialog::compileRealPdfPreview()
{
    if (m_currentContent.isEmpty()) return;

    const QString latexmk = LtxCompiler::findLatexmkExecutable();
    if (latexmk.isEmpty()) {
        m_pdfPreviewLabel->setText(tr("latexmk executable not found in bundled texmf/ or system PATH."));
        m_previewTabs->setCurrentIndex(1);
        return;
    }

    if (!m_tempDir) {
        m_tempDir = new QTemporaryDir();
    }

    if (!m_tempDir->isValid()) return;

    const QString texPath = m_tempDir->filePath(QStringLiteral("preview.tex"));
    QFile f(texPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        f.write(m_currentContent.toUtf8());
        f.close();
    }

    m_btnCompilePdf->setEnabled(false);
    m_pdfPreviewLabel->setText(tr("Compiling preview..."));
    m_previewTabs->setCurrentIndex(1);

    if (!m_previewProc) {
        m_previewProc = new QProcess(this);
        m_previewProc->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_previewProc, &QProcess::finished, this, [this](int exitCode) {
            m_btnCompilePdf->setEnabled(true);
            const QString pdfPath = m_tempDir->filePath(QStringLiteral("preview.pdf"));
            if (exitCode == 0 && QFileInfo::exists(pdfPath)) {
                QPdfDocument pdf;
                if (pdf.load(pdfPath) == QPdfDocument::Error::None && pdf.pageCount() > 0) {
                    const QSizeF ptSz = pdf.pagePointSize(0);
                    const qreal scale = 1.4 * devicePixelRatio();
                    const QImage img = pdf.render(0, QSize(qRound(ptSz.width() * scale), qRound(ptSz.height() * scale)));
                    QPixmap pm = QPixmap::fromImage(img);
                    pm.setDevicePixelRatio(devicePixelRatio());
                    m_pdfPreviewLabel->setPixmap(pm);
                    return;
                }
            }
            m_pdfPreviewLabel->setText(tr("Preview compile failed (template may require packages not installed yet):\n%1")
                .arg(QString::fromUtf8(m_previewProc->readAllStandardOutput()).right(600)));
        });
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString bundledBin = LtxCompiler::bundledTexBinDir();
    if (!bundledBin.isEmpty()) {
        env.insert(QStringLiteral("PATH"), bundledBin + QString(QDir::listSeparator()) + env.value(QStringLiteral("PATH")));
    }
    const QString userTexmf = LtxPackageManager::activeUserTexmfHome();
    if (!userTexmf.isEmpty()) {
        env.insert(QStringLiteral("TEXMFHOME"), userTexmf);
    }

    const QString engFlag = (m_selectedEngine == QLatin1String("XeLaTeX"))
        ? QStringLiteral("-xelatex")
        : (m_selectedEngine == QLatin1String("LuaLaTeX")
            ? QStringLiteral("-lualatex")
            : QStringLiteral("-pdf"));

    m_previewProc->setWorkingDirectory(m_tempDir->path());
    m_previewProc->setProcessEnvironment(env);
    m_previewProc->start(latexmk, {engFlag, QStringLiteral("-interaction=nonstopmode"),
        QStringLiteral("preview.tex")});
}

/*!
    Returns the absolute path of the created or target project directory.
*/
QString LtxTemplateDialog::createdProjectDir() const
{
    return m_createdProjectDir;
}

/*!
    Returns the absolute path of the created \c .tex file.
*/
QString LtxTemplateDialog::createdFilePath() const
{
    return m_createdFilePath;
}

/*!
    Returns the recommended TeX engine name for the selected template.
*/
QString LtxTemplateDialog::recommendedEngine() const
{
    return m_selectedEngine;
}

/*!
    Returns \c true if the user requested local Git initialization for the new
    project; otherwise returns \c false.
*/
bool LtxTemplateDialog::initGitRequested() const
{
    return m_chkInitGit && m_chkInitGit->isChecked();
}

/*!
    Returns \c true if the user requested copying an \c \\input{...} snippet to
    the clipboard for the newly created file; otherwise returns \c false.
*/
bool LtxTemplateDialog::copyIncludeRequested() const
{
    return m_chkCopyInclude && m_chkCopyInclude->isChecked();
}

LTX_END_NAMESPACE
