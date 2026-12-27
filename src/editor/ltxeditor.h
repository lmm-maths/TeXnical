#ifndef LTXEDITOR_H
#define LTXEDITOR_H

#include <QElapsedTimer>
#include <QPoint>

#include <Qsci/qsciscintilla.h>

#include <editor/LtxColorScheme>
#include <widgets/LtxLogDrawer>

class QContextMenuEvent;
class QFocusEvent;
class QHideEvent;
class QKeyEvent;
class QLabel;
class QTimer;

LTX_NAMESPACE

class LtxProjectIndexer;

class LtxEditor : public QsciScintilla
{
    Q_OBJECT

public:
    struct Misspelling
    {
        //! UTF-8 byte offset in Sci
        int startPos = 0;
        int endPos = 0;
        QString word;
    };

public:
    explicit LtxEditor(QWidget *parent = nullptr);

    bool openFile(const QString &filePath, bool preservePosition = false);
    void applyDefaultSettings();

    void foldHere();
    void foldAllLines();
    void expandAllLines();
    void toggleComment();

    const QString &filePath() const;
    void setFilePath(const QString &filePath);
    void applyColorScheme(const LtxColorScheme &scheme);

    bool isTexFile() const;

    void setInlineSpellcheckEnabled(bool enabled);
    bool isInlineSpellcheckEnabled() const;
    QVector<Misspelling> scanSpellcheckRange(int startPos, int endPos);
    void scheduleViewportSpellcheck();
    void setProjectIndexer(LtxProjectIndexer *indexer);

    int wordCount() const;
    static int countTexProseWords(const QByteArray &utf8);

    void setDiagnostics(const QList<LtxLogEntry> &entries);
    void clearDiagnostics();

    QString contextHelpToken(bool preferHover = true) const;
    void insertCommandWrapper(const QString &cmd, bool triggerCompletion = false);
    void insertEnvironmentSnippet(const QString &envName);

public slots:
    void showQuickHelpAtCaret();

signals:
    void navigateToLocation(const QString &filePath, int line, int column);
    void wordCountChanged(int count);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private slots:
    void runViewportSpellcheck();
    void scheduleWordCount();
    void recomputeWordCount();
    void onDwellStart(int pos, int x, int y);
    void onDwellEnd(int pos, int x, int y);
    void hideHoverPopup();
    void onTouchLongPress();
    void onTrackpadIdle();
    void onInertiaTick();

private:
    char byteAt(int pos) const;
    int currentPos() const;
    bool toSelectionWrap(QKeyEvent *event);
    bool toSmartBackspace(QKeyEvent *event);
    bool toSmartDelete(QKeyEvent *event);
    bool toAutoBeginEndOnEnter(QKeyEvent *event);
    bool toAutoIndentOnEnter(QKeyEvent *event);
    bool toAutoPair(QKeyEvent *event);
    QString extractTokenAt(int pos, int &outStyle,
        int *outStartPos = nullptr, int *outEndPos = nullptr) const;
    QString buildHoverHtml(const QString &token, int style) const;
    void showHoverPopup(const QString &html, int x, int y);

private:
    enum class LinkTargetType
    {
        None,
        LabelRef,
        BibCite,
        FileLink
    };

    enum class DragHandle
    {
        None,
        Start,
        End
    };

    bool resolveNavigableKeyAtPos(int pos, LinkTargetType &outType, QString &outKey,
        int *outStartPos = nullptr, int *outEndPos = nullptr,
        QString *outCmd = nullptr) const;
    QString resolveFileLinkPath(const QString &cmd, const QString &key) const;
    void triggerCompletionIfInRefOrCite();
    void setLinkHighlight(int startPos, int endPos);
    void clearLinkHighlight();

    LtxProjectIndexer *m_projectIndexer = nullptr;
    int m_activeLinkStart = -1;
    int m_activeLinkEnd = -1;

private:
    bool m_inlineSpellcheck = true;
    QTimer *m_spellTimer = nullptr;
    int m_wordCount = -1;
    QTimer *m_wordCountTimer = nullptr;

    QString m_filePath;
    QsciLexer *m_lexer = nullptr;
    QLabel *m_hoverPopup = nullptr;
    QPoint m_hoverAnchorPos;
    int m_hoverTokenStart = -1;
    int m_hoverTokenEnd = -1;
    LtxColorScheme m_scheme = LtxColorScheme::forMode(LtxColorScheme::modeFromSettings());
    int m_errorMarker = -1;
    int m_warningMarker = -1;

    int m_smoothScrollY = 0;
    int m_wheelZoomAccum = 0;
    qreal m_pinchZoomAccum = 0.0;
    QPoint m_touchPressPos;

    QTimer *m_longPressTimer = nullptr;
    QPoint m_touchPressGlobalPos;
    bool m_touchMoved = false;
    bool m_touchLongPressed = false;
    QElapsedTimer m_touchTapTimer;
    QPoint m_lastTouchTapPos;
    int m_touchTapCount = 0;

    void stopTrackpadInertia();
    bool selectionHandleCenters(QPointF &outStart, QPointF &outEnd, int &outLineH) const;
    DragHandle hitTestHandle(const QPoint &pos) const;
    void updateHandleDrag(const QPoint &pos);

    QTimer *m_trackpadIdleTimer = nullptr;
    QTimer *m_inertiaTimer = nullptr;
    QElapsedTimer m_trackpadVelTimer;
    qreal m_trackpadVelX = 0.0;
    qreal m_trackpadVelY = 0.0;

    bool m_showTouchHandles = false;
    DragHandle m_draggingHandle = DragHandle::None;
    int m_handleFixedPos = 0;
};

LTX_END_NAMESPACE

#endif // LTXEDITOR_H
