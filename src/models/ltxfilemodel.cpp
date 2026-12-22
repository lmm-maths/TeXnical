#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QPalette>

#include <models/LtxFileModel>

LTX_NAMESPACE

/*!
    \class LtxFileModel
    \inmodule TeXnical
    \brief Extends QFileSystemModel to highlight the project's main TeX file.

    LtxFileModel watches the file system, resolves symbolic links, and renders
    the configured main TeX file in a bold font using the application palette's
    link color.
*/

/*!
    Constructs an LtxFileModel with the given \a parent.

    Enables file system watching, symlink resolution, and editable operations.
*/
LtxFileModel::LtxFileModel(QObject *parent)
    : QFileSystemModel(parent)
{
    setObjectName("fileModel");
    setOption(QFileSystemModel::DontWatchForChanges, false);
    setOption(QFileSystemModel::DontResolveSymlinks, false);
    setOption(QFileSystemModel::DontUseCustomDirectoryIcons, false);
    setReadOnly(false);
    setResolveSymlinks(true);
}

/*!
    Sets the main TeX file to \a filePath and emits \c dataChanged() for both
    the previously highlighted entry and the newly highlighted entry.
*/
void LtxFileModel::setMainTexFile(const QString &filePath)
{
    const QString absPath = filePath.isEmpty() ? QString() : QFileInfo(filePath).absoluteFilePath();
    if (m_mainTexFile == absPath) {
        return;
    }

    const QString oldPath = m_mainTexFile;
    m_mainTexFile = absPath;

    if (!oldPath.isEmpty()) {
        const QModelIndex oldIdx = index(oldPath);
        if (oldIdx.isValid()) {
            emit dataChanged(oldIdx, oldIdx, {Qt::FontRole, Qt::ForegroundRole});
        }
    }

    if (!m_mainTexFile.isEmpty()) {
        const QModelIndex newIdx = index(m_mainTexFile);
        if (newIdx.isValid()) {
            emit dataChanged(newIdx, newIdx, {Qt::FontRole, Qt::ForegroundRole});
        }
    }
}

/*!
    Returns the absolute path of the currently designated main TeX file, or an
    empty string if none is set.
*/
const QString &LtxFileModel::mainTexFile() const
{
    return m_mainTexFile;
}

/*!
    \reimp
*/
QVariant LtxFileModel::data(const QModelIndex &index, int role) const
{
    if (!m_mainTexFile.isEmpty() && index.isValid() && filePath(index) == m_mainTexFile) {
        if (role == Qt::FontRole) {
            QFont f = QFileSystemModel::data(index, role).value<QFont>();
            f.setBold(true);
            return f;
        }
        if (role == Qt::ForegroundRole) {
            return QGuiApplication::palette().link();
        }
    }

    return QFileSystemModel::data(index, role);
}

LTX_END_NAMESPACE