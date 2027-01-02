/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_OVERLAY_H
#define MCANVAS_OVERLAY_H

#include "kis_types.h"

#include <QColor>
#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QPointer>
#include <QRect>
#include <QStringList>
#include <QVector>

class KisMainWindow;
class MCanvasGalleryWidget;
class MCanvasNavigatorWidget;
class MCanvasPopover;
class MCanvasRadialMenu;
class MCanvasReferenceWidget;
struct MCanvasSketchbookDoc;
class MCanvasSketchbookWidget;
class MCanvasToastHost;
class MCanvasTouchSlider;
class KoColor;
class QAction;
class QBoxLayout;
class QComboBox;
class QDialog;
class QDockWidget;
class QFrame;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QTimer;
class QToolButton;
class QWidget;

/**
 * Coordinates the icon-only minimal & mobile-friendly mCanvas studio HUD:
 *  - Unified Menu & Document HUD (Gallery, Studio Menu, Tools, Filters, Search,
 *    Document & Auto-Save status, drag handle at end)
 *  - Brush / Eraser / Dockers / Color HUD (drag handle at end)
 *  - Brush Size / Eyedropper / Opacity / Undo-Redo HUD (drag handle at end)
 *  - Continuous anywhere-along-border docking on Top, Bottom, Left, and Right edges
 *    with automatic Horizontal (Top/Bottom) <-> Vertical (Left/Right) orientation
 *  - Automatic Animation Timeline avoidance (bottom-docked HUDs lift above timeline)
 *  - Live Custom Theme sync (Accent Color, Box Curve Radius, Opacity, Button Size)
 */
class MCanvasOverlay : public QObject
{
    Q_OBJECT

public:
    enum class HudDockEdge {
        Top = 0,
        Bottom = 1,
        Left = 2,
        Right = 3
    };

    struct HudDockState {
        HudDockEdge edge {HudDockEdge::Top};
        double ratio {0.0}; // 0.0..1.0 continuous position anywhere along that border
    };

    enum class HudBoxId {
        None = -1,
        MenuBox = 0,
        ToolsBox = 1,
        SlidersBox = 2
    };

    explicit MCanvasOverlay(KisMainWindow *mainWindow);
    ~MCanvasOverlay() override;

    bool isMinimalMode() const { return m_minimalMode; }
    void setMinimalMode(bool enabled);

    bool isPureCanvasMode() const { return m_pureCanvasMode; }
    void setPureCanvasMode(bool enabled);

    MCanvasGalleryWidget *galleryWidget() const { return m_galleryWidget; }

    void syncChromeState();
    void updateGeometry();

Q_SIGNALS:
    void sigMinimalModeChanged(bool minimalEnabled);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private Q_SLOTS:
    void onActiveViewChanged();
    void onActiveToolChanged();
    void onForegroundColorChanged(const KoColor &color);
    void onBackgroundColorChanged(const KoColor &color);
    void onOpacityChanged(qreal opacity);
    void onPaintOpPresetChanged(const KisPaintOpPresetSP preset);
    void swapPrimarySecondaryColors();
    void toggleReferenceWindow();
    void toggleNavigatorWindow();
    void openSymmetryGuidesPopover();
    void openQuickAdjustmentsDialog();
    void toggleGrayscaleValueCheck();
    void openRadialMenuAtCursor();
    void executeRadialAction(const QString &actionId);
    void applyWorkspacePreset(const QString &presetId);
    void exportSocialTimelapse(const QString &preselectedDir = QString());
    void startStudioRecording(bool liveScreenMode);
    void togglePauseStudioRecording();
    void stopStudioRecording();
    void captureStudioRecordingFrame();
    void openQuickExportSheet();
    void openOnionSkinMenu();
    void openTimelineAudioMenu();
    void refreshTimelineAudioWaveform();
    void openDocumentPageProperties();
    void openSketchbookPageInStudio(const MCanvasSketchbookDoc &bookDoc,
                                    int pageIndex);
    void returnToSketchbookFromStudio();
    void syncBrushAndUndoState();
    void togglePopoverDocker(const QStringList &candidateDockerIds,
                             const QString &title,
                             QWidget *anchorWidget,
                             Qt::Alignment align,
                             const QSize &preferredSize);
    void openSpecificDocker(QDockWidget *dock);
    void togglePinDocker(const QString &dockerId);
    void setAutoSaveConfig(bool enabled, int intervalSec);
    void setThemeMode(int themeMode);
    void reloadCustomStyleSettings();
    void resetHudBoxPositions();
    void performAutoSave(bool forceNow = false, bool promptIfUnsaved = false);
    void closePopover();
    void closeTimelineDrawer();

private:
    void buildTopPills();
    void rebuildRightPillDockers();
    void buildEdgeRail();
    void buildBottomContextPill();
    void buildTimelineDrawer();
    void buildPureCanvasRestorePill();
    void buildRecorderHudPill();
    QString recordingsRootDir() const;

    // Continuous anywhere-along-border docking helpers
    static bool isHorizontalEdge(HudDockEdge edge);
    QFrame *boxWidget(HudBoxId id) const;
    HudDockState boxDockState(HudBoxId id) const;
    void setBoxDockState(HudBoxId id, const HudDockState &state, bool persist = true);
    void applyBoxOrientation(HudBoxId id, bool horizontal);
    HudDockState nearestBorderStateForPoint(const QPoint &pt, const QSize &boxSize) const;
    QRect rectForBorderState(const QSize &boxSize, const HudDockState &state) const;
    QRect previewRectForState(HudBoxId id, const HudDockState &state) const;
    Qt::Alignment popoverAlignForBox(HudBoxId id) const;
    int effectiveBottomEdgeY() const;

    void applyPerformanceDefaultsOnce();
    void performColorDropAt(const QPoint &globalPos);
    void applyFramelessWindow(bool frameless);
    void decorateDialog(QDialog *dlg);
    Qt::Edges resizeEdgesAt(const QPoint &localPos) const;
    Qt::Edges resizeEdgesForWidget(QWidget *w, const QPoint &localPos) const;
    void openTimelineInBottomDrawer(QDockWidget *timelineDock, bool curvesMode = false);
    void switchAnimationDrawerMode(bool curvesMode);
    void refreshAllButtonIcons();
    void updateTimelineActiveLayerLabel();
    void scheduleHideLegacyDesktopChrome();
    void hideLegacyDesktopChrome();
    void restoreClassicDesktopChrome();
    void updateColorSwatch();
    void updateTransparentSwatchIcon();
    void recordRecentColor(const QColor &color);
    QWidget *buildRecentColorsStrip();
    QWidget *buildBrushFavoritesStrip();
    void togglePinFavoriteBrush(const QString &presetName);
    void openColorsPopover();
    void removeValueCheckLayerIfPresent(bool rememberWasActive = false);
    void performQuickShapeSnap();
    void sampleCanvasColorAtGlobalPos(const QPoint &globalPos);
    void loadSeparateEraserMemory();
    void saveSeparateEraserMemory();
    KisPaintOpPresetSP resolvePresetByName(const QString &name, bool fallbackToEraser) const;
    void captureCurrentSlotState();
    void activatePaintBrushTool(bool transparentColor, bool openLibraryIfAlreadyActive);
    void activateSeparateEraserTool(bool openLibraryIfAlreadyActive);
    void toggleTransparentColorMode();
    void updateDocumentPill();
    void updateBottomContextPill();
    void updatePinnedScrollBounds(bool horizontal);
    QIcon iconForDocker(const QString &dockerId, const QString &title, QString *fallbackGlyph) const;
    QAction *findAction(const QString &name) const;
    QDockWidget *findDocker(const QStringList &candidateIds) const;
    bool isCanvasVisible() const;

    KisMainWindow *m_mainWindow {nullptr};
    MCanvasGalleryWidget *m_galleryWidget {nullptr};
    MCanvasSketchbookWidget *m_sketchbookWidget {nullptr};
    MCanvasPopover *m_popover {nullptr};
    MCanvasReferenceWidget *m_refWidget {nullptr};
    MCanvasNavigatorWidget *m_navWidget {nullptr};
    MCanvasRadialMenu *m_radialMenu {nullptr};
    QTimer *m_navRefreshTimer {nullptr};
    QStringList m_favoriteBrushNames;
    QList<QColor> m_refExtractedPalette;

    // Draggable / Snappable HUD Boxes (each with drag grip at the END!)
    QFrame *m_leftPill {nullptr};         // Unified Menu + Document/AutoSave HUD
    QBoxLayout *m_leftLayout {nullptr};
    QLabel *m_leftGrip {nullptr};
    QPushButton *m_returnToBookBtn {nullptr};
    QFrame *m_docDivider {nullptr};
    QWidget *m_docStatusWrap {nullptr};
    QBoxLayout *m_docStatusLayout {nullptr};
    QLabel *m_autoSaveDot {nullptr};
    QPushButton *m_docPillBtn {nullptr};

    QFrame *m_rightPill {nullptr};        // ToolsBox (Brush, Eraser, Dockers, Color)
    QBoxLayout *m_rightLayout {nullptr};
    QFrame *m_pinnedDivider {nullptr};
    QScrollArea *m_rightPinnedScroll {nullptr};
    QWidget *m_rightPinnedInner {nullptr};
    QBoxLayout *m_rightPinnedLayout {nullptr};
    QLabel *m_rightGrip {nullptr};

    QFrame *m_edgeRail {nullptr};         // SlidersBox (Size, Eyedropper, Opacity, Undo/Redo)
    QBoxLayout *m_railLayout {nullptr};
    QLabel *m_railGrip {nullptr};

    // Fixed window controls pill (with subtle window-move grip) & border dock preview
    QFrame *m_winControlsPill {nullptr};
    QLabel *m_winMoveGrip {nullptr};
    QFrame *m_snapPreview {nullptr};

    // Continuous border dock state per box
    HudDockState m_menuBoxState {HudDockEdge::Top, 0.0};
    HudDockState m_toolsBoxState {HudDockEdge::Top, 1.0};
    HudDockState m_slidersBoxState {HudDockEdge::Left, 0.5};

    // Active drag state for HUD boxes
    HudBoxId m_dragBoxId {HudBoxId::None};
    bool m_boxDragging {false};
    QPoint m_dragStartGlobalPos;
    QPoint m_dragBoxStartPos;
    HudDockState m_pendingDockState {HudDockEdge::Top, 0.0};
    bool m_showSnapGuides {true};

    // MenuBox icon buttons
    QToolButton *m_galleryBtn {nullptr};
    QToolButton *m_actionsBtn {nullptr};
    QToolButton *m_filtersBtn {nullptr};
    QToolButton *m_toolsBtn {nullptr};
    QToolButton *m_searchBtn {nullptr};
    QToolButton *m_notifBtn {nullptr};
    MCanvasToastHost *m_toastHost {nullptr};

    // ToolsBox icon buttons + dynamic user-pinned docker buttons
    QToolButton *m_brushBtn {nullptr};
    QToolButton *m_eraserBtn {nullptr};
    QToolButton *m_toolOptsBtn {nullptr};
    QToolButton *m_addDockerBtn {nullptr};
    QToolButton *m_colorBtn {nullptr};
    QToolButton *m_secondaryColorBtn {nullptr};
    QToolButton *m_transparentColorBtn {nullptr};
    QList<QColor> m_recentColors;
    QStringList m_pinnedDockerIds;
    QMap<QString, QToolButton *> m_pinnedDockerButtons;

    // Separate Eraser + Transparent Color state (Clip Studio mode; default ON)
    bool m_separateEraserEnabled {true};
    bool m_usingSeparateEraser {false};
    bool m_brushTransparentColor {false};
    bool m_switchingBrushEraser {false};
    QString m_savedBrushPresetName;
    qreal m_savedBrushSize {-1.0};
    qreal m_savedBrushOpacity {-1.0};
    QString m_savedEraserPresetName;
    qreal m_savedEraserSize {-1.0};
    qreal m_savedEraserOpacity {-1.0};

    // SlidersBox controls
    MCanvasTouchSlider *m_sizeSlider {nullptr};
    MCanvasTouchSlider *m_opacitySlider {nullptr};
    QToolButton *m_eyedropperBtn {nullptr};
    QToolButton *m_undoBtn {nullptr};
    QToolButton *m_redoBtn {nullptr};

    // Contextual bottom icon pill & pure-canvas restore pill
    QFrame *m_bottomPill {nullptr};
    QToolButton *m_restoreHudBtn {nullptr};

    // Unified mCanvas Studio Recorder (Canvas Timelapse & Live Screen Recording)
    QFrame *m_recPill {nullptr};
    QLabel *m_recDot {nullptr};
    QLabel *m_recStatusLbl {nullptr};
    QToolButton *m_recPauseBtn {nullptr};
    QToolButton *m_recStopBtn {nullptr};
    QTimer *m_recTimer {nullptr};
    QElapsedTimer m_recElapsed;
    qint64 m_recAccumulatedMs {0};
    bool m_recActive {false};
    bool m_recPaused {false};
    bool m_recLiveScreenMode {false};
    bool m_recPulseOn {true};
    bool m_recCaptureInFlight {false};
    int m_recFrameCount {0};
    int m_recTickCounter {0};
    qint64 m_recLastUndoCount {-1};
    QByteArray m_recLastFrameHash;
    QString m_recSessionDir;

    // Dedicated Bottom Animation Drawer (Timeline <-> Curves switch, vertically resizable, active layer only)
    QFrame *m_timelineDrawer {nullptr};
    QWidget *m_timelineResizeHandle {nullptr};
    QFrame *m_timelineResizePill {nullptr};
    QHBoxLayout *m_timelineHeaderLayout {nullptr};
    QHBoxLayout *m_timelineBodyLayout {nullptr};
    QToolButton *m_timelineModeBtn {nullptr};
    QToolButton *m_curvesModeBtn {nullptr};
    QToolButton *m_timelineCloseBtn {nullptr};
    QLabel *m_timelineLayerBadge {nullptr};
    QComboBox *m_timelineThumbCombo {nullptr};
    QToolButton *m_prevKeyframeBtn {nullptr};
    QToolButton *m_nextKeyframeBtn {nullptr};
    QToolButton *m_addBlankFrameBtn {nullptr};
    QToolButton *m_addDupFrameBtn {nullptr};
    QToolButton *m_addHoldFrameBtn {nullptr};
    QToolButton *m_pegbarFlipBtn {nullptr};
    QToolButton *m_audioTrackBtn {nullptr};
    QToolButton *m_onionSkinBtn {nullptr};
    QWidget *m_audioWaveStrip {nullptr};
    QVector<qreal> m_audioWavePeaks;
    QString m_audioWaveTrackName;
    bool m_pegbarDragging {false};
    int m_pegbarLastStepX {0};
    int m_timelineThumbMode {0}; // 0=No, 1=Small, 2=Medium, 3=Large
    int m_timelineDrawerHeight {220}; // Unified height preserved across Timeline <-> Curves
    bool m_timelineResizing {false};
    int m_timelineResizeStartY {0};
    int m_timelineResizeStartH {220};
    bool m_animationCurvesMode {false};
    QPointer<QDockWidget> m_hostedTimelineDock;
    QPointer<QWidget> m_hostedTimelineTitleBar;
    QPointer<QWidget> m_hostedTimelineView;
    QPointer<QWidget> m_hiddenCurvesTree;
    QPointer<QWidget> m_curvesSplitter;
    int m_savedCurvesSplitterHandleWidth {-1};
    bool m_hasSavedCurvesMargins {false};
    int m_savedCurvesMarginL {0};
    int m_savedCurvesMarginT {0};
    int m_savedCurvesMarginR {0};
    int m_savedCurvesMarginB {0};

    // ColorDrop drag-to-fill state
    QLabel *m_colorDropBubble {nullptr};
    bool m_colorPressActive {false};
    bool m_colorDragging {false};
    QPoint m_colorPressGlobalPos;

    // Multi-Touch Gestures & QuickShape state
    bool m_quickShapeEnabled {true};
    bool m_touchGesturesEnabled {true};
    bool m_qsTracking {false};
    bool m_qsSnapped {false};
    QVector<QPointF> m_qsPoints;
    QPointF m_qsLastAnchor;
    QPointer<QWidget> m_qsCanvasWidget;
    QTimer *m_quickShapeTimer {nullptr};

    int m_touchMaxFingers {0};
    bool m_touchMovedTooFar {false};
    QElapsedTimer m_touchTimer;
    QPointF m_touchFirstPos;
    QPoint m_touchFirstGlobalPos;
    QTimer *m_touchHoldEyedropTimer {nullptr};

    // Paint-Directly-on-Sketchbook-Page session state
    int m_paintingBookPageIndex {-1};
    QString m_paintingBookKraAbsPath;
    QString m_paintingBookKraRelPath;

    // Non-destructive Grayscale Value Check state
    bool m_valueCheckActive {false};

    // Auto-Save & Theme state
    QTimer *m_autoSaveTimer {nullptr};
    bool m_autoSaveEnabled {true};
    int m_autoSaveIntervalSec {60};
    int m_themeMode {0};
    QString m_lastAutoSaveText;

    bool m_minimalMode {true};
    bool m_pureCanvasMode {false};
    bool m_edgeRailOnRight {false};
    bool m_syncingSliders {false};
    bool m_hideChromeScheduled {false};
    bool m_destroying {false};
    QString m_lastToolBeforeEyedropper {QStringLiteral("KritaShape/KisToolBrush")};
};

#endif // MCANVAS_OVERLAY_H
