/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_TOUCH_SLIDER_H
#define MCANVAS_TOUCH_SLIDER_H

#include <QColor>
#include <QWidget>

/**
 * Dual-orientation Procreate-style touch slider for brush size (logarithmic)
 * and brush opacity (linear) inside the draggable/snappable slider HUD box.
 */
class MCanvasTouchSlider : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasTouchSlider(QWidget *parent = nullptr);

    void setOrientation(Qt::Orientation orientation);
    Qt::Orientation orientation() const { return m_orientation; }

    void setRange(qreal minVal, qreal maxVal);
    void setLogarithmic(bool enabled);
    void setSuffix(const QString &suffix);
    void setAccentColor(const QColor &color);
    void setValue(qreal value);
    qreal value() const { return m_value; }

Q_SIGNALS:
    void valueChanged(qreal newValue);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    qreal valueToRatio(qreal val) const;
    qreal ratioToValue(qreal ratio) const;
    void updateFromPos(const QPointF &pos);

    Qt::Orientation m_orientation {Qt::Vertical};
    qreal m_min {1.0};
    qreal m_max {1000.0};
    qreal m_value {20.0};
    bool m_logarithmic {false};
    bool m_dragging {false};
    QString m_suffix;
    QColor m_accent {QColor(QStringLiteral("#3B82F6"))};
};

#endif // MCANVAS_TOUCH_SLIDER_H
