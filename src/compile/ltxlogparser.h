#ifndef LTXLOGPARSER_H
#define LTXLOGPARSER_H

#include <QList>
#include <QString>
#include <QStringList>

#include <widgets/LtxLogDrawer>

LTX_NAMESPACE

class LtxLogParser
{
public:
    static QList<LtxLogEntry> parseFile(const QString &logPath, const QString &projectDir);
    static QList<LtxLogEntry> parseContent(const QByteArray &rawBytes, const QString &projectDir);
    static QStringList extractMissingFiles(const QByteArray &rawBytes);
};

LTX_END_NAMESPACE

#endif // LTXLOGPARSER_H
