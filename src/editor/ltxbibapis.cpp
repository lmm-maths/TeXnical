#include <editor/LtxBibApis>
#include <editor/lexers/LtxBibLexer>

#include <QSet>
#include <QTimer>
#include <Qsci/qsciscintilla.h>
#include <Qsci/qsciscintillabase.h>

LTX_NAMESPACE

namespace
{

const QStringList &allEntryTypes()
{
    static const QStringList kTypes = {
        QStringLiteral("@article"),
        QStringLiteral("@book"),
        QStringLiteral("@inproceedings"),
        QStringLiteral("@incollection"),
        QStringLiteral("@inbook"),
        QStringLiteral("@online"),
        QStringLiteral("@phdthesis"),
        QStringLiteral("@mastersthesis"),
        QStringLiteral("@techreport"),
        QStringLiteral("@report"),
        QStringLiteral("@thesis"),
        QStringLiteral("@manual"),
        QStringLiteral("@misc"),
        QStringLiteral("@unpublished"),
        QStringLiteral("@proceedings"),
        QStringLiteral("@collection"),
        QStringLiteral("@booklet"),
        QStringLiteral("@conference"),
        QStringLiteral("@dataset"),
        QStringLiteral("@software"),
        QStringLiteral("@patent"),
        QStringLiteral("@reference"),
        QStringLiteral("@string"),
        QStringLiteral("@preamble"),
        QStringLiteral("@comment")
    };
    return kTypes;
}

const QStringList &allBibFields()
{
    static const QStringList kFields = {
        QStringLiteral("author"),
        QStringLiteral("title"),
        QStringLiteral("journal"),
        QStringLiteral("journaltitle"),
        QStringLiteral("year"),
        QStringLiteral("date"),
        QStringLiteral("volume"),
        QStringLiteral("number"),
        QStringLiteral("pages"),
        QStringLiteral("month"),
        QStringLiteral("publisher"),
        QStringLiteral("address"),
        QStringLiteral("location"),
        QStringLiteral("booktitle"),
        QStringLiteral("editor"),
        QStringLiteral("series"),
        QStringLiteral("edition"),
        QStringLiteral("chapter"),
        QStringLiteral("school"),
        QStringLiteral("institution"),
        QStringLiteral("organization"),
        QStringLiteral("howpublished"),
        QStringLiteral("note"),
        QStringLiteral("doi"),
        QStringLiteral("url"),
        QStringLiteral("urldate"),
        QStringLiteral("isbn"),
        QStringLiteral("issn"),
        QStringLiteral("eprint"),
        QStringLiteral("archiveprefix"),
        QStringLiteral("primaryclass"),
        QStringLiteral("keywords"),
        QStringLiteral("abstract"),
        QStringLiteral("subtitle"),
        QStringLiteral("shorttitle"),
        QStringLiteral("langid"),
        QStringLiteral("crossref"),
        QStringLiteral("xdata"),
        QStringLiteral("ids"),
        QStringLiteral("addendum"),
        QStringLiteral("annotation"),
        QStringLiteral("annote"),
        QStringLiteral("venue"),
        QStringLiteral("eventtitle"),
        QStringLiteral("eventdate"),
        QStringLiteral("type"),
        QStringLiteral("version"),
        QStringLiteral("eid"),
        QStringLiteral("issue"),
        QStringLiteral("issuetitle"),
        QStringLiteral("pagetotal"),
        QStringLiteral("translator"),
        QStringLiteral("shorthand"),
        QStringLiteral("sortkey")
    };
    return kFields;
}

const QStringList &monthMacros()
{
    static const QStringList kMonths = {
        QStringLiteral("jan"), QStringLiteral("feb"), QStringLiteral("mar"),
        QStringLiteral("apr"), QStringLiteral("may"), QStringLiteral("jun"),
        QStringLiteral("jul"), QStringLiteral("aug"), QStringLiteral("sep"),
        QStringLiteral("oct"), QStringLiteral("nov"), QStringLiteral("dec")
    };
    return kMonths;
}

QStringList defaultFieldsForEntry(const QString &entryType)
{
    const QString lower = entryType.toLower();
    if (lower == QLatin1String("@article")) {
        return {QStringLiteral("author"), QStringLiteral("title"), QStringLiteral("journal"),
            QStringLiteral("year"), QStringLiteral("volume"), QStringLiteral("number"),
            QStringLiteral("pages"), QStringLiteral("doi")};
    }

    if (lower == QLatin1String("@book")) {
        return {QStringLiteral("author"), QStringLiteral("title"), QStringLiteral("publisher"),
            QStringLiteral("year"), QStringLiteral("address"), QStringLiteral("isbn")};
    }

    if (lower == QLatin1String("@inproceedings") || lower == QLatin1String("@conference")) {
        return {QStringLiteral("author"), QStringLiteral("title"), QStringLiteral("booktitle"),
            QStringLiteral("year"), QStringLiteral("pages"), QStringLiteral("publisher")};
    }

    if (lower == QLatin1String("@online")) {
        return {QStringLiteral("author"), QStringLiteral("title"), QStringLiteral("year"),
            QStringLiteral("url"), QStringLiteral("urldate")};
    }

    if (lower == QLatin1String("@phdthesis") || lower == QLatin1String("@mastersthesis")
        || lower == QLatin1String("@thesis")) {
        return {QStringLiteral("author"), QStringLiteral("title"), QStringLiteral("school"),
            QStringLiteral("year")};
    }

    return {QStringLiteral("author"), QStringLiteral("title"), QStringLiteral("year"),
        QStringLiteral("note")};
}

// collect @string{name = xyz} + entry citekeys from .bib buffer
void scanBufferMacrosAndKeys(QsciScintilla *ed, QStringList &outMacros, QStringList &outKeys)
{
    if (!ed) {
        return;
    }

    const QString text = ed->text();
    const int n = text.size();
    int i = 0;

    while (i < n) {
        const int at = text.indexOf(QLatin1Char('@'), i);
        if (at < 0) {
            break;
        }

        int typeEnd = at + 1;
        while (typeEnd < n && text.at(typeEnd).isLetter()) {
            ++typeEnd;
        }

        const QString entryType = text.mid(at + 1, typeEnd - (at + 1)).toLower();
        int p = typeEnd;
        while (p < n && text.at(p).isSpace()) {
            ++p;
        }

        if (p >= n || (text.at(p) != QLatin1Char('{') && text.at(p) != QLatin1Char('('))) {
            i = typeEnd;
            continue;
        }

        ++p;
        while (p < n && text.at(p).isSpace()) {
            ++p;
        }

        if (entryType == QLatin1String("string")) {
            int nameEnd = p;
            while (nameEnd < n && !text.at(nameEnd).isSpace() && text.at(nameEnd) != QLatin1Char('=')) {
                ++nameEnd;
            }

            const QString macro = text.mid(p, nameEnd - p);
            if (!macro.isEmpty() && !outMacros.contains(macro)) {
                outMacros.append(macro);
            }

            i = nameEnd;
        } else if (entryType != QLatin1String("comment") && entryType != QLatin1String("preamble")) {
            int keyEnd = p;
            while (keyEnd < n) {
                const QChar c = text.at(keyEnd);
                if (c == QLatin1Char(',') || c == QLatin1Char('}') || c == QLatin1Char(')') || c.isSpace()) {
                    break;
                }

                ++keyEnd;
            }

            const QString key = text.mid(p, keyEnd - p);
            if (!key.isEmpty() && !outKeys.contains(key)) {
                outKeys.append(key);
            }

            i = keyEnd;
        } else {
            i = p;
        }
    }
}

}

/*!
    \class LtxBibApis
    \inmodule TeXnical
    \brief The LtxBibApis class provides context-aware autocompletion for
    BibTeX (\c .bib) files.

    LtxBibApis completes entry types (\c @article, \c @book, and others),
    standard field names, built-in month macros and buffer-defined \c @string
    macros, and citation keys inside \c crossref and \c xdata fields. Selecting
    an entry type inserts a skeleton with its default fields and places the
    caret at the citation key position; selecting a field name appends
    \c { = {},}.

    \sa LtxBibLexer, LtxCwlApis
*/

/*!
    Constructs a BibTeX completion provider attached to \a lexer.
*/
LtxBibApis::LtxBibApis(LtxBibLexer *lexer)
    : QsciAbstractAPIs(lexer)
{
}

/*!
    \reimp
    Populates \a list with completion candidates matching \a context.

    Depending on cursor position and style, candidates are drawn from entry
    types (prefixes starting with \c @), citation keys inside \c crossref or
    \c xdata values, bare \c @string or month macros after \c =, or standard
    BibTeX field names. No suggestions are offered inside comments, strings, or
    embedded LaTeX commands.
*/
void LtxBibApis::updateAutoCompletionList(const QStringList &context, QStringList &list)
{
    m_mode = CompletionMode::None;
    if (context.isEmpty()) {
        return;
    }

    QsciScintilla *ed = lexer() ? lexer()->editor() : nullptr;
    const QString &prefix = context.last();

    // @entrytype completion
    if (prefix.startsWith(QLatin1Char('@'))) {
        m_mode = CompletionMode::EntryType;

        const QStringList &allEntries = allEntryTypes();
        for (const QString &type : std::as_const(allEntries)) {
            if (type.startsWith(prefix, Qt::CaseInsensitive)) {
                list.append(type);
            }
        }

        return;
    }

    // inspect curline before cursor: '=' or crossref={...}
    QString beforeCursor;
    int pos = 0;
    int style = LtxBibLexer::Default;
    if (ed) {
        int line = 0;
        int byteCol = 0;
        ed->getCursorPosition(&line, &byteCol);
        const QString lineText = ed->text(line);
        const QByteArray utf8 = lineText.toUtf8();
        const int charCol = QString::fromUtf8(utf8.left(qBound(0, byteCol, utf8.size()))).length();
        beforeCursor = lineText.left(charCol);
        pos = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
        if (pos > 0) {
            style = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETSTYLEAT, pos - 1));
        }
    }

    // check if inside crossref = {...} or xdata = {...}
    const int eqIdx = beforeCursor.lastIndexOf(QLatin1Char('='));
    if (eqIdx > 0) {
        const QString lhs = beforeCursor.left(eqIdx).trimmed().toLower();
        const QString rhs = beforeCursor.mid(eqIdx + 1).trimmed();

        if ((lhs == QLatin1String("crossref") || lhs == QLatin1String("xdata"))
            && rhs.startsWith(QLatin1Char('{'))) {
            m_mode = CompletionMode::CrossrefKey;
            QStringList macros;
            QStringList keys;
            scanBufferMacrosAndKeys(ed, macros, keys);
            const QString keyPrefix = rhs.mid(1).trimmed();

            for (const QString &k : std::as_const(keys)) {
                if (keyPrefix.isEmpty() || k.startsWith(keyPrefix, Qt::CaseInsensitive)) {
                    list.append(k);
                }
            }

            list.sort(Qt::CaseInsensitive);
            return;
        }

        // bare macro value after '='
        if (!rhs.startsWith(QLatin1Char('{')) && !rhs.startsWith(QLatin1Char('"'))) {
            m_mode = CompletionMode::Macro;
            QStringList macros;
            QStringList keys;
            scanBufferMacrosAndKeys(ed, macros, keys);
            for (const QString &m : monthMacros()) {
                if (!macros.contains(m)) {
                    macros.append(m);
                }
            }

            for (const QString &m : std::as_const(macros)) {
                if (prefix.isEmpty() || m.startsWith(prefix, Qt::CaseInsensitive)) {
                    list.append(m);
                }
            }

            return;
        }
    }

    // pass when in the comments
    if (style == LtxBibLexer::String || style == LtxBibLexer::Comment
        || style == LtxBibLexer::LatexCommand) {
        return;
    }

    // field name completion
    m_mode = CompletionMode::FieldName;
    for (const QString &field : allBibFields()) {
        if (field.startsWith(prefix, Qt::CaseInsensitive)) {
            list.append(field);
        }
    }
}

/*!
    \reimp
    Inserts the trailing template snippet for \a selection when completing an
    entry type or field name.

    For standard entry types, a braced block containing the entry's default
    fields is inserted and the caret is placed before the leading comma. For
    \c @string, \c @preamble, and \c @comment, an empty \c {} pair is
    inserted. For field names, \c { = {},} is appended unless \c = already
    follows the caret.
*/
void LtxBibApis::autoCompletionSelected(const QString &selection)
{
    QsciScintilla *ed = lexer() ? lexer()->editor() : nullptr;
    if (!ed) {
        return;
    }

    if (m_mode == CompletionMode::EntryType) {
        const QString lower = selection.toLower();
        QTimer::singleShot(0, ed, [ed, lower]() {
            const int pos = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
            if (pos < ed->length() && static_cast<char>(ed->SendScintilla(QsciScintillaBase::SCI_GETCHARAT, pos)) == '{') {
                ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
                return;
            }

            if (lower == QLatin1String("@string")
                || lower == QLatin1String("@preamble")
                || lower == QLatin1String("@comment")) {
                ed->beginUndoAction();
                ed->SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, "{}");
                ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
                ed->endUndoAction();
                return;
            }

            const QStringList fields = defaultFieldsForEntry(lower);
            QString snippet = QStringLiteral("{,\n");
            for (int i = 0; i < fields.size(); ++i) {
                snippet += QStringLiteral("    %1 = {},\n").arg(fields.at(i));
            }
            snippet += QLatin1Char('}');

            const QByteArray utf8 = snippet.toUtf8();
            ed->beginUndoAction();
            ed->SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, utf8.constData());
            // place cursor right after '{' (before ',') for the citation key
            ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 1);
            ed->endUndoAction();
        });

        return;
    }

    if (m_mode == CompletionMode::FieldName) {
        QTimer::singleShot(0, ed, [ed]() {
            const int pos = static_cast<int>(ed->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
            int line = 0;
            int col = 0;
            ed->lineIndexFromPosition(pos, &line, &col);
            const QString tail = ed->text(line).mid(col).trimmed();
            if (tail.startsWith(QLatin1Char('='))) {
                return;
            }

            ed->beginUndoAction();
            ed->SendScintilla(QsciScintillaBase::SCI_INSERTTEXT, pos, " = {},");
            ed->SendScintilla(QsciScintillaBase::SCI_GOTOPOS, pos + 4);
            ed->endUndoAction();
        });
    }
}

/*!
    \reimp
    Doesn't do anything. For the sake of turning abstract class into constructable
    class.
*/
QStringList LtxBibApis::callTips(const QStringList &context, int commas,
    QsciScintilla::CallTipsStyle style, QList<int> &shifts)
{
    Q_UNUSED(context);
    Q_UNUSED(commas);
    Q_UNUSED(style);
    Q_UNUSED(shifts);
    return {};
}

LTX_END_NAMESPACE
