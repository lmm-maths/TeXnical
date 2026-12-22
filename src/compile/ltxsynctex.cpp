#include <QFileInfo>

#include <synctex_parser.h>

#include <compile/LtxSyncTex>

LTX_NAMESPACE

/*!
    \class LtxSyncTex
    \inmodule TeXnical
    \brief Provides forward and inverse SyncTeX lookups between source and PDF.

    LtxSyncTex wraps the standalone \c synctex_parser C API to map between
    0-based source editor coordinates and PDF page coordinates in PDF points.

    \sa LtxCompiler
*/

/*!
    Performs a forward SyncTeX query from \a texFilePath at the 0-based
    \a line0 and \a column0 positions against the SyncTeX data associated with
    \a pdfPath.

    Returns a vector of LtxSyncTarget entries containing 0-based page indices
    and bounding rectangles in PDF points with an upper-left origin. Returns an
    empty vector if either path is empty, no SyncTeX scanner can be created, or
    no matching nodes are found.

    \sa inverseSync()
*/
QVector<LtxSyncTarget> LtxSyncTex::forwardSync(const QString &pdfPath,
    const QString &texFilePath, int line0, int column0)
{
    QVector<LtxSyncTarget> results;
    if (pdfPath.isEmpty() || texFilePath.isEmpty()) {
        return results;
    }

    const QByteArray pdfUtf8 = QFileInfo(pdfPath).absoluteFilePath().toUtf8();
    synctex_scanner_p scanner = synctex_scanner_new_with_output_file(pdfUtf8.constData(), nullptr, 1);
    if (!scanner) {
        return results;
    }

    const QByteArray texUtf8 = QFileInfo(texFilePath).absoluteFilePath().toUtf8();
    const int line1 = qMax(1, line0 + 1);
    const int col1 = qMax(0, column0);

    if (synctex_display_query(scanner, texUtf8.constData(), line1, col1, 0) > 0) {
        synctex_node_p node = nullptr;
        while ((node = synctex_scanner_next_result(scanner)) != nullptr) {
            const int page1 = synctex_node_page(node);
            if (page1 <= 0) {
                continue;
            }

            const qreal x = synctex_node_box_visible_h(node);
            const qreal y = synctex_node_box_visible_v(node);
            const qreal w = synctex_node_box_visible_width(node);
            const qreal h = synctex_node_box_visible_height(node);
            const qreal d = synctex_node_box_visible_depth(node);

            LtxSyncTarget target;
            target.page = page1 - 1;
            target.rect = QRectF(x, y - h, qMax<qreal>(w, 8.0), qMax<qreal>(h + d, 10.0));
            results.append(target);
        }
    }

    synctex_scanner_free(scanner);
    return results;
}

/*!
    Performs an inverse SyncTeX query for the PDF position (\a pdfX, \a pdfY)
    on the 0-based page \a page0 of \a pdfPath.

    Returns a populated LtxSourceLocation with an absolute file path and
    0-based line and column numbers if a match is found; otherwise returns a
    default-constructed location with \c valid set to \c false.

    \sa forwardSync()
*/
LtxSourceLocation LtxSyncTex::inverseSync(const QString &pdfPath, int page0, qreal pdfX, qreal pdfY)
{
    LtxSourceLocation loc;
    if (pdfPath.isEmpty() || page0 < 0) {
        return loc;
    }

    const QByteArray pdfUtf8 = QFileInfo(pdfPath).absoluteFilePath().toUtf8();
    synctex_scanner_p scanner = synctex_scanner_new_with_output_file(pdfUtf8.constData(), nullptr, 1);
    if (!scanner) {
        return loc;
    }

    if (synctex_edit_query(scanner, page0 + 1, static_cast<float>(pdfX), static_cast<float>(pdfY)) > 0) {
        synctex_node_p node = synctex_scanner_next_result(scanner);
        if (node) {
            const char *name = synctex_scanner_get_name(scanner, synctex_node_tag(node));
            const int line1 = synctex_node_line(node);
            const int col = synctex_node_column(node);
            if (name && line1 > 0) {
                loc.valid = true;
                loc.filePath = QFileInfo(QString::fromUtf8(name)).absoluteFilePath();
                loc.line = line1 - 1;
                loc.column = qMax(0, col);
            }
        }
    }

    synctex_scanner_free(scanner);
    return loc;
}

LTX_END_NAMESPACE
