#ifndef LTXSYNCTEX_H
#define LTXSYNCTEX_H

#include <QRectF>
#include <QString>
#include <QVector>

#include <LtxGlobals>

LTX_NAMESPACE

struct LtxSyncTarget
{
    //! page index (starting at 0)
    int page = 0;
    //! PDF points (<0, 0> is top-left)
    QRectF rect;
};

struct LtxSourceLocation
{
    bool valid = false;
    QString filePath;
    //! line index (starting at 0)
    int line = 0;
    //! column index (starting at 0)
    int column = 0;
};

class LtxSyncTex
{
public:
    static QVector<LtxSyncTarget> forwardSync(const QString &pdfPath, const QString &texFilePath, int line0,
        int column0 = 0);
    static LtxSourceLocation inverseSync(const QString &pdfPath, int page0, qreal pdfX, qreal pdfY);
};

LTX_END_NAMESPACE

#endif // LTXSYNCTEX_H
