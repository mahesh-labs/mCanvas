/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_SKETCHBOOK_EXPORT_H
#define MCANVAS_SKETCHBOOK_EXPORT_H

#include "MCanvasSketchbookModel.h"

#include <QHash>
#include <QImage>
#include <QPainter>
#include <QRectF>

namespace MCanvasSketchbookRender {

// Spine edge hint for gutter shading on a single rendered page
enum SpineEdge {
    SpineNone = 0,
    SpineLeft = 1,
    SpineRight = 2,
    SpineTop = 3,
    SpineBottom = 4
};

// Returns a cached subtle procedural paper grain tile
const QPixmap &paperGrainTile();

// Renders the unmistakable 3D physical sketchbook shape for Landing Page cards
void paintClosedBookThumbnail(QPainter &painter,
                              const QRectF &bounds,
                              const MCanvasSketchbookSummary &summary,
                              const QImage &coverImage,
                              bool hovered);

// Renders a full-detail Front Cover (for studio view, cover designer, and PDF export)
void paintFrontCover(QPainter &painter,
                     const QRectF &coverRect,
                     const MCanvasSketchbookDoc &doc,
                     const QImage &coverImage,
                     bool drawBindingDetails = true);

// Renders the matte Back Cover
void paintBackCover(QPainter &painter,
                    const QRectF &coverRect,
                    const MCanvasSketchbookDoc &doc);

// Renders one page with paper color, grain, spine shading, and all items (images, GIFs, videos, text)
void paintPage(QPainter &painter,
               const QRectF &pageRect,
               const MCanvasSketchbookDoc &doc,
               int pageIndex,
               const QHash<QString, QImage> &resolvedImages,
               SpineEdge spineEdge,
               bool drawPageNumber = true,
               bool roundedOuterCorners = true,
               const QString &skipItemId = QString());

// Helper to create a rounded-corner QPainterPath where only selected corners are rounded
QPainterPath selectiveRoundedRect(const QRectF &r,
                                  qreal tl, qreal tr, qreal br, qreal bl);

// Renders just the paper background (paper color, grain, and template) at exact pixel resolution
QImage renderPageBackgroundImage(const MCanvasSketchbookDoc &doc,
                                 int pageIndex,
                                 const QSize &pixelSize);

// Renders a single sketchbook item (with exact position, scale, rotation & decorative frame)
// into a transparent ARGB32 QImage cropped cleanly to its bounding box + returns its pixel offset.
QImage renderSingleItemLayerImage(const MCanvasSketchbookDoc &doc,
                                  const MCanvasSketchbookItem &it,
                                  const QSize &pagePixelSize,
                                  const QImage &resolvedImg,
                                  QPoint *outOffset);

} // namespace MCanvasSketchbookRender

namespace MCanvasSketchbookExport {

struct PdfExportOptions {
    bool twoPageSpreads {true};
    bool includeCover {true};
    bool includeSpineShading {true};
    bool includePageNumbers {true};
    int dpi {300};
};

struct WebExportOptions {
    bool singleFileHtml {true}; // true = embed assets in single .html; false = folder with index.html + assets/
};

struct AnimaticExportOptions {
    QSize resolution {1920, 1080};
    double secondsPerPage {2.5};
    bool crossfade {true};
    bool includeCover {true};
    QString audioFilePath;
};

bool exportToPdf(const MCanvasSketchbookDoc &doc,
                 const QString &outputPdfPath,
                 const PdfExportOptions &opts,
                 QString *errorOut = nullptr);

bool exportToWeb(const MCanvasSketchbookDoc &doc,
                 const QString &outputPath, // .html file if singleFileHtml, else folder path
                 const WebExportOptions &opts,
                 QString *errorOut = nullptr);

bool exportToAnimatic(const MCanvasSketchbookDoc &doc,
                      const QString &outputMp4Path,
                      const AnimaticExportOptions &opts,
                      QString *errorOut = nullptr);

} // namespace MCanvasSketchbookExport

#endif // MCANVAS_SKETCHBOOK_EXPORT_H
