#include <QApplication>
#include <QSettings>
#include <QtTest/QtTest>

int runCoreTests(int argc, char *argv[]);
int runGitTests(int argc, char *argv[]);
int runCompileSyncTexTests(int argc, char *argv[]);

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("LaTeXnical_TestSuite"));
    app.setApplicationName(QStringLiteral("TeXnicalTests"));

    // Isolate test QSettings from the developer/user profile
    QSettings().clear();

    int status = 0;
    status |= runCoreTests(argc, argv);
    status |= runGitTests(argc, argv);
    status |= runCompileSyncTexTests(argc, argv);

    QSettings().clear();
    return status;
}

