#ifndef LTXCWLAPIS_H
#define LTXCWLAPIS_H

#include <Qsci/qsciabstractapis.h>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxLatexLexer;
class LtxProjectIndexer;

class LtxCwlApis : public QsciAbstractAPIs
{
    Q_OBJECT

public:
    explicit LtxCwlApis(LtxLatexLexer *lexer);

public:
    void setProjectIndexer(LtxProjectIndexer *indexer);
    void updateAutoCompletionList(const QStringList &context, QStringList &list) override;
    void autoCompletionSelected(const QString &selection) override;
    QStringList callTips(const QStringList &context, int commas,
        QsciScintilla::CallTipsStyle style, QList<int> &shifts) override;

private:
    enum class CompletionMode
    {
        Command,
        Environment,
        Label,
        Citation
    };

    CompletionMode m_completionMode = CompletionMode::Command;
    LtxProjectIndexer *m_projectIndexer = nullptr;
};

LTX_END_NAMESPACE

#endif // LTXCWLAPIS_H
