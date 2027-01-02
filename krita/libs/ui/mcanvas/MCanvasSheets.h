/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_SHEETS_H
#define MCANVAS_SHEETS_H

#include <QStringList>
#include <QWidget>
#include <functional>

class KisMainWindow;
class QAction;
class QDockWidget;
class QStackedWidget;

/**
 * 4-tab unified Actions popover replacing the traditional desktop menu bar:
 * File | Canvas | View | All Dockers (with Pin-to-Top-Right toggles + Auto-Save controls)
 */
class MCanvasActionsSheet : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasActionsSheet(KisMainWindow *mainWindow,
                                 bool edgeRailOnRight,
                                 bool autoSaveEnabled,
                                 int autoSaveIntervalSec,
                                 int themeMode,
                                 const QStringList &pinnedDockerIds,
                                 QWidget *parent = nullptr);

Q_SIGNALS:
    void requestClosePopover();
    void requestOpenDocker(QDockWidget *dock);
    void requestTogglePinDocker(const QString &dockerId);
    void requestResetHudLayout();
    void requestTogglePureCanvas();
    void requestSwitchToClassicUI();
    void requestSetAutoSave(bool enabled, int intervalSec);
    void requestSetThemeMode(int themeMode);
    void requestApplyWorkspacePreset(const QString &presetId);
    void requestToggleReferenceWindow();
    void requestToggleNavigatorWindow();
    void requestToggleGrayscaleCheck();
    void requestOpenSymmetryGuides();
    void requestOpenQuickAdjustments();
    void requestOpenRadialMenu();
    void requestExportSocialTimelapse();
    void requestStartTimelapseRecording();
    void requestStartScreenRecording();
    void requestQuickExportSheet();
    void requestSaveNow();
    void requestOpenPageProperties();

private:
    QAction *findAction(const QString &name) const;
    QWidget *createActionRow(const QString &label, const QString &actionName);
    QWidget *createCustomRow(const QString &label, const std::function<void()> &callback);
    QWidget *buildFileTab(bool autoSaveEnabled, int autoSaveIntervalSec);
    QWidget *buildCanvasTab();
    QWidget *buildViewTab(bool edgeRailOnRight, int themeMode);
    QWidget *buildDockersTab(const QStringList &pinnedDockerIds);

    KisMainWindow *m_mainWindow {nullptr};
    QStackedWidget *m_stack {nullptr};
};

/**
 * Dedicated popover launched from the "+" button in the top-right pill
 * to quickly add/remove dockers from the top-right drawing toolbar.
 */
class MCanvasDockerPickerSheet : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasDockerPickerSheet(KisMainWindow *mainWindow,
                                      const QStringList &pinnedDockerIds,
                                      QWidget *parent = nullptr);

Q_SIGNALS:
    void requestTogglePinDocker(const QString &dockerId);
    void requestOpenDocker(QDockWidget *dock);
};

/**
 * Searchable Adjustments & Filters popover giving direct access to every
 * installed Krita filter & adjustment (including G'MIC if available).
 */
class MCanvasFiltersSheet : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasFiltersSheet(KisMainWindow *mainWindow, QWidget *parent = nullptr);

Q_SIGNALS:
    void requestClosePopover();

private:
    KisMainWindow *m_mainWindow {nullptr};
};

/**
 * Compact touch-friendly Tools grid replacing the crowded desktop toolbox.
 */
class MCanvasToolsSheet : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasToolsSheet(KisMainWindow *mainWindow, QWidget *parent = nullptr);

Q_SIGNALS:
    void requestClosePopover();
    void requestOpenFullToolBox();

private:
    KisMainWindow *m_mainWindow {nullptr};
};

#endif // MCANVAS_SHEETS_H
