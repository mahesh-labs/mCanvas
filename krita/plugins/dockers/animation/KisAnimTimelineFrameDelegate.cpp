/*
 *  SPDX-FileCopyrightText: 2015 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "KisAnimTimelineFrameDelegate.h"

#include <QAbstractItemView>
#include <QElapsedTimer>
#include <QPen>
#include <QPainter>
#include <QPainterPath>
#include <QApplication>
#include <QSvgRenderer>
#include <KisResourceModel.h>
#include <kis_painting_tweaks.h>
#include "KisAnimTimelineFramesModel.h"
#include "KisAnimTimelineColors.h"

#include "kis_node_view_color_scheme.h"

KisAnimTimelineFrameDelegate::KisAnimTimelineFrameDelegate(QObject *parent)
    : QItemDelegate(parent),
      stripes(64, 64)
{
    KisNodeViewColorScheme scm;
    labelColors = scm.allColorLabels();

    // Clone frame stripes SVG -> Pixmap..
    QImage stripesImage(":diagonal-stripe.svg", "svg");
    stripesImage.save("/tmp/krita_stripes.svg", "svg");
    stripes = QPixmap::fromImage(stripesImage);

    // Time-sliced progressive thumbnail queue keeps timeline scrolling & playback silky-smooth
    m_queueTimer = new QTimer(this);
    m_queueTimer->setSingleShot(true);
    m_queueTimer->setInterval(8);
    connect(m_queueTimer, &QTimer::timeout, this, &KisAnimTimelineFrameDelegate::processThumbnailQueue);
}

KisAnimTimelineFrameDelegate::~KisAnimTimelineFrameDelegate()
{
}

void KisAnimTimelineFrameDelegate::setThumbnailMode(int mode)
{
    const int clamped = qBound(int(ThumbNone), mode, int(ThumbLarge));
    if (m_thumbnailMode != clamped) {
        m_thumbnailMode = clamped;
        invalidateThumbnailCache();
    }
}

void KisAnimTimelineFrameDelegate::invalidateThumbnailCache()
{
    ++m_cacheGeneration;
    m_thumbCache.clear();
    m_pendingQueue.clear();
    m_pendingKeys.clear();
}

void KisAnimTimelineFrameDelegate::processThumbnailQueue()
{
    if (m_pendingQueue.isEmpty() || m_thumbnailMode == ThumbNone) {
        return;
    }

    auto *view = qobject_cast<QAbstractItemView *>(parent());
    if (view) {
        if (auto *framesModel = qobject_cast<const KisAnimTimelineFramesModel *>(view->model())) {
            // Never steal frame time while animation playback is actively running
            if (framesModel->isPlaybackActive()) {
                m_queueTimer->start(120);
                return;
            }
        }
    }

    QElapsedTimer budget;
    budget.start();
    bool renderedAny = false;

    // Strict 6ms per-tick budget (max 2 thumbnails/tick) to maintain 60–120 FPS UI fluency
    int processed = 0;
    while (!m_pendingQueue.isEmpty() && processed < 2 && budget.elapsed() < 6) {
        PendingThumb item = m_pendingQueue.dequeue();
        m_pendingKeys.remove(item.cacheKey);

        if (item.generation != m_cacheGeneration || !item.index.isValid()) {
            continue;
        }
        if (m_thumbCache.contains(item.cacheKey)) {
            continue;
        }

        const QVariant v = item.index.data(Qt::UserRole + KisAbstractResourceModel::LargeThumbnail);
        const QImage img = v.value<QImage>();
        if (!img.isNull()) {
            const QImage scaled = img.scaled(item.cardSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            m_thumbCache.insert(item.cacheKey, new QPixmap(QPixmap::fromImage(scaled)));
            renderedAny = true;
        }
        ++processed;
    }

    if (renderedAny && view && view->viewport()) {
        view->viewport()->update();
    }

    if (!m_pendingQueue.isEmpty()) {
        m_queueTimer->start(8);
    }
}

void KisAnimTimelineFrameDelegate::drawFrameThumbnail(QPainter *painter, const QModelIndex &index, const QRect &rc) const
{
    if (m_thumbnailMode == ThumbNone || rc.width() < 24 || rc.height() < 24) {
        return;
    }

    const bool doesFrameExist = index.data(KisAnimTimelineFramesModel::FrameExistsRole).toBool();
    const bool hasContent = index.data(KisAnimTimelineFramesModel::FrameHasContent).toBool();
    if (!doesFrameExist || !hasContent) {
        return;
    }

    const QRect cardRect = rc.adjusted(3, 3, -3, -3);
    if (cardRect.width() < 12 || cardRect.height() < 12) {
        return;
    }

    const QString cacheKey = QStringLiteral("%1_%2_%3_%4x%5")
                                 .arg(index.row())
                                 .arg(index.column())
                                 .arg(m_cacheGeneration)
                                 .arg(cardRect.width())
                                 .arg(cardRect.height());

    QPixmap *cached = m_thumbCache.object(cacheKey);
    if (!cached && !m_pendingKeys.contains(cacheKey)) {
        // Enqueue for non-blocking time-sliced generation instead of stalling paint()
        m_pendingKeys.insert(cacheKey);
        m_pendingQueue.enqueue(PendingThumb{
            QPersistentModelIndex(index),
            cardRect.size(),
            cacheKey,
            m_cacheGeneration
        });
        if (m_queueTimer && !m_queueTimer->isActive()) {
            m_queueTimer->start(0);
        }
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPainterPath cardPath;
    cardPath.addRoundedRect(QRectF(cardRect), 5.0, 5.0);

    // Clean light canvas preview backdrop (or subtle dark shimmer while loading)
    painter->fillPath(cardPath, cached ? QColor("#F2F2F5") : QColor(42, 42, 54));

    if (cached && !cached->isNull()) {
        painter->save();
        painter->setClipPath(cardPath);
        const int x = cardRect.x() + (cardRect.width() - cached->width()) / 2;
        const int y = cardRect.y() + (cardRect.height() - cached->height()) / 2;
        painter->drawPixmap(x, y, *cached);
        painter->restore();
    }

    // Crisp rounded border
    const bool isActive = index.data(KisAnimTimelineFramesModel::ActiveFrameRole).toBool();
    painter->setPen(QPen(isActive ? QColor("#3B82F6") : QColor(255, 255, 255, 55), isActive ? 2.0 : 1.0));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(cardPath);

    // Subtle frame number badge on Medium / Large thumbnails
    if (m_thumbnailMode >= ThumbMedium) {
        const QString num = QString::number(index.column());
        QFont f = painter->font();
        f.setPixelSize(m_thumbnailMode == ThumbLarge ? 10 : 9);
        f.setBold(true);
        painter->setFont(f);
        const QRect badgeRect(cardRect.right() - 24, cardRect.bottom() - 15, 22, 13);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(18, 18, 24, 190));
        painter->drawRoundedRect(badgeRect, 3.0, 3.0);
        painter->setPen(QColor("#F2F2F7"));
        painter->drawText(badgeRect, Qt::AlignCenter, num);
    }

    painter->restore();
}

void KisAnimTimelineFrameDelegate::paintActiveFrameSelector(QPainter *painter, const QRect &rc, bool isCurrentFrame)
{
    painter->save();

    QColor lineColor = KisAnimTimelineColors::instance()->selectorColor();
    const int lineWidth = rc.width() > 20 ? 4 : 2;

    const int x0 = rc.x();
    const int y0 = rc.y();
    const int x1 = rc.right();
    const int y1 = rc.bottom();

    QVector<QLine> linesDark;
    linesDark << QLine(x0 + lineWidth / 2, y0, x0  + lineWidth / 2, y1);
    linesDark << QLine(x1 -  lineWidth / 2 + 1, y0, x1 - lineWidth / 2 + 1, y1);

    QPen oldPen = painter->pen();
    painter->setPen(QPen(lineColor, lineWidth));
    painter->drawLines(linesDark);
    painter->setPen(oldPen);

    if (isCurrentFrame) {
        QPen oldPen = painter->pen();
        QBrush oldBrush(painter->brush());

        painter->setPen(QPen(lineColor, 0));
        painter->setBrush(lineColor);

        painter->drawEllipse(rc.center(), 2,2);

        painter->setBrush(oldBrush);
        painter->setPen(oldPen);
    }

    painter->restore();
}

void KisAnimTimelineFrameDelegate::paintSpecialKeyframeIndicator(QPainter *painter, const QModelIndex &index, const QRect &rc) const
{
    painter->save();

    bool doesFrameExist = index.data(KisAnimTimelineFramesModel::FrameExistsRole).toBool();   /// does normal keyframe exist
    bool isEditable = index.data(KisAnimTimelineFramesModel::FrameEditableRole).toBool();
    bool hasContent = index.data(KisAnimTimelineFramesModel::FrameHasContent).toBool();     /// find out if frame is empty

    QColor color = qApp->palette().color(QPalette::Highlight);
    QColor baseColor = qApp->palette().color(QPalette::Base);
    QColor noLabelSetColor = qApp->palette().color(QPalette::Highlight); // if no color label is used

    // use color label if it exists. coloring follows very similar logic to the drawBackground() function except this is a bit simpler
    QVariant colorLabel = index.data(KisAnimTimelineFramesModel::FrameColorLabelIndexRole);
    if (colorLabel.isValid()) {
        color = labelColors.at(colorLabel.toInt());
    } else {
        color = noLabelSetColor;
    }

    if (!isEditable) {
        color = KisPaintingTweaks::blendColors(baseColor, color, 0.5);
    }

    if (doesFrameExist && hasContent) {
        color = baseColor; // special keyframe will be over filled in frame, so switch color so it is shown
    }

    QPen oldPen = painter->pen();
    QBrush oldBrush(painter->brush());

    painter->setPen(QPen(color, 0));
    painter->setBrush(color);

    QPointF center = rc.center();
    QPointF points[4] = {
        QPointF(center.x() + 4, center.y()   ),
        QPointF(center.x()    , center.y() - 4),
        QPointF(center.x() - 4, center.y()   ),
        QPointF(center.x()    , center.y() + 4)
    };
    painter->drawConvexPolygon(points, 4);

    painter->setBrush(oldBrush);
    painter->setPen(oldPen);

    painter->restore();
}

void KisAnimTimelineFrameDelegate::drawBackground(QPainter *painter, const QModelIndex &index, const QRect &rc) const
{
    painter->save();

    /// is the current layer actively selected (this is not the same as visibility)
    bool hasActiveLayerRole = index.data(KisAnimTimelineFramesModel::ActiveLayerRole).toBool();
    bool doesFrameExist = index.data(KisAnimTimelineFramesModel::FrameExistsRole).toBool();   /// does keyframe exist
    bool isEditable = index.data(KisAnimTimelineFramesModel::FrameEditableRole).toBool(); /// is layer editable
    bool hasContent = index.data(KisAnimTimelineFramesModel::FrameHasContent).toBool();     /// find out if frame is empty

    QColor color; // will get re-used for determining color
    QColor noLabelSetColor = qApp->palette().color(QPalette::Highlight); // if no color label is used
    QColor highlightColor = qApp->palette().color(QPalette::Highlight);
    QColor baseColor = qApp->palette().color(QPalette::Base);


    // pass for filling in the active row with slightly color difference
    if (hasActiveLayerRole) {
        color = KisPaintingTweaks::blendColors(baseColor, highlightColor, 0.8);
        painter->fillRect(rc, color);
    } else {
        color = KisPaintingTweaks::blendColors(baseColor, highlightColor, 0.95);
        painter->fillRect(rc, color);
    }

    // assign background color for frame depending on if the frame has a color label or not
    QVariant colorLabel = index.data(KisAnimTimelineFramesModel::FrameColorLabelIndexRole);
    if (colorLabel.isValid()) {
        color = labelColors.at(colorLabel.toInt());
    } else {
        color = noLabelSetColor;
    }


    // if layer is hidden, make the entire color more subtle.
    // this should be in effect for both fill color and empty outline color
    if (!isEditable) {
        color = KisPaintingTweaks::blendColors(baseColor, color, 0.7);
    }


    // how do we fill in a frame that has content
    // a keyframe will be totally filled in. A hold frame will have a line running through it
    if (hasContent && doesFrameExist) {
        painter->fillRect(rc, color);
    }

    // pass of outline for empty keyframes
    if (doesFrameExist && !hasContent) {

        QPen oldPen = painter->pen();
        QBrush oldBrush(painter->brush());

        painter->setPen(QPen(color, 2));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(rc);

        painter->setBrush(oldBrush);
        painter->setPen(oldPen);
    }

    // pass of hold frame line
    if (!doesFrameExist && hasContent) {

        // pretty much the same check as "isValid" above, but that isn't working with hold frames
         if (colorLabel.toInt() == 0) {
             color = noLabelSetColor;

             if (!isEditable) {
                 color = KisPaintingTweaks::blendColors(baseColor, color, 0.7);
             }
         }


        QPoint lineStart(rc.x(), (rc.y() + rc.height()/2));
        QPoint lineEnd(rc.x() + rc.width(), (rc.y() + rc.height()/2));

        QPen holdFramePen(color);
        holdFramePen.setWidth(1);

        painter->setPen(holdFramePen);
        painter->drawLine(QLine(lineStart, lineEnd));
    }

    painter->restore();
}

void KisAnimTimelineFrameDelegate::drawFocus(QPainter *painter,
                                           const QStyleOptionViewItem &option,
                                           const QRect &rect) const
{
    // copied from Qt 4.8!
    if ((option.state & QStyle::State_HasFocus) == 0 || !rect.isValid())
        return;

    painter->save();


    QStyleOptionFocusRect o;
    o.QStyleOption::operator=(option);
    o.rect = rect;
    o.state |= QStyle::State_KeyboardFocusChange;
    o.state |= QStyle::State_Item;
    QPalette::ColorGroup cg = (option.state & QStyle::State_Enabled)
                              ? QPalette::Normal : QPalette::Disabled;
    o.backgroundColor = option.palette.color(cg, (option.state & QStyle::State_Selected)
                                             ? QPalette::Highlight : QPalette::Window);
    const QWidget *widget = qobject_cast<QWidget*>(parent());
    QStyle *style = widget ? widget->style() : QApplication::style();
    style->drawPrimitive(QStyle::PE_FrameFocusRect, &o, painter, widget);

    painter->restore();
}

void KisAnimTimelineFrameDelegate::drawCloneGraphics(QPainter *painter, const QRect &rect) const
{
    painter->save();

    QBrush brush(stripes);
    brush.setStyle(Qt::TexturePattern);

    painter->setPen(Qt::NoPen);
    painter->setBrush(brush);
    painter->setOpacity(0.25f);
    painter->drawRect(rect);

    painter->restore();
}

void KisAnimTimelineFrameDelegate::paint(QPainter *painter,
                               const QStyleOptionViewItem &option,
                               const QModelIndex &index) const
{
    // draws background as well as fills normal keyframes
    drawBackground(painter, index, option.rect);

    // optional keyframe thumbnail preview (Small / Medium / Large)
    if (m_thumbnailMode != ThumbNone) {
        drawFrameThumbnail(painter, index, option.rect);
    }

    // Clone graphics..
    if (index.data(KisAnimTimelineFramesModel::CloneOfActiveFrame).toBool() && index.data(KisAnimTimelineFramesModel::ActiveLayerRole).toBool()) {
        drawCloneGraphics(painter, option.rect);
    }

    // creates a semi transparent orange rectangle in the frame that is actively selected on the active row
    if (option.showDecorationSelected &&
        (option.state & QStyle::State_Selected)) {
        painter->save();

        const QVariant data = index.data(KisAnimTimelineFramesModel::FrameEditableRole);
        bool isEditable = data.isValid() ? data.toBool() : true;

        QColor highlightColor = KisAnimTimelineColors::instance()->selectionColor();
        highlightColor.setAlpha(isEditable ? 128 : 64);
        QBrush brush = highlightColor;
        painter->fillRect(option.rect, brush);

        painter->restore();
    }

    // not sure what this is drawing
    drawFocus(painter, option, option.rect);

    // opacity keyframe, but NOT normal keyframes
    bool specialKeys = index.data(KisAnimTimelineFramesModel::SpecialKeyframeExists).toBool();
    if (specialKeys) {
        paintSpecialKeyframeIndicator(painter, index, option.rect);
    }

    // creates a border and dot on the selected frame on the active row
    bool active = index.data(KisAnimTimelineFramesModel::ActiveFrameRole).toBool();
    bool layerIsCurrent = index.data(KisAnimTimelineFramesModel::ActiveLayerRole).toBool();
    if (active) {
        paintActiveFrameSelector(painter, option.rect, layerIsCurrent);
    }

    { // Shade over anything that's outside of the animation range...
        if (index.data(KisAnimTimelineFramesModel::WithinClipRange).toBool() == false) {
            painter->save();

            painter->setOpacity(0.50f);
            painter->fillRect(option.rect, qApp->palette().color(QPalette::Base).darker(110));

            painter->restore();
        }
    }
}
