#ifndef LTXDIFFVIEW_H
#define LTXDIFFVIEW_H

#include <QVector>
#include <QWidget>

#include <editor/LtxColorScheme>
#include <git/LtxGitManager>

class QLabel;
class QPushButton;
class QSplitter;
class QStackedWidget;
class QsciLexer;
class QsciScintilla;

LTX_NAMESPACE

class LtxDiffView : public QWidget
{
    Q_OBJECT

public:
    explicit LtxDiffView(QWidget *parent = nullptr);

    void setDiff(const LtxGitDiffResult &diff);
    void clear();
    void applyColorScheme(const LtxColorScheme &scheme);

public slots:
    void nextHunk();
    void previousHunk();

private:
    void setupUi();
    void configurePane(QsciScintilla *pane);
    void applyThemeToPane(QsciScintilla *pane, QsciLexer *lexer, const LtxColorScheme &scheme);
    void applyLexers(const QString &relPath, const QString &sample);
    void populateAlignedDiff(const LtxGitDiffResult &diff);
    void jumpToHunkIndex(int index);
    void updateHunkLabel();

private:
    QLabel *m_leftHeader = nullptr;
    QLabel *m_rightHeader = nullptr;
    QLabel *m_statsLabel = nullptr;
    QLabel *m_hunkLabel = nullptr;
    QPushButton *m_btnPrevHunk = nullptr;
    QPushButton *m_btnNextHunk = nullptr;

    QStackedWidget *m_stack = nullptr;
    QSplitter *m_splitter = nullptr;
    QsciScintilla *m_leftPane = nullptr;
    QsciScintilla *m_rightPane = nullptr;
    QsciLexer *m_leftLexer = nullptr;
    QsciLexer *m_rightLexer = nullptr;
    QLabel *m_binaryLabel = nullptr;

    LtxColorScheme m_scheme = LtxColorScheme::forMode(LtxColorScheme::modeFromSettings());
    QVector<int> m_hunkVisualLines;
    int m_currentHunkIndex = -1;
    bool m_syncingScroll = false;
};

LTX_END_NAMESPACE

#endif // LTXDIFFVIEW_H
