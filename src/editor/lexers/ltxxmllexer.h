#ifndef LTXXMLLEXER_H
#define LTXXMLLEXER_H

#include <Qsci/qscilexercustom.h>

#include <editor/LtxColorScheme>

LTX_NAMESPACE

class LtxXmlLexer : public QsciLexerCustom
{
    Q_OBJECT

public:
    enum Style
    {
        Default = 0,
        Comment = 1,
        Tag = 2,
        Attribute = 3,
        AttrValue = 4,
        Entity = 5,
        ProcessingInst = 6,
        CData = 7,
        DocType = 8
    };

    explicit LtxXmlLexer(QObject *parent = nullptr);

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

#endif // LTXXMLLEXER_H
