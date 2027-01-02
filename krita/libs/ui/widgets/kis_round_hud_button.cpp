/*
 *  SPDX-FileCopyrightText: 2016 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_round_hud_button.h"

#include "mcanvas/MCanvasTheme.h"

#include <QPaintEvent>
#include <QPainter>

#include "kis_global.h"



struct KisRoundHudButton::Private
{
    Private() : isHighlighted(false) {}

    bool isHighlighted;
    QIcon onIcon;
    QIcon offIcon;
};

KisRoundHudButton::KisRoundHudButton(QWidget *parent)
    : QAbstractButton(parent),
      m_d(new Private)
{
    setMouseTracking(true);
}

KisRoundHudButton::~KisRoundHudButton()
{
}

void KisRoundHudButton::setOnOffIcons(const QIcon &on, const QIcon &off)
{
    m_d->onIcon = on;
    m_d->offIcon = off;
}

void KisRoundHudButton::paintEvent(QPaintEvent */*event*/)
{
    const MCanvasTheme::StyleConfig st = MCanvasTheme::loadConfig();
    const bool isLight = (st.themeMode == MCanvasTheme::StudioLight);
    const bool isOled = (st.themeMode == MCanvasTheme::OledBlack);
    const QColor accent = st.accentColor.isValid() ? st.accentColor : QColor(QStringLiteral("#7C5CFF"));
    const int alpha = qBound(185, qRound(st.hudOpacityPercent * 2.45), 248);

    const bool active = isDown() || (isCheckable() && isChecked());
    QColor bgCol = isLight ? QColor(246, 246, 250, alpha)
                 : isOled  ? QColor(12, 12, 16, alpha)
                           : QColor(24, 24, 32, alpha);
    if (active) {
        bgCol = accent;
    } else if (m_d->isHighlighted) {
        bgCol = isLight ? QColor(232, 232, 240, 245) : QColor(38, 38, 50, 245);
    }

    const QColor borderCol = active
        ? accent.lighter(120)
        : (m_d->isHighlighted
            ? accent
            : (isLight ? QColor(0, 0, 0, 34) : QColor(255, 255, 255, 38)));

    const qreal borderWidth = m_d->isHighlighted || active ? 1.8 : 1.2;
    const QPointF center = QRectF(rect()).center();
    const qreal radius = 0.5 * qMin(width(), height()) - 2.0;

    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    painter.setPen(QPen(borderCol, borderWidth));
    painter.setBrush(bgCol);

    painter.drawEllipse(center, radius, radius);

    if (!icon().isNull()) {
        const QIcon::Mode mode = isEnabled() ? QIcon::Normal : QIcon::Disabled;
        const QIcon::State state = isCheckable() && isChecked() ? QIcon::On : QIcon::Off;
        const QSize size = iconSize();

        QPixmap pixmap = icon().pixmap(size, mode, state);

        QPointF iconOffset(0.5 * (width() - size.width()),
                           0.5 * (height() - size.height()));

        painter.drawPixmap(iconOffset, pixmap);
    }

    if (!m_d->onIcon.isNull()) {
        const QIcon::Mode mode = isEnabled() ? QIcon::Normal : QIcon::Disabled;
        const QIcon icon = isCheckable() && isChecked() ? m_d->onIcon : m_d->offIcon;
        const QSize size = iconSize();

        QPixmap pixmap = icon.pixmap(size, mode);
        QPointF iconOffset(0.5 * (width() - size.width()),
                           0.5 * (height() - size.height()));

        painter.drawPixmap(iconOffset, pixmap);
    }
}

bool KisRoundHudButton::hitButton(const QPoint &pos) const
{
    const int borderWidth = 3;
    const QPointF center = QRectF(rect()).center();
    const qreal radius = 0.5 * (center.x() + center.y()) - borderWidth;

    return kisDistance(center, pos) < radius;
}

void KisRoundHudButton::mouseMoveEvent(QMouseEvent *event)
{
    bool isOver = hitButton(event->pos());
    if (isOver != m_d->isHighlighted) {
        m_d->isHighlighted = isOver;
        update();
    }
    
    QAbstractButton::mouseMoveEvent(event);
}

void KisRoundHudButton::leaveEvent(QEvent *event)
{
    Q_UNUSED(event);
    if (m_d->isHighlighted) {
        m_d->isHighlighted = false;
        update();
    }

    QAbstractButton::leaveEvent(event);
}
