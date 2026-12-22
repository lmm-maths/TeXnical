#ifndef LTXTABLEWIZARDDIALOG_H
#define LTXTABLEWIZARDDIALOG_H

#include <QDialog>
#include <QVector>

#include <LtxGlobals>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProcess;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTabWidget;
class QTableWidget;
class QTemporaryDir;
class QsciScintilla;

LTX_NAMESPACE

class LtxLatexLexer;

class LtxTableWizardDialog : public QDialog
{
    Q_OBJECT

public:
    struct ColumnSpec
    {
        //! \li \c l
        //! \li \c c
        //! \li \c r
        //! \li \c p
        //! \li \c m
        //! \li \c X
        //! \li \c S
        QString align = QStringLiteral("l");
        QString width = QStringLiteral("2.5cm");
        bool leftBorder = false;
        bool rightBorder = false;
    };

    struct MergeSpan
    {
        int row = 0;
        int col = 0;
        int colSpan = 1;
        QString align = QStringLiteral("c");
    };

    explicit LtxTableWizardDialog(QWidget *parent = nullptr);
    ~LtxTableWizardDialog() override;

    QString generatedLatex() const;
    QStringList requiredPackages() const;
    bool shouldAddPackagesToPreamble() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void rebuildPreview();
    void compileRealPdfPreview();
    void onDimensionsChanged();
    void onCurrentCellChanged(int row, int col);
    void onColumnSpecEdited();
    void onPasteFromClipboard();
    void onWrapSelection(const QString &prefix, const QString &suffix);
    void onMergeOrSplitSelection();
    void onToggleRowRuleAfter();
    void onInsertRowBelow();
    void onInsertColRight();
    void onRemoveRow();
    void onRemoveCol();
    void onCopyCode();

private:
    void setupUi();
    void setupShortcuts();
    void applyColumnControlsFromSpec(int col);
    QString buildColumnFormatString() const;
    QString escapeOrKeepCellText(const QString &raw) const;
    void drawInstantTablePreview(QPainter &painter, const QRect &bounds) const;

private:
    friend class TablePreviewCanvas;

    QTableWidget *m_grid = nullptr;
    QVector<ColumnSpec> m_colSpecs;
    QVector<MergeSpan> m_merges;
    QVector<bool> m_rowRulesAfter;

    //******* Table-wide controls

    QSpinBox *m_rowsSpin = nullptr;
    QSpinBox *m_colsSpin = nullptr;
    QComboBox *m_envCombo = nullptr;
    QComboBox *m_ruleStyleCombo = nullptr;
    QCheckBox *m_chkBoldHeader = nullptr;
    QCheckBox *m_chkEscapeSpecials = nullptr;
    QCheckBox *m_chkWrapFloat = nullptr;
    QCheckBox *m_chkStarFloat = nullptr;
    QCheckBox *m_chkCentering = nullptr;
    QCheckBox *m_chkResizeToTextWidth = nullptr;
    QComboBox *m_fontSizeCombo = nullptr;
    QComboBox *m_captionPosCombo = nullptr;
    QLineEdit *m_captionEdit = nullptr;
    QLineEdit *m_labelEdit = nullptr;
    QLineEdit *m_tabularxWidthEdit = nullptr;
    QLineEdit *m_arrayStretchEdit = nullptr;
    QCheckBox *m_chkPlaceH = nullptr;
    QCheckBox *m_chkPlaceT = nullptr;
    QCheckBox *m_chkPlaceB = nullptr;
    QCheckBox *m_chkPlaceP = nullptr;

    //******* Active column controls

    QLabel *m_activeColLabel = nullptr;
    QComboBox *m_colAlignCombo = nullptr;
    QLineEdit *m_colWidthEdit = nullptr;
    QCheckBox *m_chkColLeftBar = nullptr;
    QCheckBox *m_chkColRightBar = nullptr;

    //******* Previews & output

    QTabWidget *m_previewTabs = nullptr;
    QWidget *m_instantCanvas = nullptr;
    QLabel *m_pdfPreviewLabel = nullptr;
    QPushButton *m_btnCompilePdf = nullptr;
    QsciScintilla *m_codePreview = nullptr;
    LtxLatexLexer *m_codeLexer = nullptr;
    QLabel *m_pkgHintLabel = nullptr;
    QCheckBox *m_chkAddPackages = nullptr;

    QString m_cachedLatex;
    QStringList m_cachedPackages;
    QTemporaryDir *m_tempDir = nullptr;
    QProcess *m_previewProc = nullptr;
};

LTX_END_NAMESPACE

#endif // LTXTABLEWIZARDDIALOG_H
