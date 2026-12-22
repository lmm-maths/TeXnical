#ifndef LTXAPPLICATION_H
#define LTXAPPLICATION_H

#include <QApplication>
#include <QStringList>

#include <LtxGlobals>

class QEvent;

LTX_NAMESPACE

class LtxSingleApplication;

class LtxApplication : public QApplication
{
    Q_OBJECT

public:
    enum Mode
    {
        User = 1 << 0,
        System = 1 << 1,
        SecondaryNotification = 1 << 2,
        ExcludeAppVersion = 1 << 3,
        ExcludeAppPath = 1 << 4
    };
    Q_ENUM(Mode)
    Q_DECLARE_FLAGS(Options, Mode)
    Q_FLAG(Options)

    enum SendMode
    {
        NonBlocking,
        BlockUntilPrimaryExit
    };

public:
    explicit LtxApplication(int &argc, char *argv[], bool allowSecondary = false, Options options = User,
        int timeout = 1000, const QString &userData = {});
    ~LtxApplication() override;

public:
    bool isPrimary() const;
    bool isSecondary() const;

public:
    quint32 instanceId() const;
    qint64 primaryPid() const;
    QString primaryUser() const;
    QString currentUser() const;
    QStringList userData() const;
    QStringList takePendingOpenFiles();

public:
    bool sendMessage(QString message, int timeout = 100, SendMode sendMode = NonBlocking);
    bool sendMessage(const QByteArray &message, int timeout = 100, SendMode sendMode = NonBlocking);

signals:
    void instanceStarted();
    void messageReceived(qint32 instanceId, QByteArray message);
    void fileOpenRequested(const QString &filePath);

protected:
    bool event(QEvent *event) override;

private:
    void abortSafely();

private:
    LtxSingleApplication *m_app;
    QStringList m_pendingOpenFiles;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(LtxApplication::Options)

LTX_END_NAMESPACE

#endif // LTXAPPLICATION_H
