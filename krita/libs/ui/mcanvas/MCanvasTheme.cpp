/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasTheme.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QApplication>
#include <QColor>
#include <QPalette>

namespace MCanvasTheme {

namespace {
int s_lastThemeMode = -1;
QString s_lastAccentHex;
QString s_lastQss;
} // namespace

Notifier::Notifier(QObject *parent)
    : QObject(parent)
{
}

Notifier *Notifier::instance()
{
    static Notifier s_instance;
    return &s_instance;
}

void Notifier::notifyChanged()
{
    Q_EMIT styleChanged();
}

void Notifier::notifyResetHudLayout()
{
    Q_EMIT resetHudLayoutRequested();
}

StyleConfig defaultConfig()
{
    StyleConfig cfg;
    cfg.themeMode = ObsidianDark;
    cfg.accentColor = QColor(QStringLiteral("#3B82F6"));
    cfg.boxRadius = 20;
    cfg.hudOpacityPercent = 92;
#ifdef Q_OS_ANDROID
    cfg.hudButtonSize = 44;
#else
    cfg.hudButtonSize = 36;
#endif
    cfg.showSnapGuides = true;
    cfg.separateEraserMode = true;
    cfg.quickShapeEnabled = true;
    cfg.touchGesturesEnabled = true;
    cfg.customSyncFolder.clear();
    return cfg;
}

StyleConfig loadConfig()
{
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    StyleConfig cfg = defaultConfig();
    cfg.themeMode = qBound(0, grp.readEntry(QStringLiteral("ThemeMode"), cfg.themeMode), 2);
    const QColor savedAccent(grp.readEntry(QStringLiteral("AccentColor"), cfg.accentColor.name()));
    if (savedAccent.isValid()) {
        cfg.accentColor = savedAccent;
    }
    cfg.boxRadius = qBound(0, grp.readEntry(QStringLiteral("BoxCurveRadius"), cfg.boxRadius), 28);
    cfg.hudOpacityPercent = qBound(55, grp.readEntry(QStringLiteral("HudOpacityPercent"), cfg.hudOpacityPercent), 100);
    cfg.hudButtonSize = qBound(30, grp.readEntry(QStringLiteral("HudButtonSize"), cfg.hudButtonSize), 46);
    cfg.showSnapGuides = grp.readEntry(QStringLiteral("ShowSnapGuides"), cfg.showSnapGuides);
    cfg.separateEraserMode = grp.readEntry(QStringLiteral("SeparateEraserMode"), cfg.separateEraserMode);
    cfg.quickShapeEnabled = grp.readEntry(QStringLiteral("QuickShapeEnabled"), cfg.quickShapeEnabled);
    cfg.touchGesturesEnabled = grp.readEntry(QStringLiteral("TouchGesturesEnabled"), cfg.touchGesturesEnabled);
    cfg.customSyncFolder = grp.readEntry(QStringLiteral("CustomSyncFolder"), QString());
    return cfg;
}

void saveConfig(const StyleConfig &cfg)
{
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    grp.writeEntry(QStringLiteral("ThemeMode"), qBound(0, cfg.themeMode, 2));
    grp.writeEntry(QStringLiteral("AccentColor"), cfg.accentColor.isValid() ? cfg.accentColor.name() : QStringLiteral("#3B82F6"));
    grp.writeEntry(QStringLiteral("BoxCurveRadius"), qBound(0, cfg.boxRadius, 28));
    grp.writeEntry(QStringLiteral("HudOpacityPercent"), qBound(55, cfg.hudOpacityPercent, 100));
    grp.writeEntry(QStringLiteral("HudButtonSize"), qBound(30, cfg.hudButtonSize, 46));
    grp.writeEntry(QStringLiteral("ShowSnapGuides"), cfg.showSnapGuides);
    grp.writeEntry(QStringLiteral("SeparateEraserMode"), cfg.separateEraserMode);
    grp.writeEntry(QStringLiteral("QuickShapeEnabled"), cfg.quickShapeEnabled);
    grp.writeEntry(QStringLiteral("TouchGesturesEnabled"), cfg.touchGesturesEnabled);
    grp.writeEntry(QStringLiteral("CustomSyncFolder"), cfg.customSyncFolder);
    grp.sync();
}

QString globalStyleSheet(const StyleConfig &cfg)
{
    const int themeMode = qBound(0, cfg.themeMode, 2);
    const QColor accent = cfg.accentColor.isValid() ? cfg.accentColor : QColor(QStringLiteral("#3B82F6"));
    const QColor accentHover = accent.darker(115);
    const QColor accentLight = accent.lighter(128);
    const QString accentHex = accent.name();
    const QString accentHoverHex = accentHover.name();
    const QString accentLightHex = accentLight.name();
    const QString accentRgb = QStringLiteral("%1, %2, %3").arg(accent.red()).arg(accent.green()).arg(accent.blue());

    const int boxR = qBound(0, cfg.boxRadius, 28);
    const int cardR = qBound(0, qRound(boxR * 0.72), 20);
    const int ctrlR = qBound(0, qRound(boxR * 0.55), 14);
    const int btnSz = qBound(30, cfg.hudButtonSize, 46);
    const int btnR = qMin(btnSz / 2, qBound(0, qRound(boxR * 0.85), btnSz / 2));
    const int railBtnSz = qMax(28, btnSz - 2);
    const int railBtnR = qMin(railBtnSz / 2, btnR);
    // Qt QSS drops border-radius to 0px if radius > min(width, height) / 2!
    // Clamp each floating capsule's radius strictly below half its minimum dimension.
    const int pillR = qMin(boxR, (btnSz + 6) / 2);
    const int railR = qMin(boxR, 21);
    const int winPillR = qMin(boxR, 18);
    const int pillAlpha = qBound(140, qRound(cfg.hudOpacityPercent * 255.0 / 100.0), 255);
    const int drawerAlpha = qBound(160, qMin(255, pillAlpha + 10), 255);

    QString qss = QStringLiteral(R"QSS(
/* ===== mCanvas Minimal Studio Theme (Global for Every Window & Dialog) ===== */
QMainWindow, QDialog, QMessageBox, QFileDialog {
    background-color: #0E0E11;
    color: #F2F2F7;
}

QMdiArea {
    background-color: #0E0E11;
    border: none;
}

/* Global minimal controls for every Krita dialog & window */
QDialog QLabel, QMessageBox QLabel {
    color: #E5E5EA;
    background: transparent;
}

QGroupBox {
    background-color: #15151C;
    border: 1px solid rgba(255, 255, 255, 18);
    border-radius: __CARD_R__px;
    margin-top: 16px;
    padding: 8px 10px 8px 10px;
    font-weight: 600;
    color: #AEAEB2;
}
QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    left: 10px;
    padding: 0 6px;
    color: #AEAEB2;
    font-size: 11px;
}

QTabWidget::pane {
    background-color: #14141A;
    border: 1px solid rgba(255, 255, 255, 18);
    border-radius: __CARD_R__px;
    padding: 6px;
}
QTabBar::tab {
    background-color: transparent;
    color: #8E8E93;
    border: none;
    border-radius: __CTRL_R__px;
    padding: 8px 14px;
    margin: 2px 3px;
    font-size: 12px;
    font-weight: 600;
}
QTabBar::tab:hover {
    background-color: rgba(255, 255, 255, 14);
    color: #F2F2F7;
}
QTabBar::tab:selected {
    background-color: __ACCENT__;
    color: #FFFFFF;
}

QLineEdit, QTextEdit, QPlainTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {
    background-color: #13131A;
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 24);
    border-radius: __CTRL_R__px;
    padding: 4px 8px;
    min-height: 20px;
    selection-background-color: __ACCENT__;
    selection-color: #FFFFFF;
}
QLineEdit:focus, QTextEdit:focus, QPlainTextEdit:focus,
QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
    border-color: __ACCENT__;
}
QComboBox::drop-down {
    border: none;
    width: 24px;
}
QComboBox QAbstractItemView {
    background-color: #1A1A22;
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 28);
    border-radius: __CTRL_R__px;
    selection-background-color: __ACCENT__;
    padding: 4px;
}

QDialog QPushButton, QMessageBox QPushButton {
    background-color: rgba(255, 255, 255, 14);
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 20);
    border-radius: __CTRL_R__px;
    padding: 7px 16px;
    font-size: 13px;
    font-weight: 500;
    min-height: 20px;
}
QDialog QPushButton:hover, QMessageBox QPushButton:hover {
    background-color: rgba(255, 255, 255, 26);
    border-color: rgba(255, 255, 255, 36);
}
QDialog QPushButton:default, QMessageBox QPushButton:default {
    background-color: __ACCENT__;
    border: none;
    color: #FFFFFF;
    font-weight: 600;
}
QDialog QPushButton:default:hover, QMessageBox QPushButton:default:hover {
    background-color: __ACCENT_HOVER__;
}
QDialog QPushButton:disabled {
    color: #636366;
    background-color: rgba(255, 255, 255, 6);
}

/* Frameless custom dialog shell & inner cards */
QDialog[mcanvasFrameless="true"] {
    background-color: #121218;
    border: 1px solid rgba(255, 255, 255, 34);
}
QWidget#mcanvasDialogTitleBar {
    background-color: #181822;
    border-bottom: 1px solid rgba(255, 255, 255, 20);
}
QFrame#mcanvasDialogFrame {
    background-color: #14141B;
    border: 1px solid rgba(255, 255, 255, 34);
    border-radius: __BOX_R__px;
}
QFrame#mcanvasCard {
    background-color: #1A1A23;
    border: 1px solid rgba(255, 255, 255, 18);
    border-radius: __CARD_R__px;
}
QFrame#mcanvasCard QLabel {
    border: none;
    background: transparent;
    color: #AEAEB2;
    font-size: 12px;
    font-weight: 500;
}

/* Custom frameless window controls (Min / Max / Close) */
QToolButton#mcanvasWinBtn, QToolButton#mcanvasWinCloseBtn {
    background-color: transparent;
    color: #AEAEB2;
    border: none;
    border-radius: __BTN_R__px;
    min-width: 30px;
    min-height: 30px;
    max-width: 30px;
    max-height: 30px;
    font-size: 13px;
    font-weight: 600;
}
QToolButton#mcanvasWinBtn:hover {
    background-color: rgba(255, 255, 255, 22);
    color: #FFFFFF;
}
QToolButton#mcanvasWinCloseBtn:hover {
    background-color: #EF4444;
    color: #FFFFFF;
}

QCheckBox, QRadioButton {
    color: #E5E5EA;
    spacing: 8px;
}
QCheckBox::indicator, QRadioButton::indicator {
    width: 18px;
    height: 18px;
    border: 1px solid rgba(255, 255, 255, 48);
    background-color: #13131A;
}
QCheckBox::indicator {
    border-radius: 5px;
}
QRadioButton::indicator {
    border-radius: 9px;
}
QCheckBox::indicator:checked, QRadioButton::indicator:checked {
    background-color: __ACCENT__;
    border-color: __ACCENT__;
}

QSlider::groove:horizontal {
    height: 5px;
    background: rgba(255, 255, 255, 26);
    border-radius: 2px;
}
QSlider::sub-page:horizontal {
    background: __ACCENT__;
    border-radius: 2px;
}
QSlider::handle:horizontal {
    width: 16px;
    height: 16px;
    margin: -6px 0;
    border-radius: 8px;
    background: #FFFFFF;
}

QMenu {
    background-color: #181820;
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 30);
    border-radius: __CARD_R__px;
    padding: 6px;
}
QMenu::item {
    padding: 8px 18px;
    border-radius: __CTRL_R__px;
    font-size: 13px;
}
QMenu::item:selected {
    background-color: __ACCENT__;
    color: #FFFFFF;
}
QMenu::separator {
    height: 1px;
    background: rgba(255, 255, 255, 18);
    margin: 5px 8px;
}

QToolTip {
    background-color: #1E1E28;
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 34);
    border-radius: __CTRL_R__px;
    padding: 5px 9px;
    font-size: 12px;
}

QTreeView, QListView, QTableView {
    background-color: #131319;
    alternate-background-color: #17171F;
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 16);
    border-radius: __CTRL_R__px;
    selection-background-color: rgba(__ACCENT_RGB__, 165);
    selection-color: #FFFFFF;
    outline: none;
}
QHeaderView::section {
    background-color: #181820;
    color: #AEAEB2;
    border: none;
    border-bottom: 1px solid rgba(255, 255, 255, 18);
    padding: 6px 8px;
    font-size: 12px;
    font-weight: 600;
}

QProgressBar {
    background-color: #1A1A22;
    border: none;
    border-radius: 5px;
    height: 8px;
    text-align: center;
    color: transparent;
}
QProgressBar::chunk {
    background-color: __ACCENT__;
    border-radius: 5px;
}

QSplitter::handle {
    background-color: rgba(255, 255, 255, 14);
}

/* ===== Floating mCanvas HUD Capsules ===== */
QFrame#mcanvasPill {
    background-color: rgba(22, 22, 28, __PILL_ALPHA__);
    border: 1px solid rgba(255, 255, 255, 26);
    border-radius: __PILL_R__px;
}

QFrame#mcanvasWinPill {
    background-color: rgba(22, 22, 28, __PILL_ALPHA__);
    border: 1px solid rgba(255, 255, 255, 26);
    border-radius: __WIN_PILL_R__px;
}

QFrame#mcanvasEdgeRail {
    background-color: rgba(22, 22, 28, __PILL_ALPHA__);
    border: 1px solid rgba(255, 255, 255, 26);
    border-radius: __RAIL_R__px;
}

QFrame#mcanvasBottomPill {
    background-color: rgba(22, 22, 28, __DRAWER_ALPHA__);
    border: 1px solid rgba(255, 255, 255, 28);
    border-radius: __PILL_R__px;
}

QFrame#mcanvasBottomDrawer {
    background-color: rgba(20, 20, 26, __DRAWER_ALPHA__);
    border: 1px solid rgba(255, 255, 255, 30);
    border-radius: __CARD_R__px;
}

QFrame#mcanvasSnapPreview {
    background-color: rgba(__ACCENT_RGB__, 48);
    border: 2px dashed __ACCENT__;
    border-radius: __PILL_R__px;
}

/* Icon-only capsule buttons (configurable touch targets) */
QToolButton#mcanvasIconBtn {
    background-color: transparent;
    color: #E5E5EA;
    border: none;
    border-radius: __BTN_R__px;
    min-width: __BTN_SZ__px;
    min-height: __BTN_SZ__px;
    max-width: __BTN_SZ__px;
    max-height: __BTN_SZ__px;
    font-size: 16px;
    padding: 0px;
}
QToolButton#mcanvasIconBtn:hover {
    background-color: rgba(255, 255, 255, 22);
    color: #FFFFFF;
}
QToolButton#mcanvasIconBtn:pressed {
    background-color: rgba(__ACCENT_RGB__, 85);
}
QToolButton#mcanvasIconBtn:checked {
    background-color: __ACCENT__;
    color: #FFFFFF;
}
QToolButton#mcanvasIconBtn:disabled {
    color: rgba(255, 255, 255, 55);
}

QToolButton#mcanvasNavBtn, QPushButton#mcanvasNavBtn {
    background-color: transparent;
    color: #E5E5EA;
    border: none;
    border-radius: __CARD_R__px;
    padding: 5px 10px;
    font-size: 12px;
    font-weight: 500;
    min-height: 28px;
}
QToolButton#mcanvasNavBtn:hover, QPushButton#mcanvasNavBtn:hover {
    background-color: rgba(255, 255, 255, 22);
    color: #FFFFFF;
}
QToolButton#mcanvasNavBtn:checked, QPushButton#mcanvasNavBtn:checked {
    background-color: __ACCENT__;
    color: #FFFFFF;
}

QToolButton#mcanvasRailBtn {
    background-color: transparent;
    color: #E5E5EA;
    border: none;
    border-radius: __RAIL_BTN_R__px;
    font-size: 16px;
    font-weight: 600;
    min-width: __RAIL_BTN_SZ__px;
    min-height: __RAIL_BTN_SZ__px;
    max-width: __RAIL_BTN_SZ__px;
    max-height: __RAIL_BTN_SZ__px;
}
QToolButton#mcanvasRailBtn:hover {
    background-color: rgba(255, 255, 255, 24);
    color: #FFFFFF;
}
QToolButton#mcanvasRailBtn:checked {
    background-color: __ACCENT__;
    color: #FFFFFF;
}
QToolButton#mcanvasRailBtn:disabled {
    color: rgba(255, 255, 255, 50);
}

/* Floating Popover Sheet */
QFrame#mcanvasPopover {
    background-color: #181820;
    border: 1px solid rgba(255, 255, 255, 32);
    border-radius: __CARD_R__px;
}
QWidget#mcanvasPopoverHeader {
    background-color: #1E1E27;
    border-top-left-radius: __CARD_R__px;
    border-top-right-radius: __CARD_R__px;
    border-bottom: 1px solid rgba(255, 255, 255, 18);
}
QLabel#mcanvasPopoverTitle {
    color: #F2F2F7;
    font-size: 14px;
    font-weight: 600;
    background: transparent;
}
QToolButton#mcanvasPopoverHeaderBtn {
    background-color: transparent;
    color: #AEAEB2;
    border: none;
    border-radius: __CTRL_R__px;
    min-width: 28px;
    min-height: 28px;
    font-size: 13px;
}
QToolButton#mcanvasPopoverHeaderBtn:hover {
    background-color: rgba(255, 255, 255, 20);
    color: #FFFFFF;
}
QToolButton#mcanvasPopoverHeaderBtn:checked {
    background-color: rgba(__ACCENT_RGB__, 55);
    color: __ACCENT_LIGHT__;
}

/* Sheet controls */
QPushButton#mcanvasSegBtn, QDialog QPushButton#mcanvasSegBtn {
    background-color: transparent;
    color: #AEAEB2;
    border: none;
    border-radius: __CTRL_R__px;
    padding: 7px 10px;
    font-size: 12px;
    font-weight: 600;
}
QPushButton#mcanvasSegBtn:hover, QDialog QPushButton#mcanvasSegBtn:hover {
    color: #FFFFFF;
    background-color: rgba(255, 255, 255, 14);
}
QPushButton#mcanvasSegBtn:checked, QDialog QPushButton#mcanvasSegBtn:checked {
    background-color: __ACCENT__;
    color: #FFFFFF;
}

QToolButton#mcanvasQuickTile {
    background-color: rgba(255, 255, 255, 9);
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 14);
    border-radius: __CTRL_R__px;
    padding: 6px 4px;
    font-size: 11px;
    font-weight: 500;
}
QToolButton#mcanvasQuickTile:hover {
    background-color: rgba(__ACCENT_RGB__, 48);
    border-color: __ACCENT__;
    color: #FFFFFF;
}

QPushButton#mcanvasRowBtn {
    background-color: rgba(255, 255, 255, 8);
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 10);
    border-radius: __CTRL_R__px;
    padding: 9px 12px;
    text-align: left;
    font-size: 13px;
    min-height: 22px;
}
QPushButton#mcanvasRowBtn:hover {
    background-color: rgba(255, 255, 255, 20);
    border-color: rgba(255, 255, 255, 28);
}
QPushButton#mcanvasRowBtn:pressed {
    background-color: rgba(__ACCENT_RGB__, 65);
}
QPushButton#mcanvasRowBtn:disabled {
    color: #636366;
    background-color: rgba(255, 255, 255, 4);
}

QToolButton#mcanvasPinDockerBtn {
    background-color: rgba(255, 255, 255, 10);
    color: #AEAEB2;
    border: 1px solid rgba(255, 255, 255, 16);
    border-radius: __CTRL_R__px;
    min-width: 34px;
    min-height: 34px;
    font-size: 14px;
    font-weight: 700;
}
QToolButton#mcanvasPinDockerBtn:hover {
    background-color: rgba(255, 255, 255, 24);
    color: #FFFFFF;
}
QToolButton#mcanvasPinDockerBtn:checked {
    background-color: __ACCENT__;
    border-color: __ACCENT__;
    color: #FFFFFF;
}

QPushButton#mcanvasPrimaryBtn, QDialog QPushButton#mcanvasPrimaryBtn {
    background-color: __ACCENT__;
    color: #FFFFFF;
    border: none;
    border-radius: __CARD_R__px;
    padding: 9px 18px;
    font-size: 13px;
    font-weight: 600;
    min-height: 20px;
}
QPushButton#mcanvasPrimaryBtn:hover, QDialog QPushButton#mcanvasPrimaryBtn:hover {
    background-color: __ACCENT_HOVER__;
}

QPushButton#mcanvasSecondaryBtn, QDialog QPushButton#mcanvasSecondaryBtn {
    background-color: rgba(255, 255, 255, 16);
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 22);
    border-radius: __CARD_R__px;
    padding: 9px 16px;
    font-size: 13px;
    font-weight: 500;
    min-height: 20px;
}
QPushButton#mcanvasSecondaryBtn:hover, QDialog QPushButton#mcanvasSecondaryBtn:hover {
    background-color: rgba(255, 255, 255, 28);
}

QPushButton#mcanvasChipBtn, QDialog QPushButton#mcanvasChipBtn {
    background-color: #1C1C24;
    color: #E5E5EA;
    border: 1px solid rgba(255, 255, 255, 20);
    border-radius: __CTRL_R__px;
    padding: 8px 12px;
    font-size: 12px;
    font-weight: 500;
}
QPushButton#mcanvasChipBtn:hover, QDialog QPushButton#mcanvasChipBtn:hover {
    background-color: #272733;
    border-color: __ACCENT__;
    color: #FFFFFF;
}

QPushButton#mcanvasTemplateChipBtn, QDialog QPushButton#mcanvasTemplateChipBtn {
    background-color: rgba(__ACCENT_RGB__, 26);
    color: #F2F2F7;
    border: 1px solid rgba(__ACCENT_RGB__, 95);
    border-radius: __CTRL_R__px;
    padding: 8px 12px;
    font-size: 12px;
    font-weight: 600;
}
QPushButton#mcanvasTemplateChipBtn:hover, QDialog QPushButton#mcanvasTemplateChipBtn:hover {
    background-color: rgba(__ACCENT_RGB__, 60);
    border-color: __ACCENT__;
    color: #FFFFFF;
}

QLineEdit#mcanvasSearch {
    background-color: #111116;
    color: #F2F2F7;
    border: 1px solid rgba(255, 255, 255, 24);
    border-radius: __CTRL_R__px;
    padding: 8px 12px;
    font-size: 13px;
    selection-background-color: __ACCENT__;
}
QLineEdit#mcanvasSearch:focus {
    border-color: __ACCENT__;
}

/* Gallery screen */
QWidget#mcanvasGallery {
    background-color: #0E0E11;
    color: #F2F2F7;
}
QListView#mcanvasGalleryGrid {
    background-color: transparent;
    border: none;
    outline: none;
}

/* Clean modern thin scrollbars */
QScrollBar:vertical {
    background: transparent;
    width: 8px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: rgba(255, 255, 255, 45);
    min-height: 28px;
    border-radius: 4px;
}
QScrollBar::handle:vertical:hover {
    background: rgba(255, 255, 255, 85);
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}

QScrollBar:horizontal {
    background: transparent;
    height: 8px;
    margin: 2px;
}
QScrollBar::handle:horizontal {
    background: rgba(255, 255, 255, 45);
    min-width: 28px;
    border-radius: 4px;
}
QScrollBar::handle:horizontal:hover {
    background: rgba(255, 255, 255, 85);
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0px;
}
)QSS");

    qss.replace(QStringLiteral("__ACCENT_HOVER__"), accentHoverHex);
    qss.replace(QStringLiteral("__ACCENT_LIGHT__"), accentLightHex);
    qss.replace(QStringLiteral("__ACCENT_RGB__"), accentRgb);
    qss.replace(QStringLiteral("__ACCENT__"), accentHex);
    qss.replace(QStringLiteral("__BOX_R__"), QString::number(boxR));
    qss.replace(QStringLiteral("__PILL_R__"), QString::number(pillR));
    qss.replace(QStringLiteral("__RAIL_R__"), QString::number(railR));
    qss.replace(QStringLiteral("__WIN_PILL_R__"), QString::number(winPillR));
    qss.replace(QStringLiteral("__CARD_R__"), QString::number(cardR));
    qss.replace(QStringLiteral("__CTRL_R__"), QString::number(ctrlR));
    qss.replace(QStringLiteral("__BTN_SZ__"), QString::number(btnSz));
    qss.replace(QStringLiteral("__BTN_R__"), QString::number(btnR));
    qss.replace(QStringLiteral("__RAIL_BTN_SZ__"), QString::number(railBtnSz));
    qss.replace(QStringLiteral("__RAIL_BTN_R__"), QString::number(railBtnR));
    qss.replace(QStringLiteral("__PILL_ALPHA__"), QString::number(pillAlpha));
    qss.replace(QStringLiteral("__DRAWER_ALPHA__"), QString::number(drawerAlpha));

    if (themeMode == OledBlack) {
        qss.replace(QStringLiteral("#0E0E11"), QStringLiteral("#000000"));
        qss.replace(QStringLiteral("#121218"), QStringLiteral("#000000"));
        qss.replace(QStringLiteral("#131319"), QStringLiteral("#070709"));
        qss.replace(QStringLiteral("#13131A"), QStringLiteral("#070709"));
        qss.replace(QStringLiteral("#14141A"), QStringLiteral("#08080A"));
        qss.replace(QStringLiteral("#14141B"), QStringLiteral("#08080A"));
        qss.replace(QStringLiteral("#15151C"), QStringLiteral("#0A0A0D"));
        qss.replace(QStringLiteral("#181820"), QStringLiteral("#0C0C10"));
        qss.replace(QStringLiteral("rgba(22, 22, 28, "), QStringLiteral("rgba(10, 10, 14, "));
        qss.replace(QStringLiteral("rgba(20, 20, 26, "), QStringLiteral("rgba(8, 8, 12, "));
    } else if (themeMode == StudioLight) {
        qss.replace(QStringLiteral("#0E0E11"), QStringLiteral("#F2F3F7"));
        qss.replace(QStringLiteral("#121218"), QStringLiteral("#FFFFFF"));
        qss.replace(QStringLiteral("#131319"), QStringLiteral("#FFFFFF"));
        qss.replace(QStringLiteral("#13131A"), QStringLiteral("#FFFFFF"));
        qss.replace(QStringLiteral("#14141A"), QStringLiteral("#F7F8FA"));
        qss.replace(QStringLiteral("#14141B"), QStringLiteral("#FFFFFF"));
        qss.replace(QStringLiteral("#15151C"), QStringLiteral("#F5F6FA"));
        qss.replace(QStringLiteral("#181820"), QStringLiteral("#FFFFFF"));
        qss.replace(QStringLiteral("#181822"), QStringLiteral("#F1F2F6"));
        qss.replace(QStringLiteral("#1E1E27"), QStringLiteral("#EEF0F5"));
        qss.replace(QStringLiteral("#1A1A22"), QStringLiteral("#F5F6FA"));
        qss.replace(QStringLiteral("#1A1A23"), QStringLiteral("#F5F6FA"));
        qss.replace(QStringLiteral("#1C1C24"), QStringLiteral("#EAECF2"));
        qss.replace(QStringLiteral("#F2F2F7"), QStringLiteral("#1C1C1E"));
        qss.replace(QStringLiteral("#E5E5EA"), QStringLiteral("#2C2C2E"));
        qss.replace(QStringLiteral("#AEAEB2"), QStringLiteral("#636366"));
        qss.replace(QStringLiteral("rgba(22, 22, 28, "), QStringLiteral("rgba(255, 255, 255, "));
        qss.replace(QStringLiteral("rgba(20, 20, 26, "), QStringLiteral("rgba(248, 249, 252, "));
        qss.replace(QStringLiteral("rgba(255, 255, 255, 26)"), QStringLiteral("rgba(0, 0, 0, 24)"));
        qss.replace(QStringLiteral("rgba(255, 255, 255, 28)"), QStringLiteral("rgba(0, 0, 0, 26)"));
        qss.replace(QStringLiteral("rgba(255, 255, 255, 30)"), QStringLiteral("rgba(0, 0, 0, 26)"));
        qss.replace(QStringLiteral("rgba(255, 255, 255, 34)"), QStringLiteral("rgba(0, 0, 0, 30)"));
        qss.replace(QStringLiteral("rgba(255, 255, 255, 24)"), QStringLiteral("rgba(0, 0, 0, 22)"));
        qss.replace(QStringLiteral("rgba(255, 255, 255, 18)"), QStringLiteral("rgba(0, 0, 0, 16)"));
    }

    return qss;
}

QString globalStyleSheet(int themeMode)
{
    StyleConfig cfg = loadConfig();
    cfg.themeMode = qBound(0, themeMode, 2);
    return globalStyleSheet(cfg);
}

QString commandBarStyleSheet()
{
    const StyleConfig cfg = loadConfig();
    const QString accentHex = cfg.accentColor.isValid() ? cfg.accentColor.name() : QStringLiteral("#3B82F6");
    const int cardR = qBound(0, qRound(cfg.boxRadius * 0.72), 20);
    const int ctrlR = qBound(0, qRound(cfg.boxRadius * 0.55), 14);
    QString qss = QStringLiteral(R"QSS(
QMenu {
    background-color: #181820;
    border: 1px solid rgba(255, 255, 255, 36);
    border-radius: __CARD_R__px;
    padding: 8px;
}
QLineEdit {
    background-color: #101015;
    color: #FFFFFF;
    border: 1px solid __ACCENT__;
    border-radius: __CTRL_R__px;
    padding: 8px 12px;
    font-size: 14px;
}
QTreeView {
    background-color: transparent;
    color: #F2F2F7;
    border: none;
    outline: none;
    font-size: 13px;
}
QTreeView::item {
    padding: 8px 10px;
    border-radius: __CTRL_R__px;
}
QTreeView::item:selected {
    background-color: __ACCENT__;
    color: #FFFFFF;
}
)QSS");
    qss.replace(QStringLiteral("__ACCENT__"), accentHex);
    qss.replace(QStringLiteral("__CARD_R__"), QString::number(cardR));
    qss.replace(QStringLiteral("__CTRL_R__"), QString::number(ctrlR));
    return qss;
}

void applyToWindow(QWidget *window, const StyleConfig &cfg)
{
    Q_UNUSED(window);

    const QColor accent = cfg.accentColor.isValid() ? cfg.accentColor : QColor(QStringLiteral("#3B82F6"));
    const QString accentHex = accent.name();

    // Only call qApp->setPalette when theme or accent actually changed (avoids Krita icon reload storms)
    if (s_lastThemeMode != cfg.themeMode || s_lastAccentHex != accentHex) {
        s_lastThemeMode = cfg.themeMode;
        s_lastAccentHex = accentHex;

        QPalette pal = qApp->palette();
        if (cfg.themeMode == StudioLight) {
            pal.setColor(QPalette::Window, QColor("#F2F3F7"));
            pal.setColor(QPalette::WindowText, QColor("#1C1C1E"));
            pal.setColor(QPalette::Base, QColor("#FFFFFF"));
            pal.setColor(QPalette::AlternateBase, QColor("#F5F6FA"));
            pal.setColor(QPalette::ToolTipBase, QColor("#FFFFFF"));
            pal.setColor(QPalette::ToolTipText, QColor("#1C1C1E"));
            pal.setColor(QPalette::Text, QColor("#1C1C1E"));
            pal.setColor(QPalette::Button, QColor("#EAECF2"));
            pal.setColor(QPalette::ButtonText, QColor("#1C1C1E"));
            pal.setColor(QPalette::BrightText, QColor("#000000"));
            pal.setColor(QPalette::Highlight, accent);
            pal.setColor(QPalette::HighlightedText, QColor("#FFFFFF"));
        } else {
            const QColor bg = (cfg.themeMode == OledBlack) ? QColor("#000000") : QColor("#0E0E11");
            const QColor base = (cfg.themeMode == OledBlack) ? QColor("#070709") : QColor("#131319");
            pal.setColor(QPalette::Window, bg);
            pal.setColor(QPalette::WindowText, QColor("#F2F2F7"));
            pal.setColor(QPalette::Base, base);
            pal.setColor(QPalette::AlternateBase, QColor("#1A1A22"));
            pal.setColor(QPalette::ToolTipBase, QColor("#1E1E28"));
            pal.setColor(QPalette::ToolTipText, QColor("#F2F2F7"));
            pal.setColor(QPalette::Text, QColor("#F2F2F7"));
            pal.setColor(QPalette::Button, QColor("#1E1E26"));
            pal.setColor(QPalette::ButtonText, QColor("#F2F2F7"));
            pal.setColor(QPalette::BrightText, QColor("#FFFFFF"));
            pal.setColor(QPalette::Highlight, accent);
            pal.setColor(QPalette::HighlightedText, QColor("#FFFFFF"));
        }
        qApp->setPalette(pal);
    }

    const QString qss = globalStyleSheet(cfg);
    if (qss != s_lastQss) {
        s_lastQss = qss;
        qApp->setStyleSheet(qss);
    }
}

void applyToWindow(QWidget *window, int themeMode)
{
    StyleConfig cfg = loadConfig();
    cfg.themeMode = qBound(0, themeMode, 2);
    applyToWindow(window, cfg);
}

void clearFromWindow(QWidget *window)
{
    Q_UNUSED(window);
    s_lastThemeMode = -1;
    s_lastAccentHex.clear();
    s_lastQss.clear();
    qApp->setStyleSheet(QString());
}

} // namespace MCanvasTheme
