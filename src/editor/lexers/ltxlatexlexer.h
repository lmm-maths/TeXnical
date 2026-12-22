#ifndef LTXLATEXLEXER_H
#define LTXLATEXLEXER_H

#include <Qsci/qscilexercustom.h>

#include <editor/LtxColorScheme>

LTX_NAMESPACE

class LtxLatexLexer : public QsciLexerCustom
{
    Q_OBJECT

public:
    enum Style
    {
        Default = 0,
        Comment = 1,
        Command = 2,
        Sectioning = 3,
        Environment = 4,
        MathDelimiter = 5,
        MathContent = 6,
        MathError = 7,
        Delimiter = 8,
        EscapedChar = 9,
        Verbatim = 10,
        Reference = 11,
        Parameter = 12,
        Dimension = 13,
        Ligature = 14
    };

    explicit LtxLatexLexer(QObject *parent = nullptr);

    const char *language() const override;
    QString description(int style) const override;
    QColor defaultColor(int style) const override;
    QColor defaultPaper(int style) const override;
    QFont defaultFont(int style) const override;

    const char *wordCharacters() const override;
    QStringList autoCompletionWordSeparators() const override;

    void styleText(int start, int end) override;

    void setStyleFileMode(bool enabled);
    void applyColorScheme(const LtxColorScheme &scheme);

private:
    bool m_styleFileMode = false;
    LtxColorScheme m_scheme = LtxColorScheme::forMode(LtxColorScheme::modeFromSettings());
};

LTX_END_NAMESPACE

#endif // LTXLATEXLEXER_H
