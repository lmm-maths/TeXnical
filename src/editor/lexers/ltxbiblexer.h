#ifndef LTXBIBLEXER_H
#define LTXBIBLEXER_H

#include <Qsci/qscilexercustom.h>

#include <editor/LtxColorScheme>

LTX_NAMESPACE

class LtxBibLexer : public QsciLexerCustom
{
    Q_OBJECT

public:
    enum Style
    {
        Default = 0,
        Comment = 1,
        EntryType = 2,
        CiteKey = 3,
        FieldName = 4,
        Operator = 5,
        Delimiter = 6,
        String = 7,
        Number = 8,
        Macro = 9,
        LatexCommand = 10
    };

    explicit LtxBibLexer(QObject *parent = nullptr);

    const char *language() const override;
    QString description(int style) const override;
    QColor defaultColor(int style) const override;
    QColor defaultPaper(int style) const override;
    QFont defaultFont(int style) const override;

    const char *wordCharacters() const override;
    QStringList autoCompletionWordSeparators() const override;

    void styleText(int start, int end) override;
    void applyColorScheme(const LtxColorScheme &scheme);

private:
    LtxColorScheme m_scheme = LtxColorScheme::forMode(LtxColorScheme::modeFromSettings());
};

LTX_END_NAMESPACE

#endif // LTXBIBLEXER_H
