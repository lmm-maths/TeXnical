#ifndef LTXFIGUREWIZARDDIALOG_H
#define LTXFIGUREWIZARDDIALOG_H

#include <QDialog>
#include <QImage>
#include <QVector>

#include <LtxGlobals>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QProcess;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;
class QTemporaryDir;
class QsciScintilla;

LTX_NAMESPACE

class LtxLatexLexer;

class LtxFigureWizardDialog : public QDialog
{
    Q_OBJECT

public:
    struct SubfigureItem
    {
        QString filePath;
        QString relPath;
        QString width = QStringLiteral("0.48\\textwidth");
        QString caption;
        QString label = QStringLiteral("fig:sub1");
    };

    explicit LtxFigureWizardDialog(const QString &projectDir, const QString &currentDocDir, QWidget *parent = nullptr);
    ~LtxFigureWizardDialog() override;

    QString generatedLatex() const;
    QStringList requiredPackages() const;
    bool shouldAddPackagesToPreamble() const;
    QStringList performCopyToProjectFigures();

private slots:
    void rebuildPreview();
    void compileRealPdfPreview();
    void onBrowseMainImage();
    void onAddSubfigure();
    void onRemoveSubfigure();
    void onCopyCode();

private:
    void setupUi();
    void setupShortcuts();
    void loadImageMetadata(const QString &absPath);
    QString resolveLatexPathForImage(const QString &absPath) const;
    void drawInstantFigurePreview(QPainter &painter, const QRect &bounds) const;

private:
    friend class FigurePreviewCanvas;

    QString m_projectDir;
    QString m_currentDocDir;
    QImage m_previewImage;
    QSize m_naturalImageSize;

    //******* Mode & source

    //! \li figure
    //! \li figure*
    //! \li wrapfigure
    //! \li inline
    //! \li subfigures
    QComboBox *m_floatModeCombo = nullptr;
    QComboBox *m_existingImagesCombo = nullptr;
    QLineEdit *m_imagePathEdit = nullptr;
    QLabel *m_imageInfoLabel = nullptr;
    QCheckBox *m_chkCopyToFigures = nullptr;
    QLineEdit *m_figuresFolderEdit = nullptr;

    //******* Geometry & transform

    QDoubleSpinBox *m_sizeValueSpin = nullptr;
    //! \li width=\\textwidth
    //! \li width=cm
    //! \li height=cm
    //! \li scale=
    QComboBox *m_sizeModeCombo = nullptr;
    QSpinBox *m_angleSpin = nullptr;
    QCheckBox *m_chkKeepAspect = nullptr;
    QCheckBox *m_chkFbox = nullptr;
    QCheckBox *m_chkUseTrim = nullptr;
    QLineEdit *m_trimEdit = nullptr;

    //******* Float & caption

    QCheckBox *m_chkCentering = nullptr;
    QCheckBox *m_chkPlaceH = nullptr;
    QCheckBox *m_chkPlaceT = nullptr;
    QCheckBox *m_chkPlaceB = nullptr;
    QCheckBox *m_chkPlaceP = nullptr;
    QComboBox *m_wrapSideCombo = nullptr;
    QLineEdit *m_wrapWidthEdit = nullptr;
    QLineEdit *m_captionEdit = nullptr;
    QLineEdit *m_shortCaptionEdit = nullptr;
    QComboBox *m_captionPosCombo = nullptr;
    QLineEdit *m_labelEdit = nullptr;

    //******* Subfigures table

    QWidget *m_subfigBox = nullptr;
    QTableWidget *m_subfigTable = nullptr;
    QSpinBox *m_subfigColsSpin = nullptr;

    //******* Previews

    QTabWidget *m_previewTabs = nullptr;
    QWidget *m_instantCanvas = nullptr;
    QLabel *m_pdfPreviewLabel = nullptr;
    QPushButton *m_btnCompilePdf = nullptr;
    QsciScintilla *m_codePreview = nullptr;
    LtxLatexLexer *m_codeLexer = nullptr;
    QLabel *m_pkgHintLabel = nullptr;
    QCheckBox *m_chkAddPackages = nullptr;

    //******* misc

    QString m_cachedLatex;
    QStringList m_cachedPackages;
    QTemporaryDir *m_tempDir = nullptr;
    QProcess *m_previewProc = nullptr;
};

LTX_END_NAMESPACE

#endif // LTXFIGUREWIZARDDIALOG_H
