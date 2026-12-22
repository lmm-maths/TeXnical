#ifndef LTXSPELLCHECKDIALOG_H
#define LTXSPELLCHECKDIALOG_H

#include <QDialog>
#include <QPointer>

#include <editor/LtxEditor>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

LTX_NAMESPACE

class LtxSpellCheckDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LtxSpellCheckDialog(LtxEditor *editor, QWidget *parent = nullptr);

private slots:
    void onReplace();
    void onIgnoreOnce();
    void onIgnoreAll();
    void onAddToDictionary();

private:
    void findNext();
    void showCurrentMatch();

private:
    QPointer<LtxEditor> m_editor;
    LtxEditor::Misspelling m_current;
    int m_searchPos = 0;
    bool m_wrapped = false;

private:
    QLabel *m_wordLabel = nullptr;
    QLineEdit *m_replaceEdit = nullptr;
    QListWidget *m_suggestionsList = nullptr;
    QPushButton *m_btnReplace = nullptr;
    QPushButton *m_btnIgnoreOnce = nullptr;
    QPushButton *m_btnIgnoreAll = nullptr;
    QPushButton *m_btnAddDict = nullptr;
};

class LtxUserDictDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LtxUserDictDialog(QWidget *parent = nullptr);

private slots:
    void onAddWord();
    void onRemoveSelected();
    void reloadList();

private:
    QListWidget *m_list = nullptr;
    QLineEdit *m_wordEdit = nullptr;
    QPushButton *m_btnRemove = nullptr;
};

LTX_END_NAMESPACE

#endif // LTXSPELLCHECKDIALOG_H
