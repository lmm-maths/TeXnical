#ifndef LTXSTATUSBAR_H
#define LTXSTATUSBAR_H

#include <QStatusBar>

#include <LtxGlobals>

class QLabel;
class QToolButton;

LTX_NAMESPACE

class LtxStatusBar : public QStatusBar
{
    Q_OBJECT

public:
    explicit LtxStatusBar(QWidget *parent = nullptr);

    void setSidebarChecked(bool checked);
    void setBuildStatus(const QString &status);
    void setWordCount(int words);
    void setCursorPosition(int line, int column);
    void setReadOnly(bool readOnly);
    void clearEditorInfo();

signals:
    void sidebarToggled(bool visible);

private:
    void setupUi();

private:
    QToolButton *m_btnSidebar;
    QLabel *m_statusLabel;
    QLabel *m_readOnlyLabel;
    QLabel *m_wordCountLabel;
    QLabel *m_cursorLabel;
    QLabel *m_encodingLabel;
};

LTX_END_NAMESPACE

#endif // LTXSTATUSBAR_H
