#ifndef LTXLEXERFACTORY_H
#define LTXLEXERFACTORY_H

#include <QString>

#include <editor/LtxColorScheme>

class QObject;
class QsciLexer;

LTX_NAMESPACE

class LtxLexerFactory
{
public:
    static QsciLexer *createForFile(const QString &filePath, QObject *parent = nullptr);
    static QsciLexer *createForFile(const QString &filePath, const QString &contentSample,
        QObject *parent = nullptr);
    static bool looksLikeXml(const QString &contentSample);
    static void applyColorScheme(QsciLexer *lexer, const LtxColorScheme &scheme);
};

LTX_END_NAMESPACE

#endif // LTXLEXERFACTORY_H
