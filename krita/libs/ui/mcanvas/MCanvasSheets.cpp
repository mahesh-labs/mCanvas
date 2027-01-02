/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasSheets.h"

#include "KisMainWindow.h"
#include "KisViewManager.h"
#include "kactioncollection.h"

#include <KoToolManager.h>

#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QScrollArea *makeScrollArea(QWidget *content, QWidget *parent)
{
    auto *scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    scroll->setWidget(content);
    return scroll;
}

QLabel *makeSectionLabel(const QString &text, QWidget *parent)
{
    auto *lbl = new QLabel(text.toUpper(), parent);
    lbl->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 11px; font-weight: 700; letter-spacing: 0.8px; "
        "padding: 8px 4px 2px 4px; background: transparent;"));
    return lbl;
}

} // namespace

// ============================================================================
// MCanvasActionsSheet
// ============================================================================

MCanvasActionsSheet::MCanvasActionsSheet(KisMainWindow *mainWindow,
                                         bool edgeRailOnRight,
                                         bool autoSaveEnabled,
                                         int autoSaveIntervalSec,
                                         int themeMode,
                                         const QStringList &pinnedDockerIds,
                                         QWidget *parent)
    : QWidget(parent)
    , m_mainWindow(mainWindow)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(2, 2, 2, 2);
    root->setSpacing(10);

    // ===== 1-Tap Quick Actions Strip (most common actions with zero scrolling) =====
    auto *quickGrid = new QGridLayout();
    quickGrid->setContentsMargins(0, 0, 0, 0);
    quickGrid->setSpacing(6);

    auto addQuickTile = [this, quickGrid](int idx,
                                          const QString &label,
                                          const QString &fallbackGlyph,
                                          const QString &actionName,
                                          const std::function<void()> &customFn = nullptr) {
        auto *tile = new QToolButton(this);
        tile->setObjectName(QStringLiteral("mcanvasQuickTile"));
        tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        tile->setFixedHeight(50);
        tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);

        QAction *act = actionName.isEmpty() ? nullptr : findAction(actionName);
        if (act && !act->icon().isNull()) {
            tile->setIcon(act->icon());
            tile->setIconSize(QSize(18, 18));
            tile->setText(label);
        } else {
            tile->setToolButtonStyle(Qt::ToolButtonTextOnly);
            tile->setText(fallbackGlyph + QStringLiteral("\n") + label);
        }

        if (customFn) {
            connect(tile, &QToolButton::clicked, this, [this, customFn]() {
                Q_EMIT requestClosePopover();
                customFn();
            });
        } else if (act) {
            tile->setEnabled(act->isEnabled());
            connect(tile, &QToolButton::clicked, this, [this, act]() {
                Q_EMIT requestClosePopover();
                act->trigger();
            });
        } else {
            tile->setEnabled(false);
        }
        quickGrid->addWidget(tile, idx / 3, idx % 3);
    };

    addQuickTile(0, tr("New"), QStringLiteral("＋"), QStringLiteral("file_new"));
    addQuickTile(1, tr("Save"), QStringLiteral("💾"), QStringLiteral("file_save"));
    addQuickTile(2, tr("Export"), QStringLiteral("↗"), QStringLiteral("file_export_file"));
    addQuickTile(3, tr("Render"), QStringLiteral("🎬"), QStringLiteral("render_animation"));
    addQuickTile(4, tr("Pure HUD"), QStringLiteral("⛶"), QString(), [this]() {
        Q_EMIT requestTogglePureCanvas();
    });
    addQuickTile(5, tr("Settings"), QStringLiteral("⚙"), QStringLiteral("options_configure"));
    root->addLayout(quickGrid);

    auto *segFrame = new QFrame(this);
    segFrame->setStyleSheet(QStringLiteral(
        "background-color: #111116; border-radius: 12px; padding: 3px;"));
    auto *segLayout = new QHBoxLayout(segFrame);
    segLayout->setContentsMargins(3, 3, 3, 3);
    segLayout->setSpacing(4);

    auto *btnGroup = new QButtonGroup(this);
    btnGroup->setExclusive(true);

    const QStringList tabNames = {tr("File"), tr("Canvas"), tr("View"), tr("Dockers")};
    m_stack = new QStackedWidget(this);

    for (int i = 0; i < tabNames.size(); ++i) {
        auto *btn = new QPushButton(tabNames[i], segFrame);
        btn->setObjectName(QStringLiteral("mcanvasSegBtn"));
        btn->setCheckable(true);
        if (i == 0) {
            btn->setChecked(true);
        }
        btnGroup->addButton(btn, i);
        segLayout->addWidget(btn, 1);
    }

    connect(btnGroup, &QButtonGroup::idClicked, m_stack, &QStackedWidget::setCurrentIndex);

    m_stack->addWidget(buildFileTab(autoSaveEnabled, autoSaveIntervalSec));
    m_stack->addWidget(buildCanvasTab());
    m_stack->addWidget(buildViewTab(edgeRailOnRight, themeMode));
    m_stack->addWidget(buildDockersTab(pinnedDockerIds));

    root->addWidget(segFrame);
    root->addWidget(m_stack, 1);
}

QAction *MCanvasActionsSheet::findAction(const QString &name) const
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

QWidget *MCanvasActionsSheet::createActionRow(const QString &label, const QString &actionName)
{
    QAction *action = findAction(actionName);
    auto *btn = new QPushButton(this);
    btn->setObjectName(QStringLiteral("mcanvasRowBtn"));

    QString display = label;
    if (action) {
        const QString shortcut = action->shortcut().toString(QKeySequence::NativeText);
        if (!shortcut.isEmpty()) {
            display = QStringLiteral("%1   [%2]").arg(label, shortcut);
        }
        if (!action->icon().isNull()) {
            btn->setIcon(action->icon());
            btn->setIconSize(QSize(18, 18));
        }
        btn->setEnabled(action->isEnabled());
        connect(btn, &QPushButton::clicked, this, [this, action]() {
            Q_EMIT requestClosePopover();
            action->trigger();
        });
    } else {
        btn->setEnabled(false);
    }

    btn->setText(display);
    return btn;
}

QWidget *MCanvasActionsSheet::createCustomRow(const QString &label, const std::function<void()> &callback)
{
    auto *btn = new QPushButton(label, this);
    btn->setObjectName(QStringLiteral("mcanvasRowBtn"));
    connect(btn, &QPushButton::clicked, this, [callback]() {
        callback();
    });
    return btn;
}

QWidget *MCanvasActionsSheet::buildFileTab(bool autoSaveEnabled, int autoSaveIntervalSec)
{
    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(2, 2, 2, 6);
    layout->setSpacing(6);

    layout->addWidget(makeSectionLabel(tr("Auto-Save"), container));
    auto *autoCard = new QFrame(container);
    autoCard->setStyleSheet(QStringLiteral(
        "QFrame { background-color: rgba(255,255,255,8); border: 1px solid rgba(255,255,255,12); border-radius: 11px; }"));
    auto *autoLayout = new QHBoxLayout(autoCard);
    autoLayout->setContentsMargins(10, 8, 10, 8);
    autoLayout->setSpacing(8);

    auto *autoCheck = new QCheckBox(tr("Auto-Save"), autoCard);
    autoCheck->setChecked(autoSaveEnabled);

    auto *intervalCombo = new QComboBox(autoCard);
    intervalCombo->addItem(tr("30s"), 30);
    intervalCombo->addItem(tr("1 min"), 60);
    intervalCombo->addItem(tr("2 min"), 120);
    intervalCombo->addItem(tr("5 min"), 300);
    int idx = intervalCombo->findData(autoSaveIntervalSec);
    intervalCombo->setCurrentIndex(idx >= 0 ? idx : 1);
    intervalCombo->setEnabled(autoSaveEnabled);

    auto emitAutoSave = [this, autoCheck, intervalCombo]() {
        intervalCombo->setEnabled(autoCheck->isChecked());
        Q_EMIT requestSetAutoSave(autoCheck->isChecked(), intervalCombo->currentData().toInt());
    };
    connect(autoCheck, &QCheckBox::toggled, this, emitAutoSave);
    connect(intervalCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, emitAutoSave);

    autoLayout->addWidget(autoCheck, 1);
    autoLayout->addWidget(intervalCombo);
    layout->addWidget(autoCard);

    layout->addWidget(makeSectionLabel(tr("Document"), container));
    layout->addWidget(createActionRow(tr("New Canvas"), QStringLiteral("file_new")));
    layout->addWidget(createActionRow(tr("Open File…"), QStringLiteral("file_open")));
    layout->addWidget(createCustomRow(
        tr("Save Now"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestSaveNow();
        }));
    layout->addWidget(createActionRow(tr("Save As…"), QStringLiteral("file_save_as")));
    layout->addWidget(createActionRow(tr("Export Image…"), QStringLiteral("file_export_file")));
    layout->addWidget(createCustomRow(
        tr("Quick Export & Share (PNG / Social JPG / Copy)…"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestQuickExportSheet();
        }));
    layout->addWidget(createActionRow(tr("Export PDF…"), QStringLiteral("file_export_pdf")));
    layout->addWidget(createActionRow(tr("Render Animation…"), QStringLiteral("render_animation")));

    layout->addWidget(makeSectionLabel(tr("Studio Recorder"), container));
    layout->addWidget(createCustomRow(
        tr("● Record Canvas Timelapse (Clean Strokes)"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestStartTimelapseRecording();
        }));
    layout->addWidget(createCustomRow(
        tr("● Record Live Screen (Real-Time Window)"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestStartScreenRecording();
        }));
    layout->addWidget(createCustomRow(
        tr("Export Recorded Timelapse / Video (16:9 / 9:16)…"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestExportSocialTimelapse();
        }));
    layout->addWidget(createActionRow(tr("Close Document"), QStringLiteral("file_close")));

    layout->addWidget(makeSectionLabel(tr("App & Resources"), container));
    layout->addWidget(createActionRow(tr("Manage Brush Bundles…"), QStringLiteral("manage_bundles")));
    layout->addWidget(createActionRow(tr("Preferences…"), QStringLiteral("options_configure")));
    layout->addStretch(1);

    return makeScrollArea(container, this);
}

QWidget *MCanvasActionsSheet::buildCanvasTab()
{
    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(2, 2, 2, 6);
    layout->setSpacing(6);

    layout->addWidget(makeSectionLabel(tr("Edit & Clipboard"), container));
    layout->addWidget(createActionRow(tr("Cut"), QStringLiteral("edit_cut")));
    layout->addWidget(createActionRow(tr("Copy"), QStringLiteral("edit_copy")));
    layout->addWidget(createActionRow(tr("Copy Merged"), QStringLiteral("copy_merged")));
    layout->addWidget(createActionRow(tr("Paste"), QStringLiteral("edit_paste")));
    layout->addWidget(createActionRow(tr("Clear Layer / Selection"), QStringLiteral("clear")));

    layout->addWidget(makeSectionLabel(tr("Canvas & Image"), container));
    layout->addWidget(createCustomRow(
        tr("Page Properties (Paper, Guides & Size)…"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestOpenPageProperties();
        }));
    layout->addWidget(createCustomRow(
        tr("Quick Adjustments (Hue / Saturation / Blur)…"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestOpenQuickAdjustments();
        }));
    layout->addWidget(createCustomRow(
        tr("Symmetry & Perspective Guides…"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestOpenSymmetryGuides();
        }));
    layout->addWidget(createActionRow(tr("Resize Image…"), QStringLiteral("imagesize")));
    layout->addWidget(createActionRow(tr("Resize Canvas…"), QStringLiteral("canvassize")));
    layout->addWidget(createActionRow(tr("Trim to Image Size"), QStringLiteral("trim_to_image")));
    layout->addWidget(createActionRow(tr("Flip Image Horizontally"), QStringLiteral("mirrorImageHorizontal")));
    layout->addWidget(createActionRow(tr("Flip Image Vertically"), QStringLiteral("mirrorImageVertical")));
    layout->addWidget(createActionRow(tr("Rotate Image…"), QStringLiteral("rotateimage")));
    layout->addWidget(createActionRow(tr("Image Properties…"), QStringLiteral("image_properties")));
    layout->addStretch(1);

    return makeScrollArea(container, this);
}

QWidget *MCanvasActionsSheet::buildViewTab(bool edgeRailOnRight, int themeMode)
{
    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(2, 2, 2, 6);
    layout->setSpacing(6);

    layout->addWidget(makeSectionLabel(tr("Appearance Theme"), container));
    auto *themeFrame = new QFrame(container);
    themeFrame->setStyleSheet(QStringLiteral(
        "background-color: rgba(255,255,255,8); border-radius: 12px; padding: 3px;"));
    auto *themeLayout = new QHBoxLayout(themeFrame);
    themeLayout->setContentsMargins(3, 3, 3, 3);
    themeLayout->setSpacing(4);
    auto *themeGroup = new QButtonGroup(themeFrame);
    themeGroup->setExclusive(true);
    const QStringList themeLabels = {tr("Obsidian"), tr("OLED Black"), tr("Light")};
    for (int i = 0; i < themeLabels.size(); ++i) {
        auto *tBtn = new QPushButton(themeLabels[i], themeFrame);
        tBtn->setObjectName(QStringLiteral("mcanvasSegBtn"));
        tBtn->setCheckable(true);
        tBtn->setChecked(themeMode == i);
        themeGroup->addButton(tBtn, i);
        themeLayout->addWidget(tBtn, 1);
    }
    connect(themeGroup, &QButtonGroup::idClicked, this, &MCanvasActionsSheet::requestSetThemeMode);
    layout->addWidget(themeFrame);

    layout->addWidget(makeSectionLabel(tr("Studio Companion & Checks"), container));
    layout->addWidget(createCustomRow(
        tr("Floating Reference Image Window"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestToggleReferenceWindow();
        }));
    layout->addWidget(createCustomRow(
        tr("Floating Live Navigator (Value & Mirror)"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestToggleNavigatorWindow();
        }));
    layout->addWidget(createCustomRow(
        tr("Symmetry & Perspective Guides…"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestOpenSymmetryGuides();
        }));
    layout->addWidget(createCustomRow(
        tr("Grayscale Value Check (Toggle)"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestToggleGrayscaleCheck();
        }));
    layout->addWidget(createCustomRow(
        tr("Open Radial QuickMenu  [Q]"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestOpenRadialMenu();
        }));

    layout->addWidget(makeSectionLabel(tr("One-Click Studio Layouts"), container));
    auto *wsGrid = new QGridLayout();
    wsGrid->setContentsMargins(0, 0, 0, 0);
    wsGrid->setSpacing(6);
    const QList<QPair<QString, QString>> wsPresets = {
        {QStringLiteral("illustration"), tr("Illustration")},
        {QStringLiteral("animation"),    tr("2D Animation")},
        {QStringLiteral("lefthanded"),   tr("Left-Handed")},
        {QStringLiteral("minimal"),      tr("Minimal Focus")},
    };
    for (int i = 0; i < wsPresets.size(); ++i) {
        auto *b = new QPushButton(wsPresets[i].second, container);
        b->setObjectName(QStringLiteral("mcanvasChipBtn"));
        connect(b, &QPushButton::clicked, this, [this, id = wsPresets[i].first]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestApplyWorkspacePreset(id);
        });
        wsGrid->addWidget(b, i / 2, i % 2);
    }
    layout->addLayout(wsGrid);

    layout->addWidget(makeSectionLabel(tr("Canvas View"), container));
    layout->addWidget(createActionRow(tr("Fit Canvas to Screen"), QStringLiteral("zoom_to_fit")));
    layout->addWidget(createActionRow(tr("Actual Pixels (100%)"), QStringLiteral("zoom_to_100pct")));
    layout->addWidget(createActionRow(tr("Mirror View"), QStringLiteral("mirror_canvas")));
    layout->addWidget(createActionRow(tr("Reset Rotation"), QStringLiteral("reset_canvas_rotation")));
    layout->addWidget(createActionRow(tr("Toggle Grid"), QStringLiteral("view_grid")));
    layout->addWidget(createActionRow(tr("Toggle Pixel Grid"), QStringLiteral("view_pixel_grid")));
    layout->addWidget(createActionRow(tr("Toggle Guides"), QStringLiteral("view_show_guides")));
    layout->addWidget(createActionRow(tr("Wrap-Around Mode"), QStringLiteral("wrap_around_mode")));
    layout->addWidget(createActionRow(tr("Fullscreen"), QStringLiteral("fullscreen")));

    layout->addWidget(makeSectionLabel(tr("mCanvas Interface"), container));
    layout->addWidget(createActionRow(tr("Accent Color, Radius & mCanvas Settings…"), QStringLiteral("options_configure")));
    layout->addWidget(createCustomRow(
        tr("Pure Canvas Mode (Hide Floating HUD)"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestTogglePureCanvas();
        }));
    layout->addWidget(createCustomRow(
        tr("Reset Draggable HUD Box Positions"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestResetHudLayout();
        }));
    layout->addWidget(createCustomRow(
        tr("Switch to Classic Desktop UI"),
        [this]() {
            Q_EMIT requestClosePopover();
            Q_EMIT requestSwitchToClassicUI();
        }));
    Q_UNUSED(edgeRailOnRight);
    layout->addStretch(1);

    return makeScrollArea(container, this);
}

QWidget *MCanvasActionsSheet::buildDockersTab(const QStringList &pinnedDockerIds)
{
    auto *picker = new MCanvasDockerPickerSheet(m_mainWindow, pinnedDockerIds, this);
    connect(picker, &MCanvasDockerPickerSheet::requestOpenDocker, this, &MCanvasActionsSheet::requestOpenDocker);
    connect(picker, &MCanvasDockerPickerSheet::requestTogglePinDocker, this, &MCanvasActionsSheet::requestTogglePinDocker);
    return picker;
}

// ============================================================================
// MCanvasDockerPickerSheet
// ============================================================================

MCanvasDockerPickerSheet::MCanvasDockerPickerSheet(KisMainWindow *mainWindow,
                                                   const QStringList &pinnedDockerIds,
                                                   QWidget *parent)
    : QWidget(parent)
{
    auto *wrapperLayout = new QVBoxLayout(this);
    wrapperLayout->setContentsMargins(0, 0, 0, 0);
    wrapperLayout->setSpacing(8);

    auto *hint = new QLabel(tr("Tap a panel to open it, or tap + / ✓ to pin/remove it in the top-right bar."), this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #8E8E93; font-size: 11px; padding: 0 2px; background: transparent;"));
    wrapperLayout->addWidget(hint);

    auto *search = new QLineEdit(this);
    search->setObjectName(QStringLiteral("mcanvasSearch"));
    search->setPlaceholderText(tr("Filter all Krita panels & dockers…"));
    search->setClearButtonEnabled(true);
    wrapperLayout->addWidget(search);

    auto *listContainer = new QWidget(this);
    auto *listLayout = new QVBoxLayout(listContainer);
    listLayout->setContentsMargins(2, 2, 2, 6);
    listLayout->setSpacing(5);

    QList<QDockWidget *> docks = mainWindow ? mainWindow->dockWidgets() : QList<QDockWidget *>();
    std::sort(docks.begin(), docks.end(), [](QDockWidget *a, QDockWidget *b) {
        return a->windowTitle().remove(QLatin1Char('&')).compare(
                   b->windowTitle().remove(QLatin1Char('&')), Qt::CaseInsensitive) < 0;
    });

    QList<QPair<QString, QWidget *>> rowWidgets;
    for (QDockWidget *dock : docks) {
        if (!dock) {
            continue;
        }
        const QString title = dock->windowTitle().remove(QLatin1Char('&'));
        if (title.isEmpty()) {
            continue;
        }
        const QString dockId = dock->objectName();

        auto *row = new QWidget(listContainer);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(6);

        auto *openBtn = new QPushButton(title, row);
        openBtn->setObjectName(QStringLiteral("mcanvasRowBtn"));
        connect(openBtn, &QPushButton::clicked, this, [this, dock]() {
            Q_EMIT requestOpenDocker(dock);
        });

        auto *pinBtn = new QToolButton(row);
        pinBtn->setObjectName(QStringLiteral("mcanvasPinDockerBtn"));
        pinBtn->setCheckable(true);
        const bool isPinned = pinnedDockerIds.contains(dockId);
        pinBtn->setChecked(isPinned);
        pinBtn->setText(isPinned ? QStringLiteral("✓") : QStringLiteral("+"));
        pinBtn->setToolTip(isPinned ? tr("Remove from top-right bar") : tr("Add to top-right bar"));
        connect(pinBtn, &QToolButton::toggled, this, [this, pinBtn, dockId](bool checked) {
            pinBtn->setText(checked ? QStringLiteral("✓") : QStringLiteral("+"));
            pinBtn->setToolTip(checked ? tr("Remove from top-right bar") : tr("Add to top-right bar"));
            Q_EMIT requestTogglePinDocker(dockId);
        });

        rowLayout->addWidget(openBtn, 1);
        rowLayout->addWidget(pinBtn);
        listLayout->addWidget(row);
        rowWidgets.append({title, row});
    }
    listLayout->addStretch(1);

    connect(search, &QLineEdit::textChanged, this, [rowWidgets](const QString &q) {
        const QString needle = q.trimmed();
        for (const auto &pair : rowWidgets) {
            pair.second->setVisible(needle.isEmpty() || pair.first.contains(needle, Qt::CaseInsensitive));
        }
    });

    wrapperLayout->addWidget(makeScrollArea(listContainer, this), 1);
}

// ============================================================================
// MCanvasFiltersSheet
// ============================================================================

MCanvasFiltersSheet::MCanvasFiltersSheet(KisMainWindow *mainWindow, QWidget *parent)
    : QWidget(parent)
    , m_mainWindow(mainWindow)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(2, 2, 2, 2);
    root->setSpacing(8);

    auto *search = new QLineEdit(this);
    search->setObjectName(QStringLiteral("mcanvasSearch"));
    search->setPlaceholderText(tr("Search adjustments & filters…"));
    search->setClearButtonEnabled(true);
    root->addWidget(search);

    auto *content = new QWidget(this);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(2, 2, 2, 6);
    layout->setSpacing(5);

    QList<QAction *> allFilters;
    auto collectFrom = [&allFilters](KisKActionCollection *col) {
        if (!col) {
            return;
        }
        const QList<QAction *> acts = col->actions();
        for (QAction *a : acts) {
            if (!a) {
                continue;
            }
            const QString objName = a->objectName();
            if (objName.startsWith(QStringLiteral("krita_filter_")) ||
                objName.contains(QStringLiteral("gmic"), Qt::CaseInsensitive)) {
                if (!allFilters.contains(a)) {
                    allFilters.append(a);
                }
            }
        }
    };

    if (m_mainWindow) {
        collectFrom(m_mainWindow->actionCollection());
        if (m_mainWindow->viewManager()) {
            collectFrom(m_mainWindow->viewManager()->actionCollection());
        }
    }

    std::sort(allFilters.begin(), allFilters.end(), [](QAction *a, QAction *b) {
        return a->text().remove(QLatin1Char('&')).compare(
                   b->text().remove(QLatin1Char('&')), Qt::CaseInsensitive) < 0;
    });

    const QStringList featuredIds = {
        QStringLiteral("krita_filter_hsvadjustment"),
        QStringLiteral("krita_filter_colorbalance"),
        QStringLiteral("krita_filter_levels"),
        QStringLiteral("krita_filter_perchannel"),
        QStringLiteral("krita_filter_brightnesscontrast"),
        QStringLiteral("krita_filter_gaussian blur"),
        QStringLiteral("krita_filter_desaturate"),
        QStringLiteral("krita_filter_invert"),
    };

    QList<QPair<QString, QPushButton *>> searchableRows;

    QLabel *quickHeader = makeSectionLabel(tr("Quick Adjustments"), content);
    layout->addWidget(quickHeader);

    int quickAdded = 0;
    for (const QString &id : featuredIds) {
        for (QAction *a : allFilters) {
            if (a->objectName() == id) {
                const QString cleanText = a->text().remove(QLatin1Char('&'));
                auto *btn = new QPushButton(cleanText, content);
                btn->setObjectName(QStringLiteral("mcanvasRowBtn"));
                btn->setEnabled(a->isEnabled());
                connect(btn, &QPushButton::clicked, this, [this, a]() {
                    Q_EMIT requestClosePopover();
                    a->trigger();
                });
                layout->addWidget(btn);
                searchableRows.append({cleanText, btn});
                ++quickAdded;
                break;
            }
        }
    }
    if (quickAdded == 0) {
        quickHeader->hide();
    }

    layout->addWidget(makeSectionLabel(tr("All Filters & Effects (%1)").arg(allFilters.size()), content));

    for (QAction *a : allFilters) {
        const QString cleanText = a->text().remove(QLatin1Char('&'));
        if (cleanText.isEmpty()) {
            continue;
        }
        auto *btn = new QPushButton(cleanText, content);
        btn->setObjectName(QStringLiteral("mcanvasRowBtn"));
        btn->setEnabled(a->isEnabled());
        connect(btn, &QPushButton::clicked, this, [this, a]() {
            Q_EMIT requestClosePopover();
            a->trigger();
        });
        layout->addWidget(btn);
        searchableRows.append({cleanText, btn});
    }

    if (allFilters.isEmpty()) {
        auto *empty = new QLabel(tr("Open a canvas to use Adjustments & Filters."), content);
        empty->setStyleSheet(QStringLiteral("color: #8E8E93; padding: 14px; background: transparent;"));
        empty->setWordWrap(true);
        layout->addWidget(empty);
    }

    layout->addStretch(1);

    connect(search, &QLineEdit::textChanged, this, [searchableRows](const QString &q) {
        const QString needle = q.trimmed();
        for (const auto &pair : searchableRows) {
            pair.second->setVisible(needle.isEmpty() || pair.first.contains(needle, Qt::CaseInsensitive));
        }
    });

    root->addWidget(makeScrollArea(content, this), 1);
}

// ============================================================================
// MCanvasToolsSheet
// ============================================================================

MCanvasToolsSheet::MCanvasToolsSheet(KisMainWindow *mainWindow, QWidget *parent)
    : QWidget(parent)
    , m_mainWindow(mainWindow)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(2, 2, 2, 2);
    root->setSpacing(10);

    struct ToolEntry {
        QString label;
        QString toolId;
    };

    const QList<ToolEntry> tools = {
        {tr("Brush"), QStringLiteral("KritaShape/KisToolBrush")},
        {tr("Fill"), QStringLiteral("KritaFill/KisToolFill")},
        {tr("Gradient"), QStringLiteral("KritaFill/KisToolGradient")},
        {tr("Transform"), QStringLiteral("KisToolTransform")},
        {tr("Move"), QStringLiteral("KritaTransform/KisToolMove")},
        {tr("Crop"), QStringLiteral("KisToolCrop")},
        {tr("Freehand Sel"), QStringLiteral("KisToolSelectOutline")},
        {tr("Rect Select"), QStringLiteral("KisToolSelectRectangular")},
        {tr("Magic Wand"), QStringLiteral("KisToolSelectContiguous")},
        {tr("Line"), QStringLiteral("KritaShape/KisToolLine")},
        {tr("Rectangle"), QStringLiteral("KritaShape/KisToolRectangle")},
        {tr("Ellipse"), QStringLiteral("KritaShape/KisToolEllipse")},
        {tr("Bezier Path"), QStringLiteral("KisToolPath")},
        {tr("Text"), QStringLiteral("SvgTextTool")},
        {tr("Eyedropper"), QStringLiteral("KritaSelected/KisToolColorSampler")},
        {tr("Vector Select"), QStringLiteral("InteractionTool")},
        {tr("Assistants"), QStringLiteral("KisAssistantTool")},
        {tr("Reference"), QStringLiteral("ToolReferenceImages")},
    };

    auto *gridWidget = new QWidget(this);
    auto *grid = new QGridLayout(gridWidget);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(6);

    const QString activeId = KoToolManager::instance()->activeToolId();
    int idx = 0;
    for (const ToolEntry &t : tools) {
        auto *btn = new QPushButton(t.label, gridWidget);
        btn->setObjectName(QStringLiteral("mcanvasChipBtn"));
        btn->setCheckable(true);
        btn->setChecked(activeId == t.toolId);
        if (activeId == t.toolId) {
            btn->setStyleSheet(QStringLiteral(
                "background-color: #3B82F6; color: #FFFFFF; border: none; "
                "border-radius: 12px; padding: 10px 8px; font-size: 12px; font-weight: 600;"));
        } else {
            btn->setStyleSheet(QStringLiteral(
                "QPushButton { background-color: rgba(255,255,255,10); color: #F2F2F7; "
                "border: 1px solid rgba(255,255,255,14); border-radius: 12px; "
                "padding: 10px 8px; font-size: 12px; font-weight: 500; }"
                "QPushButton:hover { background-color: rgba(255,255,255,24); border-color: #3B82F6; }"));
        }
        connect(btn, &QPushButton::clicked, this, [this, toolId = t.toolId]() {
            KoToolManager::instance()->switchToolRequested(toolId);
            Q_EMIT requestClosePopover();
        });
        grid->addWidget(btn, idx / 3, idx % 3);
        ++idx;
    }

    root->addWidget(makeScrollArea(gridWidget, this), 1);

    auto *fullToolboxBtn = new QPushButton(tr("Open Complete ToolBox…"), this);
    fullToolboxBtn->setObjectName(QStringLiteral("mcanvasRowBtn"));
    connect(fullToolboxBtn, &QPushButton::clicked, this, &MCanvasToolsSheet::requestOpenFullToolBox);
    root->addWidget(fullToolboxBtn);
}
