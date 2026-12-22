#ifndef LTXSIDEBAR_H
#define LTXSIDEBAR_H

#include <QDir>
#include <QSplitter>

#include <LtxGlobals>

class QComboBox;
class QPushButton;
class QStackedWidget;

LTX_NAMESPACE

class LtxFileTree;
class LtxOutlineTree;

class LtxSidebar : public QSplitter
{
    Q_OBJECT

public:
    explicit LtxSidebar(QWidget *parent = nullptr);

    void openProject(const QString &dirPath, const QString &mainTexFile = QString());
    void closeCurrentProject();
    void closeAllProjects();

    LtxFileTree *currentFileTree() const;
    LtxFileTree *fileTreeForPath(const QString &path) const;
    LtxOutlineTree *outlineTree() const;
    QString currentProjectDirectory() const;

signals:
    void newFileRequested();
    void openFolderRequested();
    void closeProjectRequested(const QString &dirPath);
    void activeProjectChanged(const QString &dirPath);

    void fileOpenRequested(const QString &filePath);
    void setMainTexRequested(const QString &filePath);
    void directoryDropped(const QString &dirPath);
    void fileRemoved(const QString &filePath);
    void jumpToLineRequested(int line);
    void fileRenamed(const QString &oldPath, const QString &newPath);

private slots:
    void onProjectComboChanged(int index);
    void onCloseProjectClicked();

private:
    void setupUi();
    void connectSignals();
    int findProjectIndex(const QString &dirPath) const;

private:
    QComboBox *m_projectCombo;
    QPushButton *m_btnNewFile;
    QPushButton *m_btnOpenFolder;
    QPushButton *m_btnCloseProject;
    QStackedWidget *m_treeStack;
    LtxOutlineTree *m_outlineTree;
};

LTX_END_NAMESPACE

#endif // LTXSIDEBAR_H
