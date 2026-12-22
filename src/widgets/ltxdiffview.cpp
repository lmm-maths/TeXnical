#include <QElapsedTimer>
#include <QEvent>
#include <QFontDatabase>
#include <QGestureEvent>
#include <QHBoxLayout>
#include <QInputDevice>
#include <QLabel>
#include <QNativeGestureEvent>
#include <QPinchGesture>
#include <QPushButton>
#include <QScrollBar>
#include <QScroller>
#include <QScrollerProperties>
#include <QSplitter>
#include <QStackedWidget>
#include <QStringConverter>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <Qsci/qscilexer.h>
#include <Qsci/qsciscintilla.h>

#include <widgets/LtxDiffView>
#include <editor/LtxLexerFactory>
#include <editor/lexers/LtxNoLexer>

LTX_NAMESPACE

namespace
{

constexpr int kMarkAdded = 2;
constexpr int kMarkDeleted = 3;
constexpr int kMarkChanged = 4;
constexpr int kMarkFiller = 5;

constexpr int kInlineAddIndic = 12;
constexpr int kInlineDelIndic = 13;

enum class VisualRowKind
{
    Context,
    Added,
    Deleted,
    Changed,
    Filler
};

struct VisualRow
{
    //! starting at 1 (wrt orig line), -1 is Codeforces convention
    int origLine = -1;
    QString text;
    VisualRowKind kind = VisualRowKind::Context;
    int inlineStartByte = 0;
    int inlineLenBytes = 0;
};

QColor blendColors(const QColor &base, const QColor &tint, qreal alpha)
{
    const qreal inv = 1.0 - alpha;
    return QColor::fromRgbF(
        base.redF() * inv + tint.redF() * alpha,
        base.greenF() * inv + tint.greenF() * alpha,
        base.blueF() * inv + tint.blueF() * alpha
    );
}

QString formatByteSize(qint64 bytes)
{
    if (bytes < 1024) {
        return QStringLiteral("%1 B").arg(bytes);
    }

    if (bytes < 1024 * 1024) {
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    }

    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
}

QStringList splitNormalizedLines(const QByteArray &utf8)
{
    if (utf8.isEmpty()) {
        return {};
    }

    auto decoder = QStringDecoder(QStringDecoder::Utf8);
    QString text = decoder(utf8);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList lines = text.split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }

    return lines;
}

void computeInlineDiffBytes(const QString &oldText, const QString &newText,
    int &outOldStart, int &outOldLen,
    int &outNewStart, int &outNewLen)
{
    int prefix = 0;
    const int minLen = qMin(oldText.size(), newText.size());
    while (prefix < minLen && oldText.at(prefix) == newText.at(prefix)) {
        ++prefix;
    }

    int suffix = 0;
    while (suffix < (minLen - prefix)
           && oldText.at(oldText.size() - 1 - suffix) == newText.at(newText.size() - 1 - suffix)) {
        ++suffix;
    }

    const int oldCharLen = qMax(0, oldText.size() - prefix - suffix);
    const int newCharLen = qMax(0, newText.size() - prefix - suffix);

    outOldStart = oldText.left(prefix).toUtf8().size();
    outOldLen = oldText.mid(prefix, oldCharLen).toUtf8().size();
    outNewStart = newText.left(prefix).toUtf8().size();
    outNewLen = newText.mid(prefix, newCharLen).toUtf8().size();
}

//******* more or less touchscreen support
//*******     because this is very important for being touchscreen friendly

class DiffSciPane : public QsciScintilla
{
public:
    explicit DiffSciPane(QWidget *parent = nullptr)
        : QsciScintilla(parent)
    {
        viewport()->setAttribute(Qt::WA_AcceptTouchEvents, true);
        viewport()->grabGesture(Qt::PinchGesture);
        QScroller::grabGesture(viewport(), QScroller::TouchGesture);
        QScroller *scroller = QScroller::scroller(viewport());
        QScrollerProperties props = scroller->scrollerProperties();
        props.setScrollMetric(QScrollerProperties::HorizontalOvershootPolicy,
            QScrollerProperties::OvershootAlwaysOff);
        props.setScrollMetric(QScrollerProperties::VerticalOvershootPolicy,
            QScrollerProperties::OvershootAlwaysOff);
        scroller->setScrollerProperties(props);

        m_trackpadIdleTimer = new QTimer(this);
        m_trackpadIdleTimer->setSingleShot(true);
        m_trackpadIdleTimer->setInterval(45);
        connect(m_trackpadIdleTimer, &QTimer::timeout, this, [this]() {
            if (qAbs(m_trackpadVelX) > 0.3 || qAbs(m_trackpadVelY) > 0.3) {
                if (!m_inertiaTimer->isActive()) {
                    m_inertiaTimer->start();
                }
            } else {
                stopInertia();
            }
        });

        m_inertiaTimer = new QTimer(this);
        m_inertiaTimer->setInterval(16);
        connect(m_inertiaTimer, &QTimer::timeout, this, [this]() {
            if (QScrollBar *hBar = horizontalScrollBar()) {
                hBar->setValue(hBar->value() - qRound(m_trackpadVelX));
            }

            if (QScrollBar *vBar = verticalScrollBar()) {
                const int lineH = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_TEXTHEIGHT, 0)));
                m_smoothScrollY -= qRound(m_trackpadVelY);
                const int steps = m_smoothScrollY / lineH;
                if (steps != 0) {
                    vBar->setValue(vBar->value() + steps);
                    m_smoothScrollY %= lineH;
                }
            }

            m_trackpadVelX *= 0.91;
            m_trackpadVelY *= 0.91;
            if (qAbs(m_trackpadVelX) < 0.15 && qAbs(m_trackpadVelY) < 0.15) {
                stopInertia();
            }
        });
    }

    DiffSciPane *peerPane = nullptr;

protected:
    bool viewportEvent(QEvent *event) override
    {
        if (event->type() == QEvent::TouchBegin) {
            stopInertia();
        } else if (event->type() == QEvent::NativeGesture) {
            auto *ng = static_cast<QNativeGestureEvent *>(event);
            if (ng->gestureType() == Qt::ZoomNativeGesture) {
                m_pinchAccum += ng->value();
                while (m_pinchAccum >= 0.08) {
                    zoomIn();
                    if (peerPane) peerPane->zoomIn();
                    m_pinchAccum -= 0.08;
                }

                while (m_pinchAccum <= -0.08) {
                    zoomOut();
                    if (peerPane) peerPane->zoomOut();
                    m_pinchAccum += 0.08;
                }

                event->accept();
                return true;
            }
        } else if (event->type() == QEvent::Gesture) {
            auto *ge = static_cast<QGestureEvent *>(event);
            if (QGesture *g = ge->gesture(Qt::PinchGesture)) {
                auto *pinch = static_cast<QPinchGesture *>(g);
                if (pinch->state() == Qt::GestureStarted) {
                    m_pinchAccum = 0.0;
                } else if (pinch->changeFlags() & QPinchGesture::ScaleFactorChanged) {
                    m_pinchAccum += (pinch->scaleFactor() - 1.0);
                    while (m_pinchAccum >= 0.08) {
                        zoomIn();
                        if (peerPane) peerPane->zoomIn();
                        m_pinchAccum -= 0.08;
                    }

                    while (m_pinchAccum <= -0.08) {
                        zoomOut();
                        if (peerPane) peerPane->zoomOut();
                        m_pinchAccum += 0.08;
                    }
                }

                event->accept();
                return true;
            }
        }

        return QsciScintilla::viewportEvent(event);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        if (event->modifiers() & Qt::ControlModifier) {
            stopInertia();
            m_wheelZoomAccum += event->angleDelta().y();
            while (m_wheelZoomAccum >= 60) {
                zoomIn();
                if (peerPane) peerPane->zoomIn();
                m_wheelZoomAccum -= 60;
            }

            while (m_wheelZoomAccum <= -60) {
                zoomOut();
                if (peerPane) peerPane->zoomOut();
                m_wheelZoomAccum += 60;
            }

            event->accept();
            return;
        }

        const bool isTrackpad = (event->deviceType() == QInputDevice::DeviceType::TouchPad)
            || !event->pixelDelta().isNull();
        if (isTrackpad) {
            QPoint delta = event->pixelDelta();
            if (delta.isNull()) {
                delta = event->angleDelta() / 4;
            }

            if (QScrollBar *hBar = horizontalScrollBar()) {
                hBar->setValue(hBar->value() - delta.x());
            }

            if (QScrollBar *vBar = verticalScrollBar()) {
                const int lineH = qMax(1, static_cast<int>(SendScintilla(QsciScintillaBase::SCI_TEXTHEIGHT, 0)));
                m_smoothScrollY -= delta.y();
                const int steps = m_smoothScrollY / lineH;
                if (steps != 0) {
                    vBar->setValue(vBar->value() + steps);
                    m_smoothScrollY %= lineH;
                }
            }

            if (event->phase() == Qt::ScrollMomentum) {
                stopInertia();
            } else if (event->phase() == Qt::ScrollEnd) {
                m_trackpadIdleTimer->start();
            } else {
                m_inertiaTimer->stop();
                const qint64 elapsedMs = m_velTimer.isValid()
                    ? qMax<qint64>(4, m_velTimer.restart()) : 16;
                m_velTimer.start();
                const qreal scale = 16.0 / qreal(elapsedMs);
                m_trackpadVelX = m_trackpadVelX * 0.4 + (delta.x() * scale) * 0.6;
                m_trackpadVelY = m_trackpadVelY * 0.4 + (delta.y() * scale) * 0.6;
                m_trackpadIdleTimer->start();
            }

            event->accept();
            return;
        }

        stopInertia();
        QsciScintilla::wheelEvent(event);
    }

private:
    void stopInertia()
    {
        m_trackpadIdleTimer->stop();
        m_inertiaTimer->stop();
        m_trackpadVelX = 0.0;
        m_trackpadVelY = 0.0;
    }

    QTimer *m_trackpadIdleTimer = nullptr;
    QTimer *m_inertiaTimer = nullptr;
    QElapsedTimer m_velTimer;
    qreal m_trackpadVelX = 0.0;
    qreal m_trackpadVelY = 0.0;
    int m_smoothScrollY = 0;
    int m_wheelZoomAccum = 0;
    qreal m_pinchAccum = 0.0;
};

}

/*!
    \class LtxDiffView
    \inmodule TeXnical
    \brief Displays a synchronized side-by-side diff view using QScintilla.

    LtxDiffView aligns unchanged, added, deleted, changed, and filler rows
    between two revisions with bidirectional vertical and horizontal scroll
    synchronization, syntax highlighting via \l LtxLexerFactory, inline
    byte-range highlights on modified lines, pinch/Ctrl+wheel zoom, and
    trackpad/touch kinetic scrolling. For binary files, a size summary is shown
    instead of side-by-side panes.
*/

/*!
    Constructs an empty LtxDiffView with the given \a parent and applies the
    current application color scheme.
*/
LtxDiffView::LtxDiffView(QWidget *parent)
    : QWidget(parent)
{
    setObjectName("diffView");
    setupUi();
    applyColorScheme(m_scheme);
    clear();
}

void LtxDiffView::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // top is file revision labels + hunk navigation
    auto *toolbar = new QWidget(this);
    auto *barLayout = new QHBoxLayout(toolbar);
    barLayout->setContentsMargins(8, 4, 8, 4);
    barLayout->setSpacing(8);

    m_leftHeader = new QLabel(tr("Before"), toolbar);
    QFont boldFont = m_leftHeader->font();
    boldFont.setBold(true);
    m_leftHeader->setFont(boldFont);

    QLabel *vsLabel = new QLabel(QStringLiteral("→"), toolbar);
    m_rightHeader = new QLabel(tr("After"), toolbar);
    m_rightHeader->setFont(boldFont);

    m_statsLabel = new QLabel(toolbar);
    m_statsLabel->setEnabled(false);

    m_hunkLabel = new QLabel(toolbar);
    m_hunkLabel->setMinimumWidth(72);
    m_hunkLabel->setAlignment(Qt::AlignCenter);

    m_btnPrevHunk = new QPushButton(tr("↑ Prev"), toolbar);
    m_btnPrevHunk->setFlat(true);
    m_btnPrevHunk->setEnabled(false);

    m_btnNextHunk = new QPushButton(tr("↓ Next"), toolbar);
    m_btnNextHunk->setFlat(true);
    m_btnNextHunk->setEnabled(false);

    barLayout->addWidget(m_leftHeader);
    barLayout->addWidget(vsLabel);
    barLayout->addWidget(m_rightHeader);
    barLayout->addWidget(m_statsLabel);
    barLayout->addStretch();
    barLayout->addWidget(m_hunkLabel);
    barLayout->addWidget(m_btnPrevHunk);
    barLayout->addWidget(m_btnNextHunk);

    m_stack = new QStackedWidget(this);

    m_splitter = new QSplitter(Qt::Horizontal, m_stack);
    m_splitter->setChildrenCollapsible(false);

    auto *leftSci = new DiffSciPane(m_splitter);
    auto *rightSci = new DiffSciPane(m_splitter);
    leftSci->peerPane = rightSci;
    rightSci->peerPane = leftSci;
    m_leftPane = leftSci;
    m_rightPane = rightSci;

    configurePane(m_leftPane);
    configurePane(m_rightPane);

    m_splitter->addWidget(m_leftPane);
    m_splitter->addWidget(m_rightPane);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 1);

    m_binaryLabel = new QLabel(m_stack);
    m_binaryLabel->setAlignment(Qt::AlignCenter);
    m_binaryLabel->setWordWrap(true);

    m_stack->addWidget(m_splitter);
    m_stack->addWidget(m_binaryLabel);

    root->addWidget(toolbar);
    root->addWidget(m_stack, 1);

    // then is bidirectional scroll synchronization
    auto syncV = [this](QScrollBar *src, QScrollBar *dst) {
        connect(src, &QScrollBar::valueChanged, this, [this, dst](int v) {
            if (m_syncingScroll) {
                return;
            }

            m_syncingScroll = true;
            dst->setValue(v);
            m_syncingScroll = false;
        });
    };

    auto syncH = [this](QScrollBar *src, QScrollBar *dst) {
        connect(src, &QScrollBar::valueChanged, this, [this, dst](int v) {
            if (m_syncingScroll) {
                return;
            }

            m_syncingScroll = true;
            dst->setValue(v);
            m_syncingScroll = false;
        });
    };

    syncV(m_leftPane->verticalScrollBar(), m_rightPane->verticalScrollBar());
    syncV(m_rightPane->verticalScrollBar(), m_leftPane->verticalScrollBar());
    syncH(m_leftPane->horizontalScrollBar(), m_rightPane->horizontalScrollBar());
    syncH(m_rightPane->horizontalScrollBar(), m_leftPane->horizontalScrollBar());

    connect(m_btnPrevHunk, &QPushButton::clicked, this, &LtxDiffView::previousHunk);
    connect(m_btnNextHunk, &QPushButton::clicked, this, &LtxDiffView::nextHunk);
}

void LtxDiffView::configurePane(QsciScintilla *pane)
{
    pane->setUtf8(true);
    pane->setReadOnly(true);
    pane->setCaretLineVisible(false);
    pane->setWrapMode(QsciScintilla::WrapNone);
    pane->setFolding(QsciScintilla::NoFoldStyle);
    pane->setTabWidth(4);

    // margin 0 displays exact original file line numbers (blank on filler lines)
    pane->SendScintilla(QsciScintillaBase::SCI_SETMARGINTYPEN, 0, QsciScintillaBase::SC_MARGIN_RTEXT);
    pane->setMarginWidth(0, QStringLiteral("00000"));
    pane->setMarginWidth(1, 0);

    pane->SendScintilla(QsciScintillaBase::SCI_MARKERDEFINE, kMarkAdded, QsciScintillaBase::SC_MARK_BACKGROUND);
    pane->SendScintilla(QsciScintillaBase::SCI_MARKERDEFINE, kMarkDeleted, QsciScintillaBase::SC_MARK_BACKGROUND);
    pane->SendScintilla(QsciScintillaBase::SCI_MARKERDEFINE, kMarkChanged, QsciScintillaBase::SC_MARK_BACKGROUND);
    pane->SendScintilla(QsciScintillaBase::SCI_MARKERDEFINE, kMarkFiller, QsciScintillaBase::SC_MARK_BACKGROUND);

    pane->SendScintilla(QsciScintillaBase::SCI_INDICSETSTYLE, kInlineAddIndic, QsciScintillaBase::INDIC_ROUNDBOX);
    pane->SendScintilla(QsciScintillaBase::SCI_INDICSETUNDER, kInlineAddIndic, true);
    pane->SendScintilla(QsciScintillaBase::SCI_INDICSETSTYLE, kInlineDelIndic, QsciScintillaBase::INDIC_ROUNDBOX);
    pane->SendScintilla(QsciScintillaBase::SCI_INDICSETUNDER, kInlineDelIndic, true);
}

/*!
    Applies \a scheme to both panes, their active lexers, and the diff line
    and inline-change marker colors.
*/
void LtxDiffView::applyColorScheme(const LtxColorScheme &scheme)
{
    m_scheme = scheme;
    applyThemeToPane(m_leftPane, m_leftLexer, scheme);
    applyThemeToPane(m_rightPane, m_rightLexer, scheme);
}

void LtxDiffView::applyThemeToPane(QsciScintilla *pane, QsciLexer *lexer, const LtxColorScheme &scheme)
{
    if (!pane) {
        return;
    }

    if (lexer) {
        LtxLexerFactory::applyColorScheme(lexer, scheme);
    } else {
        pane->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    }

    pane->setColor(scheme.styleDefault);
    pane->setPaper(scheme.paper);
    pane->setMarginsForegroundColor(scheme.marginFg);
    pane->setMarginsBackgroundColor(scheme.marginBg);
    pane->setSelectionForegroundColor(scheme.selectionFg);
    pane->setSelectionBackgroundColor(scheme.selectionBg);

    const bool isDark = scheme.paper.lightness() < 128;
    const QColor addBg = blendColors(scheme.paper, QColor(0x2E, 0xA0, 0x43), isDark ? 0.24 : 0.16);
    const QColor delBg = blendColors(scheme.paper, QColor(0xE5, 0x39, 0x35), isDark ? 0.26 : 0.16);
    const QColor chgBg = blendColors(scheme.paper, QColor(0xFB, 0x8C, 0x00), isDark ? 0.22 : 0.14);
    const QColor fillBg = blendColors(scheme.paper, scheme.marginFg, isDark ? 0.12 : 0.10);

    pane->SendScintilla(QsciScintillaBase::SCI_MARKERSETBACK, kMarkAdded, addBg);
    pane->SendScintilla(QsciScintillaBase::SCI_MARKERSETBACK, kMarkDeleted, delBg);
    pane->SendScintilla(QsciScintillaBase::SCI_MARKERSETBACK, kMarkChanged, chgBg);
    pane->SendScintilla(QsciScintillaBase::SCI_MARKERSETBACK, kMarkFiller, fillBg);

    pane->SendScintilla(QsciScintillaBase::SCI_INDICSETFORE, kInlineAddIndic, QColor(0x2E, 0xA0, 0x43));
    pane->SendScintilla(QsciScintillaBase::SCI_INDICSETALPHA, kInlineAddIndic, isDark ? 95 : 70);
    pane->SendScintilla(QsciScintillaBase::SCI_INDICSETFORE, kInlineDelIndic, QColor(0xE5, 0x39, 0x35));
    pane->SendScintilla(QsciScintillaBase::SCI_INDICSETALPHA, kInlineDelIndic, isDark ? 95 : 70);
}

void LtxDiffView::applyLexers(const QString &relPath, const QString &sample)
{
    QsciLexer *oldL = m_leftLexer;
    QsciLexer *oldR = m_rightLexer;

    m_leftLexer = relPath.isEmpty()
        ? static_cast<QsciLexer *>(new LtxNoLexer(m_leftPane))
        : LtxLexerFactory::createForFile(relPath, sample, m_leftPane);
    m_rightLexer = relPath.isEmpty()
        ? static_cast<QsciLexer *>(new LtxNoLexer(m_rightPane))
        : LtxLexerFactory::createForFile(relPath, sample, m_rightPane);

    m_leftPane->setLexer(m_leftLexer);
    m_rightPane->setLexer(m_rightLexer);

    if (oldL && oldL != m_leftLexer) oldL->deleteLater();
    if (oldR && oldR != m_rightLexer) oldR->deleteLater();

    applyThemeToPane(m_leftPane, m_leftLexer, m_scheme);
    applyThemeToPane(m_rightPane, m_rightLexer, m_scheme);
}

/*!
    Resets revision headers, statistics, hunk navigation state, and both editor
    panes to an empty state.
*/
void LtxDiffView::clear()
{
    m_leftHeader->setText(tr("Before"));
    m_rightHeader->setText(tr("After"));
    m_statsLabel->clear();
    m_hunkVisualLines.clear();
    m_currentHunkIndex = -1;
    m_btnPrevHunk->setEnabled(false);
    m_btnNextHunk->setEnabled(false);
    updateHunkLabel();

    m_leftPane->setReadOnly(false);
    m_rightPane->setReadOnly(false);
    m_leftPane->clear();
    m_rightPane->clear();
    m_leftPane->setReadOnly(true);
    m_rightPane->setReadOnly(true);
    m_stack->setCurrentIndex(0);
}

/*!
    Populates the side-by-side panes with \a diff, updates revision labels and
    line-change statistics, applies syntax lexers for \c diff.relPath, and
    jumps to the first hunk when changes are present.

    If \c diff.isBinary is \c true, displays a summary label with the left and
    right byte sizes instead.
*/
void LtxDiffView::setDiff(const LtxGitDiffResult &diff)
{
    m_leftHeader->setText(diff.leftLabel.isEmpty() ? tr("Before") : diff.leftLabel);
    m_rightHeader->setText(diff.rightLabel.isEmpty() ? tr("After") : diff.rightLabel);

    m_hunkVisualLines.clear();
    m_currentHunkIndex = -1;

    if (diff.isBinary) {
        m_statsLabel->setText(tr("Binary file"));
        m_binaryLabel->setText(
            tr("<b>%1</b> is a binary file.<br><br>"
               "Before (%2): %3 &nbsp;&bull;&nbsp; After (%4): %5")
                .arg(diff.relPath.toHtmlEscaped(),
                    m_leftHeader->text().toHtmlEscaped(),
                    formatByteSize(diff.leftBytes.size()),
                    m_rightHeader->text().toHtmlEscaped(),
                    formatByteSize(diff.rightBytes.size())));
        m_stack->setCurrentIndex(1);
        m_btnPrevHunk->setEnabled(false);
        m_btnNextHunk->setEnabled(false);
        updateHunkLabel();
        return;
    }

    m_stack->setCurrentIndex(0);
    m_statsLabel->setText(QStringLiteral("+%1  -%2")
        .arg(diff.totalAdditions)
        .arg(diff.totalDeletions));

    const QString sample = QString::fromUtf8(
        (diff.rightBytes.isEmpty() ? diff.leftBytes : diff.rightBytes).left(2048));
    applyLexers(diff.relPath, sample);
    populateAlignedDiff(diff);

    m_btnPrevHunk->setEnabled(!m_hunkVisualLines.isEmpty());
    m_btnNextHunk->setEnabled(!m_hunkVisualLines.isEmpty());
    if (!m_hunkVisualLines.isEmpty()) {
        jumpToHunkIndex(0);
    } else {
        updateHunkLabel();
    }
}

void LtxDiffView::populateAlignedDiff(const LtxGitDiffResult &diff)
{
    const QStringList origLeft = splitNormalizedLines(diff.leftBytes);
    const QStringList origRight = splitNormalizedLines(diff.rightBytes);

    QVector<VisualRow> leftRows;
    QVector<VisualRow> rightRows;
    leftRows.reserve(qMax(origLeft.size(), origRight.size()) + 32);
    rightRows.reserve(leftRows.capacity());

    // Codeforces convention (1+ & -1)
    int curOld = 1;
    // Codeforces convention (1+ & -1)
    int curNew = 1;

    auto emitUnchangedUntil = [&](int targetOld, int targetNew) {
        while (curOld < targetOld && curNew < targetNew
                && curOld <= origLeft.size() && curNew <= origRight.size()) {
            leftRows.append({curOld, origLeft.at(curOld - 1), VisualRowKind::Context, 0, 0});
            rightRows.append({curNew, origRight.at(curNew - 1), VisualRowKind::Context, 0, 0});
            ++curOld;
            ++curNew;
        }
    };

    for (const LtxGitDiffHunk &hunk : diff.hunks) {
        const int syncOld = (hunk.oldStart > 0) ? hunk.oldStart : (curOld);
        const int syncNew = (hunk.newStart > 0) ? hunk.newStart : (curNew);
        emitUnchangedUntil(syncOld, syncNew);

        const int hunkStartVisualRow = leftRows.size();
        bool recordedHunkStart = false;

        int i = 0;
        while (i < hunk.lines.size()) {
            const LtxGitDiffLine &dl = hunk.lines.at(i);
            if (dl.origin == ' ') {
                const QString lineText = (dl.oldLine >= 1 && dl.oldLine <= origLeft.size())
                ? origLeft.at(dl.oldLine - 1)
                : QString(dl.text).remove(QLatin1Char('\r')).remove(QLatin1Char('\n'));
                leftRows.append({dl.oldLine, lineText, VisualRowKind::Context, 0, 0});
                rightRows.append({dl.newLine, lineText, VisualRowKind::Context, 0, 0});
                curOld = qMax(curOld, dl.oldLine + 1);
                curNew = qMax(curNew, dl.newLine + 1);
                ++i;
                continue;
            }

            if (!recordedHunkStart) {
                m_hunkVisualLines.append(hunkStartVisualRow == leftRows.size()
                    ? hunkStartVisualRow
                    : leftRows.size());
                recordedHunkStart = true;
            }

            QList<LtxGitDiffLine> dels;
            QList<LtxGitDiffLine> adds;
            while (i < hunk.lines.size() && hunk.lines.at(i).origin == '-') {
                dels.append(hunk.lines.at(i++));
            }

            while (i < hunk.lines.size() && hunk.lines.at(i).origin == '+') {
                adds.append(hunk.lines.at(i++));
            }

            const int paired = qMin(dels.size(), adds.size());
            const int total = qMax(dels.size(), adds.size());

            for (int k = 0; k < total; ++k) {
                if (k < paired) {
                    const LtxGitDiffLine &d = dels.at(k);
                    const LtxGitDiffLine &a = adds.at(k);
                    QString dText = (d.oldLine >= 1 && d.oldLine <= origLeft.size())
                        ? origLeft.at(d.oldLine - 1)
                        : QString(d.text).remove(QLatin1Char('\r')).remove(QLatin1Char('\n'));
                    QString aText = (a.newLine >= 1 && a.newLine <= origRight.size())
                        ? origRight.at(a.newLine - 1)
                        : QString(a.text).remove(QLatin1Char('\r')).remove(QLatin1Char('\n'));

                    int oStart = 0, oLen = 0, nStart = 0, nLen = 0;
                    computeInlineDiffBytes(dText, aText, oStart, oLen, nStart, nLen);

                    leftRows.append({d.oldLine, dText, VisualRowKind::Changed, oStart, oLen});
                    rightRows.append({a.newLine, aText, VisualRowKind::Changed, nStart, nLen});
                    curOld = qMax(curOld, d.oldLine + 1);
                    curNew = qMax(curNew, a.newLine + 1);
                } else if (k < dels.size()) {
                    const LtxGitDiffLine &d = dels.at(k);
                    QString dText = (d.oldLine >= 1 && d.oldLine <= origLeft.size())
                        ? origLeft.at(d.oldLine - 1)
                        : QString(d.text).remove(QLatin1Char('\r')).remove(QLatin1Char('\n'));
                    leftRows.append({d.oldLine, dText, VisualRowKind::Deleted, 0, 0});
                    rightRows.append({-1, QString(), VisualRowKind::Filler, 0, 0});
                    curOld = qMax(curOld, d.oldLine + 1);
                } else {
                    const LtxGitDiffLine &a = adds.at(k);
                    QString aText = (a.newLine >= 1 && a.newLine <= origRight.size())
                        ? origRight.at(a.newLine - 1)
                        : QString(a.text).remove(QLatin1Char('\r')).remove(QLatin1Char('\n'));
                    leftRows.append({-1, QString(), VisualRowKind::Filler, 0, 0});
                    rightRows.append({a.newLine, aText, VisualRowKind::Added, 0, 0});
                    curNew = qMax(curNew, a.newLine + 1);
                }
            }
        }
    }

    while (curOld <= origLeft.size() && curNew <= origRight.size()) {
        leftRows.append({curOld, origLeft.at(curOld - 1), VisualRowKind::Context, 0, 0});
        rightRows.append({curNew, origRight.at(curNew - 1), VisualRowKind::Context, 0, 0});
        ++curOld;
        ++curNew;
    }

    auto populateOne = [](QsciScintilla *pane, const QVector<VisualRow> &rows, bool isRight) {
        QStringList docLines;
        docLines.reserve(rows.size());
        for (const VisualRow &r : rows) {
            docLines.append(r.text);
        }

        pane->setReadOnly(false);
        pane->setText(docLines.join(QLatin1Char('\n')));
        pane->setReadOnly(true);

        pane->SendScintilla(QsciScintillaBase::SCI_MARKERDELETEALL, -1);
        pane->SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kInlineAddIndic);
        pane->SendScintilla(QsciScintillaBase::SCI_INDICATORCLEARRANGE, 0, pane->length());
        pane->SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, kInlineDelIndic);
        pane->SendScintilla(QsciScintillaBase::SCI_INDICATORCLEARRANGE, 0, pane->length());

        const int inlineIndic = isRight ? kInlineAddIndic : kInlineDelIndic;
        int maxDigits = 4;

        for (int row = 0; row < rows.size(); ++row) {
            const VisualRow &r = rows.at(row);

            if (r.origLine > 0) {
                const QByteArray numBytes = QByteArray::number(r.origLine);
                maxDigits = qMax(maxDigits, static_cast<int>(numBytes.size()) + 1);
                pane->SendScintilla(QsciScintillaBase::SCI_MARGINSETTEXT, row, numBytes.constData());
            } else {
                pane->SendScintilla(QsciScintillaBase::SCI_MARGINSETTEXT, row, "");
            }

            pane->SendScintilla(QsciScintillaBase::SCI_MARGINSETSTYLE, row, QsciScintillaBase::STYLE_LINENUMBER);

            switch (r.kind) {
            case VisualRowKind::Added:
                pane->SendScintilla(QsciScintillaBase::SCI_MARKERADD, row, kMarkAdded);
                break;
            case VisualRowKind::Deleted:
                pane->SendScintilla(QsciScintillaBase::SCI_MARKERADD, row, kMarkDeleted);
                break;
            case VisualRowKind::Changed:
                pane->SendScintilla(QsciScintillaBase::SCI_MARKERADD, row, kMarkChanged);

                if (r.inlineLenBytes > 0) {
                    const int lineStart = static_cast<int>(
                        pane->SendScintilla(QsciScintillaBase::SCI_POSITIONFROMLINE, row));
                    pane->SendScintilla(QsciScintillaBase::SCI_SETINDICATORCURRENT, inlineIndic);
                    pane->SendScintilla(QsciScintillaBase::SCI_INDICATORFILLRANGE,
                        lineStart + r.inlineStartByte, r.inlineLenBytes);
                }

                break;
            case VisualRowKind::Filler:
                pane->SendScintilla(QsciScintillaBase::SCI_MARKERADD, row, kMarkFiller);
                break;
            case VisualRowKind::Context:
                break;
            }
        }

        pane->setMarginWidth(0, QString(maxDigits, QLatin1Char('0')));
    };

    populateOne(m_leftPane, leftRows, false);
    populateOne(m_rightPane, rightRows, true);
}

void LtxDiffView::jumpToHunkIndex(int index)
{
    if (m_hunkVisualLines.isEmpty()) {
        m_currentHunkIndex = -1;
        updateHunkLabel();
        return;
    }

    m_currentHunkIndex = qBound(0, index, m_hunkVisualLines.size() - 1);
    const int targetLine = qMax(0, m_hunkVisualLines.at(m_currentHunkIndex) - 2);
    m_leftPane->SendScintilla(QsciScintillaBase::SCI_SETFIRSTVISIBLELINE, targetLine);
    m_rightPane->SendScintilla(QsciScintillaBase::SCI_SETFIRSTVISIBLELINE, targetLine);
    updateHunkLabel();
}

/*!
    Scrolls both panes to the next change hunk, wrapping around to the first
    hunk after the last.
*/
void LtxDiffView::nextHunk()
{
    if (m_hunkVisualLines.isEmpty()) {
        return;
    }

    const int next = (m_currentHunkIndex + 1) % m_hunkVisualLines.size();
    jumpToHunkIndex(next);
}

/*!
    Scrolls both panes to the previous change hunk, wrapping around to the last
    hunk before the first.
*/
void LtxDiffView::previousHunk()
{
    if (m_hunkVisualLines.isEmpty()) {
        return;
    }

    const int prev = (m_currentHunkIndex <= 0)
        ? (m_hunkVisualLines.size() - 1)
        : (m_currentHunkIndex - 1);
    jumpToHunkIndex(prev);
}

void LtxDiffView::updateHunkLabel()
{
    if (m_hunkVisualLines.isEmpty()) {
        m_hunkLabel->setText(tr("0 changes"));
    } else {
        m_hunkLabel->setText(tr("%1 / %2")
            .arg(m_currentHunkIndex + 1)
            .arg(m_hunkVisualLines.size()));
    }
}

LTX_END_NAMESPACE
