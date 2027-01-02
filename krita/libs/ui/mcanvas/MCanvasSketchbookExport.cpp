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
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtMath>
#include <functional>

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

    // Title & Subtitle typography — multi-line wrapped & auto-fitted so complete text is ALWAYS visible (never elided!)
    const qreal leftInset = verticalBinding ? coverRect.width() * 0.09 : coverRect.width() * 0.14;
    const qreal rightInset = showElasticBand && !verticalBinding ? coverRect.width() * 0.19 : coverRect.width() * 0.10;
    const qreal textW = qMax(24.0, coverRect.width() - leftInset - rightInset);
    const qreal titleTop = coverImage.isNull()
                               ? coverRect.top() + coverRect.height() * 0.30
                               : coverRect.top() + coverRect.height() * 0.67;
    const qreal bottomLimit = verticalBinding && showElasticBand
                                  ? (coverRect.bottom() - coverRect.height() * 0.15)
                                  : (coverRect.bottom() - coverRect.height() * 0.06);
    const qreal availH = qMax(24.0, bottomLimit - titleTop);

    const QString cleanTitle = title.trimmed().isEmpty() ? QStringLiteral("Sketchbook") : title.trimmed();
    const QString cleanSub = subtitle.trimmed();
    const int wrapFlags = Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap;

    // Auto-scale title font down slightly if needed so every single character fits without clipping
    qreal titlePx = qBound(10.0, coverRect.width() * 0.095, 42.0);
    const qreal titleMaxH = cleanSub.isEmpty() ? availH : (availH * 0.62);
    QRectF measuredTitle;
    for (int attempt = 0; attempt < 10; ++attempt) {
        painter.setFont(coverFontForStyle(fontStyle, titlePx, true));
        measuredTitle = painter.fontMetrics().boundingRect(
            QRect(0, 0, qMax(16, int(textW)), 2000), wrapFlags, cleanTitle);
        if (measuredTitle.height() <= titleMaxH || titlePx <= 9.0) {
            break;
        }
        titlePx *= 0.88;
    }

    painter.setPen(textColor);
    const QRectF titleBox(coverRect.left() + leftInset, titleTop, textW, qMin(titleMaxH + 4.0, availH));
    painter.drawText(titleBox, wrapFlags, cleanTitle);

    if (!cleanSub.isEmpty()) {
        const qreal gap = qBound(3.0, coverRect.height() * 0.015, 8.0);
        const qreal subTop = titleTop + qMin(measuredTitle.height(), titleMaxH) + gap;
        const qreal subMaxH = qMax(12.0, bottomLimit - subTop);

        qreal subPx = qBound(7.5, coverRect.width() * 0.052, 20.0);
        for (int attempt = 0; attempt < 10; ++attempt) {
            painter.setFont(coverFontForStyle(fontStyle, subPx, false));
            const QRectF measuredSub = painter.fontMetrics().boundingRect(
                QRect(0, 0, qMax(16, int(textW)), 2000), wrapFlags, cleanSub);
            if (measuredSub.height() <= subMaxH || subPx <= 7.0) {
                break;
            }
            subPx *= 0.88;
        }

        QColor subCol = textColor;
        subCol.setAlpha(195);
        painter.setPen(subCol);
        const QRectF subBox(coverRect.left() + leftInset, subTop, textW, subMaxH + 4.0);
        painter.drawText(subBox, wrapFlags, cleanSub);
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

static void paintPaperTemplate(QPainter &painter,
                               const QRectF &pageRect,
                               MCanvasPaperTemplate tpl,
                               const QColor &paperCol)
{
    if (tpl == MCanvasPaperTemplate::Blank) {
        return;
    }
    painter.save();
    const bool dark = (paperCol.lightness() < 120);
    const QColor ink = dark ? QColor(235, 235, 245, 42) : QColor(42, 36, 30, 44);
    const QColor panelInk = dark ? QColor(235, 235, 245, 95) : QColor(36, 32, 28, 120);
    const qreal marginX = pageRect.width() * 0.065;
    const qreal marginY = pageRect.height() * 0.055;
    const QRectF inner = pageRect.adjusted(marginX, marginY, -marginX, -marginY);

    if (tpl == MCanvasPaperTemplate::DotGrid) {
        const qreal step = qMax(10.0, pageRect.width() / 22.0);
        const qreal dotR = qBound(0.8, pageRect.width() * 0.0022, 2.2);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink.darker(115));
        for (qreal y = inner.top(); y <= inner.bottom() + 0.5; y += step) {
            for (qreal x = inner.left(); x <= inner.right() + 0.5; x += step) {
                painter.drawEllipse(QPointF(x, y), dotR, dotR);
            }
        }
    } else if (tpl == MCanvasPaperTemplate::SquareGrid) {
        const qreal step = qMax(10.0, pageRect.width() / 22.0);
        painter.setPen(QPen(ink, qMax(0.6, pageRect.width() * 0.0012)));
        for (qreal x = inner.left(); x <= inner.right() + 0.5; x += step) {
            painter.drawLine(QPointF(x, inner.top()), QPointF(x, inner.bottom()));
        }
        for (qreal y = inner.top(); y <= inner.bottom() + 0.5; y += step) {
            painter.drawLine(QPointF(inner.left(), y), QPointF(inner.right(), y));
        }
    } else if (tpl == MCanvasPaperTemplate::Lined) {
        const qreal step = qMax(12.0, pageRect.height() / 24.0);
        painter.setPen(QPen(ink, qMax(0.6, pageRect.width() * 0.0014)));
        for (qreal y = inner.top() + step; y <= inner.bottom(); y += step) {
            painter.drawLine(QPointF(inner.left(), y), QPointF(inner.right(), y));
        }
        // Subtle vertical notebook margin line
        QColor marginCol = dark ? QColor(248, 113, 113, 45) : QColor(185, 58, 58, 48);
        painter.setPen(QPen(marginCol, qMax(0.7, pageRect.width() * 0.0015)));
        const qreal mx = inner.left() + inner.width() * 0.08;
        painter.drawLine(QPointF(mx, inner.top()), QPointF(mx, inner.bottom()));
    } else if (tpl == MCanvasPaperTemplate::Isometric) {
        painter.setClipRect(inner);
        const qreal step = qMax(14.0, pageRect.width() / 16.0);
        painter.setPen(QPen(ink, qMax(0.6, pageRect.width() * 0.0012)));
        // Vertical lines
        for (qreal x = inner.left(); x <= inner.right() + step; x += step) {
            painter.drawLine(QPointF(x, inner.top()), QPointF(x, inner.bottom()));
        }
        // +/- 30 degree diagonals
        const qreal dy = inner.width() * 0.57735;
        const qreal diagStep = step * 1.1547;
        for (qreal y = inner.top() - dy; y <= inner.bottom() + dy; y += diagStep) {
            painter.drawLine(QPointF(inner.left(), y), QPointF(inner.right(), y + dy));
            painter.drawLine(QPointF(inner.left(), y + dy), QPointF(inner.right(), y));
        }
    } else if (tpl == MCanvasPaperTemplate::Storyboard2x2) {
        const qreal gapX = inner.width() * 0.055;
        const qreal gapY = inner.height() * 0.065;
        const qreal pw = (inner.width() - gapX) * 0.5;
        const qreal ph = pw * (9.0 / 16.0);
        const qreal noteH = qMax(16.0, inner.height() * 0.09);
        const qreal totalH = ph * 2.0 + noteH * 2.0 + gapY * 1.5;
        const qreal startY = inner.top() + qMax(0.0, (inner.height() - totalH) * 0.45);
        const qreal penW = qMax(1.0, pageRect.width() * 0.0022);

        for (int row = 0; row < 2; ++row) {
            for (int col = 0; col < 2; ++col) {
                const qreal x = inner.left() + col * (pw + gapX);
                const qreal y = startY + row * (ph + noteH + gapY);
                const QRectF frame(x, y, pw, ph);
                painter.setPen(QPen(panelInk, penW));
                painter.setBrush(Qt::NoBrush);
                painter.drawRect(frame);

                // Caption lines underneath each 16:9 storyboard frame
                painter.setPen(QPen(ink, qMax(0.6, penW * 0.55)));
                for (int l = 1; l <= 2; ++l) {
                    const qreal ly = frame.bottom() + (noteH * 0.42) * l;
                    painter.drawLine(QPointF(x, ly), QPointF(x + pw, ly));
                }
            }
        }
    } else if (tpl == MCanvasPaperTemplate::Comic3Panel) {
        const qreal gap = qMax(8.0, inner.height() * 0.028);
        const qreal penW = qMax(1.2, pageRect.width() * 0.0028);
        painter.setPen(QPen(panelInk, penW));
        painter.setBrush(Qt::NoBrush);

        const qreal h1 = inner.height() * 0.30;
        const qreal h2 = inner.height() * 0.34;
        const qreal h3 = inner.height() - h1 - h2 - gap * 2.0;

        // Top wide establishing panel
        painter.drawRect(QRectF(inner.left(), inner.top(), inner.width(), h1));
        // Middle split 2-column panels
        const qreal midY = inner.top() + h1 + gap;
        const qreal wLeft = inner.width() * 0.46;
        painter.drawRect(QRectF(inner.left(), midY, wLeft, h2));
        painter.drawRect(QRectF(inner.left() + wLeft + gap, midY, inner.width() - wLeft - gap, h2));
        // Bottom full-width impact panel
        painter.drawRect(QRectF(inner.left(), midY + h2 + gap, inner.width(), qMax(10.0, h3)));
    }
    painter.restore();
}

static void paintWashiStrip(QPainter &painter, const QRectF &stripRect, qreal angleDeg, const QColor &tapeColor)
{
    painter.save();
    painter.translate(stripRect.center());
    painter.rotate(angleDeg);
    const QRectF local(-stripRect.width() * 0.5, -stripRect.height() * 0.5, stripRect.width(), stripRect.height());

    // Subtle jagged torn-paper left/right edges
    QPainterPath path;
    const qreal jag = qMax(1.5, local.height() * 0.14);
    path.moveTo(local.left(), local.top());
    path.lineTo(local.right(), local.top());
    path.lineTo(local.right() - jag, local.top() + local.height() * 0.33);
    path.lineTo(local.right(), local.top() + local.height() * 0.66);
    path.lineTo(local.right() - jag, local.bottom());
    path.lineTo(local.left(), local.bottom());
    path.lineTo(local.left() + jag, local.top() + local.height() * 0.66);
    path.lineTo(local.left(), local.top() + local.height() * 0.33);
    path.closeSubpath();

    painter.setPen(QPen(QColor(255, 255, 255, 55), 0.7));
    painter.setBrush(tapeColor);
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
               bool roundedOuterCorners,
               const QString &skipItemId)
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

    // 2b. Optional paper template (Dot Grid, Graph, Lined, Isometric, Storyboard, Comic)
    paintPaperTemplate(painter, pageRect, pg.paperTemplate, paperCol);

    // 3. Placed items (images, animated GIF frames, video frames/posters, text notes)
    for (const MCanvasSketchbookItem &it : pg.items) {
        if (!skipItemId.isEmpty() && it.id == skipItemId) {
            continue;
        }
        const QRectF itemRect(
            pageRect.left() + it.x * pageRect.width(),
            pageRect.top() + it.y * pageRect.height(),
            it.w * pageRect.width(),
            it.h * pageRect.height());

        painter.save();
        painter.setOpacity(qBound(0.05, it.opacity, 1.0));
        if (qAbs(it.rotation) > 0.01) {
            painter.translate(itemRect.center());
            painter.rotate(it.rotation);
            painter.translate(-itemRect.center());
        }

        // Optional behind-item frame (Polaroid / Clean Gallery Border)
        QRectF mediaRect = itemRect;
        if (it.kind != MCanvasBookMediaKind::TextNote && it.frameStyle == MCanvasItemFrameStyle::Polaroid) {
            const qreal pad = qBound(4.0, qMin(itemRect.width(), itemRect.height()) * 0.055, 16.0);
            const qreal botPad = pad * 2.7;
            const QRectF frameR = itemRect.adjusted(-pad, -pad, pad, botPad);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 48));
            painter.drawRoundedRect(frameR.translated(2.5, 4.5), 2.5, 2.5);
            painter.setBrush(QColor("#FAF8F4"));
            painter.setPen(QPen(QColor(0, 0, 0, 26), 0.9));
            painter.drawRoundedRect(frameR, 2.0, 2.0);
        } else if (it.kind != MCanvasBookMediaKind::TextNote && it.frameStyle == MCanvasItemFrameStyle::CleanBorder) {
            const qreal pad = qBound(3.0, qMin(itemRect.width(), itemRect.height()) * 0.032, 10.0);
            const QRectF frameR = itemRect.adjusted(-pad, -pad, pad, pad);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 38));
            painter.drawRect(frameR.translated(2.0, 3.0));
            painter.setBrush(QColor("#FFFFFF"));
            painter.setPen(QPen(QColor(30, 28, 26, 48), 1.0));
            painter.drawRect(frameR);
        }

        if (it.multiplyBlend && it.kind != MCanvasBookMediaKind::TextNote) {
            painter.setCompositionMode(QPainter::CompositionMode_Multiply);
        }

        if (it.kind == MCanvasBookMediaKind::TextNote) {
            QFont tf = coverFontForStyle(doc.cover.fontStyle,
                                         qMax(9.0, it.fontSize * (pageRect.height() / 900.0)),
                                         it.bold);
            painter.setFont(tf);
            painter.setPen(it.textColor);
            painter.drawText(mediaRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, it.text);
        } else {
            const QImage img = resolvedImages.value(it.id);
            if (!img.isNull()) {
                painter.drawImage(mediaRect, img);
            } else {
                // Clean placeholder if asset missing or video has no ffmpeg poster
                painter.fillRect(mediaRect, QColor(30, 30, 38, 220));
                painter.setPen(QColor("#E5E5EA"));
                QFont pf;
                pf.setPixelSize(qMax(10, qRound(mediaRect.height() * 0.08)));
                painter.setFont(pf);
                const QString label = (it.kind == MCanvasBookMediaKind::Video)
                                          ? QStringLiteral("▶  %1").arg(it.originalName)
                                          : it.originalName;
                painter.drawText(mediaRect, Qt::AlignCenter | Qt::TextWordWrap, label);
            }

            // Subtle video badge on static/PDF render or corner indicator
            if (it.kind == MCanvasBookMediaKind::Video) {
                const qreal sz = qBound(18.0, qMin(mediaRect.width(), mediaRect.height()) * 0.14, 34.0);
                const QRectF bRect(mediaRect.right() - sz - 6.0, mediaRect.bottom() - sz - 6.0, sz, sz);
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

            // Washi tape decorative overlays (always SourceOver so tape stays translucent pastel)
            if (it.frameStyle == MCanvasItemFrameStyle::WashiTop) {
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
                const qreal tw = qBound(28.0, mediaRect.width() * 0.34, 96.0);
                const qreal th = qBound(10.0, mediaRect.height() * 0.085, 22.0);
                const QRectF tapeR(mediaRect.center().x() - tw * 0.5, mediaRect.top() - th * 0.45, tw, th);
                paintWashiStrip(painter, tapeR, -3.5, QColor(186, 170, 228, 165));
            } else if (it.frameStyle == MCanvasItemFrameStyle::WashiCorners) {
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
                const qreal tw = qBound(24.0, qMin(mediaRect.width(), mediaRect.height()) * 0.28, 72.0);
                const qreal th = qBound(9.0, tw * 0.28, 18.0);
                const QRectF tlR(mediaRect.left() - tw * 0.28, mediaRect.top() + th * 0.15, tw, th);
                const QRectF brR(mediaRect.right() - tw * 0.72, mediaRect.bottom() - th * 1.15, tw, th);
                paintWashiStrip(painter, tlR, -38.0, QColor(225, 198, 152, 175));
                paintWashiStrip(painter, brR, -38.0, QColor(168, 206, 190, 175));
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

QImage renderPageBackgroundImage(const MCanvasSketchbookDoc &doc,
                                 int pageIndex,
                                 const QSize &pixelSize)
{
    const int w = qMax(16, pixelSize.width());
    const int h = qMax(16, pixelSize.height());
    QImage bg(w, h, QImage::Format_ARGB32);
    const bool validPg = (pageIndex >= 0 && pageIndex < doc.pages.size());
    const QColor paperCol = (validPg && doc.pages[pageIndex].useCustomBg)
                                ? doc.pages[pageIndex].customBgColor
                                : doc.paperColor;
    bg.fill(paperCol);

    QPainter p(&bg);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF pageRect(0.0, 0.0, w, h);

    if (doc.paperGrain && (!validPg || doc.pages[pageIndex].showPaperGrain)) {
        p.drawTiledPixmap(pageRect, paperGrainTile());
    }
    if (validPg) {
        paintPaperTemplate(p, pageRect, doc.pages[pageIndex].paperTemplate, paperCol);
    }
    return bg;
}

QImage renderSingleItemLayerImage(const MCanvasSketchbookDoc &doc,
                                  const MCanvasSketchbookItem &it,
                                  const QSize &pagePixelSize,
                                  const QImage &resolvedImg,
                                  QPoint *outOffset)
{
    const int pw = qMax(16, pagePixelSize.width());
    const int ph = qMax(16, pagePixelSize.height());
    const QRectF itemRect(it.x * pw, it.y * ph, it.w * pw, it.h * ph);

    // Extra padding for Polaroid/Washi/Gallery borders and drop shadows
    qreal pad = 8.0;
    qreal botExtra = 8.0;
    if (it.kind != MCanvasBookMediaKind::TextNote) {
        if (it.frameStyle == MCanvasItemFrameStyle::Polaroid) {
            pad = qBound(6.0, qMin(itemRect.width(), itemRect.height()) * 0.065, 24.0) + 10.0;
            botExtra = pad * 2.8;
        } else if (it.frameStyle == MCanvasItemFrameStyle::CleanBorder) {
            pad = qBound(4.0, qMin(itemRect.width(), itemRect.height()) * 0.04, 16.0) + 8.0;
            botExtra = pad;
        } else if (it.frameStyle == MCanvasItemFrameStyle::WashiTop ||
                   it.frameStyle == MCanvasItemFrameStyle::WashiCorners) {
            pad = qBound(14.0, qMin(itemRect.width(), itemRect.height()) * 0.14, 48.0);
            botExtra = pad;
        }
    }

    QRectF expanded = itemRect.adjusted(-pad, -pad, pad, botExtra);
    QTransform rotTx;
    rotTx.translate(itemRect.center().x(), itemRect.center().y());
    rotTx.rotate(it.rotation);
    rotTx.translate(-itemRect.center().x(), -itemRect.center().y());
    const QRectF boundF = (qAbs(it.rotation) > 0.01) ? rotTx.mapRect(expanded) : expanded;
    const QRect layerRect = boundF.toAlignedRect();

    if (layerRect.width() < 2 || layerRect.height() < 2) {
        if (outOffset) *outOffset = QPoint(0, 0);
        return QImage();
    }

    QImage out(layerRect.size(), QImage::Format_ARGB32);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.translate(-layerRect.topLeft());

    if (qAbs(it.rotation) > 0.01) {
        painter.translate(itemRect.center());
        painter.rotate(it.rotation);
        painter.translate(-itemRect.center());
    }

    // Behind-item decorative frame (opacity & Multiply are preserved natively on the KisPaintLayer!)
    if (it.kind != MCanvasBookMediaKind::TextNote && it.frameStyle == MCanvasItemFrameStyle::Polaroid) {
        const qreal fpad = qBound(4.0, qMin(itemRect.width(), itemRect.height()) * 0.055, 20.0);
        const QRectF frameR = itemRect.adjusted(-fpad, -fpad, fpad, fpad * 2.7);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 48));
        painter.drawRoundedRect(frameR.translated(3.0, 5.0), 3.0, 3.0);
        painter.setBrush(QColor("#FAF8F4"));
        painter.setPen(QPen(QColor(0, 0, 0, 26), 1.0));
        painter.drawRoundedRect(frameR, 2.5, 2.5);
    } else if (it.kind != MCanvasBookMediaKind::TextNote && it.frameStyle == MCanvasItemFrameStyle::CleanBorder) {
        const qreal fpad = qBound(3.0, qMin(itemRect.width(), itemRect.height()) * 0.032, 12.0);
        const QRectF frameR = itemRect.adjusted(-fpad, -fpad, fpad, fpad);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 38));
        painter.drawRect(frameR.translated(2.5, 3.5));
        painter.setBrush(QColor("#FFFFFF"));
        painter.setPen(QPen(QColor(30, 28, 26, 48), 1.2));
        painter.drawRect(frameR);
    }

    if (it.kind == MCanvasBookMediaKind::TextNote) {
        QFont tf = coverFontForStyle(doc.cover.fontStyle,
                                     qMax(12.0, it.fontSize * (qreal(ph) / 900.0)),
                                     it.bold);
        painter.setFont(tf);
        painter.setPen(it.textColor);
        painter.drawText(itemRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, it.text);
    } else if (!resolvedImg.isNull()) {
        painter.drawImage(itemRect, resolvedImg);
    }

    // Washi tape decorative overlays
    if (it.kind != MCanvasBookMediaKind::TextNote && it.frameStyle == MCanvasItemFrameStyle::WashiTop) {
        const qreal tw = qBound(32.0, itemRect.width() * 0.34, 180.0);
        const qreal th = qBound(12.0, itemRect.height() * 0.085, 42.0);
        const QRectF tapeR(itemRect.center().x() - tw * 0.5, itemRect.top() - th * 0.45, tw, th);
        paintWashiStrip(painter, tapeR, -3.5, QColor(186, 170, 228, 165));
    } else if (it.kind != MCanvasBookMediaKind::TextNote && it.frameStyle == MCanvasItemFrameStyle::WashiCorners) {
        const qreal tw = qBound(28.0, qMin(itemRect.width(), itemRect.height()) * 0.28, 140.0);
        const qreal th = qBound(11.0, tw * 0.28, 34.0);
        const QRectF tlR(itemRect.left() - tw * 0.28, itemRect.top() + th * 0.15, tw, th);
        const QRectF brR(itemRect.right() - tw * 0.72, itemRect.bottom() - th * 1.15, tw, th);
        paintWashiStrip(painter, tlR, -38.0, QColor(225, 198, 152, 175));
        paintWashiStrip(painter, brR, -38.0, QColor(168, 206, 190, 175));
    }

    if (outOffset) {
        *outOffset = layerRect.topLeft();
    }
    return out;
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
        po.insert(QStringLiteral("tpl"), int(pg.paperTemplate));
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
            io.insert(QStringLiteral("frame"), int(it.frameStyle));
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
  html,body { width:100%; height:100%; overflow:hidden; background:radial-gradient(circle at 50% 42%, #1d1d27 0%, #0c0c10 74%); color:#f2f2f7; font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif; }
  .stage { width:100%; height:100%; display:flex; flex-direction:column; align-items:center; justify-content:center; padding:24px 20px 84px; perspective:2200px; }
  .book-wrap { position:relative; display:flex; align-items:center; justify-content:center; transition:transform .3s ease; transform-style:preserve-3d; }
  .book-shell { position:relative; border-radius:14px; box-shadow:0 30px 76px rgba(0,0,0,.72), 0 6px 20px rgba(0,0,0,.48); background:#17161d; padding:6px; transform-style:preserve-3d; }
  .book-inner { position:relative; display:flex; transform-style:preserve-3d; }
  .book-shell.vertical .book-inner { flex-direction:column; }
  .page { position:relative; overflow:hidden; background:#F4EFE6; flex-shrink:0; }
  .page.grain::after { content:""; position:absolute; inset:0; pointer-events:none; opacity:.09; background-image:radial-gradient(#3a2f20 .7px, transparent .7px); background-size:6px 6px; z-index:2; }
  .spine-left::before { content:""; position:absolute; left:0; top:0; bottom:0; width:10%; background:linear-gradient(90deg, rgba(20,16,12,.36), rgba(20,16,12,.11) 36%, transparent); pointer-events:none; z-index:4; }
  .spine-right::before { content:""; position:absolute; right:0; top:0; bottom:0; width:10%; background:linear-gradient(270deg, rgba(20,16,12,.40), rgba(20,16,12,.13) 36%, transparent); pointer-events:none; z-index:4; }
  .spine-top::before { content:""; position:absolute; left:0; right:0; top:0; height:10%; background:linear-gradient(180deg, rgba(20,16,12,.36), rgba(20,16,12,.11) 36%, transparent); pointer-events:none; z-index:4; }
  .spine-bottom::before { content:""; position:absolute; left:0; right:0; bottom:0; height:10%; background:linear-gradient(0deg, rgba(20,16,12,.40), rgba(20,16,12,.13) 36%, transparent); pointer-events:none; z-index:4; }
  .pg-num { position:absolute; bottom:10px; font-size:11px; color:rgba(40,35,30,.50); z-index:5; pointer-events:none; }
  .pg-num.left { left:14px; } .pg-num.right { right:14px; } .pg-num.center { left:50%; transform:translateX(-50%); }
  .item { position:absolute; transform-origin:center center; z-index:1; }
  .item img, .item video { width:100%; height:100%; object-fit:fill; display:block; }
  .item.mul { mix-blend-mode:multiply; }
  .item.note { white-space:pre-wrap; line-height:1.35; overflow:hidden; }
  .item.frame-polaroid { padding:6px 6px 20px; background:#FAF8F4; border:1px solid rgba(0,0,0,.12); box-shadow:2px 5px 14px rgba(0,0,0,.22); border-radius:2px; }
  .item.frame-border { padding:4px; background:#FFFFFF; border:1px solid rgba(30,28,26,.22); box-shadow:1px 3px 10px rgba(0,0,0,.16); }
  .washi-top { position:absolute; top:-8px; left:33%; width:34%; height:14px; background:rgba(186,170,228,.66); transform:rotate(-3.5deg); pointer-events:none; z-index:6; }
  .washi-tl { position:absolute; top:2px; left:-10px; width:36px; height:12px; background:rgba(225,198,152,.70); transform:rotate(-38deg); pointer-events:none; z-index:6; }
  .washi-br { position:absolute; bottom:2px; right:-10px; width:36px; height:12px; background:rgba(168,206,190,.70); transform:rotate(-38deg); pointer-events:none; z-index:6; }
  .tpl-dot { background-image:radial-gradient(rgba(42,36,30,.22) 1.1px, transparent 1.1px); background-size:18px 18px; }
  .tpl-grid { background-image:linear-gradient(to right, rgba(42,36,30,.14) 1px, transparent 1px), linear-gradient(to bottom, rgba(42,36,30,.14) 1px, transparent 1px); background-size:18px 18px; }
  .tpl-lined { background-image:linear-gradient(to bottom, transparent 94%, rgba(42,36,30,.18) 95%); background-size:100% 22px; }
  .tpl-iso { background-image:linear-gradient(30deg, rgba(42,36,30,.12) 1px, transparent 1px), linear-gradient(150deg, rgba(42,36,30,.12) 1px, transparent 1px); background-size:24px 14px; }
  .book-ribbon { position:absolute; left:50%; transform:translateX(-50%); bottom:-22px; width:16px; height:26px; clip-path:polygon(0 0,100% 0,100% 100%,50% 70%,0 100%); z-index:-1; }
  /* True 3D Spine-Hinged Turning Leaf */
  .turn-leaf { position:absolute; transform-style:preserve-3d; z-index:20; pointer-events:none; will-change:transform; transition:transform .62s cubic-bezier(.38,.05,.22,1); }
  .leaf-face { position:absolute; inset:0; backface-visibility:hidden; -webkit-backface-visibility:hidden; overflow:hidden; transform:translateZ(0.6px); }
  .leaf-face.back-h { transform:rotateY(180deg) translateZ(0.6px); }
  .leaf-face.back-v { transform:rotateX(180deg) translateZ(0.6px); }
  .leaf-shade { position:absolute; inset:0; pointer-events:none; z-index:10; opacity:0; transition:opacity .62s ease; }
  .under-shadow { position:absolute; inset:0; pointer-events:none; z-index:15; opacity:0; transition:opacity .62s ease; }
  .cover-card { position:relative; overflow:hidden; border-radius:4px 14px 14px 4px; box-shadow:12px 18px 46px rgba(0,0,0,.68); cursor:pointer; transform-style:preserve-3d; transition:transform .52s cubic-bezier(.38,.05,.22,1), opacity .42s ease; }
  .cover-spine { position:absolute; left:0; top:0; bottom:0; width:7.5%; background:linear-gradient(90deg,rgba(0,0,0,.42),rgba(255,255,255,.12) 45%,rgba(0,0,0,.44) 72%,transparent); pointer-events:none; z-index:3; }
  .cover-band { position:absolute; right:11%; top:0; bottom:0; width:5%; box-shadow:0 0 8px rgba(0,0,0,.5); z-index:4; pointer-events:none; }
  .cover-ribbon { position:absolute; left:22%; bottom:-26px; width:18px; height:30px; clip-path:polygon(0 0,100% 0,100% 100%,50% 72%,0 100%); z-index:0; }
  .cover-text { position:absolute; left:14%; right:18%; bottom:16%; z-index:5; }
  .cover-title { font-weight:700; line-height:1.15; margin-bottom:6px; }
  .cover-sub { opacity:.76; }
  .hud { position:fixed; bottom:18px; left:50%; transform:translateX(-50%); display:flex; align-items:center; gap:6px; background:var(--pill); border:1px solid var(--border); border-radius:999px; padding:6px 12px; backdrop-filter:blur(16px); z-index:50; box-shadow:0 10px 30px rgba(0,0,0,.5); }
  .hud button { background:transparent; color:#f2f2f7; border:none; border-radius:999px; padding:6px 11px; font-size:13px; font-weight:600; cursor:pointer; }
  .hud button:hover { background:rgba(255,255,255,.12); }
  .hud .sep { width:1px; height:18px; background:rgba(255,255,255,.14); margin:0 2px; }
  .hud .lbl { font-size:12px; color:#aeaeb2; padding:0 6px; min-width:98px; text-align:center; }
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
let viewIndex = -1;
let zoomed = false;
let isAnimating = false;

function fontFor(style) {
  if (style === 1) return 'Georgia, "Times New Roman", serif';
  if (style === 2) return '"JetBrains Mono", ui-monospace, monospace';
  return '-apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif';
}

function calcDims(forIndex) {
  const idx = (typeof forIndex === 'number') ? forIndex : viewIndex;
  const vw = window.innerWidth - 64;
  const vh = window.innerHeight - 130;
  const aspect = BOOK.pageW / Math.max(1, BOOK.pageH);
  let pw, ph;
  if (idx === -1 || idx === totalSpreads || !isSpread) {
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

function spreadPagesFor(sIdx) {
  if (!isSpread) return [sIdx, -1];
  let a = sIdx * 2, b = sIdx * 2 + 1;
  if (BOOK.flipDir === 1 || BOOK.flipDir === 3) [a, b] = [b, a];
  return [a < BOOK.pages.length ? a : -1, b < BOOK.pages.length ? b : -1];
}

function buildPageEl(idx, pw, ph, spineClass, cornerRadiusCss, numAlign) {
  const pg = (idx >= 0 && idx < BOOK.pages.length) ? BOOK.pages[idx] : null;
  const el = document.createElement('div');
  el.className = 'page ' + (pg && pg.grain ? 'grain ' : '') + spineClass;
  el.style.width = pw + 'px';
  el.style.height = ph + 'px';
  el.style.backgroundColor = pg ? pg.bg : BOOK.paperColor;
  el.style.borderRadius = cornerRadiusCss;
  if (!pg) return el;

  const tplMap = { 1: 'tpl-dot', 2: 'tpl-grid', 3: 'tpl-lined', 4: 'tpl-iso' };
  if (pg.tpl && tplMap[pg.tpl]) {
    const ov = document.createElement('div');
    ov.className = tplMap[pg.tpl];
    ov.style.position = 'absolute'; ov.style.inset = '5.5% 6.5%'; ov.style.pointerEvents = 'none';
    el.appendChild(ov);
  }

  for (const it of pg.items) {
    const box = document.createElement('div');
    let fCls = '';
    if (it.frame === 3) fCls = ' frame-polaroid';
    else if (it.frame === 4) fCls = ' frame-border';
    box.className = 'item' + (it.mul ? ' mul' : '') + (it.kind === 3 ? ' note' : '') + fCls;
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
    if (it.frame === 1) {
      const t = document.createElement('div'); t.className = 'washi-top'; box.appendChild(t);
    } else if (it.frame === 2) {
      const t1 = document.createElement('div'); t1.className = 'washi-tl'; box.appendChild(t1);
      const t2 = document.createElement('div'); t2.className = 'washi-br'; box.appendChild(t2);
    }
    el.appendChild(box);
  }
  const num = document.createElement('div');
  num.className = 'pg-num ' + numAlign;
  num.textContent = String(idx + 1);
  el.appendChild(num);
  return el;
}

function updateLabel() {
  const lbl = document.getElementById('pageLbl');
  if (viewIndex === -1) lbl.textContent = 'Front Cover';
  else if (viewIndex >= totalSpreads) lbl.textContent = 'Back Cover';
  else if (isSpread) lbl.textContent = `Spread ${viewIndex + 1} / ${totalSpreads}`;
  else lbl.textContent = `Page ${viewIndex + 1} / ${totalSpreads}`;
}

function attachBookClick(shell) {
  shell.addEventListener('click', (e) => {
    if (isAnimating) return;
    const rect = shell.getBoundingClientRect();
    const forward = isVert
      ? (BOOK.flipDir === 2 ? (e.clientY - rect.top) > rect.height * 0.5 : (e.clientY - rect.top) < rect.height * 0.5)
      : (BOOK.flipDir === 0 ? (e.clientX - rect.left) > rect.width * 0.5 : (e.clientX - rect.left) < rect.width * 0.5);
    step(forward ? 1 : -1);
  });
}

function renderStatic() {
  const wrap = document.getElementById('bookWrap');
  wrap.innerHTML = '';
  const { pw, ph } = calcDims(viewIndex);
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
  } else {
    const shell = document.createElement('div');
    shell.className = 'book-shell' + (isVert ? ' vertical' : '');
    shell.style.background = BOOK.cover.coverColor;
    if (BOOK.cover.showRibbon) {
      const rb = document.createElement('div'); rb.className = 'book-ribbon'; rb.style.background = BOOK.cover.ribbonColor;
      shell.appendChild(rb);
    }
    const inner = document.createElement('div');
    inner.className = 'book-inner';
    const [a, b] = spreadPagesFor(viewIndex);
    if (isSpread) {
      if (isVert) {
        inner.appendChild(buildPageEl(a, pw, ph, 'spine-bottom', `${r}px ${r}px 0 0`, 'center'));
        inner.appendChild(buildPageEl(b, pw, ph, 'spine-top', `0 0 ${r}px ${r}px`, 'center'));
      } else {
        inner.appendChild(buildPageEl(a, pw, ph, 'spine-right', `${r}px 0 0 ${r}px`, 'left'));
        inner.appendChild(buildPageEl(b, pw, ph, 'spine-left', `0 ${r}px ${r}px 0`, 'right'));
      }
    } else {
      inner.appendChild(buildPageEl(a, pw, ph, isVert ? 'spine-top' : 'spine-left', `${r}px`, 'center'));
    }
    shell.appendChild(inner);
    attachBookClick(shell);
    wrap.appendChild(shell);
  }
  wrap.style.transform = zoomed ? 'scale(1.22)' : 'scale(1)';
  updateLabel();
}

function buildFrontCoverEl(pw, ph) {
  const cov = document.createElement('div');
  cov.className = 'cover-card';
  cov.style.width = pw + 'px'; cov.style.height = ph + 'px';
  cov.style.background = 'linear-gradient(135deg, ' + BOOK.cover.coverColor + ', #111)';
  cov.style.fontFamily = fontFor(BOOK.cover.fontStyle);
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
  return cov;
}

function animateFlip(fromIdx, toIdx) {
  const wrap = document.getElementById('bookWrap');
  const fromIsBook = (fromIdx >= 0 && fromIdx < totalSpreads);
  const toIsBook = (toIdx >= 0 && toIdx < totalSpreads);
  const forward = toIdx > fromIdx;

  // Cover <-> Book true physical 3D hardcover opening/closing synced to the gliding center spine!
  if (!fromIsBook || !toIsBook) {
    isAnimating = true;
    const isFrontCov = (fromIdx === -1 || toIdx === -1);
    const opening = !fromIsBook && toIsBook;
    const bookIdx = opening ? toIdx : fromIdx;
    const { pw, ph } = calcDims(bookIdx);
    const r = BOOK.roundedCorners ? Math.round(Math.min(pw, ph) * 0.038) : 0;
    const [bA, bB] = spreadPagesFor(bookIdx);

    wrap.innerHTML = '';
    const shell = document.createElement('div');
    shell.className = 'book-shell' + (isVert ? ' vertical' : '');
    shell.style.background = BOOK.cover.coverColor;
    shell.style.transition = 'transform .66s cubic-bezier(.38,.05,.22,1)';

    const inner = document.createElement('div');
    inner.className = 'book-inner';
    const radA = isVert ? `${r}px ${r}px 0 0` : `${r}px 0 0 ${r}px`;
    const radB = isVert ? `0 0 ${r}px ${r}px` : `0 ${r}px ${r}px 0`;
    const spA = isVert ? 'spine-bottom' : 'spine-right';
    const spB = isVert ? 'spine-top' : 'spine-left';

    if (isSpread && isFrontCov) {
      // Closed cover sits centered over slotB, so closed offset shifts entire 2-page shell left by pw/2!
      const closedShift = isVert ? `translateY(${-ph * 0.5}px)` : `translateX(${-pw * 0.5}px)`;
      shell.style.transform = opening ? closedShift : 'none';

      // Invisible spacer for left/top half while cover swings open onto it
      const spacer = document.createElement('div');
      spacer.style.width = pw + 'px'; spacer.style.height = ph + 'px';
      spacer.style.flexShrink = '0';
      inner.appendChild(spacer);
      inner.appendChild(buildPageEl(bB, pw, ph, spB, radB, isVert ? 'center' : 'right'));

      const leaf = document.createElement('div');
      leaf.className = 'turn-leaf';
      leaf.style.width = pw + 'px'; leaf.style.height = ph + 'px';
      leaf.style.left = isVert ? '0' : (pw + 'px');
      leaf.style.top = isVert ? (ph + 'px') : '0';
      leaf.style.transformOrigin = isVert ? 'center top' : 'left center';

      const closedRot = isVert ? 'rotateX(0deg) translateZ(1px)' : 'rotateY(0deg) translateZ(1px)';
      const openRot   = isVert ? 'rotateX(180deg) translateZ(1px)' : 'rotateY(-180deg) translateZ(1px)';
      leaf.style.transform = opening ? closedRot : openRot;

      const frontFace = document.createElement('div');
      frontFace.className = 'leaf-face';
      frontFace.appendChild(buildFrontCoverEl(pw, ph));

      const backFace = document.createElement('div');
      backFace.className = 'leaf-face ' + (isVert ? 'back-v' : 'back-h');
      backFace.appendChild(buildPageEl(bA, pw, ph, spA, radA, isVert ? 'center' : 'left'));

      leaf.appendChild(frontFace);
      leaf.appendChild(backFace);
      inner.appendChild(leaf);
      shell.appendChild(inner);
      wrap.appendChild(shell);

      void leaf.offsetWidth;
      requestAnimationFrame(() => requestAnimationFrame(() => {
        shell.style.transform = opening ? 'none' : closedShift;
        leaf.style.transform = opening ? openRot : closedRot;
      }));
      setTimeout(() => {
        viewIndex = toIdx;
        isAnimating = false;
        renderStatic();
      }, 680);
      return;
    }

    // Back cover or single-page smooth 3D swing
    const first = wrap.firstElementChild;
    viewIndex = toIdx;
    renderStatic();
    const nextEl = wrap.firstElementChild;
    if (nextEl) {
      nextEl.style.transition = 'none';
      nextEl.style.transform = isVert ? 'rotateX(-45deg)' : 'rotateY(45deg)';
      nextEl.style.opacity = '0.5';
      void nextEl.offsetWidth;
      requestAnimationFrame(() => requestAnimationFrame(() => {
        nextEl.style.transition = 'transform .42s cubic-bezier(.22,.61,.36,1), opacity .42s ease-out';
        nextEl.style.transform = 'none';
        nextEl.style.opacity = '1';
        setTimeout(() => { isAnimating = false; }, 430);
      }));
    } else {
      isAnimating = false;
    }
    return;
  }

  // Real 3D Spine-Hinged Page Turn!
  isAnimating = true;
  const { pw, ph } = calcDims(toIdx);
  const r = BOOK.roundedCorners ? Math.round(Math.min(pw, ph) * 0.038) : 0;
  const [fA, fB] = spreadPagesFor(fromIdx);
  const [tA, tB] = spreadPagesFor(toIdx);

  let sweepBtoA = forward;
  if (BOOK.flipDir === 1 || BOOK.flipDir === 3) sweepBtoA = !forward;

  wrap.innerHTML = '';
  const shell = document.createElement('div');
  shell.className = 'book-shell' + (isVert ? ' vertical' : '');
  shell.style.background = BOOK.cover.coverColor;
  if (BOOK.cover.showRibbon) {
    const rb = document.createElement('div'); rb.className = 'book-ribbon'; rb.style.background = BOOK.cover.ribbonColor;
    shell.appendChild(rb);
  }

  const inner = document.createElement('div');
  inner.className = 'book-inner';

  if (!isSpread) {
    // Single-page mode: forward peels old page away (0 -> 168deg); backward folds previous page back down (168deg -> 0)!
    const sp = isVert ? 'spine-top' : 'spine-left';
    const basePg = forward ? tA : fA;
    const leafPg = forward ? fA : tA;
    inner.appendChild(buildPageEl(basePg, pw, ph, sp, `${r}px`, 'center'));
    const leaf = document.createElement('div');
    leaf.className = 'turn-leaf';
    leaf.style.left = '0'; leaf.style.top = '0';
    leaf.style.width = pw + 'px'; leaf.style.height = ph + 'px';
    leaf.style.transformOrigin = isVert ? 'center top' : 'left center';

    const openRot = isVert ? 'rotateX(168deg) translateZ(1px)' : 'rotateY(-168deg) translateZ(1px)';
    const flatRot = isVert ? 'rotateX(0deg) translateZ(1px)' : 'rotateY(0deg) translateZ(1px)';
    leaf.style.transform = forward ? flatRot : openRot;

    const frontFace = document.createElement('div');
    frontFace.className = 'leaf-face';
    frontFace.appendChild(buildPageEl(leafPg, pw, ph, sp, `${r}px`, 'center'));
    const shade = document.createElement('div');
    shade.className = 'leaf-shade';
    shade.style.background = 'linear-gradient(90deg, rgba(0,0,0,.35), rgba(0,0,0,.08))';
    shade.style.opacity = forward ? '0' : '1';
    frontFace.appendChild(shade);
    leaf.appendChild(frontFace);
    inner.appendChild(leaf);
    shell.appendChild(inner);
    wrap.appendChild(shell);

    void leaf.offsetWidth;
    requestAnimationFrame(() => requestAnimationFrame(() => {
      leaf.style.transform = forward ? openRot : flatRot;
      shade.style.opacity = forward ? '1' : '0';
    }));
    setTimeout(() => {
      viewIndex = toIdx;
      isAnimating = false;
      renderStatic();
    }, 640);
    return;
  }

  // Two-Page Spread: stationary base halves + 3D dual-sided turning leaf!
  const baseA = sweepBtoA ? fA : tA;
  const baseB = sweepBtoA ? tB : fB;
  const radA = isVert ? `${r}px ${r}px 0 0` : `${r}px 0 0 ${r}px`;
  const radB = isVert ? `0 0 ${r}px ${r}px` : `0 ${r}px ${r}px 0`;
  const spA = isVert ? 'spine-bottom' : 'spine-right';
  const spB = isVert ? 'spine-top' : 'spine-left';

  const slotAEl = buildPageEl(baseA, pw, ph, spA, radA, isVert ? 'center' : 'left');
  const slotBEl = buildPageEl(baseB, pw, ph, spB, radB, isVert ? 'center' : 'right');

  // Sweeping cast shadow on the revealed underlying half
  const underSh = document.createElement('div');
  underSh.className = 'under-shadow';
  underSh.style.background = isVert
    ? (sweepBtoA ? 'linear-gradient(180deg, rgba(0,0,0,.34), transparent 55%)' : 'linear-gradient(0deg, rgba(0,0,0,.34), transparent 55%)')
    : (sweepBtoA ? 'linear-gradient(90deg, rgba(0,0,0,.34), transparent 55%)' : 'linear-gradient(270deg, rgba(0,0,0,.34), transparent 55%)');
  underSh.style.opacity = '1';
  (sweepBtoA ? slotBEl : slotAEl).appendChild(underSh);

  inner.appendChild(slotAEl);
  inner.appendChild(slotBEl);

  // Turning 3D leaf anchored on the exact center spine!
  const leaf = document.createElement('div');
  leaf.className = 'turn-leaf';
  leaf.style.width = pw + 'px';
  leaf.style.height = ph + 'px';

  let frontPageIdx, backPageIdx, frontRad, backRad, frontSp, backSp, startRot, targetRot;
  if (isVert) {
    startRot = 'rotateX(0deg) translateZ(1px)';
    if (sweepBtoA) {
      // Bottom page lifts upward over top spine (rotateX 0 -> +180deg)
      leaf.style.left = '0'; leaf.style.top = ph + 'px';
      leaf.style.transformOrigin = 'center top';
      frontPageIdx = fB; backPageIdx = tA;
      frontRad = radB; backRad = radA;
      frontSp = spB; backSp = spA;
      targetRot = 'rotateX(180deg) translateZ(1px)';
    } else {
      // Top page lifts downward over bottom spine (rotateX 0 -> -180deg)
      leaf.style.left = '0'; leaf.style.top = '0';
      leaf.style.transformOrigin = 'center bottom';
      frontPageIdx = fA; backPageIdx = tB;
      frontRad = radA; backRad = radB;
      frontSp = spA; backSp = spB;
      targetRot = 'rotateX(-180deg) translateZ(1px)';
    }
  } else {
    startRot = 'rotateY(0deg) translateZ(1px)';
    if (sweepBtoA) {
      // Right page turns left around center spine (rotateY 0 -> -180deg)
      leaf.style.left = pw + 'px'; leaf.style.top = '0';
      leaf.style.transformOrigin = 'left center';
      frontPageIdx = fB; backPageIdx = tA;
      frontRad = radB; backRad = radA;
      frontSp = spB; backSp = spA;
      targetRot = 'rotateY(-180deg) translateZ(1px)';
    } else {
      // Left page turns right around center spine (rotateY 0 -> +180deg)
      leaf.style.left = '0'; leaf.style.top = '0';
      leaf.style.transformOrigin = 'right center';
      frontPageIdx = fA; backPageIdx = tB;
      frontRad = radA; backRad = radB;
      frontSp = spA; backSp = spB;
      targetRot = 'rotateY(180deg) translateZ(1px)';
    }
  }
  leaf.style.transform = startRot;

  const frontFace = document.createElement('div');
  frontFace.className = 'leaf-face';
  frontFace.appendChild(buildPageEl(frontPageIdx, pw, ph, frontSp, frontRad, isVert ? 'center' : (sweepBtoA ? 'right' : 'left')));
  const frontShade = document.createElement('div');
  frontShade.className = 'leaf-shade';
  frontShade.style.background = isVert
    ? 'linear-gradient(180deg, rgba(0,0,0,.22), rgba(255,255,255,.12) 45%, rgba(0,0,0,.18))'
    : 'linear-gradient(90deg, rgba(0,0,0,.24), rgba(255,255,255,.14) 45%, rgba(0,0,0,.16))';
  frontFace.appendChild(frontShade);

  const backFace = document.createElement('div');
  backFace.className = 'leaf-face ' + (isVert ? 'back-v' : 'back-h');
  backFace.appendChild(buildPageEl(backPageIdx, pw, ph, backSp, backRad, isVert ? 'center' : (sweepBtoA ? 'left' : 'right')));
  const backShade = document.createElement('div');
  backShade.className = 'leaf-shade';
  backShade.style.background = 'linear-gradient(90deg, rgba(0,0,0,.14), rgba(255,255,255,.10) 55%, rgba(0,0,0,.22))';
  backShade.style.opacity = '0.85';
  backFace.appendChild(backShade);

  leaf.appendChild(frontFace);
  leaf.appendChild(backFace);
  inner.appendChild(leaf);
  shell.appendChild(inner);
  wrap.appendChild(shell);

  // Trigger GPU-accelerated 3D flip on next animation frame
  void leaf.offsetWidth;
  requestAnimationFrame(() => requestAnimationFrame(() => {
    leaf.style.transform = targetRot;
    frontShade.style.opacity = '1';
    backShade.style.opacity = '0';
    underSh.style.opacity = '0';
  }));

  setTimeout(() => {
    viewIndex = toIdx;
    isAnimating = false;
    renderStatic();
  }, 640);
}

function step(delta) {
  if (isAnimating) return;
  const next = Math.max(-1, Math.min(totalSpreads, viewIndex + delta));
  if (next === viewIndex) return;
  animateFlip(viewIndex, next);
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
      c.onclick = () => { viewIndex = idx; toggleOverview(false); renderStatic(); };
      grid.appendChild(c);
    };
    mk('Front Cover', -1);
    for (let i = 0; i < totalSpreads; ++i) mk(isSpread ? `Spread ${i+1}` : `Page ${i+1}`, i);
    mk('Back Cover', totalSpreads);
  }
}

document.getElementById('prevBtn').onclick = () => step(-1);
document.getElementById('nextBtn').onclick = () => step(1);
document.getElementById('coverBtn').onclick = () => { if (!isAnimating) { viewIndex = -1; renderStatic(); } };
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
window.addEventListener('resize', () => { if (!isAnimating) renderStatic(); });
renderStatic();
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

bool exportToAnimatic(const MCanvasSketchbookDoc &doc,
                      const QString &outputMp4Path,
                      const AnimaticExportOptions &opts,
                      QString *errorOut)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("FFmpeg not found on PATH. Install ffmpeg to export Storyboard Animatics.");
        return false;
    }
    if (doc.pages.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Sketchbook has no pages to export.");
        return false;
    }

    const int outW = qBound(480, opts.resolution.width() & ~1, 3840);
    const int outH = qBound(480, opts.resolution.height() & ~1, 2160);
    const double secPerSlide = qBound(0.5, opts.secondsPerPage, 20.0);

    // Preload cover & all page artwork posters
    QImage coverImg;
    if (!doc.cover.coverImageRelPath.isEmpty()) {
        coverImg = MCanvasSketchbookStore::loadArtworkOrImageFile(doc.assetAbsolutePath(doc.cover.coverImageRelPath));
    }
    QHash<QString, QImage> resolved;
    for (const MCanvasSketchbookPage &pg : doc.pages) {
        for (const MCanvasSketchbookItem &it : pg.items) {
            if (it.kind == MCanvasBookMediaKind::TextNote) continue;
            const QString rel = !it.posterRelPath.isEmpty() ? it.posterRelPath : it.assetRelPath;
            const QString abs = doc.assetAbsolutePath(rel);
            if (!abs.isEmpty() && !resolved.contains(it.id)) {
                QImage im = MCanvasSketchbookStore::loadArtworkOrImageFile(abs);
                if (!im.isNull()) resolved.insert(it.id, im);
            }
        }
    }

    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) {
        if (errorOut) *errorOut = QStringLiteral("Could not create temporary staging directory.");
        return false;
    }

    QStringList slidePaths;
    auto renderSlideFrame = [&](const QString &name, const std::function<void(QPainter &, const QRectF &)> &drawFn) {
        QImage frame(outW, outH, QImage::Format_RGB32);
        frame.fill(QColor(QStringLiteral("#14141B")));
        QPainter p(&frame);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const qreal aspect = qreal(qMax(1, doc.pageWidthPx)) / qreal(qMax(1, doc.pageHeightPx));
        const qreal availW = outW - 96.0;
        const qreal availH = outH - 80.0;
        qreal pw = availH * aspect;
        qreal ph = availH;
        if (pw > availW) {
            pw = availW;
            ph = pw / aspect;
        }
        const QRectF pgRect((outW - pw) * 0.5, (outH - ph) * 0.5, pw, ph);
        drawFn(p, pgRect);
        p.end();
        const QString pth = QDir(tmpDir.path()).filePath(name);
        if (frame.save(pth, "PNG")) {
            slidePaths.append(pth);
        }
    };

    if (opts.includeCover) {
        renderSlideFrame(QStringLiteral("slide_0000_cover.png"), [&](QPainter &p, const QRectF &r) {
            MCanvasSketchbookRender::paintFrontCover(p, r, doc, coverImg, true);
        });
    }
    for (int i = 0; i < doc.pages.size(); ++i) {
        renderSlideFrame(QStringLiteral("slide_%1.png").arg(i + 1, 4, 10, QLatin1Char('0')),
                         [&](QPainter &p, const QRectF &r) {
                             MCanvasSketchbookRender::paintPage(p, r, doc, i, resolved,
                                                                MCanvasSketchbookRender::SpineNone, true, true);
                         });
    }

    if (slidePaths.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Failed to render storyboard slides.");
        return false;
    }

    QStringList args = {QStringLiteral("-y")};
    const bool useXfade = opts.crossfade && slidePaths.size() >= 2 && slidePaths.size() <= 40 && secPerSlide >= 1.0;
    const double fadeDur = 0.4;

    if (useXfade) {
        for (const QString &sp : slidePaths) {
            args << QStringLiteral("-loop") << QStringLiteral("1")
                 << QStringLiteral("-t") << QString::number(secPerSlide, 'f', 2)
                 << QStringLiteral("-i") << sp;
        }
        const bool hasAudio = !opts.audioFilePath.isEmpty() && QFileInfo::exists(opts.audioFilePath);
        if (hasAudio) {
            args << QStringLiteral("-i") << opts.audioFilePath;
        }
        QString filter;
        QString prevLabel = QStringLiteral("[0:v]");
        for (int i = 1; i < slidePaths.size(); ++i) {
            const double offset = i * (secPerSlide - fadeDur);
            const QString outLabel = (i == slidePaths.size() - 1) ? QStringLiteral("[vout]") : QStringLiteral("[v%1]").arg(i);
            filter += QStringLiteral("%1[%2:v]xfade=transition=fade:duration=%3:offset=%4%5;")
                          .arg(prevLabel).arg(i).arg(fadeDur, 0, 'f', 2).arg(offset, 0, 'f', 2).arg(outLabel);
            prevLabel = outLabel;
        }
        filter += QStringLiteral("[vout]format=yuv420p[vf]");
        args << QStringLiteral("-filter_complex") << filter
             << QStringLiteral("-map") << QStringLiteral("[vf]");
        if (hasAudio) {
            args << QStringLiteral("-map") << QStringLiteral("%1:a").arg(slidePaths.size())
                 << QStringLiteral("-c:a") << QStringLiteral("aac")
                 << QStringLiteral("-shortest");
        }
    } else {
        const QString listPath = QDir(tmpDir.path()).filePath(QStringLiteral("animatic_list.txt"));
        QFile lf(listPath);
        if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            for (const QString &sp : slidePaths) {
                QString esc = sp;
                esc.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
                lf.write(QStringLiteral("file '%1'\nduration %2\n").arg(esc).arg(secPerSlide, 0, 'f', 3).toUtf8());
            }
            QString escLast = slidePaths.last();
            escLast.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
            lf.write(QStringLiteral("file '%1'\n").arg(escLast).toUtf8());
            lf.close();
        }
        args << QStringLiteral("-f") << QStringLiteral("concat")
             << QStringLiteral("-safe") << QStringLiteral("0")
             << QStringLiteral("-i") << listPath;
        const bool hasAudio = !opts.audioFilePath.isEmpty() && QFileInfo::exists(opts.audioFilePath);
        if (hasAudio) {
            args << QStringLiteral("-i") << opts.audioFilePath
                 << QStringLiteral("-c:a") << QStringLiteral("aac")
                 << QStringLiteral("-shortest");
        }
        args << QStringLiteral("-vf") << QStringLiteral("format=yuv420p");
    }

    args << QStringLiteral("-r") << QStringLiteral("24")
         << QStringLiteral("-c:v") << QStringLiteral("libx264")
         << QStringLiteral("-crf") << QStringLiteral("18")
         << QStringLiteral("-movflags") << QStringLiteral("+faststart")
         << outputMp4Path;

    QProcess proc;
    proc.start(ffmpeg, args);
    if (!proc.waitForFinished(120000) || proc.exitCode() != 0 || !QFileInfo::exists(outputMp4Path)) {
        if (errorOut) *errorOut = QStringLiteral("FFmpeg failed to encode Animatic MP4.");
        return false;
    }
    return true;
}

} // namespace MCanvasSketchbookExport
