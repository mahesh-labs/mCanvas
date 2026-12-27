/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_ICONS_H
#define MCANVAS_ICONS_H

#include <QColor>
#include <QIcon>
#include <QString>

/**
 * Self-contained, resolution-independent vector icon renderer for mCanvas.
 * Guarantees every studio button (Layers, Close, Pin, Brush, Eraser, Menu,
 * Timeline, Curves, Search, Notifications, Dockers, etc.) renders crisply on
 * Android, Linux, Windows, and macOS with zero dependency on host system icon
 * themes (like Breeze) or missing Unicode font glyphs.
 */
namespace MCanvasIcons {

QIcon icon(const QString &name, bool lightTheme = false, int px = 22);
QIcon iconTinted(const QString &name, const QColor &color, int px = 22);
QString iconKeyForDocker(const QString &dockerId);

} // namespace MCanvasIcons

#endif // MCANVAS_ICONS_H
