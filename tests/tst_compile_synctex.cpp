#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <compile/LtxCompiler>
#include <compile/LtxSyncTex>

#ifdef LTX_USE_NAMESPACE
using namespace LTX_NAMESPACE_NAME;
#endif

class TestCompileSyncTexSuite : public QObject
{
    Q_OBJECT

private slots:
    void testHeadlessCompileAndSyncTexRoundTrip();
};

void TestCompileSyncTexSuite::testHeadlessCompileAndSyncTexRoundTrip()
{
    if (LtxCompiler::findLatexmkExecutable().isEmpty()) {
        QSKIP("latexmk not present in bundled texmf/ or PATH; skipping headless compile test.");
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString texPath = QDir(dir.path()).filePath(QStringLiteral("main.tex"));
    {
        QFile f(texPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(
            "\\documentclass{article}\n"
            "\\begin{document}\n"
            "\\section{Smoke Test}\n"
            "SyncTeX verification line.\n"
            "\\end{document}\n");
    }

    LtxCompiler compiler;
    QSignalSpy finishedSpy(&compiler, &LtxCompiler::compileFinished);
    QVERIFY(compiler.compile(texPath, LtxCompiler::Engine::PdfLaTeX));
    QVERIFY(finishedSpy.wait(30000));

    const QList<QVariant> args = finishedSpy.takeFirst();
    const bool success = args.at(0).toBool();
    const QString pdfPath = args.at(2).toString();
    QVERIFY(success);
    QVERIFY(QFileInfo::exists(pdfPath));
    QVERIFY(QFileInfo::exists(QDir(dir.path()).filePath(QStringLiteral("main.synctex.gz"))));

    // Forward Sync (line 3 -> 0-based line 3: "SyncTeX verification line.")
    const QVector<LtxSyncTarget> targets = LtxSyncTex::forwardSync(pdfPath, texPath, 3, 0);
    QVERIFY(!targets.isEmpty());

    // Inverse Sync back to main.tex
    const QPointF pt = targets.first().rect.center();
    const LtxSourceLocation loc = LtxSyncTex::inverseSync(pdfPath, targets.first().page, pt.x(), pt.y());
    QVERIFY(loc.valid);
    QCOMPARE(QFileInfo(loc.filePath).fileName(), QStringLiteral("main.tex"));
}

int runCompileSyncTexTests(int argc, char *argv[])
{
    TestCompileSyncTexSuite tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "tst_compile_synctex.moc"

