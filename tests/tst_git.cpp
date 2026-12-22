#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <git/LtxGitManager>

#ifdef LTX_USE_NAMESPACE
using namespace LTX_NAMESPACE_NAME;
#endif

class TestGitSuite : public QObject
{
    Q_OBJECT

private slots:
    void testNoAutoInitAndInitWithGitignore();
    void testCommitSnapshotDiffBranchAndRestore();
};

void TestGitSuite::testNoAutoInitAndInitWithGitignore()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    LtxGitManager git;
    QSignalSpy repoSpy(&git, &LtxGitManager::repositoryChanged);
    git.discoverRepository(dir.path());
    QVERIFY(repoSpy.wait(3000));

    // Must never auto-initialize
    const LtxGitRepoInfo noneInfo = repoSpy.takeFirst().at(0).value<LtxGitRepoInfo>();
    QVERIFY(!noneInfo.valid);
    QVERIFY(!git.hasRepository());

    // Explicit init with aux ignore and PDF tracking preserved (ignorePdf = false)
    git.initRepository(dir.path(), QStringLiteral("main"), true, false);
    QVERIFY(repoSpy.wait(3000));
    const LtxGitRepoInfo initInfo = repoSpy.takeFirst().at(0).value<LtxGitRepoInfo>();
    QVERIFY(initInfo.valid);
    QCOMPARE(initInfo.currentBranch, QStringLiteral("main"));

    QFile gi(QDir(dir.path()).filePath(QStringLiteral(".gitignore")));
    QVERIFY(gi.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString giText = QString::fromUtf8(gi.readAll());
    QVERIFY(giText.contains(QStringLiteral("*.aux")));
    QVERIFY(!giText.contains(QStringLiteral("*.pdf")));
}

void TestGitSuite::testCommitSnapshotDiffBranchAndRestore()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    LtxGitManager git;
    QSignalSpy repoSpy(&git, &LtxGitManager::repositoryChanged);
    QSignalSpy commitSpy(&git, &LtxGitManager::commitCreated);
    QSignalSpy histSpy(&git, &LtxGitManager::historyLoaded);
    QSignalSpy diffSpy(&git, &LtxGitManager::diffReady);
    QSignalSpy grepSpy(&git, &LtxGitManager::grepFinished);
    QSignalSpy refsSpy(&git, &LtxGitManager::refsLoaded);

    git.initRepository(dir.path(), QStringLiteral("main"), true, false);
    QVERIFY(repoSpy.wait(3000));

    const QString texPath = QDir(dir.path()).filePath(QStringLiteral("main.tex"));
    {
        QFile f(texPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("\\section{Intro}\nFirst version line.\n");
    }

    git.createCommit(QStringLiteral("Initial commit"), true);
    QVERIFY(commitSpy.wait(3000));
    const QString firstOid = commitSpy.takeFirst().at(0).toString();
    QVERIFY(!firstOid.isEmpty());

    // Auto-snapshot with no changes should not create a duplicate commit
    git.createAutoSnapshot(QStringLiteral("No-op"));
    QVERIFY(!commitSpy.wait(400));

    // Modify file and take labeled snapshot
    {
        QFile f(texPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("\\section{Intro}\nFirst version line.\nSecond version line.\n");
    }

    git.createLabeledSnapshot(QStringLiteral("Draft v1"));
    QVERIFY(commitSpy.wait(3000));
    const QString secondOid = commitSpy.takeFirst().at(0).toString();

    git.loadHistory(0, 20);
    QVERIFY(histSpy.wait(3000));
    const QList<LtxGitCommit> commits = histSpy.takeFirst().at(0).value<QList<LtxGitCommit>>();
    QCOMPARE(commits.size(), 2);
    QVERIFY(commits.first().isSnapshot);

    git.loadRefs();
    QVERIFY(refsSpy.wait(3000));
    const QList<LtxGitTagInfo> tags = refsSpy.takeFirst().at(1).value<QList<LtxGitTagInfo>>();
    QVERIFY(!tags.isEmpty());
    QVERIFY(tags.first().isSnapshotTag);

    // Buffer diff between Commit 1 and Commit 2
    git.computeDiff(LtxGitManager::DiffSide::CommitOid, firstOid,
                    LtxGitManager::DiffSide::CommitOid, secondOid,
                    QStringLiteral("main.tex"));
    QVERIFY(diffSpy.wait(3000));
    const LtxGitDiffResult diff = diffSpy.takeFirst().at(0).value<LtxGitDiffResult>();
    QVERIFY(!diff.isBinary);
    QCOMPARE(diff.totalAdditions, 1);

    // In-memory git grep
    git.grepRepository(QStringLiteral("Second version"));
    QVERIFY(grepSpy.wait(3000));
    const QList<LtxGitGrepHit> hits = grepSpy.takeFirst().at(0).value<QList<LtxGitGrepHit>>();
    QCOMPARE(hits.size(), 1);
    QCOMPARE(hits.first().relPath, QStringLiteral("main.tex"));

    // Restore file back to firstOid
    QSignalSpy modSpy(&git, &LtxGitManager::workingTreeFilesModified);
    git.restoreFiles({QStringLiteral("main.tex")}, firstOid);
    QVERIFY(modSpy.wait(3000));

    QFile restored(texPath);
    QVERIFY(restored.open(QIODevice::ReadOnly | QIODevice::Text));
    QVERIFY(!QString::fromUtf8(restored.readAll()).contains(QStringLiteral("Second version")));
}

int runGitTests(int argc, char *argv[])
{
    TestGitSuite tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "tst_git.moc"

