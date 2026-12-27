/*
 *  SPDX-FileCopyrightText: 2015 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef __TIMELINE_FRAMES_ITEM_DELEGATE_H
#define __TIMELINE_FRAMES_ITEM_DELEGATE_H

#include <QCache>
#include <QItemDelegate>
#include <QPersistentModelIndex>
#include <QQueue>
#include <QSet>
#include <QTimer>


class KisAnimTimelineFrameDelegate : public QItemDelegate
{
    Q_OBJECT
public:
    enum ThumbnailMode {
        ThumbNone = 0,
        ThumbSmall = 1,
        ThumbMedium = 2,
        ThumbLarge = 3
    };

    KisAnimTimelineFrameDelegate(QObject *parent);
    ~KisAnimTimelineFrameDelegate() override;

    void setThumbnailMode(int mode);
    int thumbnailMode() const { return m_thumbnailMode; }
    void invalidateThumbnailCache();

    static void paintActiveFrameSelector(QPainter *painter, const QRect &rc, bool isCurrentFrame);

    /// the opacity keyframe
    void paintSpecialKeyframeIndicator(QPainter *painter, const QModelIndex &index, const QRect &rc) const;

    void drawBackground(QPainter *painter, const QModelIndex &index, const QRect &rc) const;
    void drawFrameThumbnail(QPainter *painter, const QModelIndex &index, const QRect &rc) const;
    void drawFocus(QPainter *painter,
                   const QStyleOptionViewItem &option,
                   const QRect &rect) const override;
    void drawCloneGraphics(QPainter *painter, const QRect &rect) const;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private Q_SLOTS:
    void processThumbnailQueue();

private:
    struct PendingThumb {
        QPersistentModelIndex index;
        QSize cardSize;
        QString cacheKey;
        quint64 generation;
    };

    QVector<QColor> labelColors;
    QPixmap stripes;
    int m_thumbnailMode {ThumbNone};
    quint64 m_cacheGeneration {1};
    mutable QCache<QString, QPixmap> m_thumbCache {512};
    mutable QQueue<PendingThumb> m_pendingQueue;
    mutable QSet<QString> m_pendingKeys;
    mutable QTimer *m_queueTimer {nullptr};
};

#endif /* __TIMELINE_FRAMES_ITEM_DELEGATE_H */
