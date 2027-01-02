/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasOverlay.h"

#include "MCanvasCompat.h"
#include "MCanvasGalleryWidget.h"
#include "MCanvasIcons.h"
#include "MCanvasNotifications.h"
#include "MCanvasPopover.h"
#include "MCanvasRadialMenu.h"
#include "MCanvasReferenceWidget.h"
#include "MCanvasSheets.h"
#include "MCanvasSketchbookDialogs.h"
#include "MCanvasSketchbookExport.h"
#include "MCanvasSketchbookModel.h"
#include "MCanvasSketchbookWidget.h"
#include "MCanvasTheme.h"
#include "MCanvasTouchSlider.h"
#include "MCanvasUpdater.h"

#include "KisDocument.h"
#include "KisGlobalResourcesInterface.h"
#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisResourceModel.h"
#include "KisResourceServerProvider.h"
#include "KisView.h"
#include "KisViewManager.h"
#include "utils/KisRecentFileIconCache.h"
#include "canvas/kis_canvas2.h"
#include "canvas/kis_coordinates_converter.h"
#include "filter/kis_filter.h"
#include "filter/kis_filter_configuration.h"
#include "filter/kis_filter_registry.h"
#include "kactioncollection.h"
#include "kis_adjustment_layer.h"
#include "kis_annotation.h"
#include "kis_canvas_resource_provider.h"
#include "kis_command_utils.h"
#include "kis_config.h"
#include "kis_fill_painter.h"
#include "kis_filter_strategy.h"
#include "kis_icon_utils.h"
#include "kis_image.h"
#include "kis_image_config.h"
#include "kis_node.h"
#include "kis_node_manager.h"
#include "kis_onion_skin_compositor.h"
#include "kis_paint_device.h"
#include "kis_paint_layer.h"
#include "kis_painter.h"
#include "kis_processing_applicator.h"
#include "kis_selection.h"
#include "kis_transaction.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <KoCanvasController.h>
#include <KoColor.h>
#include <KoColorModelStandardIds.h>
#include <KoColorSpaceRegistry.h>
#include <KoDialog.h>
#include <KoToolManager.h>
#include <brushengine/kis_paint_information.h>
#include <brushengine/kis_paintop_preset.h>

#include <QAbstractScrollArea>
#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QCryptographicHash>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QProcess>
#include <QSlider>
#include <QSpinBox>
#include <QTabBar>
#include <QTextEdit>
#include <QUrl>
#include <QWidgetAction>
#include <QtMath>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QRunnable>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QThreadPool>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabletEvent>
#include <QTime>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTouchEvent>
#include <QTreeView>
#include <QVBoxLayout>
#include <QWindow>

#ifdef HAVE_X11
#include <QGuiApplication>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#undef None
#undef Bool
#undef Status
#undef CursorShape
#undef KeyPress
#undef KeyRelease
#undef FocusIn
#undef FocusOut
#undef FontChange
#undef Expose
#undef Unsorted
#undef Success
#endif

namespace {

void applyX11WindowIdentity(QWidget *window)
{
#if defined(HAVE_X11) && QT_VERSION >= QT_VERSION_CHECK(6, 0, 0) && !defined(Q_OS_ANDROID)
    if (!window) {
        return;
    }
    auto *x11App = qApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11App || !x11App->display()) {
        return;
    }
    Display *dpy = x11App->display();
    Window win = static_cast<Window>(window->winId());
    if (!win) {
        return;
    }

    // Set WM_CLASS = ("mCanvas", "mCanvas") so KWin/Plasma never matches Krita
    XClassHint *hint = XAllocClassHint();
    if (hint) {
        char resName[] = "mCanvas";
        char resClass[] = "mCanvas";
        hint->res_name = resName;
        hint->res_class = resClass;
        XSetClassHint(dpy, win, hint);
        XFree(hint);
    }

    // Set _KDE_NET_WM_DESKTOP_FILE and _GTK_APPLICATION_ID to org.mcanvas.app
    const char *desktopId = "org.mcanvas.app";
    const Atom utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    const Atom kdeDesktopAtom = XInternAtom(dpy, "_KDE_NET_WM_DESKTOP_FILE", False);
    const Atom gtkAppIdAtom = XInternAtom(dpy, "_GTK_APPLICATION_ID", False);
    XChangeProperty(dpy, win, kdeDesktopAtom, utf8, 8, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(desktopId), int(strlen(desktopId)));
    XChangeProperty(dpy, win, gtkAppIdAtom, utf8, 8, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(desktopId), int(strlen(desktopId)));
    XFlush(dpy);
#else
    Q_UNUSED(window);
#endif
}

void addSoftShadow(QWidget *)
{
    // Intentionally no-op: avoids Qt Widgets software QGraphicsDropShadowEffect
    // offscreen pixmap blitting so floating capsules stay locked at 60–120 FPS.
}

QToolButton *makeIconBtn(const QString &kritaIconName,
                         const QString &fallbackGlyph,
                         const QString &tooltip,
                         QWidget *parent,
                         bool checkable = false)
{
    Q_UNUSED(fallbackGlyph);
    auto *btn = new QToolButton(parent);
    btn->setObjectName(QStringLiteral("mcanvasIconBtn"));
    btn->setToolTip(tooltip);
    btn->setCheckable(checkable);
    btn->setCursor(Qt::PointingHandCursor);

    const bool isLight = (MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight);
    const QString key = kritaIconName.isEmpty() ? QStringLiteral("panel") : kritaIconName;
    btn->setProperty("mcanvasIconKey", key);
    btn->setIcon(MCanvasIcons::icon(key, isLight, 20));
    btn->setIconSize(QSize(20, 20));
    btn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    return btn;
}

QString sanitizeFileName(QString name)
{
    name = name.trimmed();
    name.replace(QRegularExpression(QStringLiteral("[^a-zA-Z0-9_\\- ]")), QStringLiteral("_"));
    name.replace(QLatin1Char(' '), QLatin1Char('_'));
    if (name.isEmpty()) {
        name = QStringLiteral("mCanvas_Artwork");
    }
    return name.left(48);
}

} // namespace

MCanvasOverlay::MCanvasOverlay(KisMainWindow *mainWindow)
    : QObject(mainWindow)
    , m_mainWindow(mainWindow)
{
    KConfigGroup cfg = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    m_minimalMode = cfg.readEntry(QStringLiteral("MinimalMode"), true);
    m_edgeRailOnRight = cfg.readEntry(QStringLiteral("EdgeRailOnRight"), false);
    m_autoSaveEnabled = cfg.readEntry(QStringLiteral("AutoSaveEnabled"), true);
    m_autoSaveIntervalSec = qBound(15, cfg.readEntry(QStringLiteral("AutoSaveIntervalSec"), 60), 1800);
    m_themeMode = qBound(0, cfg.readEntry(QStringLiteral("ThemeMode"), 0), 2);
    m_timelineThumbMode = qBound(0, cfg.readEntry(QStringLiteral("TimelineThumbMode"), 1), 3);
    m_timelineDrawerHeight = qBound(128, cfg.readEntry(QStringLiteral("AnimationDrawerHeight"), 220), 900);
    m_showSnapGuides = cfg.readEntry(QStringLiteral("ShowSnapGuides"), true);
    m_menuBoxState.edge = static_cast<HudDockEdge>(qBound(0, cfg.readEntry(QStringLiteral("BoxEdge_Menu"), int(HudDockEdge::Top)), 3));
    m_menuBoxState.ratio = qBound(0.0, cfg.readEntry(QStringLiteral("BoxRatio_Menu"), 0.0), 1.0);
    m_toolsBoxState.edge = static_cast<HudDockEdge>(qBound(0, cfg.readEntry(QStringLiteral("BoxEdge_Tools"), int(HudDockEdge::Top)), 3));
    m_toolsBoxState.ratio = qBound(0.0, cfg.readEntry(QStringLiteral("BoxRatio_Tools"), 1.0), 1.0);
    m_slidersBoxState.edge = static_cast<HudDockEdge>(qBound(0, cfg.readEntry(QStringLiteral("BoxEdge_Sliders"),
                                                             m_edgeRailOnRight ? int(HudDockEdge::Right) : int(HudDockEdge::Left)), 3));
    m_slidersBoxState.ratio = qBound(0.0, cfg.readEntry(QStringLiteral("BoxRatio_Sliders"), 0.5), 1.0);
    m_pinnedDockerIds = cfg.readEntry(
        QStringLiteral("PinnedDockers"),
        QStringList{QStringLiteral("KisLayerBox"), QStringLiteral("TimelineDocker")});

    m_galleryWidget = new MCanvasGalleryWidget(m_mainWindow, m_mainWindow);
    connect(m_galleryWidget, &MCanvasGalleryWidget::requestSwitchToClassicUI, this, [this]() {
        setMinimalMode(false);
    });

    m_sketchbookWidget = new MCanvasSketchbookWidget(m_mainWindow, m_mainWindow);
    m_sketchbookWidget->hide();
    connect(m_galleryWidget, &MCanvasGalleryWidget::requestOpenSketchbook, this, [this](const QString &bundleDir) {
        MCanvasSketchbookDoc doc;
        if (!MCanvasSketchbookStore::loadSketchbook(bundleDir, &doc)) {
            return;
        }
        closePopover();
        closeTimelineDrawer();
        m_sketchbookWidget->openSketchbook(doc);
        m_sketchbookWidget->setGeometry(m_mainWindow->rect());
        m_sketchbookWidget->show();
        m_sketchbookWidget->raise();
        syncChromeState();
    });
    connect(m_sketchbookWidget, &MCanvasSketchbookWidget::closedAndSaved, this, [this]() {
        m_sketchbookWidget->hide();
        if (m_galleryWidget) {
            m_galleryWidget->refreshLibrary();
        }
        syncChromeState();
    });
    connect(m_sketchbookWidget, &MCanvasSketchbookWidget::requestPaintPageInStudio,
            this, &MCanvasOverlay::openSketchbookPageInStudio);

    m_popover = new MCanvasPopover(m_mainWindow);
    connect(m_popover, &MCanvasPopover::closed, this, &MCanvasOverlay::syncBrushAndUndoState);

    // Floating Reference Image Companion
    m_refWidget = new MCanvasReferenceWidget(m_mainWindow);
    m_refWidget->hide();
    connect(m_refWidget, &MCanvasReferenceWidget::colorSampled, this, [this](const QColor &c) {
        if (!c.isValid() || !m_mainWindow || !m_mainWindow->viewManager()) return;
        auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
        if (!rp) return;
        KoColor kc(c, rp->fgColor().colorSpace());
        rp->setFGColor(kc);
    });

    // Floating Live Zoomed-Out Canvas Navigator / Value & Mirror Check
    m_navWidget = new MCanvasNavigatorWidget(m_mainWindow);
    m_navWidget->hide();
    m_navRefreshTimer = new QTimer(this);
    m_navRefreshTimer->setInterval(480);
    connect(m_navRefreshTimer, &QTimer::timeout, this, [this]() {
        if (!m_navWidget || !m_navWidget->isVisible() || !m_mainWindow ||
            !m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) {
            return;
        }
        if (QApplication::mouseButtons() != Qt::NoButton) return;
        KisImageSP img = m_mainWindow->activeView()->document()->image();
        if (!img || !img->projection() || !img->isIdle()) return;
        const QImage raw = img->projection()->convertToQImage(nullptr, img->bounds());
        if (!raw.isNull()) {
            m_navWidget->setPreviewImage(raw.scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    });

    // Load user-pinned favorite brushes
    m_favoriteBrushNames = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"))
                               .readEntry(QStringLiteral("FavoriteBrushes"), QStringList());

    // Customizable 8-Sector Radial QuickMenu (Q key)
    m_radialMenu = new MCanvasRadialMenu(m_mainWindow);
    m_radialMenu->hide();
    connect(m_radialMenu, &MCanvasRadialMenu::actionTriggered, this, &MCanvasOverlay::executeRadialAction);

    // Load saved Recent Color History (up to 8 swatches)
    const QStringList savedHexes = cfg.readEntry(QStringLiteral("RecentColors"), QStringList());
    for (const QString &hx : savedHexes) {
        const QColor c(hx);
        if (c.isValid() && !m_recentColors.contains(c)) {
            m_recentColors.append(c);
        }
    }
    if (m_recentColors.isEmpty()) {
        m_recentColors = {
            QColor("#18181B"), QColor("#FFFFFF"), QColor("#EF4444"), QColor("#F59E0B"),
            QColor("#22C55E"), QColor("#3B82F6"), QColor("#8B5CF6"), QColor("#EC4899")
        };
    }

    // Timers for QuickShape & 1-Finger Hold Eyedropper
    m_quickShapeTimer = new QTimer(this);
    m_quickShapeTimer->setSingleShot(true);
    m_quickShapeTimer->setInterval(420);
    connect(m_quickShapeTimer, &QTimer::timeout, this, &MCanvasOverlay::performQuickShapeSnap);

    m_touchHoldEyedropTimer = new QTimer(this);
    m_touchHoldEyedropTimer->setSingleShot(true);
    m_touchHoldEyedropTimer->setInterval(460);
    connect(m_touchHoldEyedropTimer, &QTimer::timeout, this, [this]() {
        if (m_touchGesturesEnabled && m_touchMaxFingers == 1 && !m_touchMovedTooFar && isCanvasVisible()) {
            sampleCanvasColorAtGlobalPos(m_touchFirstGlobalPos);
            m_touchMaxFingers = 0; // consume gesture so release won't trigger anything else
        }
    });

    m_snapPreview = new QFrame(m_mainWindow);
    m_snapPreview->setObjectName(QStringLiteral("mcanvasSnapPreview"));
    m_snapPreview->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_snapPreview->hide();

    buildTopPills();
    buildEdgeRail();
    buildBottomContextPill();
    buildTimelineDrawer();
    buildPureCanvasRestorePill();
    buildRecorderHudPill();

    // Cross-platform In-App Toast & Popup Notification Host + Updater hook
    m_toastHost = new MCanvasToastHost(m_mainWindow);
    MCanvasUpdater::instance()->setHostWindow(m_mainWindow);
    connect(MCanvasNotificationManager::instance(), &MCanvasNotificationManager::toastRequested,
            this, [this](const MCanvasNotificationItem &item) {
                if (m_toastHost) {
                    m_toastHost->showToast(item);
                }
            });
    connect(MCanvasNotificationManager::instance(), &MCanvasNotificationManager::popupRequested,
            this, [this](const QString &title,
                         const QString &message,
                         MCanvasNoticeKind kind,
                         const QString &primaryLabel,
                         const std::function<void()> &primaryAction,
                         const QString &secondaryLabel,
                         const std::function<void()> &secondaryAction) {
                if (!m_mainWindow) return;
                auto *dlg = new MCanvasPopupDialog(title, message, kind, m_mainWindow);
                dlg->setAttribute(Qt::WA_DeleteOnClose, true);
                if (!primaryLabel.isEmpty() || primaryAction) {
                    dlg->setPrimaryAction(primaryLabel, primaryAction, true);
                }
                if (!secondaryLabel.isEmpty() || secondaryAction) {
                    dlg->setSecondaryAction(secondaryLabel, secondaryAction, true);
                }
                dlg->show();
                dlg->raise();
            });
    connect(MCanvasNotificationManager::instance(), &MCanvasNotificationManager::historyChanged,
            this, [this]() {
                if (!m_notifBtn) return;
                const int unread = MCanvasNotificationManager::instance()->unreadCount();
                m_notifBtn->setToolTip(unread > 0
                                           ? tr("Notifications (%1 unread)").arg(unread)
                                           : tr("Notifications & Updates"));
                if (unread > 0) {
                    const QString accent = MCanvasTheme::loadConfig().accentColor.name();
                    m_notifBtn->setStyleSheet(QStringLiteral(
                        "QToolButton#mcanvasIconBtn { border: 2px solid %1; }").arg(accent));
                } else {
                    m_notifBtn->setStyleSheet(QString());
                }
            });

    // Non-blocking startup check for updates & remote announcements (all platforms)
    QTimer::singleShot(4000, this, []() {
        MCanvasUpdater::instance()->checkForUpdates(false);
        MCanvasNotificationManager::instance()->fetchRemoteAnnouncements();
    });

    connect(MCanvasTheme::Notifier::instance(), &MCanvasTheme::Notifier::styleChanged,
            this, &MCanvasOverlay::reloadCustomStyleSettings);
    connect(MCanvasTheme::Notifier::instance(), &MCanvasTheme::Notifier::resetHudLayoutRequested,
            this, &MCanvasOverlay::resetHudBoxPositions);

    qApp->installEventFilter(this);

    connect(m_mainWindow, &KisMainWindow::activeViewChanged, this, &MCanvasOverlay::onActiveViewChanged);
    connect(KoToolManager::instance(), &KoToolManager::changedTool, this, &MCanvasOverlay::onActiveToolChanged);

    if (KisViewManager *vm = m_mainWindow->viewManager()) {
        if (KisCanvasResourceProvider *rp = vm->canvasResourceProvider()) {
            connect(rp, &KisCanvasResourceProvider::sigFGColorChanged,
                    this, &MCanvasOverlay::onForegroundColorChanged);
            connect(rp, &KisCanvasResourceProvider::sigBGColorChanged,
                    this, &MCanvasOverlay::onBackgroundColorChanged);
            connect(rp, &KisCanvasResourceProvider::sigOpacityChanged,
                    this, &MCanvasOverlay::onOpacityChanged);
            connect(rp, &KisCanvasResourceProvider::sigPaintOpPresetChanged,
                    this, &MCanvasOverlay::onPaintOpPresetChanged);
            connect(rp, &KisCanvasResourceProvider::sigEffectiveCompositeOpChanged,
                    this, &MCanvasOverlay::syncBrushAndUndoState);
            connect(rp, &KisCanvasResourceProvider::sigNodeChanged,
                    this, [this](const KisNodeSP &) {
                        updateTimelineActiveLayerLabel();
                    });
        }
    }

    if (m_mainWindow->actionCollection()) {
        auto *toggleMinimalAct = new QAction(tr("Toggle mCanvas Minimal Studio UI"), m_mainWindow);
        toggleMinimalAct->setCheckable(true);
        toggleMinimalAct->setChecked(m_minimalMode);
        connect(toggleMinimalAct, &QAction::triggered, this, [this](bool checked) {
            setMinimalMode(checked);
        });
        m_mainWindow->actionCollection()->addAction(QStringLiteral("mcanvas_toggle_minimal_ui"), toggleMinimalAct);
    }

    // Periodic lightweight sync for brush size / undo-redo / document state
    auto *syncTimer = new QTimer(this);
    syncTimer->setInterval(350);
    connect(syncTimer, &QTimer::timeout, this, &MCanvasOverlay::syncBrushAndUndoState);
    syncTimer->start();

    // Real Auto-Save timer
    m_autoSaveTimer = new QTimer(this);
    m_autoSaveTimer->setInterval(m_autoSaveIntervalSec * 1000);
    connect(m_autoSaveTimer, &QTimer::timeout, this, [this]() {
        performAutoSave(false, false);
    });
    if (m_autoSaveEnabled) {
        m_autoSaveTimer->start();
    }

    // Keep Document Pill, Recent Files, and Landing Page synced whenever Krita saves via Ctrl+S / Save As
    connect(m_mainWindow, &KisMainWindow::documentSaved, this, [this]() {
        if (m_mainWindow && m_mainWindow->activeView() && m_mainWindow->activeView()->document()) {
            KisDocument *doc = m_mainWindow->activeView()->document();
            if (!doc->path().isEmpty()) {
                const QUrl url = QUrl::fromLocalFile(doc->path());
                KisPart::instance()->addRecentURLToAllMainWindows(url);
                KisRecentFileIconCache::instance()->reloadFileIcon(url);
            }
        }
        m_lastAutoSaveText = tr("Saved at %1").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
        updateDocumentPill();
        if (m_galleryWidget) {
            m_galleryWidget->refreshLibrary();
        }
        QTimer::singleShot(500, this, [this]() {
            updateDocumentPill();
            if (m_mainWindow && m_mainWindow->activeView() && m_mainWindow->activeView()->document()) {
                const QString p = m_mainWindow->activeView()->document()->path();
                if (!p.isEmpty()) {
                    KisRecentFileIconCache::instance()->reloadFileIcon(QUrl::fromLocalFile(p));
                }
            }
            if (m_galleryWidget) {
                m_galleryWidget->refreshLibrary();
            }
        });
    });

    if (m_minimalMode) {
        applyPerformanceDefaultsOnce();
        MCanvasTheme::applyToWindow(m_mainWindow, m_themeMode);
        applyFramelessWindow(true);
    }

    // Ensure main window icon is always our multi-size raster mCanvas icon
    {
        QIcon brandIc;
        QIcon svgIc(QStringLiteral(":/krita-branding.svgz"));
        if (!svgIc.isNull()) {
            const int sizes[] = {16, 24, 32, 48, 64, 128, 256};
            for (int sz : sizes) {
                QPixmap pm = svgIc.pixmap(sz, sz);
                if (!pm.isNull()) {
                    brandIc.addPixmap(pm);
                }
            }
        }
        if (!brandIc.isNull()) {
            m_mainWindow->setWindowIcon(brandIc);
        }
    }

    // Live refresh animation frame thumbnails gently after strokes
    auto *thumbRefreshTimer = new QTimer(this);
    thumbRefreshTimer->setInterval(1200);
    connect(thumbRefreshTimer, &QTimer::timeout, this, [this]() {
        if (m_timelineDrawer && m_timelineDrawer->isVisible()
            && m_hostedTimelineView && m_timelineThumbMode > 0
            && QApplication::mouseButtons() == Qt::NoButton) {
            QMetaObject::invokeMethod(m_hostedTimelineView, "invalidateFrameThumbnails");
        }
    });
    thumbRefreshTimer->start();

    QTimer::singleShot(0, this, [this]() {
        applyX11WindowIdentity(m_mainWindow);
        loadSeparateEraserMemory();
        applyBoxOrientation(HudBoxId::MenuBox, isHorizontalEdge(m_menuBoxState.edge));
        applyBoxOrientation(HudBoxId::ToolsBox, isHorizontalEdge(m_toolsBoxState.edge));
        applyBoxOrientation(HudBoxId::SlidersBox, isHorizontalEdge(m_slidersBoxState.edge));
        reloadCustomStyleSettings();
        rebuildRightPillDockers();
        syncChromeState();
        updateGeometry();
        syncBrushAndUndoState();
        updateColorSwatch();
    });
}

MCanvasOverlay::~MCanvasOverlay()
{
    m_destroying = true;
    m_mainWindow = nullptr;
    if (m_popover) {
        m_popover->releaseContent();
    }
    closeTimelineDrawer();
}

void MCanvasOverlay::buildTopPills()
{
    // ===== Draggable & Snappable Menu Box (Gallery | Studio Menu | Tools | Filters | Search) =====
    m_leftPill = new QFrame(m_mainWindow);
    m_leftPill->setObjectName(QStringLiteral("mcanvasPill"));
    m_leftPill->installEventFilter(this);
    addSoftShadow(m_leftPill);
    m_leftLayout = new QBoxLayout(QBoxLayout::LeftToRight, m_leftPill);
    m_leftLayout->setContentsMargins(6, 4, 6, 4);
    m_leftLayout->setSpacing(4);
    m_leftLayout->setSizeConstraint(QLayout::SetFixedSize);

    m_leftGrip = new QLabel(QStringLiteral("⋮⋮"), m_leftPill);
    m_leftGrip->setStyleSheet(QStringLiteral("color: rgba(255,255,255,90); font-size: 11px; padding: 0px; background: transparent; border: none;"));
    m_leftGrip->setAlignment(Qt::AlignCenter);
    m_leftGrip->setFixedSize(16, 24);
    m_leftGrip->setCursor(Qt::OpenHandCursor);
    m_leftGrip->setToolTip(tr("Drag to move & snap Menu Box"));
    m_leftGrip->installEventFilter(this);

    m_galleryBtn = makeIconBtn(QStringLiteral("view-grid"), QStringLiteral("⊞"), tr("Gallery"), m_leftPill);
    connect(m_galleryBtn, &QToolButton::clicked, this, [this]() {
        if (m_autoSaveEnabled) {
            performAutoSave(true);
        }
        closePopover();
        closeTimelineDrawer();
        if (m_mainWindow) {
            m_mainWindow->showWelcomeScreen(true);
        }
    });

    m_actionsBtn = makeIconBtn(QStringLiteral("application-menu"), QStringLiteral("☰"), tr("Studio Menu (Quick Actions, File, Canvas, View, Settings)"), m_leftPill, true);
    connect(m_actionsBtn, &QToolButton::clicked, this, [this]() {
        if (m_popover->isVisible() && m_popover->activeKey() == QStringLiteral("sheet:actions")) {
            closePopover();
            return;
        }
        auto *sheet = new MCanvasActionsSheet(
            m_mainWindow, m_edgeRailOnRight, m_autoSaveEnabled, m_autoSaveIntervalSec, m_themeMode, m_pinnedDockerIds);
        connect(sheet, &MCanvasActionsSheet::requestClosePopover, this, &MCanvasOverlay::closePopover);
        connect(sheet, &MCanvasActionsSheet::requestOpenDocker, this, &MCanvasOverlay::openSpecificDocker);
        connect(sheet, &MCanvasActionsSheet::requestTogglePinDocker, this, &MCanvasOverlay::togglePinDocker);
        connect(sheet, &MCanvasActionsSheet::requestSetAutoSave, this, &MCanvasOverlay::setAutoSaveConfig);
        connect(sheet, &MCanvasActionsSheet::requestSetThemeMode, this, &MCanvasOverlay::setThemeMode);
        connect(sheet, &MCanvasActionsSheet::requestResetHudLayout, this, &MCanvasOverlay::resetHudBoxPositions);
        connect(sheet, &MCanvasActionsSheet::requestTogglePureCanvas, this, [this]() {
            setPureCanvasMode(!m_pureCanvasMode);
        });
        connect(sheet, &MCanvasActionsSheet::requestSwitchToClassicUI, this, [this]() {
            setMinimalMode(false);
        });
        connect(sheet, &MCanvasActionsSheet::requestExportSocialTimelapse, this, [this]() {
            exportSocialTimelapse(QString());
        });
        connect(sheet, &MCanvasActionsSheet::requestStartTimelapseRecording, this, [this]() {
            startStudioRecording(false);
        });
        connect(sheet, &MCanvasActionsSheet::requestStartScreenRecording, this, [this]() {
            startStudioRecording(true);
        });
        connect(sheet, &MCanvasActionsSheet::requestQuickExportSheet, this, &MCanvasOverlay::openQuickExportSheet);
        connect(sheet, &MCanvasActionsSheet::requestSaveNow, this, [this]() {
            performAutoSave(true, true);
        });
        connect(sheet, &MCanvasActionsSheet::requestToggleReferenceWindow, this, &MCanvasOverlay::toggleReferenceWindow);
        connect(sheet, &MCanvasActionsSheet::requestToggleNavigatorWindow, this, &MCanvasOverlay::toggleNavigatorWindow);
        connect(sheet, &MCanvasActionsSheet::requestOpenSymmetryGuides, this, &MCanvasOverlay::openSymmetryGuidesPopover);
        connect(sheet, &MCanvasActionsSheet::requestOpenQuickAdjustments, this, &MCanvasOverlay::openQuickAdjustmentsDialog);
        connect(sheet, &MCanvasActionsSheet::requestToggleGrayscaleCheck, this, &MCanvasOverlay::toggleGrayscaleValueCheck);
        connect(sheet, &MCanvasActionsSheet::requestOpenRadialMenu, this, &MCanvasOverlay::openRadialMenuAtCursor);
        connect(sheet, &MCanvasActionsSheet::requestApplyWorkspacePreset, this, &MCanvasOverlay::applyWorkspacePreset);
        connect(sheet, &MCanvasActionsSheet::requestOpenPageProperties, this, &MCanvasOverlay::openDocumentPageProperties);
        m_popover->hostCustomWidget(sheet, tr("Studio Menu"), QStringLiteral("sheet:actions"));
        m_popover->showAnchored(m_leftPill->geometry(), QSize(360, 560), popoverAlignForBox(HudBoxId::MenuBox));
        syncBrushAndUndoState();
    });

    m_toolsBtn = makeIconBtn(QStringLiteral("krita_tool_transform"), QStringLiteral("⬚"), tr("Tools (Select, Transform, Move, Fill, Shapes, Text)"), m_leftPill, true);
    connect(m_toolsBtn, &QToolButton::clicked, this, [this]() {
        if (m_popover->isVisible() && m_popover->activeKey() == QStringLiteral("sheet:tools")) {
            closePopover();
            return;
        }
        auto *sheet = new MCanvasToolsSheet(m_mainWindow);
        connect(sheet, &MCanvasToolsSheet::requestClosePopover, this, &MCanvasOverlay::closePopover);
        connect(sheet, &MCanvasToolsSheet::requestOpenFullToolBox, this, [this]() {
            togglePopoverDocker({QStringLiteral("ToolBox")}, tr("All Tools"), m_leftPill, popoverAlignForBox(HudBoxId::MenuBox), QSize(280, 500));
        });
        m_popover->hostCustomWidget(sheet, tr("Tools"), QStringLiteral("sheet:tools"));
        m_popover->showAnchored(m_leftPill->geometry(), QSize(340, 390), popoverAlignForBox(HudBoxId::MenuBox));
        syncBrushAndUndoState();
    });

    m_filtersBtn = makeIconBtn(QStringLiteral("view-filter"), QStringLiteral("✨"), tr("Adjustments & Filters"), m_leftPill, true);
    connect(m_filtersBtn, &QToolButton::clicked, this, [this]() {
        if (m_popover->isVisible() && m_popover->activeKey() == QStringLiteral("sheet:filters")) {
            closePopover();
            return;
        }
        auto *sheet = new MCanvasFiltersSheet(m_mainWindow);
        connect(sheet, &MCanvasFiltersSheet::requestClosePopover, this, &MCanvasOverlay::closePopover);
        m_popover->hostCustomWidget(sheet, tr("Adjustments & Filters"), QStringLiteral("sheet:filters"));
        m_popover->showAnchored(m_leftPill->geometry(), QSize(340, 520), popoverAlignForBox(HudBoxId::MenuBox));
        syncBrushAndUndoState();
    });

    m_searchBtn = makeIconBtn(QStringLiteral("edit-find"), QStringLiteral("🔍"), tr("Search All Commands (Ctrl+Enter)"), m_leftPill);
    connect(m_searchBtn, &QToolButton::clicked, this, [this]() {
        closePopover();
        if (m_mainWindow) {
            QMetaObject::invokeMethod(m_mainWindow, "openCommandBar");
        }
    });

    m_notifBtn = makeIconBtn(QStringLiteral("notifications"), QStringLiteral("🔔"), tr("Notifications & Updates"), m_leftPill, true);
    connect(m_notifBtn, &QToolButton::clicked, this, [this]() {
        if (m_popover->isVisible() && m_popover->activeKey() == QStringLiteral("sheet:notifications")) {
            closePopover();
            return;
        }
        auto *sheet = new MCanvasNotificationsSheet();
        connect(sheet, &MCanvasNotificationsSheet::requestClosePopover, this, &MCanvasOverlay::closePopover);
        connect(sheet, &MCanvasNotificationsSheet::requestCheckUpdates, this, []() {
            MCanvasUpdater::instance()->checkForUpdates(true);
        });
        m_popover->hostCustomWidget(sheet, tr("Notifications & Updates"), QStringLiteral("sheet:notifications"));
        m_popover->showAnchored(m_leftPill->geometry(), QSize(340, 440), popoverAlignForBox(HudBoxId::MenuBox));
        syncBrushAndUndoState();
    });

    // Integrated Document & Auto-Save status inside the single unified Menu HUD
    m_docDivider = new QFrame(m_leftPill);
    m_docDivider->setFixedSize(1, 20);
    m_docDivider->setStyleSheet(QStringLiteral("background-color: rgba(255,255,255,28); border: none;"));

    m_docStatusWrap = new QWidget(m_leftPill);
    m_docStatusWrap->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    m_docStatusLayout = new QBoxLayout(QBoxLayout::LeftToRight, m_docStatusWrap);
    m_docStatusLayout->setContentsMargins(4, 0, 2, 0);
    m_docStatusLayout->setSpacing(5);

    m_autoSaveDot = new QLabel(m_docStatusWrap);
    m_autoSaveDot->setFixedSize(8, 8);
    m_autoSaveDot->setStyleSheet(QStringLiteral("background-color: #22C55E; border-radius: 4px;"));
    m_autoSaveDot->setToolTip(tr("Auto-Save Active"));

    m_docPillBtn = new QPushButton(tr("Untitled"), m_docStatusWrap);
    m_docPillBtn->setObjectName(QStringLiteral("mcanvasNavBtn"));
    m_docPillBtn->setToolTip(tr("Tap to save, export, or switch open canvases"));
    connect(m_docPillBtn, &QPushButton::clicked, this, [this]() {
        QMenu menu(m_mainWindow);
        QAction *saveNow = menu.addAction(tr("Save Now"));
        connect(saveNow, &QAction::triggered, this, [this]() {
            performAutoSave(true, true);
        });
        if (QAction *saveAsAct = findAction(QStringLiteral("file_save_as"))) {
            menu.addAction(saveAsAct);
        }
        if (QAction *exportAct = findAction(QStringLiteral("file_export_file"))) {
            menu.addAction(exportAct);
        }
        QAction *quickExpAct = menu.addAction(tr("Quick Export & Share (PNG / JPG / Copy)…"));
        connect(quickExpAct, &QAction::triggered, this, &MCanvasOverlay::openQuickExportSheet);
        menu.addSeparator();
        QAction *pagePropsAct = menu.addAction(tr("Page Properties (Paper, Guides & Size)…"));
        connect(pagePropsAct, &QAction::triggered, this, &MCanvasOverlay::openDocumentPageProperties);
        if (m_recActive) {
            QAction *stopRecAct = menu.addAction(tr("■ Stop Recording & Export…"));
            connect(stopRecAct, &QAction::triggered, this, &MCanvasOverlay::stopStudioRecording);
        } else {
            QAction *tlRecAct = menu.addAction(tr("● Record Canvas Timelapse"));
            connect(tlRecAct, &QAction::triggered, this, [this]() { startStudioRecording(false); });
            QAction *scrRecAct = menu.addAction(tr("● Record Live Screen"));
            connect(scrRecAct, &QAction::triggered, this, [this]() { startStudioRecording(true); });
        }
        menu.addSeparator();
        const QList<QPointer<KisView>> views = KisPart::instance()->views();
        for (const QPointer<KisView> &v : views) {
            if (!v || v->mainWindow() != m_mainWindow || !v->document()) {
                continue;
            }
            const QString name = v->document()->caption().isEmpty() ? tr("Untitled") : v->document()->caption();
            QAction *docAct = menu.addAction(name);
            docAct->setCheckable(true);
            docAct->setChecked(v == m_mainWindow->activeView());
            connect(docAct, &QAction::triggered, this, [this, v]() {
                if (v) {
                    m_mainWindow->showView(v);
                }
            });
        }
        menu.addSeparator();
        QAction *galleryAct = menu.addAction(tr("Back to Gallery"));
        connect(galleryAct, &QAction::triggered, this, [this]() {
            if (m_autoSaveEnabled) performAutoSave(true);
            closePopover();
            closeTimelineDrawer();
            m_mainWindow->showWelcomeScreen(true);
        });
        menu.exec(m_docStatusWrap->mapToGlobal(QPoint(0, m_docStatusWrap->height() + 6)));
    });

    m_docStatusLayout->addWidget(m_autoSaveDot, 0, Qt::AlignCenter);
    m_docStatusLayout->addWidget(m_docPillBtn, 0, Qt::AlignCenter);

    // Contextual "← Return to Sketchbook" pill shown only while painting directly on a Sketchbook page
    m_returnToBookBtn = new QPushButton(tr("← Return to Sketchbook"), m_leftPill);
    m_returnToBookBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    m_returnToBookBtn->setCursor(Qt::PointingHandCursor);
    m_returnToBookBtn->setToolTip(tr("Save painted page & return directly to your 3D Sketchbook"));
    connect(m_returnToBookBtn, &QPushButton::clicked, this, &MCanvasOverlay::returnToSketchbookFromStudio);
    m_returnToBookBtn->hide();

    m_leftLayout->addWidget(m_galleryBtn, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_actionsBtn, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_toolsBtn, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_filtersBtn, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_searchBtn, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_notifBtn, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_docDivider, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_docStatusWrap, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_returnToBookBtn, 0, Qt::AlignCenter);
    m_leftLayout->addWidget(m_leftGrip, 0, Qt::AlignCenter); // Drag handle at END!

    // ===== Draggable & Snappable Tools/Dockers Box (Brush, Eraser, Tool Opts, Dockers, Color) =====
    m_rightPill = new QFrame(m_mainWindow);
    m_rightPill->setObjectName(QStringLiteral("mcanvasPill"));
    m_rightPill->installEventFilter(this);
    addSoftShadow(m_rightPill);
    m_rightLayout = new QBoxLayout(QBoxLayout::LeftToRight, m_rightPill);
    m_rightLayout->setContentsMargins(6, 4, 6, 4);
    m_rightLayout->setSpacing(4);
    m_rightLayout->setSizeConstraint(QLayout::SetFixedSize);

    m_rightGrip = new QLabel(QStringLiteral("⋮⋮"), m_rightPill);
    m_rightGrip->setStyleSheet(QStringLiteral("color: rgba(255,255,255,90); font-size: 11px; padding: 0px; background: transparent; border: none;"));
    m_rightGrip->setAlignment(Qt::AlignCenter);
    m_rightGrip->setFixedSize(16, 24);
    m_rightGrip->setCursor(Qt::OpenHandCursor);
    m_rightGrip->setToolTip(tr("Drag to move & snap Brush/Dockers Box"));
    m_rightGrip->installEventFilter(this);

    m_brushBtn = makeIconBtn(QStringLiteral("krita_tool_freehand"), QStringLiteral("✎"),
                             tr("Brush (tap again for Brush Library)"), m_rightPill, true);
    connect(m_brushBtn, &QToolButton::clicked, this, [this]() {
        if (m_separateEraserEnabled) {
            const bool alreadyBrush = (KoToolManager::instance()->activeToolId() == QStringLiteral("KritaShape/KisToolBrush"))
                                      && !m_usingSeparateEraser;
            activatePaintBrushTool(alreadyBrush ? m_brushTransparentColor : false, alreadyBrush);
            return;
        }
        const bool alreadyBrush = KoToolManager::instance()->activeToolId() == QStringLiteral("KritaShape/KisToolBrush")
                                  && m_mainWindow->viewManager()
                                  && !m_mainWindow->viewManager()->canvasResourceProvider()->eraserMode();
        KoToolManager::instance()->switchToolRequested(QStringLiteral("KritaShape/KisToolBrush"));
        if (m_mainWindow->viewManager()) {
            m_mainWindow->viewManager()->canvasResourceProvider()->setEraserMode(false);
        }
        if (alreadyBrush) {
            togglePopoverDocker({QStringLiteral("PresetDocker")}, tr("Brush Library"), m_rightPill, popoverAlignForBox(HudBoxId::ToolsBox), QSize(360, 520));
        } else {
            closePopover();
        }
        syncBrushAndUndoState();
    });

    m_eraserBtn = makeIconBtn(QStringLiteral("draw-eraser"), QStringLiteral("⌫"), tr("Eraser Mode"), m_rightPill, true);
    connect(m_eraserBtn, &QToolButton::clicked, this, [this]() {
        if (m_separateEraserEnabled) {
            const bool alreadyEraser = (KoToolManager::instance()->activeToolId() == QStringLiteral("KritaShape/KisToolBrush"))
                                       && m_usingSeparateEraser;
            activateSeparateEraserTool(alreadyEraser);
            return;
        }
        KoToolManager::instance()->switchToolRequested(QStringLiteral("KritaShape/KisToolBrush"));
        if (m_mainWindow->viewManager()) {
            auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
            rp->setEraserMode(!rp->eraserMode());
        }
        syncBrushAndUndoState();
    });

    m_toolOptsBtn = makeIconBtn(QStringLiteral("configure-shortcuts"), QStringLiteral("🎛"), tr("Tool Options"), m_rightPill, true);
    connect(m_toolOptsBtn, &QToolButton::clicked, this, [this]() {
        togglePopoverDocker({QStringLiteral("sharedtooldocker")}, tr("Tool Options"), m_rightPill, popoverAlignForBox(HudBoxId::ToolsBox), QSize(340, 440));
    });

    // Subtle hairline separator between core tools and user-pinned dockers
    m_pinnedDivider = new QFrame(m_rightPill);
    m_pinnedDivider->setStyleSheet(QStringLiteral("background-color: rgba(255, 255, 255, 28); border: none;"));
    m_pinnedDivider->setFixedSize(1, 20);

    // Dynamic slot for user-added/removed dockers (flips H/V and caps + scrolls cleanly!)
    m_rightPinnedScroll = new QScrollArea(m_rightPill);
    m_rightPinnedScroll->setFrameShape(QFrame::NoFrame);
    m_rightPinnedScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_rightPinnedScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_rightPinnedScroll->setWidgetResizable(false);
    m_rightPinnedScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }"));
    m_rightPinnedScroll->viewport()->setAutoFillBackground(false);
    m_rightPinnedScroll->viewport()->setStyleSheet(QStringLiteral("background: transparent; border: none;"));

    m_rightPinnedInner = new QWidget(m_rightPinnedScroll);
    m_rightPinnedInner->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    m_rightPinnedLayout = new QBoxLayout(QBoxLayout::LeftToRight, m_rightPinnedInner);
    m_rightPinnedLayout->setContentsMargins(0, 0, 0, 0);
    m_rightPinnedLayout->setSpacing(4);
    m_rightPinnedLayout->setAlignment(Qt::AlignCenter);
    m_rightPinnedScroll->setWidget(m_rightPinnedInner);

    // "+" button right in the tools pill to Add / Remove dockers
    m_addDockerBtn = makeIconBtn(QStringLiteral("list-add"), QStringLiteral("+"),
                                 tr("Add / Remove Dockers in Bar"), m_rightPill, true);
    connect(m_addDockerBtn, &QToolButton::clicked, this, [this]() {
        if (m_popover->isVisible() && m_popover->activeKey() == QStringLiteral("sheet:dockerpicker")) {
            closePopover();
            return;
        }
        auto *picker = new MCanvasDockerPickerSheet(m_mainWindow, m_pinnedDockerIds);
        connect(picker, &MCanvasDockerPickerSheet::requestTogglePinDocker, this, &MCanvasOverlay::togglePinDocker);
        connect(picker, &MCanvasDockerPickerSheet::requestOpenDocker, this, &MCanvasOverlay::openSpecificDocker);
        m_popover->hostCustomWidget(picker, tr("Customize Dockers Bar"), QStringLiteral("sheet:dockerpicker"));
        m_popover->showAnchored(m_rightPill->geometry(), QSize(340, 500), popoverAlignForBox(HudBoxId::ToolsBox));
        syncBrushAndUndoState();
    });

    m_colorBtn = new QToolButton(m_rightPill);
    m_colorBtn->setObjectName(QStringLiteral("mcanvasColorBtn"));
    m_colorBtn->setFixedSize(32, 32);
    m_colorBtn->setToolTip(tr("Primary Color • Tap for Colors & Recent Strip • Drag onto canvas for ColorDrop"));
    m_colorBtn->setCursor(Qt::PointingHandCursor);
    m_colorBtn->installEventFilter(this);

    // Secondary (Background) Color Swatch — tap or press X to swap Primary ↔ Secondary
    m_secondaryColorBtn = new QToolButton(m_rightPill);
    m_secondaryColorBtn->setObjectName(QStringLiteral("mcanvasSecondaryColorBtn"));
    m_secondaryColorBtn->setFixedSize(26, 26);
    m_secondaryColorBtn->setToolTip(tr("Secondary Color • Tap or press X to swap with Primary"));
    m_secondaryColorBtn->setCursor(Qt::PointingHandCursor);
    connect(m_secondaryColorBtn, &QToolButton::clicked, this, &MCanvasOverlay::swapPrimarySecondaryColors);
    m_secondaryColorBtn->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_secondaryColorBtn, &QToolButton::customContextMenuRequested, this, [this](const QPoint &) {
        openColorsPopover();
    });

    // Clip Studio–style Checkered Transparent Color Swatch (shown below Color Picker when Separate Eraser is enabled)
    m_transparentColorBtn = new QToolButton(m_rightPill);
    m_transparentColorBtn->setObjectName(QStringLiteral("mcanvasTransparentColorBtn"));
    m_transparentColorBtn->setFixedSize(32, 32);
    m_transparentColorBtn->setCheckable(true);
    m_transparentColorBtn->setCursor(Qt::PointingHandCursor);
    m_transparentColorBtn->setToolTip(tr("Transparent Color — erase with active Paint Brush (C)"));
    connect(m_transparentColorBtn, &QToolButton::clicked, this, [this]() {
        toggleTransparentColorMode();
    });
    m_transparentColorBtn->setVisible(false);

    m_colorDropBubble = new QLabel(m_mainWindow);
    m_colorDropBubble->setFixedSize(38, 38);
    m_colorDropBubble->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_colorDropBubble->hide();

    m_rightLayout->addWidget(m_brushBtn, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_eraserBtn, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_toolOptsBtn, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_pinnedDivider, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_rightPinnedScroll, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_addDockerBtn, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_colorBtn, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_secondaryColorBtn, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_transparentColorBtn, 0, Qt::AlignCenter);
    m_rightLayout->addWidget(m_rightGrip, 0, Qt::AlignCenter); // Drag handle at END!

    // ===== Minimal Frameless Window Controls Pill (⋮⋮ ─ □ ✕) =====
    m_winControlsPill = new QFrame(m_mainWindow);
    m_winControlsPill->setObjectName(QStringLiteral("mcanvasWinPill"));
    m_winControlsPill->installEventFilter(this);
    addSoftShadow(m_winControlsPill);
    auto *winLayout = new QHBoxLayout(m_winControlsPill);
    winLayout->setContentsMargins(6, 4, 5, 4);
    winLayout->setSpacing(2);

    m_winMoveGrip = new QLabel(QStringLiteral("⋮⋮"), m_winControlsPill);
    m_winMoveGrip->setStyleSheet(QStringLiteral("color: rgba(255,255,255,90); font-size: 11px; padding: 0 3px; background: transparent; border: none;"));
    m_winMoveGrip->setCursor(Qt::OpenHandCursor);
    m_winMoveGrip->setToolTip(tr("Drag to move window (double-click to maximize)"));
    m_winMoveGrip->installEventFilter(this);
    winLayout->addWidget(m_winMoveGrip);

    auto *minBtn = new QToolButton(m_winControlsPill);
    minBtn->setObjectName(QStringLiteral("mcanvasWinBtn"));
    minBtn->setText(QStringLiteral("─"));
    minBtn->setToolTip(tr("Minimize"));
    connect(minBtn, &QToolButton::clicked, this, [this]() {
        if (m_mainWindow) m_mainWindow->showMinimized();
    });

    auto *maxBtn = new QToolButton(m_winControlsPill);
    maxBtn->setObjectName(QStringLiteral("mcanvasWinBtn"));
    maxBtn->setText(QStringLiteral("□"));
    maxBtn->setToolTip(tr("Maximize / Restore"));
    connect(maxBtn, &QToolButton::clicked, this, [this]() {
        if (!m_mainWindow) return;
        if (m_mainWindow->isMaximized()) {
            m_mainWindow->showNormal();
        } else {
            m_mainWindow->showMaximized();
        }
    });

    auto *closeBtn = new QToolButton(m_winControlsPill);
    closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
    closeBtn->setText(QStringLiteral("✕"));
    closeBtn->setToolTip(tr("Close mCanvas"));
    connect(closeBtn, &QToolButton::clicked, this, [this]() {
        if (m_mainWindow) m_mainWindow->close();
    });

    winLayout->addWidget(minBtn);
    winLayout->addWidget(maxBtn);
    winLayout->addWidget(closeBtn);
}

QIcon MCanvasOverlay::iconForDocker(const QString &dockerId, const QString &title, QString *fallbackGlyph) const
{
    Q_UNUSED(title);
    if (fallbackGlyph) {
        *fallbackGlyph = title.isEmpty() ? QStringLiteral("+") : title.left(1).toUpper();
    }
    const bool isLight = (m_themeMode == MCanvasTheme::StudioLight);
    const QString key = MCanvasIcons::iconKeyForDocker(dockerId);
    return MCanvasIcons::icon(key, isLight, 20);
}

void MCanvasOverlay::refreshAllButtonIcons()
{
    const bool isLight = (m_themeMode == MCanvasTheme::StudioLight);
    auto refreshTree = [isLight](QWidget *root) {
        if (!root) return;
        const QList<QToolButton *> btns = root->findChildren<QToolButton *>();
        for (QToolButton *btn : btns) {
            const QString key = btn->property("mcanvasIconKey").toString();
            if (!key.isEmpty()) {
                const int sz = btn->iconSize().width() > 0 ? btn->iconSize().width() : 20;
                btn->setIcon(MCanvasIcons::icon(key, isLight, sz));
            }
        }
    };
    refreshTree(m_leftPill);
    refreshTree(m_rightPill);
    refreshTree(m_edgeRail);
    refreshTree(m_timelineDrawer);
    refreshTree(m_bottomPill);
    if (m_restoreHudBtn) {
        m_restoreHudBtn->setIcon(MCanvasIcons::icon(QStringLiteral("gallery"), isLight, 20));
    }
}

void MCanvasOverlay::updatePinnedScrollBounds(bool horizontal)
{
    if (!m_rightPinnedScroll || !m_rightPinnedInner || !m_rightPinnedLayout) {
        return;
    }

    const int count = m_pinnedDockerButtons.size();
    const bool hasPinned = (count > 0);
    if (m_pinnedDivider) {
        m_pinnedDivider->setVisible(hasPinned);
        m_pinnedDivider->setFixedSize(horizontal ? 1 : 20, horizontal ? 20 : 1);
    }
    m_rightPinnedScroll->setVisible(hasPinned);
    if (!hasPinned) {
        m_rightPinnedScroll->setFixedSize(0, 0);
        m_rightPinnedInner->setFixedSize(0, 0);
        return;
    }

    const int btnSz = qBound(30, MCanvasTheme::loadConfig().hudButtonSize, 46);
    const int sp = 4;
    const int naturalLen = count * btnSz + qMax(0, count - 1) * sp;

    // Reserve enough room for the fixed core icons (Brush, Eraser, ToolOpts, Divider, +, Primary, Secondary, [Transparent], Grip) + margins
    const int fixedCoreLen = 4 * btnSz + 32 + 26 + sp + (m_separateEraserEnabled ? (32 + sp) : 0) + 16 + 1 + 8 * sp + 16;
    int maxEdgeAvail = 480;
    if (m_mainWindow) {
        if (horizontal) {
            const int winCtrlReserve = (m_toolsBoxState.edge == HudDockEdge::Top && m_winControlsPill)
                                           ? (m_winControlsPill->width() + 24)
                                           : 0;
            maxEdgeAvail = qMax(btnSz, m_mainWindow->width() - 48 - winCtrlReserve - fixedCoreLen);
        } else {
            const int topReserve = (m_toolsBoxState.edge == HudDockEdge::Right && m_winControlsPill)
                                       ? (m_winControlsPill->height() + 20)
                                       : 12;
            const int bottomY = effectiveBottomEdgeY();
            maxEdgeAvail = qMax(btnSz, (bottomY - topReserve) - 24 - fixedCoreLen);
        }
    }

    const int visibleLen = qMin(naturalLen, qMax(btnSz, maxEdgeAvail));

    m_rightPinnedLayout->setDirection(horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    m_rightPinnedLayout->setSpacing(sp);

    if (horizontal) {
        m_rightPinnedInner->setFixedSize(naturalLen, btnSz);
        m_rightPinnedScroll->setFixedSize(visibleLen, btnSz);
    } else {
        m_rightPinnedInner->setFixedSize(btnSz, naturalLen);
        m_rightPinnedScroll->setFixedSize(btnSz, visibleLen);
    }
    m_rightPinnedLayout->activate();
}

void MCanvasOverlay::rebuildRightPillDockers()
{
    if (!m_rightPinnedLayout || !m_rightPinnedInner) {
        return;
    }

    m_pinnedDockerButtons.clear();
    while (QLayoutItem *item = m_rightPinnedLayout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete item;
    }

    for (const QString &dockId : m_pinnedDockerIds) {
        QDockWidget *dock = findDocker({dockId});
        if (!dock) {
            continue;
        }
        const QString title = dock->windowTitle().remove(QLatin1Char('&'));
        QString glyph;
        const QIcon ic = iconForDocker(dockId, title, &glyph);

        auto *btn = new QToolButton(m_rightPinnedInner);
        btn->setObjectName(QStringLiteral("mcanvasIconBtn"));
        btn->setProperty("mcanvasIconKey", MCanvasIcons::iconKeyForDocker(dockId));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        btn->setToolTip(title + tr(" (right-click to remove)"));
        btn->setCheckable(true);
        if (!ic.isNull()) {
            btn->setIcon(ic);
            btn->setIconSize(QSize(20, 20));
            btn->setToolButtonStyle(Qt::ToolButtonIconOnly);
        } else {
            btn->setText(glyph);
            btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
        }

        // Right-click any pinned docker icon in the tools pill to remove it quickly
        btn->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(btn, &QToolButton::customContextMenuRequested, this, [this, btn, dockId, title](const QPoint &pt) {
            QMenu menu(m_mainWindow);
            QAction *rem = menu.addAction(tr("Remove \"%1\" from Bar").arg(title));
            if (menu.exec(btn->mapToGlobal(pt)) == rem) {
                togglePinDocker(dockId);
            }
        });

        connect(btn, &QToolButton::clicked, this, [this, dockId]() {
            if (QDockWidget *d = findDocker({dockId})) {
                openSpecificDocker(d);
            }
        });

        m_rightPinnedLayout->addWidget(btn, 0, Qt::AlignCenter);
        m_pinnedDockerButtons.insert(dockId, btn);
    }

    updatePinnedScrollBounds(isHorizontalEdge(m_toolsBoxState.edge));
    if (m_rightLayout) {
        m_rightLayout->invalidate();
        m_rightLayout->activate();
    }
    if (m_rightPill) {
        m_rightPill->adjustSize();
    }
    updateGeometry();
    syncBrushAndUndoState();
}

void MCanvasOverlay::togglePinDocker(const QString &dockerId)
{
    if (dockerId.isEmpty()) {
        return;
    }
    if (m_pinnedDockerIds.contains(dockerId)) {
        m_pinnedDockerIds.removeAll(dockerId);
    } else {
        m_pinnedDockerIds.append(dockerId);
    }
    KSharedConfig::openConfig()->group(QStringLiteral("mCanvas")).writeEntry(
        QStringLiteral("PinnedDockers"), m_pinnedDockerIds);
    rebuildRightPillDockers();
}

void MCanvasOverlay::buildEdgeRail()
{
    m_edgeRail = new QFrame(m_mainWindow);
    m_edgeRail->setObjectName(QStringLiteral("mcanvasEdgeRail"));
    m_edgeRail->installEventFilter(this);
    addSoftShadow(m_edgeRail);

    m_railLayout = new QBoxLayout(QBoxLayout::TopToBottom, m_edgeRail);
    m_railLayout->setContentsMargins(4, 6, 4, 6);
    m_railLayout->setSpacing(6);
    m_railLayout->setAlignment(Qt::AlignCenter);
    m_railLayout->setSizeConstraint(QLayout::SetFixedSize);

    m_railGrip = new QLabel(QStringLiteral("⋯"), m_edgeRail);
    m_railGrip->setStyleSheet(QStringLiteral("color: rgba(255,255,255,95); font-size: 13px; padding: 0px; background: transparent; border: none;"));
    m_railGrip->setAlignment(Qt::AlignCenter);
    m_railGrip->setFixedSize(24, 14);
    m_railGrip->setCursor(Qt::OpenHandCursor);
    m_railGrip->setToolTip(tr("Drag to move & snap Brush Size & Opacity Box"));
    m_railGrip->installEventFilter(this);

    m_sizeSlider = new MCanvasTouchSlider(m_edgeRail);
    m_sizeSlider->setRange(1.0, 1000.0);
    m_sizeSlider->setLogarithmic(true);
    m_sizeSlider->setSuffix(QStringLiteral("px"));
    m_sizeSlider->setToolTip(tr("Brush Size"));
    connect(m_sizeSlider, &MCanvasTouchSlider::valueChanged, this, [this](qreal val) {
        if (m_syncingSliders || !m_mainWindow || !m_mainWindow->viewManager()) {
            return;
        }
        m_mainWindow->viewManager()->canvasResourceProvider()->setSize(val);
        if (m_separateEraserEnabled && !m_switchingBrushEraser) {
            if (m_usingSeparateEraser) {
                m_savedEraserSize = val;
                saveSeparateEraserMemory();
            } else {
                m_savedBrushSize = val;
            }
        }
    });

    m_eyedropperBtn = makeIconBtn(QStringLiteral("krita_tool_color_sampler"), QStringLiteral("◎"),
                                  tr("Color Sampler / Eyedropper"), m_edgeRail, true);
    m_eyedropperBtn->setObjectName(QStringLiteral("mcanvasRailBtn"));
    connect(m_eyedropperBtn, &QToolButton::clicked, this, [this]() {
        const QString cur = KoToolManager::instance()->activeToolId();
        const QString samplerId = QStringLiteral("KritaSelected/KisToolColorSampler");
        if (cur == samplerId) {
            KoToolManager::instance()->switchToolRequested(m_lastToolBeforeEyedropper);
        } else {
            m_lastToolBeforeEyedropper = cur.isEmpty() ? QStringLiteral("KritaShape/KisToolBrush") : cur;
            KoToolManager::instance()->switchToolRequested(samplerId);
        }
    });

    m_opacitySlider = new MCanvasTouchSlider(m_edgeRail);
    m_opacitySlider->setRange(0.0, 100.0);
    m_opacitySlider->setLogarithmic(false);
    m_opacitySlider->setSuffix(QStringLiteral("%"));
    m_opacitySlider->setAccentColor(MCanvasTheme::loadConfig().accentColor);
    m_opacitySlider->setToolTip(tr("Brush Opacity"));
    connect(m_opacitySlider, &MCanvasTouchSlider::valueChanged, this, [this](qreal val) {
        if (m_syncingSliders || !m_mainWindow || !m_mainWindow->viewManager()) {
            return;
        }
        m_mainWindow->viewManager()->canvasResourceProvider()->setOpacity(val / 100.0);
        if (m_separateEraserEnabled && !m_switchingBrushEraser) {
            if (m_usingSeparateEraser) {
                m_savedEraserOpacity = val / 100.0;
                saveSeparateEraserMemory();
            } else {
                m_savedBrushOpacity = val / 100.0;
            }
        }
    });

    m_undoBtn = makeIconBtn(QStringLiteral("edit-undo"), QStringLiteral("↶"), tr("Undo"), m_edgeRail);
    m_undoBtn->setObjectName(QStringLiteral("mcanvasRailBtn"));
    connect(m_undoBtn, &QToolButton::clicked, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("edit_undo"))) {
            a->trigger();
        }
    });

    m_redoBtn = makeIconBtn(QStringLiteral("edit-redo"), QStringLiteral("↷"), tr("Redo"), m_edgeRail);
    m_redoBtn->setObjectName(QStringLiteral("mcanvasRailBtn"));
    connect(m_redoBtn, &QToolButton::clicked, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("edit_redo"))) {
            a->trigger();
        }
    });

    m_railLayout->addWidget(m_sizeSlider, 0, Qt::AlignCenter);
    m_railLayout->addWidget(m_eyedropperBtn, 0, Qt::AlignCenter);
    m_railLayout->addWidget(m_opacitySlider, 0, Qt::AlignCenter);
    m_railLayout->addWidget(m_undoBtn, 0, Qt::AlignCenter);
    m_railLayout->addWidget(m_redoBtn, 0, Qt::AlignCenter);
    m_railLayout->addWidget(m_railGrip, 0, Qt::AlignCenter); // Drag handle at END!
    m_edgeRail->adjustSize();
}

void MCanvasOverlay::buildBottomContextPill()
{
    m_bottomPill = new QFrame(m_mainWindow);
    m_bottomPill->setObjectName(QStringLiteral("mcanvasBottomPill"));
    addSoftShadow(m_bottomPill);
    auto *layout = new QHBoxLayout(m_bottomPill);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(2);
    m_bottomPill->hide();
}

void MCanvasOverlay::buildTimelineDrawer()
{
    m_timelineDrawer = new QFrame(m_mainWindow);
    m_timelineDrawer->setObjectName(QStringLiteral("mcanvasBottomDrawer"));
    addSoftShadow(m_timelineDrawer);
    m_timelineDrawer->hide();

    auto *root = new QVBoxLayout(m_timelineDrawer);
    root->setContentsMargins(10, 2, 10, 8);
    root->setSpacing(4);

    // Top vertical resize handle across the drawer top border
    m_timelineResizeHandle = new QWidget(m_timelineDrawer);
    m_timelineResizeHandle->setFixedHeight(10);
    m_timelineResizeHandle->setCursor(Qt::SizeVerCursor);
    m_timelineResizeHandle->setToolTip(tr("Drag up or down to resize Animation Panel"));
    m_timelineResizeHandle->installEventFilter(this);

    auto *handleLayout = new QHBoxLayout(m_timelineResizeHandle);
    handleLayout->setContentsMargins(0, 3, 0, 2);
    handleLayout->setAlignment(Qt::AlignCenter);

    m_timelineResizePill = new QFrame(m_timelineResizeHandle);
    m_timelineResizePill->setFixedSize(46, 3);
    m_timelineResizePill->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    const bool isLight = (m_themeMode == MCanvasTheme::StudioLight);
    m_timelineResizePill->setStyleSheet(isLight
        ? QStringLiteral("background-color: rgba(0, 0, 0, 55); border-radius: 1px; border: none;")
        : QStringLiteral("background-color: rgba(255, 255, 255, 70); border-radius: 1px; border: none;"));
    handleLayout->addWidget(m_timelineResizePill);
    root->addWidget(m_timelineResizeHandle);

    // Top row of Bottom Animation Drawer: [Timeline | Curves] switch + Active Layer Badge + Controls + Close
    auto *topRow = new QWidget(m_timelineDrawer);
    topRow->setFixedHeight(34);
    auto *topLayout = new QHBoxLayout(topRow);
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->setSpacing(6);

    // Segmented switch between Animation Timeline & Animation Curves
    auto *modeSwitchFrame = new QFrame(topRow);
    modeSwitchFrame->setObjectName(QStringLiteral("mcanvasAnimModeSwitch"));
    modeSwitchFrame->setFrameShape(QFrame::NoFrame);
    modeSwitchFrame->setFixedHeight(30);
    modeSwitchFrame->setStyleSheet(isLight
        ? QStringLiteral("QFrame#mcanvasAnimModeSwitch { background-color: rgba(0,0,0,12); border: 1px solid rgba(0,0,0,22); border-radius: 14px; padding: 0px; }")
        : QStringLiteral("QFrame#mcanvasAnimModeSwitch { background-color: rgba(255,255,255,10); border: 1px solid rgba(255,255,255,22); border-radius: 14px; padding: 0px; }"));
    auto *modeSwitchLayout = new QHBoxLayout(modeSwitchFrame);
    modeSwitchLayout->setContentsMargins(3, 2, 3, 2);
    modeSwitchLayout->setSpacing(2);

    const QColor initAccent = MCanvasTheme::loadConfig().accentColor;
    const QString initAccentHex = initAccent.isValid() ? initAccent.name() : QStringLiteral("#3B82F6");
    const QString segBtnQss = isLight
        ? QStringLiteral(
              "QToolButton { background-color: transparent; color: #52525B; border: none; border-radius: 11px; "
              "margin: 0px; min-height: 24px; max-height: 24px; padding: 0px 10px; font-size: 11px; font-weight: 600; }"
              "QToolButton:hover { background-color: rgba(0,0,0,14); color: #18181B; }"
              "QToolButton:checked { background-color: %1; color: #FFFFFF; }").arg(initAccentHex)
        : QStringLiteral(
              "QToolButton { background-color: transparent; color: #AEAEB2; border: none; border-radius: 11px; "
              "margin: 0px; min-height: 24px; max-height: 24px; padding: 0px 10px; font-size: 11px; font-weight: 600; }"
              "QToolButton:hover { background-color: rgba(255,255,255,16); color: #FFFFFF; }"
              "QToolButton:checked { background-color: %1; color: #FFFFFF; }").arg(initAccentHex);

    m_timelineModeBtn = new QToolButton(modeSwitchFrame);
    m_timelineModeBtn->setObjectName(QStringLiteral("mcanvasAnimModeBtn"));
    m_timelineModeBtn->setFixedHeight(24);
    m_timelineModeBtn->setProperty("mcanvasIconKey", QStringLiteral("timeline"));
    m_timelineModeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("timeline"), isLight, 13));
    m_timelineModeBtn->setIconSize(QSize(13, 13));
    m_timelineModeBtn->setText(tr("Timeline"));
    m_timelineModeBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_timelineModeBtn->setCheckable(true);
    m_timelineModeBtn->setChecked(true);
    m_timelineModeBtn->setCursor(Qt::PointingHandCursor);
    m_timelineModeBtn->setToolTip(tr("Switch to Animation Timeline"));
    m_timelineModeBtn->setStyleSheet(segBtnQss);
    connect(m_timelineModeBtn, &QToolButton::clicked, this, [this]() {
        switchAnimationDrawerMode(false);
    });

    m_curvesModeBtn = new QToolButton(modeSwitchFrame);
    m_curvesModeBtn->setObjectName(QStringLiteral("mcanvasAnimModeBtn"));
    m_curvesModeBtn->setFixedHeight(24);
    m_curvesModeBtn->setProperty("mcanvasIconKey", QStringLiteral("curves"));
    m_curvesModeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("curves"), isLight, 13));
    m_curvesModeBtn->setIconSize(QSize(13, 13));
    m_curvesModeBtn->setText(tr("Curves"));
    m_curvesModeBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_curvesModeBtn->setCheckable(true);
    m_curvesModeBtn->setChecked(false);
    m_curvesModeBtn->setCursor(Qt::PointingHandCursor);
    m_curvesModeBtn->setToolTip(tr("Switch to Animation Curves"));
    m_curvesModeBtn->setStyleSheet(segBtnQss);
    connect(m_curvesModeBtn, &QToolButton::clicked, this, [this]() {
        switchAnimationDrawerMode(true);
    });

    modeSwitchLayout->addWidget(m_timelineModeBtn, 0, Qt::AlignVCenter);
    modeSwitchLayout->addWidget(m_curvesModeBtn, 0, Qt::AlignVCenter);
    topLayout->addWidget(modeSwitchFrame, 0, Qt::AlignVCenter);

    m_timelineLayerBadge = new QLabel(tr("Active Layer"), topRow);
    m_timelineLayerBadge->setFixedHeight(30);
    m_timelineLayerBadge->setAlignment(Qt::AlignCenter);
    m_timelineLayerBadge->setStyleSheet(QStringLiteral(
        "background-color: rgba(59, 130, 246, 42); color: #93C5FD; "
        "border: 1px solid rgba(59, 130, 246, 85); border-radius: 14px; "
        "padding: 0px 12px; font-size: 11px; font-weight: 600;"));
    topLayout->addWidget(m_timelineLayerBadge, 0, Qt::AlignVCenter);

    m_timelineThumbCombo = new QComboBox(topRow);
    m_timelineThumbCombo->setFixedHeight(30);
    m_timelineThumbCombo->addItem(tr("Thumb: No"), 0);
    m_timelineThumbCombo->addItem(tr("Thumb: Small"), 1);
    m_timelineThumbCombo->addItem(tr("Thumb: Medium"), 2);
    m_timelineThumbCombo->addItem(tr("Thumb: Large"), 3);
    m_timelineThumbCombo->setCurrentIndex(m_timelineThumbMode);
    m_timelineThumbCombo->setToolTip(tr("Frame Thumbnail Preview Size (No / Small / Medium / Large)"));
    m_timelineThumbCombo->setStyleSheet(QStringLiteral(
        "QComboBox { background-color: rgba(255,255,255,12); color: #F2F2F7; "
        "border: 1px solid rgba(255,255,255,22); border-radius: 13px; "
        "padding: 0px 10px; font-size: 11px; font-weight: 600; min-height: 28px; max-height: 28px; }"));
    connect(m_timelineThumbCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_timelineThumbMode = qBound(0, idx, 3);
        KConfigGroup cfg = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
        cfg.writeEntry(QStringLiteral("TimelineThumbMode"), m_timelineThumbMode);
        if (m_hostedTimelineView && !m_animationCurvesMode) {
            QMetaObject::invokeMethod(m_hostedTimelineView, "setFrameThumbnailMode", Q_ARG(int, m_timelineThumbMode));
        }
        // Only grow drawer if current height is too short for the chosen thumbnail size
        const int minThumbH = (m_timelineThumbMode == 3) ? 226
                            : (m_timelineThumbMode == 2) ? 186
                            : (m_timelineThumbMode == 1) ? 156 : 128;
        if (m_timelineDrawerHeight < minThumbH) {
            m_timelineDrawerHeight = minThumbH;
            cfg.writeEntry(QStringLiteral("AnimationDrawerHeight"), m_timelineDrawerHeight);
        }
        updateGeometry();
    });
    topLayout->addWidget(m_timelineThumbCombo, 0, Qt::AlignVCenter);

    // Quick Prev / Next Keyframe Jump Buttons + 1-Tap Onion Skin Popover
    const QString animMiniBtnQss = QStringLiteral(
        "QToolButton { background-color: rgba(255,255,255,12); color: #F2F2F7; "
        "border: 1px solid rgba(255,255,255,22); border-radius: 11px; "
        "padding: 0px 8px; min-height: 26px; max-height: 26px; font-size: 11px; font-weight: 600; }"
        "QToolButton:hover { background-color: rgba(255,255,255,24); }"
        "QToolButton:checked { background-color: palette(highlight); color: #FFFFFF; border-color: transparent; }");

    m_prevKeyframeBtn = new QToolButton(topRow);
    m_prevKeyframeBtn->setText(QStringLiteral("|◀"));
    m_prevKeyframeBtn->setToolTip(tr("Previous Keyframe"));
    m_prevKeyframeBtn->setCursor(Qt::PointingHandCursor);
    m_prevKeyframeBtn->setStyleSheet(animMiniBtnQss);
    connect(m_prevKeyframeBtn, &QToolButton::clicked, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("previous_keyframe"))) a->trigger();
    });
    topLayout->addWidget(m_prevKeyframeBtn, 0, Qt::AlignVCenter);

    m_nextKeyframeBtn = new QToolButton(topRow);
    m_nextKeyframeBtn->setText(QStringLiteral("▶|"));
    m_nextKeyframeBtn->setToolTip(tr("Next Keyframe"));
    m_nextKeyframeBtn->setCursor(Qt::PointingHandCursor);
    m_nextKeyframeBtn->setStyleSheet(animMiniBtnQss);
    connect(m_nextKeyframeBtn, &QToolButton::clicked, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("next_keyframe"))) a->trigger();
    });
    topLayout->addWidget(m_nextKeyframeBtn, 0, Qt::AlignVCenter);

    // 1-Tap Timing Helpers (+Blank, +Dup, +Hold) & Animator's Pegbar Flip-Scrubbing + Audio Waveform
    m_addBlankFrameBtn = new QToolButton(topRow);
    m_addBlankFrameBtn->setText(tr("+Blank"));
    m_addBlankFrameBtn->setToolTip(tr("Insert Blank Keyframe at Playhead"));
    m_addBlankFrameBtn->setCursor(Qt::PointingHandCursor);
    m_addBlankFrameBtn->setStyleSheet(animMiniBtnQss);
    connect(m_addBlankFrameBtn, &QToolButton::clicked, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("add_blank_frame"))) a->trigger();
    });
    topLayout->addWidget(m_addBlankFrameBtn, 0, Qt::AlignVCenter);

    m_addDupFrameBtn = new QToolButton(topRow);
    m_addDupFrameBtn->setText(tr("+Dup"));
    m_addDupFrameBtn->setToolTip(tr("Duplicate Current Keyframe"));
    m_addDupFrameBtn->setCursor(Qt::PointingHandCursor);
    m_addDupFrameBtn->setStyleSheet(animMiniBtnQss);
    connect(m_addDupFrameBtn, &QToolButton::clicked, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("add_duplicate_frame"))) a->trigger();
    });
    topLayout->addWidget(m_addDupFrameBtn, 0, Qt::AlignVCenter);

    m_addHoldFrameBtn = new QToolButton(topRow);
    m_addHoldFrameBtn->setText(tr("+Hold"));
    m_addHoldFrameBtn->setToolTip(tr("Extend Hold Frame (+1 frame • Right-click for +2 hold)"));
    m_addHoldFrameBtn->setCursor(Qt::PointingHandCursor);
    m_addHoldFrameBtn->setContextMenuPolicy(Qt::CustomContextMenu);
    m_addHoldFrameBtn->setStyleSheet(animMiniBtnQss);
    connect(m_addHoldFrameBtn, &QToolButton::clicked, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("insert_hold_frame"))) a->trigger();
    });
    connect(m_addHoldFrameBtn, &QToolButton::customContextMenuRequested, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("insert_hold_frame"))) {
            a->trigger();
            a->trigger();
        }
    });
    topLayout->addWidget(m_addHoldFrameBtn, 0, Qt::AlignVCenter);

    m_pegbarFlipBtn = new QToolButton(topRow);
    m_pegbarFlipBtn->setText(tr("⇄ Flip"));
    m_pegbarFlipBtn->setToolTip(tr("Animator's Pegbar: Press & drag left/right to rapidly flip frames!"));
    m_pegbarFlipBtn->setCursor(Qt::SizeHorCursor);
    m_pegbarFlipBtn->setStyleSheet(animMiniBtnQss);
    m_pegbarFlipBtn->installEventFilter(this);
    topLayout->addWidget(m_pegbarFlipBtn, 0, Qt::AlignVCenter);

    m_audioTrackBtn = new QToolButton(topRow);
    m_audioTrackBtn->setText(tr("♪ Audio"));
    m_audioTrackBtn->setToolTip(tr("Load / Clear Lip-Sync Audio Track & Waveform Strip"));
    m_audioTrackBtn->setCursor(Qt::PointingHandCursor);
    m_audioTrackBtn->setStyleSheet(animMiniBtnQss);
    connect(m_audioTrackBtn, &QToolButton::clicked, this, &MCanvasOverlay::openTimelineAudioMenu);
    topLayout->addWidget(m_audioTrackBtn, 0, Qt::AlignVCenter);

    m_onionSkinBtn = new QToolButton(topRow);
    m_onionSkinBtn->setText(tr("Onion ▾"));
    m_onionSkinBtn->setToolTip(tr("Toggle Onion Skin • Tap for Past/Future Frame & Tint Settings"));
    m_onionSkinBtn->setCursor(Qt::PointingHandCursor);
    m_onionSkinBtn->setStyleSheet(animMiniBtnQss);
    connect(m_onionSkinBtn, &QToolButton::clicked, this, &MCanvasOverlay::openOnionSkinMenu);
    topLayout->addWidget(m_onionSkinBtn, 0, Qt::AlignVCenter);

    auto *controlsHost = new QWidget(topRow);
    m_timelineHeaderLayout = new QHBoxLayout(controlsHost);
    m_timelineHeaderLayout->setContentsMargins(0, 0, 0, 0);
    m_timelineHeaderLayout->setSpacing(0);
    topLayout->addWidget(controlsHost, 1, Qt::AlignVCenter);

    m_timelineCloseBtn = new QToolButton(topRow);
    m_timelineCloseBtn->setObjectName(QStringLiteral("mcanvasPopoverHeaderBtn"));
    m_timelineCloseBtn->setProperty("mcanvasIconKey", QStringLiteral("close"));
    m_timelineCloseBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), isLight, 16));
    m_timelineCloseBtn->setIconSize(QSize(16, 16));
    m_timelineCloseBtn->setFixedSize(28, 28);
    m_timelineCloseBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_timelineCloseBtn->setCursor(Qt::PointingHandCursor);
    m_timelineCloseBtn->setToolTip(tr("Close Animation Drawer"));
    connect(m_timelineCloseBtn, &QToolButton::clicked, this, &MCanvasOverlay::closeTimelineDrawer);
    topLayout->addWidget(m_timelineCloseBtn, 0, Qt::AlignVCenter);

    root->addWidget(topRow);

    // Compact Audio Waveform Strip (visible automatically when an audio track is loaded!)
    m_audioWaveStrip = new QWidget(m_timelineDrawer);
    m_audioWaveStrip->setFixedHeight(22);
    m_audioWaveStrip->installEventFilter(this);
    m_audioWaveStrip->hide();
    root->addWidget(m_audioWaveStrip);

    auto *bodyHost = new QWidget(m_timelineDrawer);
    m_timelineBodyLayout = new QHBoxLayout(bodyHost);
    m_timelineBodyLayout->setContentsMargins(0, 0, 0, 0);
    m_timelineBodyLayout->setSpacing(0);
    root->addWidget(bodyHost, 1);
}

void MCanvasOverlay::switchAnimationDrawerMode(bool curvesMode)
{
    QDockWidget *targetDock = curvesMode
        ? findDocker({QStringLiteral("AnimationCurvesDocker")})
        : findDocker({QStringLiteral("TimelineDocker")});
    if (!targetDock) {
        if (m_timelineModeBtn) m_timelineModeBtn->setChecked(!m_animationCurvesMode);
        if (m_curvesModeBtn) m_curvesModeBtn->setChecked(m_animationCurvesMode);
        return;
    }
    if (m_timelineDrawer->isVisible() && m_hostedTimelineDock == targetDock) {
        if (m_timelineModeBtn) m_timelineModeBtn->setChecked(!curvesMode);
        if (m_curvesModeBtn) m_curvesModeBtn->setChecked(curvesMode);
        return;
    }
    openTimelineInBottomDrawer(targetDock, curvesMode);
}

void MCanvasOverlay::openTimelineInBottomDrawer(QDockWidget *timelineDock, bool curvesMode)
{
    if (!timelineDock) {
        return;
    }

    // Toggle closed if already open showing this exact dock
    if (m_timelineDrawer->isVisible() && m_hostedTimelineDock == timelineDock) {
        closeTimelineDrawer();
        return;
    }

    closeTimelineDrawer();

    QWidget *titleBar = timelineDock->titleBarWidget();
    QWidget *framesView = timelineDock->widget();
    if (!framesView) {
        return;
    }

    m_animationCurvesMode = curvesMode || (timelineDock->objectName() == QLatin1String("AnimationCurvesDocker"));
    m_hostedTimelineDock = timelineDock;
    m_hostedTimelineTitleBar = titleBar;
    m_hostedTimelineView = framesView;

    if (m_timelineModeBtn) m_timelineModeBtn->setChecked(!m_animationCurvesMode);
    if (m_curvesModeBtn) m_curvesModeBtn->setChecked(m_animationCurvesMode);
    if (m_timelineThumbCombo) m_timelineThumbCombo->setVisible(!m_animationCurvesMode);

    if (titleBar) {
        timelineDock->setTitleBarWidget(nullptr);
        titleBar->setParent(m_timelineDrawer);
        if (QWidget *floatBtn = titleBar->findChild<QWidget *>(QStringLiteral("kisUtilityFloatButton"))) {
            floatBtn->hide();
        }
        if (QWidget *closeBtn = titleBar->findChild<QWidget *>(QStringLiteral("kisUtilityCloseButton"))) {
            closeBtn->hide();
        }
        m_timelineHeaderLayout->addWidget(titleBar);
        titleBar->show();
    }

    timelineDock->setWidget(nullptr);
    framesView->setParent(m_timelineDrawer);
    m_timelineBodyLayout->addWidget(framesView);
    framesView->show();

    if (!m_animationCurvesMode) {
        // Activate single active-layer row mode + saved thumbnail view mode on Timeline
        QMetaObject::invokeMethod(framesView, "setSingleActiveLayerMode", Q_ARG(bool, true));
        QMetaObject::invokeMethod(framesView, "setFrameThumbnailMode", Q_ARG(int, m_timelineThumbMode));
    } else {
        // In Curves mode, hide the left layer/channel tree since mCanvas edits only the active layer
        if (QTreeView *tree = framesView->findChild<QTreeView *>()) {
            tree->hide();
            m_hiddenCurvesTree = tree;
        }
        if (QSplitter *splitter = framesView->findChild<QSplitter *>()) {
            m_savedCurvesSplitterHandleWidth = splitter->handleWidth();
            splitter->setHandleWidth(0);
            m_curvesSplitter = splitter;
        }
        if (QLayout *lay = framesView->layout()) {
            lay->getContentsMargins(&m_savedCurvesMarginL, &m_savedCurvesMarginT,
                                    &m_savedCurvesMarginR, &m_savedCurvesMarginB);
            m_hasSavedCurvesMargins = true;
            lay->setContentsMargins(0, 0, 0, 0);
        }
    }

    updateTimelineActiveLayerLabel();
    m_timelineDrawer->show();
    m_timelineDrawer->raise();
    updateGeometry();
    syncBrushAndUndoState();
}

void MCanvasOverlay::closeTimelineDrawer()
{
    if (m_hostedTimelineView) {
        if (!m_animationCurvesMode) {
            QMetaObject::invokeMethod(m_hostedTimelineView, "setFrameThumbnailMode", Q_ARG(int, 0));
            QMetaObject::invokeMethod(m_hostedTimelineView, "setSingleActiveLayerMode", Q_ARG(bool, false));
        } else {
            if (m_hiddenCurvesTree) {
                m_hiddenCurvesTree->show();
                m_hiddenCurvesTree = nullptr;
            }
            if (auto *splitter = qobject_cast<QSplitter *>(m_curvesSplitter.data())) {
                if (m_savedCurvesSplitterHandleWidth >= 0) {
                    splitter->setHandleWidth(m_savedCurvesSplitterHandleWidth);
                }
            }
            m_curvesSplitter = nullptr;
            m_savedCurvesSplitterHandleWidth = -1;
            if (m_hasSavedCurvesMargins && m_hostedTimelineView->layout()) {
                m_hostedTimelineView->layout()->setContentsMargins(
                    m_savedCurvesMarginL, m_savedCurvesMarginT,
                    m_savedCurvesMarginR, m_savedCurvesMarginB);
            }
            m_hasSavedCurvesMargins = false;
        }
        m_timelineBodyLayout->removeWidget(m_hostedTimelineView);
        if (m_hostedTimelineDock) {
            m_hostedTimelineView->setParent(m_hostedTimelineDock);
            m_hostedTimelineDock->setWidget(m_hostedTimelineView);
        }
    }
    if (m_hostedTimelineTitleBar) {
        if (QWidget *floatBtn = m_hostedTimelineTitleBar->findChild<QWidget *>(QStringLiteral("kisUtilityFloatButton"))) {
            floatBtn->show();
        }
        if (QWidget *closeBtn = m_hostedTimelineTitleBar->findChild<QWidget *>(QStringLiteral("kisUtilityCloseButton"))) {
            closeBtn->show();
        }
        m_timelineHeaderLayout->removeWidget(m_hostedTimelineTitleBar);
        if (m_hostedTimelineDock) {
            m_hostedTimelineTitleBar->setParent(m_hostedTimelineDock);
            m_hostedTimelineDock->setTitleBarWidget(m_hostedTimelineTitleBar);
        }
    }
    if (m_hostedTimelineDock) {
        m_hostedTimelineDock->hide();
    }
    m_hostedTimelineDock = nullptr;
    m_hostedTimelineTitleBar = nullptr;
    m_hostedTimelineView = nullptr;

    if (m_timelineDrawer) {
        m_timelineDrawer->hide();
    }
    updateGeometry();
    syncBrushAndUndoState();
}

void MCanvasOverlay::updateTimelineActiveLayerLabel()
{
    if (!m_timelineLayerBadge) {
        return;
    }
    QString layerName = tr("Active Layer");
    if (m_mainWindow && m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()) {
        KisNodeSP node = m_mainWindow->viewManager()->canvasResourceProvider()->currentNode();
        if (node && !node->name().isEmpty()) {
            layerName = node->name();
        }
    }
    if (layerName.length() > 22) {
        layerName = layerName.left(19) + QStringLiteral("…");
    }
    m_timelineLayerBadge->setText(layerName);

    if (m_hostedTimelineView) {
        QMetaObject::invokeMethod(m_hostedTimelineView, "updateSingleActiveLayerFilter");
    }
}

void MCanvasOverlay::buildPureCanvasRestorePill()
{
    m_restoreHudBtn = makeIconBtn(QStringLiteral("view-grid"), QStringLiteral("⊞"), tr("Show mCanvas Controls"), m_mainWindow);
    m_restoreHudBtn->setFixedSize(40, 40);
    m_restoreHudBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background-color: rgba(22,22,28,175); color: #F2F2F7; "
        "border: 1px solid rgba(255,255,255,35); border-radius: 20px; }"
        "QToolButton:hover { background-color: #3B82F6; color: #FFFFFF; }"));
    connect(m_restoreHudBtn, &QToolButton::clicked, this, [this]() {
        setPureCanvasMode(false);
    });
    m_restoreHudBtn->hide();
}

void MCanvasOverlay::setAutoSaveConfig(bool enabled, int intervalSec)
{
    m_autoSaveEnabled = enabled;
    m_autoSaveIntervalSec = qBound(15, intervalSec, 1800);

    KConfigGroup cfg = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    cfg.writeEntry(QStringLiteral("AutoSaveEnabled"), m_autoSaveEnabled);
    cfg.writeEntry(QStringLiteral("AutoSaveIntervalSec"), m_autoSaveIntervalSec);

    m_autoSaveTimer->setInterval(m_autoSaveIntervalSec * 1000);
    if (m_autoSaveEnabled) {
        m_autoSaveTimer->start();
    } else {
        m_autoSaveTimer->stop();
    }
    updateDocumentPill();
}

void MCanvasOverlay::setThemeMode(int themeMode)
{
    m_themeMode = qBound(0, themeMode, 2);
    MCanvasTheme::StyleConfig cfg = MCanvasTheme::loadConfig();
    cfg.themeMode = m_themeMode;
    MCanvasTheme::saveConfig(cfg);
    if (m_minimalMode) {
        MCanvasTheme::applyToWindow(m_mainWindow, cfg);
        reloadCustomStyleSettings();
    }
}

void MCanvasOverlay::reloadCustomStyleSettings()
{
    if (m_destroying || !m_mainWindow) {
        return;
    }
    const MCanvasTheme::StyleConfig style = MCanvasTheme::loadConfig();
    m_themeMode = style.themeMode;
    m_showSnapGuides = style.showSnapGuides;
    m_quickShapeEnabled = style.quickShapeEnabled;
    m_touchGesturesEnabled = style.touchGesturesEnabled;
    if (m_galleryWidget) {
        m_galleryWidget->refreshLibrary();
    }

    const bool prevSepEraser = m_separateEraserEnabled;
    m_separateEraserEnabled = style.separateEraserMode;
    if (m_transparentColorBtn) {
        m_transparentColorBtn->setVisible(m_separateEraserEnabled);
    }
    if (m_eraserBtn) {
        m_eraserBtn->setToolTip(m_separateEraserEnabled
            ? tr("Separate Eraser (tap again for Eraser Brush Library • E)")
            : tr("Eraser Mode"));
    }
    if (prevSepEraser && !m_separateEraserEnabled) {
        // Returning to Krita default shared-eraser mode: cleanly restore Paint Brush if Separate Eraser was active
        if (m_usingSeparateEraser) {
            activatePaintBrushTool(false, false);
        }
        m_usingSeparateEraser = false;
        m_brushTransparentColor = false;
    } else if (!prevSepEraser && m_separateEraserEnabled) {
        m_usingSeparateEraser = false;
        m_brushTransparentColor = false;
        if (m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()) {
            auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
            if (rp->eraserMode()) {
                m_brushTransparentColor = true;
            }
        }
    }
    updatePinnedScrollBounds(isHorizontalEdge(m_toolsBoxState.edge));
    if (m_rightPill) {
        m_rightPill->adjustSize();
    }

    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    m_autoSaveEnabled = grp.readEntry(QStringLiteral("AutoSaveEnabled"), m_autoSaveEnabled);
    m_autoSaveIntervalSec = qBound(15, grp.readEntry(QStringLiteral("AutoSaveIntervalSec"), m_autoSaveIntervalSec), 1800);
    if (m_autoSaveTimer) {
        m_autoSaveTimer->setInterval(m_autoSaveIntervalSec * 1000);
        if (m_autoSaveEnabled && !m_autoSaveTimer->isActive()) {
            m_autoSaveTimer->start();
        } else if (!m_autoSaveEnabled && m_autoSaveTimer->isActive()) {
            m_autoSaveTimer->stop();
        }
    }

    const int savedThumb = qBound(0, grp.readEntry(QStringLiteral("TimelineThumbMode"), m_timelineThumbMode), 3);
    if (savedThumb != m_timelineThumbMode) {
        m_timelineThumbMode = savedThumb;
        if (m_timelineThumbCombo) {
            m_timelineThumbCombo->blockSignals(true);
            m_timelineThumbCombo->setCurrentIndex(m_timelineThumbMode);
            m_timelineThumbCombo->blockSignals(false);
        }
        if (m_hostedTimelineView) {
            QMetaObject::invokeMethod(m_hostedTimelineView, "setFrameThumbnailMode", Q_ARG(int, m_timelineThumbMode));
        }
    }

    const QColor accent = style.accentColor.isValid() ? style.accentColor : QColor(QStringLiteral("#3B82F6"));
    if (m_sizeSlider) {
        m_sizeSlider->setAccentColor(accent);
    }
    if (m_opacitySlider) {
        m_opacitySlider->setAccentColor(accent);
    }
    const bool isLight = (m_themeMode == MCanvasTheme::StudioLight);
    if (m_timelineLayerBadge) {
        const QString rgb = QStringLiteral("%1, %2, %3").arg(accent.red()).arg(accent.green()).arg(accent.blue());
        m_timelineLayerBadge->setStyleSheet(QStringLiteral(
            "background-color: rgba(%1, 44); color: %2; "
            "border: 1px solid rgba(%1, 95); border-radius: 14px; "
            "padding: 0px 12px; font-size: 11px; font-weight: 600;")
            .arg(rgb, isLight ? accent.darker(125).name() : accent.lighter(140).name()));
    }
    if (m_timelineDrawer) {
        if (auto *sw = m_timelineDrawer->findChild<QFrame *>(QStringLiteral("mcanvasAnimModeSwitch"))) {
            sw->setStyleSheet(isLight
                ? QStringLiteral("QFrame#mcanvasAnimModeSwitch { background-color: rgba(0,0,0,12); border: 1px solid rgba(0,0,0,22); border-radius: 14px; padding: 0px; }")
                : QStringLiteral("QFrame#mcanvasAnimModeSwitch { background-color: rgba(255,255,255,10); border: 1px solid rgba(255,255,255,22); border-radius: 14px; padding: 0px; }"));
        }
    }
    if (m_timelineModeBtn && m_curvesModeBtn) {
        const QString segBtnQss = isLight
            ? QStringLiteral(
                  "QToolButton { background-color: transparent; color: #52525B; border: none; border-radius: 11px; "
                  "margin: 0px; min-height: 24px; max-height: 24px; padding: 0px 10px; font-size: 11px; font-weight: 600; }"
                  "QToolButton:hover { background-color: rgba(0,0,0,14); color: #18181B; }"
                  "QToolButton:checked { background-color: %1; color: #FFFFFF; }").arg(accent.name())
            : QStringLiteral(
                  "QToolButton { background-color: transparent; color: #AEAEB2; border: none; border-radius: 11px; "
                  "margin: 0px; min-height: 24px; max-height: 24px; padding: 0px 10px; font-size: 11px; font-weight: 600; }"
                  "QToolButton:hover { background-color: rgba(255,255,255,16); color: #FFFFFF; }"
                  "QToolButton:checked { background-color: %1; color: #FFFFFF; }").arg(accent.name());
        m_timelineModeBtn->setStyleSheet(segBtnQss);
        m_curvesModeBtn->setStyleSheet(segBtnQss);
    }
    if (m_timelineResizePill) {
        m_timelineResizePill->setStyleSheet(isLight
            ? QStringLiteral("background-color: rgba(0, 0, 0, 55); border-radius: 1px; border: none;")
            : QStringLiteral("background-color: rgba(255, 255, 255, 70); border-radius: 1px; border: none;"));
    }

    refreshAllButtonIcons();
    updateColorSwatch();
    updateDocumentPill();
    updateGeometry();
}

void MCanvasOverlay::resetHudBoxPositions()
{
    setBoxDockState(HudBoxId::MenuBox, {HudDockEdge::Top, 0.0}, true);
    setBoxDockState(HudBoxId::ToolsBox, {HudDockEdge::Top, 1.0}, true);
    setBoxDockState(HudBoxId::SlidersBox, {HudDockEdge::Left, 0.5}, true);
    updateGeometry();
}

bool MCanvasOverlay::isHorizontalEdge(HudDockEdge edge)
{
    return edge == HudDockEdge::Top || edge == HudDockEdge::Bottom;
}

QFrame *MCanvasOverlay::boxWidget(HudBoxId id) const
{
    switch (id) {
    case HudBoxId::MenuBox: return m_leftPill;
    case HudBoxId::ToolsBox: return m_rightPill;
    case HudBoxId::SlidersBox: return m_edgeRail;
    default: return nullptr;
    }
}

MCanvasOverlay::HudDockState MCanvasOverlay::boxDockState(HudBoxId id) const
{
    switch (id) {
    case HudBoxId::MenuBox: return m_menuBoxState;
    case HudBoxId::ToolsBox: return m_toolsBoxState;
    case HudBoxId::SlidersBox: return m_slidersBoxState;
    default: return {HudDockEdge::Top, 0.0};
    }
}

void MCanvasOverlay::setBoxDockState(HudBoxId id, const HudDockState &state, bool persist)
{
    HudDockState clamped = state;
    clamped.ratio = qBound(0.0, clamped.ratio, 1.0);
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    switch (id) {
    case HudBoxId::MenuBox:
        m_menuBoxState = clamped;
        if (persist) {
            grp.writeEntry(QStringLiteral("BoxEdge_Menu"), int(clamped.edge));
            grp.writeEntry(QStringLiteral("BoxRatio_Menu"), clamped.ratio);
        }
        break;
    case HudBoxId::ToolsBox:
        m_toolsBoxState = clamped;
        if (persist) {
            grp.writeEntry(QStringLiteral("BoxEdge_Tools"), int(clamped.edge));
            grp.writeEntry(QStringLiteral("BoxRatio_Tools"), clamped.ratio);
        }
        break;
    case HudBoxId::SlidersBox:
        m_slidersBoxState = clamped;
        if (persist) {
            grp.writeEntry(QStringLiteral("BoxEdge_Sliders"), int(clamped.edge));
            grp.writeEntry(QStringLiteral("BoxRatio_Sliders"), clamped.ratio);
        }
        break;
    default:
        return;
    }
    applyBoxOrientation(id, isHorizontalEdge(clamped.edge));
}

void MCanvasOverlay::applyBoxOrientation(HudBoxId id, bool horizontal)
{
    const QBoxLayout::Direction dir = horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom;
    if (id == HudBoxId::MenuBox && m_leftLayout) {
        m_leftLayout->setDirection(dir);
        m_leftLayout->setContentsMargins(horizontal ? 6 : 4, horizontal ? 4 : 6, horizontal ? 6 : 4, horizontal ? 4 : 6);
        if (m_docDivider) {
            m_docDivider->setFixedSize(horizontal ? 1 : 20, horizontal ? 20 : 1);
        }
        if (m_docStatusLayout) {
            m_docStatusLayout->setDirection(dir);
            m_docStatusLayout->setContentsMargins(horizontal ? 4 : 0, horizontal ? 0 : 3, horizontal ? 2 : 0, horizontal ? 0 : 2);
        }
        if (m_docPillBtn) {
            // Keep vertical edge slim by showing compact dot status when vertical, full doc title when horizontal
            m_docPillBtn->setVisible(horizontal);
        }
        if (m_leftGrip) {
            m_leftGrip->setText(horizontal ? QStringLiteral("::") : QStringLiteral("•••"));
            m_leftGrip->setFixedSize(horizontal ? 16 : 24, horizontal ? 24 : 14);
        }
        if (m_leftLayout) {
            m_leftLayout->activate();
        }
        if (m_leftPill) {
            m_leftPill->adjustSize();
        }
    } else if (id == HudBoxId::ToolsBox && m_rightLayout) {
        m_rightLayout->setDirection(dir);
        m_rightLayout->setContentsMargins(horizontal ? 6 : 4, horizontal ? 4 : 6, horizontal ? 6 : 4, horizontal ? 4 : 6);
        m_rightLayout->setSpacing(4);
        updatePinnedScrollBounds(horizontal);
        if (m_rightGrip) {
            m_rightGrip->setText(horizontal ? QStringLiteral("::") : QStringLiteral("•••"));
            m_rightGrip->setFixedSize(horizontal ? 16 : 24, horizontal ? 24 : 14);
        }
        m_rightLayout->activate();
        if (m_rightPill) {
            m_rightPill->adjustSize();
        }
    } else if (id == HudBoxId::SlidersBox && m_railLayout) {
        m_railLayout->setDirection(dir);
        m_railLayout->setContentsMargins(horizontal ? 8 : 4, horizontal ? 4 : 6, horizontal ? 8 : 4, horizontal ? 4 : 6);
        if (m_sizeSlider) {
            m_sizeSlider->setOrientation(horizontal ? Qt::Horizontal : Qt::Vertical);
        }
        if (m_opacitySlider) {
            m_opacitySlider->setOrientation(horizontal ? Qt::Horizontal : Qt::Vertical);
        }
        if (m_railGrip) {
            m_railGrip->setText(horizontal ? QStringLiteral("::") : QStringLiteral("•••"));
            m_railGrip->setFixedSize(horizontal ? 16 : 24, horizontal ? 24 : 14);
        }
        m_railLayout->activate();
        if (m_edgeRail) {
            m_edgeRail->adjustSize();
        }
    }
}

int MCanvasOverlay::effectiveBottomEdgeY() const
{
    if (!m_mainWindow) {
        return 600;
    }
    const int margin = 12;
    const int h = m_mainWindow->height();
    if (m_timelineDrawer && m_timelineDrawer->isVisible()) {
        return qMax(margin + 60, m_timelineDrawer->geometry().top() - 8);
    }
    return h - margin;
}

MCanvasOverlay::HudDockState MCanvasOverlay::nearestBorderStateForPoint(const QPoint &pt, const QSize &boxSize) const
{
    HudDockState st{HudDockEdge::Top, 0.0};
    if (!m_mainWindow) {
        return st;
    }

    const int margin = 12;
    const int gap = 8;
    const int w = qMax(320, m_mainWindow->width());
    const int bottomY = effectiveBottomEdgeY();

    const int dTop = qAbs(pt.y() - margin);
    const int dBottom = qAbs(pt.y() - bottomY);
    const int dLeft = qAbs(pt.x() - margin);
    const int dRight = qAbs(pt.x() - (w - margin));

    const int minD = qMin(qMin(dTop, dBottom), qMin(dLeft, dRight));

    auto applyMagneticDetents = [](double r) -> double {
        r = qBound(0.0, r, 1.0);
        if (r < 0.03) return 0.0;
        if (r > 0.97) return 1.0;
        if (qAbs(r - 0.5) < 0.03) return 0.5;
        return r;
    };

    const int longDim = qMax(boxSize.width(), boxSize.height());
    if (minD == dTop || minD == dBottom) {
        st.edge = (minD == dTop) ? HudDockEdge::Top : HudDockEdge::Bottom;
        const int maxRight = (st.edge == HudDockEdge::Top && m_winControlsPill)
                                 ? (m_winControlsPill->geometry().left() - gap)
                                 : (w - margin);
        const int span = qMax(1, maxRight - margin - longDim);
        const double rawRatio = double(pt.x() - margin - longDim / 2) / double(span);
        st.ratio = applyMagneticDetents(rawRatio);
    } else {
        st.edge = (minD == dLeft) ? HudDockEdge::Left : HudDockEdge::Right;
        const int minTop = (st.edge == HudDockEdge::Right && m_winControlsPill)
                               ? (m_winControlsPill->geometry().bottom() + gap)
                               : margin;
        const int span = qMax(1, bottomY - minTop - longDim);
        const double rawRatio = double(pt.y() - minTop - longDim / 2) / double(span);
        st.ratio = applyMagneticDetents(rawRatio);
    }

    return st;
}

QRect MCanvasOverlay::rectForBorderState(const QSize &boxSize, const HudDockState &state) const
{
    if (!m_mainWindow) {
        return QRect(QPoint(12, 12), boxSize);
    }
    const int margin = 12;
    const int gap = 8;
    const int w = m_mainWindow->width();
    const int bottomY = effectiveBottomEdgeY();
    const int bw = qMin(boxSize.width(), qMax(80, w - 2 * margin));
    const int bh = qMin(boxSize.height(), qMax(40, bottomY - margin));

    int x = margin;
    int y = margin;

    if (state.edge == HudDockEdge::Top) {
        const int maxRight = m_winControlsPill ? (m_winControlsPill->geometry().left() - gap) : (w - margin);
        const int maxX = qMax(margin, maxRight - bw);
        x = margin + qRound(qBound(0.0, state.ratio, 1.0) * (maxX - margin));
        y = margin;
    } else if (state.edge == HudDockEdge::Bottom) {
        const int maxX = qMax(margin, w - margin - bw);
        x = margin + qRound(qBound(0.0, state.ratio, 1.0) * (maxX - margin));
        y = bottomY - bh;
    } else if (state.edge == HudDockEdge::Left) {
        const int maxY = qMax(margin, bottomY - bh);
        x = margin;
        y = margin + qRound(qBound(0.0, state.ratio, 1.0) * (maxY - margin));
    } else {
        const int minY = m_winControlsPill ? (m_winControlsPill->geometry().bottom() + gap) : margin;
        const int maxY = qMax(minY, bottomY - bh);
        x = w - margin - bw;
        y = minY + qRound(qBound(0.0, state.ratio, 1.0) * (maxY - minY));
    }

    x = qBound(margin, x, qMax(margin, w - margin - bw));
    y = qBound(margin, y, qMax(margin, bottomY - bh));
    return QRect(x, y, bw, bh);
}

QRect MCanvasOverlay::previewRectForState(HudBoxId id, const HudDockState &state) const
{
    QFrame *box = boxWidget(id);
    if (!box) {
        return QRect();
    }
    const int longDim = qMax(box->width(), box->height());
    const int shortDim = qMin(box->width(), box->height());
    const bool horiz = isHorizontalEdge(state.edge);
    const QSize targetSize = horiz ? QSize(longDim, shortDim) : QSize(shortDim, longDim);
    return rectForBorderState(targetSize, state);
}

Qt::Alignment MCanvasOverlay::popoverAlignForBox(HudBoxId id) const
{
    const HudDockState st = boxDockState(id);
    if (st.edge == HudDockEdge::Left) {
        return Qt::AlignLeft;
    }
    if (st.edge == HudDockEdge::Right) {
        return Qt::AlignRight;
    }
    if (st.ratio < 0.35) {
        return Qt::AlignLeft;
    }
    if (st.ratio > 0.65) {
        return Qt::AlignRight;
    }
    return Qt::AlignHCenter;
}

void MCanvasOverlay::applyPerformanceDefaultsOnce()
{
    KConfigGroup mcfg = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    if (mcfg.readEntry(QStringLiteral("PerfDefaultsApplied"), false)) {
        return;
    }
    KisConfig cfg(false);
    cfg.setLevelOfDetailEnabled(true); // Instant Preview keeps large brushes lag-free on every device
    mcfg.writeEntry(QStringLiteral("PerfDefaultsApplied"), true);
}

void MCanvasOverlay::performColorDropAt(const QPoint &globalPos)
{
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->viewManager()) {
        return;
    }
    KisView *view = m_mainWindow->activeView();
    KisCanvas2 *canvas = view->canvasBase();
    KisImageSP image = view->image();
    KisNodeSP node = m_mainWindow->viewManager()->canvasResourceProvider()->currentNode();
    if (!canvas || !canvas->canvasWidget() || !image || !node || !node->paintDevice() || !node->isEditable()) {
        return;
    }

    const QPointF widgetPt = canvas->canvasWidget()->mapFromGlobal(globalPos);
    if (!canvas->canvasWidget()->rect().contains(widgetPt.toPoint())) {
        return;
    }
    const QPoint imgPt = canvas->coordinatesConverter()->widgetToImage(widgetPt).toPoint();
    if (!image->bounds().contains(imgPt)) {
        return;
    }

    const KoColor fgColor = m_mainWindow->viewManager()->canvasResourceProvider()->fgColor();
    KisSelectionSP selection = view->selection();
    KisPaintDeviceSP targetDev = node->paintDevice();
    KisPaintDeviceSP refDev = image->projection();
    const QRect imgBounds = image->bounds();

    KisProcessingApplicator applicator(image, node, KisProcessingApplicator::NONE,
                                       KisImageSignalVector(), kundo2_i18n("ColorDrop Fill"));
    applicator.applyCommand(new KisCommandUtils::LambdaCommand([targetDev, refDev, selection, fgColor, imgPt, imgBounds]() -> KUndo2Command * {
        KisTransaction tx(targetDev);
        KisFillPainter painter(targetDev, selection);
        painter.setPaintColor(fgColor);
        painter.setFillThreshold(18);
        painter.setOpacitySpread(100);
        painter.setAntiAlias(true);
        painter.setWidth(imgBounds.width());
        painter.setHeight(imgBounds.height());
        painter.fillColor(imgPt.x(), imgPt.y(), refDev);
        return tx.endAndTake();
    }));
    applicator.end();
}

void MCanvasOverlay::performAutoSave(bool forceNow, bool promptIfUnsaved)
{
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) {
        return;
    }
    // Never interrupt an active brushstroke or busy image/playback during periodic auto-save
    KisDocument *doc = m_mainWindow->activeView()->document();
    if (!forceNow) {
        if (QApplication::mouseButtons() != Qt::NoButton ||
            (doc->image() && !doc->image()->isIdle())) {
            QTimer::singleShot(3000, this, [this]() { performAutoSave(false, false); });
            return;
        }
        if (!doc->isModified()) {
            return;
        }
    } else if (!promptIfUnsaved && !doc->isModified()) {
        // Silent forced auto-save (e.g. clicking Gallery on an unmodified blank canvas): nothing to write
        return;
    }

    if (doc->isSaving() || doc->isAutosaving() || !doc->isReadWrite()) {
        return;
    }

    // Never bake our temporary Grayscale Value Check adjustment layer into saved artwork!
    const bool hadValueCheck = m_valueCheckActive;
    if (hadValueCheck) {
        removeValueCheckLayerIfPresent(false);
    }

    const QString origPath = doc->path();
    const bool hasDiskFile = !origPath.isEmpty() && !doc->isRecovered() && QFileInfo::exists(origPath);
    const QString baseName = QFileInfo(origPath).fileName();
    const bool isAutoSavePlaceholder =
        hasDiskFile && (baseName.startsWith(QStringLiteral("_Not_Saved__")) ||
                        baseName.startsWith(QStringLiteral("mCanvas_AutoSave_")) ||
                        baseName.startsWith(QStringLiteral("Untitled_")));
    const bool needsSaveDialog = !hasDiskFile || isAutoSavePlaceholder;

    // When the user explicitly clicks "Save Now" on an unsaved or auto-saved placeholder document,
    // ask for name, format & location like a normal Save!
    if (promptIfUnsaved && needsSaveDialog) {
        const bool saved = m_mainWindow->saveDocument(doc, true /*saveas*/, false /*isExporting*/, false /*isAdvancedExporting*/);
        if (saved) {
            doc->waitForSavingToComplete();
            const QString finalPath = doc->path();
            if (!finalPath.isEmpty()) {
                // Clean up the old _Not_Saved__ auto-save placeholder if saved to a real new path
                if (isAutoSavePlaceholder && finalPath != origPath && QFileInfo::exists(origPath)) {
                    QFile::remove(origPath);
                }
                const QUrl url = QUrl::fromLocalFile(finalPath);
                KisPart::instance()->addRecentURLToAllMainWindows(url);
                KisRecentFileIconCache::instance()->reloadFileIcon(url);
            }
            m_lastAutoSaveText = tr("Saved at %1").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
            const QString fname = QFileInfo(finalPath).fileName();
            MCanvasNotificationManager::instance()->notify(
                tr("Artwork Saved"),
                fname.isEmpty() ? tr("Saved successfully.") : tr("Saved to %1").arg(fname),
                MCanvasNoticeKind::Success);
            if (m_galleryWidget) {
                m_galleryWidget->refreshLibrary();
            }
        }

        if (hadValueCheck) {
            toggleGrayscaleValueCheck();
        }
        updateDocumentPill();
        QTimer::singleShot(450, this, [this]() {
            updateDocumentPill();
            if (m_galleryWidget) {
                m_galleryWidget->refreshLibrary();
            }
        });
        return;
    }

    if (m_autoSaveDot) {
        m_autoSaveDot->setStyleSheet(QStringLiteral("background-color: #F59E0B; border-radius: 4px;"));
        m_autoSaveDot->setToolTip(tr("Saving…"));
    }

    bool ok = false;
    QString savedTargetPath = doc->path();
    if (hasDiskFile) {
        ok = doc->save(false, nullptr);
    } else {
        const QString customSync = MCanvasTheme::loadConfig().customSyncFolder.trimmed();
        QDir mcanvasDir;
        if (!customSync.isEmpty()) {
            mcanvasDir = QDir(QDir(customSync).filePath(QStringLiteral("Artworks")));
        } else {
#ifdef Q_OS_ANDROID
            QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
            if (baseDir.isEmpty()) {
                baseDir = QDir::homePath();
            }
            mcanvasDir = QDir(baseDir + QStringLiteral("/artworks"));
#else
            QString baseDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
            if (baseDir.isEmpty()) {
                baseDir = QDir::homePath();
            }
            mcanvasDir = QDir(baseDir + QStringLiteral("/mCanvas"));
#endif
        }
        if (!mcanvasDir.exists()) {
            mcanvasDir.mkpath(QStringLiteral("."));
        }
        const QString stem = sanitizeFileName(doc->caption());
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
        savedTargetPath = mcanvasDir.filePath(QStringLiteral("%1_%2.kra").arg(stem, stamp));
        ok = doc->saveAs(savedTargetPath, "application/x-krita", false);
    }

    if (forceNow) {
        doc->waitForSavingToComplete();
    }

    if (ok) {
        const QString finalPath = doc->path().isEmpty() ? savedTargetPath : doc->path();
        if (!finalPath.isEmpty()) {
            const QUrl url = QUrl::fromLocalFile(finalPath);
            KisPart::instance()->addRecentURLToAllMainWindows(url);
            KisRecentFileIconCache::instance()->reloadFileIcon(url);
        }
        m_lastAutoSaveText = tr("Saved at %1").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
        if (forceNow && promptIfUnsaved) {
            const QString fname = QFileInfo(finalPath).fileName();
            MCanvasNotificationManager::instance()->notify(
                tr("Artwork Saved"),
                fname.isEmpty() ? tr("Saved successfully.") : tr("Saved to %1").arg(fname),
                MCanvasNoticeKind::Success);
        }
        if (m_galleryWidget) {
            m_galleryWidget->refreshLibrary();
        }
    } else if (forceNow && promptIfUnsaved) {
        MCanvasNotificationManager::instance()->notify(
            tr("Save Failed"),
            tr("Could not save document. Try Save As… to pick another folder."),
            MCanvasNoticeKind::Warning);
    }

    if (hadValueCheck) {
        toggleGrayscaleValueCheck();
    }
    updateDocumentPill();
    // Refresh pill & gallery briefly after background async save clears modified flag
    QTimer::singleShot(450, this, [this]() {
        updateDocumentPill();
        if (m_galleryWidget) {
            m_galleryWidget->refreshLibrary();
        }
    });
}

void MCanvasOverlay::setMinimalMode(bool enabled)
{
    if (m_minimalMode == enabled) {
        syncChromeState();
        return;
    }

    m_minimalMode = enabled;
    m_pureCanvasMode = false;
    closePopover();
    closeTimelineDrawer();

    KSharedConfig::openConfig()->group(QStringLiteral("mCanvas")).writeEntry(
        QStringLiteral("MinimalMode"), m_minimalMode);

    if (QAction *act = findAction(QStringLiteral("mcanvas_toggle_minimal_ui"))) {
        act->setChecked(m_minimalMode);
    }

    if (m_minimalMode) {
        MCanvasTheme::applyToWindow(m_mainWindow, m_themeMode);
        applyFramelessWindow(true);
        hideLegacyDesktopChrome();
    } else {
        MCanvasTheme::clearFromWindow(m_mainWindow);
        applyFramelessWindow(false);
        restoreClassicDesktopChrome();
    }

    syncChromeState();
    updateGeometry();
    Q_EMIT sigMinimalModeChanged(m_minimalMode);
}

void MCanvasOverlay::setPureCanvasMode(bool enabled)
{
    m_pureCanvasMode = enabled;
    if (enabled) {
        closePopover();
        closeTimelineDrawer();
    }
    syncChromeState();
    updateGeometry();
}

void MCanvasOverlay::scheduleHideLegacyDesktopChrome()
{
    if (m_destroying || m_hideChromeScheduled) {
        return;
    }
    m_hideChromeScheduled = true;
    QTimer::singleShot(0, this, [this]() {
        m_hideChromeScheduled = false;
        if (!m_destroying && m_minimalMode) {
            hideLegacyDesktopChrome();
        }
    });
}

void MCanvasOverlay::hideLegacyDesktopChrome()
{
    if (m_destroying || !m_mainWindow) {
        return;
    }
    if (m_mainWindow->menuBar()) {
        m_mainWindow->menuBar()->hide();
    }
    if (m_mainWindow->statusBar()) {
        m_mainWindow->statusBar()->hide();
    }
    const QList<QToolBar *> toolbars = m_mainWindow->findChildren<QToolBar *>(QString(), Qt::FindDirectChildrenOnly);
    for (QToolBar *tb : toolbars) {
        if (tb) {
            tb->hide();
        }
    }
    const QList<QDockWidget *> docks = m_mainWindow->dockWidgets();
    for (QDockWidget *dock : docks) {
        if (dock) {
            dock->hide();
        }
    }
    // Hide legacy QMdiArea document tab bar (top black strip) and canvas scrollbars (bottom/side black strip)
    // since mCanvas has its own document switcher pill and touch/Space+drag pan!
    struct MCanvasMdiViewportHelper : public QMdiArea {
        using QMdiArea::setViewportMargins;
    };
    const QList<QMdiArea *> mdis = m_mainWindow->findChildren<QMdiArea *>();
    for (QMdiArea *mdi : mdis) {
        if (!mdi) continue;
        mdi->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        mdi->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        mdi->setContentsMargins(0, 0, 0, 0);
        if (!mdi->property("mcanvasFiltered").toBool()) {
            mdi->setProperty("mcanvasFiltered", true);
            mdi->installEventFilter(this);
        }
        const QList<QTabBar *> bars = mdi->findChildren<QTabBar *>(QString(), Qt::FindDirectChildrenOnly);
        for (QTabBar *tb : bars) {
            if (tb) {
                tb->setStyleSheet(QStringLiteral(
                    "QTabBar { max-height: 0px; min-height: 0px; border: none; padding: 0px; margin: 0px; }"
                    "QTabBar::tab { height: 0px; max-height: 0px; min-height: 0px; padding: 0px; margin: 0px; border: none; }"));
                tb->setFixedHeight(0);
                tb->hide();
            }
        }
        static_cast<MCanvasMdiViewportHelper *>(mdi)->setViewportMargins(0, 0, 0, 0);
    }
    const QList<QAbstractScrollArea *> scrollAreas = m_mainWindow->findChildren<QAbstractScrollArea *>();
    for (QAbstractScrollArea *sa : scrollAreas) {
        if (!sa) continue;
        const QString cls = QString::fromLatin1(sa->metaObject()->className());
        if (cls.contains(QStringLiteral("CanvasController"), Qt::CaseInsensitive)) {
            sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            sa->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            if (QScrollBar *hb = sa->horizontalScrollBar()) {
                hb->setMaximumHeight(0);
                hb->hide();
            }
            if (QScrollBar *vb = sa->verticalScrollBar()) {
                vb->setMaximumWidth(0);
                vb->hide();
            }
            if (!sa->property("mcanvasCanvasFiltered").toBool()) {
                sa->setProperty("mcanvasCanvasFiltered", true);
                sa->installEventFilter(this);
            }
        }
    }
}

void MCanvasOverlay::restoreClassicDesktopChrome()
{
    if (!m_mainWindow) {
        return;
    }
    // Restore QMdiArea tab bar & canvas scrollbars for Classic Krita UI
    const QList<QMdiArea *> mdis = m_mainWindow->findChildren<QMdiArea *>();
    for (QMdiArea *mdi : mdis) {
        if (!mdi) continue;
        mdi->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        mdi->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        const QList<QTabBar *> bars = mdi->findChildren<QTabBar *>(QString(), Qt::FindDirectChildrenOnly);
        for (QTabBar *tb : bars) {
            if (tb) {
                tb->setStyleSheet(QString());
                tb->setMinimumHeight(0);
                tb->setMaximumHeight(QWIDGETSIZE_MAX);
                tb->show();
            }
        }
        // Trigger QMdiArea to recompute normal tabbar viewport margins
        mdi->setTabPosition(QTabWidget::South);
        mdi->setTabPosition(QTabWidget::North);
    }
    const QList<QAbstractScrollArea *> scrollAreas = m_mainWindow->findChildren<QAbstractScrollArea *>();
    for (QAbstractScrollArea *sa : scrollAreas) {
        if (!sa) continue;
        const QString cls = QString::fromLatin1(sa->metaObject()->className());
        if (cls.contains(QStringLiteral("CanvasController"), Qt::CaseInsensitive)) {
            if (QScrollBar *hb = sa->horizontalScrollBar()) {
                hb->setMaximumHeight(QWIDGETSIZE_MAX);
            }
            if (QScrollBar *vb = sa->verticalScrollBar()) {
                vb->setMaximumWidth(QWIDGETSIZE_MAX);
            }
            sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            sa->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        }
    }
    if (m_mainWindow->menuBar()) {
        m_mainWindow->menuBar()->show();
    }
    if (m_mainWindow->statusBar() && isCanvasVisible()) {
        m_mainWindow->statusBar()->show();
    }
    const QList<QToolBar *> toolbars = m_mainWindow->findChildren<QToolBar *>();
    for (QToolBar *tb : toolbars) {
        if (tb && (tb->objectName() == QStringLiteral("mainToolBar") ||
                   tb->objectName() == QStringLiteral("BrushesAndStuff"))) {
            tb->show();
        }
    }
    if (isCanvasVisible()) {
        const QStringList classicDocks = {
            QStringLiteral("ToolBox"),
            QStringLiteral("KisLayerBox"),
            QStringLiteral("PresetDocker"),
            QStringLiteral("WideGamutColorSelector"),
            QStringLiteral("ColorSelectorNg"),
            QStringLiteral("sharedtooldocker"),
        };
        for (QDockWidget *dock : m_mainWindow->dockWidgets()) {
            if (dock && classicDocks.contains(dock->objectName())) {
                dock->show();
            }
        }
    }
}

bool MCanvasOverlay::isCanvasVisible() const
{
    if (!m_mainWindow || !m_mainWindow->activeView() || m_mainWindow->viewCount() == 0) {
        return false;
    }
    if (m_galleryWidget && m_galleryWidget->isVisible()) {
        return false;
    }
    if (m_sketchbookWidget && m_sketchbookWidget->isVisible()) {
        return false;
    }
    return true;
}

void MCanvasOverlay::syncChromeState()
{
    if (!m_mainWindow) {
        return;
    }

    const bool showCanvasHud = m_minimalMode && isCanvasVisible() && !m_pureCanvasMode;
    const bool showPureRestore = m_minimalMode && isCanvasVisible() && m_pureCanvasMode;

    if (m_minimalMode) {
        scheduleHideLegacyDesktopChrome();
    }

    m_leftPill->setVisible(showCanvasHud);
    m_rightPill->setVisible(showCanvasHud);
#ifdef Q_OS_ANDROID
    m_winControlsPill->setVisible(false);
#else
    m_winControlsPill->setVisible(showCanvasHud);
#endif
    m_edgeRail->setVisible(showCanvasHud);
    m_restoreHudBtn->setVisible(showPureRestore);

    if (showCanvasHud) {
        m_leftPill->raise();
        m_rightPill->raise();
        m_winControlsPill->raise();
        m_edgeRail->raise();
        updateBottomContextPill();
        if (m_timelineDrawer->isVisible()) {
            m_timelineDrawer->raise();
        }
        if (m_popover->isVisible()) {
            m_popover->raise();
        }
    } else {
        m_bottomPill->hide();
        if (m_refWidget && m_refWidget->isVisible()) {
            m_refWidget->hide();
        }
        if (m_radialMenu && m_radialMenu->isVisible()) {
            m_radialMenu->hide();
        }
        if (!m_minimalMode || !isCanvasVisible()) {
            closePopover();
            closeTimelineDrawer();
        }
    }

    if (showPureRestore) {
        m_restoreHudBtn->raise();
    }

    updateDocumentPill();
    updateGeometry();
}

void MCanvasOverlay::updateGeometry()
{
    if (m_destroying || !m_mainWindow) {
        return;
    }

    const int w = m_mainWindow->width();
    const int h = m_mainWindow->height();
    const int margin = 12;
    const int gap = 8;

    // 1. Frameless Window Controls always anchor at Top-Right (hidden on Android)
    m_winControlsPill->adjustSize();
#ifdef Q_OS_ANDROID
    m_winControlsPill->setGeometry(w - margin, margin, 0, 0);
#else
    m_winControlsPill->move(qMax(margin, w - m_winControlsPill->width() - margin), margin);
#endif

    // 1b. Floating Studio Recorder Pill anchors cleanly at Top-Center while recording
    if (m_recPill && m_recPill->isVisible()) {
        m_recPill->adjustSize();
        const int rx = qBound(margin, (w - m_recPill->width()) / 2, qMax(margin, w - m_recPill->width() - margin));
        m_recPill->move(rx, margin);
        m_recPill->raise();
    }

    // 2. Bottom Animation Drawer (Timeline & Curves share the exact same resizable height)
    if (m_timelineDrawer->isVisible()) {
        const int minH = 128;
        const int maxH = qMax(minH, int(h * 0.72));
        const int drawerH = qBound(minH, m_timelineDrawerHeight, maxH);
        const int drawerW = qMax(300, w - 2 * margin);
        m_timelineDrawer->setGeometry(margin, h - drawerH - margin, drawerW, drawerH);
        m_timelineDrawer->raise();
    }

    // Effective bottom safe edge automatically lifts right above the Animation Timeline!
    const int bottomEdgeY = effectiveBottomEdgeY();

    // 3. Enforce orientation + continuous border placement with collision avoidance
    const HudBoxId boxOrder[3] = {HudBoxId::MenuBox, HudBoxId::ToolsBox, HudBoxId::SlidersBox};
    QList<QRect> occupiedRects;
    occupiedRects.append(m_winControlsPill->geometry());

    int bottomCenterReservedH = 0;

    for (HudBoxId id : boxOrder) {
        if (m_boxDragging && m_dragBoxId == id) {
            continue;
        }
        QFrame *box = boxWidget(id);
        if (!box) {
            continue;
        }
        const HudDockState st = boxDockState(id);
        applyBoxOrientation(id, isHorizontalEdge(st.edge));
        box->adjustSize();

        QRect r = rectForBorderState(box->size(), st);

        // Nudge cleanly away from any already-placed box or window controls pill
        for (int pass = 0; pass < 4; ++pass) {
            bool moved = false;
            for (const QRect &occ : occupiedRects) {
                if (!r.intersects(occ.adjusted(-gap / 2, -gap / 2, gap / 2, gap / 2))) {
                    continue;
                }
                if (st.edge == HudDockEdge::Top || st.edge == HudDockEdge::Bottom) {
                    // Try shifting horizontally along the border first, else stack inward
                    if (r.center().x() >= occ.center().x() && occ.right() + gap + r.width() <= w - margin) {
                        r.moveLeft(occ.right() + gap);
                    } else if (occ.left() - gap - r.width() >= margin) {
                        r.moveLeft(occ.left() - gap - r.width());
                    } else if (st.edge == HudDockEdge::Top) {
                        r.moveTop(occ.bottom() + gap);
                    } else {
                        r.moveTop(occ.top() - gap - r.height());
                    }
                } else {
                    // Try shifting vertically along the side border first, else stack inward
                    if (r.center().y() >= occ.center().y() && occ.bottom() + gap + r.height() <= bottomEdgeY) {
                        r.moveTop(occ.bottom() + gap);
                    } else if (occ.top() - gap - r.height() >= margin) {
                        r.moveTop(occ.top() - gap - r.height());
                    } else if (st.edge == HudDockEdge::Left) {
                        r.moveLeft(occ.right() + gap);
                    } else {
                        r.moveLeft(occ.left() - gap - r.width());
                    }
                }
                r.moveLeft(qBound(margin, r.left(), qMax(margin, w - margin - r.width())));
                r.moveTop(qBound(margin, r.top(), qMax(margin, bottomEdgeY - r.height())));
                moved = true;
            }
            if (!moved) {
                break;
            }
        }

        box->move(r.topLeft());
        occupiedRects.append(r);

        if (st.edge == HudDockEdge::Bottom && r.left() < w * 2 / 3 && r.right() > w / 3) {
            bottomCenterReservedH = qMax(bottomCenterReservedH, bottomEdgeY - r.top() + gap);
        }
    }

    // 4. Contextual Bottom Pill (lifts cleanly above Animation Timeline AND any bottom-center HUD)
    if (m_bottomPill->isVisible()) {
        m_bottomPill->adjustSize();
        const int ctxY = qMax(margin, bottomEdgeY - bottomCenterReservedH - m_bottomPill->height() - 4);
        m_bottomPill->move((w - m_bottomPill->width()) / 2, ctxY);
    }

    m_restoreHudBtn->move(margin, margin);

    if (m_popover->isVisible()) {
        m_popover->repositionInParent();
    }
    if (m_sketchbookWidget && m_sketchbookWidget->isVisible()) {
        m_sketchbookWidget->setGeometry(0, 0, w, h);
        m_sketchbookWidget->raise();
    }
    if (m_toastHost && m_toastHost->isVisible()) {
        m_toastHost->repositionInParent();
    }
}

void MCanvasOverlay::onActiveViewChanged()
{
    syncChromeState();
    syncBrushAndUndoState();
    updateColorSwatch();
    updateTimelineActiveLayerLabel();
    if (m_minimalMode) {
        QTimer::singleShot(0, this, &MCanvasOverlay::hideLegacyDesktopChrome);
    }
}

void MCanvasOverlay::onActiveToolChanged()
{
    syncBrushAndUndoState();
    updateBottomContextPill();
    updateGeometry();
}

void MCanvasOverlay::onForegroundColorChanged(const KoColor &color)
{
    // Clip Studio behavior: picking any new foreground color automatically exits Transparent Color mode!
    if (m_separateEraserEnabled && !m_switchingBrushEraser && !m_usingSeparateEraser && m_brushTransparentColor) {
        m_brushTransparentColor = false;
        if (m_mainWindow && m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()) {
            m_mainWindow->viewManager()->canvasResourceProvider()->setEraserMode(false);
        }
        syncBrushAndUndoState();
    }
    recordRecentColor(color.toQColor());
    updateColorSwatch();
}

void MCanvasOverlay::onBackgroundColorChanged(const KoColor &)
{
    updateColorSwatch();
}

void MCanvasOverlay::swapPrimarySecondaryColors()
{
    if (!m_mainWindow || !m_mainWindow->viewManager() || !m_mainWindow->viewManager()->canvasResourceProvider()) {
        return;
    }
    auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
    const KoColor fg = rp->fgColor();
    const KoColor bg = rp->bgColor();
    rp->setFGColor(bg);
    rp->setBGColor(fg);
    // Swapping to Secondary color also restores Paint Brush color mode if Transparent Color was active
    if (m_separateEraserEnabled && !m_usingSeparateEraser && m_brushTransparentColor) {
        activatePaintBrushTool(false, false);
    }
    updateColorSwatch();
}

void MCanvasOverlay::recordRecentColor(const QColor &color)
{
    if (!color.isValid()) return;
    const QColor opaque(color.red(), color.green(), color.blue());
    m_recentColors.removeAll(opaque);
    m_recentColors.prepend(opaque);
    while (m_recentColors.size() > 8) {
        m_recentColors.removeLast();
    }
    QStringList hexes;
    for (const QColor &c : m_recentColors) {
        hexes.append(c.name());
    }
    KSharedConfig::openConfig()->group(QStringLiteral("mCanvas")).writeEntry(
        QStringLiteral("RecentColors"), hexes);
}

QWidget *MCanvasOverlay::buildRecentColorsStrip()
{
    auto *wrap = new QWidget();
    auto *vbox = new QVBoxLayout(wrap);
    vbox->setContentsMargins(2, 2, 2, 4);
    vbox->setSpacing(6);

    const QString accentHex = MCanvasTheme::loadConfig().accentColor.name();
    auto makeSwatchBtn = [&](const QColor &c, const QString &tip, QWidget *parent) {
        auto *sw = new QToolButton(parent);
        sw->setFixedSize(22, 22);
        sw->setCursor(Qt::PointingHandCursor);
        sw->setToolTip(tip.isEmpty() ? c.name().toUpper() : tip);
        sw->setStyleSheet(QStringLiteral(
            "QToolButton { background-color: %1; border: 1.5px solid rgba(255,255,255,140); border-radius: 11px; }"
            "QToolButton:hover { border: 2px solid %2; }").arg(c.name(), accentHex));
        connect(sw, &QToolButton::clicked, this, [this, c]() {
            if (!m_mainWindow || !m_mainWindow->viewManager()) return;
            auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
            if (!rp) return;
            rp->setFGColor(KoColor(c, rp->fgColor().colorSpace()));
        });
        return sw;
    };

    // Row 1: Recent Colors + Swap Primary/Secondary
    auto *recentRow = new QHBoxLayout();
    recentRow->setContentsMargins(0, 0, 0, 0);
    recentRow->setSpacing(5);
    auto *lbl = new QLabel(tr("Recent"), wrap);
    lbl->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 11px; font-weight: 600; background: transparent; border: none;"));
    recentRow->addWidget(lbl);
    for (const QColor &c : m_recentColors) {
        recentRow->addWidget(makeSwatchBtn(c, c.name().toUpper(), wrap));
    }
    recentRow->addStretch(1);

    auto *swapBtn = new QToolButton(wrap);
    swapBtn->setText(QStringLiteral("⇄"));
    swapBtn->setToolTip(tr("Swap Primary & Secondary Colors (X)"));
    swapBtn->setCursor(Qt::PointingHandCursor);
    swapBtn->setFixedSize(24, 24);
    swapBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: rgba(255,255,255,14); color: #F2F2F7; border: none; border-radius: 12px; font-size: 12px; font-weight: 700; }"
        "QToolButton:hover { background: %1; color: #FFFFFF; }").arg(accentHex));
    connect(swapBtn, &QToolButton::clicked, this, &MCanvasOverlay::swapPrimarySecondaryColors);
    recentRow->addWidget(swapBtn);
    vbox->addLayout(recentRow);

    // Row 2: Live Color Harmonies (Complementary, Analogous, Triadic, Split-Complementary)
    QColor baseCol(QStringLiteral("#7C5CFF"));
    if (m_mainWindow && m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()) {
        const QColor fg = m_mainWindow->viewManager()->canvasResourceProvider()->fgColor().toQColor();
        if (fg.isValid()) baseCol = fg;
    }
    int h = 0, s = 0, v = 0;
    baseCol.getHsv(&h, &s, &v);
    if (h < 0) h = 0;
    const int safeS = qMax(s, 45);
    const int safeV = qMax(v, 55);
    auto shiftHue = [&](int deg) -> QColor {
        return QColor::fromHsv((h + deg + 360) % 360, safeS, safeV);
    };

    auto *harmRow = new QHBoxLayout();
    harmRow->setContentsMargins(0, 0, 0, 0);
    harmRow->setSpacing(5);
    auto *hLbl = new QLabel(tr("Harmony"), wrap);
    hLbl->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 11px; font-weight: 600; background: transparent; border: none;"));
    harmRow->addWidget(hLbl);
    const QList<QPair<QString, QColor>> harmonies = {
        {tr("Complementary (+180°)"), shiftHue(180)},
        {tr("Analogous (-30°)"),      shiftHue(-30)},
        {tr("Analogous (+30°)"),      shiftHue(30)},
        {tr("Triadic (+120°)"),       shiftHue(120)},
        {tr("Triadic (+240°)"),       shiftHue(240)},
        {tr("Split-Comp (+150°)"),    shiftHue(150)},
        {tr("Split-Comp (+210°)"),    shiftHue(210)},
    };
    for (const auto &hp : harmonies) {
        harmRow->addWidget(makeSwatchBtn(hp.second, QStringLiteral("%1 · %2").arg(hp.first, hp.second.name().toUpper()), wrap));
    }
    harmRow->addStretch(1);
    vbox->addLayout(harmRow);

    // Row 3: Extract 8-Color Palette from Reference Image
    auto *refRow = new QHBoxLayout();
    refRow->setContentsMargins(0, 0, 0, 0);
    refRow->setSpacing(5);
    auto *extractBtn = new QToolButton(wrap);
    extractBtn->setText(tr("Ref Palette"));
    extractBtn->setToolTip(tr("Extract an 8-color harmonious palette from your floating Reference Image"));
    extractBtn->setCursor(Qt::PointingHandCursor);
    extractBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: rgba(255,255,255,14); color: #F2F2F7; border: none; border-radius: 9px; "
        "padding: 3px 8px; font-size: 10px; font-weight: 700; }"
        "QToolButton:hover { background: %1; color: #FFFFFF; }").arg(accentHex));
    connect(extractBtn, &QToolButton::clicked, this, [this]() {
        if (!m_refWidget || !m_refWidget->hasImages()) {
            toggleReferenceWindow();
            MCanvasNotificationManager::instance()->notify(
                tr("Load a Reference Image"),
                tr("Drop or load an image in the Reference Window, then tap Ref Palette again."),
                MCanvasNoticeKind::Info);
            return;
        }
        m_refExtractedPalette = m_refWidget->extractDominantPalette(8);
        if (!m_refExtractedPalette.isEmpty() && m_popover && m_popover->isVisible()) {
            m_popover->setTopAccessoryWidget(buildRecentColorsStrip());
        }
    });
    refRow->addWidget(extractBtn);

    if (m_refExtractedPalette.isEmpty() && m_refWidget && m_refWidget->hasImages()) {
        m_refExtractedPalette = m_refWidget->extractDominantPalette(8);
    }
    for (const QColor &rc : m_refExtractedPalette) {
        refRow->addWidget(makeSwatchBtn(rc, tr("Ref · %1").arg(rc.name().toUpper()), wrap));
    }
    refRow->addStretch(1);
    vbox->addLayout(refRow);

    return wrap;
}

void MCanvasOverlay::togglePinFavoriteBrush(const QString &presetName)
{
    if (presetName.isEmpty()) return;
    if (m_favoriteBrushNames.contains(presetName)) {
        m_favoriteBrushNames.removeAll(presetName);
    } else {
        m_favoriteBrushNames.prepend(presetName);
        while (m_favoriteBrushNames.size() > 6) {
            m_favoriteBrushNames.removeLast();
        }
    }
    KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"))
        .writeEntry(QStringLiteral("FavoriteBrushes"), m_favoriteBrushNames);

    if (m_popover && m_popover->isVisible() &&
        m_popover->activeKey().contains(QStringLiteral("PresetDocker"))) {
        m_popover->setTopAccessoryWidget(buildBrushFavoritesStrip());
    }
}

QWidget *MCanvasOverlay::buildBrushFavoritesStrip()
{
    auto *wrap = new QWidget();
    auto *lay = new QHBoxLayout(wrap);
    lay->setContentsMargins(2, 2, 2, 4);
    lay->setSpacing(5);

    const QString accentHex = MCanvasTheme::loadConfig().accentColor.name();
    QString currentPresetName;
    if (m_mainWindow && m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()) {
        if (KisPaintOpPresetSP cur = m_mainWindow->viewManager()->canvasResourceProvider()->currentPreset()) {
            currentPresetName = cur->name();
        }
    }

    const bool isPinned = !currentPresetName.isEmpty() && m_favoriteBrushNames.contains(currentPresetName);
    auto *pinBtn = new QToolButton(wrap);
    pinBtn->setText(isPinned ? tr("★ Pinned") : tr("☆ Pin"));
    pinBtn->setToolTip(isPinned ? tr("Unpin current brush from Favorites") : tr("Pin current brush to Favorites bar"));
    pinBtn->setCursor(Qt::PointingHandCursor);
    pinBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: %1; color: #FFFFFF; border: none; border-radius: 10px; "
        "padding: 4px 8px; font-size: 10px; font-weight: 700; }"
        "QToolButton:hover { opacity: 0.9; }")
        .arg(isPinned ? accentHex : QStringLiteral("rgba(255,255,255,18)")));
    connect(pinBtn, &QToolButton::clicked, this, [this, currentPresetName]() {
        togglePinFavoriteBrush(currentPresetName);
    });
    lay->addWidget(pinBtn);

    auto *scroll = new QScrollArea(wrap);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setFixedHeight(30);
    scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));

    auto *inner = new QWidget(scroll);
    auto *iLay = new QHBoxLayout(inner);
    iLay->setContentsMargins(0, 0, 0, 0);
    iLay->setSpacing(4);

    if (m_favoriteBrushNames.isEmpty()) {
        auto *hint = new QLabel(tr("Pin your favorite brushes here for 1-tap switching"), inner);
        hint->setStyleSheet(QStringLiteral("color: #8E8E93; font-size: 10px; background: transparent; border: none;"));
        iLay->addWidget(hint);
    } else {
        for (const QString &name : m_favoriteBrushNames) {
            auto *btn = new QToolButton(inner);
            QString shortLbl = name;
            if (shortLbl.length() > 13) shortLbl = shortLbl.left(11) + QStringLiteral("…");
            btn->setText(shortLbl);
            btn->setToolTip(tr("%1 (Right-click to unpin)").arg(name));
            btn->setCursor(Qt::PointingHandCursor);
            btn->setContextMenuPolicy(Qt::CustomContextMenu);
            const bool active = (name == currentPresetName);
            btn->setStyleSheet(QStringLiteral(
                "QToolButton { background: %1; color: #FFFFFF; border: 1px solid %2; border-radius: 9px; "
                "padding: 3px 7px; font-size: 10px; font-weight: 600; }"
                "QToolButton:hover { background: rgba(255,255,255,30); }")
                .arg(active ? accentHex : QStringLiteral("rgba(255,255,255,12)"),
                     active ? accentHex : QStringLiteral("rgba(255,255,255,24)")));
            connect(btn, &QToolButton::clicked, this, [this, name]() {
                if (!m_mainWindow || !m_mainWindow->viewManager()) return;
                if (KisPaintOpPresetSP preset = resolvePresetByName(name, false)) {
                    m_mainWindow->viewManager()->canvasResourceProvider()->setPaintOpPreset(preset);
                    if (m_popover && m_popover->isVisible()) {
                        m_popover->setTopAccessoryWidget(buildBrushFavoritesStrip());
                    }
                }
            });
            connect(btn, &QToolButton::customContextMenuRequested, this, [this, name]() {
                togglePinFavoriteBrush(name);
            });
            iLay->addWidget(btn);
        }
    }
    iLay->addStretch(1);
    scroll->setWidget(inner);
    lay->addWidget(scroll, 1);

    return wrap;
}

void MCanvasOverlay::toggleNavigatorWindow()
{
    if (!m_navWidget || !m_mainWindow) return;
    if (m_navWidget->isVisible()) {
        m_navWidget->hide();
        if (m_navRefreshTimer) m_navRefreshTimer->stop();
        return;
    }
    if (m_navWidget->pos().isNull()) {
        const int x = qMax(16, m_mainWindow->width() - m_navWidget->width() - 80);
        const int y = qMax(78, m_mainWindow->height() - m_navWidget->height() - 96);
        m_navWidget->move(x, y);
    }
    if (m_mainWindow->activeView() && m_mainWindow->activeView()->document()) {
        if (KisImageSP img = m_mainWindow->activeView()->document()->image()) {
            if (img->projection()) {
                const QImage raw = img->projection()->convertToQImage(nullptr, img->bounds());
                if (!raw.isNull()) {
                    m_navWidget->setPreviewImage(raw.scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                }
            }
        }
    }
    m_navWidget->show();
    m_navWidget->raise();
    if (m_navRefreshTimer) m_navRefreshTimer->start();
}

void MCanvasOverlay::openSymmetryGuidesPopover()
{
    if (!m_popover) return;
    auto *panel = new QWidget();
    auto *lay = new QVBoxLayout(panel);
    lay->setContentsMargins(6, 6, 6, 8);
    lay->setSpacing(8);

    auto *hint = new QLabel(tr("1-tap toggles for mirror symmetry, radial multibrush, perspective assistants, and tiling."), panel);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 11px; background: transparent; border: none;"));
    lay->addWidget(hint);

    auto addToggleActionBtn = [&](const QString &label, const QString &actionName) {
        QAction *act = findAction(actionName);
        auto *btn = new QPushButton(label, panel);
        btn->setObjectName(QStringLiteral("mcanvasRowBtn"));
        if (act) {
            btn->setCheckable(act->isCheckable());
            btn->setChecked(act->isChecked());
            connect(btn, &QPushButton::clicked, this, [act, btn]() {
                act->trigger();
                if (act->isCheckable()) btn->setChecked(act->isChecked());
            });
        } else {
            btn->setEnabled(false);
        }
        lay->addWidget(btn);
    };

    addToggleActionBtn(tr("⇄  Mirror X (Horizontal Symmetry)"), QStringLiteral("hmirror_action"));
    addToggleActionBtn(tr("⇅  Mirror Y (Vertical Symmetry)"), QStringLiteral("vmirror_action"));

    auto *radialBtn = new QPushButton(tr("✳  Radial / Multibrush Symmetry Tool"), panel);
    radialBtn->setObjectName(QStringLiteral("mcanvasRowBtn"));
    connect(radialBtn, &QPushButton::clicked, this, [this]() {
        KoToolManager::instance()->switchToolRequested(QStringLiteral("KritaShape/KisToolMultiBrush"));
        closePopover();
    });
    lay->addWidget(radialBtn);

    auto *perspBtn = new QPushButton(tr("📐  Perspective & Drawing Assistants Tool"), panel);
    perspBtn->setObjectName(QStringLiteral("mcanvasRowBtn"));
    connect(perspBtn, &QPushButton::clicked, this, [this]() {
        KoToolManager::instance()->switchToolRequested(QStringLiteral("KisAssistantTool"));
        closePopover();
    });
    lay->addWidget(perspBtn);

    addToggleActionBtn(tr("👁  Show / Hide Painting Assistants"), QStringLiteral("view_toggle_painting_assistants"));
    addToggleActionBtn(tr("▦  Show / Hide Canvas Grid"), QStringLiteral("view_grid"));
    addToggleActionBtn(tr("∞  Wrap-Around Seamless Tile Mode"), QStringLiteral("wrap_around_mode"));
    lay->addStretch(1);

    m_popover->hostCustomWidget(panel, tr("Symmetry & Guides"), QStringLiteral("sheet:symmetry"));
    m_popover->showAnchored(m_leftPill->geometry(), QSize(320, 360), popoverAlignForBox(HudBoxId::MenuBox));
}

void MCanvasOverlay::openQuickAdjustmentsDialog()
{
    closePopover();
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) {
        return;
    }
    KisDocument *doc = m_mainWindow->activeView()->document();
    KisImageSP img = doc->image();
    KisNodeSP activeNode = m_mainWindow->viewManager() ? m_mainWindow->viewManager()->activeNode() : KisNodeSP();
    if (!img || !activeNode) return;

    QDialog dlg(m_mainWindow);
    dlg.setWindowTitle(tr("Quick Adjustments (HSL & Blur)"));
    dlg.setMinimumWidth(420);
    auto *lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(20, 16, 20, 18);
    lay->setSpacing(12);

    auto *info = new QLabel(tr("Apply instant Hue, Saturation, Lightness, or Gaussian Blur as a non-destructive filter layer above \"%1\".").arg(activeNode->name()), &dlg);
    info->setWordWrap(true);
    info->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 12px; background: transparent;"));
    lay->addWidget(info);

    auto makeSliderRow = [&](const QString &title, int minV, int maxV, int defV, const QString &suffix, QSlider **outSlider) {
        auto *row = new QHBoxLayout();
        auto *lbl = new QLabel(title, &dlg);
        lbl->setFixedWidth(92);
        auto *sl = new QSlider(Qt::Horizontal, &dlg);
        sl->setRange(minV, maxV);
        sl->setValue(defV);
        auto *valLbl = new QLabel(QStringLiteral("%1%2").arg(defV).arg(suffix), &dlg);
        valLbl->setFixedWidth(48);
        valLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        connect(sl, &QSlider::valueChanged, valLbl, [valLbl, suffix](int v) {
            valLbl->setText(QStringLiteral("%1%2").arg(v).arg(suffix));
        });
        row->addWidget(lbl);
        row->addWidget(sl, 1);
        row->addWidget(valLbl);
        lay->addLayout(row);
        *outSlider = sl;
    };

    QSlider *hueSl = nullptr;
    QSlider *satSl = nullptr;
    QSlider *ligSl = nullptr;
    QSlider *blurSl = nullptr;
    makeSliderRow(tr("Hue"),        -180, 180, 0, QStringLiteral("°"), &hueSl);
    makeSliderRow(tr("Saturation"), -100, 100, 0, QStringLiteral("%"), &satSl);
    makeSliderRow(tr("Lightness"),  -100, 100, 0, QStringLiteral("%"), &ligSl);
    makeSliderRow(tr("Gauss Blur"),    0,  40, 0, QStringLiteral("px"), &blurSl);

    auto *btnRow = new QHBoxLayout();
    auto *resetBtn = new QPushButton(tr("Reset"), &dlg);
    resetBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(resetBtn, &QPushButton::clicked, &dlg, [&]() {
        hueSl->setValue(0);
        satSl->setValue(0);
        ligSl->setValue(0);
        blurSl->setValue(0);
    });
    auto *cancelBtn = new QPushButton(tr("Cancel"), &dlg);
    cancelBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    auto *applyBtn = new QPushButton(tr("Apply Adjustment"), &dlg);
    applyBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    applyBtn->setDefault(true);
    connect(applyBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnRow->addWidget(resetBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(applyBtn);
    lay->addLayout(btnRow);

    if (dlg.exec() != QDialog::Accepted) return;

    const int hVal = hueSl->value();
    const int sVal = satSl->value();
    const int lVal = ligSl->value();
    const int bVal = blurSl->value();
    int applied = 0;

    if (hVal != 0 || sVal != 0 || lVal != 0) {
        if (KisFilterSP f = KisFilterRegistry::instance()->value(QStringLiteral("hsvadjustment"))) {
            KisFilterConfigurationSP cfg = f->defaultConfiguration(KisGlobalResourcesInterface::instance());
            cfg->setProperty(QStringLiteral("h"), hVal);
            cfg->setProperty(QStringLiteral("s"), sVal);
            cfg->setProperty(QStringLiteral("v"), lVal);
            cfg->setProperty(QStringLiteral("type"), 1); // HSL
            KisAdjustmentLayerSP adj = new KisAdjustmentLayer(img, tr("HSL Adjustment"), cfg, img->globalSelection());
            img->addNode(adj, activeNode->parent() ? activeNode->parent() : img->root(), activeNode);
            ++applied;
        }
    }
    if (bVal > 0) {
        if (KisFilterSP f = KisFilterRegistry::instance()->value(QStringLiteral("gaussian blur"))) {
            KisFilterConfigurationSP cfg = f->defaultConfiguration(KisGlobalResourcesInterface::instance());
            cfg->setProperty(QStringLiteral("horizRadius"), double(bVal));
            cfg->setProperty(QStringLiteral("vertRadius"), double(bVal));
            cfg->setProperty(QStringLiteral("lockAspect"), true);
            KisAdjustmentLayerSP adj = new KisAdjustmentLayer(img, tr("Gaussian Blur (%1px)").arg(bVal), cfg, img->globalSelection());
            img->addNode(adj, activeNode->parent() ? activeNode->parent() : img->root(), activeNode);
            ++applied;
        }
    }
    if (applied > 0) {
        img->refreshGraphAsync();
        doc->setModified(true);
        MCanvasNotificationManager::instance()->notify(
            tr("Adjustments Added"),
            tr("Added %1 non-destructive filter layer(s).").arg(applied),
            MCanvasNoticeKind::Success);
    }
}

void MCanvasOverlay::openColorsPopover()
{
    QDockWidget *dock = findDocker({QStringLiteral("WideGamutColorSelector"),
                                    QStringLiteral("ColorSelectorNg"),
                                    QStringLiteral("SmallColorSelector")});
    if (!dock) return;
    const QString key = QStringLiteral("docker:") + dock->objectName();
    if (m_popover->isVisible() && m_popover->activeKey() == key) {
        closePopover();
        return;
    }
    m_popover->hostDocker(dock, tr("Colors"));
    m_popover->setTopAccessoryWidget(buildRecentColorsStrip());
    m_popover->showAnchored(m_rightPill->geometry(), QSize(364, 515), popoverAlignForBox(HudBoxId::ToolsBox));
    syncBrushAndUndoState();
}

void MCanvasOverlay::toggleReferenceWindow()
{
    if (!m_refWidget || !m_mainWindow) return;
    if (m_refWidget->isVisible()) {
        m_refWidget->hide();
        return;
    }
    if (m_refWidget->pos().isNull()) {
        const int x = qMax(16, m_mainWindow->width() - m_refWidget->width() - 80);
        const int y = 78;
        m_refWidget->move(x, y);
    }
    m_refWidget->show();
    m_refWidget->raise();
}

void MCanvasOverlay::removeValueCheckLayerIfPresent(bool rememberWasActive)
{
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->image()) {
        if (!rememberWasActive) m_valueCheckActive = false;
        return;
    }
    KisImageSP image = m_mainWindow->activeView()->image();
    KisNodeSP root = image->root();
    if (!root) return;
    const QString tag = QStringLiteral("__mCanvas_ValueCheck");
    for (int i = int(root->childCount()) - 1; i >= 0; --i) {
        KisNodeSP ch = root->at(i);
        if (ch && ch->name() == tag) {
            image->removeNode(ch);
        }
    }
    if (!rememberWasActive) {
        m_valueCheckActive = false;
    }
}

void MCanvasOverlay::toggleGrayscaleValueCheck()
{
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->image()) {
        return;
    }
    KisImageSP image = m_mainWindow->activeView()->image();
    KisNodeSP root = image->root();
    if (!root) return;
    const QString tag = QStringLiteral("__mCanvas_ValueCheck");

    bool foundExisting = false;
    for (int i = int(root->childCount()) - 1; i >= 0; --i) {
        KisNodeSP ch = root->at(i);
        if (ch && ch->name() == tag) {
            image->removeNode(ch);
            foundExisting = true;
        }
    }
    if (foundExisting) {
        m_valueCheckActive = false;
        MCanvasNotificationManager::instance()->notify(
            tr("Value Check OFF"), tr("Full color restored."), MCanvasNoticeKind::Info);
        return;
    }

    KisFilterSP desat = KisFilterRegistry::instance()->get(QStringLiteral("desaturate"));
    if (!desat) return;
    KisFilterConfigurationSP kfc = desat->defaultConfiguration(KisGlobalResourcesInterface::instance());
    if (kfc) {
        kfc->setProperty(QStringLiteral("type"), 0); // Lightness / Luminance value check
    }
    KisNodeSP prevActive = m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()
                               ? m_mainWindow->viewManager()->canvasResourceProvider()->currentNode()
                               : KisNodeSP();
    KisAdjustmentLayerSP layer = new KisAdjustmentLayer(image, tag, kfc, KisSelectionSP());
    layer->setUserLocked(true);
    image->addNode(layer, root, root->lastChild());
    if (prevActive && m_mainWindow->viewManager() && m_mainWindow->viewManager()->nodeManager()) {
        m_mainWindow->viewManager()->nodeManager()->slotNonUiActivatedNode(prevActive);
    }
    m_valueCheckActive = true;
    MCanvasNotificationManager::instance()->notify(
        tr("Value Check ON"), tr("Non-destructive grayscale preview (auto-stripped on save)."), MCanvasNoticeKind::Info);
}

void MCanvasOverlay::openRadialMenuAtCursor()
{
    if (!m_radialMenu || !m_mainWindow || !isCanvasVisible()) return;
    closePopover();
    const QPoint local = m_mainWindow->mapFromGlobal(QCursor::pos());
    m_radialMenu->popupAt(local);
}

void MCanvasOverlay::executeRadialAction(const QString &actionId)
{
    if (actionId == QLatin1String("swap_colors")) {
        swapPrimarySecondaryColors();
    } else if (actionId == QLatin1String("mirror_canvas")) {
        if (QAction *a = findAction(QStringLiteral("mirror_canvas"))) a->trigger();
    } else if (actionId == QLatin1String("grayscale_check")) {
        toggleGrayscaleValueCheck();
    } else if (actionId == QLatin1String("clear_layer")) {
        if (QAction *a = findAction(QStringLiteral("clear"))) a->trigger();
    } else if (actionId == QLatin1String("merge_down")) {
        if (QAction *a = findAction(QStringLiteral("merge_layer"))) a->trigger();
    } else if (actionId == QLatin1String("new_layer")) {
        if (QAction *a = findAction(QStringLiteral("add_new_paint_layer"))) a->trigger();
    } else if (actionId == QLatin1String("alpha_lock")) {
        if (QAction *a = findAction(QStringLiteral("toggle_layer_alpha_lock"))) a->trigger();
    } else if (actionId == QLatin1String("reference_window")) {
        toggleReferenceWindow();
    } else if (actionId == QLatin1String("pure_canvas")) {
        setPureCanvasMode(!m_pureCanvasMode);
    } else if (actionId == QLatin1String("toggle_eraser")) {
        if (m_separateEraserEnabled) {
            if (m_usingSeparateEraser) activatePaintBrushTool(false, false);
            else activateSeparateEraserTool(false);
        } else if (m_mainWindow && m_mainWindow->viewManager()) {
            auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
            if (rp) rp->setEraserMode(!rp->eraserMode());
        }
        syncBrushAndUndoState();
    } else if (actionId == QLatin1String("transparent_color")) {
        toggleTransparentColorMode();
    } else if (actionId == QLatin1String("undo")) {
        if (QAction *a = findAction(QStringLiteral("edit_undo"))) a->trigger();
    } else if (actionId == QLatin1String("redo")) {
        if (QAction *a = findAction(QStringLiteral("edit_redo"))) a->trigger();
    } else if (actionId == QLatin1String("save")) {
        performAutoSave(true, true);
    } else if (actionId == QLatin1String("onion_skin")) {
        if (QAction *a = findAction(QStringLiteral("toggle_onion_skin"))) a->trigger();
    }
}

void MCanvasOverlay::applyWorkspacePreset(const QString &presetId)
{
    closePopover();
    if (presetId == QLatin1String("illustration")) {
        setPureCanvasMode(false);
        closeTimelineDrawer();
        setBoxDockState(HudBoxId::MenuBox, {HudDockEdge::Top, 0.0}, true);
        setBoxDockState(HudBoxId::ToolsBox, {HudDockEdge::Right, 0.5}, true);
        setBoxDockState(HudBoxId::SlidersBox, {HudDockEdge::Left, 0.5}, true);
        updateGeometry();
        MCanvasNotificationManager::instance()->notify(
            tr("Illustration Layout"), tr("Tools right, Sliders left, Menu top."), MCanvasNoticeKind::Success);
    } else if (presetId == QLatin1String("animation")) {
        setPureCanvasMode(false);
        setBoxDockState(HudBoxId::MenuBox, {HudDockEdge::Top, 0.0}, true);
        setBoxDockState(HudBoxId::ToolsBox, {HudDockEdge::Top, 1.0}, true);
        setBoxDockState(HudBoxId::SlidersBox, {HudDockEdge::Left, 0.5}, true);
        if (QDockWidget *tl = findDocker({QStringLiteral("TimelineDocker")})) {
            openTimelineInBottomDrawer(tl, false);
        }
        updateGeometry();
        MCanvasNotificationManager::instance()->notify(
            tr("2D Animation Layout"), tr("Bottom timeline ready with keyframe controls."), MCanvasNoticeKind::Success);
    } else if (presetId == QLatin1String("lefthanded")) {
        setPureCanvasMode(false);
        setBoxDockState(HudBoxId::MenuBox, {HudDockEdge::Top, 0.0}, true);
        setBoxDockState(HudBoxId::ToolsBox, {HudDockEdge::Left, 0.5}, true);
        setBoxDockState(HudBoxId::SlidersBox, {HudDockEdge::Right, 0.5}, true);
        updateGeometry();
        MCanvasNotificationManager::instance()->notify(
            tr("Left-Handed Layout"), tr("Sliders right, Brush & Colors left."), MCanvasNoticeKind::Success);
    } else if (presetId == QLatin1String("minimal")) {
        setPureCanvasMode(true);
        MCanvasNotificationManager::instance()->notify(
            tr("Minimal Focus"), tr("Pure canvas active — tap top-left or 4-finger tap to restore."), MCanvasNoticeKind::Info);
    }
}

void MCanvasOverlay::openTimelineAudioMenu()
{
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) return;
    KisDocument *doc = m_mainWindow->activeView()->document();

    QMenu menu(m_mainWindow);
    QAction *loadAct = menu.addAction(tr("Load Audio Track (.wav / .mp3 / .ogg)…"));
    connect(loadAct, &QAction::triggered, this, [this, doc]() {
        const QString p = QFileDialog::getOpenFileName(
            m_mainWindow, tr("Choose Lip-Sync Audio Track"),
            QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
            tr("Audio Files (*.wav *.mp3 *.ogg *.flac *.m4a)"));
        if (p.isEmpty()) return;
        QVector<QFileInfo> tracks;
        tracks.append(QFileInfo(p));
        doc->setAudioTracks(tracks);
        refreshTimelineAudioWaveform();
        MCanvasNotificationManager::instance()->notify(
            tr("Audio Track Loaded"), QFileInfo(p).fileName(), MCanvasNoticeKind::Success);
    });

    const bool hasAudio = !doc->getAudioTracks().isEmpty();
    QAction *clearAct = menu.addAction(tr("Remove Audio Track"));
    clearAct->setEnabled(hasAudio);
    connect(clearAct, &QAction::triggered, this, [this, doc]() {
        doc->setAudioTracks(QVector<QFileInfo>());
        refreshTimelineAudioWaveform();
    });

    if (m_audioTrackBtn) {
        menu.exec(m_audioTrackBtn->mapToGlobal(QPoint(0, -menu.sizeHint().height() - 6)));
    } else {
        menu.exec(QCursor::pos());
    }
}

void MCanvasOverlay::refreshTimelineAudioWaveform()
{
    m_audioWavePeaks.clear();
    m_audioWaveTrackName.clear();
    if (!m_audioWaveStrip || !m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) {
        if (m_audioWaveStrip) m_audioWaveStrip->hide();
        return;
    }
    const QVector<QFileInfo> tracks = m_mainWindow->activeView()->document()->getAudioTracks();
    if (tracks.isEmpty() || !tracks.first().exists()) {
        m_audioWaveStrip->hide();
        return;
    }

    const QString path = tracks.first().absoluteFilePath();
    m_audioWaveTrackName = tracks.first().fileName();
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (!ffmpeg.isEmpty()) {
        QProcess proc;
        proc.start(ffmpeg, {
            QStringLiteral("-v"), QStringLiteral("quiet"),
            QStringLiteral("-i"), path,
            QStringLiteral("-ac"), QStringLiteral("1"),
            QStringLiteral("-ar"), QStringLiteral("800"),
            QStringLiteral("-f"), QStringLiteral("u8"),
            QStringLiteral("pipe:1")
        });
        if (proc.waitForFinished(8000)) {
            const QByteArray raw = proc.readAllStandardOutput();
            constexpr int kBars = 140;
            if (raw.size() >= kBars) {
                m_audioWavePeaks.reserve(kBars);
                const int chunk = raw.size() / kBars;
                for (int b = 0; b < kBars; ++b) {
                    int maxAmp = 0;
                    const int start = b * chunk;
                    const int end = qMin(raw.size(), start + chunk);
                    for (int i = start; i < end; ++i) {
                        const int amp = qAbs(int(static_cast<unsigned char>(raw[i])) - 128);
                        if (amp > maxAmp) maxAmp = amp;
                    }
                    m_audioWavePeaks.append(qBound(0.06, qreal(maxAmp) / 118.0, 1.0));
                }
            }
        }
    }
    m_audioWaveStrip->show();
    m_audioWaveStrip->update();
}

void MCanvasOverlay::openOnionSkinMenu()
{
    if (!m_onionSkinBtn) return;
    QMenu menu(m_mainWindow);
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background-color: #18181F; color: #F2F2F7; border: 1px solid rgba(255,255,255,35); border-radius: 12px; padding: 6px; }"));

    QAction *toggleAct = menu.addAction(tr("Toggle Onion Skin on Active Layer"));
    connect(toggleAct, &QAction::triggered, this, [this]() {
        if (QAction *a = findAction(QStringLiteral("toggle_onion_skin"))) a->trigger();
    });
    menu.addSeparator();

    KisImageConfig imgCfg(true);
    const int curCount = qBound(1, imgCfg.numberOfOnionSkins(), 6);
    const int curTint = qBound(0, imgCfg.onionSkinTintFactor(), 100);

    auto *panel = new QWidget(&menu);
    auto *pLay = new QVBoxLayout(panel);
    pLay->setContentsMargins(10, 6, 10, 8);
    pLay->setSpacing(6);

    auto *cntRow = new QHBoxLayout();
    auto *cntLbl = new QLabel(tr("Past / Future Frames: %1").arg(curCount), panel);
    cntLbl->setStyleSheet(QStringLiteral("color: #F2F2F7; font-size: 11px; font-weight: 600; background: transparent;"));
    cntRow->addWidget(cntLbl);
    pLay->addLayout(cntRow);

    auto *cntSlider = new QSlider(Qt::Horizontal, panel);
    cntSlider->setRange(1, 6);
    cntSlider->setValue(curCount);
    cntSlider->setFixedWidth(200);
    connect(cntSlider, &QSlider::valueChanged, this, [cntLbl](int val) {
        cntLbl->setText(QObject::tr("Past / Future Frames: %1").arg(val));
        KisImageConfig cfg(false);
        cfg.setNumberOfOnionSkins(val);
        KisOnionSkinCompositor::instance()->configChanged();
    });
    pLay->addWidget(cntSlider);

    auto *tintLbl = new QLabel(tr("Tint Strength: %1%").arg(curTint), panel);
    tintLbl->setStyleSheet(QStringLiteral("color: #F2F2F7; font-size: 11px; font-weight: 600; background: transparent;"));
    pLay->addWidget(tintLbl);

    auto *tintSlider = new QSlider(Qt::Horizontal, panel);
    tintSlider->setRange(0, 100);
    tintSlider->setValue(curTint);
    tintSlider->setFixedWidth(200);
    connect(tintSlider, &QSlider::valueChanged, this, [tintLbl](int val) {
        tintLbl->setText(QObject::tr("Tint Strength: %1%").arg(val));
        KisImageConfig cfg(false);
        cfg.setOnionSkinTintFactor(val);
        KisOnionSkinCompositor::instance()->configChanged();
    });
    pLay->addWidget(tintSlider);

    auto *wa = new QWidgetAction(&menu);
    wa->setDefaultWidget(panel);
    menu.addAction(wa);

    menu.exec(m_onionSkinBtn->mapToGlobal(QPoint(0, -menu.sizeHint().height() - 4)));
}

QString MCanvasOverlay::recordingsRootDir() const
{
    const QString customSync = MCanvasTheme::loadConfig().customSyncFolder.trimmed();
    QDir recDir;
    if (!customSync.isEmpty()) {
        recDir = QDir(QDir(customSync).filePath(QStringLiteral("Recordings")));
    } else {
#ifdef Q_OS_ANDROID
        QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (base.isEmpty()) base = QDir::homePath();
        recDir = QDir(base + QStringLiteral("/recordings"));
#else
        QString base = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        if (base.isEmpty()) base = QDir::homePath();
        recDir = QDir(base + QStringLiteral("/mCanvas/Recordings"));
#endif
    }
    if (!recDir.exists()) {
        recDir.mkpath(QStringLiteral("."));
    }
    return recDir.absolutePath();
}

void MCanvasOverlay::buildRecorderHudPill()
{
    m_recPill = new QFrame(m_mainWindow);
    m_recPill->setObjectName(QStringLiteral("mcanvasHudPill"));
    m_recPill->setStyleSheet(QStringLiteral(
        "QFrame#mcanvasHudPill { background-color: rgba(24, 18, 22, 236); "
        "border: 1px solid rgba(239, 68, 68, 160); border-radius: 18px; }"));
    auto *lay = new QHBoxLayout(m_recPill);
    lay->setContentsMargins(12, 6, 8, 6);
    lay->setSpacing(8);
    lay->setSizeConstraint(QLayout::SetFixedSize);

    m_recDot = new QLabel(m_recPill);
    m_recDot->setFixedSize(10, 10);
    m_recDot->setStyleSheet(QStringLiteral("background-color: #EF4444; border-radius: 5px; border: none;"));
    lay->addWidget(m_recDot);

    m_recStatusLbl = new QLabel(tr("REC 00:00"), m_recPill);
    m_recStatusLbl->setStyleSheet(QStringLiteral(
        "color: #FFFFFF; font-size: 12px; font-weight: 700; background: transparent; border: none;"));
    lay->addWidget(m_recStatusLbl);

    m_recPauseBtn = new QToolButton(m_recPill);
    m_recPauseBtn->setText(QStringLiteral("⏸"));
    m_recPauseBtn->setToolTip(tr("Pause / Resume Recording"));
    m_recPauseBtn->setFixedSize(26, 26);
    m_recPauseBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: rgba(255,255,255,22); color: #FFFFFF; border: none; border-radius: 13px; font-size: 12px; }"
        "QToolButton:hover { background: rgba(255,255,255,44); }"));
    connect(m_recPauseBtn, &QToolButton::clicked, this, &MCanvasOverlay::togglePauseStudioRecording);
    lay->addWidget(m_recPauseBtn);

    m_recStopBtn = new QToolButton(m_recPill);
    m_recStopBtn->setText(QStringLiteral("■"));
    m_recStopBtn->setToolTip(tr("Stop Recording & Export MP4"));
    m_recStopBtn->setFixedSize(26, 26);
    m_recStopBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: #EF4444; color: #FFFFFF; border: none; border-radius: 13px; font-size: 12px; }"
        "QToolButton:hover { background: #DC2626; }"));
    connect(m_recStopBtn, &QToolButton::clicked, this, &MCanvasOverlay::stopStudioRecording);
    lay->addWidget(m_recStopBtn);

    m_recPill->hide();

    m_recTimer = new QTimer(this);
    connect(m_recTimer, &QTimer::timeout, this, &MCanvasOverlay::captureStudioRecordingFrame);
}

void MCanvasOverlay::startStudioRecording(bool liveScreenMode)
{
    if (m_recActive) {
        MCanvasNotificationManager::instance()->notify(
            tr("Already Recording"),
            tr("Stop the current recording first using the red pill at top-center."),
            MCanvasNoticeKind::Info);
        return;
    }
    if (!liveScreenMode && (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->document())) {
        MCanvasNotificationManager::instance()->notify(
            tr("Open a Canvas First"),
            tr("Open or create a canvas to record a clean canvas timelapse, or choose Live Screen Recording."),
            MCanvasNoticeKind::Warning);
        return;
    }

    QString prefix = liveScreenMode ? QStringLiteral("Screen") : QStringLiteral("Timelapse");
    if (!liveScreenMode && m_mainWindow->activeView() && m_mainWindow->activeView()->document()) {
        const QString stem = sanitizeFileName(m_mainWindow->activeView()->document()->caption());
        if (!stem.isEmpty()) prefix = stem;
    }
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    m_recSessionDir = QDir(recordingsRootDir()).filePath(QStringLiteral("%1_%2").arg(prefix, stamp));
    QDir().mkpath(m_recSessionDir);

    m_recActive = true;
    m_recPaused = false;
    m_recLiveScreenMode = liveScreenMode;
    m_recPulseOn = true;
    m_recCaptureInFlight = false;
    m_recFrameCount = 0;
    m_recTickCounter = 0;
    m_recAccumulatedMs = 0;
    m_recLastUndoCount = -1;
    m_recLastFrameHash.clear();
    m_recElapsed.start();

    if (m_recPauseBtn) m_recPauseBtn->setText(QStringLiteral("⏸"));
    if (m_recStatusLbl) {
        m_recStatusLbl->setText(liveScreenMode ? tr("SCREEN  00:00") : tr("TIMELAPSE  00:00  (0f)"));
    }
    if (m_recPill) {
        m_recPill->show();
        m_recPill->raise();
    }
    updateGeometry();

    // Screen mode captures at ~12 fps (83ms); Canvas Timelapse polls at 250ms and captures every visual change even mid-stroke!
    m_recTimer->start(liveScreenMode ? 83 : 250);
    // Capture initial frame 0 right away!
    captureStudioRecordingFrame();

    MCanvasNotificationManager::instance()->notify(
        liveScreenMode ? tr("Live Screen Recording Started") : tr("Canvas Timelapse Started"),
        liveScreenMode ? tr("Recording mCanvas window in real time. Tap ■ at top-center to export MP4.")
                       : tr("Recording clean canvas strokes (no UI clutter). Tap ■ at top-center to export MP4."),
        MCanvasNoticeKind::Success);
}

void MCanvasOverlay::togglePauseStudioRecording()
{
    if (!m_recActive) return;
    m_recPaused = !m_recPaused;
    if (m_recPaused) {
        m_recAccumulatedMs += m_recElapsed.elapsed();
        if (m_recPauseBtn) m_recPauseBtn->setText(QStringLiteral("▶"));
        if (m_recDot) m_recDot->setStyleSheet(QStringLiteral("background-color: #F59E0B; border-radius: 5px; border: none;"));
    } else {
        m_recElapsed.restart();
        if (m_recPauseBtn) m_recPauseBtn->setText(QStringLiteral("⏸"));
        if (m_recDot) m_recDot->setStyleSheet(QStringLiteral("background-color: #EF4444; border-radius: 5px; border: none;"));
    }
}

void MCanvasOverlay::stopStudioRecording()
{
    if (!m_recActive) return;

    m_recTimer->stop();
    const bool wasLive = m_recLiveScreenMode;
    const bool wasPaused = m_recPaused;
    m_recActive = false;
    m_recPaused = false;
    if (m_recPill) m_recPill->hide();

    // Wait briefly for any in-flight background JPEG write to settle, then grab one crisp final frame
    if (m_recCaptureInFlight) {
        QThreadPool::globalInstance()->waitForDone(2000);
        m_recCaptureInFlight = false;
    }
    if (!wasLive && !wasPaused && m_mainWindow && m_mainWindow->activeView() && m_mainWindow->activeView()->document()) {
        if (KisImageSP img = m_mainWindow->activeView()->document()->image()) {
            if (KisPaintDeviceSP proj = img->projection()) {
                const QRect b = img->bounds();
                QSize sz = b.size();
                if (sz.width() > 1920 || sz.height() > 1920) sz.scale(1920, 1920, Qt::KeepAspectRatio);
                if (!sz.isEmpty()) {
                    QImage raw = proj->createThumbnailUncached(sz.width(), sz.height(), b);
                    if (!raw.isNull()) {
                        QImage outImg = raw;
                        if (raw.hasAlphaChannel()) {
                            outImg = QImage(raw.size(), QImage::Format_RGB32);
                            outImg.fill(Qt::white);
                            QPainter fp(&outImg);
                            fp.drawImage(0, 0, raw);
                        }
                        const QString fname = QStringLiteral("frame_%1.jpg").arg(m_recFrameCount, 6, 10, QLatin1Char('0'));
                        if (outImg.save(QDir(m_recSessionDir).filePath(fname), "JPEG", 90)) {
                            ++m_recFrameCount;
                        }
                    }
                }
            }
        }
    }

    const QString finishedDir = m_recSessionDir;
    const int frames = m_recFrameCount;
    if (frames <= 0) {
        MCanvasNotificationManager::instance()->notify(
            tr("Recording Stopped"), tr("No frames were captured."), MCanvasNoticeKind::Info);
        return;
    }
    exportSocialTimelapse(finishedDir);
}

namespace {
class MCanvasRecCaptureTask : public QRunnable
{
public:
    std::function<void()> fn;
    explicit MCanvasRecCaptureTask(std::function<void()> f) : fn(std::move(f))
    {
        setAutoDelete(true);
    }
    void run() override
    {
        if (fn) fn();
    }
};
} // namespace

void MCanvasOverlay::captureStudioRecordingFrame()
{
    if (!m_recActive || !m_mainWindow) return;

    ++m_recTickCounter;
    const qint64 elapsedMs = m_recAccumulatedMs + (m_recPaused ? 0 : m_recElapsed.elapsed());
    const int totalSec = int(elapsedMs / 1000);
    const int mm = totalSec / 60;
    const int ss = totalSec % 60;

    // Gentle 1Hz red dot pulse
    const int pulseMod = m_recLiveScreenMode ? 6 : 2;
    if (!m_recPaused && (m_recTickCounter % pulseMod == 0)) {
        m_recPulseOn = !m_recPulseOn;
        if (m_recDot) {
            m_recDot->setStyleSheet(QStringLiteral("background-color: %1; border-radius: 5px; border: none;")
                .arg(m_recPulseOn ? QStringLiteral("#EF4444") : QStringLiteral("#7F1D1D")));
        }
    }
    if (m_recStatusLbl) {
        const QString timeStr = QStringLiteral("%1:%2").arg(mm, 2, 10, QLatin1Char('0')).arg(ss, 2, 10, QLatin1Char('0'));
        m_recStatusLbl->setText(m_recPaused
            ? tr("PAUSED  %1  (%2f)").arg(timeStr).arg(m_recFrameCount)
            : (m_recLiveScreenMode
                   ? tr("SCREEN  %1").arg(timeStr)
                   : tr("TIMELAPSE  %1  (%2f)").arg(timeStr).arg(m_recFrameCount)));
    }
    if (m_recPaused || m_recCaptureInFlight) return;

    const QString sessionDir = m_recSessionDir;
    const int frameIdx = m_recFrameCount;
    const QByteArray prevHash = m_recLastFrameHash;
    QPointer<MCanvasOverlay> self(this);

    if (m_recLiveScreenMode) {
        const QPixmap pm = m_mainWindow->grab();
        if (pm.isNull()) return;
        QImage grabbed = pm.toImage();
        m_recCaptureInFlight = true;
        QThreadPool::globalInstance()->start(new MCanvasRecCaptureTask([self, grabbed, sessionDir, frameIdx]() mutable {
            if (grabbed.width() > 1920 || grabbed.height() > 1080) {
                grabbed = grabbed.scaled(1920, 1080, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            }
            const QString fname = QStringLiteral("frame_%1.jpg").arg(frameIdx, 6, 10, QLatin1Char('0'));
            const bool saved = grabbed.save(QDir(sessionDir).filePath(fname), "JPEG", 88);
            QMetaObject::invokeMethod(self.data(), [self, saved]() {
                if (!self) return;
                if (saved) ++self->m_recFrameCount;
                self->m_recCaptureInFlight = false;
            }, Qt::QueuedConnection);
        }));
        return;
    }

    // Canvas Timelapse mode: zero-lock background tile snapshot!
    // Never calls immediateLockForReadOnly() / requestStrokeEnd(), so brush strokes stay 100% uninterrupted
    // and Krita's "Waiting for image operation to complete..." modal never pops up.
    if (!m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) return;
    KisDocument *doc = m_mainWindow->activeView()->document();
    KisImageSP img = doc->image();
    if (!img || !img->projection()) return;

    KisPaintDeviceSP proj = img->projection();
    const QRect imgBounds = img->bounds();
    QSize targetSz = imgBounds.size();
    if (targetSz.width() > 1920 || targetSz.height() > 1920) {
        targetSz.scale(1920, 1920, Qt::KeepAspectRatio);
    }
    if (targetSz.isEmpty()) return;

    m_recCaptureInFlight = true;
    QThreadPool::globalInstance()->start(new MCanvasRecCaptureTask(
        [self, proj, imgBounds, targetSz, sessionDir, frameIdx, prevHash]() mutable {
            QImage raw = proj->createThumbnailUncached(targetSz.width(), targetSz.height(), imgBounds);
            bool saved = false;
            QByteArray newHash = prevHash;
            if (!raw.isNull()) {
                const QImage thumb = raw.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::FastTransformation)
                                         .convertToFormat(QImage::Format_RGB32);
                const QByteArray hash = QCryptographicHash::hash(
                    QByteArray(reinterpret_cast<const char *>(thumb.constBits()), thumb.sizeInBytes()),
                    QCryptographicHash::Md5);
                if (hash != prevHash || frameIdx == 0) {
                    newHash = hash;
                    QImage outImg = raw;
                    if (raw.hasAlphaChannel()) {
                        outImg = QImage(raw.size(), QImage::Format_RGB32);
                        outImg.fill(Qt::white);
                        QPainter fp(&outImg);
                        fp.drawImage(0, 0, raw);
                    }
                    const QString fname = QStringLiteral("frame_%1.jpg").arg(frameIdx, 6, 10, QLatin1Char('0'));
                    saved = outImg.save(QDir(sessionDir).filePath(fname), "JPEG", 90);
                }
            }
            QMetaObject::invokeMethod(self.data(), [self, saved, newHash]() {
                if (!self) return;
                if (saved) {
                    self->m_recLastFrameHash = newHash;
                    ++self->m_recFrameCount;
                }
                self->m_recCaptureInFlight = false;
            }, Qt::QueuedConnection);
        }));
}

void MCanvasOverlay::exportSocialTimelapse(const QString &preselectedDir)
{
    closePopover();

    // If user clicked "Export Recorded Timelapse" while still recording, stop & flush cleanly first!
    if (m_recActive) {
        stopStudioRecording();
        return;
    }
    const QString effectivePreselected = preselectedDir.trimmed();

    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty()) {
        MCanvasNotificationManager::instance()->notify(
            tr("FFmpeg Not Found"),
            tr("Install ffmpeg on your system PATH to export recorded timelapses & screen videos."),
            MCanvasNoticeKind::Warning);
        return;
    }

    const QStringList imgFilters = {
        QStringLiteral("*.jpg"), QStringLiteral("*.JPG"),
        QStringLiteral("*.jpeg"), QStringLiteral("*.JPEG"),
        QStringLiteral("*.png"), QStringLiteral("*.PNG"),
        QStringLiteral("*.webp"), QStringLiteral("*.WEBP")
    };

    // Helper: resolve either a folder directly containing frames OR a parent folder (e.g. ~/Pictures/mCanvas/Recordings)
    // to its newest session subfolder containing frames!
    auto resolveFramesDir = [&](const QString &rawDir, QStringList *outFrames) -> QString {
        if (outFrames) outFrames->clear();
        const QString clean = rawDir.trimmed();
        if (clean.isEmpty()) return QString();
        QDir d(clean);
        if (!d.exists()) return QString();
        QStringList direct = d.entryList(imgFilters, QDir::Files, QDir::Name);
        if (!direct.isEmpty()) {
            if (outFrames) *outFrames = direct;
            return d.absolutePath();
        }
        // Check newest child subfolder that holds image frames (so picking the root Recordings folder still works!)
        const QFileInfoList subs = d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
        for (const QFileInfo &sd : subs) {
            QDir subDir(sd.absoluteFilePath());
            QStringList subFrames = subDir.entryList(imgFilters, QDir::Files, QDir::Name);
            if (!subFrames.isEmpty()) {
                if (outFrames) *outFrames = subFrames;
                return subDir.absolutePath();
            }
        }
        return QString();
    };

    // Collect all recording sessions across mCanvas Recordings, Krita Recorder config, and legacy ~/KritaRecorder
    struct RecSessionInfo {
        QString dirPath;
        QString label;
        int frameCount {0};
        QDateTime mtime;
    };
    QList<RecSessionInfo> sessions;
    QSet<QString> seenDirs;

    auto addSessionIfValid = [&](const QString &dirPath) {
        if (dirPath.isEmpty()) return;
        QDir d(dirPath);
        if (!d.exists()) return;
        const QString abs = d.absolutePath();
        if (seenDirs.contains(abs)) return;
        const QStringList fl = d.entryList(imgFilters, QDir::Files, QDir::Name);
        if (fl.isEmpty()) return;
        seenDirs.insert(abs);
        const QFileInfo fi(abs);
        RecSessionInfo info;
        info.dirPath = abs;
        info.frameCount = fl.size();
        info.mtime = fi.lastModified();
        info.label = QStringLiteral("%1  (%2 frames · %3)")
                         .arg(fi.fileName())
                         .arg(fl.size())
                         .arg(info.mtime.toString(QStringLiteral("MMM d, HH:mm")));
        sessions.append(info);
    };

    if (!effectivePreselected.isEmpty()) {
        QStringList preFrames;
        const QString resolved = resolveFramesDir(effectivePreselected, &preFrames);
        if (!resolved.isEmpty()) {
            addSessionIfValid(resolved);
        }
    }

    QStringList searchRoots;
    searchRoots.append(recordingsRootDir());
    KConfigGroup recCfg = KSharedConfig::openConfig()->group(QString());
    const QString kritaRecDir = recCfg.readEntry(QStringLiteral("recorder/snapshotdirectory"), QString());
    if (!kritaRecDir.isEmpty()) searchRoots.append(kritaRecDir);
    searchRoots.append(QDir::home().filePath(QStringLiteral("KritaRecorder")));

    for (const QString &rootPath : searchRoots) {
        QDir baseDir(rootPath);
        if (!baseDir.exists()) continue;
        addSessionIfValid(baseDir.absolutePath());
        const QFileInfoList subdirs = baseDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
        for (const QFileInfo &sd : subdirs) {
            addSessionIfValid(sd.absoluteFilePath());
        }
    }

    std::sort(sessions.begin(), sessions.end(), [&](const RecSessionInfo &a, const RecSessionInfo &b) {
        if (!effectivePreselected.isEmpty()) {
            if (a.dirPath == effectivePreselected) return true;
            if (b.dirPath == effectivePreselected) return false;
        }
        return a.mtime > b.mtime;
    });

    QString activeSourceDir = !sessions.isEmpty() ? sessions.first().dirPath : effectivePreselected;

    QDialog dlg(m_mainWindow);
    dlg.setWindowTitle(tr("Export Recording / Social Timelapse"));
    dlg.setMinimumWidth(540);
    auto *vLay = new QVBoxLayout(&dlg);
    vLay->setContentsMargins(20, 16, 20, 18);
    vLay->setSpacing(12);

    auto *hint = new QLabel(tr("Choose a recorded session, pick your destination folder & filename, and export a crisp MP4."), &dlg);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 12px; background: transparent;"));
    vLay->addWidget(hint);

    // 1. Source Recording Session picker (+ optional Load Other Folder for external frames)
    auto *sessRow = new QHBoxLayout();
    auto *sessLbl = new QLabel(tr("Recording:"), &dlg);
    sessLbl->setMinimumWidth(92);
    sessRow->addWidget(sessLbl);
    auto *sessionCombo = new QComboBox(&dlg);
    for (const RecSessionInfo &s : sessions) {
        sessionCombo->addItem(s.label, s.dirPath);
    }
    if (sessions.isEmpty()) {
        sessionCombo->addItem(tr("No recordings found yet"), QString());
    }
    auto *loadOtherBtn = new QPushButton(tr("Other…"), &dlg);
    loadOtherBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    loadOtherBtn->setToolTip(tr("Load recorded frames from a custom folder"));
    sessRow->addWidget(sessionCombo, 1);
    sessRow->addWidget(loadOtherBtn);
    vLay->addLayout(sessRow);

    auto *frameStatusLbl = new QLabel(&dlg);
    frameStatusLbl->setWordWrap(true);
    vLay->addWidget(frameStatusLbl);

    // 2. Output Save Location (Folder + Browse) and File Name
    KConfigGroup expCfg = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    QString defaultOutDir = expCfg.readEntry(QStringLiteral("LastTimelapseExportDir"), QString()).trimmed();
    if (defaultOutDir.isEmpty() || !QDir(defaultOutDir).exists()) {
        defaultOutDir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
        if (defaultOutDir.isEmpty()) defaultOutDir = QDir::homePath();
    }
    const QString defaultFileName = QStringLiteral("mCanvas_%1_%2.mp4")
        .arg(m_recLiveScreenMode ? QStringLiteral("Screen") : QStringLiteral("Timelapse"))
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));

    auto *outDirRow = new QHBoxLayout();
    auto *outDirLbl = new QLabel(tr("Save To:"), &dlg);
    outDirLbl->setMinimumWidth(92);
    outDirRow->addWidget(outDirLbl);
    auto *outDirEdit = new QLineEdit(defaultOutDir, &dlg);
    outDirEdit->setPlaceholderText(tr("Destination folder for exported MP4…"));
    auto *browseOutBtn = new QPushButton(tr("Browse…"), &dlg);
    browseOutBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    outDirRow->addWidget(outDirEdit, 1);
    outDirRow->addWidget(browseOutBtn);
    vLay->addLayout(outDirRow);

    auto *fileRow = new QHBoxLayout();
    auto *fileLbl = new QLabel(tr("File Name:"), &dlg);
    fileLbl->setMinimumWidth(92);
    fileRow->addWidget(fileLbl);
    auto *fileNameEdit = new QLineEdit(defaultFileName, &dlg);
    fileNameEdit->setPlaceholderText(tr("Output video name (.mp4)"));
    fileRow->addWidget(fileNameEdit, 1);
    vLay->addLayout(fileRow);

    // 3. Aspect Ratio — Native Size is DEFAULT!
    auto *aspectRow = new QHBoxLayout();
    auto *aspectLbl = new QLabel(tr("Size / Aspect:"), &dlg);
    aspectLbl->setMinimumWidth(92);
    aspectRow->addWidget(aspectLbl);
    auto *aspectCombo = new QComboBox(&dlg);
    aspectCombo->addItem(tr("Native Size (Keep Original Proportions)"), QSize(0, 0));
    aspectCombo->addItem(tr("9:16 Vertical — Reels / TikTok / Shorts (1080×1920)"), QSize(1080, 1920));
    aspectCombo->addItem(tr("16:9 Landscape — YouTube / X (1920×1080)"), QSize(1920, 1080));
    aspectCombo->addItem(tr("1:1 Square — Instagram Feed (1080×1080)"), QSize(1080, 1080));
    aspectCombo->setCurrentIndex(0);
    aspectRow->addWidget(aspectCombo, 1);
    vLay->addLayout(aspectRow);

    auto *fpsRow = new QHBoxLayout();
    auto *fpsLbl = new QLabel(tr("Frame Rate:"), &dlg);
    fpsLbl->setMinimumWidth(92);
    fpsRow->addWidget(fpsLbl);
    auto *fpsCombo = new QComboBox(&dlg);
    fpsCombo->addItem(tr("6 fps (Slow / Short Sketch)"), 6);
    fpsCombo->addItem(tr("12 fps (Live Screen / Relaxed)"), 12);
    fpsCombo->addItem(tr("15 fps (Smooth Timelapse)"), 15);
    fpsCombo->addItem(tr("24 fps (Cinema)"), 24);
    fpsCombo->addItem(tr("30 fps (Standard Social)"), 30);
    fpsCombo->addItem(tr("60 fps (Ultra Fast)"), 60);
    const int initialFrames = !sessions.isEmpty() ? sessions.first().frameCount : 0;
    if (m_recLiveScreenMode) {
        fpsCombo->setCurrentIndex(1); // 12 fps
    } else if (initialFrames > 0 && initialFrames < 18) {
        fpsCombo->setCurrentIndex(0); // 6 fps so short sketches play clearly!
    } else if (initialFrames > 0 && initialFrames < 60) {
        fpsCombo->setCurrentIndex(2); // 15 fps
    } else {
        fpsCombo->setCurrentIndex(4); // 30 fps
    }
    fpsRow->addWidget(fpsCombo, 1);
    vLay->addLayout(fpsRow);

    auto *holdRow = new QHBoxLayout();
    auto *holdLbl = new QLabel(tr("Hold Final:"), &dlg);
    holdLbl->setMinimumWidth(92);
    holdRow->addWidget(holdLbl);
    auto *holdCombo = new QComboBox(&dlg);
    holdCombo->addItem(tr("No Hold (0s)"), 0.0);
    holdCombo->addItem(tr("1.5 seconds"), 1.5);
    holdCombo->addItem(tr("3.0 seconds (Recommended for Social)"), 3.0);
    holdCombo->setCurrentIndex(m_recLiveScreenMode ? 0 : 1);
    holdRow->addWidget(holdCombo, 1);
    vLay->addLayout(holdRow);

    auto *btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    auto *cancelBtn = new QPushButton(tr("Cancel"), &dlg);
    cancelBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    auto *exportBtn = new QPushButton(tr("Export MP4"), &dlg);
    exportBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(exportBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(exportBtn);
    vLay->addLayout(btnRow);

    auto refreshStatus = [&]() {
        QStringList found;
        const QString resolved = resolveFramesDir(activeSourceDir, &found);
        const bool hasDest = !outDirEdit->text().trimmed().isEmpty();
        if (!resolved.isEmpty() && !found.isEmpty()) {
            frameStatusLbl->setStyleSheet(QStringLiteral("color: #34D399; font-size: 12px; font-weight: 600; background: transparent;"));
            frameStatusLbl->setText(tr("✓ Ready: %1 recorded frames").arg(found.size()));
            exportBtn->setEnabled(hasDest);
        } else {
            frameStatusLbl->setStyleSheet(QStringLiteral("color: #F59E0B; font-size: 12px; font-weight: 600; background: transparent;"));
            frameStatusLbl->setText(tr("⚠ No recorded frames selected. Record a Canvas Timelapse or Live Screen first, or click \"Other…\" to load a frames folder."));
            exportBtn->setEnabled(false);
        }
    };

    connect(sessionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, [&](int idx) {
        if (idx >= 0) {
            activeSourceDir = sessionCombo->itemData(idx).toString();
            refreshStatus();
        }
    });
    connect(loadOtherBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString picked = QFileDialog::getExistingDirectory(
            &dlg, tr("Load External Recording Frames Folder"),
            activeSourceDir.isEmpty() ? recordingsRootDir() : activeSourceDir);
        if (!picked.isEmpty()) {
            QStringList dummy;
            const QString resolved = resolveFramesDir(picked, &dummy);
            const QString useDir = resolved.isEmpty() ? picked : resolved;
            activeSourceDir = useDir;
            const QString label = QStringLiteral("%1  (%2 frames)")
                .arg(QFileInfo(useDir).fileName()).arg(dummy.size());
            sessionCombo->addItem(label, useDir);
            sessionCombo->setCurrentIndex(sessionCombo->count() - 1);
            refreshStatus();
        }
    });
    connect(browseOutBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString startDir = outDirEdit->text().trimmed().isEmpty()
            ? QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)
            : outDirEdit->text().trimmed();
        const QString picked = QFileDialog::getExistingDirectory(&dlg, tr("Choose Export Destination Folder"), startDir);
        if (!picked.isEmpty()) {
            outDirEdit->setText(picked);
            refreshStatus();
        }
    });
    connect(outDirEdit, &QLineEdit::textChanged, &dlg, [&]() { refreshStatus(); });
    refreshStatus();

    if (dlg.exec() != QDialog::Accepted) return;

    QStringList frames;
    const QString resolvedDir = resolveFramesDir(activeSourceDir, &frames);
    if (resolvedDir.isEmpty() || frames.isEmpty()) {
        MCanvasNotificationManager::instance()->notify(
            tr("No Frames Found"),
            tr("Start Canvas Timelapse or Live Screen Recording first, or choose a folder with image frames."),
            MCanvasNoticeKind::Warning);
        return;
    }
    QDir fd(resolvedDir);

    const QString destDirStr = outDirEdit->text().trimmed();
    QDir destDir(destDirStr);
    if (destDirStr.isEmpty() || (!destDir.exists() && !destDir.mkpath(QStringLiteral(".")))) {
        MCanvasNotificationManager::instance()->notify(
            tr("Invalid Export Folder"),
            tr("Could not access or create folder: %1").arg(destDirStr),
            MCanvasNoticeKind::Warning);
        return;
    }
    expCfg.writeEntry(QStringLiteral("LastTimelapseExportDir"), destDir.absolutePath());
    expCfg.sync();

    QString fileName = fileNameEdit->text().trimmed();
    if (fileName.isEmpty()) fileName = defaultFileName;
    if (!fileName.endsWith(QStringLiteral(".mp4"), Qt::CaseInsensitive)) {
        fileName += QStringLiteral(".mp4");
    }
    const QString outFile = destDir.filePath(fileName);

    const QSize outSz = aspectCombo->currentData().toSize();
    const int fps = fpsCombo->currentData().toInt();
    const double holdSec = holdCombo->currentData().toDouble();

    // Write ffmpeg concat list (including final-frame hold & required trailing repeat line!)
    const QString listPath = QDir::temp().filePath(QStringLiteral("mcanvas_timelapse_list.txt"));
    {
        QFile lf(listPath);
        if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            const double dur = 1.0 / double(qMax(1, fps));
            for (int i = 0; i < frames.size(); ++i) {
                QString p = fd.absoluteFilePath(frames[i]);
                p.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
                const double frameDur = (i == frames.size() - 1 && holdSec > 0.0) ? (dur + holdSec) : dur;
                lf.write(QStringLiteral("file '%1'\nduration %2\n").arg(p).arg(frameDur, 0, 'f', 6).toUtf8());
            }
            // FFmpeg concat demuxer requires repeating the final file entry so its duration is honored
            QString lastP = fd.absoluteFilePath(frames.last());
            lastP.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
            lf.write(QStringLiteral("file '%1'\n").arg(lastP).toUtf8());
            lf.close();
        }
    }

    const QString vf = outSz.isEmpty()
        ? QStringLiteral("scale=trunc(iw/2)*2:trunc(ih/2)*2,format=yuv420p")
        : QStringLiteral("scale=%1:%2:force_original_aspect_ratio=decrease,pad=%1:%2:(ow-iw)/2:(oh-ih)/2:color=#16161C,format=yuv420p")
              .arg(outSz.width()).arg(outSz.height());

    MCanvasNotificationManager::instance()->notify(
        tr("Rendering Video…"), tr("Encoding %1 frames to %2").arg(frames.size()).arg(QFileInfo(outFile).fileName()),
        MCanvasNoticeKind::Info);

    auto *proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [proc, outFile](int code, QProcess::ExitStatus) {
        proc->deleteLater();
        if (code == 0 && QFileInfo::exists(outFile)) {
            MCanvasNotificationManager::instance()->notify(
                tr("Recording Ready!"), tr("Saved %1").arg(QFileInfo(outFile).fileName()), MCanvasNoticeKind::Success);
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(outFile).absolutePath()));
        } else {
            MCanvasNotificationManager::instance()->notify(
                tr("Video Export Failed"), tr("FFmpeg exited with code %1.").arg(code), MCanvasNoticeKind::Warning);
        }
    });
    proc->start(ffmpeg, {
        QStringLiteral("-y"),
        QStringLiteral("-f"), QStringLiteral("concat"),
        QStringLiteral("-safe"), QStringLiteral("0"),
        QStringLiteral("-i"), listPath,
        QStringLiteral("-r"), QString::number(fps),
        QStringLiteral("-vf"), vf,
        QStringLiteral("-c:v"), QStringLiteral("libx264"),
        QStringLiteral("-crf"), QStringLiteral("18"),
        QStringLiteral("-movflags"), QStringLiteral("+faststart"),
        outFile
    });
}

void MCanvasOverlay::openQuickExportSheet()
{
    closePopover();
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) {
        return;
    }
    KisDocument *doc = m_mainWindow->activeView()->document();
    KisImageSP img = doc->image();
    if (!img || !img->projection()) return;

    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));

    QDialog dlg(m_mainWindow);
    dlg.setWindowTitle(tr("Quick Export & Share"));
    dlg.setMinimumWidth(440);
    auto *lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(20, 16, 20, 18);
    lay->setSpacing(12);

    auto *wmCheck = new QCheckBox(tr("Stamp Corner Watermark on Export"), &dlg);
    wmCheck->setChecked(grp.readEntry(QStringLiteral("WatermarkEnabled"), false));
    lay->addWidget(wmCheck);

    auto *wmTextEdit = new QLineEdit(grp.readEntry(QStringLiteral("WatermarkText"), QStringLiteral("@mCanvas")), &dlg);
    wmTextEdit->setPlaceholderText(tr("Signature text (e.g. @yourhandle) or leave blank if using logo PNG…"));
    lay->addWidget(wmTextEdit);

    auto *wmLogoRow = new QHBoxLayout();
    auto *wmLogoEdit = new QLineEdit(grp.readEntry(QStringLiteral("WatermarkLogoPath"), QString()), &dlg);
    wmLogoEdit->setPlaceholderText(tr("Optional transparent PNG logo…"));
    auto *wmLogoBrowse = new QPushButton(tr("Logo…"), &dlg);
    wmLogoBrowse->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(wmLogoBrowse, &QPushButton::clicked, &dlg, [&]() {
        const QString p = QFileDialog::getOpenFileName(&dlg, tr("Choose Watermark PNG"), QString(), tr("Images (*.png *.webp *.svg)"));
        if (!p.isEmpty()) wmLogoEdit->setText(p);
    });
    wmLogoRow->addWidget(wmLogoEdit, 1);
    wmLogoRow->addWidget(wmLogoBrowse);
    lay->addLayout(wmLogoRow);

    auto *cornerRow = new QHBoxLayout();
    cornerRow->addWidget(new QLabel(tr("Corner:"), &dlg));
    auto *cornerCombo = new QComboBox(&dlg);
    cornerCombo->addItems({tr("Bottom-Right"), tr("Bottom-Left"), tr("Top-Right"), tr("Top-Left")});
    cornerCombo->setCurrentIndex(qBound(0, grp.readEntry(QStringLiteral("WatermarkCorner"), 0), 3));
    cornerRow->addWidget(cornerCombo, 1);
    lay->addLayout(cornerRow);

    auto saveWmPrefs = [&]() {
        grp.writeEntry(QStringLiteral("WatermarkEnabled"), wmCheck->isChecked());
        grp.writeEntry(QStringLiteral("WatermarkText"), wmTextEdit->text());
        grp.writeEntry(QStringLiteral("WatermarkLogoPath"), wmLogoEdit->text());
        grp.writeEntry(QStringLiteral("WatermarkCorner"), cornerCombo->currentIndex());
    };

    auto renderFinalImage = [&](bool stripBackground, int maxDimPx) -> QImage {
        saveWmPrefs();
        // Temporarily strip Grayscale Value Check so exports are always true color!
        const bool hadVc = m_valueCheckActive;
        if (hadVc) removeValueCheckLayerIfPresent(false);

        QList<KisNodeSP> hiddenBgNodes;
        if (stripBackground && img->root()) {
            for (KisNodeSP ch = img->root()->firstChild(); ch; ch = ch->nextSibling()) {
                if (ch->visible() && (ch->name() == QStringLiteral("Paper Background") ||
                                      ch->name() == QStringLiteral("Background") ||
                                      ch->name() == i18n("Background"))) {
                    ch->setVisible(false);
                    hiddenBgNodes.append(ch);
                }
            }
            if (!hiddenBgNodes.isEmpty()) {
                img->refreshGraphAsync();
                img->waitForDone();
            }
        }

        QImage out = img->projection()->convertToQImage(nullptr, img->bounds());

        for (KisNodeSP n : hiddenBgNodes) {
            n->setVisible(true);
        }
        if (!hiddenBgNodes.isEmpty()) {
            img->refreshGraphAsync();
        }
        if (hadVc) toggleGrayscaleValueCheck();

        if (out.isNull()) return out;
        if (maxDimPx > 0 && (out.width() > maxDimPx || out.height() > maxDimPx)) {
            out = out.scaled(maxDimPx, maxDimPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }

        if (wmCheck->isChecked()) {
            QPainter p(&out);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            const int corner = cornerCombo->currentIndex();
            const qreal pad = qMax(14.0, qMin(out.width(), out.height()) * 0.025);
            QImage logoImg;
            if (!wmLogoEdit->text().trimmed().isEmpty()) {
                logoImg.load(wmLogoEdit->text().trimmed());
            }
            if (!logoImg.isNull()) {
                const qreal targetH = qBound(28.0, out.height() * 0.065, 140.0);
                const QImage sc = logoImg.scaledToHeight(qRound(targetH), Qt::SmoothTransformation);
                const qreal x = (corner == 0 || corner == 2) ? (out.width() - sc.width() - pad) : pad;
                const qreal y = (corner == 0 || corner == 1) ? (out.height() - sc.height() - pad) : pad;
                p.setOpacity(0.78);
                p.drawImage(QPointF(x, y), sc);
            } else if (!wmTextEdit->text().trimmed().isEmpty()) {
                const QString txt = wmTextEdit->text().trimmed();
                QFont f(QStringLiteral("Inter"));
                f.setPixelSize(qBound(14, qRound(out.height() * 0.024), 48));
                f.setWeight(QFont::DemiBold);
                p.setFont(f);
                const QRect br = p.fontMetrics().boundingRect(txt);
                const qreal x = (corner == 0 || corner == 2) ? (out.width() - br.width() - pad) : pad;
                const qreal y = (corner == 0 || corner == 1) ? (out.height() - pad) : (pad + br.height());
                p.setPen(QColor(0, 0, 0, 140));
                p.drawText(QPointF(x + 1.5, y + 1.5), txt);
                p.setPen(QColor(255, 255, 255, 210));
                p.drawText(QPointF(x, y), txt);
            }
        }
        return out;
    };

    const QString stem = sanitizeFileName(doc->path().isEmpty() ? doc->caption() : QFileInfo(doc->path()).completeBaseName());
    const QString picDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);

    auto *copyBtn = new QPushButton(tr("📋  Copy Artwork to Clipboard"), &dlg);
    copyBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(copyBtn, &QPushButton::clicked, &dlg, [&]() {
        const QImage out = renderFinalImage(false, 0);
        if (!out.isNull() && QApplication::clipboard()) {
            QApplication::clipboard()->setImage(out);
            MCanvasNotificationManager::instance()->notify(
                tr("Copied to Clipboard"), tr("Artwork (%1×%2) ready to paste anywhere.").arg(out.width()).arg(out.height()),
                MCanvasNoticeKind::Success);
            dlg.accept();
        }
    });
    lay->addWidget(copyBtn);

    auto *pngBtn = new QPushButton(tr("🖼  Export Transparent PNG (Full Res)"), &dlg);
    pngBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(pngBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString outPath = QFileDialog::getSaveFileName(
            &dlg, tr("Export Transparent PNG"), QDir(picDir).filePath(stem + QStringLiteral("_transparent.png")),
            tr("PNG Image (*.png)"));
        if (outPath.isEmpty()) return;
        const QImage out = renderFinalImage(true, 0);
        if (!out.isNull() && out.save(outPath, "PNG")) {
            MCanvasNotificationManager::instance()->notify(
                tr("Transparent PNG Saved"), QFileInfo(outPath).fileName(), MCanvasNoticeKind::Success);
            dlg.accept();
        }
    });
    lay->addWidget(pngBtn);

    auto *jpgBtn = new QPushButton(tr("🚀  Export Social JPG (2048px, 92% Quality)"), &dlg);
    jpgBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(jpgBtn, &QPushButton::clicked, &dlg, [&]() {
        const QString outPath = QFileDialog::getSaveFileName(
            &dlg, tr("Export Social JPG"), QDir(picDir).filePath(stem + QStringLiteral("_social.jpg")),
            tr("JPEG Image (*.jpg)"));
        if (outPath.isEmpty()) return;
        const QImage out = renderFinalImage(false, 2048);
        if (!out.isNull() && out.save(outPath, "JPEG", 92)) {
            MCanvasNotificationManager::instance()->notify(
                tr("Social JPG Saved"), QFileInfo(outPath).fileName(), MCanvasNoticeKind::Success);
            dlg.accept();
        }
    });
    lay->addWidget(jpgBtn);

    auto *closeBtn = new QPushButton(tr("Close"), &dlg);
    closeBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    lay->addWidget(closeBtn);

    dlg.exec();
}

void MCanvasOverlay::openDocumentPageProperties()
{
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) {
        return;
    }
    KisDocument *doc = m_mainWindow->activeView()->document();
    KisImageSP img = doc->image();
    if (!img || !img->root()) {
        return;
    }

    // Read existing page properties from saved image annotation (if any) + live image dimensions
    MCanvasDocumentPageProps props;
    props.widthPx = qMax(64, img->width());
    props.heightPx = qMax(64, img->height());
    props.dpi = qBound(36.0, img->xRes() * 72.0, 2400.0);
    props.unitIndex = 0;
    props.resizeMode = 0;
    props.enablePaperLayer = true;
    props.paperColor = QColor(QStringLiteral("#FAF9F6"));
    props.paperGrain = false;
    props.paperTemplate = MCanvasPaperTemplate::Blank;

    // Detect if there is already a Paper Background layer
    KisNodeSP existingPaperNode;
    KisNodeSP defaultBgNode;
    for (KisNodeSP ch = img->root()->firstChild(); ch; ch = ch->nextSibling()) {
        if (ch->name() == QStringLiteral("Paper Background")) {
            existingPaperNode = ch;
        } else if (ch->name() == QStringLiteral("Background") || ch->name() == i18n("Background")) {
            defaultBgNode = ch;
        }
    }

    if (KisAnnotationSP ann = img->annotation(QStringLiteral("mcanvas-page-props"))) {
        const QJsonDocument jdoc = QJsonDocument::fromJson(ann->annotation());
        if (jdoc.isObject()) {
            const QJsonObject obj = jdoc.object();
            if (obj.contains(QStringLiteral("enablePaperLayer"))) {
                props.enablePaperLayer = obj.value(QStringLiteral("enablePaperLayer")).toBool(true);
            }
            const QColor col(obj.value(QStringLiteral("paperColor")).toString());
            if (col.isValid()) {
                props.paperColor = col;
            }
            props.paperGrain = obj.value(QStringLiteral("paperGrain")).toBool(false);
            props.paperTemplate = static_cast<MCanvasPaperTemplate>(
                qBound(0, obj.value(QStringLiteral("paperTemplate")).toInt(0), 6));
            props.unitIndex = qBound(0, obj.value(QStringLiteral("unitIndex")).toInt(0), 3);
        }
    } else {
        // Default to current image background color if available
        const QColor projBg = img->defaultProjectionColor().toQColor();
        if (projBg.isValid() && projBg.alpha() > 0) {
            props.paperColor = projBg;
        }
    }

    MCanvasDocumentPagePropertiesDialog dlg(props, m_mainWindow);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    const MCanvasDocumentPageProps res = dlg.resultProps();
    const int newW = qBound(64, res.widthPx, 20000);
    const int newH = qBound(64, res.heightPx, 20000);
    const double newRes = qBound(36.0, res.dpi, 2400.0) / 72.0;

    QApplication::setOverrideCursor(Qt::WaitCursor);

    // 1. Persist page properties right inside the .kra image annotations
    QJsonObject meta;
    meta.insert(QStringLiteral("enablePaperLayer"), res.enablePaperLayer);
    meta.insert(QStringLiteral("paperColor"), res.paperColor.name());
    meta.insert(QStringLiteral("paperGrain"), res.paperGrain);
    meta.insert(QStringLiteral("paperTemplate"), int(res.paperTemplate));
    meta.insert(QStringLiteral("unitIndex"), res.unitIndex);
    const QByteArray payload = QJsonDocument(meta).toJson(QJsonDocument::Compact);
    img->addAnnotation(new KisAnnotation(QStringLiteral("mcanvas-page-props"),
                                         QStringLiteral("mCanvas Page Properties"),
                                         payload));

    // 2. Apply page size / DPI change first so paper texture & templates render razor-sharp
    const bool sizeChanged = (newW != img->width() || newH != img->height());
    const bool dpiChanged = (qAbs(newRes - img->xRes()) > 0.001);
    if (sizeChanged) {
        if (res.resizeMode == 1) {
            KisFilterStrategy *strat = KisFilterStrategyRegistry::instance()->value(QStringLiteral("Bicubic"));
            img->scaleImage(QSize(newW, newH), newRes, newRes, strat);
        } else {
            if (dpiChanged) {
                img->setResolution(newRes, newRes);
            }
            const int dx = (img->width() - newW) / 2;
            const int dy = (img->height() - newH) / 2;
            img->resizeImage(QRect(dx, dy, newW, newH));
        }
        img->waitForDone();
    } else if (dpiChanged) {
        img->setResolution(newRes, newRes);
    }

    // Re-locate paper layer after any resize
    existingPaperNode.clear();
    defaultBgNode.clear();
    for (KisNodeSP ch = img->root()->firstChild(); ch; ch = ch->nextSibling()) {
        if (ch->name() == QStringLiteral("Paper Background")) {
            existingPaperNode = ch;
        } else if (ch->name() == QStringLiteral("Background") || ch->name() == i18n("Background")) {
            defaultBgNode = ch;
        }
    }

    // 3. Create, update, or remove the locked bottom "Paper Background" layer
    if (!res.enablePaperLayer) {
        if (existingPaperNode) {
            existingPaperNode->setUserLocked(false);
            img->removeNode(existingPaperNode);
        }
        if (defaultBgNode && !defaultBgNode->visible()) {
            defaultBgNode->setVisible(false);
        }
    } else {
        MCanvasSketchbookDoc tmpBook;
        tmpBook.pageWidthPx = img->width();
        tmpBook.pageHeightPx = img->height();
        tmpBook.paperColor = res.paperColor;
        tmpBook.paperGrain = res.paperGrain;
        tmpBook.roundedCorners = false;
        MCanvasSketchbookPage tmpPg;
        tmpPg.id = QStringLiteral("doc_page");
        tmpPg.useCustomBg = true;
        tmpPg.customBgColor = res.paperColor;
        tmpPg.showPaperGrain = res.paperGrain;
        tmpPg.paperTemplate = res.paperTemplate;
        tmpBook.pages.append(tmpPg);

        const QImage bgImg = MCanvasSketchbookRender::renderPageBackgroundImage(
            tmpBook, 0, QSize(img->width(), img->height()));

        if (existingPaperNode && existingPaperNode->paintDevice()) {
            existingPaperNode->setUserLocked(false);
            existingPaperNode->paintDevice()->clear();
            existingPaperNode->paintDevice()->convertFromQImage(bgImg, nullptr);
            existingPaperNode->setVisible(true);
            existingPaperNode->setUserLocked(true);
            if (img->root()->firstChild() != existingPaperNode) {
                img->moveNode(existingPaperNode, img->root(), KisNodeSP());
            }
        } else {
            KisPaintLayerSP paperLayer = new KisPaintLayer(img, QStringLiteral("Paper Background"), OPACITY_OPAQUE_U8);
            paperLayer->paintDevice()->convertFromQImage(bgImg, nullptr);
            paperLayer->setUserLocked(true);
            img->addNode(paperLayer, img->root(), KisNodeSP());
        }

        // If Krita's default opaque solid "Background" layer sits above Paper Background, hide it non-destructively
        // so the newly chosen paper color, grain, and guides show through immediately.
        if (defaultBgNode && defaultBgNode->visible()) {
            defaultBgNode->setVisible(false);
        }
    }

    img->refreshGraphAsync();
    doc->setModified(true);
    QApplication::restoreOverrideCursor();

    updateDocumentPill();
    MCanvasNotificationManager::instance()->notify(
        tr("Page Properties Applied"),
        res.enablePaperLayer
            ? tr("%1 × %2 px · %3").arg(img->width()).arg(img->height())
                  .arg(MCanvasSketchbookStore::paperTemplateLabel(res.paperTemplate))
            : tr("%1 × %2 px · Transparent Canvas").arg(img->width()).arg(img->height()),
        MCanvasNoticeKind::Success);
}

void MCanvasOverlay::openSketchbookPageInStudio(const MCanvasSketchbookDoc &bookDoc,
                                                int pageIndex)
{
    if (!m_mainWindow || pageIndex < 0 || pageIndex >= bookDoc.pages.size()) return;
    const MCanvasSketchbookPage &pg = bookDoc.pages.at(pageIndex);
    const QString kraRel = pg.paintedKraRelPath.isEmpty()
                               ? QStringLiteral("assets/painted_page_%1.kra").arg(pg.id)
                               : pg.paintedKraRelPath;
    const QString kraAbsPath = bookDoc.assetAbsolutePath(kraRel);
    const QSize pagePx(qBound(256, bookDoc.pageWidthPx, 8000),
                       qBound(256, bookDoc.pageHeightPx, 8000));
    const qreal dpi = qBound(36.0, bookDoc.dpi, 1200.0);
    const QColor paperColor = pg.useCustomBg ? pg.customBgColor : bookDoc.paperColor;

    m_paintingBookPageIndex = pageIndex;
    m_paintingBookKraAbsPath = kraAbsPath;
    m_paintingBookKraRelPath = kraRel;

    QApplication::setOverrideCursor(Qt::WaitCursor);

    auto appendPageItemLayers = [&](KisImageSP img, const QSet<QString> &existingLayerNames) -> int {
        if (!img || !img->root()) return 0;
        KisNodeSP root = img->root();
        const QString paintedSelfId = QStringLiteral("painted_%1").arg(pg.id);
        int imported = 0;

        for (int idx = 0; idx < pg.items.size(); ++idx) {
            const MCanvasSketchbookItem &it = pg.items.at(idx);
            if (it.id == paintedSelfId) continue;

            const bool isAnim = (it.kind == MCanvasBookMediaKind::Gif || it.kind == MCanvasBookMediaKind::Video);
            QString baseTitle;
            if (it.kind == MCanvasBookMediaKind::TextNote) {
                QString snippet = it.text.simplified().left(24);
                baseTitle = snippet.isEmpty() ? tr("Note %1").arg(idx + 1) : tr("Note: %1").arg(snippet);
            } else {
                baseTitle = QFileInfo(it.originalName).completeBaseName();
                if (baseTitle.isEmpty()) baseTitle = tr("Element %1").arg(idx + 1);
            }
            const QString layerName = isAnim
                ? QStringLiteral("[Anim Ref] %1 [%2]").arg(baseTitle, it.id.left(6))
                : QStringLiteral("%1 [%2]").arg(baseTitle, it.id.left(6));
            if (existingLayerNames.contains(layerName)) continue;

            QImage resolved;
            if (it.kind != MCanvasBookMediaKind::TextNote) {
                const QString path = !it.posterRelPath.isEmpty()
                                         ? bookDoc.assetAbsolutePath(it.posterRelPath)
                                         : bookDoc.assetAbsolutePath(it.assetRelPath);
                if (!path.isEmpty()) {
                    resolved = MCanvasSketchbookStore::loadArtworkOrImageFile(path);
                }
            }

            QPoint offset(0, 0);
            const QImage itemImg = MCanvasSketchbookRender::renderSingleItemLayerImage(
                bookDoc, it, pagePx, resolved, &offset);
            if (itemImg.isNull()) continue;

            const quint8 layerOp = quint8(qBound(1, qRound(it.opacity * 255.0), 255));
            KisPaintLayerSP layer = new KisPaintLayer(img, layerName, layerOp);
            layer->paintDevice()->convertFromQImage(itemImg, nullptr, offset.x(), offset.y());
            if (it.multiplyBlend && it.kind != MCanvasBookMediaKind::TextNote) {
                layer->setCompositeOpId(COMPOSITE_MULT);
            }
            if (isAnim) {
                layer->setUserLocked(true);
            }
            img->addNode(layer, root, root->lastChild());
            ++imported;
        }
        return imported;
    };

    int importedLayerCount = 0;

    if (!QFileInfo::exists(kraAbsPath)) {
        // Build the multi-layer .kra offscreen first and wait for save to complete, then open
        // via KisMainWindow::openDocument() so KisShapeController builds every KoShapeLayer cleanly!
        QScopedPointer<KisDocument> builder(KisPart::instance()->createDocument());
        const KoColorSpace *cs = KoColorSpaceRegistry::instance()->colorSpace(
            RGBAColorModelID.id(), Integer8BitsColorDepthID.id(), QString());
        KoColor bg(paperColor.isValid() ? paperColor : QColor(QStringLiteral("#F4EFE6")), cs);
        const double resPxPerPt = dpi / 72.0;
        builder->newImage(tr("Sketchbook Page %1").arg(pageIndex + 1),
                          pagePx.width(), pagePx.height(),
                          cs, bg, KisConfig::RASTER_LAYER, 1,
                          tr("Painted directly inside mCanvas Sketchbook"),
                          resPxPerPt);

        if (KisImageSP img = builder->image()) {
            KisNodeSP root = img->root();
            if (root) {
                // Convert initial layer in-place into locked Paper Background (paper color + grain + template)
                const QImage paperImg = MCanvasSketchbookRender::renderPageBackgroundImage(bookDoc, pageIndex, pagePx);
                KisNodeSP firstLayer = root->firstChild();
                if (firstLayer && firstLayer->paintDevice()) {
                    firstLayer->setName(tr("Paper Background"));
                    firstLayer->paintDevice()->convertFromQImage(paperImg, nullptr, 0, 0);
                    firstLayer->setUserLocked(true);
                } else {
                    KisPaintLayerSP paperLayer = new KisPaintLayer(img, tr("Paper Background"), OPACITY_OPAQUE_U8);
                    paperLayer->paintDevice()->convertFromQImage(paperImg, nullptr, 0, 0);
                    paperLayer->setUserLocked(true);
                    img->addNode(paperLayer, root, KisNodeSP());
                }

                // Import EVERY current page element as its own editable layer in its exact position, scale, rotation, opacity & blend mode!
                importedLayerCount = appendPageItemLayers(img, QSet<QString>());

                // Add a fresh active transparent Paint Layer right on top so user can draw immediately
                KisPaintLayerSP drawLayer = new KisPaintLayer(img, tr("Paint Layer"), OPACITY_OPAQUE_U8);
                img->addNode(drawLayer, root, root->lastChild());
                img->refreshGraphAsync();
                img->waitForDone();
            }
        }

        builder->setFileBatchMode(true);
        builder->saveAs(kraAbsPath, "application/x-krita", false);
        builder->waitForSavingToComplete();
    } else {
        // Reopening an existing painted page: sync any newly-added sketchbook items into the .kra
        // cleanly offscreen BEFORE opening in KisMainWindow so KisShapeController loads every layer!
        const QString paintedSelfId = QStringLiteral("painted_%1").arg(pg.id);
        bool hasPotentialNewItems = false;
        for (const MCanvasSketchbookItem &it : pg.items) {
            if (it.id != paintedSelfId) {
                hasPotentialNewItems = true;
                break;
            }
        }
        if (hasPotentialNewItems) {
            QScopedPointer<KisDocument> updater(KisPart::instance()->createDocument());
            updater->setFileBatchMode(true);
            if (updater->openPath(kraAbsPath, KisDocument::DontAddToRecent)) {
                if (KisImageSP img = updater->image()) {
                    QSet<QString> existing;
                    if (KisNodeSP root = img->root()) {
                        for (int i = 0; i < int(root->childCount()); ++i) {
                            if (KisNodeSP ch = root->at(i)) existing.insert(ch->name());
                        }
                    }
                    const int newlyAdded = appendPageItemLayers(img, existing);
                    if (newlyAdded > 0) {
                        importedLayerCount += newlyAdded;
                        if (img->root()) {
                            KisPaintLayerSP drawLayer = new KisPaintLayer(img, tr("Paint Layer"), OPACITY_OPAQUE_U8);
                            img->addNode(drawLayer, img->root(), img->root()->lastChild());
                        }
                        img->refreshGraphAsync();
                        img->waitForDone();
                        updater->saveAs(kraAbsPath, "application/x-krita", false);
                        updater->waitForSavingToComplete();
                    }
                }
            }
        }
    }

    // Open the fully-prepared multi-layer .kra via Krita's standard loader, then reveal the canvas!
    m_mainWindow->showWelcomeScreen(false);
    const bool opened = m_mainWindow->openDocument(kraAbsPath, KisMainWindow::None);
    QApplication::restoreOverrideCursor();

    if (!opened) {
        m_paintingBookPageIndex = -1;
        m_paintingBookKraAbsPath.clear();
        m_paintingBookKraRelPath.clear();
        MCanvasNotificationManager::instance()->notify(
            tr("Could Not Open Page"),
            tr("Failed to open %1 for painting.").arg(QFileInfo(kraAbsPath).fileName()),
            MCanvasNoticeKind::Warning);
        return;
    }

    if (m_sketchbookWidget) {
        m_sketchbookWidget->hide();
    }
    if (m_returnToBookBtn) {
        m_returnToBookBtn->show();
        if (m_leftPill) m_leftPill->adjustSize();
    }
    syncChromeState();
    updateGeometry();

    // Once the canvas finishes its initial layout & KisShapeController sync, fit the full page nicely & activate top Paint Layer!
    QTimer::singleShot(120, this, [this]() {
        if (m_destroying || !m_mainWindow) return;
        hideLegacyDesktopChrome();
        syncChromeState();
        updateGeometry();
        if (QAction *fitAct = findAction(QStringLiteral("zoom_to_fit"))) {
            fitAct->trigger();
        }
        if (KisView *v = m_mainWindow->activeView()) {
            if (v->document() && v->image() && v->image()->root()) {
                KisNodeSP root = v->image()->root();
                KisNodeSP target;
                for (int i = int(root->childCount()) - 1; i >= 0; --i) {
                    KisNodeSP ch = root->at(i);
                    if (ch && !ch->userLocked() && v->document()->shapeForNode(ch)) {
                        target = ch;
                        break;
                    }
                }
                if (target && m_mainWindow->viewManager() && m_mainWindow->viewManager()->nodeManager()) {
                    m_mainWindow->viewManager()->nodeManager()->slotNonUiActivatedNode(target);
                }
            }
        }
    });

    MCanvasNotificationManager::instance()->notify(
        tr("Painting Sketchbook Page %1").arg(pageIndex + 1),
        importedLayerCount > 0
            ? tr("Imported %1 page %2 as editable layers. Tap \"← Return to Sketchbook\" when done.")
                  .arg(importedLayerCount)
                  .arg(importedLayerCount == 1 ? tr("element") : tr("elements"))
            : tr("Paint freely, then tap \"← Return to Sketchbook\" to update your 3D book."),
        MCanvasNoticeKind::Info);
}

void MCanvasOverlay::returnToSketchbookFromStudio()
{
    if (m_paintingBookPageIndex < 0 || !m_mainWindow) return;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    removeValueCheckLayerIfPresent(false);
    QImage flattened;
    QString animGifRelPath;
    KisView *activeV = m_mainWindow->activeView();
    KisDocument *paintedDoc = activeV ? activeV->document() : nullptr;

    if (paintedDoc) {
        if (KisImageSP img = paintedDoc->image()) {
            img->waitForDone();
        }
        if (!m_paintingBookKraAbsPath.isEmpty()) {
            paintedDoc->saveAs(m_paintingBookKraAbsPath, "application/x-krita", false);
        } else {
            paintedDoc->save(false, nullptr);
        }
        paintedDoc->waitForSavingToComplete();

        if (KisImageSP img = paintedDoc->image()) {
            // Temporarily hide animated GIF/Video reference layers when flattening so live animations play cleanly on top!
            QList<KisNodeSP> hiddenAnimRefs;
            if (KisNodeSP root = img->root()) {
                for (int i = 0; i < int(root->childCount()); ++i) {
                    KisNodeSP ch = root->at(i);
                    if (ch && ch->visible() && ch->name().startsWith(QStringLiteral("[Anim Ref] "))) {
                        ch->setVisible(false);
                        hiddenAnimRefs.append(ch);
                    }
                }
            }
            if (!hiddenAnimRefs.isEmpty()) {
                img->refreshGraphAsync();
            }
            img->waitForDone();
            flattened = img->convertToQImage(img->bounds(), nullptr);
            for (KisNodeSP ch : hiddenAnimRefs) {
                ch->setVisible(true);
            }

            // If the user animated this page in the Timeline, render it as a live looping GIF for the Sketchbook!
            if (!m_paintingBookKraAbsPath.isEmpty() && !m_paintingBookKraRelPath.isEmpty()) {
                QString candGifAbs = m_paintingBookKraAbsPath;
                QString candGifRel = m_paintingBookKraRelPath;
                if (candGifAbs.endsWith(QStringLiteral(".kra"), Qt::CaseInsensitive)) {
                    candGifAbs.chop(4);
                    candGifAbs += QStringLiteral(".gif");
                } else {
                    candGifAbs += QStringLiteral(".gif");
                }
                if (candGifRel.endsWith(QStringLiteral(".kra"), Qt::CaseInsensitive)) {
                    candGifRel.chop(4);
                    candGifRel += QStringLiteral(".gif");
                } else {
                    candGifRel += QStringLiteral(".gif");
                }
                if (MCanvasSketchbookStore::renderKisImageAnimationToGif(img.data(), candGifAbs, QString(), 720, true)) {
                    animGifRelPath = candGifRel;
                }
            }
        }
        paintedDoc->setModified(false);
    }

    const int pgIdx = m_paintingBookPageIndex;
    const QString relPath = m_paintingBookKraRelPath;
    m_paintingBookPageIndex = -1;
    m_paintingBookKraAbsPath.clear();
    m_paintingBookKraRelPath.clear();

    if (m_returnToBookBtn) {
        m_returnToBookBtn->hide();
        if (m_leftPill) m_leftPill->adjustSize();
    }

    closePopover();
    closeTimelineDrawer();

    // Bring 3D Sketchbook Studio back immediately before closing the painted subwindow cleanly on next tick
    if (m_sketchbookWidget && m_sketchbookWidget->hasOpenSketchbook()) {
        if (!flattened.isNull()) {
            m_sketchbookWidget->applyPaintedPageImage(pgIdx, relPath, flattened, animGifRelPath);
        }
        m_sketchbookWidget->setGeometry(m_mainWindow->rect());
        m_sketchbookWidget->show();
        m_sketchbookWidget->raise();
        if (!animGifRelPath.isEmpty()) {
            MCanvasNotificationManager::instance()->notify(
                tr("Animated Page Saved"),
                tr("Page %1 animation is now playing live as a looping GIF.").arg(pgIdx + 1),
                MCanvasNoticeKind::Success);
        }
    }
    syncChromeState();
    QApplication::restoreOverrideCursor();

    QPointer<QMdiSubWindow> subToClose;
    if (QMdiArea *mdi = m_mainWindow->findChild<QMdiArea *>()) {
        subToClose = mdi->activeSubWindow();
    }
    if (subToClose) {
        QTimer::singleShot(0, this, [subToClose]() {
            if (subToClose) {
                subToClose->close();
            }
        });
    }
}

void MCanvasOverlay::sampleCanvasColorAtGlobalPos(const QPoint &globalPos)
{
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->viewManager()) return;
    KisView *view = m_mainWindow->activeView();
    KisCanvas2 *canvas = view->canvasBase();
    KisImageSP image = view->image();
    if (!canvas || !canvas->canvasWidget() || !image) return;
    const QPointF wPt = canvas->canvasWidget()->mapFromGlobal(globalPos);
    const QPoint imgPt = canvas->coordinatesConverter()->widgetToImage(wPt).toPoint();
    if (!image->bounds().contains(imgPt)) return;
    KoColor sampled;
    if (image->projection()->pixel(imgPt.x(), imgPt.y(), &sampled)) {
        m_mainWindow->viewManager()->canvasResourceProvider()->setFGColor(sampled);
        MCanvasNotificationManager::instance()->notify(
            tr("Color Sampled"), sampled.toQColor().name().toUpper(), MCanvasNoticeKind::Info);
    }
}

void MCanvasOverlay::performQuickShapeSnap()
{
    if (!m_quickShapeEnabled || !m_qsTracking || m_qsSnapped || m_qsPoints.size() < 6) {
        return;
    }
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->viewManager()) {
        return;
    }
    if (KoToolManager::instance()->activeToolId() != QStringLiteral("KritaShape/KisToolBrush")) {
        return;
    }
    KisView *view = m_mainWindow->activeView();
    KisCanvas2 *canvas = view->canvasBase();
    KisImageSP image = view->image();
    auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
    KisNodeSP node = rp ? rp->currentNode() : KisNodeSP();
    if (!canvas || !image || !node || !node->paintDevice() || !node->isEditable()) {
        return;
    }

    // Measure total stroke length, bounding box, start-to-end chord, and max perpendicular deviation
    const QPointF p0 = m_qsPoints.first();
    const QPointF p1 = m_qsPoints.last();
    qreal totalLen = 0.0;
    qreal minX = p0.x(), maxX = p0.x(), minY = p0.y(), maxY = p0.y();
    for (int i = 1; i < m_qsPoints.size(); ++i) {
        totalLen += QLineF(m_qsPoints[i - 1], m_qsPoints[i]).length();
        minX = qMin(minX, m_qsPoints[i].x());
        maxX = qMax(maxX, m_qsPoints[i].x());
        minY = qMin(minY, m_qsPoints[i].y());
        maxY = qMax(maxY, m_qsPoints[i].y());
    }
    if (totalLen < 42.0) {
        return;
    }

    const qreal chord = QLineF(p0, p1).length();
    const qreal bboxW = maxX - minX;
    const qreal bboxH = maxY - minY;
    const qreal bboxDiag = qSqrt(bboxW * bboxW + bboxH * bboxH);

    // Perpendicular deviation from chord p0 -> p1
    qreal maxPerp = 0.0;
    if (chord > 1.0) {
        const qreal dx = (p1.x() - p0.x()) / chord;
        const qreal dy = (p1.y() - p0.y()) / chord;
        for (const QPointF &pt : m_qsPoints) {
            const qreal perp = qAbs((pt.x() - p0.x()) * (-dy) + (pt.y() - p0.y()) * dx);
            maxPerp = qMax(maxPerp, perp);
        }
    }

    enum ShapeKind { ShapeNone, ShapeLine, ShapeEllipse, ShapeCircle };
    ShapeKind kind = ShapeNone;
    if (chord > 38.0 && maxPerp < qMax(14.0, chord * 0.14) && totalLen < chord * 1.38) {
        kind = ShapeLine;
    } else if (bboxW > 26.0 && bboxH > 26.0 && chord < qMax(38.0, bboxDiag * 0.36)) {
        const qreal aspectDiff = qAbs(bboxW - bboxH) / qMax(bboxW, bboxH);
        kind = (aspectDiff < 0.16) ? ShapeCircle : ShapeEllipse;
    }
    if (kind == ShapeNone) {
        return;
    }

    m_qsSnapped = true;

    // Undo the rough freehand stroke first, then paint the crisp geometric shape using the active brush preset!
    if (QAction *undoAct = findAction(QStringLiteral("edit_undo"))) {
        if (undoAct->isEnabled()) {
            undoAct->trigger();
        }
    }

    const KisCoordinatesConverter *conv = canvas->coordinatesConverter();
    const QPointF imgStart = conv->widgetToImage(p0);
    const QPointF imgEnd = conv->widgetToImage(p1);
    const QPointF imgTL = conv->widgetToImage(QPointF(minX, minY));
    const QPointF imgBR = conv->widgetToImage(QPointF(maxX, maxY));
    QRectF imgEllRect = QRectF(imgTL, imgBR).normalized();
    if (kind == ShapeCircle) {
        const qreal side = (imgEllRect.width() + imgEllRect.height()) * 0.5;
        const QPointF c = imgEllRect.center();
        imgEllRect = QRectF(c.x() - side * 0.5, c.y() - side * 0.5, side, side);
    }

    const KoColor fgCol = rp->fgColor();
    const qreal op = rp->opacity();
    KisPaintOpPresetSP preset = rp->currentPreset();
    KisPaintDeviceSP targetDev = node->paintDevice();
    KisSelectionSP sel = view->selection();
    const bool eraserOn = rp->eraserMode();

    KisProcessingApplicator applicator(image, node, KisProcessingApplicator::NONE,
                                       KisImageSignalVector(), kundo2_i18n("QuickShape Snap"));
    applicator.applyCommand(new KisCommandUtils::LambdaCommand(
        [targetDev, sel, fgCol, op, preset, eraserOn, kind, imgStart, imgEnd, imgEllRect]() -> KUndo2Command * {
            KisTransaction tx(targetDev);
            KisPainter painter(targetDev, sel);
            painter.setPaintColor(fgCol);
            painter.setOpacityU8(quint8(qBound(1, qRound(op * 255.0), 255)));
            if (eraserOn) {
                painter.setCompositeOpId(COMPOSITE_ERASE);
            }
            if (preset) {
                painter.setPaintOpPreset(preset, KisNodeSP(), KisImageSP());
            }
            if (kind == ShapeLine) {
                KisDistanceInformation dist;
                painter.paintLine(KisPaintInformation(imgStart, 1.0),
                                  KisPaintInformation(imgEnd, 1.0), &dist);
            } else {
                painter.paintEllipse(imgEllRect);
            }
            return tx.endAndTake();
        }));
    applicator.end();

    const QString label = (kind == ShapeLine) ? tr("Straight Line")
                        : (kind == ShapeCircle) ? tr("Perfect Circle")
                                                : tr("Smooth Ellipse");
    MCanvasNotificationManager::instance()->notify(
        tr("QuickShape"), tr("Snapped to %1").arg(label), MCanvasNoticeKind::Info);
}

void MCanvasOverlay::onOpacityChanged(qreal opacity)
{
    m_syncingSliders = true;
    m_opacitySlider->setValue(opacity * 100.0);
    m_syncingSliders = false;
    if (m_separateEraserEnabled && !m_switchingBrushEraser) {
        if (m_usingSeparateEraser) {
            m_savedEraserOpacity = opacity;
        } else {
            m_savedBrushOpacity = opacity;
        }
    }
}

void MCanvasOverlay::onPaintOpPresetChanged(const KisPaintOpPresetSP preset)
{
    if (m_destroying || !m_mainWindow) {
        return;
    }
    if (m_separateEraserEnabled && !m_switchingBrushEraser && preset) {
        const QString pname = preset->name();
        if (m_usingSeparateEraser) {
            m_savedEraserPresetName = pname;
            saveSeparateEraserMemory();
            // Ensure ANY brush chosen while in Separate Eraser mode always erases!
            QTimer::singleShot(0, this, [this]() {
                if (m_destroying || !m_separateEraserEnabled || !m_usingSeparateEraser || !m_mainWindow || !m_mainWindow->viewManager()) {
                    return;
                }
                auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
                if (rp && !rp->eraserMode()) {
                    rp->setEraserMode(true);
                }
                syncBrushAndUndoState();
            });
        } else {
            m_savedBrushPresetName = pname;
            // Preserve Transparent Color mode if currently painting transparency with Paint Brush
            const bool wantTrans = m_brushTransparentColor;
            QTimer::singleShot(0, this, [this, wantTrans]() {
                if (m_destroying || !m_separateEraserEnabled || m_usingSeparateEraser || !m_mainWindow || !m_mainWindow->viewManager()) {
                    return;
                }
                auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
                if (rp && rp->eraserMode() != wantTrans) {
                    rp->setEraserMode(wantTrans);
                }
                syncBrushAndUndoState();
            });
        }
    }
    syncBrushAndUndoState();
}

void MCanvasOverlay::loadSeparateEraserMemory()
{
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    m_savedEraserPresetName = grp.readEntry(QStringLiteral("SeparateEraserPreset"), QString());
    m_savedEraserSize = grp.readEntry(QStringLiteral("SeparateEraserSize"), -1.0);
    m_savedEraserOpacity = grp.readEntry(QStringLiteral("SeparateEraserOpacity"), -1.0);
}

void MCanvasOverlay::saveSeparateEraserMemory()
{
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    if (!m_savedEraserPresetName.isEmpty()) {
        grp.writeEntry(QStringLiteral("SeparateEraserPreset"), m_savedEraserPresetName);
    }
    if (m_savedEraserSize > 0.0) {
        grp.writeEntry(QStringLiteral("SeparateEraserSize"), m_savedEraserSize);
    }
    if (m_savedEraserOpacity > 0.0) {
        grp.writeEntry(QStringLiteral("SeparateEraserOpacity"), m_savedEraserOpacity);
    }
}

KisPaintOpPresetSP MCanvasOverlay::resolvePresetByName(const QString &name, bool fallbackToEraser) const
{
    KisPaintOpPresetResourceServer *rserver = KisResourceServerProvider::instance()->paintOpPresetServer();
    if (!rserver) {
        return KisPaintOpPresetSP();
    }
    if (!name.isEmpty()) {
        if (KisPaintOpPresetSP exact = rserver->resource(QString(), QString(), name)) {
            return exact;
        }
    }
    if (fallbackToEraser) {
        const QStringList preferred = {
            QStringLiteral("a) Eraser Circle"),
            QStringLiteral("a)_Eraser_Circle"),
            QStringLiteral("a) Eraser Soft"),
            QStringLiteral("a)_Eraser_Soft"),
            QStringLiteral("a) Eraser Small"),
            QStringLiteral("a)_Eraser_Small"),
            QStringLiteral("Eraser_circle"),
            QStringLiteral("Eraser_soft"),
        };
        for (const QString &cand : preferred) {
            if (KisPaintOpPresetSP p = rserver->resource(QString(), QString(), cand)) {
                return p;
            }
        }
        KisResourceModel model(ResourceType::PaintOpPresets);
        for (int row = 0; row < model.rowCount(); ++row) {
            const QModelIndex idx = model.index(row, 0);
            const QString rname = idx.data(Qt::DisplayRole).toString();
            if (rname.contains(QStringLiteral("eraser"), Qt::CaseInsensitive)) {
                if (KisPaintOpPresetSP p = rserver->resource(QString(), QString(), rname)) {
                    return p;
                }
            }
        }
    }
    return KisPaintOpPresetSP();
}

void MCanvasOverlay::captureCurrentSlotState()
{
    if (!m_mainWindow || !m_mainWindow->viewManager() || !m_mainWindow->viewManager()->canvasResourceProvider()) {
        return;
    }
    auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
    const QString curName = rp->currentPreset() ? rp->currentPreset()->name() : QString();
    const qreal curSize = rp->size();
    const qreal curOp = rp->opacity();

    if (m_usingSeparateEraser) {
        if (!curName.isEmpty()) m_savedEraserPresetName = curName;
        if (curSize > 0.0) m_savedEraserSize = curSize;
        if (curOp >= 0.0) m_savedEraserOpacity = curOp;
        saveSeparateEraserMemory();
    } else {
        if (!curName.isEmpty()) m_savedBrushPresetName = curName;
        if (curSize > 0.0) m_savedBrushSize = curSize;
        if (curOp >= 0.0) m_savedBrushOpacity = curOp;
    }
}

void MCanvasOverlay::activatePaintBrushTool(bool transparentColor, bool openLibraryIfAlreadyActive)
{
    KoToolManager::instance()->switchToolRequested(QStringLiteral("KritaShape/KisToolBrush"));
    if (!m_mainWindow || !m_mainWindow->viewManager() || !m_mainWindow->viewManager()->canvasResourceProvider()) {
        return;
    }
    auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();

    if (m_usingSeparateEraser) {
        captureCurrentSlotState();
        m_switchingBrushEraser = true;
        m_usingSeparateEraser = false;

        if (KisPaintOpPresetSP brushPreset = resolvePresetByName(m_savedBrushPresetName, false)) {
            rp->setPaintOpPreset(brushPreset);
        }
        if (m_savedBrushSize > 0.0) {
            rp->setSize(m_savedBrushSize);
        }
        if (m_savedBrushOpacity >= 0.0) {
            rp->setOpacity(m_savedBrushOpacity);
        }
        m_switchingBrushEraser = false;
    }

    m_brushTransparentColor = transparentColor;
    rp->setEraserMode(transparentColor);

    // Defer-assert eraserMode + size/opacity in case KisPaintopBox re-applied preset defaults asynchronously
    const qreal targetSize = m_savedBrushSize;
    const qreal targetOp = m_savedBrushOpacity;
    QTimer::singleShot(0, this, [this, transparentColor, targetSize, targetOp]() {
        if (m_destroying || !m_separateEraserEnabled || m_usingSeparateEraser || !m_mainWindow || !m_mainWindow->viewManager()) {
            return;
        }
        auto *r = m_mainWindow->viewManager()->canvasResourceProvider();
        if (!r) return;
        m_switchingBrushEraser = true;
        if (r->eraserMode() != transparentColor) r->setEraserMode(transparentColor);
        if (targetSize > 0.0 && qAbs(r->size() - targetSize) > 0.1) r->setSize(targetSize);
        if (targetOp >= 0.0 && qAbs(r->opacity() - targetOp) > 0.005) r->setOpacity(targetOp);
        m_switchingBrushEraser = false;
        syncBrushAndUndoState();
        updateColorSwatch();
    });

    if (openLibraryIfAlreadyActive) {
        togglePopoverDocker({QStringLiteral("PresetDocker")}, tr("Brush Library"),
                            m_rightPill, popoverAlignForBox(HudBoxId::ToolsBox), QSize(360, 520));
    } else {
        closePopover();
    }
    syncBrushAndUndoState();
    updateColorSwatch();
}

void MCanvasOverlay::activateSeparateEraserTool(bool openLibraryIfAlreadyActive)
{
    KoToolManager::instance()->switchToolRequested(QStringLiteral("KritaShape/KisToolBrush"));
    if (!m_mainWindow || !m_mainWindow->viewManager() || !m_mainWindow->viewManager()->canvasResourceProvider()) {
        return;
    }
    auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();

    if (!m_usingSeparateEraser) {
        captureCurrentSlotState();
        m_switchingBrushEraser = true;
        m_usingSeparateEraser = true;

        if (KisPaintOpPresetSP eraserPreset = resolvePresetByName(m_savedEraserPresetName, true)) {
            m_savedEraserPresetName = eraserPreset->name();
            rp->setPaintOpPreset(eraserPreset);
        }
        if (m_savedEraserSize > 0.0) {
            rp->setSize(m_savedEraserSize);
        } else {
            m_savedEraserSize = rp->size();
        }
        if (m_savedEraserOpacity > 0.0) {
            rp->setOpacity(m_savedEraserOpacity);
        } else {
            m_savedEraserOpacity = rp->opacity();
        }
        m_switchingBrushEraser = false;
        saveSeparateEraserMemory();
    }

    rp->setEraserMode(true);

    const qreal targetSize = m_savedEraserSize;
    const qreal targetOp = m_savedEraserOpacity;
    QTimer::singleShot(0, this, [this, targetSize, targetOp]() {
        if (m_destroying || !m_separateEraserEnabled || !m_usingSeparateEraser || !m_mainWindow || !m_mainWindow->viewManager()) {
            return;
        }
        auto *r = m_mainWindow->viewManager()->canvasResourceProvider();
        if (!r) return;
        m_switchingBrushEraser = true;
        if (!r->eraserMode()) r->setEraserMode(true);
        if (targetSize > 0.0 && qAbs(r->size() - targetSize) > 0.1) r->setSize(targetSize);
        if (targetOp >= 0.0 && qAbs(r->opacity() - targetOp) > 0.005) r->setOpacity(targetOp);
        m_switchingBrushEraser = false;
        syncBrushAndUndoState();
        updateColorSwatch();
    });

    if (openLibraryIfAlreadyActive) {
        togglePopoverDocker({QStringLiteral("PresetDocker")}, tr("Eraser Brushes"),
                            m_rightPill, popoverAlignForBox(HudBoxId::ToolsBox), QSize(360, 520));
    } else {
        closePopover();
    }
    syncBrushAndUndoState();
    updateColorSwatch();
}

void MCanvasOverlay::toggleTransparentColorMode()
{
    if (!m_separateEraserEnabled) {
        return;
    }
    if (m_usingSeparateEraser) {
        // Switching from Separate Eraser to Transparent Color activates the Paint Brush in transparent mode!
        activatePaintBrushTool(true, false);
    } else {
        activatePaintBrushTool(!m_brushTransparentColor, false);
    }
}

void MCanvasOverlay::updateTransparentSwatchIcon()
{
    if (!m_transparentColorBtn) {
        return;
    }
    const bool active = m_separateEraserEnabled && !m_usingSeparateEraser && m_brushTransparentColor;
    const QColor accent = MCanvasTheme::loadConfig().accentColor;

    // Paint crisp HiDPI Clip Studio–style grey & white checkered transparency swatch
    const int dpr = 2;
    const int sz = 32;
    QPixmap pm(sz * dpr, sz * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF circleRect(2.5, 2.5, sz - 5.0, sz - 5.0);
    QPainterPath clip;
    clip.addEllipse(circleRect);
    p.save();
    p.setClipPath(clip);

    const int tile = 5;
    for (int y = 0; y < sz; y += tile) {
        for (int x = 0; x < sz; x += tile) {
            const bool light = (((x / tile) + (y / tile)) % 2) == 0;
            p.fillRect(x, y, tile, tile, light ? QColor("#EBEBF0") : QColor("#868690"));
        }
    }
    p.restore();

    p.setPen(QPen(active ? accent : QColor(255, 255, 255, 160), active ? 2.6 : 1.8));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(circleRect);

    m_transparentColorBtn->setIcon(QIcon(pm));
    m_transparentColorBtn->setIconSize(QSize(sz, sz));
    m_transparentColorBtn->setChecked(active);
    m_transparentColorBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: transparent; border: none; padding: 0px; border-radius: 16px; }"));
}

void MCanvasOverlay::updateColorSwatch()
{
    QColor col("#FFFFFF");
    QColor bgCol("#18181B");
    if (m_mainWindow && m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()) {
        auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
        col = rp->fgColor().toQColor();
        bgCol = rp->bgColor().toQColor();
    }
    const QString accentHex = MCanvasTheme::loadConfig().accentColor.name();
    const bool transActive = m_separateEraserEnabled && !m_usingSeparateEraser && m_brushTransparentColor;
    const QString idleBorder = transActive
        ? QStringLiteral("rgba(255,255,255,95)")
        : QStringLiteral("rgba(255,255,255,230)");
    m_colorBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background-color: %1; border: 2px solid %3; border-radius: 16px; }"
        "QToolButton:hover { border: 2px solid %2; }")
        .arg(col.name(), accentHex, idleBorder));

    if (m_secondaryColorBtn) {
        m_secondaryColorBtn->setStyleSheet(QStringLiteral(
            "QToolButton { background-color: %1; border: 1.5px solid rgba(255,255,255,135); border-radius: 13px; }"
            "QToolButton:hover { border: 2px solid %2; }")
            .arg(bgCol.name(), accentHex));
    }

    updateTransparentSwatchIcon();
}

void MCanvasOverlay::updateDocumentPill()
{
    if (!m_mainWindow || !m_mainWindow->activeView() || !m_mainWindow->activeView()->document()) {
        m_docPillBtn->setText(tr("mCanvas"));
        return;
    }
    KisDocument *doc = m_mainWindow->activeView()->document();
    QString title;
    if (!doc->path().isEmpty()) {
        title = QFileInfo(doc->path()).fileName();
    }
    if (title.isEmpty()) {
        title = doc->caption();
    }
    if (title.isEmpty()) {
        title = tr("Untitled");
    }
    if (title.length() > 22) {
        title = title.left(19) + QStringLiteral("…");
    }
    if (m_docPillBtn->text() != title) {
        m_docPillBtn->setText(title);
        if (m_leftPill) {
            m_leftPill->adjustSize();
            if (!m_boxDragging) {
                updateGeometry();
            }
        }
    }

    if (m_autoSaveDot) {
        if (!m_autoSaveEnabled) {
            m_autoSaveDot->setStyleSheet(QStringLiteral("background-color: #636366; border-radius: 4px;"));
            m_autoSaveDot->setToolTip(tr("Auto-Save Off"));
        } else if (doc->isModified()) {
            m_autoSaveDot->setStyleSheet(QStringLiteral("background-color: #F59E0B; border-radius: 4px;"));
            m_autoSaveDot->setToolTip(tr("Unsaved changes (Auto-Save every %1s)").arg(m_autoSaveIntervalSec));
        } else {
            m_autoSaveDot->setStyleSheet(QStringLiteral("background-color: #22C55E; border-radius: 4px;"));
            m_autoSaveDot->setToolTip(m_lastAutoSaveText.isEmpty() ? tr("Saved") : m_lastAutoSaveText);
        }
    }
}

void MCanvasOverlay::syncBrushAndUndoState()
{
    if (m_destroying || !m_mainWindow) {
        return;
    }

    const QString activeTool = KoToolManager::instance()->activeToolId();
    const bool isBrushTool = (activeTool == QStringLiteral("KritaShape/KisToolBrush"));
    bool eraserActive = false;

    if (m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()) {
        auto *rp = m_mainWindow->viewManager()->canvasResourceProvider();
        eraserActive = rp->eraserMode();

        m_syncingSliders = true;
        m_sizeSlider->setValue(rp->size());
        m_opacitySlider->setValue(rp->opacity() * 100.0);
        m_syncingSliders = false;

        // Keep active slot's size/opacity memory synced even when changed via keyboard shortcuts ([ / ]) or Shift+drag
        if (m_separateEraserEnabled && !m_switchingBrushEraser && isBrushTool) {
            if (m_usingSeparateEraser) {
                m_savedEraserSize = rp->size();
                m_savedEraserOpacity = rp->opacity();
            } else {
                m_savedBrushSize = rp->size();
                m_savedBrushOpacity = rp->opacity();
            }
        }
    }

    if (m_separateEraserEnabled) {
        m_brushBtn->setChecked(isBrushTool && !m_usingSeparateEraser);
        m_eraserBtn->setChecked(isBrushTool && m_usingSeparateEraser);
        updateTransparentSwatchIcon();
    } else {
        m_brushBtn->setChecked(isBrushTool && !eraserActive);
        m_eraserBtn->setChecked(isBrushTool && eraserActive);
    }
    m_eyedropperBtn->setChecked(activeTool == QStringLiteral("KritaSelected/KisToolColorSampler"));

    const QString popKey = m_popover->isVisible() ? m_popover->activeKey() : QString();
    m_actionsBtn->setChecked(popKey == QStringLiteral("sheet:actions"));
    m_filtersBtn->setChecked(popKey == QStringLiteral("sheet:filters"));
    m_toolsBtn->setChecked(popKey == QStringLiteral("sheet:tools"));
    if (m_notifBtn) {
        m_notifBtn->setChecked(popKey == QStringLiteral("sheet:notifications"));
    }
    m_addDockerBtn->setChecked(popKey == QStringLiteral("sheet:dockerpicker"));
    m_toolOptsBtn->setChecked(popKey == QStringLiteral("docker:sharedtooldocker"));

    for (auto it = m_pinnedDockerButtons.begin(); it != m_pinnedDockerButtons.end(); ++it) {
        const QString dockId = it.key();
        QToolButton *btn = it.value();
        if (!btn) continue;
        if (dockId == QStringLiteral("TimelineDocker")) {
            btn->setChecked(m_timelineDrawer && m_timelineDrawer->isVisible());
        } else {
            btn->setChecked(popKey == QStringLiteral("docker:") + dockId);
        }
    }

    if (QAction *undoAct = findAction(QStringLiteral("edit_undo"))) {
        m_undoBtn->setEnabled(undoAct->isEnabled());
    }
    if (QAction *redoAct = findAction(QStringLiteral("edit_redo"))) {
        m_redoBtn->setEnabled(redoAct->isEnabled());
    }

    updateDocumentPill();
}

void MCanvasOverlay::updateBottomContextPill()
{
    if (!m_minimalMode || !isCanvasVisible() || m_pureCanvasMode) {
        m_bottomPill->hide();
        return;
    }

    const QString toolId = KoToolManager::instance()->activeToolId();
    const bool isSelect = toolId.contains(QStringLiteral("Select"), Qt::CaseInsensitive);
    const bool isTransform = (toolId == QStringLiteral("KisToolTransform") ||
                              toolId == QStringLiteral("KisToolCrop") ||
                              toolId == QStringLiteral("KritaTransform/KisToolMove"));
    const bool isTextOrVector = (toolId == QStringLiteral("SvgTextTool") ||
                                 toolId == QStringLiteral("InteractionTool") ||
                                 toolId == QStringLiteral("KisToolPath"));

    if (!isSelect && !isTransform && !isTextOrVector) {
        m_bottomPill->hide();
        return;
    }

    QLayout *layout = m_bottomPill->layout();
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
    }

    auto addIconAction = [this, layout](const QString &iconName,
                                        const QString &glyph,
                                        const QString &tooltip,
                                        const std::function<void()> &fn) {
        QToolButton *btn = makeIconBtn(iconName, glyph, tooltip, m_bottomPill);
        connect(btn, &QToolButton::clicked, this, fn);
        layout->addWidget(btn);
    };

    if (isSelect) {
        addIconAction(QStringLiteral("select-all"), QStringLiteral("▣"), tr("Select All"), [this]() {
            if (QAction *a = findAction(QStringLiteral("select_all"))) a->trigger();
        });
        addIconAction(QStringLiteral("selection-invert"), QStringLiteral("◧"), tr("Invert Selection"), [this]() {
            if (QAction *a = findAction(QStringLiteral("invert_selection"))) a->trigger();
        });
        addIconAction(QStringLiteral("selection-feather"), QStringLiteral("◌"), tr("Feather Selection"), [this]() {
            if (QAction *a = findAction(QStringLiteral("featherselection"))) a->trigger();
        });
        addIconAction(QStringLiteral("edit-clear"), QStringLiteral("⌫"), tr("Clear Selection Content"), [this]() {
            if (QAction *a = findAction(QStringLiteral("clear"))) a->trigger();
        });
        addIconAction(QStringLiteral("close"), QStringLiteral("X"), tr("Deselect"), [this]() {
            if (QAction *a = findAction(QStringLiteral("deselect"))) a->trigger();
        });
        addIconAction(QStringLiteral("dialog-ok-apply"), QStringLiteral("✓"), tr("Back to Brush"), []() {
            KoToolManager::instance()->switchToolRequested(QStringLiteral("KritaShape/KisToolBrush"));
        });
    } else if (isTransform) {
        addIconAction(QStringLiteral("configure-shortcuts"), QStringLiteral("🎛"), tr("Tool Options"), [this]() {
            togglePopoverDocker({QStringLiteral("sharedtooldocker")}, tr("Tool Options"), m_rightPill, Qt::AlignRight, QSize(340, 440));
        });
        addIconAction(QStringLiteral("object-flip-horizontal"), QStringLiteral("⇄"), tr("Flip Horizontal"), [this]() {
            if (QAction *a = findAction(QStringLiteral("mirrorNodeX"))) a->trigger();
        });
        addIconAction(QStringLiteral("object-flip-vertical"), QStringLiteral("⇅"), tr("Flip Vertical"), [this]() {
            if (QAction *a = findAction(QStringLiteral("mirrorNodeY"))) a->trigger();
        });
        addIconAction(QStringLiteral("dialog-ok-apply"), QStringLiteral("✓"), tr("Done / Back to Brush"), []() {
            KoToolManager::instance()->switchToolRequested(QStringLiteral("KritaShape/KisToolBrush"));
        });
    } else if (isTextOrVector) {
        addIconAction(QStringLiteral("configure-shortcuts"), QStringLiteral("🎛"), tr("Tool Options"), [this]() {
            togglePopoverDocker({QStringLiteral("sharedtooldocker")}, tr("Tool Options"), m_rightPill, Qt::AlignRight, QSize(340, 440));
        });
        if (toolId == QStringLiteral("SvgTextTool")) {
            addIconAction(QStringLiteral("draw-text"), QStringLiteral("T"), tr("Text Properties"), [this]() {
                togglePopoverDocker({QStringLiteral("TextProperties")}, tr("Text Properties"), m_rightPill, Qt::AlignRight, QSize(360, 500));
            });
        }
        addIconAction(QStringLiteral("dialog-ok-apply"), QStringLiteral("✓"), tr("Done / Back to Brush"), []() {
            KoToolManager::instance()->switchToolRequested(QStringLiteral("KritaShape/KisToolBrush"));
        });
    }

    m_bottomPill->show();
    m_bottomPill->raise();
    updateGeometry();
}

QAction *MCanvasOverlay::findAction(const QString &name) const
{
    if (!m_mainWindow) {
        return nullptr;
    }
    if (QAction *a = m_mainWindow->actionCollection()->action(name)) {
        return a;
    }
    if (m_mainWindow->viewManager() && m_mainWindow->viewManager()->actionCollection()) {
        if (QAction *a = m_mainWindow->viewManager()->actionCollection()->action(name)) {
            return a;
        }
    }
    return nullptr;
}

QDockWidget *MCanvasOverlay::findDocker(const QStringList &candidateIds) const
{
    if (!m_mainWindow) {
        return nullptr;
    }
    const QList<QDockWidget *> docks = m_mainWindow->dockWidgets();
    for (const QString &id : candidateIds) {
        for (QDockWidget *d : docks) {
            if (d && d->objectName() == id) {
                return d;
            }
        }
    }
    return nullptr;
}

void MCanvasOverlay::togglePopoverDocker(const QStringList &candidateDockerIds,
                                         const QString &title,
                                         QWidget *anchorWidget,
                                         Qt::Alignment align,
                                         const QSize &preferredSize)
{
    QDockWidget *dock = findDocker(candidateDockerIds);
    if (!dock) {
        return;
    }
    if (dock->objectName() == QStringLiteral("TimelineDocker")) {
        openTimelineInBottomDrawer(dock);
        return;
    }
    const QString key = QStringLiteral("docker:") + dock->objectName();
    if (m_popover->isVisible() && m_popover->activeKey() == key) {
        closePopover();
        return;
    }
    m_popover->hostDocker(dock, title);
    if (dock->objectName() == QStringLiteral("PresetDocker")) {
        m_popover->setTopAccessoryWidget(buildBrushFavoritesStrip());
    }
    m_popover->showAnchored(anchorWidget->geometry(), preferredSize, align);
    syncBrushAndUndoState();
}

void MCanvasOverlay::openSpecificDocker(QDockWidget *dock)
{
    if (!dock) {
        return;
    }
    if (dock->objectName() == QStringLiteral("TimelineDocker")) {
        closePopover();
        openTimelineInBottomDrawer(dock, false);
        return;
    }
    if (dock->objectName() == QStringLiteral("AnimationCurvesDocker")) {
        closePopover();
        openTimelineInBottomDrawer(dock, true);
        return;
    }
    const QString key = QStringLiteral("docker:") + dock->objectName();
    if (m_popover->isVisible() && m_popover->activeKey() == key) {
        closePopover();
        return;
    }
    m_popover->hostDocker(dock);
    m_popover->showAnchored(m_rightPill->geometry(), QSize(360, 500), popoverAlignForBox(HudBoxId::ToolsBox));
    syncBrushAndUndoState();
}

void MCanvasOverlay::closePopover()
{
    if (m_popover && m_popover->isVisible()) {
        m_popover->releaseContent();
        m_popover->hide();
        syncBrushAndUndoState();
    }
}

void MCanvasOverlay::applyFramelessWindow(bool frameless)
{
#ifdef Q_OS_ANDROID
    Q_UNUSED(frameless);
    return;
#else
    if (!m_mainWindow) {
        return;
    }
    const bool alreadyFrameless = m_mainWindow->windowFlags().testFlag(Qt::FramelessWindowHint);
    if (alreadyFrameless == frameless) {
        return;
    }
    const bool wasVisible = m_mainWindow->isVisible();
    const bool wasMaximized = m_mainWindow->isMaximized();
    m_mainWindow->setWindowFlag(Qt::FramelessWindowHint, frameless);
    if (wasVisible) {
        if (wasMaximized) {
            m_mainWindow->showMaximized();
        } else {
            m_mainWindow->show();
        }
    }
    applyX11WindowIdentity(m_mainWindow);
#endif
}

Qt::Edges MCanvasOverlay::resizeEdgesForWidget(QWidget *w, const QPoint &localPos) const
{
    if (!w || w->isMaximized() || w->isFullScreen()) {
        return Qt::Edges();
    }
    constexpr int kBorder = 7;
    Qt::Edges edges;
    if (localPos.x() <= kBorder) edges |= Qt::LeftEdge;
    else if (localPos.x() >= w->width() - kBorder) edges |= Qt::RightEdge;
    if (localPos.y() <= kBorder) edges |= Qt::TopEdge;
    else if (localPos.y() >= w->height() - kBorder) edges |= Qt::BottomEdge;
    return edges;
}

Qt::Edges MCanvasOverlay::resizeEdgesAt(const QPoint &localPos) const
{
    return resizeEdgesForWidget(m_mainWindow, localPos);
}

void MCanvasOverlay::decorateDialog(QDialog *dlg)
{
    if (!dlg || dlg->property("mcanvasDecorated").toBool()) {
        return;
    }
    // Skip dialogs that already use custom frameless chrome or native OS file/color pickers
    if (dlg->windowFlags().testFlag(Qt::FramelessWindowHint) ||
        qobject_cast<QFileDialog *>(dlg) ||
        qobject_cast<QColorDialog *>(dlg) ||
        qobject_cast<QProgressDialog *>(dlg)) {
        return;
    }

    dlg->setProperty("mcanvasDecorated", true);
    dlg->setProperty("mcanvasFrameless", true);

    const QSize avail = (dlg->screen() ? dlg->screen()->availableGeometry().size()
                                       : (m_mainWindow && m_mainWindow->screen()
                                              ? m_mainWindow->screen()->availableGeometry().size()
                                              : QSize(1280, 800)));

    // Wrap tall KoDialog mainWidget() in a QScrollArea automatically so nothing is ever cropped
    if (auto *koDlg = qobject_cast<KoDialog *>(dlg)) {
        QWidget *mw = koDlg->mainWidget();
        if (mw && !qobject_cast<QScrollArea *>(mw) && dlg->sizeHint().height() > int(avail.height() * 0.78)) {
            auto *scroll = new QScrollArea(koDlg);
            scroll->setWidgetResizable(true);
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
            scroll->setWidget(mw);
            koDlg->setMainWidget(scroll);
        }
    }

    // Insert sleek custom frameless titlebar at the top of QBoxLayout dialogs
    if (auto *box = qobject_cast<QBoxLayout *>(dlg->layout())) {
        auto *titleBar = new QWidget(dlg);
        titleBar->setObjectName(QStringLiteral("mcanvasDialogTitleBar"));
        titleBar->setFixedHeight(40);
        titleBar->setCursor(Qt::OpenHandCursor);
        titleBar->setProperty("mcanvasDialogDragBar", true);

        auto *tbLayout = new QHBoxLayout(titleBar);
        tbLayout->setContentsMargins(12, 0, 8, 0);
        tbLayout->setSpacing(8);

        auto *iconLbl = new QLabel(titleBar);
        QIcon brandIc(QStringLiteral(":/krita-branding.svgz"));
        if (!brandIc.isNull()) {
            iconLbl->setPixmap(brandIc.pixmap(18, 18));
        }
        iconLbl->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        tbLayout->addWidget(iconLbl);

        auto *titleLbl = new QLabel(dlg->windowTitle(), titleBar);
        titleLbl->setStyleSheet(QStringLiteral(
            "color: #F2F2F7; font-size: 13px; font-weight: 600; background: transparent; border: none;"));
        connect(dlg, &QWidget::windowTitleChanged, titleLbl, &QLabel::setText);
        tbLayout->addWidget(titleLbl, 1);

        auto *closeBtn = new QToolButton(titleBar);
        closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
        closeBtn->setCursor(Qt::ArrowCursor);
        closeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), m_themeMode == MCanvasTheme::StudioLight, 16));
        closeBtn->setIconSize(QSize(16, 16));
        closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
        closeBtn->setToolTip(tr("Close"));
        connect(closeBtn, &QToolButton::clicked, dlg, &QDialog::reject);
        tbLayout->addWidget(closeBtn);

        box->insertWidget(0, titleBar);
    }

    // Make frameless cleanly and re-show
    dlg->setWindowFlag(Qt::FramelessWindowHint, true);

    // Clamp geometry cleanly inside the screen so OK/Cancel are never cropped off-screen
    dlg->adjustSize();
    const int maxW = qMax(360, int(avail.width() * 0.90));
    const int maxH = qMax(320, int(avail.height() * 0.85));
    const int targetW = qBound(320, qMax(dlg->width(), dlg->sizeHint().width()), maxW);
    const int targetH = qBound(200, qMin(qMax(dlg->height(), dlg->sizeHint().height()), maxH), maxH);
    dlg->resize(targetW, targetH);

    if (m_mainWindow) {
        const QPoint center = m_mainWindow->geometry().center();
        dlg->move(center.x() - targetW / 2, qMax(24, center.y() - targetH / 2));
    }

    QPointer<QDialog> safeDlg(dlg);
    QTimer::singleShot(0, dlg, [safeDlg]() {
        if (!safeDlg) return;
        applyX11WindowIdentity(safeDlg);
        if (!safeDlg->isVisible()) {
            safeDlg->show();
        }
    });
}

bool MCanvasOverlay::eventFilter(QObject *watched, QEvent *event)
{
    if (m_destroying || !m_minimalMode || !m_mainWindow) {
        return QObject::eventFilter(watched, event);
    }

    // Keep QMdiArea viewport 100% edge-to-edge (zero top tabBar reserve) and canvas scrollbars hidden on resize/layout
    if ((event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) &&
        (watched->property("mcanvasFiltered").toBool() || watched->property("mcanvasCanvasFiltered").toBool())) {
        QTimer::singleShot(0, this, &MCanvasOverlay::hideLegacyDesktopChrome);
    }

#ifdef Q_OS_ANDROID
    // Android Back Button: Sketchbook -> Popover -> Animation Timeline -> Gallery
    if (event->type() == QEvent::KeyRelease) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Back) {
            if (m_sketchbookWidget && m_sketchbookWidget->isVisible()) {
                QMetaObject::invokeMethod(m_sketchbookWidget, "onBackToGallery");
                return true;
            }
            if (m_popover && m_popover->isVisible()) {
                closePopover();
                return true;
            }
            if (m_timelineDrawer && m_timelineDrawer->isVisible()) {
                closeTimelineDrawer();
                return true;
            }
            if (isCanvasVisible()) {
                if (m_autoSaveEnabled) performAutoSave(true);
                m_mainWindow->showWelcomeScreen(true);
                return true;
            }
        }
    }
#endif

    // ===== Custom Stylus Barrel Button Mapping (XButton1 = Lower, XButton2 = Upper) =====
    if (event->type() == QEvent::MouseButtonPress && isCanvasVisible() &&
        !QApplication::activeModalWidget() && !QApplication::activePopupWidget()) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::XButton1 || me->button() == Qt::XButton2) {
            const KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
            const QString key = (me->button() == Qt::XButton1)
                                    ? QStringLiteral("StylusLowerAction")
                                    : QStringLiteral("StylusUpperAction");
            const QString mapped = grp.readEntry(key, QStringLiteral("default"));
            if (mapped == QLatin1String("radial")) {
                openRadialMenuAtCursor();
                return true;
            } else if (mapped == QLatin1String("eyedropper")) {
                sampleCanvasColorAtGlobalPos(MCanvasCompat::eventGlobalPos(me));
                return true;
            } else if (mapped == QLatin1String("eraser")) {
                executeRadialAction(QStringLiteral("toggle_eraser"));
                return true;
            } else if (mapped == QLatin1String("undo")) {
                executeRadialAction(QStringLiteral("undo"));
                return true;
            } else if (mapped == QLatin1String("redo")) {
                executeRadialAction(QStringLiteral("redo"));
                return true;
            } else if (mapped == QLatin1String("pure_canvas")) {
                setPureCanvasMode(!m_pureCanvasMode);
                return true;
            }
        }
    }

    // ===== Animator's Pegbar Flip-Scrubbing & Audio Waveform Strip Paint =====
    if (watched == m_pegbarFlipBtn) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                m_pegbarDragging = true;
                m_pegbarLastStepX = MCanvasCompat::eventGlobalPos(me).x();
                return true;
            }
        } else if (event->type() == QEvent::MouseMove && m_pegbarDragging) {
            auto *me = static_cast<QMouseEvent *>(event);
            const int curX = MCanvasCompat::eventGlobalPos(me).x();
            const int delta = curX - m_pegbarLastStepX;
            if (qAbs(delta) >= 14) {
                const int steps = delta / 14;
                m_pegbarLastStepX += steps * 14;
                QAction *a = findAction(steps > 0 ? QStringLiteral("next_frame") : QStringLiteral("previous_frame"));
                if (a) {
                    for (int i = 0; i < qAbs(steps); ++i) a->trigger();
                }
            }
            return true;
        } else if (event->type() == QEvent::MouseButtonRelease && m_pegbarDragging) {
            m_pegbarDragging = false;
            return true;
        }
    }

    if (watched == m_audioWaveStrip && event->type() == QEvent::Paint) {
        QPainter p(m_audioWaveStrip);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = m_audioWaveStrip->rect().adjusted(1, 1, -1, -1);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 10));
        p.drawRoundedRect(r, 6.0, 6.0);

        const QColor accent = MCanvasTheme::loadConfig().accentColor;
        const qreal labelW = 128.0;
        p.setPen(QColor("#D1D1D6"));
        QFont f(QStringLiteral("Inter"), 8, QFont::DemiBold);
        p.setFont(f);
        p.drawText(QRectF(r.left() + 8, r.top(), labelW - 10, r.height()),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(QStringLiteral("♪ ") + m_audioWaveTrackName, Qt::ElideRight, int(labelW - 12)));

        if (!m_audioWavePeaks.isEmpty()) {
            const qreal waveLeft = r.left() + labelW;
            const qreal waveW = qMax(20.0, r.right() - waveLeft - 8.0);
            const qreal step = waveW / qreal(m_audioWavePeaks.size());
            const qreal midY = r.center().y();
            const qreal maxHalf = r.height() * 0.42;
            p.setPen(QPen(accent.lighter(120), qMax(1.2, step * 0.55), Qt::SolidLine, Qt::RoundCap));
            for (int i = 0; i < m_audioWavePeaks.size(); ++i) {
                const qreal x = waveLeft + (i + 0.5) * step;
                const qreal h = m_audioWavePeaks[i] * maxHalf;
                p.drawLine(QPointF(x, midY - h), QPointF(x, midY + h));
            }
        }
        return true;
    }

    // ===== Vertical Drag Resize for Bottom Animation Drawer (Timeline & Curves) =====
    if (m_timelineResizing) {
        if (event->type() == QEvent::MouseMove) {
            auto *me = static_cast<QMouseEvent *>(event);
            const int dy = m_timelineResizeStartY - MCanvasCompat::eventGlobalPos(me).y();
            const int minH = 128;
            const int maxH = qMax(minH, int(m_mainWindow->height() * 0.72));
            m_timelineDrawerHeight = qBound(minH, m_timelineResizeStartH + dy, maxH);
            updateGeometry();
            return true;
        } else if (event->type() == QEvent::MouseButtonRelease) {
            m_timelineResizing = false;
            KSharedConfig::openConfig()->group(QStringLiteral("mCanvas")).writeEntry(
                QStringLiteral("AnimationDrawerHeight"), m_timelineDrawerHeight);
            return true;
        }
    } else if (watched == m_timelineResizeHandle && event->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && m_timelineDrawer && m_timelineDrawer->isVisible()) {
            m_timelineResizing = true;
            m_timelineResizeStartY = MCanvasCompat::eventGlobalPos(me).y();
            m_timelineResizeStartH = m_timelineDrawer->height();
            return true;
        }
    }

    // ===== Draggable & Snappable HUD Box Handling (MenuBox, ToolsBox, SlidersBox) =====
    auto detectHudBoxFor = [this](QObject *obj) -> HudBoxId {
        if (obj == m_leftGrip || obj == m_leftPill) return HudBoxId::MenuBox;
        if (obj == m_rightGrip || obj == m_rightPill) return HudBoxId::ToolsBox;
        if (obj == m_railGrip || obj == m_edgeRail) return HudBoxId::SlidersBox;
        return HudBoxId::None;
    };

    if (m_dragBoxId != HudBoxId::None) {
        if (event->type() == QEvent::MouseMove) {
            auto *me = static_cast<QMouseEvent *>(event);
            const QPoint gpos = MCanvasCompat::eventGlobalPos(me);
            if (!m_boxDragging && (gpos - m_dragStartGlobalPos).manhattanLength() >= 6) {
                m_boxDragging = true;
                closePopover();
                if (QFrame *box = boxWidget(m_dragBoxId)) {
                    box->raise();
                }
            }
            if (m_boxDragging) {
                if (QFrame *box = boxWidget(m_dragBoxId)) {
                    const QPoint delta = gpos - m_dragStartGlobalPos;
                    const QPoint newPos(
                        qBound(8, m_dragBoxStartPos.x() + delta.x(), qMax(8, m_mainWindow->width() - box->width() - 8)),
                        qBound(8, m_dragBoxStartPos.y() + delta.y(), qMax(8, m_mainWindow->height() - box->height() - 8)));
                    box->move(newPos);
                    m_pendingDockState = nearestBorderStateForPoint(box->geometry().center(), box->size());
                    if (m_snapPreview && m_showSnapGuides) {
                        m_snapPreview->setGeometry(previewRectForState(m_dragBoxId, m_pendingDockState));
                        m_snapPreview->show();
                        m_snapPreview->raise();
                        box->raise();
                    }
                }
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            const HudBoxId finishedId = m_dragBoxId;
            const bool wasDragging = m_boxDragging;
            m_dragBoxId = HudBoxId::None;
            m_boxDragging = false;
            if (m_snapPreview) {
                m_snapPreview->hide();
            }
            if (wasDragging) {
                setBoxDockState(finishedId, m_pendingDockState, true);
                updateGeometry();
                return true;
            }
        }
    } else if (event->type() == QEvent::MouseButtonPress) {
        const HudBoxId boxId = detectHudBoxFor(watched);
        if (boxId != HudBoxId::None) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                QFrame *box = boxWidget(boxId);
                if (box) {
                    m_dragBoxId = boxId;
                    m_boxDragging = false;
                    m_dragStartGlobalPos = MCanvasCompat::eventGlobalPos(me);
                    m_dragBoxStartPos = box->pos();
                    m_pendingDockState = boxDockState(boxId);
                    return true;
                }
            }
        }
    }

    // ColorDrop drag-to-fill interaction on the top-right Color Swatch button
    if (watched == m_colorBtn) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                m_colorPressActive = true;
                m_colorDragging = false;
                m_colorPressGlobalPos = MCanvasCompat::eventGlobalPos(me);
                return true;
            }
        } else if (event->type() == QEvent::MouseMove && m_colorPressActive) {
            auto *me = static_cast<QMouseEvent *>(event);
            const QPoint gpos = MCanvasCompat::eventGlobalPos(me);
            if (!m_colorDragging && (gpos - m_colorPressGlobalPos).manhattanLength() >= 10) {
                m_colorDragging = true;
                closePopover();
                QColor col("#FFFFFF");
                if (m_mainWindow->viewManager() && m_mainWindow->viewManager()->canvasResourceProvider()) {
                    col = m_mainWindow->viewManager()->canvasResourceProvider()->fgColor().toQColor();
                }
                m_colorDropBubble->setStyleSheet(QStringLiteral(
                    "background-color: %1; border: 3px solid #FFFFFF; border-radius: 19px;").arg(col.name()));
                m_colorDropBubble->show();
                m_colorDropBubble->raise();
            }
            if (m_colorDragging) {
                const QPoint local = m_mainWindow->mapFromGlobal(gpos);
                m_colorDropBubble->move(local.x() - 19, local.y() - 19);
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease && m_colorPressActive) {
            auto *me = static_cast<QMouseEvent *>(event);
            const bool wasDragging = m_colorDragging;
            m_colorPressActive = false;
            m_colorDragging = false;
            m_colorDropBubble->hide();
            if (wasDragging) {
                performColorDropAt(MCanvasCompat::eventGlobalPos(me));
            } else if (m_separateEraserEnabled && !m_usingSeparateEraser && m_brushTransparentColor) {
                // Clip Studio feel: tapping the Color swatch while in Transparent Color mode immediately switches back to painting color!
                activatePaintBrushTool(false, false);
            } else {
                openColorsPopover();
            }
            return true;
        }
    }

    // Canvas-level Quick Shortcuts: X (Swap Primary/Secondary Colors), Q (8-Sector Radial QuickMenu),
    // plus Clip Studio E (Separate Eraser) & C (Transparent Color) when Separate Eraser mode is ON!
    if (isCanvasVisible() &&
        !QApplication::activeModalWidget() && !QApplication::activePopupWidget() &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        auto *ke = static_cast<QKeyEvent *>(event);
        const bool plainKey = (ke->modifiers() == Qt::NoModifier) && !ke->isAutoRepeat();
        const int key = ke->key();
        const bool isMCanvasKey = (key == Qt::Key_Q || key == Qt::Key_X ||
                                   (m_separateEraserEnabled && (key == Qt::Key_E || key == Qt::Key_C)));
        if (plainKey && isMCanvasKey) {
            QWidget *fw = QApplication::focusWidget();
            const bool typingInField = fw && (qobject_cast<QLineEdit *>(fw) ||
                                              qobject_cast<QTextEdit *>(fw) ||
                                              qobject_cast<QPlainTextEdit *>(fw) ||
                                              fw->inherits("QAbstractSpinBox"));
            const bool belongsToMain = !fw || fw->window() == m_mainWindow;
            if (!typingInField && belongsToMain) {
                if (event->type() == QEvent::ShortcutOverride) {
                    event->accept();
                    return true;
                }
                if (key == Qt::Key_Q) {
                    if (m_radialMenu && m_radialMenu->isVisible()) {
                        m_radialMenu->hide();
                    } else {
                        openRadialMenuAtCursor();
                    }
                    return true;
                }
                if (key == Qt::Key_X) {
                    swapPrimarySecondaryColors();
                    return true;
                }
                if (key == Qt::Key_E && m_separateEraserEnabled) {
                    const bool isBrushTool = (KoToolManager::instance()->activeToolId() == QStringLiteral("KritaShape/KisToolBrush"));
                    if (isBrushTool && m_usingSeparateEraser) {
                        activatePaintBrushTool(false, false);
                    } else {
                        activateSeparateEraserTool(false);
                    }
                    return true;
                }
                if (key == Qt::Key_C && m_separateEraserEnabled) {
                    toggleTransparentColorMode();
                    return true;
                }
            }
        }
    }

    // ===== QuickShape (Draw & Hold Still 420ms to Snap Straight Line / Circle / Ellipse) =====
    if (m_quickShapeEnabled && isCanvasVisible() &&
        !QApplication::activeModalWidget() && !QApplication::activePopupWidget() &&
        (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonRelease)) {
        if (QWidget *cw = qobject_cast<QWidget *>(watched)) {
            const QString cls = QString::fromLatin1(cw->metaObject()->className());
            if (cls.contains(QStringLiteral("KisOpenGLCanvas")) || cls.contains(QStringLiteral("KisQPainterCanvas"))) {
                auto *me = static_cast<QMouseEvent *>(event);
                const QPointF lpos = MCanvasCompat::eventLocalPos(me);
                if (event->type() == QEvent::MouseButtonPress && me->button() == Qt::LeftButton &&
                    KoToolManager::instance()->activeToolId() == QStringLiteral("KritaShape/KisToolBrush")) {
                    m_qsTracking = true;
                    m_qsSnapped = false;
                    m_qsCanvasWidget = cw;
                    m_qsPoints.clear();
                    m_qsPoints.append(lpos);
                    m_qsLastAnchor = lpos;
                    if (m_quickShapeTimer) m_quickShapeTimer->stop();
                } else if (event->type() == QEvent::MouseMove && m_qsTracking && !m_qsSnapped && cw == m_qsCanvasWidget) {
                    if (m_qsPoints.isEmpty() || QLineF(m_qsPoints.last(), lpos).length() >= 2.5) {
                        m_qsPoints.append(lpos);
                    }
                    if (QLineF(m_qsLastAnchor, lpos).length() >= 5.0) {
                        m_qsLastAnchor = lpos;
                        if (m_quickShapeTimer) m_quickShapeTimer->start();
                    }
                } else if (event->type() == QEvent::MouseButtonRelease && m_qsTracking) {
                    m_qsTracking = false;
                    m_qsSnapped = false;
                    if (m_quickShapeTimer) m_quickShapeTimer->stop();
                }
            }
        }
    }

    // ===== Multi-Touch Gestures (2-Finger Undo, 3-Finger Redo, 4-Finger Pure Canvas, 1-Finger Hold Eyedropper) =====
    if (m_touchGesturesEnabled && isCanvasVisible() &&
        !QApplication::activeModalWidget() && !QApplication::activePopupWidget() &&
        (event->type() == QEvent::TouchBegin || event->type() == QEvent::TouchUpdate || event->type() == QEvent::TouchEnd)) {
        if (QWidget *cw = qobject_cast<QWidget *>(watched)) {
            const QString cls = QString::fromLatin1(cw->metaObject()->className());
            if (cls.contains(QStringLiteral("KisOpenGLCanvas")) || cls.contains(QStringLiteral("KisQPainterCanvas"))) {
                auto *te = static_cast<QTouchEvent *>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                const auto pts = te->points();
                const int nPts = int(pts.size());
                const QPointF firstPos = nPts > 0 ? pts.first().position() : QPointF();
                const QPoint firstGlobal = nPts > 0 ? pts.first().globalPosition().toPoint() : QPoint();
#else
                const auto pts = te->touchPoints();
                const int nPts = int(pts.size());
                const QPointF firstPos = nPts > 0 ? pts.first().pos() : QPointF();
                const QPoint firstGlobal = nPts > 0 ? pts.first().screenPos().toPoint() : QPoint();
#endif
                if (event->type() == QEvent::TouchBegin) {
                    m_touchMaxFingers = nPts;
                    m_touchMovedTooFar = false;
                    m_touchTimer.restart();
                    m_touchFirstPos = firstPos;
                    m_touchFirstGlobalPos = firstGlobal;
                    if (nPts == 1 && m_touchHoldEyedropTimer) {
                        m_touchHoldEyedropTimer->start();
                    }
                } else if (event->type() == QEvent::TouchUpdate) {
                    if (nPts > m_touchMaxFingers) {
                        m_touchMaxFingers = nPts;
                        if (m_touchHoldEyedropTimer) m_touchHoldEyedropTimer->stop();
                    }
                    if (nPts > 0 && QLineF(m_touchFirstPos, firstPos).length() > 24.0) {
                        m_touchMovedTooFar = true;
                        if (m_touchHoldEyedropTimer) m_touchHoldEyedropTimer->stop();
                    }
                } else if (event->type() == QEvent::TouchEnd) {
                    if (m_touchHoldEyedropTimer) m_touchHoldEyedropTimer->stop();
                    const qint64 elapsed = m_touchTimer.elapsed();
                    if (!m_touchMovedTooFar && elapsed <= 320 && m_touchMaxFingers >= 2) {
                        if (m_touchMaxFingers == 2) {
                            if (QAction *a = findAction(QStringLiteral("edit_undo"))) a->trigger();
                        } else if (m_touchMaxFingers == 3) {
                            if (QAction *a = findAction(QStringLiteral("edit_redo"))) a->trigger();
                        } else if (m_touchMaxFingers >= 4) {
                            setPureCanvasMode(!m_pureCanvasMode);
                        }
                    }
                    m_touchMaxFingers = 0;
                }
            }
        }
    }

    // Automatically apply frameless custom chrome + screen-clamped scrolling to every Krita dialog
    if (event->type() == QEvent::Show) {
        if (auto *dlg = qobject_cast<QDialog *>(watched)) {
            if (!dlg->property("mcanvasDecorated").toBool()) {
                decorateDialog(dlg);
            }
        }
    }

#ifndef Q_OS_ANDROID
    // Drag & 8-edge resize for frameless custom dialogs
    if (event->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            if (QWidget *w = qobject_cast<QWidget *>(watched)) {
                if (auto *dlg = qobject_cast<QDialog *>(w->window())) {
                    if (dlg->property("mcanvasFrameless").toBool() && dlg->windowHandle()) {
                        if (w->property("mcanvasDialogDragBar").toBool() ||
                            (w->parentWidget() && w->parentWidget()->property("mcanvasDialogDragBar").toBool() &&
                             !qobject_cast<QAbstractButton *>(w))) {
                            dlg->windowHandle()->startSystemMove();
                            return true;
                        }
                        const QPoint dlgPos = dlg->mapFromGlobal(MCanvasCompat::eventGlobalPos(me));
                        const Qt::Edges edges = resizeEdgesForWidget(dlg, dlgPos);
                        if (edges != Qt::Edges()) {
                            dlg->windowHandle()->startSystemResize(edges);
                            return true;
                        }
                    }
                }
            }
        }
    }

    // Draggable window-move grip on the top-right window controls pill
    if (watched == m_winMoveGrip || watched == m_winControlsPill) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            if (m_mainWindow->isMaximized()) {
                m_mainWindow->showNormal();
            } else {
                m_mainWindow->showMaximized();
            }
            return true;
        }
        if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton && m_mainWindow->windowHandle()) {
                m_mainWindow->windowHandle()->startSystemMove();
                return true;
            }
        }
    }

    // Native 8-edge window resize on frameless border
    if (event->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *>(event);
        QWidget *w = qobject_cast<QWidget *>(watched);
        if (w && w->window() == m_mainWindow && me->button() == Qt::LeftButton) {
            const QPoint localPos = m_mainWindow->mapFromGlobal(MCanvasCompat::eventGlobalPos(me));
            const Qt::Edges edges = resizeEdgesAt(localPos);
            if (edges != Qt::Edges() && m_mainWindow->windowHandle()) {
                m_mainWindow->windowHandle()->startSystemResize(edges);
                return true;
            }
        }
    }
#endif

    // Clicking / tapping / stylus-pressing outside any open unpinned popover immediately closes it!
    if (m_popover && m_popover->isVisible() && !m_popover->isPinned() &&
        !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) {
        bool isOutsidePress = false;
        QPoint globalPressPos;

        if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            globalPressPos = MCanvasCompat::eventGlobalPos(me);
            isOutsidePress = true;
        } else if (event->type() == QEvent::TabletPress) {
            auto *te = static_cast<QTabletEvent *>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            globalPressPos = te->globalPosition().toPoint();
#else
            globalPressPos = te->globalPos();
#endif
            isOutsidePress = true;
        } else if (event->type() == QEvent::TouchBegin) {
            auto *te = static_cast<QTouchEvent *>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            if (!te->points().isEmpty()) {
                globalPressPos = te->points().first().globalPosition().toPoint();
                isOutsidePress = true;
            }
#else
            if (!te->touchPoints().isEmpty()) {
                globalPressPos = te->touchPoints().first().screenPos().toPoint();
                isOutsidePress = true;
            }
#endif
        }

        if (isOutsidePress) {
            QWidget *w = qobject_cast<QWidget *>(watched);
            QWindow *winObj = qobject_cast<QWindow *>(watched);
            const bool belongsToMainWin =
                (w && w->window() == m_mainWindow) ||
                (winObj && m_mainWindow->windowHandle() &&
                 (winObj == m_mainWindow->windowHandle() || winObj->parent() == m_mainWindow->windowHandle()));

            if (belongsToMainWin) {
                const QPoint localPos = m_mainWindow->mapFromGlobal(globalPressPos);
                const bool insidePopover = m_popover->geometry().contains(localPos);
                // Keep HUD trigger pills excluded so tapping a pill's own toggle button toggles cleanly
                const bool insideTriggerPill =
                    (m_leftPill && m_leftPill->isVisible() && m_leftPill->geometry().contains(localPos)) ||
                    (m_rightPill && m_rightPill->isVisible() && m_rightPill->geometry().contains(localPos));

                if (!insidePopover && !insideTriggerPill) {
                    closePopover();
                }
            }
        }
    }

    return QObject::eventFilter(watched, event);
}
