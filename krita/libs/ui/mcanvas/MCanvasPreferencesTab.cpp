/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasPreferencesTab.h"

#include "MCanvasCompat.h"
#include "MCanvasNotifications.h"
#include "MCanvasUpdater.h"

#include "kis_config.h"
#include "kis_config_notifier.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QTabletEvent>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QLabel *makePrefsSection(const QString &title, QWidget *parent)
{
    auto *lbl = new QLabel(title.toUpper(), parent);
    lbl->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 11px; font-weight: 700; letter-spacing: 0.9px; "
        "padding-top: 6px; background: transparent; border: none;"));
    return lbl;
}

} // namespace

MCanvasPreferencesTab::MCanvasPreferencesTab(QWidget *parent)
    : QWidget(parent)
{
    const MCanvasTheme::StyleConfig initialStyle = MCanvasTheme::loadConfig();
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    const bool initialAutoSaveEnabled = grp.readEntry(QStringLiteral("AutoSaveEnabled"), true);
    const int initialAutoSaveInterval = qBound(15, grp.readEntry(QStringLiteral("AutoSaveIntervalSec"), 60), 1800);
    const int initialThumbMode = qBound(0, grp.readEntry(QStringLiteral("TimelineThumbMode"), 1), 3);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));

    auto *content = new QWidget(scroll);
    auto *root = new QVBoxLayout(content);
    root->setContentsMargins(6, 4, 12, 16);
    root->setSpacing(12);

    // ===== Instant Local HUD Live Preview Card (0ms updates while dragging!) =====
    m_previewCanvas = new QFrame(content);
    m_previewCanvas->setFixedHeight(84);
    auto *prevCanvasLayout = new QHBoxLayout(m_previewCanvas);
    prevCanvasLayout->setContentsMargins(16, 12, 16, 12);
    prevCanvasLayout->setSpacing(12);

    m_previewPill = new QFrame(m_previewCanvas);
    auto *pillLayout = new QHBoxLayout(m_previewPill);
    pillLayout->setContentsMargins(8, 6, 8, 6);
    pillLayout->setSpacing(6);

    auto *gripLbl = new QLabel(QStringLiteral("⋮⋮"), m_previewPill);
    gripLbl->setStyleSheet(QStringLiteral("color: rgba(160,160,175,180); font-size: 11px; background: transparent; border: none;"));
    pillLayout->addWidget(gripLbl);

    m_previewActiveBtn = new QLabel(QStringLiteral("✎"), m_previewPill);
    m_previewActiveBtn->setAlignment(Qt::AlignCenter);
    pillLayout->addWidget(m_previewActiveBtn);

    const QStringList glyphs = {QStringLiteral("⌫"), QStringLiteral("❐"), QStringLiteral("▶"), QStringLiteral("+")};
    for (const QString &g : glyphs) {
        auto *lbl = new QLabel(g, m_previewPill);
        lbl->setAlignment(Qt::AlignCenter);
        pillLayout->addWidget(lbl);
        m_previewIdleBtns.append(lbl);
    }

    prevCanvasLayout->addWidget(m_previewPill, 0, Qt::AlignVCenter);
    prevCanvasLayout->addStretch(1);

    m_previewBadge = new QLabel(tr("Live Preview — Click OK to apply"), m_previewCanvas);
    prevCanvasLayout->addWidget(m_previewBadge, 0, Qt::AlignVCenter);

    root->addWidget(m_previewCanvas);

    // ===== Section 1: Appearance & Accent =====
    root->addWidget(makePrefsSection(tr("Appearance & Studio Theme"), content));

    auto *appearCard = new QFrame(content);
    appearCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *appearForm = new QFormLayout(appearCard);
    appearForm->setContentsMargins(16, 16, 16, 16);
    appearForm->setSpacing(14);

    // Theme mode segmented control
    auto *themeRow = new QWidget(appearCard);
    auto *themeLayout = new QHBoxLayout(themeRow);
    themeLayout->setContentsMargins(0, 0, 0, 0);
    themeLayout->setSpacing(6);
    m_themeGroup = new QButtonGroup(this);
    m_themeGroup->setExclusive(true);
    const QStringList themeLabels = {tr("Obsidian Dark"), tr("Pure OLED Black"), tr("Studio Light")};
    for (int i = 0; i < themeLabels.size(); ++i) {
        auto *btn = new QPushButton(themeLabels[i], themeRow);
        btn->setObjectName(QStringLiteral("mcanvasSegBtn"));
        btn->setCheckable(true);
        m_themeGroup->addButton(btn, i);
        themeLayout->addWidget(btn, 1);
    }
    connect(m_themeGroup, &QButtonGroup::idClicked, this, [this](int) { updateLivePreviewCard(); });
    appearForm->addRow(tr("Theme Mode"), themeRow);

    // Accent color swatches + custom picker
    auto *accentWrap = new QWidget(appearCard);
    auto *accentLayout = new QHBoxLayout(accentWrap);
    accentLayout->setContentsMargins(0, 0, 0, 0);
    accentLayout->setSpacing(8);

    const QList<QColor> swatches = {
        QColor(QStringLiteral("#3B82F6")), // Ocean Blue
        QColor(QStringLiteral("#8B5CF6")), // Violet
        QColor(QStringLiteral("#F43F5E")), // Rose
        QColor(QStringLiteral("#10B981")), // Emerald
        QColor(QStringLiteral("#F59E0B")), // Amber
        QColor(QStringLiteral("#06B6D4")), // Cyan
        QColor(QStringLiteral("#EC4899")), // Pink
        QColor(QStringLiteral("#A1A1AA")), // Mono Silver
    };
    for (const QColor &c : swatches) {
        auto *sw = new QPushButton(accentWrap);
        sw->setFixedSize(28, 28);
        sw->setCursor(Qt::PointingHandCursor);
        sw->setToolTip(c.name().toUpper());
        sw->setProperty("swatchHex", c.name());
        connect(sw, &QPushButton::clicked, this, [this, c]() {
            m_accentColor = c;
            updateAccentVisuals();
            updateLivePreviewCard();
        });
        m_swatchButtons.append(sw);
        accentLayout->addWidget(sw);
    }

    m_customAccentBtn = new QPushButton(tr("Custom…"), accentWrap);
    m_customAccentBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(m_customAccentBtn, &QPushButton::clicked, this, [this]() {
        const QColor chosen = QColorDialog::getColor(m_accentColor, this, tr("Choose mCanvas Accent Color"));
        if (chosen.isValid()) {
            m_accentColor = chosen;
            updateAccentVisuals();
            updateLivePreviewCard();
        }
    });
    accentLayout->addWidget(m_customAccentBtn);

    m_accentHexLabel = new QLabel(accentWrap);
    m_accentHexLabel->setStyleSheet(QStringLiteral("color: #AEAEB2; font-family: monospace; font-size: 12px;"));
    accentLayout->addWidget(m_accentHexLabel);
    accentLayout->addStretch(1);
    appearForm->addRow(tr("Accent Color"), accentWrap);

    // Canvas Surround Background Color + Custom picker + Reset to Default (#808080)
    auto *cbgWrap = new QWidget(appearCard);
    auto *cbgLayout = new QHBoxLayout(cbgWrap);
    cbgLayout->setContentsMargins(0, 0, 0, 0);
    cbgLayout->setSpacing(8);

    const QList<QPair<QColor, QString>> bgSwatches = {
        {QColor(QStringLiteral("#16161C")), tr("Obsidian Default (#16161C)")},
        {QColor(QStringLiteral("#000000")), tr("Pure Black (#000000)")},
        {QColor(QStringLiteral("#27272A")), tr("Dark Studio (#27272A)")},
        {QColor(QStringLiteral("#52525B")), tr("Mid Graphite (#52525B)")},
        {QColor(128, 128, 128), tr("Neutral Grey (#808080)")},
        {QColor(QStringLiteral("#D6D3CD")), tr("Warm Light (#D6D3CD)")},
    };
    for (const auto &entry : bgSwatches) {
        auto *sw = new QPushButton(cbgWrap);
        sw->setFixedSize(28, 28);
        sw->setCursor(Qt::PointingHandCursor);
        sw->setToolTip(entry.second);
        sw->setProperty("swatchHex", entry.first.name());
        connect(sw, &QPushButton::clicked, this, [this, c = entry.first]() {
            m_canvasBgColor = c;
            m_canvasBgDirty = true;
            updateCanvasBgVisuals();
            updateLivePreviewCard();
        });
        m_canvasBgSwatchButtons.append(sw);
        cbgLayout->addWidget(sw);
    }

    m_customCanvasBgBtn = new QPushButton(tr("Custom…"), cbgWrap);
    m_customCanvasBgBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(m_customCanvasBgBtn, &QPushButton::clicked, this, [this]() {
        const QColor chosen = QColorDialog::getColor(m_canvasBgColor, this, tr("Choose Canvas Background Color"));
        if (chosen.isValid()) {
            m_canvasBgColor = chosen;
            m_canvasBgDirty = true;
            updateCanvasBgVisuals();
            updateLivePreviewCard();
        }
    });
    cbgLayout->addWidget(m_customCanvasBgBtn);

    m_resetCanvasBgBtn = new QPushButton(tr("Reset Default"), cbgWrap);
    m_resetCanvasBgBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    m_resetCanvasBgBtn->setToolTip(tr("Reset canvas background back to default Obsidian (#16161C)"));
    connect(m_resetCanvasBgBtn, &QPushButton::clicked, this, [this]() {
        m_canvasBgColor = KisConfig(true).canvasBorderColor(true);
        m_canvasBgDirty = true;
        updateCanvasBgVisuals();
        updateLivePreviewCard();
    });
    cbgLayout->addWidget(m_resetCanvasBgBtn);

    m_canvasBgHexLabel = new QLabel(cbgWrap);
    m_canvasBgHexLabel->setStyleSheet(QStringLiteral("color: #AEAEB2; font-family: monospace; font-size: 12px;"));
    cbgLayout->addWidget(m_canvasBgHexLabel);
    cbgLayout->addStretch(1);
    appearForm->addRow(tr("Canvas Background"), cbgWrap);

    // Box Curve Radius (0 = sharp square, 24 = full capsule pill)
    auto *radRow = new QHBoxLayout();
    m_radiusSlider = new QSlider(Qt::Horizontal, appearCard);
    m_radiusSlider->setRange(0, 24);
    m_radiusValueLabel = new QLabel(appearCard);
    m_radiusValueLabel->setFixedWidth(48);
    connect(m_radiusSlider, &QSlider::valueChanged, this, [this](int val) {
        m_radiusValueLabel->setText(QStringLiteral("%1 px").arg(val));
        updateLivePreviewCard();
    });
    radRow->addWidget(m_radiusSlider, 1);
    radRow->addWidget(m_radiusValueLabel);
    appearForm->addRow(tr("Box Curve Radius"), radRow);

    // HUD Box Opacity
    auto *opRow = new QHBoxLayout();
    m_opacitySlider = new QSlider(Qt::Horizontal, appearCard);
    m_opacitySlider->setRange(55, 100);
    m_opacityValueLabel = new QLabel(appearCard);
    m_opacityValueLabel->setFixedWidth(48);
    connect(m_opacitySlider, &QSlider::valueChanged, this, [this](int val) {
        m_opacityValueLabel->setText(QStringLiteral("%1%").arg(val));
        updateLivePreviewCard();
    });
    opRow->addWidget(m_opacitySlider, 1);
    opRow->addWidget(m_opacityValueLabel);
    appearForm->addRow(tr("HUD Box Opacity"), opRow);

    // HUD Button Size
    m_btnSizeCombo = new QComboBox(appearCard);
    m_btnSizeCombo->addItem(tr("Compact (32 px)"), 32);
    m_btnSizeCombo->addItem(tr("Standard (36 px)"), 36);
    m_btnSizeCombo->addItem(tr("Comfortable (40 px)"), 40);
    m_btnSizeCombo->addItem(tr("Touch / Tablet (44 px)"), 44);
    connect(m_btnSizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        updateLivePreviewCard();
    });
    appearForm->addRow(tr("HUD Button Size"), m_btnSizeCombo);

    root->addWidget(appearCard);

    // ===== Section 2: Draggable HUD Boxes & Snapping =====
    root->addWidget(makePrefsSection(tr("HUD Boxes & Snapping"), content));

    auto *hudCard = new QFrame(content);
    hudCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *hudLayout = new QVBoxLayout(hudCard);
    hudLayout->setContentsMargins(16, 14, 16, 14);
    hudLayout->setSpacing(10);

    m_snapGuidesCheck = new QCheckBox(tr("Show drop-zone snap preview while dragging HUD boxes"), hudCard);
    hudLayout->addWidget(m_snapGuidesCheck);

    auto *resetRow = new QHBoxLayout();
    auto *resetHint = new QLabel(
        tr("Drag any HUD box (Menu, Tools, Sliders) by its grip to snap it to Top, Bottom, Left, or Right."),
        hudCard);
    resetHint->setWordWrap(true);
    auto *resetHudBtn = new QPushButton(tr("Reset Box Positions"), hudCard);
    resetHudBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(resetHudBtn, &QPushButton::clicked, this, []() {
        MCanvasTheme::Notifier::instance()->notifyResetHudLayout();
    });
    resetRow->addWidget(resetHint, 1);
    resetRow->addWidget(resetHudBtn);
    hudLayout->addLayout(resetRow);

    root->addWidget(hudCard);

    // ===== Section 2b: Brush & Eraser Workflow =====
    root->addWidget(makePrefsSection(tr("Brush & Eraser Workflow"), content));

    auto *brushCard = new QFrame(content);
    brushCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *brushLayout = new QVBoxLayout(brushCard);
    brushLayout->setContentsMargins(16, 14, 16, 14);
    brushLayout->setSpacing(6);

    m_separateEraserCheck = new QCheckBox(
        tr("Separate Eraser tool & Transparent Color swatch (Clip Studio mode)"), brushCard);
    brushLayout->addWidget(m_separateEraserCheck);

    auto *sepEraserHint = new QLabel(
        tr("Gives Eraser (E) its own independent brush selector, size, and opacity, and adds a checkered transparent "
           "color swatch below the Color Picker (C) so your Paint Brush can also erase seamlessly. "
           "Uncheck to use Krita's classic shared-eraser mode."),
        brushCard);
    sepEraserHint->setWordWrap(true);
    sepEraserHint->setStyleSheet(QStringLiteral("color: #8E8E93; font-size: 11px; background: transparent; border: none;"));
    brushLayout->addWidget(sepEraserHint);

    m_quickShapeCheck = new QCheckBox(
        tr("QuickShape: hold pen still at end of stroke to snap crisp lines & ellipses"), brushCard);
    brushLayout->addWidget(m_quickShapeCheck);

    m_touchGesturesCheck = new QCheckBox(
        tr("Multi-Touch Gestures (2-finger Undo, 3-finger Redo, 4-finger Pure Canvas, Long-press Eyedropper)"), brushCard);
    brushLayout->addWidget(m_touchGesturesCheck);

    root->addWidget(brushCard);

    // ===== Section 2c: Cross-Device Library & Sync Folder =====
    root->addWidget(makePrefsSection(tr("Library & Cross-Device Sync Folder"), content));

    auto *syncCard = new QFrame(content);
    syncCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *syncLay = new QVBoxLayout(syncCard);
    syncLay->setContentsMargins(16, 14, 16, 14);
    syncLay->setSpacing(8);

    auto *syncRow = new QHBoxLayout();
    m_syncFolderLabel = new QLabel(tr("Default (Pictures/mCanvas/Sketchbooks)"), syncCard);
    m_syncFolderLabel->setStyleSheet(QStringLiteral("color: #E5E5EA; font-size: 12px; background: transparent; border: none;"));
    m_syncFolderLabel->setWordWrap(true);

    auto *browseSyncBtn = new QPushButton(tr("Choose Folder…"), syncCard);
    browseSyncBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(browseSyncBtn, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(
            this, tr("Choose Synced mCanvas Library Folder (Syncthing, Drive, Nextcloud, OneDrive)"),
            m_customSyncFolder);
        if (!dir.isEmpty()) {
            m_customSyncFolder = dir;
            m_syncFolderLabel->setText(dir);
        }
    });

    auto *resetSyncBtn = new QPushButton(tr("Reset"), syncCard);
    resetSyncBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(resetSyncBtn, &QPushButton::clicked, this, [this]() {
        m_customSyncFolder.clear();
        m_syncFolderLabel->setText(tr("Default (Pictures/mCanvas/Sketchbooks)"));
    });

    syncRow->addWidget(m_syncFolderLabel, 1);
    syncRow->addWidget(browseSyncBtn);
    syncRow->addWidget(resetSyncBtn);
    syncLay->addLayout(syncRow);

    auto *syncHint = new QLabel(
        tr("Point to any Syncthing, Google Drive, OneDrive, or Nextcloud folder to keep Sketchbooks synced across desktop & Android."),
        syncCard);
    syncHint->setWordWrap(true);
    syncHint->setStyleSheet(QStringLiteral("color: #8E8E93; font-size: 11px; background: transparent; border: none;"));
    syncLay->addWidget(syncHint);

    root->addWidget(syncCard);

    // ===== Section 3: Animation & Auto-Save =====
    root->addWidget(makePrefsSection(tr("Animation & Auto-Save"), content));

    auto *animCard = new QFrame(content);
    animCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *animForm = new QFormLayout(animCard);
    animForm->setContentsMargins(16, 14, 16, 14);
    animForm->setSpacing(12);

    m_thumbModeCombo = new QComboBox(animCard);
    m_thumbModeCombo->addItem(tr("No Thumbnails"), 0);
    m_thumbModeCombo->addItem(tr("Small Thumbnails"), 1);
    m_thumbModeCombo->addItem(tr("Medium Thumbnails"), 2);
    m_thumbModeCombo->addItem(tr("Large Thumbnails"), 3);
    animForm->addRow(tr("Timeline Frame Previews"), m_thumbModeCombo);

    auto *asRow = new QHBoxLayout();
    m_autoSaveCheck = new QCheckBox(tr("Enable Background Auto-Save"), animCard);
    m_autoSaveIntervalCombo = new QComboBox(animCard);
    m_autoSaveIntervalCombo->addItem(tr("Every 30 seconds"), 30);
    m_autoSaveIntervalCombo->addItem(tr("Every 1 minute"), 60);
    m_autoSaveIntervalCombo->addItem(tr("Every 2 minutes"), 120);
    m_autoSaveIntervalCombo->addItem(tr("Every 5 minutes"), 300);
    connect(m_autoSaveCheck, &QCheckBox::toggled, m_autoSaveIntervalCombo, &QComboBox::setEnabled);
    asRow->addWidget(m_autoSaveCheck, 1);
    asRow->addWidget(m_autoSaveIntervalCombo);
    animForm->addRow(tr("Auto-Save"), asRow);

    root->addWidget(animCard);

    // ===== Section 3b: Stylus Barrel Buttons & Live Pressure Scratchpad =====
    root->addWidget(makePrefsSection(tr("Stylus & Pen Input"), content));

    auto *stylusCard = new QFrame(content);
    stylusCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *stylusLay = new QVBoxLayout(stylusCard);
    stylusLay->setContentsMargins(16, 14, 16, 14);
    stylusLay->setSpacing(10);

    auto *stylusForm = new QFormLayout();
    stylusForm->setSpacing(10);
    auto populateStylusCombo = [](QComboBox *cb) {
        cb->addItem(tr("Default (System / Krita)"), QStringLiteral("default"));
        cb->addItem(tr("Open Radial QuickMenu"),    QStringLiteral("radial"));
        cb->addItem(tr("Sample Color (Eyedropper)"), QStringLiteral("eyedropper"));
        cb->addItem(tr("Toggle Separate Eraser"),   QStringLiteral("eraser"));
        cb->addItem(tr("Undo"),                     QStringLiteral("undo"));
        cb->addItem(tr("Redo"),                     QStringLiteral("redo"));
        cb->addItem(tr("Toggle Pure Canvas HUD"),   QStringLiteral("pure_canvas"));
    };
    m_stylusLowerCombo = new QComboBox(stylusCard);
    populateStylusCombo(m_stylusLowerCombo);
    const QString savedLower = grp.readEntry(QStringLiteral("StylusLowerAction"), QStringLiteral("default"));
    m_stylusLowerCombo->setCurrentIndex(qMax(0, m_stylusLowerCombo->findData(savedLower)));
    stylusForm->addRow(tr("Lower Barrel Button"), m_stylusLowerCombo);

    m_stylusUpperCombo = new QComboBox(stylusCard);
    populateStylusCombo(m_stylusUpperCombo);
    const QString savedUpper = grp.readEntry(QStringLiteral("StylusUpperAction"), QStringLiteral("default"));
    m_stylusUpperCombo->setCurrentIndex(qMax(0, m_stylusUpperCombo->findData(savedUpper)));
    stylusForm->addRow(tr("Upper Barrel Button"), m_stylusUpperCombo);
    stylusLay->addLayout(stylusForm);

    // Interactive Live Pressure Test Scratchpad widget
    class PressureScratchpad : public QWidget {
    public:
        explicit PressureScratchpad(QWidget *p) : QWidget(p) {
            setFixedHeight(110);
            setCursor(Qt::CrossCursor);
            setAttribute(Qt::WA_StaticContents, true);
        }
        void clearPad() {
            m_strokes.clear();
            m_lastPressure = 0.0;
            update();
        }
    protected:
        struct Seg { QPointF a, b; qreal w; };
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(QColor(255, 255, 255, 28), 1.0));
            p.setBrush(QColor("#111118"));
            p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 10, 10);
            if (m_strokes.isEmpty()) {
                p.setPen(QColor("#8E8E93"));
                p.drawText(rect(), Qt::AlignCenter, tr("Draw here with your stylus or mouse to test pressure response"));
            } else {
                const QColor accent = MCanvasTheme::loadConfig().accentColor;
                for (const Seg &s : m_strokes) {
                    p.setPen(QPen(accent.lighter(115), s.w, Qt::SolidLine, Qt::RoundCap));
                    p.drawLine(s.a, s.b);
                }
            }
            if (m_lastPressure > 0.0) {
                p.setPen(QColor("#D1D1D6"));
                p.drawText(rect().adjusted(10, 6, -10, -6), Qt::AlignRight | Qt::AlignTop,
                           QStringLiteral("Pressure: %1%").arg(qRound(m_lastPressure * 100.0)));
            }
        }
        void tabletEvent(QTabletEvent *e) override {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const QPointF pt = e->position();
#else
            const QPointF pt = e->posF();
#endif
            const qreal pr = qBound(0.05, qreal(e->pressure()), 1.0);
            if (e->type() == QEvent::TabletPress) {
                m_drawing = true;
                m_lastPt = pt;
                m_lastPressure = pr;
            } else if (e->type() == QEvent::TabletMove && m_drawing) {
                m_strokes.append({m_lastPt, pt, 1.5 + pr * 13.5});
                m_lastPt = pt;
                m_lastPressure = pr;
                update();
            } else if (e->type() == QEvent::TabletRelease) {
                m_drawing = false;
            }
            e->accept();
        }
        void mousePressEvent(QMouseEvent *e) override {
            if (e->button() == Qt::LeftButton) {
                m_drawing = true;
                m_lastPt = MCanvasCompat::eventLocalPos(e);
                m_lastPressure = 0.55;
            }
        }
        void mouseMoveEvent(QMouseEvent *e) override {
            if (m_drawing) {
                const QPointF pt = MCanvasCompat::eventLocalPos(e);
                m_strokes.append({m_lastPt, pt, 4.5});
                m_lastPt = pt;
                update();
            }
        }
        void mouseReleaseEvent(QMouseEvent *) override { m_drawing = false; }
    private:
        QList<Seg> m_strokes;
        QPointF m_lastPt;
        qreal m_lastPressure {0.0};
        bool m_drawing {false};
    };

    auto *padHdr = new QHBoxLayout();
    auto *padLbl = new QLabel(tr("Live Pressure Scratchpad"), stylusCard);
    padLbl->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 11px; font-weight: 600; background: transparent; border: none;"));
    auto *clearPadBtn = new QPushButton(tr("Clear Pad"), stylusCard);
    clearPadBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    padHdr->addWidget(padLbl);
    padHdr->addStretch(1);
    padHdr->addWidget(clearPadBtn);
    stylusLay->addLayout(padHdr);

    auto *pad = new PressureScratchpad(stylusCard);
    connect(clearPadBtn, &QPushButton::clicked, pad, [pad]() { pad->clearPad(); });
    stylusLay->addWidget(pad);

    root->addWidget(stylusCard);

    // ===== Section 4: Updates & In-App Notifications (All Platforms) =====
    root->addWidget(makePrefsSection(tr("Updates & Notifications"), content));

    auto *updCard = new QFrame(content);
    updCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *updLayout = new QVBoxLayout(updCard);
    updLayout->setContentsMargins(16, 14, 16, 14);
    updLayout->setSpacing(10);

    m_autoUpdateCheck = new QCheckBox(tr("Automatically check for new mCanvas releases on startup"), updCard);
    m_autoUpdateCheck->setChecked(grp.readEntry(QStringLiteral("AutoCheckUpdates"), true));
    updLayout->addWidget(m_autoUpdateCheck);

    m_remoteNotifCheck = new QCheckBox(tr("Receive in-app release announcements & notifications"), updCard);
    m_remoteNotifCheck->setChecked(grp.readEntry(QStringLiteral("RemoteNotificationsEnabled"), true));
    updLayout->addWidget(m_remoteNotifCheck);

    auto *verRow = new QHBoxLayout();
    auto *verLbl = new QLabel(
        tr("Installed: mCanvas v%1 (%2 • %3)")
            .arg(MCanvasUpdater::currentVersion(),
                 MCanvasNotificationManager::currentPlatformTag(),
                 MCanvasUpdater::currentAbiTag()),
        updCard);
    auto *checkNowBtn = new QPushButton(tr("Check for Updates"), updCard);
    checkNowBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(checkNowBtn, &QPushButton::clicked, this, []() {
        MCanvasUpdater::instance()->checkForUpdates(true);
    });
    verRow->addWidget(verLbl, 1);
    verRow->addWidget(checkNowBtn);
    updLayout->addLayout(verRow);

    root->addWidget(updCard);
    root->addStretch(1);

    scroll->setWidget(content);
    outer->addWidget(scroll);

    loadFromConfig(initialStyle, initialAutoSaveEnabled, initialAutoSaveInterval, initialThumbMode);
}

void MCanvasPreferencesTab::loadFromConfig(const MCanvasTheme::StyleConfig &style,
                                           bool autoSaveEnabled,
                                           int autoSaveIntervalSec,
                                           int timelineThumbMode)
{
    m_loading = true;
    if (QAbstractButton *b = m_themeGroup->button(qBound(0, style.themeMode, 2))) {
        b->setChecked(true);
    }
    m_accentColor = style.accentColor.isValid() ? style.accentColor : QColor(QStringLiteral("#3B82F6"));
    updateAccentVisuals();

    m_canvasBgColor = KisConfig(true).canvasBorderColor(false);
    m_canvasBgDirty = false;
    updateCanvasBgVisuals();

    m_radiusSlider->setValue(qBound(0, style.boxRadius, 28));
    m_radiusValueLabel->setText(QStringLiteral("%1 px").arg(m_radiusSlider->value()));

    m_opacitySlider->setValue(qBound(55, style.hudOpacityPercent, 100));
    m_opacityValueLabel->setText(QStringLiteral("%1%").arg(m_opacitySlider->value()));

    int szIdx = m_btnSizeCombo->findData(style.hudButtonSize);
    m_btnSizeCombo->setCurrentIndex(szIdx >= 0 ? szIdx : 1);

    m_snapGuidesCheck->setChecked(style.showSnapGuides);
    if (m_separateEraserCheck) {
        m_separateEraserCheck->setChecked(style.separateEraserMode);
    }
    if (m_quickShapeCheck) {
        m_quickShapeCheck->setChecked(style.quickShapeEnabled);
    }
    if (m_touchGesturesCheck) {
        m_touchGesturesCheck->setChecked(style.touchGesturesEnabled);
    }
    m_customSyncFolder = style.customSyncFolder;
    if (m_syncFolderLabel) {
        m_syncFolderLabel->setText(m_customSyncFolder.isEmpty()
            ? tr("Default (Pictures/mCanvas/Sketchbooks)")
            : m_customSyncFolder);
    }

    m_thumbModeCombo->setCurrentIndex(qBound(0, timelineThumbMode, 3));
    m_autoSaveCheck->setChecked(autoSaveEnabled);
    int asIdx = m_autoSaveIntervalCombo->findData(autoSaveIntervalSec);
    m_autoSaveIntervalCombo->setCurrentIndex(asIdx >= 0 ? asIdx : 1);
    m_autoSaveIntervalCombo->setEnabled(autoSaveEnabled);
    m_loading = false;

    updateLivePreviewCard();
}

MCanvasTheme::StyleConfig MCanvasPreferencesTab::currentStyleConfig() const
{
    MCanvasTheme::StyleConfig cfg;
    cfg.themeMode = qMax(0, m_themeGroup->checkedId());
    cfg.accentColor = m_accentColor.isValid() ? m_accentColor : QColor(QStringLiteral("#3B82F6"));
    cfg.boxRadius = m_radiusSlider->value();
    cfg.hudOpacityPercent = m_opacitySlider->value();
    cfg.hudButtonSize = m_btnSizeCombo->currentData().toInt();
    cfg.showSnapGuides = m_snapGuidesCheck->isChecked();
    cfg.separateEraserMode = m_separateEraserCheck ? m_separateEraserCheck->isChecked() : true;
    cfg.quickShapeEnabled = m_quickShapeCheck ? m_quickShapeCheck->isChecked() : true;
    cfg.touchGesturesEnabled = m_touchGesturesCheck ? m_touchGesturesCheck->isChecked() : true;
    cfg.customSyncFolder = m_customSyncFolder;
    return cfg;
}

void MCanvasPreferencesTab::updateAccentVisuals()
{
    const QString activeHex = m_accentColor.name().toLower();
    for (QPushButton *sw : m_swatchButtons) {
        const QString hex = sw->property("swatchHex").toString().toLower();
        const bool selected = (hex == activeHex);
        sw->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: %1; border-radius: 14px; border: %2; min-width: 28px; min-height: 28px; padding: 0px; }")
            .arg(hex, selected ? QStringLiteral("3px solid #FFFFFF") : QStringLiteral("1px solid rgba(255,255,255,60)")));
    }
    if (m_accentHexLabel) {
        m_accentHexLabel->setText(m_accentColor.name().toUpper());
    }
}

void MCanvasPreferencesTab::updateCanvasBgVisuals()
{
    const QString activeHex = m_canvasBgColor.name().toLower();
    const QColor defaultGray = KisConfig(true).canvasBorderColor(true);
    for (QPushButton *sw : m_canvasBgSwatchButtons) {
        const QString hex = sw->property("swatchHex").toString().toLower();
        const bool selected = (hex == activeHex);
        sw->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: %1; border-radius: 14px; border: %2; min-width: 28px; min-height: 28px; padding: 0px; }")
            .arg(hex, selected ? QStringLiteral("3px solid #FFFFFF") : QStringLiteral("1px solid rgba(255,255,255,70)")));
    }
    if (m_canvasBgHexLabel) {
        m_canvasBgHexLabel->setText(m_canvasBgColor.name().toUpper());
    }
    if (m_resetCanvasBgBtn) {
        m_resetCanvasBgBtn->setEnabled(m_canvasBgColor != defaultGray);
    }
}

void MCanvasPreferencesTab::updateLivePreviewCard()
{
    if (m_loading || !m_previewCanvas || !m_previewPill) {
        return;
    }

    const MCanvasTheme::StyleConfig cfg = currentStyleConfig();
    const QColor accent = cfg.accentColor;
    const QString accentHex = accent.name();
    const QString accentRgb = QStringLiteral("%1, %2, %3").arg(accent.red()).arg(accent.green()).arg(accent.blue());
    const int boxR = cfg.boxRadius;
    const int cardR = qBound(0, qRound(boxR * 0.72), 20);
    const int btnSz = qBound(30, cfg.hudButtonSize, 44);
    const int pillR = qMin(boxR, (btnSz + 6) / 2);
    const int btnR = qMin(btnSz / 2, qBound(0, qRound(boxR * 0.85), btnSz / 2));
    const int alpha = qBound(140, qRound(cfg.hudOpacityPercent * 255.0 / 100.0), 255);

    const bool isLight = (cfg.themeMode == MCanvasTheme::StudioLight);
    const bool isOled = (cfg.themeMode == MCanvasTheme::OledBlack);

    const QString canvasBg = m_canvasBgColor.isValid()
                                 ? m_canvasBgColor.name()
                                 : (isLight ? QStringLiteral("#E5E7EB") : (isOled ? QStringLiteral("#000000") : QStringLiteral("#111116")));
    const QString pillBg = isLight
                               ? QStringLiteral("rgba(255, 255, 255, %1)").arg(alpha)
                               : (isOled ? QStringLiteral("rgba(10, 10, 14, %1)").arg(alpha)
                                         : QStringLiteral("rgba(22, 22, 28, %1)").arg(alpha));
    const QString pillBorder = isLight ? QStringLiteral("rgba(0, 0, 0, 28)") : QStringLiteral("rgba(255, 255, 255, 30)");
    const QString idleFg = isLight ? QStringLiteral("#2C2C2E") : QStringLiteral("#E5E5EA");
    const QString idleBg = isLight ? QStringLiteral("rgba(0, 0, 0, 10)") : QStringLiteral("rgba(255, 255, 255, 10)");

    m_previewCanvas->setStyleSheet(QStringLiteral(
        "QFrame { background-color: %1; border: 1px solid %2; border-radius: %3px; }")
        .arg(canvasBg, pillBorder).arg(cardR));

    m_previewPill->setStyleSheet(QStringLiteral(
        "QFrame { background-color: %1; border: 1px solid %2; border-radius: %3px; }")
        .arg(pillBg, pillBorder).arg(pillR));

    if (m_previewActiveBtn) {
        m_previewActiveBtn->setFixedSize(btnSz, btnSz);
        m_previewActiveBtn->setStyleSheet(QStringLiteral(
            "background-color: %1; color: #FFFFFF; border: none; border-radius: %2px; font-size: 15px; font-weight: 700;")
            .arg(accentHex).arg(btnR));
    }

    for (QLabel *lbl : m_previewIdleBtns) {
        lbl->setFixedSize(btnSz, btnSz);
        lbl->setStyleSheet(QStringLiteral(
            "background-color: %1; color: %2; border: none; border-radius: %3px; font-size: 14px;")
            .arg(idleBg, idleFg).arg(btnR));
    }

    if (m_previewBadge) {
        m_previewBadge->setStyleSheet(QStringLiteral(
            "background-color: rgba(%1, 40); color: %2; border: 1px solid rgba(%1, 100); "
            "border-radius: %3px; padding: 5px 10px; font-size: 11px; font-weight: 600;")
            .arg(accentRgb, isLight ? accent.darker(125).name() : accent.lighter(135).name()).arg(qMin(14, cardR)));
    }
}

void MCanvasPreferencesTab::save()
{
    const MCanvasTheme::StyleConfig cfg = currentStyleConfig();
    MCanvasTheme::saveConfig(cfg);

    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    grp.writeEntry(QStringLiteral("AutoSaveEnabled"), m_autoSaveCheck->isChecked());
    grp.writeEntry(QStringLiteral("AutoSaveIntervalSec"), m_autoSaveIntervalCombo->currentData().toInt());
    grp.writeEntry(QStringLiteral("TimelineThumbMode"), m_thumbModeCombo->currentData().toInt());
    if (m_autoUpdateCheck) {
        grp.writeEntry(QStringLiteral("AutoCheckUpdates"), m_autoUpdateCheck->isChecked());
    }
    if (m_remoteNotifCheck) {
        grp.writeEntry(QStringLiteral("RemoteNotificationsEnabled"), m_remoteNotifCheck->isChecked());
    }
    if (m_stylusLowerCombo) {
        grp.writeEntry(QStringLiteral("StylusLowerAction"), m_stylusLowerCombo->currentData().toString());
    }
    if (m_stylusUpperCombo) {
        grp.writeEntry(QStringLiteral("StylusUpperAction"), m_stylusUpperCombo->currentData().toString());
    }
    grp.sync();

    if (m_canvasBgDirty && m_canvasBgColor.isValid()) {
        KisConfig(false).setCanvasBorderColor(m_canvasBgColor);
        KisConfigNotifier::instance()->notifyConfigChanged();
        m_canvasBgDirty = false;
    }

    // Defer the single global stylesheet update until AFTER KisDlgPreferences closes
    // so Qt does not re-polish ~1,500 hidden preference-dialog widgets!
    QTimer::singleShot(0, qApp, [cfg]() {
        MCanvasTheme::applyToWindow(nullptr, cfg);
        MCanvasTheme::Notifier::instance()->notifyChanged();
    });
}

void MCanvasPreferencesTab::revert()
{
    // Nothing to revert because global state is untouched until OK is clicked!
}

void MCanvasPreferencesTab::setDefault()
{
    loadFromConfig(MCanvasTheme::defaultConfig(), true, 60, 1);
    m_canvasBgColor = KisConfig(true).canvasBorderColor(true);
    m_canvasBgDirty = true;
    updateCanvasBgVisuals();
    updateLivePreviewCard();
    if (m_autoUpdateCheck) m_autoUpdateCheck->setChecked(true);
    if (m_remoteNotifCheck) m_remoteNotifCheck->setChecked(true);
}

#include "moc_MCanvasPreferencesTab.cpp"
