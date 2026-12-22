#ifndef LTXLSRLEXER_H
#define LTXLSRLEXER_H

#include <Qsci/qscilexercustom.h>

#include <editor/LtxColorScheme>

LTX_NAMESPACE

class LtxLsRLexer : public QsciLexerCustom
{
    Q_OBJECT

public:
    enum Style
    {
        Default = 0,
        Comment = 1,
        DirHeader = 2
    };

    explicit LtxLsRLexer(QObject *parent = nullptr);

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

#endif // LTXLSRLEXER_H
