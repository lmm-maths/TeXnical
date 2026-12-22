#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <LtxCommandLine>
#include <compile/LtxLogParser>
#include <editor/LtxEditor>
#include <editor/LtxLexerFactory>
#include <indexer/LtxProjectIndexer>

#ifdef LTX_USE_NAMESPACE
using namespace LTX_NAMESPACE_NAME;
#endif

class TestCoreSuite : public QObject
{
    Q_OBJECT

private slots:
    void testLogParserFileLineAndWrappedLines();
    void testLogParserMissingFiles();
    void testCommandLineParsingAndJson();
    void testProjectIndexerTexAndBib();
    void testProseWordCounter();
    void testXmlContentSniffing();
};

void TestCoreSuite::testLogParserFileLineAndWrappedLines()
{
    const QByteArray wrappedPrefix = QByteArray("LaTeX Warning: Reference `sec:missing' on page 1 undefined on input line 42")
                                         .leftJustified(79, ' ');
    const QByteArray logBytes =
        "(./main.tex\n"
        "./chapters/intro.tex:14: Undefined control sequence.\n"
        "l.14 \\badcmd\n"
        "! Missing $ inserted.\n"
        "l.27 x_1\n"
        + wrappedPrefix + "\n"
        " (continuing).\n"
        "Overfull \\hbox (12.3pt too wide) in paragraph at lines 10--12\n"
        ")\n";

    const QString projDir = QStringLiteral("/tmp/testproj");
    const QList<LtxLogEntry> entries = LtxLogParser::parseContent(logBytes, projDir);

    QVERIFY(entries.size() >= 4);

    QCOMPARE(entries.at(0).severity, LtxLogEntry::Error);
    QCOMPARE(entries.at(0).line, 14);
    QVERIFY(entries.at(0).file.endsWith(QStringLiteral("/chapters/intro.tex")));
    QVERIFY(entries.at(0).message.contains(QStringLiteral("Undefined control sequence")));

    QCOMPARE(entries.at(1).severity, LtxLogEntry::Error);
    QCOMPARE(entries.at(1).line, 27);
    QVERIFY(entries.at(1).file.endsWith(QStringLiteral("/main.tex")));

    QCOMPARE(entries.at(2).severity, LtxLogEntry::Warning);
    QCOMPARE(entries.at(2).line, 42);

    QCOMPARE(entries.at(3).severity, LtxLogEntry::BadBox);
    QCOMPARE(entries.at(3).line, 10);
}

void TestCoreSuite::testLogParserMissingFiles()
{
    const QByteArray logBytes =
        "! LaTeX Error: File `tikzposter.cls' not found.\n"
        "! I can't find file `chapters/missing.tex'.\n"
        "Package biblatex Error: Style 'apa' not found.\n"
        "! Font OT1/cmr/m/n/10=ecrm1000 at 10.0pt not loadable: Metric (TFM) file not found.\n";

    const QStringList missing = LtxLogParser::extractMissingFiles(logBytes);
    QVERIFY(missing.contains(QStringLiteral("tikzposter.cls")));
    QVERIFY(missing.contains(QStringLiteral("chapters/missing.tex")));
    QVERIFY(missing.contains(QStringLiteral("apa.bbx")));
    QVERIFY(missing.contains(QStringLiteral("ecrm1000.tfm")));
}

void TestCoreSuite::testCommandLineParsingAndJson()
{
    LtxCommandLine::Result orig;
    orig.workingDirectory = QStringLiteral("/tmp/work");
    orig.projectDir = QStringLiteral("/tmp/work/paper");
    orig.readOnly = true;
    orig.buildOnOpen = true;
    orig.engine = QStringLiteral("xelatex");
    orig.theme = QStringLiteral("dark");
    orig.files.append({QStringLiteral("/tmp/work/paper/main.tex"), 42, 7});

    const QByteArray json = LtxCommandLine::toJson(orig);
    bool ok = false;
    const LtxCommandLine::Result roundTrip = LtxCommandLine::fromJson(json, &ok);

    QVERIFY(ok);
    QCOMPARE(roundTrip.projectDir, orig.projectDir);
    QCOMPARE(roundTrip.readOnly, true);
    QCOMPARE(roundTrip.buildOnOpen, true);
    QCOMPARE(roundTrip.engine, QStringLiteral("xelatex"));
    QCOMPARE(roundTrip.theme, QStringLiteral("dark"));
    QCOMPARE(roundTrip.files.size(), 1);
    QCOMPARE(roundTrip.files.first().path, QStringLiteral("/tmp/work/paper/main.tex"));
    QCOMPARE(roundTrip.files.first().line, 42);
    QCOMPARE(roundTrip.files.first().column, 7);
}

void TestCoreSuite::testProjectIndexerTexAndBib()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QDir root(dir.path());
    QVERIFY(root.mkdir(QStringLiteral("build")));

    {
        QFile f(root.filePath(QStringLiteral("main.tex")));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(
            "\\section{Introduction}\\label{sec:intro}\n"
            "% \\label{sec:commented}\n"
            "\\begin{table}\\caption{Results}\\label{tab:res}\\end{table}\n");
    }
    {
        QFile f(root.filePath(QStringLiteral("build/ignored.tex")));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("\\label{sec:ignored}\n");
    }
    {
        QFile f(root.filePath(QStringLiteral("refs.bib")));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(
            "@article{knuth1984,\n"
            "  author = {Donald E. Knuth},\n"
            "  title = {Literate Programming},\n"
            "  journal = {The Computer Journal},\n"
            "  year = {1984}\n"
            "}\n");
    }

    LtxProjectIndexer indexer;
    QSignalSpy spy(&indexer, &LtxProjectIndexer::indexUpdated);
    indexer.setRootPath(dir.path());
    QVERIFY(spy.wait(5000));

    QVERIFY(indexer.hasLabel(QStringLiteral("sec:intro")));
    QVERIFY(!indexer.hasLabel(QStringLiteral("sec:commented")));
    QVERIFY(!indexer.hasLabel(QStringLiteral("sec:ignored")));
    QCOMPARE(indexer.findLabel(QStringLiteral("tab:res")).context, QStringLiteral("\\caption{Results}"));

    QVERIFY(indexer.hasBibEntry(QStringLiteral("knuth1984")));
    const LtxBibEntry bib = indexer.findBibEntry(QStringLiteral("knuth1984"));
    QCOMPARE(bib.author, QStringLiteral("Donald E. Knuth"));
    QCOMPARE(bib.year, QStringLiteral("1984"));

    const QString resolved = indexer.resolveProjectFile(
        QStringLiteral("refs"), root.filePath(QStringLiteral("main.tex")), {QStringLiteral(".bib")});
    QCOMPARE(QFileInfo(resolved).fileName(), QStringLiteral("refs.bib"));

    // Live buffer reindex
    indexer.scheduleBufferReindex(root.filePath(QStringLiteral("main.tex")),
                                  QStringLiteral("\\section{Live}\\label{sec:live}\n"));
    QVERIFY(spy.wait(2000));
    QVERIFY(indexer.hasLabel(QStringLiteral("sec:live")));
}

void TestCoreSuite::testProseWordCounter()
{
    const QByteArray tex =
        "\\documentclass{article}\n"
        "\\usepackage{amsmath}\n"
        "\\begin{document}\n"
        "\\section{First Section}\n"
        "% ignored comment words here\n"
        "Hello \\textbf{world} see \\ref{sec:intro} and \\cite{knuth1984}.\n"
        "Inline math $a + b = c$ and display \\[x^2 + y^2\\] done.\n"
        "\\end{document}\n"
        "Trailing ignored words.\n";

    // Counted words: First, Section, Hello, world, see, and, Inline, math, and, display, done = 11
    QCOMPARE(LtxEditor::countTexProseWords(tex), 11);
}

void TestCoreSuite::testXmlContentSniffing()
{
    QVERIFY(LtxLexerFactory::looksLikeXml(QStringLiteral("<?xml version=\"1.0\"?>\n<root/>")));
    QVERIFY(LtxLexerFactory::looksLikeXml(QStringLiteral("  <biber><config/></biber>")));
    QVERIFY(!LtxLexerFactory::looksLikeXml(QStringLiteral("\\documentclass{article}\n\\begin{document}")));
}

int runCoreTests(int argc, char *argv[])
{
    TestCoreSuite tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "tst_core.moc"

