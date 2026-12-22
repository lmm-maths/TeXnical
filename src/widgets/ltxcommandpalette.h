#ifndef LTXCOMMANDPALETTE_H
#define LTXCOMMANDPALETTE_H

#include <functional>

#include <QDialog>
#include <QList>
#include <QStringList>

#include <indexer/LtxProjectIndexer>
#include <widgets/LtxGeneralAction>

class QAction;
class QLabel;
class QLineEdit;
class QMenu;
class QTreeWidget;
class QTreeWidgetItem;

LTX_NAMESPACE

class LtxMenuBar;

class LtxCommandPalette : public QDialog
{
    Q_OBJECT

public:
    struct OpenTabInfo
    {
        QString filePath;
        QString projectDir;
        bool modified = false;
    };

    struct ContextSnapshot
    {
        QString activeProjectDir;
        QStringList openProjectDirs;
        QStringList recentProjectDirs;
        QList<OpenTabInfo> openTabs;
        QList<LtxLabelEntry> labels;
        QList<LtxBibEntry> bibEntries;
        int currentEditorLineCount = 0;
    };

    using ContextProvider = std::function<ContextSnapshot()>;

    explicit LtxCommandPalette(LtxMenuBar *menuBar, QWidget *parent = nullptr);

    void setContextProvider(ContextProvider provider);
    void openWithPrefix(const QString &prefix = QString());

signals:
    void actionSelected(QAction *action);
    void openFileSelected(const QString &filePath, int line0 = -1, int col0 = 0);
    void openProjectSelected(const QString &dirPath);
    void gotoLineSelected(int line1Based);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onQueryChanged(const QString &text);
    void onItemActivated(QTreeWidgetItem *item, int column);

private:
    enum class EntryKind
    {
        Action,
        OpenTab,
        ProjectFile,
        OpenProject,
        RecentProject,
        Label,
        BibEntry,
        GotoLine
    };

    struct PaletteItem
    {
        EntryKind kind = EntryKind::Action;
        QString category;
        QString title;
        QString subtitle;
        QString shortcutText;
        QString targetPath;
        int line = -1;
        int col = 0;
        QAction *action = nullptr;
        int basePriority = 0;
    };

    void setupUi();
    void collectActionsRecursive(QMenu *menu, const QString &breadcrumb, const LtxActionList &excluded);
    void rebuildIndex();
    void scanProjectFiles(const QString &projectDir);
    int scoreMatch(const PaletteItem &item, const QString &needle) const;
    void positionAtTopCenter();

private:
    LtxMenuBar *m_menuBar = nullptr;
    ContextProvider m_contextProvider;

    QLineEdit *m_inputEdit = nullptr;
    QLabel *m_hintLabel = nullptr;
    QTreeWidget *m_resultsTree = nullptr;

    ContextSnapshot m_snapshot;
    QList<PaletteItem> m_actionItems;
    QList<PaletteItem> m_projectFileItems;
    QString m_cachedProjectDir;
};

LTX_END_NAMESPACE

#endif // LTXCOMMANDPALETTE_H
