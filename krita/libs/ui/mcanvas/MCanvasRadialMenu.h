/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_RADIAL_MENU_H
#define MCANVAS_RADIAL_MENU_H

#include <QStringList>
#include <QWidget>

/**
 * Sleek 8-sector customizable Radial QuickMenu popping right under the cursor (hotkey Q).
 * Right-click any sector to reassign its action; saved persistently to kritarc.
 */
class MCanvasRadialMenu : public QWidget
{
    Q_OBJECT

public:
    struct ActionDef {
        QString id;
        QString shortLabel;
        QString glyph;
    };

    explicit MCanvasRadialMenu(QWidget *parent = nullptr);
    ~MCanvasRadialMenu() override = default;

    void popupAt(const QPoint &parentPos);
    void triggerHoveredAndClose();

    static QList<ActionDef> allAvailableActions();
    static QStringList defaultSlotActionIds();

Q_SIGNALS:
    void actionTriggered(const QString &actionId);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void loadSlotBindings();
    void saveSlotBindings();
    int sectorAt(const QPointF &pos) const;
    ActionDef defForId(const QString &id) const;
    void openCustomizeMenuForSlot(int slotIndex, const QPoint &globalPos);

    QStringList m_slotIds; // 8 slots
    int m_hoveredSector {-1};
};

#endif // MCANVAS_RADIAL_MENU_H
