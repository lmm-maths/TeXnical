#ifndef LTXPDFPANE_H
#define LTXPDFPANE_H

#include <QPdfDocument>
#include <QWidget>

#include <widgets/LtxPdfView>

class QComboBox;
class QLabel;
class QPushButton;
class QStackedWidget;
class QToolButton;

LTX_NAMESPACE

class LtxPdfPane : public QWidget
{
    Q_OBJECT

public:
    explicit LtxPdfPane(QWidget *parent = nullptr);

    void loadPdf(const QString &pdfPath);
    void clearPdf();

    QString pdfPath() const;
    QString selectedEngine() const;
    LtxPdfView *pdfView() const;

    void setCompiling(bool compiling);
    void setLogsChecked(bool checked);
    void setCompileEnabled(bool enabled);
    void setSelectedEngine(const QString &engine);

signals:
    void recompileRequested();
    void engineChanged(const QString &engine);
    void logsToggled(bool visible);
    void forwardSyncRequested();

private slots:
    void onDocumentStatusChanged(QPdfDocument::Status status);
    void updatePageLabel();

private:
    void setupUi();
    void connectSignals();

private:
    QPushButton *m_btnRecompile;
    QComboBox *m_engineCombo;
    QPushButton *m_btnLogs;
    QPushButton *m_btnSync;
    QToolButton *m_btnZoomOut;
    QToolButton *m_btnFitWidth;
    QToolButton *m_btnZoomIn;
    QLabel *m_pageLabel;

    QStackedWidget *m_stack;
    QLabel *m_emptyLabel;
    LtxPdfView *m_pdfView;
    QPdfDocument *m_document;

    QString m_pdfPath;
    LtxPdfView::PdfViewportAnchor m_pendingAnchor;
    bool m_compileEnabled = false;
    bool m_isCompiling = false;
};

LTX_END_NAMESPACE

#endif // LTXPDFPANE_H
