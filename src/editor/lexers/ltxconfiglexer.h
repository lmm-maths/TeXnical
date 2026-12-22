#ifndef LTXCONFIGLEXER_H
#define LTXCONFIGLEXER_H

#include <Qsci/qscilexercustom.h>

#include <editor/LtxColorScheme>

LTX_NAMESPACE

class LtxConfigLexer : public QsciLexerCustom
{
    Q_OBJECT

public:
    enum Style
    {
        Default = 0,
        Comment = 1,
        Section = 2,
        Key = 3,
        Operator = 4,
        Value = 5,
        Variable = 6,
        PathSep = 7
    };

    explicit LtxConfigLexer(QObject *parent = nullptr);

    const char *language() const override;
    QString description(int style) const override;
    QColor defaultColor(int style) const override;
    QColor defaultPaper(int style) const override;
    QFont defaultFont(int style) const override;

    void styleText(int start, int end) override;
    void applyColorScheme(const LtxColorScheme &scheme);

private:
    LtxColorScheme m_scheme = LtxColorScheme::forMode(LtxColorScheme::modeFromSettings());
};

LTX_END_NAMESPACE

#endif // LTXCONFIGLEXER_H
