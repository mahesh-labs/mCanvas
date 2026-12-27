/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_COMPAT_H
#define MCANVAS_COMPAT_H

#include <QMouseEvent>
#include <QPoint>
#include <QPointF>
#include <QtGlobal>

#define MCANVAS_APP_VERSION "1.0.0"
#define MCANVAS_GITHUB_REPO "mahesh-labs/mCanvas"

namespace MCanvasCompat {

inline QPoint eventGlobalPos(const QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->globalPosition().toPoint();
#else
    return e->globalPos();
#endif
}

inline QPointF eventLocalPos(const QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}

} // namespace MCanvasCompat

#endif // MCANVAS_COMPAT_H
