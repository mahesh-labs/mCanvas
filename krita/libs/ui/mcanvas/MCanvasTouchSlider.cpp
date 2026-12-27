/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasTouchSlider.h"
#include "MCanvasCompat.h"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <QtMath>

MCanvasTouchSlider::MCanvasTouchSlider(QWidget *parent)
    : QWidget(parent)
{
    setOrientation(Qt::Vertical);
    setAttribute(Qt::WA_Hover, true);
}

void MCanvasTouchSlider::setOrientation(Qt::Orientation orientation)
{
    m_orientation = orientation;
    if (m_orientation == Qt::Vertical) {
        setFixedSize(38, 132);
        setCursor(Qt::SizeVerCursor);
    } else {
        setFixedSize(150, 36);
        setCursor(Qt::SizeHorCursor);
    }
    updateGeometry();
    update();
}

void MCanvasTouchSlider::setRange(qreal minVal, qreal maxVal)
{
    m_min = minVal;
    m_max = qMax(minVal + 0.001, maxVal);
    m_value = qBound(m_min, m_value, m_max);
    update();
}

void MCanvasTouchSlider::setLogarithmic(bool enabled)
{
    m_logarithmic = enabled;
    update();
}

void MCanvasTouchSlider::setSuffix(const QString &suffix)
{
    m_suffix = suffix;
    update();
}

void MCanvasTouchSlider::setAccentColor(const QColor &color)
{
    m_accent = color;
    update();
}

void MCanvasTouchSlider::setValue(qreal value)
{
    const qreal clamped = qBound(m_min, value, m_max);
    if (qFuzzyCompare(clamped + 1.0, m_value + 1.0)) {
        return;
    }
    m_value = clamped;
    update();
}

qreal MCanvasTouchSlider::valueToRatio(qreal val) const
{
    const qreal clamped = qBound(m_min, val, m_max);
    if (m_logarithmic && m_min > 0.0) {
        const qreal logMin = std::log(m_min);
        const qreal logMax = std::log(m_max);
        return qBound(0.0, (std::log(clamped) - logMin) / (logMax - logMin), 1.0);
    }
    return qBound(0.0, (clamped - m_min) / (m_max - m_min), 1.0);
}

qreal MCanvasTouchSlider::ratioToValue(qreal ratio) const
{
    const qreal r = qBound(0.0, ratio, 1.0);
    if (m_logarithmic && m_min > 0.0) {
        const qreal logMin = std::log(m_min);
        const qreal logMax = std::log(m_max);
        return std::exp(logMin + r * (logMax - logMin));
    }
    return m_min + r * (m_max - m_min);
}

void MCanvasTouchSlider::updateFromPos(const QPointF &pos)
{
    qreal ratio = 0.0;
    if (m_orientation == Qt::Vertical) {
        const qreal trackTop = 8.0;
        const qreal trackBottom = qMax(trackTop + 1.0, height() - 24.0);
        ratio = 1.0 - qBound(0.0, (pos.y() - trackTop) / (trackBottom - trackTop), 1.0);
    } else {
        const qreal trackLeft = 10.0;
        const qreal trackRight = qMax(trackLeft + 1.0, width() - 44.0);
        ratio = qBound(0.0, (pos.x() - trackLeft) / (trackRight - trackLeft), 1.0);
    }

    const qreal newVal = ratioToValue(ratio);
    if (!qFuzzyCompare(newVal + 1.0, m_value + 1.0)) {
        m_value = newVal;
        update();
        Q_EMIT valueChanged(m_value);
    }
}

void MCanvasTouchSlider::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal ratio = valueToRatio(m_value);
    const QString text = QString::number(qRound(m_value)) + m_suffix;

    QFont f = font();
    f.setPixelSize(10);
    f.setBold(true);

    if (m_orientation == Qt::Vertical) {
        // Dedicated track above + clean centered readout row below (never colliding with curved ends!)
        const QRectF trackRect(9.0, 4.0, width() - 18.0, height() - 24.0);
        const qreal radius = trackRect.width() / 2.0;

        QPainterPath trackPath;
        trackPath.addRoundedRect(trackRect, radius, radius);
        p.fillPath(trackPath, QColor(255, 255, 255, 22));
        p.setPen(QPen(QColor(255, 255, 255, 35), 1.0));
        p.drawPath(trackPath);

        const qreal fillHeight = qMax(radius * 1.3, trackRect.height() * ratio);
        QRectF fillRect(trackRect.left(),
                        trackRect.bottom() - fillHeight,
                        trackRect.width(),
                        fillHeight);

        p.save();
        p.setClipPath(trackPath);
        QColor fillCol = m_accent;
        fillCol.setAlpha(m_dragging ? 240 : 195);
        p.fillRect(fillRect, fillCol);
        p.restore();

        const qreal thumbY = qBound(trackRect.top() + 7.0,
                                    trackRect.bottom() - trackRect.height() * ratio,
                                    trackRect.bottom() - 7.0);
        QRectF thumbRect(trackRect.left() + 3.0, thumbY - 2.5, trackRect.width() - 6.0, 5.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 245));
        p.drawRoundedRect(thumbRect, 2.5, 2.5);

        // Auto-fit text cleanly inside the full rail width below the track
        while (f.pixelSize() > 8 && QFontMetrics(f).horizontalAdvance(text) > width() - 2) {
            f.setPixelSize(f.pixelSize() - 1);
        }
        p.setFont(f);
        p.setPen(QColor(235, 235, 242, m_dragging ? 255 : 210));
        const QRectF labelRect(0.0, trackRect.bottom() + 3.0, width(), height() - trackRect.bottom() - 3.0);
        p.drawText(labelRect, Qt::AlignCenter, text);
    } else {
        // Dedicated track on left + clean aligned readout slot on right (never overlapped by thumb!)
        const qreal labelW = 38.0;
        const QRectF trackRect(6.0, 8.0, width() - labelW - 10.0, height() - 16.0);
        const qreal radius = trackRect.height() / 2.0;

        QPainterPath trackPath;
        trackPath.addRoundedRect(trackRect, radius, radius);
        p.fillPath(trackPath, QColor(255, 255, 255, 22));
        p.setPen(QPen(QColor(255, 255, 255, 35), 1.0));
        p.drawPath(trackPath);

        const qreal fillWidth = qMax(radius * 1.3, trackRect.width() * ratio);
        QRectF fillRect(trackRect.left(),
                        trackRect.top(),
                        fillWidth,
                        trackRect.height());

        p.save();
        p.setClipPath(trackPath);
        QColor fillCol = m_accent;
        fillCol.setAlpha(m_dragging ? 240 : 195);
        p.fillRect(fillRect, fillCol);
        p.restore();

        const qreal thumbX = qBound(trackRect.left() + 7.0,
                                    trackRect.left() + trackRect.width() * ratio,
                                    trackRect.right() - 7.0);
        QRectF thumbRect(thumbX - 2.5, trackRect.top() + 3.0, 5.0, trackRect.height() - 6.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 245));
        p.drawRoundedRect(thumbRect, 2.5, 2.5);

        while (f.pixelSize() > 8 && QFontMetrics(f).horizontalAdvance(text) > labelW - 2) {
            f.setPixelSize(f.pixelSize() - 1);
        }
        p.setFont(f);
        p.setPen(QColor(235, 235, 242, m_dragging ? 255 : 215));
        const QRectF labelRect(trackRect.right() + 4.0, 0.0, labelW, height());
        p.drawText(labelRect, Qt::AlignCenter, text);
    }
}

void MCanvasTouchSlider::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        updateFromPos(MCanvasCompat::eventLocalPos(event));
        event->accept();
    }
}

void MCanvasTouchSlider::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging) {
        updateFromPos(MCanvasCompat::eventLocalPos(event));
        event->accept();
    }
}

void MCanvasTouchSlider::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        update();
        event->accept();
    }
}

void MCanvasTouchSlider::wheelEvent(QWheelEvent *event)
{
    const qreal delta = event->angleDelta().y() > 0 ? 0.04 : -0.04;
    const qreal newRatio = qBound(0.0, valueToRatio(m_value) + delta, 1.0);
    const qreal newVal = ratioToValue(newRatio);
    m_value = newVal;
    update();
    Q_EMIT valueChanged(m_value);
    event->accept();
}
