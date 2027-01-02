/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_THEME_H
#define MCANVAS_THEME_H

#include <QColor>
#include <QObject>
#include <QString>
#include <QWidget>

namespace MCanvasTheme {

enum ThemeMode {
    ObsidianDark = 0,
    OledBlack = 1,
    StudioLight = 2
};

struct StyleConfig {
    int themeMode {ObsidianDark};
    QColor accentColor {QColor(QStringLiteral("#3B82F6"))};
    int boxRadius {20};          // 0..28 px
    int hudOpacityPercent {92};  // 55..100 %
    int hudButtonSize {36};      // 30..46 px
    bool showSnapGuides {true};
    bool separateEraserMode {true}; // Default true = Clip Studio separate eraser + transparent color swatch; false = Krita shared eraser mode
    bool quickShapeEnabled {true};
    bool touchGesturesEnabled {true};
    QString customSyncFolder;
};

class Notifier : public QObject
{
    Q_OBJECT
public:
    static Notifier *instance();
    void notifyChanged();
    void notifyResetHudLayout();

Q_SIGNALS:
    void styleChanged();
    void resetHudLayoutRequested();

private:
    explicit Notifier(QObject *parent = nullptr);
};

StyleConfig loadConfig();
void saveConfig(const StyleConfig &cfg);
StyleConfig defaultConfig();

QString globalStyleSheet(const StyleConfig &cfg);
QString globalStyleSheet(int themeMode = ObsidianDark);
QString commandBarStyleSheet();
void applyToWindow(QWidget *window, const StyleConfig &cfg);
void applyToWindow(QWidget *window, int themeMode = ObsidianDark);
void clearFromWindow(QWidget *window);

} // namespace MCanvasTheme

#endif // MCANVAS_THEME_H
