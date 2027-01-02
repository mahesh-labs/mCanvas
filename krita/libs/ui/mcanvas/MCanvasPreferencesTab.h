/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_PREFERENCES_TAB_H
#define MCANVAS_PREFERENCES_TAB_H

#include "MCanvasTheme.h"

#include <QColor>
#include <QList>
#include <QWidget>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QSlider;

/**
 * Custom mCanvas Preferences page embedded in Settings (KisDlgPreferences).
 * Uses an instant local Live HUD Preview card (zero lag while dragging sliders)
 * and applies the global stylesheet cleanly in one pass on OK.
 */
class MCanvasPreferencesTab : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasPreferencesTab(QWidget *parent = nullptr);

    void save();
    void revert();
    void setDefault();

private:
    void loadFromConfig(const MCanvasTheme::StyleConfig &style,
                        bool autoSaveEnabled,
                        int autoSaveIntervalSec,
                        int timelineThumbMode);
    void updateLivePreviewCard();
    void updateAccentVisuals();
    void updateCanvasBgVisuals();
    MCanvasTheme::StyleConfig currentStyleConfig() const;

    QColor m_accentColor {QColor(QStringLiteral("#3B82F6"))};
    QColor m_canvasBgColor {QColor(QStringLiteral("#16161C"))};
    bool m_canvasBgDirty {false};
    bool m_loading {false};

    // Instant local preview widgets (<0.1ms update, no global qApp repolish!)
    QFrame *m_previewCanvas {nullptr};
    QFrame *m_previewPill {nullptr};
    QLabel *m_previewActiveBtn {nullptr};
    QList<QLabel *> m_previewIdleBtns;
    QLabel *m_previewBadge {nullptr};

    // Controls
    QButtonGroup *m_themeGroup {nullptr};
    QList<QPushButton *> m_swatchButtons;
    QPushButton *m_customAccentBtn {nullptr};
    QLabel *m_accentHexLabel {nullptr};

    QList<QPushButton *> m_canvasBgSwatchButtons;
    QPushButton *m_customCanvasBgBtn {nullptr};
    QPushButton *m_resetCanvasBgBtn {nullptr};
    QLabel *m_canvasBgHexLabel {nullptr};

    QSlider *m_radiusSlider {nullptr};
    QLabel *m_radiusValueLabel {nullptr};

    QSlider *m_opacitySlider {nullptr};
    QLabel *m_opacityValueLabel {nullptr};

    QComboBox *m_btnSizeCombo {nullptr};
    QCheckBox *m_snapGuidesCheck {nullptr};
    QCheckBox *m_separateEraserCheck {nullptr};
    QCheckBox *m_quickShapeCheck {nullptr};
    QCheckBox *m_touchGesturesCheck {nullptr};
    QLabel *m_syncFolderLabel {nullptr};
    QString m_customSyncFolder;

    QComboBox *m_thumbModeCombo {nullptr};
    QCheckBox *m_autoSaveCheck {nullptr};
    QComboBox *m_autoSaveIntervalCombo {nullptr};

    QCheckBox *m_autoUpdateCheck {nullptr};
    QCheckBox *m_remoteNotifCheck {nullptr};

    // Stylus barrel button mapping
    QComboBox *m_stylusLowerCombo {nullptr};
    QComboBox *m_stylusUpperCombo {nullptr};
};

#endif // MCANVAS_PREFERENCES_TAB_H
