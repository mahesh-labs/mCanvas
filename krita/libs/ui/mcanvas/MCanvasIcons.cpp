/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasIcons.h"

#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <QtMath>

namespace MCanvasIcons {

namespace {

void drawIconVector(QPainter &p, const QString &name, const QColor &col)
{
    QPen pen(col, 1.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    if (name == QLatin1String("gallery") || name == QLatin1String("view-grid")) {
        // 4 clean rounded squares
        p.drawRoundedRect(QRectF(4.0, 4.0, 6.5, 6.5), 1.8, 1.8);
        p.drawRoundedRect(QRectF(13.5, 4.0, 6.5, 6.5), 1.8, 1.8);
        p.drawRoundedRect(QRectF(4.0, 13.5, 6.5, 6.5), 1.8, 1.8);
        p.drawRoundedRect(QRectF(13.5, 13.5, 6.5, 6.5), 1.8, 1.8);
    } else if (name == QLatin1String("menu") || name == QLatin1String("application-menu")) {
        p.drawLine(QPointF(4.5, 7.0), QPointF(19.5, 7.0));
        p.drawLine(QPointF(4.5, 12.0), QPointF(19.5, 12.0));
        p.drawLine(QPointF(4.5, 17.0), QPointF(19.5, 17.0));
    } else if (name == QLatin1String("tools") || name == QLatin1String("krita_tool_transform")) {
        // Dashed/corner transform bounding box with handles
        p.drawRect(QRectF(6.5, 6.5, 11.0, 11.0));
        p.setBrush(col);
        p.drawRect(QRectF(4.5, 4.5, 3.2, 3.2));
        p.drawRect(QRectF(16.3, 4.5, 3.2, 3.2));
        p.drawRect(QRectF(4.5, 16.3, 3.2, 3.2));
        p.drawRect(QRectF(16.3, 16.3, 3.2, 3.2));
    } else if (name == QLatin1String("filters") || name == QLatin1String("view-filter")) {
        // Clean funnel/filter shape
        QPainterPath path;
        path.moveTo(4.0, 5.5);
        path.lineTo(20.0, 5.5);
        path.lineTo(14.0, 12.8);
        path.lineTo(14.0, 19.0);
        path.lineTo(10.0, 17.0);
        path.lineTo(10.0, 12.8);
        path.closeSubpath();
        p.drawPath(path);
    } else if (name == QLatin1String("search") || name == QLatin1String("edit-find")) {
        p.drawEllipse(QRectF(4.5, 4.5, 11.5, 11.5));
        p.drawLine(QPointF(14.4, 14.4), QPointF(19.5, 19.5));
    } else if (name == QLatin1String("notifications")) {
        // Crisp notification bell
        QPainterPath bell;
        bell.moveTo(18.0, 15.5);
        bell.lineTo(6.0, 15.5);
        bell.cubicTo(7.2, 14.0, 7.5, 12.2, 7.5, 10.2);
        bell.cubicTo(7.5, 7.2, 9.5, 5.2, 12.0, 5.2);
        bell.cubicTo(14.5, 5.2, 16.5, 7.2, 16.5, 10.2);
        bell.cubicTo(16.5, 12.2, 16.8, 14.0, 18.0, 15.5);
        p.drawPath(bell);
        p.drawLine(QPointF(10.2, 18.5), QPointF(13.8, 18.5));
        p.drawLine(QPointF(12.0, 3.6), QPointF(12.0, 5.2));
    } else if (name == QLatin1String("brush") || name == QLatin1String("krita_tool_freehand")) {
        // Crisp artist brush nib + handle
        QPainterPath handle;
        handle.moveTo(18.8, 5.2);
        handle.lineTo(11.6, 12.4);
        p.setPen(QPen(col, 2.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(handle);
        p.setPen(pen);
        QPainterPath tip;
        tip.moveTo(11.6, 12.4);
        tip.cubicTo(9.2, 12.2, 7.2, 13.8, 6.8, 16.2);
        tip.cubicTo(6.5, 17.6, 5.4, 18.4, 4.5, 18.8);
        tip.cubicTo(6.8, 19.6, 9.8, 19.2, 11.4, 17.4);
        tip.cubicTo(12.5, 16.2, 12.6, 14.2, 11.6, 12.4);
        p.setBrush(col);
        p.drawPath(tip);
    } else if (name == QLatin1String("eraser") || name == QLatin1String("draw-eraser")) {
        // Angled minimal eraser block + baseline
        QPainterPath body;
        body.moveTo(13.5, 5.0);
        body.lineTo(19.5, 11.0);
        body.lineTo(12.0, 18.5);
        body.lineTo(7.2, 18.5);
        body.lineTo(4.5, 15.8);
        body.closeSubpath();
        p.drawPath(body);
        p.drawLine(QPointF(9.5, 9.0), QPointF(15.5, 15.0));
        p.drawLine(QPointF(12.0, 18.5), QPointF(19.5, 18.5));
    } else if (name == QLatin1String("tool_options") || name == QLatin1String("configure-shortcuts")) {
        // Two clean horizontal slider bars with knobs
        p.drawLine(QPointF(4.5, 8.5), QPointF(19.5, 8.5));
        p.drawLine(QPointF(4.5, 15.5), QPointF(19.5, 15.5));
        p.setBrush(col);
        p.drawEllipse(QPointF(14.5, 8.5), 2.4, 2.4);
        p.drawEllipse(QPointF(9.5, 15.5), 2.4, 2.4);
    } else if (name == QLatin1String("layers") || name == QLatin1String("layer-visible-on")) {
        // 3 crisp stacked isometric layer diamonds
        QPolygonF top;
        top << QPointF(12.0, 4.2) << QPointF(19.8, 8.3) << QPointF(12.0, 12.4) << QPointF(4.2, 8.3);
        p.drawPolygon(top);
        QPainterPath mid;
        mid.moveTo(4.2, 12.2);
        mid.lineTo(12.0, 16.3);
        mid.lineTo(19.8, 12.2);
        p.drawPath(mid);
        QPainterPath bot;
        bot.moveTo(4.2, 15.9);
        bot.lineTo(12.0, 20.0);
        bot.lineTo(19.8, 15.9);
        p.drawPath(bot);
    } else if (name == QLatin1String("timeline") || name == QLatin1String("animation_play")) {
        // Crisp play triangle
        QPolygonF tri;
        tri << QPointF(7.5, 5.2) << QPointF(18.5, 12.0) << QPointF(7.5, 18.8);
        p.setBrush(col);
        p.drawPolygon(tri);
    } else if (name == QLatin1String("curves") || name == QLatin1String("bezier-curve")) {
        // Clean S-bezier animation curve with keyframe handles
        QPainterPath curve;
        curve.moveTo(4.5, 18.0);
        curve.cubicTo(11.0, 18.0, 13.0, 6.0, 19.5, 6.0);
        p.drawPath(curve);
        p.setBrush(col);
        p.drawEllipse(QPointF(5.2, 17.8), 2.1, 2.1);
        p.drawEllipse(QPointF(18.8, 6.2), 2.1, 2.1);
        p.drawEllipse(QPointF(12.0, 12.0), 1.7, 1.7);
    } else if (name == QLatin1String("add") || name == QLatin1String("list-add")) {
        p.setPen(QPen(col, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(12.0, 5.0), QPointF(12.0, 19.0));
        p.drawLine(QPointF(5.0, 12.0), QPointF(19.0, 12.0));
    } else if (name == QLatin1String("close")) {
        p.setPen(QPen(col, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(6.5, 6.5), QPointF(17.5, 17.5));
        p.drawLine(QPointF(17.5, 6.5), QPointF(6.5, 17.5));
    } else if (name == QLatin1String("pin")) {
        // Minimal angled pushpin
        p.drawLine(QPointF(14.5, 5.0), QPointF(19.0, 9.5));
        p.drawLine(QPointF(15.2, 5.7), QPointF(10.5, 10.4));
        p.drawLine(QPointF(18.3, 8.8), QPointF(13.6, 13.5));
        p.drawLine(QPointF(9.0, 9.5), QPointF(14.5, 15.0));
        p.drawLine(QPointF(11.0, 13.0), QPointF(5.5, 18.5));
    } else if (name == QLatin1String("eyedropper") || name == QLatin1String("krita_tool_color_sampler")) {
        // Pipette / Color Sampler
        p.drawLine(QPointF(15.2, 5.5), QPointF(18.5, 8.8));
        QPainterPath tube;
        tube.moveTo(16.8, 7.2);
        tube.lineTo(8.5, 15.5);
        tube.lineTo(5.5, 18.5);
        tube.lineTo(8.5, 18.5);
        tube.lineTo(11.5, 15.5);
        tube.lineTo(18.0, 9.0);
        p.drawPath(tube);
        p.drawLine(QPointF(13.0, 7.0), QPointF(17.0, 11.0));
    } else if (name == QLatin1String("undo") || name == QLatin1String("edit-undo")) {
        QPainterPath arc;
        arc.moveTo(6.0, 10.0);
        arc.lineTo(13.5, 10.0);
        arc.cubicTo(17.5, 10.0, 18.8, 12.2, 18.8, 14.5);
        arc.cubicTo(18.8, 16.8, 17.2, 18.5, 14.0, 18.5);
        arc.lineTo(11.0, 18.5);
        p.drawPath(arc);
        p.drawLine(QPointF(9.5, 6.5), QPointF(5.8, 10.0));
        p.drawLine(QPointF(9.5, 13.5), QPointF(5.8, 10.0));
    } else if (name == QLatin1String("redo") || name == QLatin1String("edit-redo")) {
        QPainterPath arc;
        arc.moveTo(18.0, 10.0);
        arc.lineTo(10.5, 10.0);
        arc.cubicTo(6.5, 10.0, 5.2, 12.2, 5.2, 14.5);
        arc.cubicTo(5.2, 16.8, 6.8, 18.5, 10.0, 18.5);
        arc.lineTo(13.0, 18.5);
        p.drawPath(arc);
        p.drawLine(QPointF(14.5, 6.5), QPointF(18.2, 10.0));
        p.drawLine(QPointF(14.5, 13.5), QPointF(18.2, 10.0));
    } else if (name == QLatin1String("overview") || name == QLatin1String("view-preview")) {
        p.drawRoundedRect(QRectF(4.0, 5.5, 16.0, 13.0), 2.2, 2.2);
        p.drawEllipse(QPointF(9.0, 10.0), 1.6, 1.6);
        QPainterPath mt;
        mt.moveTo(5.5, 16.5);
        mt.lineTo(10.5, 12.0);
        mt.lineTo(14.0, 15.0);
        mt.lineTo(16.5, 13.0);
        mt.lineTo(18.5, 16.5);
        p.drawPath(mt);
    } else if (name == QLatin1String("history")) {
        p.drawEllipse(QRectF(4.8, 4.8, 14.4, 14.4));
        p.drawLine(QPointF(12.0, 8.0), QPointF(12.0, 12.2));
        p.drawLine(QPointF(12.0, 12.2), QPointF(15.2, 14.0));
    } else if (name == QLatin1String("palette")) {
        p.drawEllipse(QRectF(4.2, 4.5, 15.6, 15.0));
        p.setBrush(col);
        p.drawEllipse(QPointF(9.0, 9.5), 1.3, 1.3);
        p.drawEllipse(QPointF(13.5, 8.5), 1.3, 1.3);
        p.drawEllipse(QPointF(15.8, 12.5), 1.3, 1.3);
        p.drawEllipse(QPointF(10.2, 14.8), 1.3, 1.3);
    } else if (name == QLatin1String("onion_skin") || name == QLatin1String("onion_skin_options")) {
        p.drawEllipse(QRectF(4.2, 6.2, 10.8, 11.6));
        p.drawEllipse(QRectF(9.0, 6.2, 10.8, 11.6));
    } else if (name == QLatin1String("grid")) {
        p.drawRoundedRect(QRectF(4.5, 4.5, 15.0, 15.0), 2.0, 2.0);
        p.drawLine(QPointF(9.5, 4.5), QPointF(9.5, 19.5));
        p.drawLine(QPointF(14.5, 4.5), QPointF(14.5, 19.5));
        p.drawLine(QPointF(4.5, 9.5), QPointF(19.5, 9.5));
        p.drawLine(QPointF(4.5, 14.5), QPointF(19.5, 14.5));
    } else if (name == QLatin1String("channels")) {
        p.drawEllipse(QRectF(5.5, 5.5, 13.0, 13.0));
        QPainterPath half;
        half.moveTo(12.0, 5.5);
        half.arcTo(QRectF(5.5, 5.5, 13.0, 13.0), 90.0, 180.0);
        half.closeSubpath();
        p.setBrush(col);
        p.drawPath(half);
    } else if (name == QLatin1String("recorder") || name == QLatin1String("media-record")) {
        p.drawEllipse(QRectF(4.5, 4.5, 15.0, 15.0));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(QStringLiteral("#EF4444")));
        p.drawEllipse(QPointF(12.0, 12.0), 4.2, 4.2);
    } else if (name == QLatin1String("text") || name == QLatin1String("draw-text")) {
        p.drawLine(QPointF(6.0, 6.0), QPointF(18.0, 6.0));
        p.drawLine(QPointF(12.0, 6.0), QPointF(12.0, 18.5));
        p.drawLine(QPointF(9.5, 18.5), QPointF(14.5, 18.5));
    } else if (name == QLatin1String("shapes")) {
        p.drawRect(QRectF(4.5, 11.0, 8.5, 8.5));
        p.drawEllipse(QRectF(10.8, 4.5, 8.7, 8.7));
    } else if (name == QLatin1String("storyboard") || name == QLatin1String("compositions")) {
        p.drawRoundedRect(QRectF(4.2, 5.0, 15.6, 14.0), 2.0, 2.0);
        p.drawLine(QPointF(4.2, 10.0), QPointF(19.8, 10.0));
        p.drawLine(QPointF(10.0, 10.0), QPointF(10.0, 19.0));
    } else if (name == QLatin1String("color_wheel") || name == QLatin1String("color-management")) {
        p.drawEllipse(QRectF(4.5, 4.5, 15.0, 15.0));
        p.drawEllipse(QRectF(9.2, 9.2, 5.6, 5.6));
    } else if (name == QLatin1String("settings") || name == QLatin1String("configure")) {
        p.drawEllipse(QRectF(8.5, 8.5, 7.0, 7.0));
        for (int i = 0; i < 8; ++i) {
            const qreal a = i * M_PI / 4.0;
            p.drawLine(QPointF(12.0 + 5.8 * qCos(a), 12.0 + 5.8 * qSin(a)),
                       QPointF(12.0 + 8.3 * qCos(a), 12.0 + 8.3 * qSin(a)));
        }
    } else {
        // Generic crisp panel icon
        p.drawRoundedRect(QRectF(5.0, 5.0, 14.0, 14.0), 2.8, 2.8);
        p.drawLine(QPointF(5.0, 9.5), QPointF(19.0, 9.5));
    }
}

QPixmap renderPixmap(const QString &name, const QColor &col, int px)
{
    const qreal dpr = 2.0;
    const int sz = qMax(16, px);
    QPixmap pm(qRound(sz * dpr), qRound(sz * dpr));
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(dpr);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(sz / 24.0, sz / 24.0);
    drawIconVector(p, name, col);
    p.end();
    return pm;
}

} // namespace

QIcon iconTinted(const QString &name, const QColor &color, int px)
{
    QIcon ic;
    ic.addPixmap(renderPixmap(name, color, px), QIcon::Normal, QIcon::Off);
    ic.addPixmap(renderPixmap(name, QColor(255, 255, 255), px), QIcon::Normal, QIcon::On);
    ic.addPixmap(renderPixmap(name, QColor(255, 255, 255), px), QIcon::Active, QIcon::Off);
    ic.addPixmap(renderPixmap(name, QColor(255, 255, 255), px), QIcon::Active, QIcon::On);
    QColor disabledCol = color;
    disabledCol.setAlpha(90);
    ic.addPixmap(renderPixmap(name, disabledCol, px), QIcon::Disabled, QIcon::Off);
    return ic;
}

QIcon icon(const QString &name, bool lightTheme, int px)
{
    const QColor normalCol = lightTheme ? QColor(QStringLiteral("#1C1C1E")) : QColor(QStringLiteral("#E5E5EA"));
    return iconTinted(name, normalCol, px);
}

QString iconKeyForDocker(const QString &dockerId)
{
    if (dockerId == QLatin1String("KisLayerBox")) return QStringLiteral("layers");
    if (dockerId == QLatin1String("TimelineDocker")) return QStringLiteral("timeline");
    if (dockerId == QLatin1String("AnimationCurvesDocker")) return QStringLiteral("curves");
    if (dockerId == QLatin1String("PresetDocker")) return QStringLiteral("brush");
    if (dockerId == QLatin1String("PaletteDocker")) return QStringLiteral("palette");
    if (dockerId == QLatin1String("OverviewDocker")) return QStringLiteral("overview");
    if (dockerId == QLatin1String("History")) return QStringLiteral("history");
    if (dockerId == QLatin1String("OnionSkinsDocker")) return QStringLiteral("onion_skin");
    if (dockerId == QLatin1String("GridDocker")) return QStringLiteral("grid");
    if (dockerId == QLatin1String("ChannelDocker")) return QStringLiteral("channels");
    if (dockerId == QLatin1String("CompositionDocker")) return QStringLiteral("compositions");
    if (dockerId == QLatin1String("SvgSymbolCollectionDocker")) return QStringLiteral("shapes");
    if (dockerId == QLatin1String("TextProperties")) return QStringLiteral("text");
    if (dockerId == QLatin1String("RecorderDocker")) return QStringLiteral("recorder");
    if (dockerId == QLatin1String("StoryboardDocker")) return QStringLiteral("storyboard");
    if (dockerId == QLatin1String("ToolBox")) return QStringLiteral("tools");
    if (dockerId == QLatin1String("BrushHud")) return QStringLiteral("settings");
    if (dockerId == QLatin1String("WideGamutColorSelector") ||
        dockerId == QLatin1String("ColorSelectorNg") ||
        dockerId == QLatin1String("SmallColorSelector")) {
        return QStringLiteral("color_wheel");
    }
    return QStringLiteral("panel");
}

} // namespace MCanvasIcons
