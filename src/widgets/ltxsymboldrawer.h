#ifndef LTXSYMBOLDRAWER_H
#define LTXSYMBOLDRAWER_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <LtxGlobals>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QStackedWidget;
class QTabWidget;

LTX_NAMESPACE

struct LtxSymbolEntry
{
    QString glyph;
    QString latex;
    QString category;
    QString package;
    bool mathMode = true;
};

struct LtxSnippetEntry
{
    QString name;
    //! optional $CURSOR$ caret marker
    //! \todo maybe there's more in the future
    QString body;
    QString package;
    bool isCustom = false;
};

class LtxSymbolDrawer : public QWidget
{
    Q_OBJECT

public:
    explicit LtxSymbolDrawer(QWidget *parent = nullptr);

    void focusSearch();

signals:
    void insertRequested(const QString &latex, const QString &requiredPackage, bool wrapMathIfRequested);
    void closeRequested();

private slots:
    void rebuildSymbolGrid();
    void rebuildSnippetList();
    void onSymbolActivated(QListWidgetItem *item);
    void onSnippetActivated(QListWidgetItem *item);
    void onAddCustomSnippet();
    void onEditCustomSnippet();
    void onDeleteCustomSnippet();

private:
    void setupUi();
    void loadBuiltinData();
    void loadUserSnippets();
    void saveUserSnippets() const;
    void recordRecentSymbol(const QString &latex);

private:
    QLineEdit *m_searchEdit = nullptr;
    QTabWidget *m_tabs = nullptr;

    //******* Symbols tab

    QComboBox *m_categoryCombo = nullptr;
    QCheckBox *m_chkEnsurePkg = nullptr;
    QCheckBox *m_chkWrapMath = nullptr;
    QListWidget *m_symbolGrid = nullptr;

    //******* Snippets tab

    QListWidget *m_snippetList = nullptr;
    QPushButton *m_btnEditSnippet = nullptr;
    QPushButton *m_btnDelSnippet = nullptr;

    QList<LtxSymbolEntry> m_symbols;
    QStringList m_recentSymbols;
    QList<LtxSnippetEntry> m_builtinSnippets;
    QList<LtxSnippetEntry> m_customSnippets;
};

LTX_END_NAMESPACE

#endif // LTXSYMBOLDRAWER_H
