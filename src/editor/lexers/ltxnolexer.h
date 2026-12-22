#ifndef LTXNOLEXER_H
#define LTXNOLEXER_H

#include <Qsci/qscilexercustom.h>

#include <editor/LtxColorScheme>

LTX_NAMESPACE

class LtxNoLexer : public QsciLexerCustom
{
    Q_OBJECT

public:
    explicit LtxNoLexer(QObject *parent = nullptr);

    const char *language() const override;
    QString description(int style) const override;
    QColor defaultColor(int style) const override;
    QColor defaultPaper(int style) const override;

    void styleText(int start, int end) override;
    void applyColorScheme(const LtxColorScheme &scheme);

private:
    LtxColorScheme m_scheme = LtxColorScheme::forMode(LtxColorScheme::modeFromSettings());
};

LTX_END_NAMESPACE

#endif // LTXNOLEXER_H
