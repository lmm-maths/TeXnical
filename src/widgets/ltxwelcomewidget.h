#ifndef LTXWELCOMEWIDGET_H
#define LTXWELCOMEWIDGET_H

#include <QFrame>

#include <LtxGlobals>

class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QPushButton;

LTX_NAMESPACE

class LtxWelcomeWidget : public QFrame
{
    Q_OBJECT

public:
    explicit LtxWelcomeWidget(QWidget *parent = nullptr);

signals:
    void createProjectRequested();
    void openProjectRequested();
    void directoryDropped(const QString &dirPath);
    void filesDropped(const QStringList &filePaths);

protected:
    void changeEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void setupUi();
    void updateLogo();

private:
    QFrame *m_card;
    QLabel *m_titleLabel;
    QLabel *m_subtitleLabel;
    QPushButton *m_btnNewProject;
    QPushButton *m_btnOpenProject;
    QLabel *m_hintLabel;
};

LTX_END_NAMESPACE

#endif // LTXWELCOMEWIDGET_H
