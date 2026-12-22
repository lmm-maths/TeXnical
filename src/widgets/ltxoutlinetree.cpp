#include <QAbstractItemView>
#include <QHeaderView>
#include <QSet>
#include <QSignalBlocker>
#include <QTimer>
#include <QInputDevice>
#include <QMouseEvent>
#include <QScrollBar>
#include <QScroller>
#include <QScrollerProperties>
#include <QWheelEvent>

#include <editor/lexers/LtxBibLexer>
#include <editor/lexers/LtxConfigLexer>
#include <editor/lexers/LtxLsRLexer>
#include <editor/lexers/LtxXmlLexer>
#include <editor/LtxCwlDatabase>
#include <editor/LtxEditor>
#include <widgets/LtxOutlineTree>

LTX_NAMESPACE

namespace
{

int sectionRank(const QString &cmd)
{
    if (cmd == QLatin1String("\\part") || cmd == QLatin1String("\\part*"))                   return 1;
    if (cmd == QLatin1String("\\chapter") || cmd == QLatin1String("\\chapter*"))             return 2;
    if (cmd == QLatin1String("\\section") || cmd == QLatin1String("\\section*"))             return 3;
    if (cmd == QLatin1String("\\subsection") || cmd == QLatin1String("\\subsection*"))       return 4;
    if (cmd == QLatin1String("\\subsubsection") || cmd == QLatin1String("\\subsubsection*")) return 5;
    if (cmd == QLatin1String("\\paragraph") || cmd == QLatin1String("\\paragraph*"))         return 6;
    if (cmd == QLatin1String("\\subparagraph") || cmd == QLatin1String("\\subparagraph*"))   return 7;
    return 0;
}

bool isAsciiLetter(QChar c)
{
    const ushort u = c.unicode();
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
}

QString normalizeTitle(QString raw)
{
    QString out;
    out.reserve(raw.size());
    bool prevSpace = true;
    for (int i = 0; i < raw.size(); ++i) {
        const QChar c = raw.at(i);
        if (c.isSpace()) {
            if (!prevSpace) {
                out.append(QLatin1Char(' '));
                prevSpace = true;
            }
        } else {
            out.append(c);
            prevSpace = false;
        }
    }

    if (out.endsWith(QLatin1Char(' '))) {
        out.chop(1);
    }

    return out;
}

void skipWsAndComments(const QString &text, int &pos, int &line)
{
    const int len = text.size();
    while (pos < len) {
        const QChar c = text.at(pos);
        if (c == QLatin1Char('\n')) {
            ++line;
            ++pos;
        } else if (c.isSpace()) {
            ++pos;
        } else if (c == QLatin1Char('%')) {
            while (pos < len && text.at(pos) != QLatin1Char('\n')) {
                ++pos;
            }
        } else {
            break;
        }
    }
}

bool skipOptionalBracketGroup(const QString &text, int &pos, int &line)
{
    const int len = text.size();
    if (pos >= len || text.at(pos) != QLatin1Char('[')) {
        return true;
    }

    ++pos;
    int depth = 1;
    int scanned = 0;
    constexpr int kMaxBracketScan = 2048;

    while (pos < len && depth > 0 && scanned < kMaxBracketScan) {
        const QChar c = text.at(pos);
        if (c == QLatin1Char('\n')) {
            ++line;
            ++pos;
        } else if (c == QLatin1Char('\\') && pos + 1 < len) {
            if (text.at(pos + 1) == QLatin1Char('\n')) {
                ++line;
            }

            pos += 2;
            scanned += 2;
            continue;
        } else if (c == QLatin1Char('%')) {
            while (pos < len && text.at(pos) != QLatin1Char('\n')) {
                ++pos;
            }

            continue;
        } else if (c == QLatin1Char('[')) {
            ++depth;
            ++pos;
        } else if (c == QLatin1Char(']')) {
            --depth;
            ++pos;
        } else {
            ++pos;
        }

        ++scanned;
    }

    return depth == 0;
}

bool readBraceGroup(const QString &text, int &pos, int &line, QString &outContent)
{
    outContent.clear();
    const int len = text.size();
    if (pos >= len || text.at(pos) != QLatin1Char('{')) {
        return false;
    }

    ++pos;
    int depth = 1;
    int scanned = 0;
    constexpr int kMaxBraceScan = 2048;

    while (pos < len && depth > 0 && scanned < kMaxBraceScan) {
        const QChar c = text.at(pos);
        if (c == QLatin1Char('\n')) {
            ++line;
            outContent.append(QLatin1Char(' '));
            ++pos;
        } else if (c == QLatin1Char('\\') && pos + 1 < len) {
            const QChar next = text.at(pos + 1);
            if (next == QLatin1Char('{') || next == QLatin1Char('}') || next == QLatin1Char('%')) {
                outContent.append(next);
                pos += 2;
                scanned += 2;
                continue;
            }

            outContent.append(c);
            ++pos;
        } else if (c == QLatin1Char('%')) {
            while (pos < len && text.at(pos) != QLatin1Char('\n')) {
                ++pos;
            }

            continue;
        } else if (c == QLatin1Char('{')) {
            ++depth;
            outContent.append(c);
            ++pos;
        } else if (c == QLatin1Char('}')) {
            --depth;
            if (depth > 0) {
                outContent.append(c);
            }

            ++pos;
        } else {
            outContent.append(c);
            ++pos;
        }

        ++scanned;
    }

    return depth == 0;
}

QString itemSignature(const QTreeWidgetItem *item)
{
    return QStringLiteral("%1:%2")
        .arg(item->data(0, Qt::UserRole + 1).toInt())
        .arg(item->text(0));
}

void collectCollapsed(QTreeWidgetItem *parent, QSet<QString> &collapsed)
{
    for (int i = 0; i < parent->childCount(); ++i) {
        QTreeWidgetItem *child = parent->child(i);

        if (child->childCount() > 0 && !child->isExpanded()) {
            collapsed.insert(itemSignature(child));
        }

        collectCollapsed(child, collapsed);
    }
}

void restoreCollapsed(QTreeWidgetItem *parent, const QSet<QString> &collapsed)
{
    for (int i = 0; i < parent->childCount(); ++i) {
        QTreeWidgetItem *child = parent->child(i);
        const bool shouldCollapse = collapsed.contains(itemSignature(child));
        child->setExpanded(!shouldCollapse);
        restoreCollapsed(child, collapsed);
    }
}

QString extractXmlDisplayAttr(const QString &attrs)
{
    static const QStringList kPriorityAttrs = {
        QStringLiteral("name"), QStringLiteral("id"), QStringLiteral("key"),
        QStringLiteral("section"), QStringLiteral("number"), QStringLiteral("type"),
        QStringLiteral("locale"), QStringLiteral("variable"), QStringLiteral("macro")
    };

    for (const QString &attr : kPriorityAttrs) {
        int pos = 0;
        while ((pos = attrs.indexOf(attr, pos, Qt::CaseInsensitive)) >= 0) {
            if (pos > 0 && (attrs.at(pos - 1).isLetterOrNumber() || attrs.at(pos - 1) == QLatin1Char('_'))) {
                pos += attr.size();
                continue;
            }

            int p = pos + attr.size();
            while (p < attrs.size() && attrs.at(p).isSpace()) ++p;
            if (p < attrs.size() && attrs.at(p) == QLatin1Char('=')) {
                ++p;
                while (p < attrs.size() && attrs.at(p).isSpace()) ++p;
                if (p < attrs.size() && (attrs.at(p) == QLatin1Char('"') || attrs.at(p) == QLatin1Char('\''))) {
                    const QChar q = attrs.at(p++);
                    const int endQ = attrs.indexOf(q, p);
                    if (endQ > p) {
                        return QStringLiteral("%1=\"%2\"").arg(attr, attrs.mid(p, endQ - p));
                    }
                }
            }

            pos += attr.size();
        }
    }

    return QString();
}

}

/*!
    \class LtxOutlineTree
    \inmodule TeXnical
    \brief Displays a synchronized structural outline for the active editor.

    LtxOutlineTree parses LaTeX documents (sections, figures, tables, Beamer
    frames, captions, and includes), BibTeX entries, XML elements (up to depth
    5 with prioritized display attributes), configuration INI sections/keys,
    and \c ls-R directory headers. Updates are debounced by 250 ms, collapsed
    node states are preserved across refreshes, and touch/trackpad kinetic
    scrolling is enabled.
*/

/*!
    \fn void LtxOutlineTree::jumpToLineRequested(int line)

    This signal is emitted when the user activates an outline item targeting
    the 0-based editor \a line.
*/

/*!
    Constructs an LtxOutlineTree with the given \a parent, configuring per-pixel
    scrolling, touch gesture scrolling via QScroller, trackpad inertia timers,
    and debounced refresh handling.
*/
LtxOutlineTree::LtxOutlineTree(QWidget *parent)
    : QTreeWidget(parent)
{
    setObjectName("outlineTree");
    setHeaderHidden(true);
    setUniformRowHeights(true);
    setIndentation(14);
    setSelectionMode(QAbstractItemView::SingleSelection);
    header()->setStretchLastSection(true);

    m_debounceTimer = new QTimer(this);
    m_debounceTimer->setSingleShot(true);
    m_debounceTimer->setInterval(250);
    connect(m_debounceTimer, &QTimer::timeout, this, &LtxOutlineTree::refresh);

    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);

    viewport()->setAttribute(Qt::WA_AcceptTouchEvents, true);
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
    connect(m_trackpadIdleTimer, &QTimer::timeout, this, &LtxOutlineTree::onTrackpadIdle);

    m_inertiaTimer = new QTimer(this);
    m_inertiaTimer->setInterval(16);
    connect(m_inertiaTimer, &QTimer::timeout, this, &LtxOutlineTree::onInertiaTick);

    connect(this, &QTreeWidget::itemClicked, this, &LtxOutlineTree::onItemActivated);
    connect(this, &QTreeWidget::itemActivated, this, &LtxOutlineTree::onItemActivated);
}

/*!
    Binds the outline view to \a editor, reconnecting text-change and
    cursor-position signals, and triggers an immediate \l refresh().
*/
void LtxOutlineTree::setEditor(LtxEditor *editor)
{
    if (m_editor == editor) {
        refresh();
        return;
    }

    if (m_editor) {
        disconnect(m_editor, &QsciScintilla::textChanged, m_debounceTimer, qOverload<>(&QTimer::start));
        disconnect(m_editor, &QsciScintilla::cursorPositionChanged, this, &LtxOutlineTree::onEditorCursorChanged);
    }

    m_debounceTimer->stop();
    m_editor = editor;

    if (m_editor) {
        connect(m_editor, &QsciScintilla::textChanged, m_debounceTimer, qOverload<>(&QTimer::start));
        connect(m_editor, &QsciScintilla::cursorPositionChanged, this, &LtxOutlineTree::onEditorCursorChanged);
    }

    refresh();
}

/*!
    Rebuilds the outline tree from the active editor's text and lexer while
    preserving previously collapsed items, then synchronizes selection to the
    current cursor line.
*/
void LtxOutlineTree::refresh()
{
    QSet<QString> collapsed;
    collectCollapsed(invisibleRootItem(), collapsed);

    setUpdatesEnabled(false);
    clear();
    m_lineIndex.clear();

    if (!m_editor) {
        setUpdatesEnabled(true);
        return;
    }

    const QString text = m_editor->text();
    QsciLexer *lex = m_editor->lexer();

    if (m_editor->isTexFile()) {
        populateTexOutline(text);
    } else if (qobject_cast<LtxBibLexer *>(lex)) {
        populateBibOutline(text);
    } else if (qobject_cast<LtxXmlLexer *>(lex)) {
        populateXmlOutline(text);
    } else if (qobject_cast<LtxConfigLexer *>(lex)) {
        populateConfigOutline(text);
    } else if (qobject_cast<LtxLsRLexer *>(lex)) {
        populateLsROutline(text);
    } else {
        setUpdatesEnabled(true);
        return;
    }

    restoreCollapsed(invisibleRootItem(), collapsed);
    setUpdatesEnabled(true);

    int curLine = 0, curCol = 0;
    m_editor->getCursorPosition(&curLine, &curCol);
    syncCursorToLine(curLine);
}

void LtxOutlineTree::populateTexOutline(const QString &text)
{
    const int len = text.size();
    const LtxCwlDatabase &db = LtxCwlDatabase::instance();

    struct SectionNode
    {
        int rank = 0;
        QTreeWidgetItem *item = nullptr;
    };
    struct EnvNode
    {
        QString name;
        QTreeWidgetItem *item = nullptr;
        bool hasCaptionOrTitle = false;
    };

    QVector<SectionNode> sectionStack;
    QVector<EnvNode> envStack;

    auto currentParentItem = [&]() -> QTreeWidgetItem * {
        return sectionStack.isEmpty() ? invisibleRootItem() : sectionStack.last().item;
    };

    auto addOutlineItem = [&](QTreeWidgetItem *parent, const QString &label, int line, int rank) -> QTreeWidgetItem * {
        auto *item = new QTreeWidgetItem(parent);
        item->setText(0, label);
        item->setToolTip(0, tr("Line %1: %2").arg(line + 1).arg(label));
        item->setData(0, Qt::UserRole, line);
        item->setData(0, Qt::UserRole + 1, rank);
        m_lineIndex.append({line, item});
        return item;
    };

    int pos = 0;
    int line = 0;

    while (pos < len) {
        const QChar ch = text.at(pos);

        if (ch == QLatin1Char('\n')) {
            ++line;
            ++pos;
            continue;
        }

        if (ch == QLatin1Char('%')) {
            while (pos < len && text.at(pos) != QLatin1Char('\n')) {
                ++pos;
            }
            continue;
        }

        if (ch != QLatin1Char('\\')) {
            ++pos;
            continue;
        }

        if (pos + 1 >= len) {
            break;
        }

        const QChar next = text.at(pos + 1);
        if (!isAsciiLetter(next) && next != QLatin1Char('@')) {
            if (next == QLatin1Char('\n')) {
                ++line;
            }
            pos += 2;
            continue;
        }

        int cmdEnd = pos + 1;
        while (cmdEnd < len && (isAsciiLetter(text.at(cmdEnd)) || text.at(cmdEnd) == QLatin1Char('@'))) {
            ++cmdEnd;
        }

        if (cmdEnd < len && text.at(cmdEnd) == QLatin1Char('*')) {
            ++cmdEnd;
        }

        const QString cmd = text.mid(pos, cmdEnd - pos);
        pos = cmdEnd;

        if (cmd == QLatin1String("\\verb") || cmd == QLatin1String("\\verb*")) {
            if (pos < len && text.at(pos) != QLatin1Char('\n') && text.at(pos) != QLatin1Char('\r')) {
                const QChar delim = text.at(pos++);
                while (pos < len && text.at(pos) != delim && text.at(pos) != QLatin1Char('\n')) {
                    ++pos;
                }

                if (pos < len && text.at(pos) == delim) {
                    ++pos;
                }
            }

            continue;
        }

        const int rank = sectionRank(cmd);
        if (rank > 0) {
            const int cmdLine = line;
            skipWsAndComments(text, pos, line);
            const bool optOk = skipOptionalBracketGroup(text, pos, line);
            skipWsAndComments(text, pos, line);

            QString rawTitle;
            const bool titleOk = optOk && readBraceGroup(text, pos, line, rawTitle);
            const QString cleanTitle = normalizeTitle(rawTitle);

            QString display;
            if (!titleOk) {
                display = tr("%1 — Invalid syntax").arg(cmd);
            } else if (cleanTitle.isEmpty()) {
                display = tr("%1 (Untitled)").arg(cmd);
            } else {
                display = cleanTitle;
            }

            while (!sectionStack.isEmpty() && sectionStack.last().rank >= rank) {
                sectionStack.removeLast();
            }

            QTreeWidgetItem *item = addOutlineItem(currentParentItem(), display, cmdLine, rank);
            sectionStack.append({rank, item});
            continue;
        }

        if (cmd == QLatin1String("\\begin")) {
            const int envLine = line;
            skipWsAndComments(text, pos, line);
            QString envRaw;
            if (!readBraceGroup(text, pos, line, envRaw)) {
                addOutlineItem(currentParentItem(), tr("\\begin — Invalid syntax"), envLine, 10);
                continue;
            }

            const QString envName = envRaw.trimmed();

            if (db.isVerbatimEnvironment(envName.toUtf8())) {
                const QString endTag = QStringLiteral("\\end{") + envName + QLatin1Char('}');
                while (pos < len) {
                    if (text.at(pos) == QLatin1Char('\n')) {
                        ++line;
                        ++pos;
                    } else if (text.at(pos) == QLatin1Char('\\')
                        && pos + endTag.size() <= len
                        && text.mid(pos, endTag.size()) == endTag) {
                        pos += endTag.size();
                        break;
                    } else {
                        ++pos;
                    }
                }

                continue;
            }

            QTreeWidgetItem *trackedItem = nullptr;
            if (envName == QLatin1String("figure") || envName == QLatin1String("figure*")) {
                trackedItem = addOutlineItem(currentParentItem(), tr("Figure"), envLine, 11);
            } else if (envName == QLatin1String("table") || envName == QLatin1String("table*")) {
                trackedItem = addOutlineItem(currentParentItem(), tr("Table"), envLine, 12);
            } else if (envName == QLatin1String("frame")) {
                QString frameTitle;
                skipWsAndComments(text, pos, line);
                skipOptionalBracketGroup(text, pos, line);
                skipWsAndComments(text, pos, line);
                if (pos < len && text.at(pos) == QLatin1Char('{')) {
                    readBraceGroup(text, pos, line, frameTitle);
                    frameTitle = normalizeTitle(frameTitle);
                }

                const QString label = frameTitle.isEmpty()
                    ? tr("Frame")
                    : tr("Frame: %1").arg(frameTitle);

                trackedItem = addOutlineItem(currentParentItem(), label, envLine, 13);
                envStack.append({envName, trackedItem, !frameTitle.isEmpty()});
                continue;
            }

            envStack.append({envName, trackedItem, false});
            continue;
        }

        if (cmd == QLatin1String("\\end")) {
            skipWsAndComments(text, pos, line);
            QString envRaw;
            if (readBraceGroup(text, pos, line, envRaw)) {
                const QString envName = envRaw.trimmed();
                for (int i = envStack.size() - 1; i >= 0; --i) {
                    if (envStack.at(i).name == envName) {
                        envStack.resize(i);
                        break;
                    }
                }
            }

            continue;
        }

        if (cmd == QLatin1String("\\caption") || cmd == QLatin1String("\\caption*")
            || cmd == QLatin1String("\\frametitle") || cmd == QLatin1String("\\frametitle*")) {
            skipWsAndComments(text, pos, line);
            skipOptionalBracketGroup(text, pos, line);
            skipWsAndComments(text, pos, line);
            QString capRaw;
            if (readBraceGroup(text, pos, line, capRaw)) {
                const QString cap = normalizeTitle(capRaw);
                if (!cap.isEmpty()) {
                    for (int i = envStack.size() - 1; i >= 0; --i) {
                        EnvNode &node = envStack[i];
                        if (node.item && !node.hasCaptionOrTitle) {
                            const QString prefix = node.item->text(0);
                            node.item->setText(0, QStringLiteral("%1: %2").arg(prefix, cap));
                            node.item->setToolTip(0, tr("Line %1: %2").arg(node.item->data(0, Qt::UserRole).toInt() + 1).arg(node.item->text(0)));
                            node.hasCaptionOrTitle = true;
                            break;
                        }
                    }
                }
            }

            continue;
        }

        if (cmd == QLatin1String("\\input") || cmd == QLatin1String("\\include") || cmd == QLatin1String("\\subfile")) {
            const int incLine = line;
            skipWsAndComments(text, pos, line);
            QString target;
            if (readBraceGroup(text, pos, line, target)) {
                const QString cleanTarget = normalizeTitle(target);
                if (!cleanTarget.isEmpty()) {
                    addOutlineItem(currentParentItem(), tr("Include: %1").arg(cleanTarget), incLine, 14);
                }
            }

            continue;
        }
    }
}

void LtxOutlineTree::populateBibOutline(const QString &text)
{
    const int n = text.size();
    int i = 0;
    int line = 0;
    int braceDepth = 0;

    while (i < n) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('\n')) {
            ++line;
            ++i;
            continue;
        }

        if (ch == QLatin1Char('%')) {
            while (i < n && text.at(i) != QLatin1Char('\n')) {
                ++i;
            }

            continue;
        }

        if (ch == QLatin1Char('{')) {
            ++braceDepth;
            ++i;
            continue;
        }

        if (ch == QLatin1Char('}')) {
            braceDepth = qMax(0, braceDepth - 1);
            ++i;
            continue;
        }

        if (ch == QLatin1Char('@') && braceDepth == 0) {
            const int entryLine = line;
            int typeEnd = i + 1;
            while (typeEnd < n && isAsciiLetter(text.at(typeEnd))) {
                ++typeEnd;
            }

            const QString entryType = text.mid(i + 1, typeEnd - (i + 1)).toLower();
            int p = typeEnd;
            while (p < n && text.at(p).isSpace()) {
                if (text.at(p) == QLatin1Char('\n')) ++line;
                ++p;
            }

            if (p < n && (text.at(p) == QLatin1Char('{') || text.at(p) == QLatin1Char('('))) {
                ++p;
                while (p < n && text.at(p).isSpace()) {
                    if (text.at(p) == QLatin1Char('\n')) ++line;
                    ++p;
                }

                QString label;
                if (entryType == QLatin1String("comment") || entryType == QLatin1String("preamble")) {
                    label = QStringLiteral("@%1").arg(entryType);
                } else {
                    int keyEnd = p;
                    while (keyEnd < n) {
                        const QChar kc = text.at(keyEnd);

                        if (kc == QLatin1Char(',') || kc == QLatin1Char('}') || kc == QLatin1Char(')')
                            || kc == QLatin1Char('=') || kc.isSpace()) {
                            break;
                        }

                        ++keyEnd;
                    }

                    const QString key = text.mid(p, keyEnd - p);
                    label = key.isEmpty()
                        ? QStringLiteral("@%1").arg(entryType)
                        : QStringLiteral("%1 (@%2)").arg(key, entryType);
                }

                auto *item = new QTreeWidgetItem(invisibleRootItem());
                item->setText(0, label);
                item->setToolTip(0, tr("Line %1: %2").arg(entryLine + 1).arg(label));
                item->setData(0, Qt::UserRole, entryLine);
                item->setData(0, Qt::UserRole + 1, 20);
                m_lineIndex.append({entryLine, item});

                i = typeEnd;
                continue;
            }
        }

        ++i;
    }
}

void LtxOutlineTree::populateXmlOutline(const QString &text)
{
    const int n = text.size();
    int i = 0;
    int line = 0;

    struct XmlNode
    {
        QString tag;
        QTreeWidgetItem *item = nullptr;
    };

    QVector<XmlNode> stack;

    auto currentParent = [&]() -> QTreeWidgetItem * {
        for (int k = stack.size() - 1; k >= 0; --k) {
            if (stack.at(k).item) {
                return stack.at(k).item;
            }
        }

        return invisibleRootItem();
    };

    while (i < n) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('\n')) {
            ++line;
            ++i;
            continue;
        }

        if (ch != QLatin1Char('<')) {
            ++i;
            continue;
        }

        // omit comments, CDATA, PIs, DOCTYPE because unnecessary
        // they wont carry valuable information anyway will they?
        // if yes then you should really check your xml spec, the problem
        // is yours not mine
        // oh gosh im a bit toxic but the game is the game lol
        if (i + 3 < n && text.mid(i, 4) == QLatin1String("<!--")) {
            const int endC = text.indexOf(QLatin1String("-->"), i + 4);
            const int stop = (endC < 0) ? n : (endC + 3);
            line += QStringView{text}.sliced(i, stop - i).count(QLatin1Char('\n'));
            i = stop;
            continue;
        }

        if (i + 8 < n && text.mid(i, 9) == QLatin1String("<![CDATA[")) {
            const int endC = text.indexOf(QLatin1String("]]>"), i + 9);
            const int stop = (endC < 0) ? n : (endC + 3);
            line += QStringView{text}.sliced(i, stop - i).count(QLatin1Char('\n'));
            i = stop;
            continue;
        }

        if (i + 1 < n && (text.at(i + 1) == QLatin1Char('?') || text.at(i + 1) == QLatin1Char('!'))) {
            const int endT = text.indexOf(QLatin1Char('>'), i + 2);
            const int stop = (endT < 0) ? n : (endT + 1);
            line += QStringView{text}.sliced(i, stop - i).count(QLatin1Char('\n'));
            i = stop;
            continue;
        }

        // closing </tag>
        if (i + 1 < n && text.at(i + 1) == QLatin1Char('/')) {
            const int endT = text.indexOf(QLatin1Char('>'), i + 2);
            const QString tag = text.mid(i + 2, (endT < 0 ? n : endT) - (i + 2)).trimmed();
            for (int k = stack.size() - 1; k >= 0; --k) {
                if (stack.at(k).tag == tag) {
                    stack.resize(k);
                    break;
                }
            }

            i = (endT < 0) ? n : (endT + 1);
            continue;
        }

        // Opening <tag xyz=abc>
        const int tagLine = line;
        int nameEnd = i + 1;
        while (nameEnd < n) {
            const QChar tc = text.at(nameEnd);
            if (tc.isSpace() || tc == QLatin1Char('>') || tc == QLatin1Char('/')) {
                break;
            }

            ++nameEnd;
        }

        const QString tag = text.mid(i + 1, nameEnd - (i + 1));

        // find closing '>' wrt quotes
        int endT = nameEnd;
        QChar quote;
        while (endT < n) {
            const QChar c = text.at(endT);

            if (c == QLatin1Char('\n')) {
                ++line;
            } else if (!quote.isNull()) {
                if (c == quote) {
                    quote = QChar();
                }
            } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
                quote = c;
            } else if (c == QLatin1Char('>')) {
                break;
            }

            ++endT;
        }

        const bool selfClosing = (endT > nameEnd && endT < n && text.at(endT - 1) == QLatin1Char('/'));
        const QString attrs = text.mid(nameEnd, endT - nameEnd);
        const QString attrInfo = extractXmlDisplayAttr(attrs);

        const int depth = stack.size();
        const bool showNode = !tag.isEmpty() && (!selfClosing ? (depth < 5) : (!attrInfo.isEmpty() || depth < 2));

        QTreeWidgetItem *item = nullptr;
        if (showNode) {
            const QString label = attrInfo.isEmpty()
                ? tag
                : QStringLiteral("%1 [%2]").arg(tag, attrInfo);
            item = new QTreeWidgetItem(currentParent());
            item->setText(0, label);
            item->setToolTip(0, tr("Line %1: <%2>").arg(tagLine + 1).arg(label));
            item->setData(0, Qt::UserRole, tagLine);
            item->setData(0, Qt::UserRole + 1, 30 + depth);
            m_lineIndex.append({tagLine, item});
        }

        if (!selfClosing && !tag.isEmpty()) {
            stack.append({tag, item});
        }

        i = (endT < n) ? (endT + 1) : n;
    }
}

void LtxOutlineTree::populateConfigOutline(const QString &text)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    QTreeWidgetItem *currentSection = nullptr;

    for (int lineIdx = 0; lineIdx < lines.size(); ++lineIdx) {
        const QString trimmed = lines.at(lineIdx).trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('%')) || trimmed.startsWith(QLatin1Char('#'))) {
            continue;
        }

        if (trimmed.startsWith(QLatin1Char('[')) && trimmed.contains(QLatin1Char(']'))) {
            const int closeB = trimmed.indexOf(QLatin1Char(']'));
            const QString secName = trimmed.mid(1, closeB - 1).trimmed();
            currentSection = new QTreeWidgetItem(invisibleRootItem());
            currentSection->setText(0, QStringLiteral("[%1]").arg(secName));
            currentSection->setToolTip(0, tr("Line %1: [%2]").arg(lineIdx + 1).arg(secName));
            currentSection->setData(0, Qt::UserRole, lineIdx);
            currentSection->setData(0, Qt::UserRole + 1, 40);
            m_lineIndex.append({lineIdx, currentSection});
            continue;
        }

        const int eq = trimmed.indexOf(QLatin1Char('='));
        if (eq > 0) {
            QString key = trimmed.left(eq).trimmed();
            if (key.endsWith(QLatin1Char('+'))) {
                key.chop(1);
                key = key.trimmed();
            }

            if (!key.isEmpty()) {
                QTreeWidgetItem *parent = currentSection ? currentSection : invisibleRootItem();
                auto *item = new QTreeWidgetItem(parent);
                item->setText(0, key);
                item->setToolTip(0, tr("Line %1: %2").arg(lineIdx + 1).arg(trimmed));
                item->setData(0, Qt::UserRole, lineIdx);
                item->setData(0, Qt::UserRole + 1, 41);
                m_lineIndex.append({lineIdx, item});
            }
        }
    }
}

void LtxOutlineTree::populateLsROutline(const QString &text)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int lineIdx = 0; lineIdx < lines.size(); ++lineIdx) {
        QString line = lines.at(lineIdx);
        if (line.endsWith(QLatin1Char('\r'))) {
            line.chop(1);
        }

        if (line.isEmpty() || line.startsWith(QLatin1Char('%'))) {
            continue;
        }

        if (line.endsWith(QLatin1Char(':'))) {
            const QString dirPath = line.left(line.size() - 1);
            auto *item = new QTreeWidgetItem(invisibleRootItem());
            item->setText(0, dirPath);
            item->setToolTip(0, tr("Line %1: %2").arg(lineIdx + 1).arg(dirPath));
            item->setData(0, Qt::UserRole, lineIdx);
            item->setData(0, Qt::UserRole + 1, 50);
            m_lineIndex.append({lineIdx, item});
        }
    }
}

void LtxOutlineTree::syncCursorToLine(int line)
{
    if (m_lineIndex.isEmpty()) {
        return;
    }

    QTreeWidgetItem *best = nullptr;

    for (const LineEntry &entry : std::as_const(m_lineIndex)) {
        if (entry.line <= line) {
            best = entry.item;
        } else {
            break;
        }
    }

    if (best && currentItem() != best) {
        const QSignalBlocker blocker(this);
        setCurrentItem(best);
        scrollToItem(best, QAbstractItemView::EnsureVisible);
    }
}

void LtxOutlineTree::onItemActivated(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!item) {
        return;
    }

    const int line = item->data(0, Qt::UserRole).toInt();
    if (m_editor) {
        m_editor->setCursorPosition(line, 0);
        m_editor->ensureLineVisible(line);
        m_editor->setFocus();
    }

    emit jumpToLineRequested(line);
}

void LtxOutlineTree::onEditorCursorChanged(int line, int index)
{
    Q_UNUSED(index);
    syncCursorToLine(line);
}

void LtxOutlineTree::stopTrackpadInertia()
{
    m_trackpadIdleTimer->stop();
    m_inertiaTimer->stop();
    m_trackpadVelX = 0.0;
    m_trackpadVelY = 0.0;
}

void LtxOutlineTree::onTrackpadIdle()
{
    if (qAbs(m_trackpadVelX) > 0.3 || qAbs(m_trackpadVelY) > 0.3) {
        if (!m_inertiaTimer->isActive()) {
            m_inertiaTimer->start();
        }
    } else {
        stopTrackpadInertia();
    }
}

void LtxOutlineTree::onInertiaTick()
{
    if (QScrollBar *hBar = horizontalScrollBar()) {
        hBar->setValue(hBar->value() - qRound(m_trackpadVelX));
    }

    if (QScrollBar *vBar = verticalScrollBar()) {
        vBar->setValue(vBar->value() - qRound(m_trackpadVelY));
    }

    m_trackpadVelX *= 0.91;
    m_trackpadVelY *= 0.91;

    if (qAbs(m_trackpadVelX) < 0.15 && qAbs(m_trackpadVelY) < 0.15) {
        stopTrackpadInertia();
    }
}

/*!
    \reimp
*/
bool LtxOutlineTree::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::TouchBegin) {
        stopTrackpadInertia();
    }

    return QTreeWidget::viewportEvent(event);
}

/*!
    \reimp
*/
void LtxOutlineTree::mousePressEvent(QMouseEvent *event)
{
    stopTrackpadInertia();

    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (event->button() == Qt::LeftButton) {
            m_touchPressPos = event->pos();
            m_touchMoved = false;
            setFocus();
        }

        event->accept();
        return;
    }

    QTreeWidget::mousePressEvent(event);
}

void LtxOutlineTree::mouseMoveEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (!m_touchMoved && (event->pos() - m_touchPressPos).manhattanLength() > 10) {
            m_touchMoved = true;
        }

        event->accept();
        return;
    }

    QTreeWidget::mouseMoveEvent(event);
}

/*!
    \reimp
*/
void LtxOutlineTree::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        if (!m_touchMoved && QScroller::scroller(viewport())->state() == QScroller::Inactive) {
            QTreeWidgetItem *item = itemAt(event->pos());
            if (item) {
                const QRect rect = visualItemRect(item);
                if (item->childCount() > 0 && event->pos().x() < rect.left()) {
                    item->setExpanded(!item->isExpanded());
                } else {
                    setCurrentItem(item);
                    onItemActivated(item, 0);
                }
            }
        }

        event->accept();
        return;
    }

    QTreeWidget::mouseReleaseEvent(event);
}

/*!
    \reimp
*/
void LtxOutlineTree::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized) {
        event->accept();
        return;
    }

    QTreeWidget::mouseDoubleClickEvent(event);
}

/*!
    \reimp
*/
void LtxOutlineTree::wheelEvent(QWheelEvent *event)
{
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
            vBar->setValue(vBar->value() - delta.y());
        }

        if (event->phase() == Qt::ScrollMomentum) {
            stopTrackpadInertia();
        } else if (event->phase() == Qt::ScrollEnd) {
            onTrackpadIdle();
        } else {
            m_inertiaTimer->stop();
            const qint64 elapsedMs = m_trackpadVelTimer.isValid()
                ? qMax<qint64>(4, m_trackpadVelTimer.restart())
                : 16;
            m_trackpadVelTimer.start();
            const qreal scale = 16.0 / qreal(elapsedMs);
            m_trackpadVelX = m_trackpadVelX * 0.4 + (delta.x() * scale) * 0.6;
            m_trackpadVelY = m_trackpadVelY * 0.4 + (delta.y() * scale) * 0.6;
            m_trackpadIdleTimer->start();
        }

        event->accept();
        return;
    }

    stopTrackpadInertia();
    QTreeWidget::wheelEvent(event);
}

LTX_END_NAMESPACE
