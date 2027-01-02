/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_REFERENCE_WIDGET_H
#define MCANVAS_REFERENCE_WIDGET_H

#include <QColor>
#include <QFrame>
#include <QImage>
#include <QPointF>
#include <QStringList>

class QLabel;
class QToolButton;

/**
 * Minimal, borderless, resizable floating Reference Image Companion over the canvas:
 *  - Drag & drop or browse multiple reference images (< / > cycling)
 *  - Independent pan & zoom + Fit reset
 *  - 1-tap Grayscale Value Check & Horizontal Flip
 *  - Direct pixel color sampling (Color Sample mode or Right-Click) -> emits colorSampled(QColor)
 */
class MCanvasReferenceWidget : public QFrame
{
    Q_OBJECT

public:
    explicit MCanvasReferenceWidget(QWidget *parent = nullptr);
    ~MCanvasReferenceWidget() override = default;

    void addImageFile(const QString &path);
    bool hasImages() const { return !m_images.isEmpty(); }
    QImage currentImage() const;
    QList<QColor> extractDominantPalette(int count = 8) const;

Q_SIGNALS:
    void colorSampled(const QColor &color);
    void closed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateHeaderState();
    void sampleColorAt(const QPointF &pos);
    void rebuildDisplayImage();
    QRectF imageCanvasRect() const;

    QWidget *m_header {nullptr};
    QLabel *m_titleLbl {nullptr};
    QToolButton *m_prevBtn {nullptr};
    QToolButton *m_nextBtn {nullptr};
    QToolButton *m_sampleBtn {nullptr};
    QToolButton *m_grayBtn {nullptr};
    QToolButton *m_flipBtn {nullptr};
    QToolButton *m_opacityBtn {nullptr};
    QToolButton *m_fitBtn {nullptr};

    QList<QImage> m_images;
    QStringList m_names;
    int m_currentIndex {-1};
    QImage m_displayImage;

    bool m_grayscale {false};
    bool m_flipH {false};
    bool m_sampleMode {false};
    qreal m_windowOpacity {1.0};
    qreal m_zoom {1.0};
    QPointF m_panOffset {0.0, 0.0};

    enum DragOp { DragNone = 0, DragMoveWindow, DragResizeWindow, DragPanImage, DragSample };
    DragOp m_dragOp {DragNone};
    QPoint m_dragStartGlobal;
    QRect m_dragStartGeom;
    QPointF m_dragStartPan;
    QPointF m_lastLocalPos;
    QColor m_samplePreviewColor;
    bool m_showSampleLoupe {false};
};

/**
 * Floating live zoomed-out Canvas Navigator / Thumbnail Window:
 *  - Shows live composition preview while zoomed in painting details
 *  - 1-tap independent Grayscale Value Check (B&W) & Horizontal Mirror Flip (⇄)
 *  - Draggable & resizable frosted-glass floating card
 */
class MCanvasNavigatorWidget : public QFrame
{
    Q_OBJECT

public:
    explicit MCanvasNavigatorWidget(QWidget *parent = nullptr);
    ~MCanvasNavigatorWidget() override = default;

    void setPreviewImage(const QImage &img);

Q_SIGNALS:
    void closed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QToolButton *m_grayBtn {nullptr};
    QToolButton *m_flipBtn {nullptr};
    QImage m_sourceImg;
    bool m_grayscale {false};
    bool m_flipH {false};

    enum DragMode { NavDragNone = 0, NavDragMove, NavDragResize };
    DragMode m_dragMode {NavDragNone};
    QPoint m_dragStartGlobal;
    QRect m_dragStartGeom;
};

#endif // MCANVAS_REFERENCE_WIDGET_H
