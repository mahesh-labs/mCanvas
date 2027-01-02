/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasSketchbookExport.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLinearGradient>
#include <QMimeDatabase>
#include <QPageLayout>
#include <QPageSize>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPixmap>
#include <QRandomGenerator>
#include <QtMath>

namespace MCanvasSketchbookRender {

const QPixmap &paperGrainTile()
{
    static QPixmap s_tile;
    if (s_tile.isNull()) {
        QImage img(160, 160, QImage::Format_ARGB32);
        QRandomGenerator rng(20270102u);
        for (int y = 0; y < 160; ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < 160; ++x) {
                const quint32 v = rng.generate() % 100;
                if (v < 28) {
                    row[x] = qRgba(55, 45, 30, 10);
                } else if (v > 78) {
                    row[x] = qRgba(255, 252, 245, 11);
                } else {
                    row[x] = qRgba(0, 0, 0, 0);
                }
            }
        }
        s_tile = QPixmap::fromImage(img);
    }
    return s_tile;
}

QPainterPath selectiveRoundedRect(const QRectF &r, qreal tl, qreal tr, qreal br, qreal bl)
{
    const qreal maxR = qMin(r.width(), r.height()) * 0.5;
    tl = qBound(0.0, tl, maxR);
    tr = qBound(0.0, tr, maxR);
    br = qBound(0.0, br, maxR);
    bl = qBound(0.0, bl, maxR);

    QPainterPath path;
    path.moveTo(r.left() + tl, r.top());
    path.lineTo(r.right() - tr, r.top());
    if (tr > 0.0) {
        path.arcTo(QRectF(r.right() - 2 * tr, r.top(), 2 * tr, 2 * tr), 90, -90);
    }
    path.lineTo(r.right(), r.bottom() - br);
    if (br > 0.0) {
        path.arcTo(QRectF(r.right() - 2 * br, r.bottom() - 2 * br, 2 * br, 2 * br), 0, -90);
    }
    path.lineTo(r.left() + bl, r.bottom());
    if (bl > 0.0) {
        path.arcTo(QRectF(r.left(), r.bottom() - 2 * bl, 2 * bl, 2 * bl), 270, -90);
    }
    path.lineTo(r.left(), r.top() + tl);
    if (tl > 0.0) {
        path.arcTo(QRectF(r.left(), r.top(), 2 * tl, 2 * tl), 180, -90);
    }
    path.closeSubpath();
    return path;
}

static QFont coverFontForStyle(int fontStyle, qreal pixelSize, bool bold)
{
    QFont f;
    if (fontStyle == 1) {
        f.setFamily(QStringLiteral("Georgia"));
        f.setStyleHint(QFont::Serif);
    } else if (fontStyle == 2) {
        f.setFamily(QStringLiteral("Monospace"));
        f.setStyleHint(QFont::TypeWriter);
    } else {
        f.setStyleHint(QFont::SansSerif);
    }
    f.setPixelSize(qMax(9, qRound(pixelSize)));
    f.setWeight(bold ? QFont::Bold : QFont::Normal);
    return f;
}

static void paintCoverInterior(QPainter &painter,
                               const QRectF &coverRect,
                               const QString &title,
                               const QString &subtitle,
                               const QColor &coverColor,
                               const QColor &textColor,
                               const QColor &bandColor,
                               bool showElasticBand,
                               int fontStyle,
                               int coverImageFit,
                               const QImage &coverImage,
                               qreal coverImageOpacity,
                               bool verticalBinding)
{
    const qreal cornerR = qMin(coverRect.width(), coverRect.height()) * 0.055;
    const QPainterPath coverPath = verticalBinding
        ? selectiveRoundedRect(coverRect, 2.0, 2.0, cornerR, cornerR)
        : selectiveRoundedRect(coverRect, 3.0, cornerR, cornerR, 3.0);

    painter.save();
    painter.setClipPath(coverPath);

    // Base cover material with subtle studio sheen
    QLinearGradient matGrad(coverRect.topLeft(), coverRect.bottomRight());
    matGrad.setColorAt(0.0, coverColor.lighter(112));
    matGrad.setColorAt(0.55, coverColor);
    matGrad.setColorAt(1.0, coverColor.darker(118));
    painter.fillRect(coverRect, matGrad);

    // Subtle fabric/leather grain
    painter.setOpacity(0.55);
    painter.drawTiledPixmap(coverRect, paperGrainTile());
    painter.setOpacity(1.0);

    // Optional Cover Artwork
    if (!coverImage.isNull()) {
        painter.save();
        painter.setOpacity(qBound(0.05, coverImageOpacity, 1.0));
        QRectF imgTarget = coverRect;
        qreal imgRadius = 0.0;
        if (coverImageFit == 0) {
            // Framed inset
            const qreal mx = coverRect.width() * 0.14;
            const qreal my = coverRect.height() * 0.13;
            imgTarget = QRectF(coverRect.left() + mx, coverRect.top() + my,
                               coverRect.width() - 2 * mx, coverRect.height() * 0.52);
            imgRadius = qMin(imgTarget.width(), imgTarget.height()) * 0.05;
        } else if (coverImageFit == 2) {
            // Top half banner
            imgTarget = QRectF(coverRect.left(), coverRect.top(),
                               coverRect.width(), coverRect.height() * 0.56);
        }
        QPainterPath imgClip;
        imgClip.addRoundedRect(imgTarget, imgRadius, imgRadius);
        painter.setClipPath(imgClip, Qt::IntersectClip);

        // Cover-fill crop
        const QSizeF srcSz = coverImage.size();
        const qreal scale = qMax(imgTarget.width() / qMax(1.0, srcSz.width()),
                                 imgTarget.height() / qMax(1.0, srcSz.height()));
        const QSizeF drawSz(srcSz.width() * scale, srcSz.height() * scale);
        const QRectF drawRect(imgTarget.center().x() - drawSz.width() * 0.5,
                              imgTarget.center().y() - drawSz.height() * 0.5,
                              drawSz.width(), drawSz.height());
        painter.drawImage(drawRect, coverImage);
        painter.restore();

        if (coverImageFit == 0) {
            painter.setPen(QPen(QColor(255, 255, 255, 45), qMax(1.0, coverRect.width() * 0.005)));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(imgTarget, imgRadius, imgRadius);
        } else if (coverImageFit == 1) {
            // Subtle bottom readability scrim for full-bleed cover art
            QLinearGradient scrim(coverRect.left(), coverRect.top() + coverRect.height() * 0.55,
                                  coverRect.left(), coverRect.bottom());
            scrim.setColorAt(0.0, QColor(0, 0, 0, 0));
            scrim.setColorAt(1.0, QColor(0, 0, 0, 155));
            painter.fillRect(coverRect, scrim);
        }
    }

    // Sculpted spine crease along binding edge
    if (verticalBinding) {
        const qreal spineH = qMax(6.0, coverRect.height() * 0.065);
        QLinearGradient spGrad(coverRect.left(), coverRect.top(), coverRect.left(), coverRect.top() + spineH);
        spGrad.setColorAt(0.0, QColor(0, 0, 0, 75));
        spGrad.setColorAt(0.55, QColor(255, 255, 255, 22));
        spGrad.setColorAt(0.75, QColor(0, 0, 0, 85));
        spGrad.setColorAt(1.0, QColor(0, 0, 0, 0));
        painter.fillRect(QRectF(coverRect.left(), coverRect.top(), coverRect.width(), spineH), spGrad);
    } else {
        const qreal spineW = qMax(7.0, coverRect.width() * 0.075);
        QLinearGradient spGrad(coverRect.left(), coverRect.top(), coverRect.left() + spineW, coverRect.top());
        spGrad.setColorAt(0.0, QColor(0, 0, 0, 90));
        spGrad.setColorAt(0.45, QColor(255, 255, 255, 26));
        spGrad.setColorAt(0.72, QColor(0, 0, 0, 95));
        spGrad.setColorAt(0.84, QColor(255, 255, 255, 18));
        spGrad.setColorAt(1.0, QColor(0, 0, 0, 0));
        painter.fillRect(QRectF(coverRect.left(), coverRect.top(), spineW, coverRect.height()), spGrad);
    }

    // Title & Subtitle typography
    const qreal leftInset = verticalBinding ? coverRect.width() * 0.09 : coverRect.width() * 0.14;
    const qreal rightInset = showElasticBand && !verticalBinding ? coverRect.width() * 0.17 : coverRect.width() * 0.10;
    const qreal textW = qMax(24.0, coverRect.width() - leftInset - rightInset);
    const qreal titleTop = coverImage.isNull()
                               ? coverRect.top() + coverRect.height() * 0.34
                               : (coverImageFit == 1
                                      ? coverRect.top() + coverRect.height() * 0.70
                                      : coverRect.top() + coverRect.height() * 0.70);

    const qreal titlePx = qBound(10.0, coverRect.width() * 0.095, 42.0);
    painter.setFont(coverFontForStyle(fontStyle, titlePx, true));
    painter.setPen(textColor);
    const QRectF titleBox(coverRect.left() + leftInset, titleTop, textW, coverRect.height() * 0.16);
    const QString cleanTitle = title.trimmed().isEmpty() ? QStringLiteral("Sketchbook") : title.trimmed();
    painter.drawText(titleBox, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap,
                     painter.fontMetrics().elidedText(cleanTitle, Qt::ElideRight, int(textW * 1.9)));

    if (!subtitle.trimmed().isEmpty()) {
        const qreal subPx = qBound(8.0, coverRect.width() * 0.052, 20.0);
        painter.setFont(coverFontForStyle(fontStyle, subPx, false));
        QColor subCol = textColor;
        subCol.setAlpha(185);
        painter.setPen(subCol);
        const QRectF subBox(coverRect.left() + leftInset, titleBox.bottom() + 2.0, textW, coverRect.height() * 0.10);
        painter.drawText(subBox, Qt::AlignLeft | Qt::AlignTop,
                         painter.fontMetrics().elidedText(subtitle.trimmed(), Qt::ElideRight, int(textW)));
    }

    // Moleskine elastic closure strap
    if (showElasticBand) {
        if (verticalBinding) {
            const qreal bandH = qMax(5.0, coverRect.height() * 0.045);
            const qreal bandY = coverRect.bottom() - coverRect.height() * 0.13;
            painter.fillRect(QRectF(coverRect.left(), bandY - 1.0, coverRect.width(), bandH + 3.0), QColor(0, 0, 0, 75));
            painter.fillRect(QRectF(coverRect.left(), bandY, coverRect.width(), bandH), bandColor);
        } else {
            const qreal bandW = qMax(5.0, coverRect.width() * 0.052);
            const qreal bandX = coverRect.right() - coverRect.width() * 0.125;
            painter.fillRect(QRectF(bandX - 1.5, coverRect.top(), bandW + 3.5, coverRect.height()), QColor(0, 0, 0, 80));
            painter.fillRect(QRectF(bandX, coverRect.top(), bandW, coverRect.height()), bandColor);
        }
    }

    painter.restore();

    // Subtle crisp cover rim highlight
    painter.save();
    painter.setPen(QPen(QColor(255, 255, 255, 36), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(coverPath);
    painter.restore();
}

void paintClosedBookThumbnail(QPainter &painter,
                              const QRectF &bounds,
                              const MCanvasSketchbookSummary &summary,
                              const QImage &coverImage,
                              bool hovered)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    // Book silhouette sized cleanly inside the thumbnail box so pages & spine are unmistakable
    const qreal aspect = qBound(0.62,
                                qreal(qMax(1, summary.pageWidthPx)) / qreal(qMax(1, summary.pageHeightPx)),
                                1.18);
    const qreal availW = bounds.width() - 26.0;
    const qreal availH = bounds.height() - 18.0;
    qreal bookW = availH * aspect;
    qreal bookH = availH;
    if (bookW > availW) {
        bookW = availW;
        bookH = bookW / aspect;
    }

    const qreal left = bounds.center().x() - bookW * 0.5 - 4.0;
    const qreal top = bounds.center().y() - bookH * 0.5 - 2.0 + (hovered ? -2.0 : 0.0);
    const QRectF frontRect(left, top, bookW, bookH);
    const qreal cornerR = qMin(bookW, bookH) * 0.06;

    // 1. Soft angled desk shadow underneath the book
    QPainterPath shadowPath;
    shadowPath.addRoundedRect(frontRect.adjusted(6.0, 7.0, 12.0, 11.0), cornerR + 2.0, cornerR + 2.0);
    painter.fillPath(shadowPath, QColor(0, 0, 0, hovered ? 140 : 105));

    // 2. Back cover peeking out behind the page stack (bottom-right)
    const QRectF backRect = frontRect.translated(8.0, 5.0);
    const QPainterPath backPath = selectiveRoundedRect(backRect, 3.0, cornerR, cornerR, 3.0);
    painter.fillPath(backPath, summary.coverColor.darker(145));

    // 3. Peeking ribbon bookmark hanging below the bottom edge
    if (summary.showRibbon) {
        const qreal rx = frontRect.left() + frontRect.width() * 0.24;
        const qreal rw = qMax(5.0, frontRect.width() * 0.06);
        const qreal rh = 13.0;
        QPainterPath rib;
        rib.moveTo(rx, frontRect.bottom() - 1.0);
        rib.lineTo(rx + rw, frontRect.bottom() - 1.0);
        rib.lineTo(rx + rw, frontRect.bottom() + rh);
        rib.lineTo(rx + rw * 0.5, frontRect.bottom() + rh - 4.0);
        rib.lineTo(rx, frontRect.bottom() + rh);
        rib.closeSubpath();
        painter.fillPath(rib, summary.ribbonColor);
    }

    // 4. Stepped layered cream pages fanning out on the right & bottom (clear visual proof it's a multi-page book!)
    const int visibleSheets = qBound(3, summary.pageCount, 5);
    for (int i = visibleSheets; i >= 1; --i) {
        const qreal ox = i * 1.55;
        const qreal oy = i * 0.95;
        const QRectF pageRect = frontRect.translated(ox, oy);
        const QPainterPath pgPath = selectiveRoundedRect(pageRect, 2.0, cornerR * 0.9, cornerR * 0.9, 2.0);
        const QColor sheetCol = (i % 2 == 0) ? summary.paperColor.darker(108) : summary.paperColor;
        painter.fillPath(pgPath, sheetCol);
        painter.setPen(QPen(QColor(0, 0, 0, 48), 0.7));
        painter.drawPath(pgPath);
    }

    // 5. Front designed cover on top
    paintCoverInterior(painter,
                       frontRect,
                       summary.title,
                       summary.subtitle,
                       summary.coverColor,
                       summary.textColor,
                       summary.bandColor,
                       summary.showElasticBand,
                       summary.fontStyle,
                       summary.coverImageFit,
                       coverImage,
                       summary.coverImageOpacity,
                       false);

    // 6. Crisp "BOOK · Np" badge in top-right of thumbnail container
    const QString badgeText = QStringLiteral("BOOK · %1p").arg(summary.pageCount);
    QFont bf;
    bf.setPixelSize(10);
    bf.setWeight(QFont::Bold);
    painter.setFont(bf);
    const int tw = painter.fontMetrics().horizontalAdvance(badgeText);
    const QRectF badgeRect(bounds.right() - tw - 18.0, bounds.top() + 6.0, tw + 12.0, 18.0);
    painter.setPen(QPen(QColor(255, 255, 255, 42), 1.0));
    painter.setBrush(QColor(18, 18, 24, 215));
    painter.drawRoundedRect(badgeRect, 9.0, 9.0);
    painter.setPen(QColor("#F2F2F7"));
    painter.drawText(badgeRect, Qt::AlignCenter, badgeText);

    painter.restore();
}

void paintFrontCover(QPainter &painter,
                     const QRectF &coverRect,
                     const MCanvasSketchbookDoc &doc,
                     const QImage &coverImage,
                     bool drawBindingDetails)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const bool vert = doc.isVerticalFlip();
    const qreal cornerR = doc.roundedCorners ? qMin(coverRect.width(), coverRect.height()) * 0.055 : 2.0;

    if (drawBindingDetails) {
        // Soft shadow
        QPainterPath sh;
        sh.addRoundedRect(coverRect.adjusted(10, 12, 16, 18), cornerR + 4, cornerR + 4);
        painter.fillPath(sh, QColor(0, 0, 0, 130));

        // Layered cream page stack peeking out along the opening edge
        for (int i = 4; i >= 1; --i) {
            const qreal ox = vert ? 0.0 : i * 2.0;
            const qreal oy = vert ? i * 2.0 : i * 0.8;
            const QRectF pr = coverRect.translated(ox, oy);
            const QPainterPath pp = selectiveRoundedRect(pr, 3, cornerR, cornerR, 3);
            painter.fillPath(pp, (i % 2 == 0) ? doc.paperColor.darker(108) : doc.paperColor);
            painter.setPen(QPen(QColor(0, 0, 0, 40), 0.8));
            painter.drawPath(pp);
        }

        // Ribbon bookmark
        if (doc.cover.showRibbon) {
            const qreal rx = coverRect.left() + coverRect.width() * 0.22;
            const qreal rw = qBound(10.0, coverRect.width() * 0.045, 22.0);
            const qreal rh = qBound(18.0, coverRect.height() * 0.05, 34.0);
            QPainterPath rib;
            rib.moveTo(rx, coverRect.bottom() - 2.0);
            rib.lineTo(rx + rw, coverRect.bottom() - 2.0);
            rib.lineTo(rx + rw, coverRect.bottom() + rh);
            rib.lineTo(rx + rw * 0.5, coverRect.bottom() + rh - rw * 0.55);
            rib.lineTo(rx, coverRect.bottom() + rh);
            rib.closeSubpath();
            painter.fillPath(rib, doc.cover.ribbonColor);
        }
    }

    paintCoverInterior(painter,
                       coverRect,
                       doc.cover.title,
                       doc.cover.subtitle,
                       doc.cover.coverColor,
                       doc.cover.textColor,
                       doc.cover.bandColor,
                       doc.cover.showElasticBand,
                       doc.cover.fontStyle,
                       doc.cover.coverImageFit,
                       coverImage,
                       doc.cover.coverImageOpacity,
                       vert);

    painter.restore();
}

void paintBackCover(QPainter &painter,
                    const QRectF &coverRect,
                    const MCanvasSketchbookDoc &doc)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const bool vert = doc.isVerticalFlip();
    const qreal cornerR = doc.roundedCorners ? qMin(coverRect.width(), coverRect.height()) * 0.055 : 2.0;

    QPainterPath sh;
    sh.addRoundedRect(coverRect.adjusted(-6, 10, 12, 16), cornerR + 4, cornerR + 4);
    painter.fillPath(sh, QColor(0, 0, 0, 125));

    const QPainterPath path = vert
        ? selectiveRoundedRect(coverRect, cornerR, cornerR, 3.0, 3.0)
        : selectiveRoundedRect(coverRect, cornerR, 3.0, 3.0, cornerR);

    painter.setClipPath(path);
    QLinearGradient grad(coverRect.topLeft(), coverRect.bottomRight());
    grad.setColorAt(0.0, doc.cover.coverColor.lighter(108));
    grad.setColorAt(1.0, doc.cover.coverColor.darker(122));
    painter.fillRect(coverRect, grad);

    painter.setOpacity(0.5);
    painter.drawTiledPixmap(coverRect, paperGrainTile());
    painter.setOpacity(1.0);

    // Subtle embossed mCanvas colophon at bottom-center
    QFont f = coverFontForStyle(doc.cover.fontStyle, qBound(10.0, coverRect.width() * 0.036, 16.0), false);
    painter.setFont(f);
    QColor emboss = doc.cover.textColor;
    emboss.setAlpha(95);
    painter.setPen(emboss);
    painter.drawText(QRectF(coverRect.left(), coverRect.bottom() - coverRect.height() * 0.14,
                            coverRect.width(), coverRect.height() * 0.08),
                     Qt::AlignCenter,
                     QStringLiteral("mCanvas Sketchbook"));

    painter.restore();

    painter.save();
    painter.setPen(QPen(QColor(255, 255, 255, 32), 1.0));
    painter.drawPath(path);
    painter.restore();
}

void paintPage(QPainter &painter,
               const QRectF &pageRect,
               const MCanvasSketchbookDoc &doc,
               int pageIndex,
               const QHash<QString, QImage> &resolvedImages,
               SpineEdge spineEdge,
               bool drawPageNumber,
               bool roundedOuterCorners)
{
    if (pageIndex < 0 || pageIndex >= doc.pages.size()) {
        return;
    }
    const MCanvasSketchbookPage &pg = doc.pages.at(pageIndex);

    const qreal outerR = (roundedOuterCorners && doc.roundedCorners)
                             ? qMin(pageRect.width(), pageRect.height()) * 0.038
                             : 0.0;
    qreal tl = outerR, tr = outerR, br = outerR, bl = outerR;
    if (spineEdge == SpineLeft) { tl = 0.0; bl = 0.0; }
    else if (spineEdge == SpineRight) { tr = 0.0; br = 0.0; }
    else if (spineEdge == SpineTop) { tl = 0.0; tr = 0.0; }
    else if (spineEdge == SpineBottom) { bl = 0.0; br = 0.0; }

    const QPainterPath clipPath = selectiveRoundedRect(pageRect, tl, tr, br, bl);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setClipPath(clipPath);

    // 1. Paper fill (global paper color or per-page override)
    const QColor paperCol = pg.useCustomBg ? pg.customBgColor : doc.paperColor;
    painter.fillRect(pageRect, paperCol);

    // 2. Subtle paper grain / tooth
    if (doc.paperGrain && pg.showPaperGrain) {
        painter.drawTiledPixmap(pageRect, paperGrainTile());
    }

    // 3. Placed items (images, animated GIF frames, video frames/posters, text notes)
    for (const MCanvasSketchbookItem &it : pg.items) {
        const QRectF itemRect(
            pageRect.left() + it.x * pageRect.width(),
            pageRect.top() + it.y * pageRect.height(),
            it.w * pageRect.width(),
            it.h * pageRect.height());

        painter.save();
        painter.setOpacity(qBound(0.05, it.opacity, 1.0));
        if (it.multiplyBlend && it.kind != MCanvasBookMediaKind::TextNote) {
            painter.setCompositionMode(QPainter::CompositionMode_Multiply);
        }
        if (qAbs(it.rotation) > 0.01) {
            painter.translate(itemRect.center());
            painter.rotate(it.rotation);
            painter.translate(-itemRect.center());
        }

        if (it.kind == MCanvasBookMediaKind::TextNote) {
            QFont tf = coverFontForStyle(doc.cover.fontStyle,
                                         qMax(9.0, it.fontSize * (pageRect.height() / 900.0)),
                                         it.bold);
            painter.setFont(tf);
            painter.setPen(it.textColor);
            painter.drawText(itemRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, it.text);
        } else {
            const QImage img = resolvedImages.value(it.id);
            if (!img.isNull()) {
                painter.drawImage(itemRect, img);
            } else {
                // Clean placeholder if asset missing or video has no ffmpeg poster
                painter.fillRect(itemRect, QColor(30, 30, 38, 220));
                painter.setPen(QColor("#E5E5EA"));
                QFont pf;
                pf.setPixelSize(qMax(10, qRound(itemRect.height() * 0.08)));
                painter.setFont(pf);
                const QString label = (it.kind == MCanvasBookMediaKind::Video)
                                          ? QStringLiteral("▶  %1").arg(it.originalName)
                                          : it.originalName;
                painter.drawText(itemRect, Qt::AlignCenter | Qt::TextWordWrap, label);
            }

            // Subtle video badge on static/PDF render or corner indicator
            if (it.kind == MCanvasBookMediaKind::Video) {
                const qreal sz = qBound(18.0, qMin(itemRect.width(), itemRect.height()) * 0.14, 34.0);
                const QRectF bRect(itemRect.right() - sz - 6.0, itemRect.bottom() - sz - 6.0, sz, sz);
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(14, 14, 18, 175));
                painter.drawEllipse(bRect);
                painter.setBrush(QColor("#FFFFFF"));
                QPainterPath tri;
                tri.moveTo(bRect.center().x() - sz * 0.16, bRect.center().y() - sz * 0.22);
                tri.lineTo(bRect.center().x() + sz * 0.24, bRect.center().y());
                tri.lineTo(bRect.center().x() - sz * 0.16, bRect.center().y() + sz * 0.22);
                tri.closeSubpath();
                painter.drawPath(tri);
            }
        }

        painter.restore();
    }

    // 4. Realistic spine gutter curvature & shadow
    if (spineEdge == SpineLeft) {
        const qreal gw = qMax(14.0, pageRect.width() * 0.09);
        QLinearGradient g(pageRect.left(), pageRect.top(), pageRect.left() + gw, pageRect.top());
        g.setColorAt(0.0, QColor(20, 16, 12, 82));
        g.setColorAt(0.28, QColor(20, 16, 12, 30));
        g.setColorAt(0.7, QColor(255, 255, 255, 10));
        g.setColorAt(1.0, QColor(0, 0, 0, 0));
        painter.fillRect(QRectF(pageRect.left(), pageRect.top(), gw, pageRect.height()), g);
    } else if (spineEdge == SpineRight) {
        const qreal gw = qMax(14.0, pageRect.width() * 0.09);
        QLinearGradient g(pageRect.right(), pageRect.top(), pageRect.right() - gw, pageRect.top());
        g.setColorAt(0.0, QColor(20, 16, 12, 92));
        g.setColorAt(0.28, QColor(20, 16, 12, 34));
        g.setColorAt(0.7, QColor(255, 255, 255, 8));
        g.setColorAt(1.0, QColor(0, 0, 0, 0));
        painter.fillRect(QRectF(pageRect.right() - gw, pageRect.top(), gw, pageRect.height()), g);
    } else if (spineEdge == SpineTop) {
        const qreal gh = qMax(14.0, pageRect.height() * 0.085);
        QLinearGradient g(pageRect.left(), pageRect.top(), pageRect.left(), pageRect.top() + gh);
        g.setColorAt(0.0, QColor(20, 16, 12, 85));
        g.setColorAt(0.32, QColor(20, 16, 12, 28));
        g.setColorAt(1.0, QColor(0, 0, 0, 0));
        painter.fillRect(QRectF(pageRect.left(), pageRect.top(), pageRect.width(), gh), g);
    } else if (spineEdge == SpineBottom) {
        const qreal gh = qMax(14.0, pageRect.height() * 0.085);
        QLinearGradient g(pageRect.left(), pageRect.bottom(), pageRect.left(), pageRect.bottom() - gh);
        g.setColorAt(0.0, QColor(20, 16, 12, 92));
        g.setColorAt(0.32, QColor(20, 16, 12, 32));
        g.setColorAt(1.0, QColor(0, 0, 0, 0));
        painter.fillRect(QRectF(pageRect.left(), pageRect.bottom() - gh, pageRect.width(), gh), g);
    }

    // 5. Subtle page number in outer bottom corner
    if (drawPageNumber) {
        const bool darkPaper = (paperCol.lightness() < 120);
        QColor numCol = darkPaper ? QColor(240, 240, 245, 110) : QColor(45, 40, 35, 105);
        QFont nf;
        nf.setPixelSize(qBound(9, qRound(pageRect.height() * 0.022), 14));
        painter.setFont(nf);
        painter.setPen(numCol);
        const qreal m = qMax(10.0, pageRect.width() * 0.04);
        const QRectF nr(pageRect.left() + m, pageRect.bottom() - m - 14.0,
                        pageRect.width() - 2 * m, 16.0);
        Qt::Alignment al = Qt::AlignHCenter | Qt::AlignBottom;
        if (spineEdge == SpineRight) al = Qt::AlignLeft | Qt::AlignBottom;
        else if (spineEdge == SpineLeft) al = Qt::AlignRight | Qt::AlignBottom;
        painter.drawText(nr, al, QString::number(pageIndex + 1));
    }

    painter.restore();

    // Subtle paper edge outline
    painter.save();
    painter.setPen(QPen(QColor(0, 0, 0, 28), 0.9));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(clipPath);
    painter.restore();
}

} // namespace MCanvasSketchbookRender

namespace MCanvasSketchbookExport {

static QHash<QString, QImage> resolveStaticImagesForDoc(const MCanvasSketchbookDoc &doc)
{
    QHash<QString, QImage> map;
    for (const MCanvasSketchbookPage &pg : doc.pages) {
        for (const MCanvasSketchbookItem &it : pg.items) {
            if (it.kind == MCanvasBookMediaKind::TextNote) continue;
            QString path;
            if (!it.posterRelPath.isEmpty()) {
                path = doc.assetAbsolutePath(it.posterRelPath);
            } else {
                path = doc.assetAbsolutePath(it.assetRelPath);
            }
            if (!path.isEmpty()) {
                QImage img = MCanvasSketchbookStore::loadArtworkOrImageFile(path);
                if (!img.isNull()) {
                    map.insert(it.id, img);
                }
            }
        }
    }
    return map;
}

bool exportToPdf(const MCanvasSketchbookDoc &doc,
                 const QString &outputPdfPath,
                 const PdfExportOptions &opts,
                 QString *errorOut)
{
    if (outputPdfPath.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("No output PDF path specified.");
        return false;
    }

    const int exportDpi = qBound(72, opts.dpi, 600);
    const qreal docDpi = qMax(36.0, doc.dpi);
    const qreal singleWmm = (qreal(doc.pageWidthPx) / docDpi) * 25.4;
    const qreal singleHmm = (qreal(doc.pageHeightPx) / docDpi) * 25.4;

    const bool doSpreads = opts.twoPageSpreads && (doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread);
    const bool vert = doc.isVerticalFlip();
    const qreal sheetWmm = (doSpreads && !vert) ? singleWmm * 2.0 : singleWmm;
    const qreal sheetHmm = (doSpreads && vert) ? singleHmm * 2.0 : singleHmm;

    QPdfWriter writer(outputPdfPath);
    writer.setTitle(doc.cover.title);
    writer.setCreator(QStringLiteral("mCanvas Sketchbook Studio"));
    writer.setResolution(exportDpi);

    QPageSize pageSize(QSizeF(sheetWmm, sheetHmm), QPageSize::Millimeter, QStringLiteral("mCanvasPage"));
    QPageLayout layout(pageSize, QPageLayout::Portrait, QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
    writer.setPageLayout(layout);

    QPainter painter(&writer);
    if (!painter.isActive()) {
        if (errorOut) *errorOut = QStringLiteral("Could not open PDF writer for %1").arg(outputPdfPath);
        return false;
    }

    const QHash<QString, QImage> imgs = resolveStaticImagesForDoc(doc);
    const QImage coverImg = doc.cover.coverImageRelPath.isEmpty()
                                ? QImage()
                                : MCanvasSketchbookStore::loadArtworkOrImageFile(doc.assetAbsolutePath(doc.cover.coverImageRelPath));
    const QRectF fullRect(0, 0, writer.width(), writer.height());
    bool firstSheet = true;

    auto nextSheet = [&]() {
        if (!firstSheet) {
            writer.newPage();
        }
        firstSheet = false;
    };

    // Optional Front Cover
    if (opts.includeCover) {
        nextSheet();
        painter.fillRect(fullRect, QColor("#121218"));
        QRectF coverRect = fullRect;
        if (doSpreads) {
            if (vert) {
                coverRect = QRectF(0, fullRect.height() * 0.25, fullRect.width(), fullRect.height() * 0.5);
            } else {
                coverRect = QRectF(fullRect.width() * 0.25, 0, fullRect.width() * 0.5, fullRect.height());
            }
        }
        MCanvasSketchbookRender::paintFrontCover(painter, coverRect, doc, coverImg, false);
    }

    if (doSpreads) {
        const int spreads = (doc.pages.size() + 1) / 2;
        for (int s = 0; s < spreads; ++s) {
            nextSheet();
            int idxA = s * 2;
            int idxB = s * 2 + 1;
            if (doc.flipDir == MCanvasBookFlipDir::LeftToRight) {
                std::swap(idxA, idxB);
            }
            if (vert) {
                const QRectF topR(0, 0, fullRect.width(), fullRect.height() * 0.5);
                const QRectF botR(0, fullRect.height() * 0.5, fullRect.width(), fullRect.height() * 0.5);
                if (idxA < doc.pages.size()) {
                    MCanvasSketchbookRender::paintPage(painter, topR, doc, idxA, imgs,
                        opts.includeSpineShading ? MCanvasSketchbookRender::SpineBottom : MCanvasSketchbookRender::SpineNone,
                        opts.includePageNumbers, false);
                } else {
                    painter.fillRect(topR, doc.paperColor);
                }
                if (idxB < doc.pages.size()) {
                    MCanvasSketchbookRender::paintPage(painter, botR, doc, idxB, imgs,
                        opts.includeSpineShading ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineNone,
                        opts.includePageNumbers, false);
                } else {
                    painter.fillRect(botR, doc.paperColor);
                }
            } else {
                const QRectF leftR(0, 0, fullRect.width() * 0.5, fullRect.height());
                const QRectF rightR(fullRect.width() * 0.5, 0, fullRect.width() * 0.5, fullRect.height());
                if (idxA < doc.pages.size()) {
                    MCanvasSketchbookRender::paintPage(painter, leftR, doc, idxA, imgs,
                        opts.includeSpineShading ? MCanvasSketchbookRender::SpineRight : MCanvasSketchbookRender::SpineNone,
                        opts.includePageNumbers, false);
                } else {
                    painter.fillRect(leftR, doc.paperColor);
                }
                if (idxB < doc.pages.size()) {
                    MCanvasSketchbookRender::paintPage(painter, rightR, doc, idxB, imgs,
                        opts.includeSpineShading ? MCanvasSketchbookRender::SpineLeft : MCanvasSketchbookRender::SpineNone,
                        opts.includePageNumbers, false);
                } else {
                    painter.fillRect(rightR, doc.paperColor);
                }
            }
        }
    } else {
        for (int i = 0; i < doc.pages.size(); ++i) {
            nextSheet();
            MCanvasSketchbookRender::paintPage(painter, fullRect, doc, i, imgs,
                MCanvasSketchbookRender::SpineNone, opts.includePageNumbers, false);
        }
    }

    painter.end();
    return true;
}

static QString fileToDataUri(const QString &absPath)
{
    QFile f(absPath);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    const QByteArray raw = f.readAll();
    QMimeDatabase db;
    QString mime = db.mimeTypeForFile(absPath).name();
    if (mime.isEmpty()) mime = QStringLiteral("application/octet-stream");
    return QStringLiteral("data:%1;base64,%2").arg(mime, QString::fromLatin1(raw.toBase64()));
}

bool exportToWeb(const MCanvasSketchbookDoc &doc,
                 const QString &outputPath,
                 const WebExportOptions &opts,
                 QString *errorOut)
{
    if (outputPath.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("No export destination specified.");
        return false;
    }

    QString htmlPath = outputPath;
    QDir outAssetsDir;
    if (!opts.singleFileHtml) {
        QDir outDir(outputPath);
        if (!outDir.exists() && !outDir.mkpath(QStringLiteral("."))) {
            if (errorOut) *errorOut = QStringLiteral("Could not create web export directory.");
            return false;
        }
        outDir.mkpath(QStringLiteral("assets"));
        outAssetsDir = QDir(outDir.filePath(QStringLiteral("assets")));
        htmlPath = outDir.filePath(QStringLiteral("index.html"));
    }

    auto resolveWebAsset = [&](const QString &relPath) -> QString {
        if (relPath.isEmpty()) return QString();
        const QString abs = doc.assetAbsolutePath(relPath);
        if (!QFileInfo::exists(abs)) return QString();
        if (opts.singleFileHtml) {
            return fileToDataUri(abs);
        }
        const QString baseName = QFileInfo(abs).fileName();
        const QString dst = outAssetsDir.filePath(baseName);
        QFile::remove(dst);
        QFile::copy(abs, dst);
        return QStringLiteral("assets/") + baseName;
    };

    // Serialize entire book model into JSON for the self-contained HTML5 3D Flipbook engine
    QJsonObject bookObj;
    bookObj.insert(QStringLiteral("title"), doc.cover.title);
    bookObj.insert(QStringLiteral("subtitle"), doc.cover.subtitle);
    bookObj.insert(QStringLiteral("pageW"), doc.pageWidthPx);
    bookObj.insert(QStringLiteral("pageH"), doc.pageHeightPx);
    bookObj.insert(QStringLiteral("layoutMode"), int(doc.layoutMode));
    bookObj.insert(QStringLiteral("flipDir"), int(doc.flipDir));
    bookObj.insert(QStringLiteral("paperColor"), doc.paperColor.name());
    bookObj.insert(QStringLiteral("paperGrain"), doc.paperGrain);
    bookObj.insert(QStringLiteral("roundedCorners"), doc.roundedCorners);

    QJsonObject covObj;
    covObj.insert(QStringLiteral("coverColor"), doc.cover.coverColor.name());
    covObj.insert(QStringLiteral("textColor"), doc.cover.textColor.name());
    covObj.insert(QStringLiteral("ribbonColor"), doc.cover.ribbonColor.name());
    covObj.insert(QStringLiteral("bandColor"), doc.cover.bandColor.name());
    covObj.insert(QStringLiteral("showElasticBand"), doc.cover.showElasticBand);
    covObj.insert(QStringLiteral("showRibbon"), doc.cover.showRibbon);
    covObj.insert(QStringLiteral("fontStyle"), doc.cover.fontStyle);
    covObj.insert(QStringLiteral("coverImageFit"), doc.cover.coverImageFit);
    covObj.insert(QStringLiteral("coverImageOpacity"), doc.cover.coverImageOpacity);
    covObj.insert(QStringLiteral("coverImage"), resolveWebAsset(doc.cover.coverImageRelPath));
    bookObj.insert(QStringLiteral("cover"), covObj);

    QJsonArray pagesArr;
    for (const MCanvasSketchbookPage &pg : doc.pages) {
        QJsonObject po;
        po.insert(QStringLiteral("bg"), pg.useCustomBg ? pg.customBgColor.name() : doc.paperColor.name());
        po.insert(QStringLiteral("grain"), pg.showPaperGrain && doc.paperGrain);
        QJsonArray itemsArr;
        for (const MCanvasSketchbookItem &it : pg.items) {
            QJsonObject io;
            io.insert(QStringLiteral("kind"), int(it.kind));
            io.insert(QStringLiteral("src"), resolveWebAsset(it.assetRelPath));
            io.insert(QStringLiteral("poster"), resolveWebAsset(it.posterRelPath));
            io.insert(QStringLiteral("x"), it.x);
            io.insert(QStringLiteral("y"), it.y);
            io.insert(QStringLiteral("w"), it.w);
            io.insert(QStringLiteral("h"), it.h);
            io.insert(QStringLiteral("rot"), it.rotation);
            io.insert(QStringLiteral("op"), it.opacity);
            io.insert(QStringLiteral("mul"), it.multiplyBlend);
            io.insert(QStringLiteral("text"), it.text);
            io.insert(QStringLiteral("textColor"), it.textColor.name());
            io.insert(QStringLiteral("fontSize"), it.fontSize);
            io.insert(QStringLiteral("bold"), it.bold);
            itemsArr.append(io);
        }
        po.insert(QStringLiteral("items"), itemsArr);
        pagesArr.append(po);
    }
    bookObj.insert(QStringLiteral("pages"), pagesArr);

    const QString jsonPayload = QString::fromUtf8(QJsonDocument(bookObj).toJson(QJsonDocument::Compact))
                                    .replace(QStringLiteral("</"), QStringLiteral("<\\/"));

    QString html = QStringLiteral(R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1.0">
<title>__TITLE__ — mCanvas Sketchbook</title>
<style>
  :root { --bg:#0E0E11; --pill:rgba(22,22,28,.92); --border:rgba(255,255,255,.14); --accent:#7C5CFF; }
  * { box-sizing:border-box; margin:0; padding:0; user-select:none; }
  html,body { width:100%; height:100%; overflow:hidden; background:radial-gradient(circle at 50% 42%, #1b1b24 0%, #0d0d11 72%); color:#f2f2f7; font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif; }
  .stage { width:100%; height:100%; display:flex; flex-direction:column; align-items:center; justify-content:center; padding:24px 20px 84px; perspective:2200px; }
  .book-wrap { position:relative; display:flex; align-items:center; justify-content:center; transition:transform .3s ease; transform-style:preserve-3d; }
  .book-shell { position:relative; display:flex; border-radius:14px; box-shadow:0 28px 70px rgba(0,0,0,.68), 0 4px 18px rgba(0,0,0,.45); background:#17161d; padding:6px; transform-style:preserve-3d; }
  .book-shell.vertical { flex-direction:column; }
  .page { position:relative; overflow:hidden; background:#F4EFE6; }
  .page.grain::after { content:""; position:absolute; inset:0; pointer-events:none; opacity:.09; background-image:radial-gradient(#3a2f20 .7px, transparent .7px); background-size:6px 6px; }
  .spine-left::before { content:""; position:absolute; left:0; top:0; bottom:0; width:9%; background:linear-gradient(90deg, rgba(20,16,12,.34), rgba(20,16,12,.10) 35%, transparent); pointer-events:none; z-index:4; }
  .spine-right::before { content:""; position:absolute; right:0; top:0; bottom:0; width:9%; background:linear-gradient(270deg, rgba(20,16,12,.38), rgba(20,16,12,.12) 35%, transparent); pointer-events:none; z-index:4; }
  .spine-top::before { content:""; position:absolute; left:0; right:0; top:0; height:9%; background:linear-gradient(180deg, rgba(20,16,12,.34), rgba(20,16,12,.10) 35%, transparent); pointer-events:none; z-index:4; }
  .spine-bottom::before { content:""; position:absolute; left:0; right:0; bottom:0; height:9%; background:linear-gradient(0deg, rgba(20,16,12,.38), rgba(20,16,12,.12) 35%, transparent); pointer-events:none; z-index:4; }
  .pg-num { position:absolute; bottom:10px; font-size:11px; color:rgba(40,35,30,.48); z-index:5; pointer-events:none; }
  .pg-num.left { left:14px; } .pg-num.right { right:14px; } .pg-num.center { left:50%; transform:translateX(-50%); }
  .item { position:absolute; transform-origin:center center; }
  .item img, .item video { width:100%; height:100%; object-fit:fill; display:block; }
  .item.mul { mix-blend-mode:multiply; }
  .item.note { white-space:pre-wrap; line-height:1.35; overflow:hidden; }
  .cover-card { position:relative; overflow:hidden; border-radius:4px 14px 14px 4px; box-shadow:10px 14px 40px rgba(0,0,0,.65); cursor:pointer; }
  .cover-spine { position:absolute; left:0; top:0; bottom:0; width:7.5%; background:linear-gradient(90deg,rgba(0,0,0,.4),rgba(255,255,255,.12) 45%,rgba(0,0,0,.42) 72%,transparent); pointer-events:none; z-index:3; }
  .cover-band { position:absolute; right:11%; top:0; bottom:0; width:5%; box-shadow:0 0 8px rgba(0,0,0,.5); z-index:4; pointer-events:none; }
  .cover-ribbon { position:absolute; left:22%; bottom:-26px; width:18px; height:30px; clip-path:polygon(0 0,100% 0,100% 100%,50% 72%,0 100%); z-index:0; }
  .cover-text { position:absolute; left:14%; right:18%; bottom:16%; z-index:5; }
  .cover-title { font-weight:700; line-height:1.15; margin-bottom:6px; }
  .cover-sub { opacity:.76; }
  .flip-anim-rtl { animation:flipRTL .42s cubic-bezier(.22,.61,.36,1); }
  .flip-anim-ltr { animation:flipLTR .42s cubic-bezier(.22,.61,.36,1); }
  .flip-anim-btt { animation:flipBTT .42s cubic-bezier(.22,.61,.36,1); }
  .flip-anim-ttb { animation:flipTTB .42s cubic-bezier(.22,.61,.36,1); }
  @keyframes flipRTL { 0%{transform:rotateY(18deg) scale(.985);opacity:.82} 100%{transform:rotateY(0) scale(1);opacity:1} }
  @keyframes flipLTR { 0%{transform:rotateY(-18deg) scale(.985);opacity:.82} 100%{transform:rotateY(0) scale(1);opacity:1} }
  @keyframes flipBTT { 0%{transform:rotateX(-18deg) scale(.985);opacity:.82} 100%{transform:rotateX(0) scale(1);opacity:1} }
  @keyframes flipTTB { 0%{transform:rotateX(18deg) scale(.985);opacity:.82} 100%{transform:rotateX(0) scale(1);opacity:1} }
  .hud { position:fixed; bottom:18px; left:50%; transform:translateX(-50%); display:flex; align-items:center; gap:6px; background:var(--pill); border:1px solid var(--border); border-radius:999px; padding:6px 12px; backdrop-filter:blur(16px); z-index:50; box-shadow:0 10px 30px rgba(0,0,0,.5); }
  .hud button { background:transparent; color:#f2f2f7; border:none; border-radius:999px; padding:6px 11px; font-size:13px; font-weight:600; cursor:pointer; }
  .hud button:hover { background:rgba(255,255,255,.12); }
  .hud .sep { width:1px; height:18px; background:rgba(255,255,255,.14); margin:0 2px; }
  .hud .lbl { font-size:12px; color:#aeaeb2; padding:0 6px; min-width:92px; text-align:center; }
  .overview { position:fixed; inset:0; background:rgba(10,10,14,.92); backdrop-filter:blur(14px); display:none; flex-direction:column; padding:24px; z-index:80; overflow:auto; }
  .overview.open { display:flex; }
  .ov-grid { display:grid; grid-template-columns:repeat(auto-fill,minmax(170px,1fr)); gap:16px; margin-top:16px; }
  .ov-card { background:#181822; border:1px solid var(--border); border-radius:12px; padding:10px; cursor:pointer; text-align:center; }
  .ov-card:hover { border-color:var(--accent); }
</style>
</head>
<body>
<div class="stage" id="stage">
  <div class="book-wrap" id="bookWrap"></div>
</div>
<div class="hud">
  <button id="prevBtn" title="Previous">◀</button>
  <span class="lbl" id="pageLbl">Cover</span>
  <button id="nextBtn" title="Next">▶</button>
  <span class="sep"></span>
  <button id="coverBtn">Cover</button>
  <button id="ovBtn">Pages</button>
  <button id="zoomBtn">Zoom</button>
</div>
<div class="overview" id="overview">
  <div style="display:flex;justify-content:space-between;align-items:center">
    <h2 id="ovTitle">Pages</h2>
    <button onclick="toggleOverview(false)" style="background:#262634;color:#fff;border:none;border-radius:10px;padding:8px 14px;cursor:pointer">Close</button>
  </div>
  <div class="ov-grid" id="ovGrid"></div>
</div>
<script>
const BOOK = __JSON_PAYLOAD__;
const isSpread = BOOK.layoutMode === 0;
const isVert = BOOK.flipDir === 2 || BOOK.flipDir === 3;
const totalSpreads = isSpread ? Math.ceil(BOOK.pages.length / 2) : BOOK.pages.length;
let viewIndex = -1; // -1 = Cover, 0..totalSpreads-1 = Spreads, totalSpreads = Back Cover
let zoomed = false;

function fontFor(style) {
  if (style === 1) return 'Georgia, "Times New Roman", serif';
  if (style === 2) return '"JetBrains Mono", ui-monospace, monospace';
  return '-apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif';
}

function calcDims() {
  const vw = window.innerWidth - 64;
  const vh = window.innerHeight - 130;
  const aspect = BOOK.pageW / Math.max(1, BOOK.pageH);
  let pw, ph;
  if (viewIndex === -1 || viewIndex === totalSpreads || !isSpread) {
    ph = vh; pw = ph * aspect;
    if (pw > vw) { pw = vw; ph = pw / aspect; }
  } else if (isVert) {
    ph = vh / 2; pw = ph * aspect;
    if (pw > vw) { pw = vw; ph = pw / aspect; }
  } else {
    ph = vh; pw = ph * aspect;
    if (pw * 2 > vw) { pw = vw / 2; ph = pw / aspect; }
  }
  return { pw: Math.max(160, Math.floor(pw)), ph: Math.max(160, Math.floor(ph)) };
}

function buildPageEl(idx, pw, ph, spineClass, cornerRadiusCss, numAlign) {
  const pg = BOOK.pages[idx];
  const el = document.createElement('div');
  el.className = 'page ' + (pg && pg.grain ? 'grain ' : '') + spineClass;
  el.style.width = pw + 'px';
  el.style.height = ph + 'px';
  el.style.background = pg ? pg.bg : BOOK.paperColor;
  el.style.borderRadius = cornerRadiusCss;
  if (!pg) return el;

  for (const it of pg.items) {
    const box = document.createElement('div');
    box.className = 'item' + (it.mul ? ' mul' : '') + (it.kind === 3 ? ' note' : '');
    box.style.left = (it.x * 100) + '%';
    box.style.top = (it.y * 100) + '%';
    box.style.width = (it.w * 100) + '%';
    box.style.height = (it.h * 100) + '%';
    box.style.opacity = it.op;
    if (it.rot) box.style.transform = 'rotate(' + it.rot + 'deg)';
    if (it.kind === 3) {
      box.style.color = it.textColor;
      box.style.fontFamily = fontFor(BOOK.cover.fontStyle);
      box.style.fontWeight = it.bold ? '700' : '400';
      box.style.fontSize = Math.max(10, Math.round(it.fontSize * (ph / 900))) + 'px';
      box.textContent = it.text;
    } else if (it.kind === 2 && it.src) {
      const v = document.createElement('video');
      v.src = it.src;
      if (it.poster) v.poster = it.poster;
      v.autoplay = true; v.loop = true; v.muted = true; v.playsInline = true; v.controls = false;
      v.addEventListener('click', (e) => { e.stopPropagation(); v.paused ? v.play() : v.pause(); });
      box.appendChild(v);
    } else if (it.src) {
      const im = document.createElement('img');
      im.src = it.src; im.draggable = false;
      box.appendChild(im);
    }
    el.appendChild(box);
  }
  const num = document.createElement('div');
  num.className = 'pg-num ' + numAlign;
  num.textContent = String(idx + 1);
  el.appendChild(num);
  return el;
}

function render(animDir) {
  const wrap = document.getElementById('bookWrap');
  wrap.innerHTML = '';
  const { pw, ph } = calcDims();
  const r = BOOK.roundedCorners ? Math.round(Math.min(pw, ph) * 0.038) : 0;

  if (viewIndex === -1) {
    const cov = document.createElement('div');
    cov.className = 'cover-card';
    cov.style.width = pw + 'px'; cov.style.height = ph + 'px';
    cov.style.background = 'linear-gradient(135deg, ' + BOOK.cover.coverColor + ', #111)';
    cov.style.fontFamily = fontFor(BOOK.cover.fontStyle);
    cov.onclick = () => step(1);
    if (BOOK.cover.coverImage) {
      const im = document.createElement('img');
      im.src = BOOK.cover.coverImage;
      im.style.position = 'absolute'; im.style.objectFit = 'cover'; im.style.opacity = BOOK.cover.coverImageOpacity;
      if (BOOK.cover.coverImageFit === 1) { im.style.inset = '0'; im.style.width='100%'; im.style.height='100%'; }
      else if (BOOK.cover.coverImageFit === 2) { im.style.left='0'; im.style.top='0'; im.style.width='100%'; im.style.height='56%'; }
      else { im.style.left='14%'; im.style.top='13%'; im.style.width='72%'; im.style.height='52%'; im.style.borderRadius='8px'; }
      cov.appendChild(im);
    }
    const sp = document.createElement('div'); sp.className = 'cover-spine'; cov.appendChild(sp);
    if (BOOK.cover.showElasticBand) {
      const bd = document.createElement('div'); bd.className = 'cover-band'; bd.style.background = BOOK.cover.bandColor; cov.appendChild(bd);
    }
    const tx = document.createElement('div'); tx.className = 'cover-text'; tx.style.color = BOOK.cover.textColor;
    tx.innerHTML = '<div class="cover-title" style="font-size:' + Math.max(16, Math.round(pw*0.085)) + 'px"></div><div class="cover-sub" style="font-size:' + Math.max(11, Math.round(pw*0.045)) + 'px"></div>';
    tx.querySelector('.cover-title').textContent = BOOK.title;
    tx.querySelector('.cover-sub').textContent = BOOK.subtitle || '';
    cov.appendChild(tx);
    if (BOOK.cover.showRibbon) {
      const rb = document.createElement('div'); rb.className = 'cover-ribbon'; rb.style.background = BOOK.cover.ribbonColor;
      wrap.appendChild(rb);
    }
    wrap.appendChild(cov);
    document.getElementById('pageLbl').textContent = 'Cover';
  } else if (viewIndex >= totalSpreads) {
    const back = document.createElement('div');
    back.className = 'cover-card';
    back.style.width = pw + 'px'; back.style.height = ph + 'px';
    back.style.background = BOOK.cover.coverColor;
    back.style.display = 'flex'; back.style.alignItems = 'flex-end'; back.style.justifyContent = 'center';
    back.style.paddingBottom = '28px'; back.style.color = BOOK.cover.textColor; back.style.opacity = '0.9';
    back.textContent = 'mCanvas Sketchbook';
    back.onclick = () => step(-1);
    wrap.appendChild(back);
    document.getElementById('pageLbl').textContent = 'Back Cover';
  } else {
    const shell = document.createElement('div');
    shell.className = 'book-shell' + (isVert ? ' vertical' : '');
    if (animDir) {
      const cls = isVert ? (animDir > 0 ? 'flip-anim-btt' : 'flip-anim-ttb')
                         : (animDir > 0 ? 'flip-anim-rtl' : 'flip-anim-ltr');
      shell.classList.add(cls);
    }
    if (isSpread) {
      let a = viewIndex * 2, b = viewIndex * 2 + 1;
      if (BOOK.flipDir === 1) [a, b] = [b, a];
      if (isVert) {
        shell.appendChild(buildPageEl(a, pw, ph, 'spine-bottom', `${r}px ${r}px 0 0`, 'center'));
        shell.appendChild(buildPageEl(b, pw, ph, 'spine-top', `0 0 ${r}px ${r}px`, 'center'));
      } else {
        shell.appendChild(buildPageEl(a, pw, ph, 'spine-right', `${r}px 0 0 ${r}px`, 'left'));
        shell.appendChild(buildPageEl(b, pw, ph, 'spine-left', `0 ${r}px ${r}px 0`, 'right'));
      }
      document.getElementById('pageLbl').textContent = `Spread ${viewIndex + 1} / ${totalSpreads}`;
    } else {
      shell.appendChild(buildPageEl(viewIndex, pw, ph, isVert ? 'spine-top' : 'spine-left', `${r}px`, 'center'));
      document.getElementById('pageLbl').textContent = `Page ${viewIndex + 1} / ${totalSpreads}`;
    }
    shell.addEventListener('click', (e) => {
      const rect = shell.getBoundingClientRect();
      const forward = isVert
        ? (BOOK.flipDir === 2 ? (e.clientY - rect.top) > rect.height * 0.5 : (e.clientY - rect.top) < rect.height * 0.5)
        : (BOOK.flipDir === 0 ? (e.clientX - rect.left) > rect.width * 0.5 : (e.clientX - rect.left) < rect.width * 0.5);
      step(forward ? 1 : -1);
    });
    wrap.appendChild(shell);
  }
  wrap.style.transform = zoomed ? 'scale(1.22)' : 'scale(1)';
}

function step(delta) {
  const next = Math.max(-1, Math.min(totalSpreads, viewIndex + delta));
  if (next === viewIndex) return;
  viewIndex = next;
  render(delta);
}

function toggleOverview(force) {
  const ov = document.getElementById('overview');
  const show = typeof force === 'boolean' ? force : !ov.classList.contains('open');
  ov.classList.toggle('open', show);
  if (show) {
    document.getElementById('ovTitle').textContent = BOOK.title + ' — Pages';
    const grid = document.getElementById('ovGrid');
    grid.innerHTML = '';
    const mk = (label, idx) => {
      const c = document.createElement('div');
      c.className = 'ov-card';
      c.textContent = label;
      c.onclick = () => { viewIndex = idx; toggleOverview(false); render(1); };
      grid.appendChild(c);
    };
    mk('Front Cover', -1);
    for (let i = 0; i < totalSpreads; ++i) mk(isSpread ? `Spread ${i+1}` : `Page ${i+1}`, i);
    mk('Back Cover', totalSpreads);
  }
}

document.getElementById('prevBtn').onclick = () => step(-1);
document.getElementById('nextBtn').onclick = () => step(1);
document.getElementById('coverBtn').onclick = () => { viewIndex = -1; render(-1); };
document.getElementById('ovBtn').onclick = () => toggleOverview();
document.getElementById('zoomBtn').onclick = () => { zoomed = !zoomed; document.getElementById('bookWrap').style.transform = zoomed ? 'scale(1.22)' : 'scale(1)'; };

window.addEventListener('keydown', (e) => {
  if (e.key === 'ArrowRight' || e.key === 'ArrowDown' || e.key === ' ') step(BOOK.flipDir === 1 || BOOK.flipDir === 3 ? -1 : 1);
  if (e.key === 'ArrowLeft' || e.key === 'ArrowUp') step(BOOK.flipDir === 1 || BOOK.flipDir === 3 ? 1 : -1);
  if (e.key === 'Escape') toggleOverview(false);
});
let touchStart = null;
window.addEventListener('touchstart', (e) => { touchStart = { x: e.touches[0].clientX, y: e.touches[0].clientY }; }, { passive: true });
window.addEventListener('touchend', (e) => {
  if (!touchStart) return;
  const dx = e.changedTouches[0].clientX - touchStart.x;
  const dy = e.changedTouches[0].clientY - touchStart.y;
  touchStart = null;
  if (isVert && Math.abs(dy) > 40) step((BOOK.flipDir === 2 ? dy < 0 : dy > 0) ? 1 : -1);
  else if (!isVert && Math.abs(dx) > 40) step((BOOK.flipDir === 0 ? dx < 0 : dx > 0) ? 1 : -1);
});
window.addEventListener('resize', () => render(0));
render(0);
</script>
</body>
</html>)HTML");

    html.replace(QStringLiteral("__TITLE__"), doc.cover.title.toHtmlEscaped());
    html.replace(QStringLiteral("__JSON_PAYLOAD__"), jsonPayload);

    QFile outFile(htmlPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = outFile.errorString();
        return false;
    }
    outFile.write(html.toUtf8());
    outFile.close();
    return true;
}

} // namespace MCanvasSketchbookExport
