/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasRadialMenu.h"

#include "MCanvasCompat.h"
#include "MCanvasTheme.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace {
constexpr int kWheelSize = 316;
constexpr qreal kOuterR = 148.0;
constexpr qreal kInnerR = 46.0;
} // namespace

MCanvasRadialMenu::MCanvasRadialMenu(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(kWheelSize, kWheelSize);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_TranslucentBackground, true);
    loadSlotBindings();
    hide();
}

QList<MCanvasRadialMenu::ActionDef> MCanvasRadialMenu::allAvailableActions()
{
    return {
        {QStringLiteral("mirror_canvas"),       tr("Flip Canvas"),   QStringLiteral("⇄")},
        {QStringLiteral("grayscale_check"),     tr("Value Check"),   QStringLiteral("◐")},
        {QStringLiteral("reference_window"),    tr("Reference"),     QStringLiteral("🖼")},
        {QStringLiteral("clear_layer"),         tr("Clear Layer"),   QStringLiteral("⌫")},
        {QStringLiteral("alpha_lock"),          tr("Alpha Lock"),    QStringLiteral("🔒")},
        {QStringLiteral("merge_down"),          tr("Merge Down"),    QStringLiteral("⤓")},
        {QStringLiteral("new_layer"),           tr("New Layer"),     QStringLiteral("+")},
        {QStringLiteral("pure_canvas"),         tr("Pure Canvas"),   QStringLiteral("⛶")},
        {QStringLiteral("swap_colors"),         tr("Swap Color"),    QStringLiteral("⇆")},
        {QStringLiteral("transparent_color"),   tr("Transparent"),   QStringLiteral("▦")},
        {QStringLiteral("toggle_eraser"),       tr("Eraser"),        QStringLiteral("✎")},
        {QStringLiteral("toggle_timeline"),     tr("Timeline"),      QStringLiteral("▶")},
        {QStringLiteral("undo"),                tr("Undo"),          QStringLiteral("↶")},
        {QStringLiteral("redo"),                tr("Redo"),          QStringLiteral("↷")},
        {QStringLiteral("save_doc"),            tr("Save"),          QStringLiteral("✓")},
    };
}

QStringList MCanvasRadialMenu::defaultSlotActionIds()
{
    return {
        QStringLiteral("mirror_canvas"),
        QStringLiteral("grayscale_check"),
        QStringLiteral("reference_window"),
        QStringLiteral("new_layer"),
        QStringLiteral("merge_down"),
        QStringLiteral("alpha_lock"),
        QStringLiteral("clear_layer"),
        QStringLiteral("pure_canvas"),
    };
}

void MCanvasRadialMenu::loadSlotBindings()
{
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    m_slotIds = grp.readEntry(QStringLiteral("RadialQuickMenuSlots"), defaultSlotActionIds());
    const QStringList def = defaultSlotActionIds();
    while (m_slotIds.size() < 8) {
        m_slotIds.append(def[m_slotIds.size()]);
    }
    if (m_slotIds.size() > 8) {
        m_slotIds = m_slotIds.mid(0, 8);
    }
}

void MCanvasRadialMenu::saveSlotBindings()
{
    KSharedConfig::openConfig()->group(QStringLiteral("mCanvas")).writeEntry(
        QStringLiteral("RadialQuickMenuSlots"), m_slotIds);
}

MCanvasRadialMenu::ActionDef MCanvasRadialMenu::defForId(const QString &id) const
{
    for (const ActionDef &d : allAvailableActions()) {
        if (d.id == id) return d;
    }
    return {id, id, QStringLiteral("•")};
}

void MCanvasRadialMenu::popupAt(const QPoint &parentPos)
{
    if (!parentWidget()) return;
    const int x = qBound(8, parentPos.x() - width() / 2, qMax(8, parentWidget()->width() - width() - 8));
    const int y = qBound(8, parentPos.y() - height() / 2, qMax(8, parentWidget()->height() - height() - 8));
    move(x, y);
    m_hoveredSector = -1;
    show();
    raise();
    setFocus(Qt::PopupFocusReason);
    update();
}

void MCanvasRadialMenu::triggerHoveredAndClose()
{
    const int sec = m_hoveredSector;
    hide();
    if (sec >= 0 && sec < m_slotIds.size()) {
        Q_EMIT actionTriggered(m_slotIds[sec]);
    }
}

int MCanvasRadialMenu::sectorAt(const QPointF &pos) const
{
    const QPointF c(width() * 0.5, height() * 0.5);
    const QPointF d = pos - c;
    const qreal dist = qSqrt(d.x() * d.x() + d.y() * d.y());
    if (dist < kInnerR || dist > kOuterR + 12.0) return -1;
    // Angle 0 at top (-90 deg), clockwise 0..7
    qreal deg = qRadiansToDegrees(qAtan2(d.y(), d.x())) + 90.0 + 22.5;
    while (deg < 0.0) deg += 360.0;
    while (deg >= 360.0) deg -= 360.0;
    return qBound(0, int(deg / 45.0), 7);
}

void MCanvasRadialMenu::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QPointF c(width() * 0.5, height() * 0.5);
    const QColor accent = MCanvasTheme::loadConfig().accentColor;

    // Soft outer shadow ring
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 125));
    p.drawEllipse(c + QPointF(0, 4), kOuterR + 4.0, kOuterR + 4.0);

    // Draw 8 clean glassmorphic sectors
    const QRectF outerBox(c.x() - kOuterR, c.y() - kOuterR, kOuterR * 2.0, kOuterR * 2.0);
    const QRectF innerBox(c.x() - kInnerR, c.y() - kInnerR, kInnerR * 2.0, kInnerR * 2.0);

    for (int i = 0; i < 8; ++i) {
        // Qt arc angles: 0 deg = 3 o'clock, positive = counter-clockwise
        const qreal centerDeg = 90.0 - i * 45.0;
        const qreal startDeg = centerDeg - 21.2;
        const qreal spanDeg = 42.4;

        QPainterPath slice;
        slice.arcMoveTo(outerBox, startDeg);
        slice.arcTo(outerBox, startDeg, spanDeg);
        slice.arcTo(innerBox, startDeg + spanDeg, -spanDeg);
        slice.closeSubpath();

        const bool hov = (i == m_hoveredSector);
        p.fillPath(slice, hov ? accent : QColor(20, 20, 27, 232));
        p.setPen(QPen(hov ? QColor(255, 255, 255, 190) : QColor(255, 255, 255, 34), 1.1));
        p.drawPath(slice);

        // Sector glyph + compact label
        const qreal midRad = qDegreesToRadians(-centerDeg);
        const qreal midR = (kOuterR + kInnerR) * 0.51;
        const QPointF pt(c.x() + qCos(midRad) * midR, c.y() + qSin(midRad) * midR);

        const ActionDef def = defForId(m_slotIds[i]);
        QFont gf = p.font();
        gf.setPixelSize(16);
        gf.setBold(true);
        p.setFont(gf);
        p.setPen(hov ? QColor("#FFFFFF") : QColor("#F2F2F7"));
        p.drawText(QRectF(pt.x() - 36, pt.y() - 18, 72, 20), Qt::AlignCenter, def.glyph);

        QFont lf = p.font();
        lf.setPixelSize(10);
        lf.setBold(hov);
        p.setFont(lf);
        p.setPen(hov ? QColor("#FFFFFF") : QColor("#B4B4BE"));
        p.drawText(QRectF(pt.x() - 42, pt.y() + 2, 84, 16), Qt::AlignCenter, def.shortLabel);
    }

    // Center hub showing QuickMenu title / hovered action name
    p.setPen(QPen(QColor(255, 255, 255, 42), 1.2));
    p.setBrush(QColor(14, 14, 20, 245));
    p.drawEllipse(c, kInnerR - 4.0, kInnerR - 4.0);

    QFont hf = p.font();
    hf.setPixelSize(10);
    hf.setBold(true);
    p.setFont(hf);
    p.setPen(QColor("#E5E5EA"));
    const QString hubText = (m_hoveredSector >= 0 && m_hoveredSector < m_slotIds.size())
                                ? defForId(m_slotIds[m_hoveredSector]).shortLabel
                                : tr("QuickMenu\n(R-Click edit)");
    p.drawText(QRectF(c.x() - 40, c.y() - 24, 80, 48), Qt::AlignCenter | Qt::TextWordWrap, hubText);
}

void MCanvasRadialMenu::mouseMoveEvent(QMouseEvent *event)
{
    const int sec = sectorAt(MCanvasCompat::eventLocalPos(event));
    if (sec != m_hoveredSector) {
        m_hoveredSector = sec;
        update();
    }
}

void MCanvasRadialMenu::mousePressEvent(QMouseEvent *event)
{
    const int sec = sectorAt(MCanvasCompat::eventLocalPos(event));
    if (event->button() == Qt::RightButton) {
        if (sec >= 0) {
            openCustomizeMenuForSlot(sec, MCanvasCompat::eventGlobalPos(event));
        }
        return;
    }
    if (sec < 0) {
        hide();
        return;
    }
    m_hoveredSector = sec;
    update();
}

void MCanvasRadialMenu::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;
    const int sec = sectorAt(MCanvasCompat::eventLocalPos(event));
    hide();
    if (sec >= 0 && sec < m_slotIds.size()) {
        Q_EMIT actionTriggered(m_slotIds[sec]);
    }
}

void MCanvasRadialMenu::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        hide();
        return;
    }
    QWidget::keyPressEvent(event);
}

void MCanvasRadialMenu::openCustomizeMenuForSlot(int slotIndex, const QPoint &globalPos)
{
    QMenu menu(this);
    QAction *hdr = menu.addAction(tr("Assign Slot %1…").arg(slotIndex + 1));
    hdr->setEnabled(false);
    menu.addSeparator();
    for (const ActionDef &d : allAvailableActions()) {
        QAction *a = menu.addAction(QStringLiteral("%1  %2").arg(d.glyph, d.shortLabel));
        a->setCheckable(true);
        a->setChecked(m_slotIds[slotIndex] == d.id);
        connect(a, &QAction::triggered, this, [this, slotIndex, id = d.id]() {
            m_slotIds[slotIndex] = id;
            saveSlotBindings();
            update();
        });
    }
    menu.exec(globalPos);
}

#include "moc_MCanvasRadialMenu.cpp"
