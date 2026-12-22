#ifndef LTXBIBAPIS_H
#define LTXBIBAPIS_H

#include <Qsci/qsciabstractapis.h>

#include <LtxGlobals>

LTX_NAMESPACE

class LtxBibLexer;

class LtxBibApis : public QsciAbstractAPIs
{
    Q_OBJECT

public:
    explicit LtxBibApis(LtxBibLexer *lexer);

    void updateAutoCompletionList(const QStringList &context, QStringList &list) override;
    void autoCompletionSelected(const QString &selection) override;
    QStringList callTips(const QStringList &context, int commas,
        QsciScintilla::CallTipsStyle style, QList<int> &shifts) override;

private:
    enum class CompletionMode
    {
        None,
        EntryType,
        FieldName,
        Macro,
        CrossrefKey
    };

    CompletionMode m_mode = CompletionMode::None;
};

LTX_END_NAMESPACE

#endif // LTXBIBAPIS_H
