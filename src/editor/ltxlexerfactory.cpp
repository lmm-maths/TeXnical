#include <QFileInfo>
#include <QFontDatabase>
#include <QSet>

#include <Qsci/qscilexer.h>
#include <Qsci/qscilexerbash.h>
#include <Qsci/qscilexerbatch.h>
#include <Qsci/qscilexercmake.h>
#include <Qsci/qscilexercpp.h>
#include <Qsci/qscilexercsharp.h>
#include <Qsci/qscilexercss.h>
#include <Qsci/qscilexerd.h>
#include <Qsci/qscilexerdiff.h>
#include <Qsci/qscilexerfortran.h>
#include <Qsci/qscilexerfortran77.h>
#include <Qsci/qscilexerhtml.h>
#include <Qsci/qscilexerjava.h>
#include <Qsci/qscilexerjavascript.h>
#include <Qsci/qscilexerjson.h>
#include <Qsci/qscilexerlua.h>
#include <Qsci/qscilexermakefile.h>
#include <Qsci/qscilexermarkdown.h>
#include <Qsci/qscilexermatlab.h>
#include <Qsci/qscilexerperl.h>
#include <Qsci/qscilexerproperties.h>
#include <Qsci/qscilexerpython.h>
#include <Qsci/qscilexerruby.h>
#include <Qsci/qscilexersql.h>
#include <Qsci/qscilexertcl.h>
#include <Qsci/qscilexeryaml.h>

#include <editor/lexers/LtxBibLexer>
#include <editor/lexers/LtxConfigLexer>
#include <editor/lexers/LtxIstLexer>
#include <editor/lexers/LtxLatexLexer>
#include <editor/lexers/LtxLsRLexer>
#include <editor/lexers/LtxNoLexer>
#include <editor/lexers/LtxXmlLexer>
#include <editor/LtxColorScheme>
#include <editor/LtxLexerFactory>

LTX_NAMESPACE

/*!
    \class LtxLexerFactory
    \inmodule TeXnical
    \brief The LtxLexerFactory class constructs syntax lexers for project files
    and applies \l LtxColorScheme palettes uniformly across custom and
    built-in QScintilla lexers.

    \sa LtxColorScheme, LtxLatexLexer, LtxBibLexer, LtxXmlLexer
*/

/*!
    Creates and returns a QsciLexer parented to \a parent matching \a filePath
    and optional \a contentSample.

    Exact TeX filenames (\c ls-R, \c biber.conf, \c texmf.cnf, etc.) are
    checked first, followed by TeX/style, BibTeX, XML, MakeIndex style, XML
    content heuristic, INI config, and common programming-language extensions,
    falling back to \l LtxNoLexer. Style-file mode is automatically enabled on
    \l LtxLatexLexer for \c .sty, \c .cls, \c .dtx, and related extensions.
*/
QsciLexer *LtxLexerFactory::createForFile(const QString &filePath, const QString &contentSample, QObject *parent)
{
    const QFileInfo fi(filePath);
    const QString name = fi.fileName();
    const QString ext = fi.suffix().toLower();

    // first filename verbatim matching
    if (name == QLatin1String("ls-R") || name == QLatin1String("ls-r")) {
        return new LtxLsRLexer(parent);
    }

    if (name == QLatin1String("biber.conf")) {
        return new LtxXmlLexer(parent);
    }

    if (name == QLatin1String("texmf.cnf")
        || name == QLatin1String("updmap.cfg")
        || name == QLatin1String("fmtutil.cnf")
        || name == QLatin1String("mktex.cnf")) {
        return new LtxConfigLexer(parent);
    }

    // then LaTeX extensions alike
    static const QSet<QString> kTexDocExts = {
        QStringLiteral("tex"), QStringLiteral("ltx"), QStringLiteral("latex"),
        QStringLiteral("tikz"), QStringLiteral("pgf"),
        QStringLiteral("rnw"), QStringLiteral("snw")
    };

    static const QSet<QString> kTexStyleExts = {
        QStringLiteral("sty"), QStringLiteral("cls"), QStringLiteral("dtx"),
        QStringLiteral("ins"), QStringLiteral("lco"), QStringLiteral("clo"),
        QStringLiteral("def"), QStringLiteral("fd"),
        QStringLiteral("bbx"), QStringLiteral("cbx"), QStringLiteral("lbx"),
        QStringLiteral("dbx")
    };

    if (kTexDocExts.contains(ext) || kTexStyleExts.contains(ext)) {
        auto *lexer = new LtxLatexLexer(parent);
        lexer->setStyleFileMode(kTexStyleExts.contains(ext));
        return lexer;
    }

    // after that BibTeX / Biber
    if (ext == QLatin1String("bib")) {
        return new LtxBibLexer(parent);
    }

    // then XML-based formats
    static const QSet<QString> kXmlExts = {
        QStringLiteral("xml"), QStringLiteral("bcf"), QStringLiteral("csl"),
        QStringLiteral("xsd"), QStringLiteral("xsl"), QStringLiteral("xslt"),
        QStringLiteral("svg"), QStringLiteral("plist"), QStringLiteral("xhtml"),
        QStringLiteral("rdf"), QStringLiteral("qrc"), QStringLiteral("ui")
    };

    if (kXmlExts.contains(ext)) {
        return new LtxXmlLexer(parent);
    }

    // besides MakeIndex style files
    if (ext == QLatin1String("ist")) {
        return new LtxIstLexer(parent);
    }

    // moreover xml heuristics
    if (!contentSample.isEmpty() && looksLikeXml(contentSample)) {
        return new LtxXmlLexer(parent);
    }

    // lastly INI config files & misc otherwise
    if (ext == QLatin1String("cnf") || ext == QLatin1String("ini")
        || ext == QLatin1String("conf") || ext == QLatin1String("cfg")) {
        return new LtxConfigLexer(parent);
    }

    if (name.compare("CMakeLists.txt", Qt::CaseInsensitive) == 0 || ext == "cmake") {
        return new QsciLexerCMake(parent);
    }

    if (name.compare("Makefile", Qt::CaseInsensitive) == 0
        || name.compare("GNUmakefile", Qt::CaseInsensitive) == 0
        || ext == "mk" || ext == "mak") {
        return new QsciLexerMakefile(parent);
    }

    if (ext == "c" || ext == "h" || ext == "cpp" || ext == "cc" || ext == "cxx"
        || ext == "hpp" || ext == "hh" || ext == "hxx" || ext == "ino") {
        return new QsciLexerCPP(parent);
    }

    if (ext == "py" || ext == "pyw" || ext == "pyi") return new QsciLexerPython(parent);
    if (ext == "js" || ext == "mjs" || ext == "cjs" || ext == "ts" || ext == "jsx" || ext == "tsx")
        return new QsciLexerJavaScript(parent);
    if (ext == "json") return new QsciLexerJSON(parent);
    if (ext == "yaml" || ext == "yml") return new QsciLexerYAML(parent);
    if (ext == "html" || ext == "htm") return new QsciLexerHTML(parent);
    if (ext == "css" || ext == "qss" || ext == "scss") return new QsciLexerCSS(parent);
    if (ext == "md" || ext == "markdown") return new QsciLexerMarkdown(parent);
    if (ext == "sh" || ext == "bash" || ext == "zsh") return new QsciLexerBash(parent);
    if (ext == "bat" || ext == "cmd") return new QsciLexerBatch(parent);
    if (ext == "lua") return new QsciLexerLua(parent);
    if (ext == "rb") return new QsciLexerRuby(parent);
    if (ext == "pl" || ext == "pm") return new QsciLexerPerl(parent);
    if (ext == "java") return new QsciLexerJava(parent);
    if (ext == "cs") return new QsciLexerCSharp(parent);
    if (ext == "sql") return new QsciLexerSQL(parent);
    if (ext == "m") return new QsciLexerMatlab(parent);
    if (ext == "f90" || ext == "f95" || ext == "f03" || ext == "f08") return new QsciLexerFortran(parent);
    if (ext == "f" || ext == "for" || ext == "f77") return new QsciLexerFortran77(parent);
    if (ext == "diff" || ext == "patch") return new QsciLexerDiff(parent);
    if (ext == "properties" || ext == "toml") return new QsciLexerProperties(parent);
    if (ext == "tcl") return new QsciLexerTCL(parent);
    if (ext == "d") return new QsciLexerD(parent);

    return new LtxNoLexer(parent);
}

/*!
    Overload that creates a lexer for \a filePath without inspecting file
    contents.
*/
QsciLexer *LtxLexerFactory::createForFile(const QString &filePath, QObject *parent)
{
    return createForFile(filePath, QString(), parent);
}

/*!
    Returns \c true if \a contentSample appears to begin with XML markup
    (after an optional UTF-8 BOM and whitespace); otherwise returns \c false.
*/
bool LtxLexerFactory::looksLikeXml(const QString &contentSample)
{
    int i = 0;
    const int n = contentSample.size();
    if (n > 0 && contentSample.at(0) == QChar(0xFEFF)) {
        ++i;
    }

    while (i < n && contentSample.at(i).isSpace()) {
        ++i;
    }

    if (i >= n || contentSample.at(i) != QLatin1Char('<')) {
        return false;
    }

    const QString head = contentSample.mid(i, 64);
    if (head.startsWith(QLatin1String("<?xml"), Qt::CaseInsensitive)
        || head.startsWith(QLatin1String("<!DOCTYPE"), Qt::CaseInsensitive)
        || head.startsWith(QLatin1String("<!--"))) {
        return true;
    }

    if (i + 1 >= n) {
        return false;
    }

    const QChar c1 = contentSample.at(i + 1);
    if (!c1.isLetter() && c1 != QLatin1Char('_')) {
        return false;
    }

    const int limit = qMin(n, i + 512);
    for (int k = i + 2; k < limit; ++k) {
        const QChar c = contentSample.at(k);
        if (c == QLatin1Char('>')) {
            return true;
        }
        if (c == QLatin1Char('<')) {
            return false;
        }
    }

    return false;
}

/*!
    Applies \a scheme to \a lexer. Custom TeXnical lexers delegate directly to
    their \c applyColorScheme() member; built-in QScintilla lexers are themed
    by matching their style description strings.
*/
void LtxLexerFactory::applyColorScheme(QsciLexer *lexer, const LtxColorScheme &scheme)
{
    if (!lexer) {
        return;
    }

    if (auto *ltx = qobject_cast<LtxLatexLexer *>(lexer)) {
        ltx->applyColorScheme(scheme);
        return;
    }

    if (auto *bib = qobject_cast<LtxBibLexer *>(lexer)) {
        bib->applyColorScheme(scheme);
        return;
    }

    if (auto *xml = qobject_cast<LtxXmlLexer *>(lexer)) {
        xml->applyColorScheme(scheme);
        return;
    }

    if (auto *cfg = qobject_cast<LtxConfigLexer *>(lexer)) {
        cfg->applyColorScheme(scheme);
        return;
    }

    if (auto *ist = qobject_cast<LtxIstLexer *>(lexer)) {
        ist->applyColorScheme(scheme);
        return;
    }

    if (auto *lsr = qobject_cast<LtxLsRLexer *>(lexer)) {
        lsr->applyColorScheme(scheme);
        return;
    }

    if (auto *noLex = qobject_cast<LtxNoLexer *>(lexer)) {
        noLex->applyColorScheme(scheme);
        return;
    }

    const QFont fixedFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    lexer->setDefaultFont(fixedFont);
    lexer->setDefaultColor(scheme.styleDefault);
    lexer->setDefaultPaper(scheme.paper);

    for (int s = 0; s < 128; ++s) {
        const QString desc = lexer->description(s);
        if (desc.isEmpty()) {
            continue;
        }

        const QString d = desc.toLower();
        QColor fg = scheme.styleDefault;
        QColor bg = scheme.paper;
        QFont f = fixedFont;

        if (d.contains("comment")) {
            fg = scheme.styleComment;
            f.setItalic(true);
        } else if (d.contains("error") || d.contains("unclosed")) {
            fg = scheme.styleMathError;
        } else if (d.contains("heading") || d.contains("section") || d.contains("preprocessor")
            || d.contains("directive") || d.contains("macro")) {
            fg = scheme.styleSectioning;
            f.setBold(true);
        } else if (d.contains("keyword") || d.contains("instruction") || d.contains("command")) {
            fg = scheme.styleCommand;
            f.setBold(true);
        } else if (d.contains("string") || d.contains("char") || d.contains("verbatim")
            || d.contains("code") || d.contains("heredoc")) {
            fg = scheme.styleVerbatim;
            if (d.contains("code") || d.contains("verbatim")) {
                bg = scheme.styleVerbatimPaper;
            }
        } else if (d.contains("number") || d.contains("numeric")) {
            fg = scheme.styleDimension;
        } else if (d.contains("class") || d.contains("type") || d.contains("struct")
            || d.contains("tag") || d.contains("entity") || d.contains("function")) {
            fg = scheme.styleEnvironment;
        } else if (d.contains("link") || d.contains("url") || d.contains("reference")
            || d.contains("property") || d.contains("attribute") || d.contains("key")) {
            fg = scheme.styleReference;
        } else if (d.contains("operator") || d.contains("brace") || d.contains("bracket")
            || d.contains("delimiter") || d.contains("symbol")) {
            fg = scheme.styleDelimiter;
        }

        lexer->setColor(fg, s);
        lexer->setPaper(bg, s);
        lexer->setFont(f, s);
    }
}

LTX_END_NAMESPACE
