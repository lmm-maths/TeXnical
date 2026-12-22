#ifndef LTXTABWIDGET_H
#define LTXTABWIDGET_H

#include <QTabWidget>

#include <editor/LtxEditor>

class QDragEnterEvent;
class QDropEvent;

LTX_NAMESPACE

class LtxTabBar;

class LtxTabWidget : public QTabWidget
{
    Q_OBJECT

public:
    enum AcquireMode
    {
        AllTabs,
        ToTheLeft,
        ToTheRight,
        ExceptCurrent
    };

    explicit LtxTabWidget(QWidget *parent = nullptr);

    LtxEditor *openEditor(const QString &filePath, const QString &title = QString());
    LtxEditor *currentEditor() const;
    LtxEditor *editorAt(int index) const;
    void closeTabByPath(const QString &filePath);
    int findTabByPath(const QString &filePath) const;
    void closeTabAt(int index);
    void closeOtherTabs(int keepIndex);
    void closeAllTabs();
    bool confirmAndSaveIfDirty(LtxEditor *ed);

    QList<QWidget *> acquire(AcquireMode mode = AllTabs) const;

signals:
    void tabCountChanged(int count);
    void filesDropped(const QStringList &filePaths);
    void currentEditorChanged(LtxEditor *editor);
    void cursorPositionChanged(int, int);
    void editorModificationChanged(bool modified);
    void editorOpened(const QString &filePath);
    void editorClosed(const QString &filePath);
    void editorTextChanged();
    void saveEditorRequested(LtxEditor *editor);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void onCopyFilePathRequested(int index);

private:
    LtxTabBar *m_bar;
};

LTX_END_NAMESPACE

#endif // LTXTABWIDGET_H
