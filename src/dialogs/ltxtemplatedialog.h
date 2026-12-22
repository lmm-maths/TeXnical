#ifndef LTXTEMPLATEDIALOG_H
#define LTXTEMPLATEDIALOG_H

#include <QDialog>
#include <QList>
#include <QStringList>

#include <LtxGlobals>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QProcess;
class QPushButton;
class QTabWidget;
class QTemporaryDir;
class QsciScintilla;

LTX_NAMESPACE

class LtxLatexLexer;

struct LtxTemplateInfo
{
    QString id;
    QString name;
    QString category;
    //! empty (for blank doc)
    QString qrcOrFilePath;
    QString documentClass;
    QString engine = QStringLiteral("pdfLaTeX");
    QString description;
    bool isUserTemplate = false;
};

class LtxTemplateDialog : public QDialog
{
    Q_OBJECT

public:
    enum class Mode
    {
        NewProject,
        NewFileInProject
    };

    explicit LtxTemplateDialog(Mode mode, const QString &activeProjectDir = QString(), QWidget *parent = nullptr);
    ~LtxTemplateDialog() override;

    QString createdProjectDir() const;
    QString createdFilePath() const;
    QString recommendedEngine() const;
    bool initGitRequested() const;
    bool copyIncludeRequested() const;

private slots:
    void rebuildTemplateList();
    void onTemplateSelected(QListWidgetItem *current);
    void validateInputs();
    void compileRealPdfPreview();
    void onBrowseParentOrSubdir();
    void onSaveAsUserTemplate();
    void onAcceptClicked();

private:
    void setupUi();
    void setupShortcuts();
    void loadCatalog();
    QString readTemplateContent(const LtxTemplateInfo &info) const;
    QString nextAvailableFileName(const QString &dirPath) const;

private:
    Mode m_mode;
    QString m_activeProjectDir;
    QList<LtxTemplateInfo> m_templates;

    //******* Gallery browser

    QLineEdit *m_searchEdit = nullptr;
    QListWidget *m_categoryList = nullptr;
    QListWidget *m_templateList = nullptr;
    QLabel *m_metaHeaderLabel = nullptr;
    QLabel *m_metaDescLabel = nullptr;

    //******* Previews

    QTabWidget *m_previewTabs = nullptr;
    QsciScintilla *m_codePreview = nullptr;
    LtxLatexLexer *m_codeLexer = nullptr;
    QLabel *m_pdfPreviewLabel = nullptr;
    QPushButton *m_btnCompilePdf = nullptr;

    //******* Destination controls

    //! parent dir (new proj) or subfolder (new file in proj)
    QLineEdit *m_baseDirEdit = nullptr;
    //! used in new file in proj
    QComboBox *m_subDirCombo = nullptr;
    //! used in new proj
    QLineEdit *m_projectNameEdit = nullptr;
    QLineEdit *m_fileNameEdit = nullptr;
    QLabel *m_resolvedPathLabel = nullptr;
    QLabel *m_validationLabel = nullptr;

    QCheckBox *m_chkCreateFiguresDir = nullptr;
    QCheckBox *m_chkInitGit = nullptr;
    QCheckBox *m_chkCopyInclude = nullptr;
    QPushButton *m_btnCreate = nullptr;

    QString m_currentContent;
    QString m_createdProjectDir;
    QString m_createdFilePath;
    QString m_selectedEngine = QStringLiteral("pdfLaTeX");

    QTemporaryDir *m_tempDir = nullptr;
    QProcess *m_previewProc = nullptr;
};

LTX_END_NAMESPACE

#endif // LTXTEMPLATEDIALOG_H
