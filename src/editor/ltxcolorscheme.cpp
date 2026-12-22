#include <QGuiApplication>
#include <QPalette>
#include <QStyleHints>

#include <editor/LtxColorScheme>

LTX_NAMESPACE

/*!
    \class LtxColorScheme
    \inmodule TeXnical
    \brief The LtxColorScheme class defines syntax highlighting and editor UI
    color palettes and manages their persistence in application settings.

    \sa LtxLexerFactory, LtxEditor
*/

/*!
    Returns the built-in light color scheme preset.
*/
LtxColorScheme LtxColorScheme::lightPreset()
{
    LtxColorScheme s;
    s.styleDefault       = QColor(0x1E, 0x1E, 0x1E);
    s.styleComment       = QColor(0x00, 0x80, 0x00);
    s.styleCommand       = QColor(0x00, 0x5C, 0xC5);
    s.styleSectioning    = QColor(0x7B, 0x1F, 0xA2);
    s.styleEnvironment   = QColor(0x00, 0x79, 0x6B);
    s.styleMathDelimiter = QColor(0xB0, 0x5A, 0x00);
    s.styleMathContent   = QColor(0x0B, 0x6E, 0x4F);
    s.styleMathError     = QColor(0xD3, 0x2F, 0x2F);
    s.styleDelimiter     = QColor(0x79, 0x5E, 0x26);
    s.styleEscapedChar   = QColor(0xA3, 0x15, 0x15);
    s.styleVerbatim      = QColor(0x5D, 0x40, 0x37);
    s.styleVerbatimPaper = QColor(0xF6, 0xF7, 0xF9);
    s.styleReference     = QColor(0x00, 0x66, 0xB8);
    s.styleParameter     = QColor(0x09, 0x86, 0x58);
    s.styleDimension     = QColor(0x09, 0x86, 0x58);
    s.styleLigature      = QColor(0x77, 0x77, 0x77);

    s.paper              = QColor(0xFF, 0xFF, 0xFF);
    s.caret              = QColor(0x1E, 0x1E, 0x1E);
    s.caretLine          = QColor(0xF3, 0xF6, 0xFA);
    s.marginFg           = QColor(0x8A, 0x91, 0x99);
    s.marginBg           = QColor(0xF7, 0xF8, 0xFA);
    s.foldMarginBg       = QColor(0xF7, 0xF8, 0xFA);
    s.indentGuide        = QColor(0xD8, 0xDC, 0xE0);
    s.selectionFg        = QColor(0x1E, 0x1E, 0x1E);
    s.selectionBg        = QColor(0xAD, 0xD6, 0xFF);
    s.matchedBraceFg     = QColor(0x00, 0x00, 0x00);
    s.matchedBraceBg     = QColor(0xD6, 0xEB, 0xFF);
    return s;
}

/*!
    Returns the built-in dark color scheme preset.
*/
LtxColorScheme LtxColorScheme::darkPreset()
{
    LtxColorScheme s;
    s.styleDefault       = QColor(0xD4, 0xD4, 0xD4);
    s.styleComment       = QColor(0x6A, 0x99, 0x55);
    s.styleCommand       = QColor(0x56, 0x9C, 0xD6);
    s.styleSectioning    = QColor(0xC5, 0x86, 0xC0);
    s.styleEnvironment   = QColor(0x4E, 0xC9, 0xB0);
    s.styleMathDelimiter = QColor(0xDC, 0xDC, 0xAA);
    s.styleMathContent   = QColor(0x9C, 0xDC, 0xFE);
    s.styleMathError     = QColor(0xF4, 0x47, 0x47);
    s.styleDelimiter     = QColor(0xE5, 0xC0, 0x7B);
    s.styleEscapedChar   = QColor(0xD7, 0xBA, 0x7D);
    s.styleVerbatim      = QColor(0xCE, 0x91, 0x78);
    s.styleVerbatimPaper = QColor(0x25, 0x26, 0x29);
    s.styleReference     = QColor(0x4F, 0xC1, 0xFF);
    s.styleParameter     = QColor(0xB5, 0xCE, 0xA8);
    s.styleDimension     = QColor(0xB5, 0xCE, 0xA8);
    s.styleLigature      = QColor(0x80, 0x80, 0x80);

    s.paper              = QColor(0x1E, 0x1F, 0x22);
    s.caret              = QColor(0xEA, 0xEA, 0xEA);
    s.caretLine          = QColor(0x2B, 0x2D, 0x30);
    s.marginFg           = QColor(0x6E, 0x76, 0x81);
    s.marginBg           = QColor(0x1E, 0x1F, 0x22);
    s.foldMarginBg       = QColor(0x1E, 0x1F, 0x22);
    s.indentGuide        = QColor(0x38, 0x3A, 0x40);
    s.selectionFg        = QColor(0xFF, 0xFF, 0xFF);
    s.selectionBg        = QColor(0x26, 0x4F, 0x78);
    s.matchedBraceFg     = QColor(0xFF, 0xFF, 0xFF);
    s.matchedBraceBg     = QColor(0x3B, 0x51, 0x4D);
    return s;
}

/*!
    Returns \c true if the operating system currently uses a dark color scheme;
    otherwise returns \c false.

    On Qt 6.5 and later, QStyleHints::colorScheme() is queried first, falling
    back to the window palette lightness if the system scheme is unknown.
*/
bool LtxColorScheme::isSystemDark()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const Qt::ColorScheme cs = QGuiApplication::styleHints()->colorScheme();
    if (cs == Qt::ColorScheme::Dark) {
        return true;
    }

    if (cs == Qt::ColorScheme::Light) {
        return false;
    }
#endif

    return QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
}

/*!
    Returns the preset color scheme corresponding to \a mode, resolving
    \c System via isSystemDark().
*/
LtxColorScheme LtxColorScheme::forMode(ThemeMode mode)
{
    if (mode == Dark) {
        return darkPreset();
    }

    if (mode == Light) {
        return lightPreset();
    }

    return isSystemDark() ? darkPreset() : lightPreset();
}

/*!
    Returns the active color scheme resolved from application settings,
    overlaying persisted custom colors when useCustomFromSettings() is \c true.
*/
LtxColorScheme LtxColorScheme::effectiveScheme()
{
    LtxColorScheme s = forMode(modeFromSettings());

    if (useCustomFromSettings()) {
        s.readFromSettings();
    }

    return s;
}

/*!
    Returns the theme mode stored under \c View/Theme, defaulting to \c System.
*/
LtxColorScheme::ThemeMode LtxColorScheme::modeFromSettings()
{
    DEF_SETTINGS;
    const QString v = GET_SETTINGS_WITH("View/Theme", QString, QStringLiteral("system"));
    if (v == QStringLiteral("light")) {
        return Light;
    }

    if (v == QStringLiteral("dark")) {
        return Dark;
    }

    return System;
}

/*!
    Persists \a mode under \c View/Theme in application settings.
*/
void LtxColorScheme::saveModeToSettings(ThemeMode mode)
{
    DEF_SETTINGS;
    QString v = QStringLiteral("system");
    if (mode == Light) {
        v = QStringLiteral("light");
    } else if (mode == Dark) {
        v = QStringLiteral("dark");
    }

    SET_SETTINGS("View/Theme", v);
}

/*!
    Returns \c true if custom color overrides are enabled in
    \c ColorScheme/UseCustom; otherwise returns \c false.
*/
bool LtxColorScheme::useCustomFromSettings()
{
    DEF_SETTINGS;
    return GET_SETTINGS_WITH("ColorScheme/UseCustom", bool, false);
}

/*!
    Persists whether custom color overrides are enabled in
    \c ColorScheme/UseCustom to \a enabled.
*/
void LtxColorScheme::setUseCustomInSettings(bool enabled)
{
    DEF_SETTINGS;
    SET_SETTINGS("ColorScheme/UseCustom", enabled);
}

/*!
    Writes all syntax and editor color fields to application settings under the
    group \a groupPrefix.
*/
void LtxColorScheme::writeToSettings(const QString &groupPrefix) const
{
    DEF_SETTINGS;
    settings.beginGroup(groupPrefix);
    settings.setValue("Default", styleDefault);
    settings.setValue("Comment", styleComment);
    settings.setValue("Command", styleCommand);
    settings.setValue("Sectioning", styleSectioning);
    settings.setValue("Environment", styleEnvironment);
    settings.setValue("MathDelimiter", styleMathDelimiter);
    settings.setValue("MathContent", styleMathContent);
    settings.setValue("MathError", styleMathError);
    settings.setValue("Delimiter", styleDelimiter);
    settings.setValue("EscapedChar", styleEscapedChar);
    settings.setValue("Verbatim", styleVerbatim);
    settings.setValue("VerbatimPaper", styleVerbatimPaper);
    settings.setValue("Reference", styleReference);
    settings.setValue("Parameter", styleParameter);
    settings.setValue("Dimension", styleDimension);
    settings.setValue("Ligature", styleLigature);
    settings.setValue("Paper", paper);
    settings.setValue("Caret", caret);
    settings.setValue("CaretLine", caretLine);
    settings.setValue("MarginFg", marginFg);
    settings.setValue("MarginBg", marginBg);
    settings.setValue("FoldMarginBg", foldMarginBg);
    settings.setValue("IndentGuide", indentGuide);
    settings.setValue("SelectionFg", selectionFg);
    settings.setValue("SelectionBg", selectionBg);
    settings.setValue("MatchedBraceFg", matchedBraceFg);
    settings.setValue("MatchedBraceBg", matchedBraceBg);
    settings.endGroup();
}

/*!
    Reads syntax and editor color overrides from application settings under the
    group \a groupPrefix, leaving fields unchanged if a key is absent or cannot
    be converted to QColor.
*/
void LtxColorScheme::readFromSettings(const QString &groupPrefix)
{
    DEF_SETTINGS;
    settings.beginGroup(groupPrefix);
    auto load = [&settings](const char *key, QColor &target) {
        const QVariant val = settings.value(key);
        if (val.canConvert<QColor>()) {
            target = val.value<QColor>();
        }
    };

    load("Default", styleDefault);
    load("Comment", styleComment);
    load("Command", styleCommand);
    load("Sectioning", styleSectioning);
    load("Environment", styleEnvironment);
    load("MathDelimiter", styleMathDelimiter);
    load("MathContent", styleMathContent);
    load("MathError", styleMathError);
    load("Delimiter", styleDelimiter);
    load("EscapedChar", styleEscapedChar);
    load("Verbatim", styleVerbatim);
    load("VerbatimPaper", styleVerbatimPaper);
    load("Reference", styleReference);
    load("Parameter", styleParameter);
    load("Dimension", styleDimension);
    load("Ligature", styleLigature);
    load("Paper", paper);
    load("Caret", caret);
    load("CaretLine", caretLine);
    load("MarginFg", marginFg);
    load("MarginBg", marginBg);
    load("FoldMarginBg", foldMarginBg);
    load("IndentGuide", indentGuide);
    load("SelectionFg", selectionFg);
    load("SelectionBg", selectionBg);
    load("MatchedBraceFg", matchedBraceFg);
    load("MatchedBraceBg", matchedBraceBg);
    settings.endGroup();
}

LTX_END_NAMESPACE
