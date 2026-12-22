#ifndef LTXFINDBAR_H
#define LTXFINDBAR_H

#include <QFrame>
#include <QPair>
#include <QPointer>
#include <QVector>

#include <LtxGlobals>

class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

LTX_NAMESPACE

class LtxEditor;

class LtxFindBar : public QFrame
{
    Q_OBJECT

public:
    explicit LtxFindBar(QWidget *parent = nullptr);

    void setEditor(LtxEditor *editor);
    void openFind(bool showReplace = false);
    void closeBar();

public slots:
    void findNext();
    void findPrevious();
    void replaceCurrent();
    void replaceAll();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void refreshMatches();
    void onEditorTextChanged();
    void updateReplaceVisibility(bool visible);

private:
    void setupUi();
    int buildSearchFlags() const;
    void clearMatchHighlights(LtxEditor *ed) const;
    void selectMatchRange(int startPos, int endPos);
    void updateCountLabel(int activeIndex = -1);

private:
    QPointer<LtxEditor> m_editor;
    QVector<QPair<int, int>> m_matches;

    QToolButton *m_btnToggleReplace = nullptr;
    QLineEdit *m_findEdit = nullptr;
    QToolButton *m_btnCase = nullptr;
    QToolButton *m_btnWord = nullptr;
    QToolButton *m_btnRegex = nullptr;
    QLabel *m_countLabel = nullptr;
    QToolButton *m_btnPrev = nullptr;
    QToolButton *m_btnNext = nullptr;
    QToolButton *m_btnClose = nullptr;

    QWidget *m_replaceRow = nullptr;
    QLineEdit *m_replaceEdit = nullptr;
    QPushButton *m_btnReplace = nullptr;
    QPushButton *m_btnReplaceAll = nullptr;
};

LTX_END_NAMESPACE

#endif // LTXFINDBAR_H
