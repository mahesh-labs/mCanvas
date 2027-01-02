/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasReferenceWidget.h"

#include "MCanvasCompat.h"
#include "MCanvasTheme.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QImageReader>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

namespace {
constexpr int kHeaderH = 34;
constexpr int kResizeGrip = 18;
} // namespace

MCanvasReferenceWidget::MCanvasReferenceWidget(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("mcanvasReferenceWidget"));
    setAcceptDrops(true);
    setMouseTracking(true);
    setMinimumSize(220, 200);
    resize(310, 340);

    setStyleSheet(QStringLiteral(
        "QFrame#mcanvasReferenceWidget { background-color: rgba(20, 20, 26, 240); "
        "border: 1px solid rgba(255, 255, 255, 34); border-radius: 14px; }"));

    m_header = new QWidget(this);
    m_header->setGeometry(0, 0, width(), kHeaderH);
    m_header->setStyleSheet(QStringLiteral(
        "QWidget { background: rgba(14, 14, 20, 215); border-top-left-radius: 13px; border-top-right-radius: 13px; "
        "border-bottom: 1px solid rgba(255, 255, 255, 20); }"));

    auto *hl = new QHBoxLayout(m_header);
    hl->setContentsMargins(8, 2, 6, 2);
    hl->setSpacing(3);

    const QString btnQss = QStringLiteral(
        "QToolButton { background: transparent; color: #D4D4DC; border: none; border-radius: 6px; "
        "min-width: 24px; max-width: 24px; min-height: 24px; max-height: 24px; font-size: 12px; font-weight: 700; }"
        "QToolButton:hover { background: rgba(255,255,255,22); color: #FFFFFF; }"
        "QToolButton:checked { background: palette(highlight); color: #FFFFFF; }");

    auto makeBtn = [&](const QString &txt, const QString &tip, bool checkable = false) {
        auto *b = new QToolButton(m_header);
        b->setText(txt);
        b->setToolTip(tip);
        b->setCheckable(checkable);
        b->setStyleSheet(btnQss);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    auto *addBtn = makeBtn(QStringLiteral("+"), tr("Add Reference Image"));
    connect(addBtn, &QToolButton::clicked, this, [this]() {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Open Reference Images"), QString(),
            tr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.tif *.tiff)"));
        for (const QString &f : files) {
            addImageFile(f);
        }
    });
    hl->addWidget(addBtn);

    m_prevBtn = makeBtn(QStringLiteral("‹"), tr("Previous Reference"));
    connect(m_prevBtn, &QToolButton::clicked, this, [this]() {
        if (m_images.size() > 1) {
            m_currentIndex = (m_currentIndex - 1 + m_images.size()) % m_images.size();
            m_zoom = 1.0; m_panOffset = QPointF(0, 0);
            rebuildDisplayImage();
            updateHeaderState();
            update();
        }
    });
    hl->addWidget(m_prevBtn);

    m_nextBtn = makeBtn(QStringLiteral("›"), tr("Next Reference"));
    connect(m_nextBtn, &QToolButton::clicked, this, [this]() {
        if (m_images.size() > 1) {
            m_currentIndex = (m_currentIndex + 1) % m_images.size();
            m_zoom = 1.0; m_panOffset = QPointF(0, 0);
            rebuildDisplayImage();
            updateHeaderState();
            update();
        }
    });
    hl->addWidget(m_nextBtn);

    m_titleLbl = new QLabel(tr("Reference"), m_header);
    m_titleLbl->setStyleSheet(QStringLiteral(
        "color: #E5E5EA; font-size: 11px; font-weight: 600; background: transparent; border: none; padding: 0 3px;"));
    hl->addWidget(m_titleLbl, 1);

    m_sampleBtn = makeBtn(QStringLiteral("◎"), tr("Color Sample Mode (or Right-Click image anytime)"), true);
    connect(m_sampleBtn, &QToolButton::toggled, this, [this](bool on) {
        m_sampleMode = on;
        setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    });
    hl->addWidget(m_sampleBtn);

    m_grayBtn = makeBtn(QStringLiteral("◐"), tr("Grayscale Value Check"), true);
    connect(m_grayBtn, &QToolButton::toggled, this, [this](bool on) {
        m_grayscale = on;
        rebuildDisplayImage();
        update();
    });
    hl->addWidget(m_grayBtn);

    m_flipBtn = makeBtn(QStringLiteral("⇄"), tr("Flip Reference Horizontally"), true);
    connect(m_flipBtn, &QToolButton::toggled, this, [this](bool on) {
        m_flipH = on;
        rebuildDisplayImage();
        update();
    });
    hl->addWidget(m_flipBtn);

    m_fitBtn = makeBtn(QStringLiteral("⊡"), tr("Reset Zoom & Pan"));
    connect(m_fitBtn, &QToolButton::clicked, this, [this]() {
        m_zoom = 1.0;
        m_panOffset = QPointF(0, 0);
        update();
    });
    hl->addWidget(m_fitBtn);

    m_opacityBtn = makeBtn(QStringLiteral("◔"), tr("Cycle Reference Opacity (100% / 75% / 45%)"));
    connect(m_opacityBtn, &QToolButton::clicked, this, [this]() {
        if (m_windowOpacity > 0.85) m_windowOpacity = 0.72;
        else if (m_windowOpacity > 0.55) m_windowOpacity = 0.45;
        else m_windowOpacity = 1.0;
        update();
    });
    hl->addWidget(m_opacityBtn);

    auto *closeBtn = makeBtn(QStringLiteral("✕"), tr("Close Reference"));
    connect(closeBtn, &QToolButton::clicked, this, [this]() {
        hide();
        Q_EMIT closed();
    });
    hl->addWidget(closeBtn);

    updateHeaderState();
}

void MCanvasReferenceWidget::addImageFile(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QImage img = reader.read();
    if (img.isNull()) return;
    if (img.width() > 2200 || img.height() > 2200) {
        img = img.scaled(2200, 2200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    m_images.append(img.convertToFormat(QImage::Format_ARGB32_Premultiplied));
    m_names.append(QFileInfo(path).completeBaseName());
    m_currentIndex = m_images.size() - 1;
    m_zoom = 1.0;
    m_panOffset = QPointF(0, 0);
    rebuildDisplayImage();
    updateHeaderState();
    update();
}

void MCanvasReferenceWidget::updateHeaderState()
{
    const bool multi = m_images.size() > 1;
    if (m_prevBtn) m_prevBtn->setVisible(multi);
    if (m_nextBtn) m_nextBtn->setVisible(multi);
    if (m_titleLbl) {
        if (m_currentIndex >= 0 && m_currentIndex < m_names.size()) {
            const QString n = m_names[m_currentIndex];
            m_titleLbl->setText(multi
                ? QStringLiteral("%1/%2 %3").arg(m_currentIndex + 1).arg(m_images.size()).arg(n.left(12))
                : n.left(16));
        } else {
            m_titleLbl->setText(tr("Reference"));
        }
    }
}

void MCanvasReferenceWidget::rebuildDisplayImage()
{
    if (m_currentIndex < 0 || m_currentIndex >= m_images.size()) {
        m_displayImage = QImage();
        return;
    }
    QImage img = m_images[m_currentIndex];
    if (m_flipH) {
        img = img.mirrored(true, false);
    }
    if (m_grayscale) {
        img = img.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    m_displayImage = img;
}

QRectF MCanvasReferenceWidget::imageCanvasRect() const
{
    return QRectF(4.0, kHeaderH + 2.0, qMax(10.0, width() - 8.0), qMax(10.0, height() - kHeaderH - 6.0));
}

void MCanvasReferenceWidget::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    if (m_header) {
        m_header->setGeometry(1, 1, width() - 2, kHeaderH);
    }
}

void MCanvasReferenceWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setOpacity(m_windowOpacity);

    // Outer panel frame
    QPainterPath bgPath;
    bgPath.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14.0, 14.0);
    p.fillPath(bgPath, QColor(18, 18, 24, 236));
    p.setPen(QPen(QColor(255, 255, 255, 34), 1.0));
    p.drawPath(bgPath);

    const QRectF area = imageCanvasRect();
    p.save();
    QPainterPath clip;
    clip.addRoundedRect(area, 10.0, 10.0);
    p.setClipPath(clip);
    p.fillRect(area, QColor(12, 12, 16, 220));

    if (m_displayImage.isNull()) {
        p.setPen(QColor("#8E8E93"));
        QFont f = p.font();
        f.setPointSize(10);
        p.setFont(f);
        p.drawText(area.adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                   tr("Drop reference images here\nor click '+' above\n\nRight-click to pick color"));
    } else {
        const QSizeF imgSz = m_displayImage.size();
        const qreal fitScale = qMin(area.width() / qMax(1.0, imgSz.width()),
                                    area.height() / qMax(1.0, imgSz.height()));
        const qreal sc = fitScale * m_zoom;
        const qreal dw = imgSz.width() * sc;
        const qreal dh = imgSz.height() * sc;
        const QPointF center = area.center() + m_panOffset;
        const QRectF dst(center.x() - dw * 0.5, center.y() - dh * 0.5, dw, dh);
        p.drawImage(dst, m_displayImage);
    }

    // Live color-sampling loupe indicator
    if (m_showSampleLoupe && m_samplePreviewColor.isValid()) {
        const QPointF c = m_lastLocalPos;
        p.setPen(QPen(QColor("#FFFFFF"), 2.5));
        p.setBrush(m_samplePreviewColor);
        p.drawEllipse(c + QPointF(0, -28), 14.0, 14.0);
    }
    p.restore();

    // Subtle bottom-right resize grip indicator
    p.setPen(QPen(QColor(255, 255, 255, 90), 1.4));
    p.drawLine(width() - 12, height() - 4, width() - 4, height() - 12);
    p.drawLine(width() - 8, height() - 4, width() - 4, height() - 8);
}

void MCanvasReferenceWidget::sampleColorAt(const QPointF &pos)
{
    if (m_displayImage.isNull()) return;
    const QRectF area = imageCanvasRect();
    const QSizeF imgSz = m_displayImage.size();
    const qreal fitScale = qMin(area.width() / qMax(1.0, imgSz.width()),
                                area.height() / qMax(1.0, imgSz.height()));
    const qreal sc = fitScale * m_zoom;
    const qreal dw = imgSz.width() * sc;
    const qreal dh = imgSz.height() * sc;
    const QPointF center = area.center() + m_panOffset;
    const QRectF dst(center.x() - dw * 0.5, center.y() - dh * 0.5, dw, dh);
    if (!dst.contains(pos)) return;

    const int ix = qBound(0, int((pos.x() - dst.left()) / sc), m_displayImage.width() - 1);
    const int iy = qBound(0, int((pos.y() - dst.top()) / sc), m_displayImage.height() - 1);
    const QColor c = m_displayImage.pixelColor(ix, iy);
    if (c.isValid()) {
        m_samplePreviewColor = c;
        m_showSampleLoupe = true;
        Q_EMIT colorSampled(c);
        update();
    }
}

void MCanvasReferenceWidget::mousePressEvent(QMouseEvent *event)
{
    const QPointF lp = MCanvasCompat::eventLocalPos(event);
    m_lastLocalPos = lp;
    m_dragStartGlobal = MCanvasCompat::eventGlobalPos(event);
    m_dragStartGeom = geometry();
    m_dragStartPan = m_panOffset;

    if (lp.x() >= width() - kResizeGrip && lp.y() >= height() - kResizeGrip) {
        m_dragOp = DragResizeWindow;
        return;
    }
    if (lp.y() <= kHeaderH) {
        m_dragOp = DragMoveWindow;
        return;
    }
    if (event->button() == Qt::RightButton || m_sampleMode || (event->modifiers() & Qt::AltModifier)) {
        m_dragOp = DragSample;
        sampleColorAt(lp);
        return;
    }
    if (event->button() == Qt::LeftButton) {
        m_dragOp = m_displayImage.isNull() ? DragMoveWindow : DragPanImage;
    }
}

void MCanvasReferenceWidget::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF lp = MCanvasCompat::eventLocalPos(event);
    m_lastLocalPos = lp;

    if (m_dragOp == DragNone) {
        if (lp.x() >= width() - kResizeGrip && lp.y() >= height() - kResizeGrip) {
            setCursor(Qt::SizeFDiagCursor);
        } else if (lp.y() <= kHeaderH) {
            setCursor(Qt::OpenHandCursor);
        } else if (m_sampleMode) {
            setCursor(Qt::CrossCursor);
        } else {
            setCursor(Qt::ArrowCursor);
        }
        return;
    }

    const QPoint delta = MCanvasCompat::eventGlobalPos(event) - m_dragStartGlobal;
    if (m_dragOp == DragMoveWindow && parentWidget()) {
        const QPoint np(
            qBound(6, m_dragStartGeom.x() + delta.x(), qMax(6, parentWidget()->width() - width() - 6)),
            qBound(6, m_dragStartGeom.y() + delta.y(), qMax(6, parentWidget()->height() - height() - 6)));
        move(np);
    } else if (m_dragOp == DragResizeWindow && parentWidget()) {
        const int nw = qBound(minimumWidth(), m_dragStartGeom.width() + delta.x(), parentWidget()->width() - x() - 8);
        const int nh = qBound(minimumHeight(), m_dragStartGeom.height() + delta.y(), parentWidget()->height() - y() - 8);
        resize(nw, nh);
    } else if (m_dragOp == DragPanImage) {
        m_panOffset = m_dragStartPan + QPointF(delta.x(), delta.y());
        update();
    } else if (m_dragOp == DragSample) {
        sampleColorAt(lp);
    }
}

void MCanvasReferenceWidget::mouseReleaseEvent(QMouseEvent *)
{
    m_dragOp = DragNone;
    m_showSampleLoupe = false;
    update();
}

void MCanvasReferenceWidget::wheelEvent(QWheelEvent *event)
{
    if (m_displayImage.isNull()) return;
    const qreal factor = (event->angleDelta().y() > 0) ? 1.14 : (1.0 / 1.14);
    m_zoom = qBound(0.25, m_zoom * factor, 12.0);
    update();
    event->accept();
}

void MCanvasReferenceWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MCanvasReferenceWidget::dropEvent(QDropEvent *event)
{
    for (const QUrl &u : event->mimeData()->urls()) {
        if (u.isLocalFile()) {
            addImageFile(u.toLocalFile());
        }
    }
    event->acceptProposedAction();
}

QImage MCanvasReferenceWidget::currentImage() const
{
    if (m_currentIndex < 0 || m_currentIndex >= m_images.size()) {
        return QImage();
    }
    return m_images.at(m_currentIndex);
}

QList<QColor> MCanvasReferenceWidget::extractDominantPalette(int count) const
{
    QList<QColor> result;
    const QImage src = currentImage();
    if (src.isNull() || count <= 0) {
        return result;
    }

    const QImage small = src.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_ARGB32);

    struct Bucket {
        quint64 sumR {0}, sumG {0}, sumB {0};
        int hits {0};
    };
    QHash<int, Bucket> buckets;
    for (int y = 0; y < small.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(small.constScanLine(y));
        for (int x = 0; x < small.width(); ++x) {
            const QRgb px = row[x];
            if (qAlpha(px) < 128) continue;
            const int r = qRed(px);
            const int g = qGreen(px);
            const int b = qBlue(px);
            const int key = ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4);
            Bucket &bk = buckets[key];
            bk.sumR += quint64(r);
            bk.sumG += quint64(g);
            bk.sumB += quint64(b);
            bk.hits += 1;
        }
    }

    QList<QPair<int, QColor>> ranked;
    ranked.reserve(buckets.size());
    for (auto it = buckets.constBegin(); it != buckets.constEnd(); ++it) {
        const Bucket &bk = it.value();
        if (bk.hits <= 0) continue;
        QColor c(int(bk.sumR / quint64(bk.hits)),
                 int(bk.sumG / quint64(bk.hits)),
                 int(bk.sumB / quint64(bk.hits)));
        const int score = bk.hits + (c.saturation() * bk.hits) / 420;
        ranked.append(qMakePair(score, c));
    }
    std::sort(ranked.begin(), ranked.end(), [](const QPair<int, QColor> &a, const QPair<int, QColor> &b) {
        return a.first > b.first;
    });

    auto colorDistSq = [](const QColor &a, const QColor &b) -> int {
        const int dr = a.red() - b.red();
        const int dg = a.green() - b.green();
        const int db = a.blue() - b.blue();
        return dr * dr + dg * dg + db * db;
    };

    for (const auto &pair : ranked) {
        bool tooClose = false;
        for (const QColor &existing : result) {
            if (colorDistSq(existing, pair.second) < 38 * 38) {
                tooClose = true;
                break;
            }
        }
        if (!tooClose) {
            result.append(pair.second);
            if (result.size() >= count) break;
        }
    }
    return result;
}

// ============================================================================
// MCanvasNavigatorWidget (Floating Live Zoomed-Out Canvas Thumbnail / Value Check)
// ============================================================================

MCanvasNavigatorWidget::MCanvasNavigatorWidget(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("mcanvasHudPill"));
    setMouseTracking(true);
    setMinimumSize(180, 145);
    resize(248, 206);

    setStyleSheet(QStringLiteral(
        "QFrame#mcanvasHudPill { background-color: rgba(20, 20, 27, 238); "
        "border: 1px solid rgba(255,255,255,34); border-radius: 14px; }"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(6, 4, 6, 6);
    root->setSpacing(0);

    auto *hdr = new QWidget(this);
    hdr->setFixedHeight(28);
    hdr->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    auto *hLay = new QHBoxLayout(hdr);
    hLay->setContentsMargins(4, 0, 2, 0);
    hLay->setSpacing(4);

    auto *title = new QLabel(tr("Navigator"), hdr);
    title->setStyleSheet(QStringLiteral("color: #D1D1D6; font-size: 11px; font-weight: 700; background: transparent; border: none;"));
    hLay->addWidget(title, 1);

    auto makeMiniBtn = [&](const QString &txt, const QString &tip, bool checkable) {
        auto *b = new QToolButton(hdr);
        b->setText(txt);
        b->setToolTip(tip);
        b->setCheckable(checkable);
        b->setFixedSize(26, 22);
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(QStringLiteral(
            "QToolButton { background: rgba(255,255,255,14); color: #F2F2F7; border: none; border-radius: 6px; font-size: 10px; font-weight: 700; }"
            "QToolButton:hover { background: rgba(255,255,255,30); }"
            "QToolButton:checked { background: %1; color: #FFFFFF; }")
            .arg(MCanvasTheme::loadConfig().accentColor.name()));
        return b;
    };

    m_grayBtn = makeMiniBtn(QStringLiteral("B&W"), tr("Grayscale Value Check on Navigator"), true);
    connect(m_grayBtn, &QToolButton::toggled, this, [this](bool on) {
        m_grayscale = on;
        update();
    });
    hLay->addWidget(m_grayBtn);

    m_flipBtn = makeMiniBtn(QStringLiteral("⇄"), tr("Mirror Navigator Horizontally"), true);
    connect(m_flipBtn, &QToolButton::toggled, this, [this](bool on) {
        m_flipH = on;
        update();
    });
    hLay->addWidget(m_flipBtn);

    auto *closeBtn = makeMiniBtn(QStringLiteral("✕"), tr("Close Navigator"), false);
    connect(closeBtn, &QToolButton::clicked, this, [this]() {
        hide();
        Q_EMIT closed();
    });
    hLay->addWidget(closeBtn);

    root->addWidget(hdr);
    root->addStretch(1);
    hide();
}

void MCanvasNavigatorWidget::setPreviewImage(const QImage &img)
{
    m_sourceImg = img;
    update();
}

void MCanvasNavigatorWidget::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF area(8.0, 34.0, qMax(10.0, width() - 16.0), qMax(10.0, height() - 42.0));
    QPainterPath clip;
    clip.addRoundedRect(area, 9.0, 9.0);
    p.fillPath(clip, QColor("#121218"));

    if (!m_sourceImg.isNull()) {
        QImage disp = m_sourceImg;
        if (m_flipH) {
            disp = disp.mirrored(true, false);
        }
        if (m_grayscale) {
            disp = disp.convertToFormat(QImage::Format_Grayscale8);
        }
        const QSizeF imgSz = disp.size();
        const qreal scale = qMin(area.width() / qMax(1.0, imgSz.width()),
                                 area.height() / qMax(1.0, imgSz.height()));
        const QSizeF drawSz(imgSz.width() * scale, imgSz.height() * scale);
        const QRectF drawR(area.center().x() - drawSz.width() * 0.5,
                           area.center().y() - drawSz.height() * 0.5,
                           drawSz.width(), drawSz.height());
        p.save();
        p.setClipPath(clip);
        p.drawImage(drawR, disp);
        p.restore();
    } else {
        p.setPen(QColor("#8E8E93"));
        p.drawText(area, Qt::AlignCenter, tr("No Active Canvas"));
    }

    p.setPen(QPen(QColor(255, 255, 255, 64), 1.4));
    p.drawLine(width() - 12, height() - 5, width() - 5, height() - 12);
    p.drawLine(width() - 8, height() - 5, width() - 5, height() - 8);
}

void MCanvasNavigatorWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;
    const QPointF lp = MCanvasCompat::eventLocalPos(event);
    m_dragStartGlobal = MCanvasCompat::eventGlobalPos(event);
    m_dragStartGeom = geometry();
    if (lp.x() >= width() - 18 && lp.y() >= height() - 18) {
        m_dragMode = NavDragResize;
    } else {
        m_dragMode = NavDragMove;
    }
}

void MCanvasNavigatorWidget::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF lp = MCanvasCompat::eventLocalPos(event);
    if (m_dragMode == NavDragNone) {
        setCursor((lp.x() >= width() - 18 && lp.y() >= height() - 18) ? Qt::SizeFDiagCursor : Qt::OpenHandCursor);
        return;
    }
    const QPoint delta = MCanvasCompat::eventGlobalPos(event) - m_dragStartGlobal;
    if (m_dragMode == NavDragMove && parentWidget()) {
        move(qBound(6, m_dragStartGeom.x() + delta.x(), qMax(6, parentWidget()->width() - width() - 6)),
             qBound(6, m_dragStartGeom.y() + delta.y(), qMax(6, parentWidget()->height() - height() - 6)));
    } else if (m_dragMode == NavDragResize && parentWidget()) {
        resize(qBound(minimumWidth(), m_dragStartGeom.width() + delta.x(), parentWidget()->width() - x() - 8),
               qBound(minimumHeight(), m_dragStartGeom.height() + delta.y(), parentWidget()->height() - y() - 8));
    }
}

void MCanvasNavigatorWidget::mouseReleaseEvent(QMouseEvent *)
{
    m_dragMode = NavDragNone;
}

#include "moc_MCanvasReferenceWidget.cpp"
