#ifndef LTXFILEMODEL_H
#define LTXFILEMODEL_H

#include <QFileSystemModel>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxFileModel : public QFileSystemModel
{
    Q_OBJECT

public:
    explicit LtxFileModel(QObject *parent = nullptr);

    void setMainTexFile(const QString &filePath);
    const QString &mainTexFile() const;

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

private:
    QString m_mainTexFile;
};

LTX_END_NAMESPACE

#endif // LTXFILEMODEL_H