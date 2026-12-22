#ifndef LTXSTACKEDWIDGET_H
#define LTXSTACKEDWIDGET_H

#include <QHash>
#include <QStackedWidget>
#include <QString>
#include <QStringList>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxEditor;
class LtxTabWidget;
class LtxWelcomeWidget;

class LtxStackedWidget : public QStackedWidget
{
    Q_OBJECT

public:
    explicit LtxStackedWidget(QWidget *parent = nullptr);

    LtxWelcomeWidget *welcomeWidget() const;

    bool hasAnyProject() const;
    bool hasAnyOpenFiles() const;
    void updatePage();

    LtxTabWidget *ensureProjectTabs(const QString &projectDir);
    void setCurrentProject(const QString &projectDir);
    bool removeProject(const QString &projectDir);
    LtxTabWidget *currentTabWidget() const;
    QStringList projectDirectories() const;
    LtxTabWidget *tabWidgetForProject(const QString &projectDir) const;

signals:
    void allTabsClosed();
    void tabCountChanged(int count);
    void currentEditorChanged(LtxEditor *editor);
    void filesDropped(const QStringList &files);
    void cursorPositionChanged(int, int);
    void editorModificationChanged(bool modified);
    void editorOpened(const QString &);
    void editorClosed(const QString &);
    void editorTextChanged();
    void saveEditorRequested(LtxEditor *editor);

private:
    static QString normalizeKey(const QString &projectDir);

    LtxWelcomeWidget *m_welcomeWidget;
    QHash<QString, LtxTabWidget *> m_projectTabs;
};

LTX_END_NAMESPACE

#endif // LTXSTACKEDWIDGET_H
