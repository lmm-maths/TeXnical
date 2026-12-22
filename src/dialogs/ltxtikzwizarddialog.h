#ifndef LTXTIKZWIZARDDIALOG_H
#define LTXTIKZWIZARDDIALOG_H

#include <QDialog>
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
class QStackedWidget;
class QTabWidget;
class QTableWidget;
class QTemporaryDir;
class QsciScintilla;

LTX_NAMESPACE

class LtxLatexLexer;

class LtxTikzWizardDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LtxTikzWizardDialog(QWidget *parent = nullptr);
    ~LtxTikzWizardDialog() override;

    QString generatedLatex() const;
    QStringList requiredPackages() const;
    bool shouldAddPackagesToPreamble() const;

    //******* Canvas interaction helpers

    void drawInstantPreview(QPainter &painter, const QRect &bounds) const;
    void handleCanvasPress(const QPoint &pos, const QRect &bounds, Qt::KeyboardModifiers mods);
    void handleCanvasMove(const QPoint &pos, const QRect &bounds);
    void handleCanvasRelease();
    void handleCanvasDoubleClick(const QPoint &pos, const QRect &bounds);

private slots:
    void rebuildPreview();
    void compileRealPdfPreview();
    void onModeChanged(int idx);
    void onAddTikzNode();
    void onRemoveTikzNode();
    void onAddTikzEdge();
    void onRemoveTikzEdge();
    void onLoadTikzTemplate(int idx);
    void onAddPlotSeries();
    void onRemovePlotSeries();
    void onMatrixDimChanged();
    void onCopyCode();

private:
    void setupUi();
    void setupShortcuts();
    QWidget *buildDiagramModePage();
    QWidget *buildPlotModePage();
    QWidget *buildMatrixModePage();

    QString generateDiagramLatex(QSet<QString> &pkgs) const;
    QString generatePlotLatex(QSet<QString> &pkgs) const;
    QString generateMatrixLatex(QSet<QString> &pkgs) const;

    void drawDiagramCanvas(QPainter &painter, const QRect &bounds) const;
    void drawPlotCanvas(QPainter &painter, const QRect &bounds) const;
    void drawMatrixCanvas(QPainter &painter, const QRect &bounds) const;

    QPointF diagramToCanvas(double x, double y, const QRect &bounds) const;
    QPointF canvasToDiagram(const QPoint &pt, const QRect &bounds) const;
    int hitTestDiagramNode(const QPoint &pt, const QRect &bounds) const;

private:
    QComboBox *m_modeCombo = nullptr;
    QStackedWidget *m_modeStack = nullptr;

    //******* Interactive TikZ Diagram mode

    QComboBox *m_tikzTemplateCombo = nullptr;
    QDoubleSpinBox *m_tikzScaleSpin = nullptr;
    QComboBox *m_tikzArrowCombo = nullptr;
    QCheckBox *m_tikzWrapFigure = nullptr;
    QLineEdit *m_tikzCaptionEdit = nullptr;
    QLineEdit *m_tikzLabelEdit = nullptr;
    QTableWidget *m_nodesTable = nullptr;
    QTableWidget *m_edgesTable = nullptr;
    int m_draggingNodeRow = -1;
    int m_connectFromRow = -1;

    //******* PGFPlots 2D Plot mode

    QLineEdit *m_plotTitleEdit = nullptr;
    QLineEdit *m_plotXLabelEdit = nullptr;
    QLineEdit *m_plotYLabelEdit = nullptr;
    QDoubleSpinBox *m_plotXMinSpin = nullptr;
    QDoubleSpinBox *m_plotXMaxSpin = nullptr;
    QDoubleSpinBox *m_plotYMinSpin = nullptr;
    QDoubleSpinBox *m_plotYMaxSpin = nullptr;
    QCheckBox *m_chkPlotAutoY = nullptr;
    QComboBox *m_plotGridCombo = nullptr;
    QComboBox *m_plotLegendPosCombo = nullptr;
    QComboBox *m_plotAxisLinesCombo = nullptr;
    QLineEdit *m_plotWidthEdit = nullptr;
    QLineEdit *m_plotHeightEdit = nullptr;
    QTableWidget *m_seriesTable = nullptr;

    //******* Math Matrix / Cases mode

    QComboBox *m_matrixEnvCombo = nullptr;
    QComboBox *m_matrixWrapCombo = nullptr;
    QSpinBox *m_matrixRowsSpin = nullptr;
    QSpinBox *m_matrixColsSpin = nullptr;
    QTableWidget *m_matrixGrid = nullptr;

    //******* Previews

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

#endif // LTXTIKZWIZARDDIALOG_H
