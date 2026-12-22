#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <dialogs/LtxSpellcheckDialog>
#include <editor/LtxSpellchecker>

LTX_NAMESPACE

/*!
    \class LtxSpellCheckDialog
    \inmodule TeXnical
    \brief The LtxSpellCheckDialog class provides an interactive dialog for
    stepping through and correcting spelling issues in an \l LtxEditor.

    Starting from the editor's current caret position, the dialog scans for
    misspellings, wraps once around the beginning of the document, presents
    Hunspell suggestions, and supports replacing, ignoring once, ignoring for
    the session, or adding words to the user dictionary.

    \sa LtxUserDictDialog, LtxSpellChecker
*/

/*!
    Constructs a spellcheck dialog targeting \a editor with the given
    \a parent, and immediately searches for the first misspelling from the
    current caret position.
*/
LtxSpellCheckDialog::LtxSpellCheckDialog(LtxEditor *editor, QWidget *parent)
    : QDialog(parent),
      m_editor(editor)
{
    setWindowTitle(tr("Check Spelling"));
    resize(440, 320);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    QHBoxLayout *wordRow = new QHBoxLayout();
    wordRow->addWidget(new QLabel(tr("Not in dictionary:"), this));
    m_wordLabel = new QLabel(this);
    m_wordLabel->setObjectName("SpellCheckDialog_wordLabel");
    QFont boldFont = m_wordLabel->font();
    boldFont.setBold(true);
    m_wordLabel->setFont(boldFont);
    wordRow->addWidget(m_wordLabel, 1);

    QHBoxLayout *replaceRow = new QHBoxLayout();
    replaceRow->addWidget(new QLabel(tr("Replace with:"), this));
    m_replaceEdit = new QLineEdit(this);
    m_replaceEdit->setObjectName("SpellCheckDialog_replaceRow");
    replaceRow->addWidget(m_replaceEdit, 1);

    m_suggestionsList = new QListWidget(this);

    QHBoxLayout *bodyLayout = new QHBoxLayout();
    bodyLayout->addWidget(m_suggestionsList, 1);

    QVBoxLayout *btnCol = new QVBoxLayout();
    m_btnReplace = new QPushButton(tr("&Replace"), this);
    m_btnReplace->setObjectName("SpellCheckDialog_btnReplace");
    m_btnIgnoreOnce = new QPushButton(tr("&Ignore Once"), this);
    m_btnIgnoreOnce->setObjectName("SpellCheckDialog_btnIgnoreOnce");
    m_btnIgnoreAll = new QPushButton(tr("Ignore &All"), this);
    m_btnIgnoreAll->setObjectName("SpellCheckDialog_btnIgnoreAll");
    m_btnAddDict = new QPushButton(tr("Add to &Dictionary"), this);
    m_btnAddDict->setObjectName("SpellCheckDialog_btnAddDict");
    QPushButton *btnClose = new QPushButton(tr("&Close"), this);
    btnClose->setObjectName("SpellCheckDialog_btnClose");

    btnCol->addWidget(m_btnReplace);
    btnCol->addWidget(m_btnIgnoreOnce);
    btnCol->addWidget(m_btnIgnoreAll);
    btnCol->addWidget(m_btnAddDict);
    btnCol->addStretch();
    btnCol->addWidget(btnClose);
    bodyLayout->addLayout(btnCol);

    mainLayout->addLayout(wordRow);
    mainLayout->addLayout(replaceRow);
    mainLayout->addLayout(bodyLayout, 1);

    connect(m_suggestionsList, &QListWidget::currentTextChanged,
            m_replaceEdit, &QLineEdit::setText);
    connect(m_suggestionsList, &QListWidget::itemDoubleClicked,
            this, &LtxSpellCheckDialog::onReplace);

    connect(m_btnReplace, &QPushButton::clicked,
            this, &LtxSpellCheckDialog::onReplace);
    connect(m_btnIgnoreOnce, &QPushButton::clicked,
            this, &LtxSpellCheckDialog::onIgnoreOnce);
    connect(m_btnIgnoreAll, &QPushButton::clicked,
            this, &LtxSpellCheckDialog::onIgnoreAll);
    connect(m_btnAddDict, &QPushButton::clicked,
            this, &LtxSpellCheckDialog::onAddToDictionary);
    connect(btnClose, &QPushButton::clicked,
            this, &QDialog::accept);

    if (m_editor) {
        m_searchPos = static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS));
    }

    findNext();
}

void LtxSpellCheckDialog::findNext()
{
    if (!m_editor) {
        reject();
        return;
    }

    const int docLen = m_editor->length();
    QVector<LtxEditor::Misspelling> matches = m_editor->scanSpellcheckRange(m_searchPos, docLen);

    if (matches.isEmpty() && !m_wrapped && m_searchPos > 0) {
        m_wrapped = true;
        matches = m_editor->scanSpellcheckRange(0, m_searchPos);
    }

    if (matches.isEmpty()) {
        QMessageBox::information(this, tr("Spellcheck Complete"),
            tr("No more spelling issues found."));
        accept();
        return;
    }

    m_current = matches.first();
    showCurrentMatch();
}

void LtxSpellCheckDialog::showCurrentMatch()
{
    if (!m_editor) {
        return;
    }

    m_editor->SendScintilla(QsciScintillaBase::SCI_SETSEL, m_current.startPos, m_current.endPos);
    const int line =
        static_cast<int>(m_editor->SendScintilla(QsciScintillaBase::SCI_LINEFROMPOSITION, m_current.startPos));
    m_editor->ensureLineVisible(line);

    m_wordLabel->setText(m_current.word);
    m_suggestionsList->clear();

    const QStringList suggestions = LtxSpellChecker::instance().suggest(m_current.word);
    m_suggestionsList->addItems(suggestions);

    if (!suggestions.isEmpty()) {
        m_suggestionsList->setCurrentRow(0);
        m_replaceEdit->setText(suggestions.first());
    } else {
        m_replaceEdit->setText(m_current.word);
    }
}

void LtxSpellCheckDialog::onReplace()
{
    if (!m_editor) {
        return;
    }

    const QByteArray utf8 = m_replaceEdit->text().toUtf8();
    m_editor->beginUndoAction();
    m_editor->SendScintilla(QsciScintillaBase::SCI_SETTARGETRANGE, m_current.startPos, m_current.endPos);
    m_editor->SendScintilla(QsciScintillaBase::SCI_REPLACETARGET, utf8.size(), utf8.constData());
    m_editor->endUndoAction();
    m_editor->scheduleViewportSpellcheck();

    m_searchPos = m_current.startPos + utf8.size();
    findNext();
}

void LtxSpellCheckDialog::onIgnoreOnce()
{
    m_searchPos = m_current.endPos;
    findNext();
}

void LtxSpellCheckDialog::onIgnoreAll()
{
    LtxSpellChecker::instance().ignoreWord(m_current.word);
    m_searchPos = m_current.endPos;
    findNext();
}

void LtxSpellCheckDialog::onAddToDictionary()
{
    LtxSpellChecker::instance().addToUserDictionary(m_current.word);
    m_searchPos = m_current.endPos;
    findNext();
}

//******* LtxUserDictDialog
/*!
    \class LtxUserDictDialog
    \inmodule TeXnical
    \brief The LtxUserDictDialog class provides a dialog for viewing, adding,
    and removing words in the persistent user spellcheck dictionary.

    \sa LtxSpellCheckDialog, LtxSpellChecker
*/

/*!
    Constructs a user dictionary dialog with the given \a parent and loads the
    current word list from \l LtxSpellChecker.
*/
LtxUserDictDialog::LtxUserDictDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Manage User Dictionary"));
    resize(360, 340);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    QHBoxLayout *addRow = new QHBoxLayout();
    m_wordEdit = new QLineEdit(this);
    m_wordEdit->setObjectName("UserDictDialog_wordEdit");
    m_wordEdit->setPlaceholderText(tr("Add a word..."));
    QPushButton *btnAdd = new QPushButton(tr("&Add"), this);
    btnAdd->setObjectName("UserDictDialog_btnAdd");
    addRow->addWidget(m_wordEdit, 1);
    addRow->addWidget(btnAdd);

    m_list = new QListWidget(this);
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);

    QHBoxLayout *bottomRow = new QHBoxLayout();
    m_btnRemove = new QPushButton(tr("&Remove Selected"), this);
    m_btnRemove->setObjectName("UserDictDialog_btnRemove");
    QPushButton *btnClose = new QPushButton(tr("&Close"), this);
    btnClose->setObjectName("UserDictDialog_btnClose");
    bottomRow->addWidget(m_btnRemove);
    bottomRow->addStretch();
    bottomRow->addWidget(btnClose);

    mainLayout->addLayout(addRow);
    mainLayout->addWidget(m_list, 1);
    mainLayout->addLayout(bottomRow);

    connect(btnAdd, &QPushButton::clicked, this, &LtxUserDictDialog::onAddWord);
    connect(m_wordEdit, &QLineEdit::returnPressed, this, &LtxUserDictDialog::onAddWord);
    connect(m_btnRemove, &QPushButton::clicked, this, &LtxUserDictDialog::onRemoveSelected);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);
    connect(&LtxSpellChecker::instance(), &LtxSpellChecker::userDictionaryChanged,
            this, &LtxUserDictDialog::reloadList);

    reloadList();
}

void LtxUserDictDialog::onAddWord()
{
    const QString word = m_wordEdit->text().trimmed();
    if (!word.isEmpty()) {
        LtxSpellChecker::instance().addToUserDictionary(word);
        m_wordEdit->clear();
    }
}

void LtxUserDictDialog::onRemoveSelected()
{
    const QList<QListWidgetItem *> selected = m_list->selectedItems();
    for (QListWidgetItem *item : selected) {
        LtxSpellChecker::instance().removeFromUserDictionary(item->text());
    }
}

void LtxUserDictDialog::reloadList()
{
    m_list->clear();
    m_list->addItems(LtxSpellChecker::instance().userDictionaryWords());
    m_btnRemove->setEnabled(m_list->count() > 0);
}

LTX_END_NAMESPACE
