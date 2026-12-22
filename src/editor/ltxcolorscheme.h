#ifndef LTXCOLORSCHEME_H
#define LTXCOLORSCHEME_H

#include <QColor>
#include <QString>

#include <LtxGlobals>

LTX_NAMESPACE

struct LtxColorScheme
{
    enum ThemeMode
    {
        System = 0,
        Light = 1,
        Dark = 2
    };

    //! Syntax styles based on LaTeX lexer
    QColor styleDefault;
    QColor styleComment;
    QColor styleCommand;
    QColor styleSectioning;
    QColor styleEnvironment;
    QColor styleMathDelimiter;
    QColor styleMathContent;
    QColor styleMathError;
    QColor styleDelimiter;
    QColor styleEscapedChar;
    QColor styleVerbatim;
    QColor styleVerbatimPaper;
    QColor styleReference;
    QColor styleParameter;
    QColor styleDimension;
    QColor styleLigature;

    //! Editor chrome
    QColor paper;
    QColor caret;
    QColor caretLine;
    QColor marginFg;
    QColor marginBg;
    QColor foldMarginBg;
    QColor indentGuide;
    QColor selectionFg;
    QColor selectionBg;
    QColor matchedBraceFg;
    QColor matchedBraceBg;

    static LtxColorScheme lightPreset();
    static LtxColorScheme darkPreset();
    static LtxColorScheme forMode(ThemeMode mode);
    static LtxColorScheme effectiveScheme();
    static ThemeMode modeFromSettings();
    static void saveModeToSettings(ThemeMode mode);
    static bool useCustomFromSettings();
    static void setUseCustomInSettings(bool enabled);
    static bool isSystemDark();

    void writeToSettings(const QString &groupPrefix = QStringLiteral("ColorScheme/Custom")) const;
    void readFromSettings(const QString &groupPrefix = QStringLiteral("ColorScheme/Custom"));
};

LTX_END_NAMESPACE

#endif // LTXCOLORSCHEME_H
