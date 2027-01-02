/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasSketchbookWidget.h"

#include "MCanvasCompat.h"
#include "MCanvasIcons.h"
#include "MCanvasNotifications.h"
#include "MCanvasSketchbookDialogs.h"
#include "MCanvasSketchbookExport.h"
#include "MCanvasTheme.h"

#include "KisMainWindow.h"
#include "utils/KisRecentDocumentsModelWrapper.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QMovie>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QRadialGradient>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSet>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QTransform>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QWindow>
#include <QtMath>

namespace {
inline QPointF mouseLocalPos(const QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}

QString ensurePaperFlipWav()
{
    static QString s_wavPath;
    if (!s_wavPath.isEmpty() && QFileInfo::exists(s_wavPath)) {
        return s_wavPath;
    }
    const QString path = QDir::temp().filePath(QStringLiteral("mcanvas_page_flip_sfx.wav"));
    if (!QFileInfo::exists(path)) {
        // Synthesize a gentle, crisp 165ms organic paper swish (filtered noise envelope, 22050Hz 16-bit mono)
        const int sampleRate = 22050;
        const int numSamples = (sampleRate * 165) / 1000;
        QByteArray pcm(numSamples * 2, 0);
        qint16 *out = reinterpret_cast<qint16 *>(pcm.data());
        QRandomGenerator rng(133742u);
        double lp = 0.0;
        double prevLp = 0.0;
        for (int i = 0; i < numSamples; ++i) {
            const double u = double(i) / double(numSamples);
            // Smooth attack + soft paper settle tail
            const double env = qSin(u * M_PI) * qPow(1.0 - u, 0.75);
            const double white = (double(rng.generate() % 65536) / 32768.0) - 1.0;
            // Simple band-pass (remove harsh hiss & muddy sub-bass)
            lp = lp * 0.72 + white * 0.28;
            const double bp = lp - prevLp * 0.65;
            prevLp = lp;
            const double sample = qBound(-1.0, bp * env * 0.52, 1.0);
            out[i] = static_cast<qint16>(sample * 32767.0);
        }
        QByteArray wav;
        wav.reserve(44 + pcm.size());
        auto putLE32 = [&](quint32 v) {
            char b[4] = { char(v & 0xFF), char((v >> 8) & 0xFF), char((v >> 16) & 0xFF), char((v >> 24) & 0xFF) };
            wav.append(b, 4);
        };
        auto putLE16 = [&](quint16 v) {
            char b[2] = { char(v & 0xFF), char((v >> 8) & 0xFF) };
            wav.append(b, 2);
        };
        wav.append("RIFF", 4);
        putLE32(quint32(36 + pcm.size()));
        wav.append("WAVEfmt ", 8);
        putLE32(16);
        putLE16(1); // PCM
        putLE16(1); // mono
        putLE32(sampleRate);
        putLE32(sampleRate * 2);
        putLE16(2);
        putLE16(16);
        wav.append("data", 4);
        putLE32(quint32(pcm.size()));
        wav.append(pcm);

        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(wav);
            f.close();
        }
    }
    s_wavPath = path;
    return s_wavPath;
}

void playPaperFlipSound()
{
    const QString wav = ensurePaperFlipWav();
    if (!QFileInfo::exists(wav)) return;
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    const QString pw = QStandardPaths::findExecutable(QStringLiteral("pw-play"));
    if (!pw.isEmpty()) {
        QProcess::startDetached(pw, {QStringLiteral("--volume"), QStringLiteral("0.45"), wav});
        return;
    }
    const QString pa = QStandardPaths::findExecutable(QStringLiteral("paplay"));
    if (!pa.isEmpty()) {
        QProcess::startDetached(pa, {wav});
        return;
    }
    const QString ap = QStandardPaths::findExecutable(QStringLiteral("aplay"));
    if (!ap.isEmpty()) {
        QProcess::startDetached(ap, {QStringLiteral("-q"), wav});
    }
#elif defined(Q_OS_MACOS)
    QProcess::startDetached(QStringLiteral("afplay"), {QStringLiteral("-v"), QStringLiteral("0.45"), wav});
#elif defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("powershell"), {
        QStringLiteral("-NoProfile"), QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"),
        QStringLiteral("-Command"),
        QStringLiteral("(New-Object Media.SoundPlayer '%1').PlaySync()").arg(wav)
    });
#endif
}

// Sutherland-Hodgman clip of a convex polygon against half-plane dot(P - mid, normal) >= 0 (or <= 0)
QPolygonF clipPolygonHalfPlane(const QPolygonF &poly,
                               const QPointF &mid,
                               const QPointF &normal,
                               bool keepPositive)
{
    QPolygonF out;
    const int n = poly.size();
    if (n < 3) return out;
    auto eval = [&](const QPointF &pt) -> qreal {
        const qreal d = (pt.x() - mid.x()) * normal.x() + (pt.y() - mid.y()) * normal.y();
        return keepPositive ? d : -d;
    };
    QPointF prev = poly.last();
    qreal prevD = eval(prev);
    for (int i = 0; i < n; ++i) {
        const QPointF cur = poly[i];
        const qreal curD = eval(cur);
        const bool curIn = (curD >= -1e-6);
        const bool prevIn = (prevD >= -1e-6);
        if (curIn != prevIn) {
            const qreal denom = prevD - curD;
            if (qAbs(denom) > 1e-8) {
                const qreal t = qBound(0.0, prevD / denom, 1.0);
                out << (prev + (cur - prev) * t);
            }
        }
        if (curIn) {
            out << cur;
        }
        prev = cur;
        prevD = curD;
    }
    return out;
}

QPointF reflectPointAcrossLine(const QPointF &pt, const QPointF &mid, const QPointF &unitNormal)
{
    const qreal d = (pt.x() - mid.x()) * unitNormal.x() + (pt.y() - mid.y()) * unitNormal.y();
    return pt - 2.0 * d * unitNormal;
}

QTransform reflectionTransformAcrossLine(const QPointF &mid, const QPointF &unitNormal)
{
    const qreal nx = unitNormal.x();
    const qreal ny = unitNormal.y();
    const qreal k = 2.0 * (mid.x() * nx + mid.y() * ny);
    return QTransform(1.0 - 2.0 * nx * nx, -2.0 * nx * ny,
                      -2.0 * nx * ny,      1.0 - 2.0 * ny * ny,
                      k * nx,              k * ny);
}

QPointF clampPointToRadius(const QPointF &pt, const QPointF &center, qreal maxRadius)
{
    const QPointF d = pt - center;
    const qreal dist = qSqrt(d.x() * d.x() + d.y() * d.y());
    if (dist > maxRadius && dist > 1e-6) {
        return center + d * (maxRadius / dist);
    }
    return pt;
}
} // namespace

// =============================================================================
// Internal 3D Interactive Physical Sketchbook Canvas Stage
// =============================================================================
class MCanvasBookStage : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasBookStage(MCanvasSketchbookDoc *doc, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_doc(doc)
    {
        setAcceptDrops(true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);

        m_flipAnim = new QVariantAnimation(this);
        m_flipAnim->setDuration(560);
        m_flipAnim->setEasingCurve(QEasingCurve::InOutCubic);
        connect(m_flipAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
            if (m_curlMode) {
                const qreal u = qBound(0.0, v.toReal(), 1.0);
                // Smooth curved arc for the released paper corner
                const QPointF lin = m_curlAnimStartPos + (m_curlAnimEndPos - m_curlAnimStartPos) * u;
                const qreal arcBump = qSin(u * M_PI) * (m_curlCancelling ? 10.0 : 28.0);
                const QPointF perp = m_doc && m_doc->isVerticalFlip() ? QPointF(arcBump, 0.0) : QPointF(0.0, -arcBump);
                m_curlPointerPos = constrainCurlPoint(lin + perp);
                // Keep m_flipProgress physically continuous with pointer position (no jump on release!)
                const qreal span = qMax(1.0, QLineF(m_curlCorner, m_curlTargetRest).length());
                const QPointF axis = (m_curlTargetRest - m_curlCorner) / span;
                const QPointF d = m_curlPointerPos - m_curlCorner;
                m_flipProgress = qBound(0.0, (d.x() * axis.x() + d.y() * axis.y()) / span, 1.0);
            } else {
                m_flipProgress = v.toReal();
            }
            update();
        });
        connect(m_flipAnim, &QVariantAnimation::finished, this, [this]() {
            m_flipping = false;
            if (!m_flipCancelling) {
                m_viewIndex = m_flipTargetIndex;
            }
            m_flipCancelling = false;
            m_interactiveFlip = false;
            m_curlMode = false;
            m_curlCancelling = false;
            m_flipProgress = 0.0;
            m_flipFrontPix = QPixmap();
            m_flipBackPix = QPixmap();
            ensureActivePageInCurrentView();
            syncActiveMovies();
            if (m_pendingSelectPage >= 0 && !m_pendingSelectItemId.isEmpty()) {
                const int pg = m_pendingSelectPage;
                const QString id = m_pendingSelectItemId;
                m_pendingSelectPage = -1;
                m_pendingSelectItemId.clear();
                setSelectedItem(pg, id);
            }
            update();
            Q_EMIT viewIndexChanged();
            Q_EMIT activePageChanged();
        });
    }

    ~MCanvasBookStage() override
    {
        clearMediaCaches();
    }

    void reloadDocument(bool resetToFirstSpread = false)
    {
        clearMediaCaches();
        m_selectedPage = -1;
        m_selectedItemId.clear();
        if (resetToFirstSpread) {
            m_viewIndex = (m_doc && m_doc->spreadCount() > 0) ? 0 : -1;
        } else if (m_doc) {
            m_viewIndex = qBound(-1, m_viewIndex, m_doc->spreadCount());
        }
        ensureActivePageInCurrentView();
        reloadCoverImage();
        syncActiveMovies();
        update();
        Q_EMIT selectionChanged(-1, QString());
        Q_EMIT viewIndexChanged();
        Q_EMIT activePageChanged();
    }

    void refreshAfterEdit()
    {
        reloadCoverImage();
        if (m_doc) {
            m_viewIndex = qBound(-1, m_viewIndex, m_doc->spreadCount());
        }
        ensureActivePageInCurrentView();
        syncActiveMovies();
        update();
        Q_EMIT viewIndexChanged();
        Q_EMIT activePageChanged();
    }

    void setPreviewMode(bool preview)
    {
        m_previewMode = preview;
        if (preview) {
            setSelectedItem(-1, QString());
        }
        update();
    }

    void setFlipSoundEnabled(bool enabled) { m_flipSoundEnabled = enabled; }
    bool flipSoundEnabled() const { return m_flipSoundEnabled; }

    void setDeskTheme(int theme)
    {
        m_deskTheme = qBound(0, theme, 3);
        update();
    }
    int deskTheme() const { return m_deskTheme; }

    int viewIndex() const { return m_viewIndex; } // -1=Front Cover, 0..spreadCount-1=Spreads, spreadCount=Back Cover

    void jumpToViewIndex(int idx, bool animate = false)
    {
        if (!m_doc) return;
        const int clamped = qBound(-1, idx, m_doc->spreadCount());
        if (clamped == m_viewIndex) return;
        if (animate && !m_flipping) {
            startFlipTo(clamped);
        } else {
            m_flipAnim->stop();
            m_flipping = false;
            m_viewIndex = clamped;
            setSelectedItem(-1, QString());
            ensureActivePageInCurrentView();
            syncActiveMovies();
            update();
            Q_EMIT viewIndexChanged();
            Q_EMIT activePageChanged();
        }
    }

    void stepForward()
    {
        if (!m_doc) return;
        if (m_viewIndex < m_doc->spreadCount()) {
            startFlipTo(m_viewIndex + 1);
        }
    }

    void stepBackward()
    {
        if (!m_doc) return;
        if (m_viewIndex > -1) {
            startFlipTo(m_viewIndex - 1);
        }
    }

    int primaryActivePageIndex() const
    {
        if (!m_doc || m_doc->pages.isEmpty()) return -1;
        if (m_selectedPage >= 0 && m_selectedPage < m_doc->pages.size()) {
            return m_selectedPage;
        }
        if (m_activePageIndex >= 0 && m_activePageIndex < m_doc->pages.size()) {
            const QList<int> vis = visiblePageIndices(m_viewIndex);
            if (vis.isEmpty() || vis.contains(m_activePageIndex)) {
                return m_activePageIndex;
            }
        }
        if (m_viewIndex < 0) return 0;
        if (m_viewIndex >= m_doc->spreadCount()) return m_doc->pages.size() - 1;
        if (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) {
            return qBound(0, m_viewIndex, m_doc->pages.size() - 1);
        }
        return qBound(0, m_viewIndex * 2, m_doc->pages.size() - 1);
    }

    void setActivePageIndex(int pgIdx)
    {
        if (!m_doc || pgIdx < 0 || pgIdx >= m_doc->pages.size()) return;
        if (m_activePageIndex == pgIdx) return;
        m_activePageIndex = pgIdx;
        update();
        Q_EMIT activePageChanged();
    }

    void currentSpreadSlots(int *pageA, int *pageB) const
    {
        QRectF a, b;
        computePageRects(m_viewIndex, &a, &b, pageA, pageB);
    }

    int selectedPageIndex() const { return m_selectedPage; }
    QString selectedItemId() const { return m_selectedItemId; }

    void setSelectedItem(int pageIndex, const QString &itemId)
    {
        if (pageIndex >= 0) {
            m_activePageIndex = pageIndex;
            Q_EMIT activePageChanged();
        }
        if (m_selectedPage == pageIndex && m_selectedItemId == itemId) return;
        m_selectedPage = pageIndex;
        m_selectedItemId = itemId;
        update();
        Q_EMIT selectionChanged(m_selectedPage, m_selectedItemId);
    }

    void jumpAndSelectItem(int targetViewIdx, int targetPageIdx, const QString &itemId, bool animate = true)
    {
        if (!m_doc) return;
        const int clamped = qBound(-1, targetViewIdx, m_doc->spreadCount());
        if (clamped == m_viewIndex) {
            syncActiveMovies();
            setSelectedItem(targetPageIdx, itemId);
            update();
            return;
        }
        if (animate && !m_flipping) {
            m_pendingSelectPage = targetPageIdx;
            m_pendingSelectItemId = itemId;
            startFlipTo(clamped);
        } else {
            m_pendingSelectPage = -1;
            m_pendingSelectItemId.clear();
            jumpToViewIndex(clamped, false);
            setSelectedItem(targetPageIdx, itemId);
        }
    }

    void toggleSelectedMoviePlayback()
    {
        if (m_selectedItemId.isEmpty()) return;
        if (QMovie *mv = m_movies.value(m_selectedItemId, nullptr)) {
            if (mv->state() == QMovie::Running) {
                mv->setPaused(true);
            } else {
                mv->setPaused(false);
                if (mv->state() != QMovie::Running) mv->start();
            }
        }
    }

    bool isSelectedMoviePlaying() const
    {
        if (m_selectedItemId.isEmpty()) return false;
        if (QMovie *mv = m_movies.value(m_selectedItemId, nullptr)) {
            return mv->state() == QMovie::Running;
        }
        return false;
    }

    void invalidateItemCache(const QString &itemId)
    {
        m_imageCache.remove(itemId);
        if (QMovie *mv = m_movies.take(itemId)) {
            mv->stop();
            mv->deleteLater();
        }
        syncActiveMovies();
        update();
    }

Q_SIGNALS:
    void selectionChanged(int pageIndex, const QString &itemId);
    void viewIndexChanged();
    void activePageChanged();
    void documentModified();
    void filesDroppedOnPage(int pageIndex, const QStringList &localFiles, const QPointF &normPos);
    void requestEditCover();

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        // Studio desk lighting backdrop (0=Obsidian, 1=Warm Wood, 2=Dark Slate, 3=Drafting Table)
        QRadialGradient desk(width() * 0.5, height() * 0.46, qMax(width(), height()) * 0.72);
        if (m_deskTheme == 1) {
            desk.setColorAt(0.0, QColor("#3A2A1E"));
            desk.setColorAt(0.65, QColor("#241911"));
            desk.setColorAt(1.0, QColor("#140D08"));
        } else if (m_deskTheme == 2) {
            desk.setColorAt(0.0, QColor("#242C38"));
            desk.setColorAt(0.65, QColor("#161C24"));
            desk.setColorAt(1.0, QColor("#0C1016"));
        } else if (m_deskTheme == 3) {
            desk.setColorAt(0.0, QColor("#2B3438"));
            desk.setColorAt(0.65, QColor("#1C2326"));
            desk.setColorAt(1.0, QColor("#12171A"));
        } else {
            desk.setColorAt(0.0, QColor("#1D1D26"));
            desk.setColorAt(0.65, QColor("#111116"));
            desk.setColorAt(1.0, QColor("#0A0A0E"));
        }
        p.fillRect(rect(), desk);

        if (m_deskTheme == 3) {
            // Subtle architectural drafting mat grid lines
            p.setPen(QPen(QColor(255, 255, 255, 10), 1.0));
            for (int x = 0; x < width(); x += 36) p.drawLine(x, 0, x, height());
            for (int y = 0; y < height(); y += 36) p.drawLine(0, y, width(), y);
        }

        if (!m_doc) return;

        if (m_flipping && m_curlMode) {
            paintPointerReactiveCurl(p);
        } else if (m_flipping) {
            paintFlippingTransition(p);
        } else {
            paintStaticView(p, m_viewIndex, true);
            paintChapterRibbonTabs(p);
            paintHoverCornerPeek(p);
        }
    }

    void paintChapterRibbonTabs(QPainter &p)
    {
        m_chapterTabHits.clear();
        if (!m_doc || m_viewIndex < 0 || m_viewIndex >= m_doc->spreadCount()) return;
        const QRectF outer = bookOuterRect();
        if (outer.isNull()) return;

        // Collect all pages that have a colored chapter ribbon tab
        struct TabInfo { int pageIdx; QString title; QColor col; };
        QList<TabInfo> tabs;
        for (int i = 0; i < m_doc->pages.size(); ++i) {
            if (!m_doc->pages[i].chapterTitle.trimmed().isEmpty()) {
                tabs.append({i, m_doc->pages[i].chapterTitle.trimmed(), m_doc->pages[i].chapterColor});
            }
        }
        if (tabs.isEmpty()) return;

        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        QFont tf(QStringLiteral("Inter"), 9, QFont::DemiBold);
        p.setFont(tf);

        const qreal tabH = 26.0;
        const qreal tabGap = 6.0;
        const qreal startY = outer.top() + 26.0;
        const int curActive = primaryActivePageIndex();

        for (int i = 0; i < tabs.size() && i < 12; ++i) {
            const TabInfo &t = tabs[i];
            const int tw = qBound(48, p.fontMetrics().horizontalAdvance(t.title) + 18, 118);
            const qreal ty = startY + i * (tabH + tabGap);
            if (ty + tabH > outer.bottom() - 18.0) break;
            const bool isCurrent = (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage)
                                       ? (t.pageIdx == curActive)
                                       : ((t.pageIdx / 2) == m_viewIndex);
            const QRectF r(outer.right() + 6.0, ty, isCurrent ? (tw + 6.0) : tw, tabH);
            const QPainterPath tp = MCanvasSketchbookRender::selectiveRoundedRect(r, 0.0, 9.0, 9.0, 0.0);
            p.fillPath(tp, isCurrent ? t.col : t.col.darker(130));
            p.setPen(QPen(QColor(255, 255, 255, isCurrent ? 140 : 45), 1.0));
            p.drawPath(tp);
            p.setPen(QColor("#FFFFFF"));
            p.drawText(r.adjusted(6, 0, -6, 0), Qt::AlignCenter,
                       p.fontMetrics().elidedText(t.title, Qt::ElideRight, int(r.width() - 12)));
            m_chapterTabHits.append(qMakePair(r, t.pageIdx));
        }
        p.restore();
    }

    void leaveEvent(QEvent *) override
    {
        if (m_hoverCornerActive) {
            m_hoverCornerActive = false;
            setCursor(Qt::ArrowCursor);
            update();
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (!m_doc || m_flipping) return;
        const QPointF pos = mouseLocalPos(event);
        m_hoverCornerActive = false;

        // Clicking a colored chapter ribbon tab jumps straight to that chapter spread!
        for (const auto &hit : m_chapterTabHits) {
            if (hit.first.contains(pos)) {
                const int targetView = (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage)
                                           ? hit.second
                                           : (hit.second / 2);
                jumpToViewIndex(targetView, true);
                return;
            }
        }

        // Cover views: click opens/closes book cleanly
        if (m_viewIndex == -1) {
            const QRectF cov = coverRectForStage();
            if (cov.contains(pos)) {
                if (!m_previewMode && event->button() == Qt::RightButton) {
                    Q_EMIT requestEditCover();
                } else if (event->button() == Qt::LeftButton) {
                    stepForward();
                }
            }
            return;
        }
        if (m_viewIndex >= m_doc->spreadCount()) {
            if (coverRectForStage().contains(pos) && event->button() == Qt::LeftButton) {
                stepBackward();
            }
            return;
        }

        if (event->button() != Qt::LeftButton) return;

        // Preview mode: grab anywhere on a page to start a reactive pointer-following corner curl, or click to flip!
        if (m_previewMode) {
            const QRectF book = bookOuterRect();
            if (book.contains(pos)) {
                bool goForward = true;
                switch (m_doc->flipDir) {
                case MCanvasBookFlipDir::RightToLeft: goForward = pos.x() >= book.center().x(); break;
                case MCanvasBookFlipDir::LeftToRight: goForward = pos.x() < book.center().x(); break;
                case MCanvasBookFlipDir::BottomToTop: goForward = pos.y() >= book.center().y(); break;
                case MCanvasBookFlipDir::TopToBottom: goForward = pos.y() < book.center().y(); break;
                }
                m_cornerDragArmed = true;
                m_cornerDragForward = goForward;
                m_cornerDragStart = pos;
                m_cornerDragBookRect = book;
                setCursor(Qt::ClosedHandCursor);
            }
            return;
        }

        // Edit mode: 1) Check handles on currently selected item first
        if (m_selectedPage >= 0 && !m_selectedItemId.isEmpty()) {
            const QRectF pgRect = rectForPageIndex(m_selectedPage);
            if (!pgRect.isNull()) {
                if (MCanvasSketchbookItem *it = findItem(m_selectedPage, m_selectedItemId)) {
                    const QRectF itemRect = itemScreenRect(*it, pgRect);
                    const DragMode hitHandle = hitTestHandles(*it, itemRect, pos);
                    if (hitHandle != DragNone) {
                        m_dragMode = hitHandle;
                        m_dragStartPos = pos;
                        m_dragOrigItem = *it;
                        m_dragPageRect = pgRect;
                        return;
                    }
                }
            }
        }

        // Edit mode: 1b) If user explicitly grabs the outer corner peel zone, prioritize tactile corner-curl page turning!
        {
            bool goFwd = true;
            if (hitTestOuterCornerZone(pos, &goFwd)) {
                const int target = m_viewIndex + (goFwd ? 1 : -1);
                if (target >= -1 && target <= m_doc->spreadCount()) {
                    m_cornerDragArmed = true;
                    m_cornerDragForward = goFwd;
                    m_cornerDragStart = pos;
                    m_cornerDragBookRect = bookOuterRect();
                    setCursor(Qt::ClosedHandCursor);
                    return;
                }
            }
        }

        // 2) Hit test items on visible page(s) top-to-bottom (last drawn = top)
        const QList<int> visPages = visiblePageIndices(m_viewIndex);
        for (int pgIdx : visPages) {
            const QRectF pgRect = rectForPageIndex(pgIdx);
            if (!pgRect.contains(pos) || pgIdx < 0 || pgIdx >= m_doc->pages.size()) continue;
            const auto &items = m_doc->pages[pgIdx].items;
            for (int i = items.size() - 1; i >= 0; --i) {
                const MCanvasSketchbookItem &it = items[i];
                const QRectF ir = itemScreenRect(it, pgRect);
                QTransform inv;
                inv.translate(ir.center().x(), ir.center().y());
                inv.rotate(-it.rotation);
                inv.translate(-ir.center().x(), -ir.center().y());
                const QPointF localPt = inv.map(pos);
                if (ir.contains(localPt)) {
                    setSelectedItem(pgIdx, it.id);
                    m_dragMode = DragMove;
                    m_dragStartPos = pos;
                    m_dragOrigItem = it;
                    m_dragPageRect = pgRect;
                    return;
                }
            }
        }

        // Clicked empty page background -> also arm corner-drag if near the outer 16% edge, and set active target page!
        const QRectF book = bookOuterRect();
        if (book.contains(pos)) {
            const bool vert = m_doc->isVerticalFlip();
            const qreal edgeZone = vert ? book.height() * 0.16 : book.width() * 0.16;
            const bool nearEdgeB = vert ? (pos.y() >= book.bottom() - edgeZone) : (pos.x() >= book.right() - edgeZone);
            const bool nearEdgeA = vert ? (pos.y() <= book.top() + edgeZone) : (pos.x() <= book.left() + edgeZone);
            if (nearEdgeB || nearEdgeA) {
                bool goForward = nearEdgeB;
                if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
                    m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
                    goForward = !goForward;
                }
                m_cornerDragArmed = true;
                m_cornerDragForward = goForward;
                m_cornerDragStart = pos;
                m_cornerDragBookRect = book;
            }
        }

        for (int pgIdx : visPages) {
            const QRectF pgRect = rectForPageIndex(pgIdx);
            if (pgRect.contains(pos) && pgIdx >= 0 && pgIdx < m_doc->pages.size()) {
                setActivePageIndex(pgIdx);
                break;
            }
        }
        setSelectedItem(-1, QString());
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (!m_doc || m_previewMode || m_flipping) return;
        if (m_viewIndex == -1 && coverRectForStage().contains(mouseLocalPos(event))) {
            Q_EMIT requestEditCover();
            return;
        }
        if (m_selectedPage >= 0 && !m_selectedItemId.isEmpty()) {
            if (MCanvasSketchbookItem *it = findItem(m_selectedPage, m_selectedItemId)) {
                if (it->kind == MCanvasBookMediaKind::TextNote) {
                    bool ok = false;
                    const QString newText = QInputDialog::getMultiLineText(
                        this, tr("Edit Page Note"), tr("Text:"), it->text, &ok);
                    if (ok) {
                        it->text = newText;
                        update();
                        Q_EMIT documentModified();
                    }
                }
            }
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const QPointF pos = mouseLocalPos(event);

        // Live Pointer-Reactive Corner-Curl Page Turning!
        if (m_doc && (m_cornerDragArmed || m_interactiveFlip)) {
            const qreal moveDist = QLineF(m_cornerDragStart, pos).length();
            if (!m_interactiveFlip && moveDist >= 4.0) {
                const int target = m_viewIndex + (m_cornerDragForward ? 1 : -1);
                if (target >= -1 && target <= m_doc->spreadCount() && prepareFlipBuffers(target)) {
                    const bool fromIsBook = (m_flipFromIndex >= 0 && m_flipFromIndex < m_doc->spreadCount());
                    const bool toIsBook = (m_flipTargetIndex >= 0 && m_flipTargetIndex < m_doc->spreadCount());
                    m_interactiveFlip = true;
                    m_flipping = true;
                    m_flipCancelling = false;
                    // Use true 2D pointer-tracking corner curl for all book spread/page turns!
                    m_curlMode = (fromIsBook && toIsBook);
                    if (m_curlMode) {
                        setupCurlGeometryForGrab(m_cornerDragStart);
                    }
                }
            }
            if (m_interactiveFlip) {
                if (m_curlMode) {
                    // Translate grabbed corner directly by the pointer drag vector from press point
                    const QPointF desired = m_curlCorner + (pos - m_cornerDragStart);
                    m_curlPointerPos = constrainCurlPoint(desired);
                    const qreal span = qMax(1.0, QLineF(m_curlCorner, m_curlTargetRest).length());
                    const QPointF axis = (m_curlTargetRest - m_curlCorner) / span;
                    const QPointF d = m_curlPointerPos - m_curlCorner;
                    m_flipProgress = qBound(0.01, (d.x() * axis.x() + d.y() * axis.y()) / span, 0.99);
                } else {
                    const bool vert = m_doc->isVerticalFlip();
                    const qreal rawDelta = vert ? (pos.y() - m_cornerDragStart.y()) : (pos.x() - m_cornerDragStart.x());
                    bool sweepNeg = m_cornerDragForward;
                    if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
                        m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
                        sweepNeg = !m_cornerDragForward;
                    }
                    const qreal directedDelta = sweepNeg ? -rawDelta : rawDelta;
                    const qreal span = qMax(140.0, (vert ? m_cornerDragBookRect.height() : m_cornerDragBookRect.width()) * 0.72);
                    m_flipProgress = qBound(0.02, directedDelta / span, 0.98);
                }
                update();
            }
            return;
        }

        // Hover cue: gently lift a tactile mini dog-ear curl ONLY when hovering a real turnable interior page!
        if (m_doc && m_dragMode == DragNone && !m_flipping &&
            m_viewIndex >= 0 && m_viewIndex < m_doc->spreadCount()) {
            bool goFwd = true;
            bool overCorner = false;
            if (hitTestOuterCornerZone(pos, &goFwd)) {
                const int nextView = m_viewIndex + (goFwd ? 1 : -1);
                if (nextView >= 0 && nextView < m_doc->spreadCount()) {
                    QRectF aR, bR;
                    int pA = -1, pB = -1;
                    computePageRects(m_viewIndex, &aR, &bR, &pA, &pB);
                    const bool isSingle = (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) || bR.isNull();
                    bool sweepBtoA = goFwd;
                    if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
                        m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
                        sweepBtoA = !goFwd;
                    }
                    const int hoveredPage = isSingle ? pA : (sweepBtoA ? pB : pA);
                    overCorner = (hoveredPage >= 0);
                }
            }
            if (overCorner != m_hoverCornerActive || overCorner) {
                m_hoverCornerActive = overCorner;
                m_hoverCornerForward = goFwd;
                m_hoverPos = pos;
                setCursor(overCorner ? Qt::OpenHandCursor : Qt::ArrowCursor);
                update();
            }
        }

        if (!m_doc || m_dragMode == DragNone || m_selectedPage < 0) return;
        MCanvasSketchbookItem *it = findItem(m_selectedPage, m_selectedItemId);
        if (!it || m_dragPageRect.width() < 10.0 || m_dragPageRect.height() < 10.0) return;

        const QPointF delta = pos - m_dragStartPos;

        if (m_dragMode == DragMove) {
            it->x = m_dragOrigItem.x + delta.x() / m_dragPageRect.width();
            it->y = m_dragOrigItem.y + delta.y() / m_dragPageRect.height();

            // Detect live cross-spine hover over the partner page so we highlight it as a drop target
            m_dragHoverPage = -1;
            const QPointF itemCenter = itemScreenRect(*it, m_dragPageRect).center();
            const QList<int> vis = visiblePageIndices(m_viewIndex);
            for (int pgIdx : vis) {
                if (pgIdx == m_selectedPage) continue;
                const QRectF targetRect = rectForPageIndex(pgIdx);
                if (targetRect.contains(pos) || targetRect.contains(itemCenter)) {
                    m_dragHoverPage = pgIdx;
                    break;
                }
            }
            update();
        } else if (m_dragMode == DragRotate) {
            const QRectF origRect = itemScreenRect(m_dragOrigItem, m_dragPageRect);
            const QPointF c = origRect.center();
            const qreal a0 = qAtan2(m_dragStartPos.y() - c.y(), m_dragStartPos.x() - c.x());
            const qreal a1 = qAtan2(pos.y() - c.y(), pos.x() - c.x());
            qreal deg = m_dragOrigItem.rotation + qRadiansToDegrees(a1 - a0);
            // Gentle magnetic snap every 90 degrees
            const qreal snapped = qRound(deg / 90.0) * 90.0;
            if (qAbs(deg - snapped) < 4.5) deg = snapped;
            it->rotation = deg;
            update();
        } else {
            // Corner resize (aspect-locked unless Shift held)
            const bool keepAspect = !(event->modifiers() & Qt::ShiftModifier);
            qreal dx = delta.x() / m_dragPageRect.width();
            qreal dy = delta.y() / m_dragPageRect.height();

            qreal nx = m_dragOrigItem.x;
            qreal ny = m_dragOrigItem.y;
            qreal nw = m_dragOrigItem.w;
            qreal nh = m_dragOrigItem.h;
            const qreal aspect = m_dragOrigItem.w / qMax(0.01, m_dragOrigItem.h);

            if (m_dragMode == DragResizeBR) {
                nw = qMax(0.05, m_dragOrigItem.w + dx);
                nh = keepAspect ? (nw / aspect) : qMax(0.05, m_dragOrigItem.h + dy);
            } else if (m_dragMode == DragResizeBL) {
                nw = qMax(0.05, m_dragOrigItem.w - dx);
                nx = m_dragOrigItem.x + (m_dragOrigItem.w - nw);
                nh = keepAspect ? (nw / aspect) : qMax(0.05, m_dragOrigItem.h + dy);
            } else if (m_dragMode == DragResizeTR) {
                nw = qMax(0.05, m_dragOrigItem.w + dx);
                nh = keepAspect ? (nw / aspect) : qMax(0.05, m_dragOrigItem.h - dy);
                ny = m_dragOrigItem.y + (m_dragOrigItem.h - nh);
            } else if (m_dragMode == DragResizeTL) {
                nw = qMax(0.05, m_dragOrigItem.w - dx);
                nh = keepAspect ? (nw / aspect) : qMax(0.05, m_dragOrigItem.h - dy);
                nx = m_dragOrigItem.x + (m_dragOrigItem.w - nw);
                ny = m_dragOrigItem.y + (m_dragOrigItem.h - nh);
            }
            it->x = nx;
            it->y = ny;
            it->w = qBound(0.05, nw, 2.5);
            it->h = qBound(0.05, nh, 2.5);
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_interactiveFlip || m_cornerDragArmed) {
            const bool wasInteractive = m_interactiveFlip;
            const bool goFwd = m_cornerDragForward;
            m_cornerDragArmed = false;
            setCursor(Qt::ArrowCursor);

            if (wasInteractive) {
                const bool commitTurn = (m_flipProgress >= 0.24);
                m_flipCancelling = !commitTurn;
                if (commitTurn && m_flipSoundEnabled) {
                    playPaperFlipSound();
                }
                m_flipAnim->stop();
                if (m_curlMode) {
                    m_curlCancelling = !commitTurn;
                    m_curlAnimStartPos = m_curlPointerPos;
                    m_curlAnimEndPos = commitTurn ? m_curlTargetRest : m_curlCorner;
                    const int remainMs = commitTurn
                        ? qBound(180, qRound((1.0 - m_flipProgress) * 440.0), 440)
                        : qBound(140, qRound(m_flipProgress * 320.0), 320);
                    m_flipAnim->setDuration(remainMs);
                    m_flipAnim->setStartValue(0.0);
                    m_flipAnim->setEndValue(1.0);
                    m_flipAnim->start();
                } else {
                    const int remainMs = commitTurn
                        ? qBound(140, qRound((1.0 - m_flipProgress) * 460.0), 460)
                        : qBound(120, qRound(m_flipProgress * 380.0), 380);
                    m_flipAnim->setDuration(remainMs);
                    m_flipAnim->setStartValue(m_flipProgress);
                    m_flipAnim->setEndValue(commitTurn ? 1.0 : 0.0);
                    m_flipAnim->start();
                }
            } else if (m_previewMode) {
                // Quick click in Preview mode flips immediately!
                if (goFwd) stepForward();
                else stepBackward();
            }
            return;
        }

        if (m_dragMode == DragNone) return;

        // If dragged across the spine onto the partner page in Two-Page Spread, transfer ownership cleanly!
        if (m_dragMode == DragMove && m_doc && m_selectedPage >= 0 && !m_selectedItemId.isEmpty()) {
            const QPointF releasePos = mouseLocalPos(event);
            const MCanvasSketchbookItem *curIt = findItem(m_selectedPage, m_selectedItemId);
            const QPointF itemCenter = curIt ? itemScreenRect(*curIt, m_dragPageRect).center() : releasePos;
            const QList<int> vis = visiblePageIndices(m_viewIndex);
            for (int pgIdx : vis) {
                if (pgIdx == m_selectedPage) continue;
                const QRectF targetRect = rectForPageIndex(pgIdx);
                if ((targetRect.contains(releasePos) || targetRect.contains(itemCenter)) &&
                    pgIdx >= 0 && pgIdx < m_doc->pages.size()) {
                    if (MCanvasSketchbookItem *oldIt = findItem(m_selectedPage, m_selectedItemId)) {
                        const QRectF screenR = itemScreenRect(*oldIt, m_dragPageRect);
                        MCanvasSketchbookItem moved = *oldIt;
                        moved.x = (screenR.left() - targetRect.left()) / targetRect.width();
                        moved.y = (screenR.top() - targetRect.top()) / targetRect.height();
                        moved.w = screenR.width() / targetRect.width();
                        moved.h = screenR.height() / targetRect.height();
                        auto &oldList = m_doc->pages[m_selectedPage].items;
                        for (int i = 0; i < oldList.size(); ++i) {
                            if (oldList[i].id == moved.id) {
                                oldList.removeAt(i);
                                break;
                            }
                        }
                        m_doc->pages[pgIdx].items.append(moved);
                        m_selectedPage = pgIdx;
                        m_activePageIndex = pgIdx;
                        Q_EMIT selectionChanged(m_selectedPage, m_selectedItemId);
                        Q_EMIT activePageChanged();
                        break;
                    }
                }
            }
        }

        m_dragHoverPage = -1;
        m_dragMode = DragNone;
        update();
        Q_EMIT documentModified();
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasUrls()) {
            event->acceptProposedAction();
        }
    }

    void dropEvent(QDropEvent *event) override
    {
        if (!m_doc || !event->mimeData()->hasUrls()) return;
        QStringList paths;
        for (const QUrl &u : event->mimeData()->urls()) {
            if (u.isLocalFile()) paths.append(u.toLocalFile());
        }
        if (paths.isEmpty()) return;

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF dropPos = event->position();
#else
        const QPointF dropPos = event->posF();
#endif

        // Pick which visible page the user dropped onto
        int targetPage = primaryActivePageIndex();
        QPointF normPos(0.5, 0.5);
        for (int pgIdx : visiblePageIndices(m_viewIndex)) {
            const QRectF r = rectForPageIndex(pgIdx);
            if (r.contains(dropPos)) {
                targetPage = pgIdx;
                normPos = QPointF((dropPos.x() - r.left()) / qMax(1.0, r.width()),
                                  (dropPos.y() - r.top()) / qMax(1.0, r.height()));
                break;
            }
        }
        if (targetPage >= 0) {
            Q_EMIT filesDroppedOnPage(targetPage, paths, normPos);
            event->acceptProposedAction();
        }
    }

private:
    enum DragMode {
        DragNone = 0,
        DragMove,
        DragResizeTL,
        DragResizeTR,
        DragResizeBR,
        DragResizeBL,
        DragRotate
    };

    void reloadCoverImage()
    {
        if (m_doc && !m_doc->cover.coverImageRelPath.isEmpty()) {
            m_coverImage = MCanvasSketchbookStore::loadArtworkOrImageFile(
                m_doc->assetAbsolutePath(m_doc->cover.coverImageRelPath));
        } else {
            m_coverImage = QImage();
        }
    }

    void clearMediaCaches()
    {
        m_imageCache.clear();
        for (QMovie *mv : m_movies) {
            if (mv) {
                mv->stop();
                mv->deleteLater();
            }
        }
        m_movies.clear();
    }

    QList<int> visiblePageIndices(int vIdx) const
    {
        QList<int> out;
        if (!m_doc || vIdx < 0 || vIdx >= m_doc->spreadCount()) return out;
        if (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) {
            out.append(vIdx);
        } else {
            const int a = vIdx * 2;
            const int b = vIdx * 2 + 1;
            if (a < m_doc->pages.size()) out.append(a);
            if (b < m_doc->pages.size()) out.append(b);
        }
        return out;
    }

    void ensureMediaLoadedForPages(const QList<int> &pageIndices)
    {
        if (!m_doc) return;
        for (int pgIdx : pageIndices) {
            if (pgIdx < 0 || pgIdx >= m_doc->pages.size()) continue;
            for (const MCanvasSketchbookItem &it : m_doc->pages[pgIdx].items) {
                if (it.kind == MCanvasBookMediaKind::TextNote) continue;
                // Animated GIF or extracted looping video preview -> QMovie
                QString animPath;
                if (it.kind == MCanvasBookMediaKind::Gif) {
                    animPath = m_doc->assetAbsolutePath(it.assetRelPath);
                } else if (it.kind == MCanvasBookMediaKind::Video && !it.previewRelPath.isEmpty()) {
                    animPath = m_doc->assetAbsolutePath(it.previewRelPath);
                }
                if (!animPath.isEmpty() && QFileInfo::exists(animPath)) {
                    if (!m_movies.contains(it.id)) {
                        auto *mv = new QMovie(animPath, QByteArray(), this);
                        mv->setCacheMode(QMovie::CacheAll);
                        connect(mv, &QMovie::frameChanged, this, [this, id = it.id, mv]() {
                            m_imageCache.insert(id, mv->currentImage());
                            update();
                        });
                        mv->start();
                        m_imageCache.insert(it.id, mv->currentImage());
                        m_movies.insert(it.id, mv);
                    }
                    continue;
                }

                // Static image or video poster
                if (!m_imageCache.contains(it.id)) {
                    const QString p = !it.posterRelPath.isEmpty()
                                          ? m_doc->assetAbsolutePath(it.posterRelPath)
                                          : m_doc->assetAbsolutePath(it.assetRelPath);
                    if (!p.isEmpty()) {
                        QImage img = MCanvasSketchbookStore::loadArtworkOrImageFile(p);
                        if (!img.isNull()) {
                            // Downscale ultra-huge images for silky 60fps interaction while keeping print quality on export
                            if (img.width() > 2200 || img.height() > 2200) {
                                img = img.scaled(2200, 2200, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                            }
                            m_imageCache.insert(it.id, img);
                        }
                    }
                }
            }
        }
    }

    void syncActiveMovies()
    {
        const QList<int> active = visiblePageIndices(m_viewIndex);
        ensureMediaLoadedForPages(active);
        QSet<QString> activeIds;
        if (m_doc) {
            for (int pgIdx : active) {
                if (pgIdx < 0 || pgIdx >= m_doc->pages.size()) continue;
                for (const MCanvasSketchbookItem &it : m_doc->pages[pgIdx].items) {
                    activeIds.insert(it.id);
                }
            }
        }
        for (auto it = m_movies.begin(); it != m_movies.end(); ++it) {
            if (!it.value()) continue;
            if (activeIds.contains(it.key())) {
                if (it.value()->state() != QMovie::Running) it.value()->start();
            } else {
                it.value()->setPaused(true);
            }
        }
    }

    QRectF coverRectForStage() const
    {
        const qreal padX = 56.0;
        const qreal padTop = 52.0;
        const qreal padBot = 92.0;
        const qreal availW = qMax(180.0, width() - 2 * padX);
        const qreal availH = qMax(180.0, height() - padTop - padBot);
        const qreal aspect = m_doc ? (qreal(qMax(1, m_doc->pageWidthPx)) / qreal(qMax(1, m_doc->pageHeightPx))) : 0.8;
        qreal h = availH;
        qreal w = h * aspect;
        if (w > availW) {
            w = availW;
            h = w / aspect;
        }
        return QRectF((width() - w) * 0.5, padTop + (availH - h) * 0.5, w, h);
    }

    void computePageRects(int vIdx, QRectF *slotA, QRectF *slotB, int *pageA, int *pageB) const
    {
        *slotA = QRectF();
        *slotB = QRectF();
        *pageA = -1;
        *pageB = -1;
        if (!m_doc || vIdx < 0 || vIdx >= m_doc->spreadCount()) return;

        const qreal padX = 56.0;
        const qreal padTop = 50.0;
        const qreal padBot = 92.0;
        const qreal availW = qMax(200.0, width() - 2 * padX);
        const qreal availH = qMax(200.0, height() - padTop - padBot);
        const qreal aspect = qreal(qMax(1, m_doc->pageWidthPx)) / qreal(qMax(1, m_doc->pageHeightPx));

        if (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) {
            qreal ph = availH;
            qreal pw = ph * aspect;
            if (pw > availW) {
                pw = availW;
                ph = pw / aspect;
            }
            *slotA = QRectF((width() - pw) * 0.5, padTop + (availH - ph) * 0.5, pw, ph);
            *pageA = vIdx;
            return;
        }

        const bool vert = m_doc->isVerticalFlip();
        int idx1 = vIdx * 2;
        int idx2 = vIdx * 2 + 1;
        if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
            m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
            std::swap(idx1, idx2);
        }

        if (vert) {
            qreal ph = availH * 0.5;
            qreal pw = ph * aspect;
            if (pw > availW) {
                pw = availW;
                ph = pw / aspect;
            }
            const qreal left = (width() - pw) * 0.5;
            const qreal top = padTop + (availH - ph * 2.0) * 0.5;
            *slotA = QRectF(left, top, pw, ph);
            *slotB = QRectF(left, top + ph, pw, ph);
        } else {
            qreal ph = availH;
            qreal pw = ph * aspect;
            if (pw * 2.0 > availW) {
                pw = availW * 0.5;
                ph = pw / aspect;
            }
            const qreal left = (width() - pw * 2.0) * 0.5;
            const qreal top = padTop + (availH - ph) * 0.5;
            *slotA = QRectF(left, top, pw, ph);
            *slotB = QRectF(left + pw, top, pw, ph);
        }
        *pageA = (idx1 >= 0 && idx1 < m_doc->pages.size()) ? idx1 : -1;
        *pageB = (idx2 >= 0 && idx2 < m_doc->pages.size()) ? idx2 : -1;
    }

    QRectF bookOuterRect() const
    {
        if (m_viewIndex < 0 || !m_doc || m_viewIndex >= m_doc->spreadCount()) {
            return coverRectForStage();
        }
        QRectF a, b;
        int pa = -1, pb = -1;
        computePageRects(m_viewIndex, &a, &b, &pa, &pb);
        return b.isNull() ? a : a.united(b);
    }

    QRectF rectForPageIndex(int pgIdx) const
    {
        QRectF a, b;
        int pa = -1, pb = -1;
        computePageRects(m_viewIndex, &a, &b, &pa, &pb);
        if (pgIdx == pa) return a;
        if (pgIdx == pb) return b;
        return QRectF();
    }

    MCanvasSketchbookItem *findItem(int pageIndex, const QString &id)
    {
        if (!m_doc || pageIndex < 0 || pageIndex >= m_doc->pages.size()) return nullptr;
        for (MCanvasSketchbookItem &it : m_doc->pages[pageIndex].items) {
            if (it.id == id) return &it;
        }
        return nullptr;
    }

    QRectF itemScreenRect(const MCanvasSketchbookItem &it, const QRectF &pgRect) const
    {
        return QRectF(pgRect.left() + it.x * pgRect.width(),
                      pgRect.top() + it.y * pgRect.height(),
                      it.w * pgRect.width(),
                      it.h * pgRect.height());
    }

    DragMode hitTestHandles(const MCanvasSketchbookItem &it, const QRectF &ir, const QPointF &pos) const
    {
        QTransform inv;
        inv.translate(ir.center().x(), ir.center().y());
        inv.rotate(-it.rotation);
        inv.translate(-ir.center().x(), -ir.center().y());
        const QPointF p = inv.map(pos);
        const qreal hr = 11.0;

        if (QLineF(p, ir.topLeft()).length() <= hr) return DragResizeTL;
        if (QLineF(p, ir.topRight()).length() <= hr) return DragResizeTR;
        if (QLineF(p, ir.bottomRight()).length() <= hr) return DragResizeBR;
        if (QLineF(p, ir.bottomLeft()).length() <= hr) return DragResizeBL;
        const QPointF rotKnob(ir.center().x(), ir.top() - 22.0);
        if (QLineF(p, rotKnob).length() <= hr + 2.0) return DragRotate;
        return DragNone;
    }

    void ensureActivePageInCurrentView()
    {
        if (!m_doc || m_doc->pages.isEmpty()) {
            m_activePageIndex = -1;
            return;
        }
        const QList<int> vis = visiblePageIndices(m_viewIndex);
        if (!vis.isEmpty()) {
            if (!vis.contains(m_activePageIndex)) {
                m_activePageIndex = vis.first();
            }
        } else {
            m_activePageIndex = qBound(0, m_activePageIndex, m_doc->pages.size() - 1);
        }
    }

    QPixmap renderPageToPixmap(int pageIdx, const QRectF &logicalRect, MCanvasSketchbookRender::SpineEdge sp) const
    {
        if (!m_doc || logicalRect.width() < 2.0 || logicalRect.height() < 2.0) return QPixmap();
        const qreal dpr = qBound(1.0, devicePixelRatioF(), 2.0);
        const int pw = qMax(2, qRound(logicalRect.width() * dpr));
        const int ph = qMax(2, qRound(logicalRect.height() * dpr));
        QPixmap pm(pw, ph);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter gp(&pm);
        gp.setRenderHint(QPainter::Antialiasing, true);
        gp.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QRectF r(0.0, 0.0, logicalRect.width(), logicalRect.height());
        if (pageIdx >= 0 && pageIdx < m_doc->pages.size()) {
            MCanvasSketchbookRender::paintPage(gp, r, *m_doc, pageIdx, m_imageCache, sp, true, true);
        } else {
            gp.fillRect(r, m_doc->paperColor);
        }
        return pm;
    }

    QPixmap renderCoverToPixmap(bool front, const QRectF &logicalRect) const
    {
        if (!m_doc || logicalRect.width() < 2.0 || logicalRect.height() < 2.0) return QPixmap();
        const qreal dpr = qBound(1.0, devicePixelRatioF(), 2.0);
        const int pw = qMax(2, qRound(logicalRect.width() * dpr));
        const int ph = qMax(2, qRound(logicalRect.height() * dpr));
        QPixmap pm(pw, ph);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter gp(&pm);
        gp.setRenderHint(QPainter::Antialiasing, true);
        gp.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QRectF r(0.0, 0.0, logicalRect.width(), logicalRect.height());
        if (front) {
            MCanvasSketchbookRender::paintFrontCover(gp, r, *m_doc, m_coverImage, true);
        } else {
            MCanvasSketchbookRender::paintBackCover(gp, r, *m_doc);
        }
        return pm;
    }

    void paintFloatingDraggedItem(QPainter &p) const
    {
        if (m_previewMode || m_dragMode != DragMove || m_selectedPage < 0 || m_selectedItemId.isEmpty() || !m_doc) {
            return;
        }
        const QRectF pgRect = rectForPageIndex(m_selectedPage);
        if (pgRect.isNull()) return;
        const MCanvasSketchbookItem *sel = nullptr;
        for (const MCanvasSketchbookItem &it : m_doc->pages[m_selectedPage].items) {
            if (it.id == m_selectedItemId) { sel = &it; break; }
        }
        if (!sel) return;

        const QRectF dst = itemScreenRect(*sel, pgRect);
        p.save();
        p.translate(dst.center());
        p.rotate(sel->rotation);
        p.translate(-dst.center());

        // Subtle lifted drop shadow so the artwork visibly floats above the center spine
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 82));
        p.drawRoundedRect(dst.translated(5.0, 10.0), 4.0, 4.0);
        p.restore();

        p.setOpacity(qBound(0.05, sel->opacity, 1.0));
        if (sel->kind == MCanvasBookMediaKind::TextNote) {
            QFont f(QStringLiteral("Inter"));
            f.setPixelSize(qMax(10, qRound(sel->fontSize * (pgRect.height() / 900.0))));
            f.setWeight(QFont::Medium);
            p.setFont(f);
            p.setPen(sel->textColor);
            p.drawText(dst, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, sel->text);
        } else {
            const QImage img = m_imageCache.value(sel->id);
            if (!img.isNull()) {
                if (sel->multiplyBlend) {
                    p.setCompositionMode(QPainter::CompositionMode_Multiply);
                }
                p.drawImage(dst, img);
            } else {
                p.fillRect(dst, QColor(40, 40, 52, 220));
            }
        }
        p.restore();
    }

    bool prepareFlipBuffers(int targetIdx)
    {
        if (!m_doc || targetIdx == m_viewIndex) return false;
        const int clamped = qBound(-1, targetIdx, m_doc->spreadCount());
        if (clamped == m_viewIndex) return false;

        setSelectedItem(-1, QString());
        m_flipFromIndex = m_viewIndex;
        m_flipTargetIndex = clamped;
        m_flipForward = (clamped > m_viewIndex);
        m_flipProgress = 0.0;
        m_flipFrontPix = QPixmap();
        m_flipBackPix = QPixmap();

        // Preload images for both spreads so the 3D perspective turn is silky 60fps
        ensureMediaLoadedForPages(visiblePageIndices(m_flipFromIndex));
        ensureMediaLoadedForPages(visiblePageIndices(m_flipTargetIndex));

        const bool fromIsBook = (m_flipFromIndex >= 0 && m_flipFromIndex < m_doc->spreadCount());
        const bool toIsBook = (m_flipTargetIndex >= 0 && m_flipTargetIndex < m_doc->spreadCount());
        const bool vert = m_doc->isVerticalFlip();

        if (fromIsBook && toIsBook) {
            QRectF aFrom, bFrom, aTo, bTo;
            int pFromA = -1, pFromB = -1, pToA = -1, pToB = -1;
            computePageRects(m_flipFromIndex, &aFrom, &bFrom, &pFromA, &pFromB);
            computePageRects(m_flipTargetIndex, &aTo, &bTo, &pToA, &pToB);

            if (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) {
                const auto sp = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;
                m_flipFrontPix = renderPageToPixmap(m_flipForward ? pFromA : pToA, aFrom, sp);
                m_flipBackPix = renderPageToPixmap(m_flipForward ? pToA : pFromA, aTo, sp);
            } else {
                bool sweepBtoA = m_flipForward;
                if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
                    m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
                    sweepBtoA = !m_flipForward;
                }
                const auto spA = vert ? MCanvasSketchbookRender::SpineBottom : MCanvasSketchbookRender::SpineRight;
                const auto spB = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;

                const int frontPg = sweepBtoA ? pFromB : pFromA;
                const QRectF frontRect = sweepBtoA ? bFrom : aFrom;
                const auto frontSp = sweepBtoA ? spB : spA;

                const int backPg = sweepBtoA ? pToA : pToB;
                const QRectF backRect = sweepBtoA ? aTo : bTo;
                const auto backSp = sweepBtoA ? spA : spB;

                m_flipFrontPix = renderPageToPixmap(frontPg, frontRect, frontSp);
                m_flipBackPix = renderPageToPixmap(backPg, backRect, backSp);
            }
        } else {
            // Cover <-> Spread: pre-render BOTH the cover board AND the inside page attached to it!
            const QRectF covRect = coverRectForStage();
            const bool isFrontCov = (m_flipFromIndex == -1 || m_flipTargetIndex == -1);
            const int bookIdx = fromIsBook ? m_flipFromIndex : m_flipTargetIndex;
            m_flipFrontPix = renderCoverToPixmap(isFrontCov, covRect);

            if (m_doc->layoutMode == MCanvasBookLayoutMode::TwoPageSpread &&
                bookIdx >= 0 && bookIdx < m_doc->spreadCount()) {
                QRectF aBook, bBook;
                int pBookA = -1, pBookB = -1;
                computePageRects(bookIdx, &aBook, &bBook, &pBookA, &pBookB);
                const auto spA = vert ? MCanvasSketchbookRender::SpineBottom : MCanvasSketchbookRender::SpineRight;
                const auto spB = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;
                if (isFrontCov) {
                    m_flipBackPix = renderPageToPixmap(pBookA, aBook, spA);
                } else {
                    m_flipBackPix = renderPageToPixmap(pBookB, bBook, spB);
                }
            }
        }
        return true;
    }

    void startFlipTo(int targetIdx)
    {
        if (!prepareFlipBuffers(targetIdx)) return;
        const bool fromIsBook = (m_flipFromIndex >= 0 && m_flipFromIndex < m_doc->spreadCount());
        const bool toIsBook = (m_flipTargetIndex >= 0 && m_flipTargetIndex < m_doc->spreadCount());
        m_flipping = true;
        m_flipCancelling = false;
        m_interactiveFlip = false;
        m_curlMode = false;
        if (m_flipSoundEnabled) {
            playPaperFlipSound();
        }
        m_flipAnim->stop();
        m_flipAnim->setDuration((!fromIsBook || !toIsBook) ? 660 : 560);
        m_flipAnim->setStartValue(0.0);
        m_flipAnim->setEndValue(1.0);
        m_flipAnim->start();
    }

    // Detects whether pos is inside a tactile outer page corner peel zone (all 4 corners of the open book)
    bool hitTestOuterCornerZone(const QPointF &pos, bool *outGoForward) const
    {
        if (!m_doc || m_viewIndex < 0 || m_viewIndex >= m_doc->spreadCount()) return false;
        const QRectF book = bookOuterRect();
        if (!book.contains(pos)) return false;
        const bool vert = m_doc->isVerticalFlip();
        const qreal cornerW = qBound(42.0, book.width() * 0.14, 110.0);
        const qreal cornerH = qBound(42.0, book.height() * 0.22, 130.0);

        bool nearB = false;
        bool nearA = false;
        if (vert) {
            const bool nearSide = (pos.x() <= book.left() + cornerW) || (pos.x() >= book.right() - cornerW);
            nearB = nearSide && (pos.y() >= book.bottom() - cornerH);
            nearA = nearSide && (pos.y() <= book.top() + cornerH);
        } else {
            const bool nearVert = (pos.y() <= book.top() + cornerH) || (pos.y() >= book.bottom() - cornerH);
            nearB = nearVert && (pos.x() >= book.right() - cornerW);
            nearA = nearVert && (pos.x() <= book.left() + cornerW);
        }
        if (!nearB && !nearA) return false;

        bool goForward = nearB;
        if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
            m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
            goForward = !goForward;
        }
        if (outGoForward) *outGoForward = goForward;
        return true;
    }

    void setupCurlGeometryForGrab(const QPointF &grabPos)
    {
        QRectF aFrom, bFrom;
        int pA = -1, pB = -1;
        computePageRects(m_flipFromIndex, &aFrom, &bFrom, &pA, &pB);
        const bool vert = m_doc->isVerticalFlip();
        const bool isSingle = (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) || bFrom.isNull();

        bool sweepBtoA = m_flipForward;
        if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
            m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
            sweepBtoA = !m_flipForward;
        }
        m_curlSweepBtoA = sweepBtoA;
        m_curlPageRect = isSingle ? aFrom : (sweepBtoA ? bFrom : aFrom);
        const QRectF &R = m_curlPageRect;

        if (vert) {
            const bool grabRight = (grabPos.x() >= R.center().x());
            if (isSingle || sweepBtoA) {
                // Bottom outer edge peeling upward around TOP spine
                m_curlCorner = grabRight ? R.bottomRight() : R.bottomLeft();
                m_curlHingeNear = grabRight ? R.topRight() : R.topLeft();
                m_curlHingeFar  = grabRight ? R.topLeft() : R.topRight();
                m_curlInwardDir = QPointF(0.0, -1.0);
                m_curlTargetRest = isSingle
                    ? QPointF(m_curlCorner.x(), R.top() - R.height() * 0.85)
                    : QPointF(m_curlCorner.x(), R.top() - R.height());
            } else {
                // Top outer edge peeling downward around BOTTOM spine
                m_curlCorner = grabRight ? R.topRight() : R.topLeft();
                m_curlHingeNear = grabRight ? R.bottomRight() : R.bottomLeft();
                m_curlHingeFar  = grabRight ? R.bottomLeft() : R.bottomRight();
                m_curlInwardDir = QPointF(0.0, 1.0);
                m_curlTargetRest = QPointF(m_curlCorner.x(), R.bottom() + R.height());
            }
        } else {
            const bool grabBottom = (grabPos.y() >= R.center().y());
            if (isSingle || sweepBtoA) {
                // Right outer edge peeling leftward around LEFT spine
                m_curlCorner = grabBottom ? R.bottomRight() : R.topRight();
                m_curlHingeNear = grabBottom ? R.bottomLeft() : R.topLeft();
                m_curlHingeFar  = grabBottom ? R.topLeft() : R.bottomLeft();
                m_curlInwardDir = QPointF(-1.0, 0.0);
                m_curlTargetRest = isSingle
                    ? QPointF(R.left() - R.width() * 0.85, m_curlCorner.y())
                    : QPointF(R.left() - R.width(), m_curlCorner.y());
            } else {
                // Left outer edge peeling rightward around RIGHT spine
                m_curlCorner = grabBottom ? R.bottomLeft() : R.topLeft();
                m_curlHingeNear = grabBottom ? R.bottomRight() : R.topRight();
                m_curlHingeFar  = grabBottom ? R.topRight() : R.bottomRight();
                m_curlInwardDir = QPointF(1.0, 0.0);
                m_curlTargetRest = QPointF(R.right() + R.width(), m_curlCorner.y());
            }
        }

        m_curlReachNear = qSqrt(QPointF::dotProduct(m_curlCorner - m_curlHingeNear, m_curlCorner - m_curlHingeNear));
        m_curlReachFar  = qSqrt(QPointF::dotProduct(m_curlCorner - m_curlHingeFar,  m_curlCorner - m_curlHingeFar));
        m_curlPointerPos = constrainCurlPoint(m_curlCorner + m_curlInwardDir * 8.0);
    }

    QPointF constrainCurlPoint(const QPointF &rawPt) const
    {
        auto clampPhysical = [this](QPointF p) -> QPointF {
            // 1. Keep pointer on the turning side of the starting corner (no backward fold past outer edge)
            const QPointF d = p - m_curlCorner;
            const qreal proj = d.x() * m_curlInwardDir.x() + d.y() * m_curlInwardDir.y();
            if (proj < 3.0) {
                p += m_curlInwardDir * (3.0 - proj);
            }
            // 2. Physical paper constraint: paper attached to spine cannot stretch past near or far spine hinge!
            p = clampPointToRadius(p, m_curlHingeNear, qMax(10.0, m_curlReachNear - 0.5));
            p = clampPointToRadius(p, m_curlHingeFar,  qMax(10.0, m_curlReachFar - 0.5));
            return p;
        };

        QPointF p = clampPhysical(rawPt);

        // 3. Keep the reflected curled sheet cleanly inside the visible stage bounds so the top/bottom
        //    edge of the turning page never gets chopped flat off the viewport edge!
        const QRectF &R = m_curlPageRect;
        if (!R.isNull() && width() > 60 && height() > 60) {
            const bool vert = (m_doc && m_doc->isVerticalFlip());
            const QPolygonF pagePoly({R.topLeft(), R.topRight(), R.bottomRight(), R.bottomLeft()});
            const qreal margin = 8.0;
            const QRectF safeBox(margin, margin, qMax(20.0, width() - 2.0 * margin), qMax(20.0, height() - 2.0 * margin));

            auto flapFitsInStage = [&](const QPointF &cand) -> bool {
                const QPointF D = cand - m_curlCorner;
                const qreal len = qSqrt(D.x() * D.x() + D.y() * D.y());
                if (len < 1.0) return true;
                const QPointF N = D / len;
                const QPointF mid = (m_curlCorner + cand) * 0.5;
                const QPolygonF peeled = clipPolygonHalfPlane(pagePoly, mid, N, false);
                for (const QPointF &pt : peeled) {
                    const QPointF rpt = reflectPointAcrossLine(pt, mid, N);
                    if (!safeBox.contains(rpt)) return false;
                }
                return true;
            };

            if (!flapFitsInStage(p)) {
                // Blend perpendicular tilt smoothly toward horizontal/vertical fold until the whole flap fits
                qreal lo = 0.0;
                qreal hi = 1.0;
                QPointF best = p;
                for (int iter = 0; iter < 7; ++iter) {
                    const qreal midT = 0.5 * (lo + hi);
                    QPointF test = p;
                    if (vert) {
                        test.setX(m_curlCorner.x() + (p.x() - m_curlCorner.x()) * (1.0 - midT));
                    } else {
                        test.setY(m_curlCorner.y() + (p.y() - m_curlCorner.y()) * (1.0 - midT));
                    }
                    test = clampPhysical(test);
                    if (flapFitsInStage(test)) {
                        best = test;
                        hi = midT;
                    } else {
                        lo = midT;
                    }
                }
                p = best;
            }
        }
        return p;
    }

    void paintHoverCornerPeek(QPainter &p) const
    {
        if (!m_hoverCornerActive || !m_doc || m_flipping || m_dragMode != DragNone) return;
        const int nextView = m_viewIndex + (m_hoverCornerForward ? 1 : -1);
        // Never show a paper corner curl on the last page (back cover) or before page 1 (front cover)!
        if (nextView < 0 || nextView >= m_doc->spreadCount()) return;

        QRectF aR, bR;
        int pA = -1, pB = -1;
        computePageRects(m_viewIndex, &aR, &bR, &pA, &pB);
        const bool vert = m_doc->isVerticalFlip();
        const bool isSingle = (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) || bR.isNull();

        bool sweepBtoA = m_hoverCornerForward;
        if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
            m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
            sweepBtoA = !m_hoverCornerForward;
        }
        const bool isSlotB = !isSingle && sweepBtoA;
        const int hoveredPage = isSingle ? pA : (isSlotB ? pB : pA);
        if (hoveredPage < 0) return;

        const QRectF &R = isSingle ? aR : (isSlotB ? bR : aR);
        if (R.isNull()) return;

        // Pick closest outer corner of R to hover cursor
        QPointF corner;
        QPointF inward;
        if (vert) {
            const bool right = m_hoverPos.x() >= R.center().x();
            if (isSingle || sweepBtoA) {
                corner = right ? R.bottomRight() : R.bottomLeft();
                inward = QPointF(right ? -1.0 : 1.0, -1.0);
            } else {
                corner = right ? R.topRight() : R.topLeft();
                inward = QPointF(right ? -1.0 : 1.0, 1.0);
            }
        } else {
            const bool bot = m_hoverPos.y() >= R.center().y();
            if (isSingle || sweepBtoA) {
                corner = bot ? R.bottomRight() : R.topRight();
                inward = QPointF(-1.0, bot ? -1.0 : 1.0);
            } else {
                corner = bot ? R.bottomLeft() : R.topLeft();
                inward = QPointF(1.0, bot ? -1.0 : 1.0);
            }
        }
        const qreal normL = qSqrt(inward.x() * inward.x() + inward.y() * inward.y());
        inward /= qMax(1e-6, normL);

        // Closer to the corner -> gently lifts a little more (20..42px tactile dog-ear!)
        const qreal dist = QLineF(m_hoverPos, corner).length();
        const qreal peekLen = qBound(22.0, 48.0 - dist * 0.25, 44.0);
        const QPointF P = corner + inward * peekLen;
        const QPointF mid = (corner + P) * 0.5;
        const QPointF N = inward;

        QPolygonF pagePoly({R.topLeft(), R.topRight(), R.bottomRight(), R.bottomLeft()});
        const QPolygonF peeled = clipPolygonHalfPlane(pagePoly, mid, N, false);
        if (peeled.size() < 3) return;
        QPolygonF flap;
        for (const QPointF &pt : peeled) {
            flap << reflectPointAcrossLine(pt, mid, N);
        }

        // Use stacked QPainter clip paths (instead of QPainterPath::intersected) so reflected
        // opposite-winding contours with collinear edges never trigger QPathClipper inversions!
        const QPainterPath roundedPage = pageContourPath(R, isSlotB, vert);
        const QTransform refTx = reflectionTransformAcrossLine(mid, N);
        const QPainterPath reflectedPage = refTx.map(roundedPage);

        QPainterPath peeledPath;
        peeledPath.addPolygon(peeled);
        peeledPath.closeSubpath();

        QPainterPath flapPath;
        flapPath.addPolygon(flap);
        flapPath.closeSubpath();

        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setClipPath(roundedPage);

        // 1. Subtle revealed paper underneath with soft inner crease shadow
        p.save();
        p.setClipPath(peeledPath, Qt::IntersectClip);
        p.setPen(Qt::NoPen);
        p.fillPath(peeledPath, m_doc->paperColor.darker(108));

        QLinearGradient underSh(mid, corner);
        underSh.setColorAt(0.0, QColor(14, 12, 10, 74));
        underSh.setColorAt(0.65, QColor(14, 12, 10, 16));
        underSh.setColorAt(1.0, QColor(14, 12, 10, 0));
        p.fillPath(peeledPath, underSh);
        p.restore();

        // 2. Smooth 4-step feathered shadow under the lifted dog-ear (no hard L-shaped box border!)
        constexpr int kHoverShadowSteps = 4;
        for (int s = kHoverShadowSteps; s >= 1; --s) {
            const qreal t = qreal(s) / qreal(kHoverShadowSteps);
            const int alpha = qMax(2, qRound((1.0 - t * 0.72) * 16.0));
            p.save();
            p.translate(N * (t * 4.5));
            p.setClipPath(flapPath, Qt::IntersectClip);
            p.setClipPath(reflectedPage, Qt::IntersectClip);
            p.fillPath(flapPath, QColor(12, 10, 8, alpha));
            p.restore();
        }

        // 3. Lifted dog-ear reverse paper curl with warm lighting & delicate paper edge
        QLinearGradient flapGrad(mid, P);
        flapGrad.setColorAt(0.0, m_doc->paperColor.darker(110));
        flapGrad.setColorAt(0.32, m_doc->paperColor.lighter(107));
        flapGrad.setColorAt(1.0, m_doc->paperColor.darker(103));
        p.save();
        p.setClipPath(flapPath, Qt::IntersectClip);
        p.setClipPath(reflectedPage, Qt::IntersectClip);
        p.fillPath(flapPath, flapGrad);
        p.restore();

        p.setPen(QPen(QColor(0, 0, 0, 26), 0.75));
        p.setBrush(Qt::NoBrush);
        p.save();
        p.setClipPath(flapPath, Qt::IntersectClip);
        p.drawPath(reflectedPage);
        p.restore();
        p.save();
        p.setClipPath(reflectedPage, Qt::IntersectClip);
        p.drawPath(flapPath);
        p.restore();
        p.restore();
    }

    // True physical 2D/3D pointer-tracking corner-curl page turn renderer!
    void paintPointerReactiveCurl(QPainter &p)
    {
        QRectF aFrom, bFrom, aTo, bTo;
        int pFromA = -1, pFromB = -1, pToA = -1, pToB = -1;
        computePageRects(m_flipFromIndex, &aFrom, &bFrom, &pFromA, &pFromB);
        computePageRects(m_flipTargetIndex, &aTo, &bTo, &pToA, &pToB);

        const bool vert = m_doc->isVerticalFlip();
        const bool isSingle = (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) || bFrom.isNull();
        const QRectF outer = isSingle ? aFrom : aFrom.united(bFrom);
        paintBookShell(p, outer, m_flipProgress > 0.5 ? m_flipTargetIndex : m_flipFromIndex);

        const auto spA = vert ? MCanvasSketchbookRender::SpineBottom : MCanvasSketchbookRender::SpineRight;
        const auto spB = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;
        const QPainterPath pagePathA = pageContourPath(aFrom, false, vert);
        const QPainterPath pagePathB = isSingle ? QPainterPath() : pageContourPath(bFrom, true, vert);
        const QPainterPath bookPagesClip = isSingle ? pagePathA : pagePathA.united(pagePathB);

        // 1. Paint underlying stationary spread (the revealed next page sits beneath the peeling corner!)
        if (isSingle) {
            const auto sp = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;
            const int underPg = m_flipForward ? pToA : pFromA;
            if (underPg >= 0) MCanvasSketchbookRender::paintPage(p, aFrom, *m_doc, underPg, m_imageCache, sp, true, true);
            else p.fillPath(pagePathA, m_doc->paperColor);
        } else {
            const int basePageA = m_curlSweepBtoA ? pFromA : pToA;
            const int basePageB = m_curlSweepBtoA ? pToB : pFromB;
            if (basePageA >= 0) MCanvasSketchbookRender::paintPage(p, aFrom, *m_doc, basePageA, m_imageCache, spA, true, true);
            else p.fillPath(pagePathA, m_doc->paperColor);
            if (basePageB >= 0) MCanvasSketchbookRender::paintPage(p, bFrom, *m_doc, basePageB, m_imageCache, spB, true, true);
            else p.fillPath(pagePathB, m_doc->paperColor);
        }

        const QRectF &R = m_curlPageRect;
        const bool isSlotB = !isSingle && m_curlSweepBtoA;
        const QPainterPath roundedPage = pageContourPath(R, isSlotB, vert);

        const QPointF P = m_curlPointerPos;
        const QPointF D = P - m_curlCorner;
        const qreal len = qSqrt(D.x() * D.x() + D.y() * D.y());
        if (len < 1.0) {
            if (!m_flipFrontPix.isNull()) {
                p.save();
                p.setClipPath(roundedPage);
                p.drawPixmap(R.topLeft(), m_flipFrontPix);
                p.restore();
            }
            return;
        }
        const QPointF N = D / len; // unit normal from grabbed corner toward dragged pointer
        const QPointF mid = (m_curlCorner + P) * 0.5;

        const QPolygonF pagePoly({R.topLeft(), R.topRight(), R.bottomRight(), R.bottomLeft()});
        const QPolygonF flatPoly   = clipPolygonHalfPlane(pagePoly, mid, N, true);
        const QPolygonF peeledPoly = clipPolygonHalfPlane(pagePoly, mid, N, false);

        // 2. Paint still-flat remainder of the turning front page (stacked raster clips — zero QPathClipper!)
        if (flatPoly.size() >= 3 && !m_flipFrontPix.isNull()) {
            QPainterPath flatClip;
            flatClip.addPolygon(flatPoly);
            flatClip.closeSubpath();
            p.save();
            p.setClipPath(roundedPage);
            p.setClipPath(flatClip, Qt::IntersectClip);
            p.drawPixmap(R.topLeft(), m_flipFrontPix);
            p.restore();
        }

        // 3. Soft directional cast shadow on the revealed next page right next to the crease
        if (peeledPoly.size() >= 3) {
            QPainterPath peelClip;
            peelClip.addPolygon(peeledPoly);
            peelClip.closeSubpath();
            p.save();
            p.setClipPath(roundedPage);
            p.setClipPath(peelClip, Qt::IntersectClip);
            const qreal shReach = qBound(16.0, len * 0.28, 64.0);
            QLinearGradient revealSh(mid, mid - N * shReach);
            revealSh.setColorAt(0.0, QColor(12, 10, 8, 86));
            revealSh.setColorAt(0.45, QColor(12, 10, 8, 28));
            revealSh.setColorAt(1.0, QColor(12, 10, 8, 0));
            p.fillPath(peelClip, revealSh);
            p.restore();
        }

        // 4. Reflect peeled polygon across crease line & clip with reflected rounded page contour
        //    using stacked QPainter::setClipPath(..., Qt::IntersectClip) — 100% immune to QPathClipper
        //    collinear opposite-winding inversion glitches at vertical/horizontal fold angles!
        if (peeledPoly.size() < 3) return;
        QPolygonF flapPoly;
        flapPoly.reserve(peeledPoly.size());
        for (const QPointF &pt : peeledPoly) {
            flapPoly << reflectPointAcrossLine(pt, mid, N);
        }
        QPainterPath flapPath;
        flapPath.addPolygon(flapPoly);
        flapPath.closeSubpath();

        const QTransform refTx = reflectionTransformAcrossLine(mid, N);
        const QPainterPath reflectedPage = refTx.map(roundedPage);

        // 4a. Silky 6-step feathered drop shadow cast by the curled flap onto the open book
        {
            p.save();
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setClipPath(bookPagesClip);
            p.setPen(Qt::NoPen);
            const qreal liftSin = qSin(m_flipProgress * M_PI);
            const qreal liftOff = qBound(3.0, liftSin * 15.0, 15.0);
            const QPointF shadowVec = N * (liftOff * 0.65) + QPointF(0.0, liftOff * 0.35);
            const qreal strength = qBound(0.32, liftSin, 1.0);
            constexpr int kShadowSteps = 6;
            for (int s = kShadowSteps; s >= 1; --s) {
                const qreal t = qreal(s) / qreal(kShadowSteps);
                const int alpha = qMax(2, qRound(strength * (1.0 - t * 0.72) * 15.0));
                p.save();
                p.translate(shadowVec * t);
                p.setClipPath(flapPath, Qt::IntersectClip);
                p.setClipPath(reflectedPage, Qt::IntersectClip);
                p.fillPath(flapPath, QColor(10, 8, 6, alpha));
                p.restore();
            }
            p.restore();
        }

        // 4b. Paint the back face of the curled page with exact upright orientation & clean rounded corners!
        p.save();
        p.setClipPath(flapPath);
        p.setClipPath(reflectedPage, Qt::IntersectClip);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.setRenderHint(QPainter::Antialiasing, true);

        // Solid paper base under the pixmap eliminates any sub-pixel transparent corner notches
        p.fillPath(flapPath, m_doc->paperColor);

        if (!isSingle && !m_flipBackPix.isNull()) {
            // Two reflections = pure rigid rotation + translation -> 100% upright artwork on back of curled leaf!
            const QTransform srcToR = vert
                ? QTransform(1.0, 0.0, 0.0, -1.0, R.left(), R.bottom())
                : QTransform(-1.0, 0.0, 0.0, 1.0, R.right(), R.top());
            p.save();
            p.setTransform(srcToR * refTx, true);
            p.drawPixmap(QPointF(0.0, 0.0), m_flipBackPix);
            p.restore();
        } else {
            // Single-page pad reverse side: warm translucent paper back with faint bleed-through of front page
            p.fillPath(flapPath, m_doc->paperColor.darker(104));
            if (!m_flipFrontPix.isNull()) {
                const QTransform srcToR(1.0, 0.0, 0.0, 1.0, R.left(), R.top());
                p.save();
                p.setOpacity(0.18);
                p.setTransform(srcToR * refTx, true);
                p.drawPixmap(QPointF(0.0, 0.0), m_flipFrontPix);
                p.restore();
            }
        }

        // 4c. Smooth cylindrical paper-curl lighting: soft crease -> bright curved crest -> gentle falloff
        const qreal gradSpan = qMax(24.0, len * 0.55);
        QLinearGradient curlGrad(mid, mid + N * gradSpan);
        curlGrad.setColorAt(0.00, QColor(14, 12, 10, 68));
        curlGrad.setColorAt(0.15, QColor(255, 253, 246, 48));
        curlGrad.setColorAt(0.42, QColor(255, 252, 244, 12));
        curlGrad.setColorAt(1.00, QColor(14, 12, 10, 14));
        p.fillPath(flapPath, curlGrad);
        p.restore();

        // 4d. Delicate tactile paper rim hairline along the curled flap (no QPathClipper!)
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(0, 0, 0, 26), 0.75));
        p.setBrush(Qt::NoBrush);
        p.save();
        p.setClipPath(flapPath);
        p.drawPath(reflectedPage);
        p.restore();
        p.save();
        p.setClipPath(reflectedPage);
        p.drawPath(flapPath);
        p.restore();
        p.restore();
    }

    QPainterPath pageContourPath(const QRectF &pgRect, bool isSlotB, bool vert, qreal inset = 0.0) const
    {
        const QRectF r = pgRect.adjusted(inset, inset, -inset, -inset);
        const qreal baseR = (m_doc && m_doc->roundedCorners)
                                ? qMax(0.0, qMin(pgRect.width(), pgRect.height()) * 0.038 - inset * 0.7)
                                : 0.0;
        if (m_doc && m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) {
            if (vert) return MCanvasSketchbookRender::selectiveRoundedRect(r, 0.0, 0.0, baseR, baseR);
            return MCanvasSketchbookRender::selectiveRoundedRect(r, 0.0, baseR, baseR, 0.0);
        }
        if (vert) {
            return isSlotB
                       ? MCanvasSketchbookRender::selectiveRoundedRect(r, 0.0, 0.0, baseR, baseR)
                       : MCanvasSketchbookRender::selectiveRoundedRect(r, baseR, baseR, 0.0, 0.0);
        }
        return isSlotB
                   ? MCanvasSketchbookRender::selectiveRoundedRect(r, 0.0, baseR, baseR, 0.0)
                   : MCanvasSketchbookRender::selectiveRoundedRect(r, baseR, 0.0, 0.0, baseR);
    }

    void paintBookShell(QPainter &p, const QRectF &outer, int vIdx) const
    {
        const bool vert = m_doc->isVerticalFlip();
        const bool isSpread = (m_doc->layoutMode == MCanvasBookLayoutMode::TwoPageSpread);
        const qreal singleW = (isSpread && !vert) ? outer.width() * 0.5 : outer.width();
        const qreal singleH = (isSpread && vert) ? outer.height() * 0.5 : outer.height();
        const qreal pageR = m_doc->roundedCorners ? qMin(singleW, singleH) * 0.038 : 0.0;
        const qreal boardR = m_doc->roundedCorners ? (pageR + 5.0) : 3.0;

        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);

        // Soft ambient studio desk shadow
        QPainterPath sh;
        sh.addRoundedRect(outer.adjusted(-8, 8, 12, 18), boardR + 4.0, boardR + 4.0);
        p.fillPath(sh, QColor(0, 0, 0, 125));

        // Subtle peeking ribbon bookmark right under the center spine
        if (m_doc->cover.showRibbon) {
            const qreal cx = outer.center().x();
            const qreal rw = 14.0;
            const qreal rh = 24.0;
            QPainterPath rib;
            rib.moveTo(cx - rw * 0.5, outer.bottom() + 2.0);
            rib.lineTo(cx + rw * 0.5, outer.bottom() + 2.0);
            rib.lineTo(cx + rw * 0.5, outer.bottom() + rh);
            rib.lineTo(cx, outer.bottom() + rh - 7.0);
            rib.lineTo(cx - rw * 0.5, outer.bottom() + rh);
            rib.closeSubpath();
            p.fillPath(rib, m_doc->cover.ribbonColor);
        }

        // Matte Moleskine cover board rim peeking concentrically around all 4 sides
        const QRectF boardRect = outer.adjusted(-7.0, -5.0, 7.0, 5.0);
        QPainterPath boardPath;
        boardPath.addRoundedRect(boardRect, boardR, boardR);
        p.fillPath(boardPath, m_doc->cover.coverColor.darker(118));
        p.setPen(QPen(QColor(255, 255, 255, 26), 1.0));
        p.drawPath(boardPath);

        // Layered physical page-stack edges with exact rounded outer corners matching the pages!
        const int totalS = qMax(1, m_doc->spreadCount());
        const int leftStack = (vIdx <= 0) ? 0 : qBound(1, (vIdx * 3) / totalS + 1, 3);
        const int rightStack = (vIdx >= totalS - 1) ? 0 : qBound(1, ((totalS - 1 - vIdx) * 3) / totalS + 1, 3);

        if (!vert) {
            if (isSpread) {
                for (int i = leftStack; i >= 1; --i) {
                    const QRectF sR(outer.left() - i * 1.5, outer.top() + i * 0.35,
                                    singleW + i * 1.5, outer.height() - i * 0.7);
                    const QPainterPath sp = MCanvasSketchbookRender::selectiveRoundedRect(sR, pageR, 0.0, 0.0, pageR);
                    const QColor c = (i % 2 == 0) ? m_doc->paperColor.darker(116) : m_doc->paperColor.darker(107);
                    p.fillPath(sp, c);
                    p.setPen(QPen(m_doc->paperColor.darker(132), 0.6));
                    p.drawPath(sp);
                }
            }
            for (int i = rightStack; i >= 1; --i) {
                const qreal sx = isSpread ? outer.center().x() : outer.left();
                const QRectF sR(sx, outer.top() + i * 0.35,
                                singleW + i * 1.5, outer.height() - i * 0.7);
                const QPainterPath sp = MCanvasSketchbookRender::selectiveRoundedRect(sR, 0.0, pageR, pageR, 0.0);
                const QColor c = (i % 2 == 0) ? m_doc->paperColor.darker(116) : m_doc->paperColor.darker(107);
                p.fillPath(sp, c);
                p.setPen(QPen(m_doc->paperColor.darker(132), 0.6));
                p.drawPath(sp);
            }
        } else {
            for (int i = rightStack; i >= 1; --i) {
                const qreal sy = isSpread ? outer.center().y() : outer.top();
                const QRectF sR(outer.left() + i * 0.35, sy,
                                outer.width() - i * 0.7, singleH + i * 1.5);
                const QPainterPath sp = MCanvasSketchbookRender::selectiveRoundedRect(sR, 0.0, 0.0, pageR, pageR);
                const QColor c = (i % 2 == 0) ? m_doc->paperColor.darker(116) : m_doc->paperColor.darker(107);
                p.fillPath(sp, c);
                p.setPen(QPen(m_doc->paperColor.darker(132), 0.6));
                p.drawPath(sp);
            }
        }
        p.restore();
    }

    void paintSelectionOverlay(QPainter &p) const
    {
        if (m_previewMode || m_selectedPage < 0 || m_selectedItemId.isEmpty() || !m_doc) return;
        const QRectF pgRect = rectForPageIndex(m_selectedPage);
        if (pgRect.isNull()) return;
        const MCanvasSketchbookItem *sel = nullptr;
        for (const MCanvasSketchbookItem &it : m_doc->pages[m_selectedPage].items) {
            if (it.id == m_selectedItemId) { sel = &it; break; }
        }
        if (!sel) return;

        const QRectF ir = itemScreenRect(*sel, pgRect);
        const QColor accent = MCanvasTheme::loadConfig().accentColor;

        p.save();
        p.translate(ir.center());
        p.rotate(sel->rotation);
        p.translate(-ir.center());

        p.setPen(QPen(accent, 2.0));
        p.setBrush(Qt::NoBrush);
        p.drawRect(ir);

        // Rotation stem & knob
        const QPointF rotKnob(ir.center().x(), ir.top() - 22.0);
        p.drawLine(QPointF(ir.center().x(), ir.top()), rotKnob);
        p.setBrush(QColor("#FFFFFF"));
        p.drawEllipse(rotKnob, 5.5, 5.5);

        // 4 corner resize handles
        const QPointF corners[4] = {ir.topLeft(), ir.topRight(), ir.bottomRight(), ir.bottomLeft()};
        for (const QPointF &c : corners) {
            p.setBrush(QColor("#FFFFFF"));
            p.setPen(QPen(accent, 2.0));
            p.drawEllipse(c, 5.5, 5.5);
        }
        p.restore();
    }

    void paintStaticView(QPainter &p, int vIdx, bool drawSelection)
    {
        if (vIdx == -1) {
            MCanvasSketchbookRender::paintFrontCover(p, coverRectForStage(), *m_doc, m_coverImage, true);
            return;
        }
        if (vIdx >= m_doc->spreadCount()) {
            MCanvasSketchbookRender::paintBackCover(p, coverRectForStage(), *m_doc);
            return;
        }

        QRectF slotA, slotB;
        int pageA = -1, pageB = -1;
        computePageRects(vIdx, &slotA, &slotB, &pageA, &pageB);
        const QRectF outer = slotB.isNull() ? slotA : slotA.united(slotB);
        paintBookShell(p, outer, vIdx);

        // Skip the actively dragged item inside individual clipped pages so it floats unclipped across the spine!
        const QString skipId = (drawSelection && m_dragMode == DragMove) ? m_selectedItemId : QString();

        const bool vert = m_doc->isVerticalFlip();
        if (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) {
            const auto sp = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;
            MCanvasSketchbookRender::paintPage(p, slotA, *m_doc, pageA, m_imageCache, sp, true, true, skipId);
        } else if (vert) {
            if (pageA >= 0) {
                MCanvasSketchbookRender::paintPage(p, slotA, *m_doc, pageA, m_imageCache, MCanvasSketchbookRender::SpineBottom, true, true, skipId);
            } else {
                p.fillPath(pageContourPath(slotA, false, true), m_doc->paperColor);
            }
            if (pageB >= 0) {
                MCanvasSketchbookRender::paintPage(p, slotB, *m_doc, pageB, m_imageCache, MCanvasSketchbookRender::SpineTop, true, true, skipId);
            } else {
                p.fillPath(pageContourPath(slotB, true, true), m_doc->paperColor);
            }
        } else {
            if (pageA >= 0) {
                MCanvasSketchbookRender::paintPage(p, slotA, *m_doc, pageA, m_imageCache, MCanvasSketchbookRender::SpineRight, true, true, skipId);
            } else {
                p.fillPath(pageContourPath(slotA, false, false), m_doc->paperColor);
            }
            if (pageB >= 0) {
                MCanvasSketchbookRender::paintPage(p, slotB, *m_doc, pageB, m_imageCache, MCanvasSketchbookRender::SpineLeft, true, true, skipId);
            } else {
                p.fillPath(pageContourPath(slotB, true, false), m_doc->paperColor);
            }
        }

        // In Edit Mode (Two-Page Spread), highlight the active target page subtly & highlight cross-spine drag target!
        if (drawSelection && !m_previewMode && m_doc->layoutMode == MCanvasBookLayoutMode::TwoPageSpread && !slotB.isNull()) {
            const QColor accent = MCanvasTheme::loadConfig().accentColor;
            if (m_dragMode == DragMove && m_dragHoverPage >= 0) {
                const bool hoverB = (m_dragHoverPage == pageB);
                const QRectF targetR = (m_dragHoverPage == pageA) ? slotA : (hoverB ? slotB : QRectF());
                if (!targetR.isNull()) {
                    p.save();
                    const QPainterPath hoverPath = pageContourPath(targetR, hoverB, vert, 2.5);
                    QColor fillC = accent;
                    fillC.setAlpha(28);
                    p.fillPath(hoverPath, fillC);
                    QPen dashPen(accent, 2.2, Qt::DashLine);
                    p.setPen(dashPen);
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(hoverPath);

                    const QString badge = tr("Drop onto Page %1").arg(m_dragHoverPage + 1);
                    QFont bf(QStringLiteral("Inter"), 9, QFont::DemiBold);
                    p.setFont(bf);
                    const QRectF textR(targetR.center().x() - 78, targetR.top() + 14, 156, 24);
                    p.setPen(Qt::NoPen);
                    p.setBrush(accent);
                    p.drawRoundedRect(textR, 12.0, 12.0);
                    p.setPen(QColor("#FFFFFF"));
                    p.drawText(textR, Qt::AlignCenter, badge);
                    p.restore();
                }
            } else {
                const int activePg = primaryActivePageIndex();
                const bool isSlotB = (activePg == pageB);
                const QRectF activeR = (activePg == pageA) ? slotA : (isSlotB ? slotB : QRectF());
                if (!activeR.isNull()) {
                    p.save();
                    QColor rim = accent;
                    rim.setAlpha(135);
                    p.setPen(QPen(rim, 1.8));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(pageContourPath(activeR, isSlotB, vert, 1.2));

                    // Subtle tiny pill tag on the active page's outer top corner
                    const QString tag = tr("Active · P%1").arg(activePg + 1);
                    QFont tf(QStringLiteral("Inter"), 8, QFont::DemiBold);
                    p.setFont(tf);
                    const qreal tagW = 74.0;
                    const qreal tagH = 20.0;
                    const qreal tagX = isSlotB ? (activeR.right() - tagW - 10.0) : (activeR.left() + 10.0);
                    const QRectF tagR(tagX, activeR.top() + 10.0, tagW, tagH);
                    QColor tagBg = accent;
                    tagBg.setAlpha(215);
                    p.setPen(Qt::NoPen);
                    p.setBrush(tagBg);
                    p.drawRoundedRect(tagR, 10.0, 10.0);
                    p.setPen(QColor("#FFFFFF"));
                    p.drawText(tagR, Qt::AlignCenter, tag);
                    p.restore();
                }
            }
        }

        if (drawSelection) {
            paintFloatingDraggedItem(p);
            paintSelectionOverlay(p);
        }
    }

    // Helper: warps a HiDPI pre-rendered page pixmap into a 3D perspective trapezoid quad with curl lighting!
    void drawPerspectiveLeaf(QPainter &p,
                             const QPixmap &pix,
                             const QSizeF &logicalSize,
                             const QPolygonF &dstQuad,
                             bool spineIsLeftOrTop,
                             bool verticalFlip,
                             qreal sinTheta,
                             qreal cosAbs) const
    {
        if (pix.isNull() || dstQuad.size() != 4) return;
        const qreal lw = logicalSize.width();
        const qreal lh = logicalSize.height();
        const QPolygonF srcQuad({
            QPointF(0.0, 0.0),
            QPointF(lw, 0.0),
            QPointF(lw, lh),
            QPointF(0.0, lh)
        });

        QTransform tx;
        if (!QTransform::quadToQuad(srcQuad, dstQuad, tx)) return;

        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.setRenderHint(QPainter::Antialiasing, true);

        // Clip shading to exact warped rounded page contour so outer corners never show dark triangles!
        const qreal cornerR = (m_doc && m_doc->roundedCorners) ? qMin(lw, lh) * 0.038 : 0.0;
        const QRectF localRect(0.0, 0.0, lw, lh);
        QPainterPath localContour;
        if (verticalFlip) {
            localContour = spineIsLeftOrTop
                ? MCanvasSketchbookRender::selectiveRoundedRect(localRect, 0.0, 0.0, cornerR, cornerR)
                : MCanvasSketchbookRender::selectiveRoundedRect(localRect, cornerR, cornerR, 0.0, 0.0);
        } else {
            localContour = spineIsLeftOrTop
                ? MCanvasSketchbookRender::selectiveRoundedRect(localRect, 0.0, cornerR, cornerR, 0.0)
                : MCanvasSketchbookRender::selectiveRoundedRect(localRect, cornerR, 0.0, 0.0, cornerR);
        }
        const QPainterPath clipPath = tx.map(localContour);

        p.save();
        p.setClipPath(clipPath);
        p.setTransform(tx, true);
        p.drawPixmap(localRect, pix, QRectF(pix.rect()));
        p.restore();

        // Realistic paper cylinder lighting: bright lifted crest + soft inner crease shadow near the spine
        p.save();
        p.setClipPath(clipPath);
        QLinearGradient shade;
        if (verticalFlip) {
            const QPointF pSpine = spineIsLeftOrTop
                ? (dstQuad[0] + dstQuad[1]) * 0.5
                : (dstQuad[2] + dstQuad[3]) * 0.5;
            const QPointF pOuter = spineIsLeftOrTop
                ? (dstQuad[2] + dstQuad[3]) * 0.5
                : (dstQuad[0] + dstQuad[1]) * 0.5;
            shade = QLinearGradient(pSpine, pOuter);
        } else {
            const QPointF pSpine = spineIsLeftOrTop
                ? (dstQuad[0] + dstQuad[3]) * 0.5
                : (dstQuad[1] + dstQuad[2]) * 0.5;
            const QPointF pOuter = spineIsLeftOrTop
                ? (dstQuad[1] + dstQuad[2]) * 0.5
                : (dstQuad[0] + dstQuad[3]) * 0.5;
            shade = QLinearGradient(pSpine, pOuter);
        }

        const int creaseDark = qBound(0, qRound(sinTheta * 82.0), 115);
        const int angleDark = qBound(0, qRound((1.0 - cosAbs) * 58.0), 85);
        const int crestSpec = qBound(0, qRound(sinTheta * 34.0), 46);
        shade.setColorAt(0.0, QColor(12, 10, 8, creaseDark));
        shade.setColorAt(0.28, QColor(18, 16, 14, qRound(angleDark * 0.35)));
        shade.setColorAt(0.68, QColor(255, 252, 244, crestSpec));
        shade.setColorAt(1.0, QColor(15, 13, 11, qRound(angleDark * 0.72)));
        p.fillPath(clipPath, shade);
        p.restore();

        // Crisp tactile paper thickness edge along the turning outer edge
        p.setPen(QPen(QColor(255, 250, 240, qRound(80 + sinTheta * 110)), 1.4));
        if (verticalFlip) {
            if (spineIsLeftOrTop) p.drawLine(dstQuad[3], dstQuad[2]);
            else p.drawLine(dstQuad[0], dstQuad[1]);
        } else {
            if (spineIsLeftOrTop) p.drawLine(dstQuad[1], dstQuad[2]);
            else p.drawLine(dstQuad[0], dstQuad[3]);
        }
        p.restore();
    }

    // True 3D perspective spine-hinged page-turning animation supporting ALL 4 flip directions,
    // Single-Page peel, and 3D swinging Front/Back Covers!
    void paintFlippingTransition(QPainter &p)
    {
        const qreal t = qBound(0.0, m_flipProgress, 1.0);
        const qreal theta = t * M_PI;
        const qreal sinT = qSin(theta);
        const qreal rawCosT = qCos(theta);
        const qreal safeCosT = (qAbs(rawCosT) < 0.018) ? (rawCosT >= 0.0 ? 0.018 : -0.018) : rawCosT;
        const qreal cosAbs = qAbs(safeCosT);

        const bool fromIsBook = (m_flipFromIndex >= 0 && m_flipFromIndex < m_doc->spreadCount());
        const bool toIsBook = (m_flipTargetIndex >= 0 && m_flipTargetIndex < m_doc->spreadCount());
        const bool vert = m_doc->isVerticalFlip();

        // Cover <-> Spread transition: true physical 3D hardcover opening!
        // The binding spine glides smoothly from the closed cover edge to the open spread's center spine
        // while the cover swings 0->180deg around that spine, physically revealing the underlying page
        // on the first half and unfolding the inside page seamlessly on the second half!
        if (!fromIsBook || !toIsBook) {
            const bool openingCover = !fromIsBook && toIsBook;
            const bool isFrontCov = (m_flipFromIndex == -1 || m_flipTargetIndex == -1);
            const int bookIdx = openingCover ? m_flipTargetIndex : m_flipFromIndex;
            const qreal openT = openingCover ? t : (1.0 - t); // 0.0 = closed cover, 1.0 = fully open spread

            const QRectF cov = coverRectForStage();
            QRectF aBook, bBook;
            int pBookA = -1, pBookB = -1;
            computePageRects(bookIdx, &aBook, &bBook, &pBookA, &pBookB);

            // Single-Page mode: cover lifts directly off the stationary single page underneath
            if (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage || bBook.isNull()) {
                const QRectF curR(
                    cov.left() + (aBook.left() - cov.left()) * openT,
                    cov.top() + (aBook.top() - cov.top()) * openT,
                    cov.width() + (aBook.width() - cov.width()) * openT,
                    cov.height() + (aBook.height() - cov.height()) * openT);
                paintBookShell(p, curR, bookIdx);
                const auto sp = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;
                if (pBookA >= 0) {
                    MCanvasSketchbookRender::paintPage(p, curR, *m_doc, pBookA, m_imageCache, sp, true, true);
                } else {
                    p.fillRect(curR, m_doc->paperColor);
                }

                const qreal ang = openT * (M_PI * 0.56);
                const qreal cS = qMax(0.02, qCos(ang));
                const qreal sS = qSin(ang);

                // Cast shadow under lifting cover
                if (vert) {
                    QLinearGradient shG(curR.left(), curR.top(), curR.left(), curR.top() + curR.height() * (cS + 0.3 * sS));
                    shG.setColorAt(0.0, QColor(10, 8, 6, qRound(sS * 125)));
                    shG.setColorAt(1.0, QColor(10, 8, 6, 0));
                    p.fillRect(curR, shG);
                } else {
                    QLinearGradient shG(curR.left(), curR.top(), curR.left() + curR.width() * (cS + 0.3 * sS), curR.top());
                    shG.setColorAt(0.0, QColor(10, 8, 6, qRound(sS * 125)));
                    shG.setColorAt(1.0, QColor(10, 8, 6, 0));
                    p.fillRect(curR, shG);
                }

                if (openT < 0.96 && !m_flipFrontPix.isNull()) {
                    QPolygonF quad;
                    if (vert) {
                        const qreal lift = sS * curR.width() * 0.085;
                        const qreal outerY = curR.top() + cS * curR.height();
                        quad << QPointF(curR.left(), curR.top())
                             << QPointF(curR.right(), curR.top())
                             << QPointF(curR.right() + lift, outerY)
                             << QPointF(curR.left() - lift, outerY);
                    } else {
                        const qreal lift = sS * curR.height() * 0.085;
                        const qreal outerX = curR.left() + cS * curR.width();
                        quad << QPointF(curR.left(), curR.top())
                             << QPointF(outerX, curR.top() - lift * 0.72)
                             << QPointF(outerX, curR.bottom() + lift * 0.92)
                             << QPointF(curR.left(), curR.bottom());
                    }
                    p.save();
                    p.setOpacity(qBound(0.0, 1.0 - qMax(0.0, (openT - 0.80) / 0.16), 1.0));
                    drawPerspectiveLeaf(p, m_flipFrontPix, curR.size(), quad, true, vert, sS, cS);
                    p.restore();
                }
                return;
            }

            // Two-Page Spread: spine glides smoothly from closed cover spine -> open spread center spine!
            const qreal thetaOpen = openT * M_PI;
            const qreal sinO = qSin(thetaOpen);
            const qreal rawCosO = qCos(thetaOpen);
            const qreal safeCosO = (qAbs(rawCosO) < 0.018) ? (rawCosO >= 0.0 ? 0.018 : -0.018) : rawCosO;
            const qreal cosAbsO = qAbs(safeCosO);
            const bool firstHalf = (openT < 0.5);

            const auto spA = vert ? MCanvasSketchbookRender::SpineBottom : MCanvasSketchbookRender::SpineRight;
            const auto spB = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;

            // Interpolate page dimensions cleanly from cover size -> spread page size
            const QRectF refTarget = isFrontCov ? bBook : aBook;
            const qreal curW = cov.width() + (refTarget.width() - cov.width()) * openT;
            const qreal curH = cov.height() + (refTarget.height() - cov.height()) * openT;

            QRectF curSlotA, curSlotB;
            qreal spinePos = 0.0;
            if (vert) {
                const qreal curLeft = cov.left() + (refTarget.left() - cov.left()) * openT;
                const qreal closedSpineY = isFrontCov ? cov.top() : cov.bottom();
                const qreal openSpineY = aBook.bottom();
                spinePos = closedSpineY + (openSpineY - closedSpineY) * openT;
                curSlotA = QRectF(curLeft, spinePos - curH, curW, curH);
                curSlotB = QRectF(curLeft, spinePos, curW, curH);
            } else {
                const qreal curTop = cov.top() + (refTarget.top() - cov.top()) * openT;
                const qreal closedSpineX = isFrontCov ? cov.left() : cov.right();
                const qreal openSpineX = aBook.right();
                spinePos = closedSpineX + (openSpineX - closedSpineX) * openT;
                curSlotA = QRectF(spinePos - curW, curTop, curW, curH);
                curSlotB = QRectF(spinePos, curTop, curW, curH);
            }

            // 1) Draw dynamically growing book shell & cover board matching the currently open footprint!
            const QRectF baseHalf = isFrontCov ? curSlotB : curSlotA;
            QRectF shellRect = baseHalf;
            if (!firstHalf) {
                // Smoothly extend cover board under the unfolding opposite half as openT goes 0.5 -> 1.0
                if (vert) {
                    if (isFrontCov) shellRect.setTop(spinePos - cosAbsO * curH);
                    else shellRect.setBottom(spinePos + cosAbsO * curH);
                } else {
                    if (isFrontCov) shellRect.setLeft(spinePos - cosAbsO * curW);
                    else shellRect.setRight(spinePos + cosAbsO * curW);
                }
            }
            const qreal pageR = m_doc->roundedCorners ? qMin(curW, curH) * 0.038 : 0.0;
            const qreal boardR = m_doc->roundedCorners ? (pageR + 5.0) : 3.0;
            p.save();
            // Ambient desk shadow
            QPainterPath deskSh;
            deskSh.addRoundedRect(shellRect.adjusted(-8, 8, 12, 18), boardR + 4.0, boardR + 4.0);
            p.fillPath(deskSh, QColor(0, 0, 0, 125));
            // Peeking crimson bookmark ribbon anchored cleanly at the gliding spine
            if (m_doc->cover.showRibbon) {
                const qreal rx = vert ? shellRect.center().x() : spinePos;
                const qreal rw = 14.0, rh = 24.0;
                QPainterPath rib;
                rib.moveTo(rx - rw * 0.5, shellRect.bottom() + 2.0);
                rib.lineTo(rx + rw * 0.5, shellRect.bottom() + 2.0);
                rib.lineTo(rx + rw * 0.5, shellRect.bottom() + rh);
                rib.lineTo(rx, shellRect.bottom() + rh - 7.0);
                rib.lineTo(rx - rw * 0.5, shellRect.bottom() + rh);
                rib.closeSubpath();
                p.fillPath(rib, m_doc->cover.ribbonColor);
            }
            // Matte Moleskine cover board rim
            const QRectF boardRect = shellRect.adjusted(-7.0 * openT, -5.0 * openT, 7.0 * openT, 5.0 * openT);
            QPainterPath boardPath;
            boardPath.addRoundedRect(boardRect, boardR, boardR);
            p.fillPath(boardPath, m_doc->cover.coverColor.darker(118));
            p.setPen(QPen(QColor(255, 255, 255, qRound(26 * openT)), 1.0));
            p.drawPath(boardPath);
            // Layered physical page stack on the revealed stationary edge
            if (!vert && openT > 0.05) {
                for (int i = 2; i >= 1; --i) {
                    const QRectF sR = isFrontCov
                        ? QRectF(curSlotB.left(), curSlotB.top() + i * 0.35, curSlotB.width() + i * 1.5, curSlotB.height() - i * 0.7)
                        : QRectF(curSlotA.left() - i * 1.5, curSlotA.top() + i * 0.35, curSlotA.width() + i * 1.5, curSlotA.height() - i * 0.7);
                    const QPainterPath sp = isFrontCov
                        ? MCanvasSketchbookRender::selectiveRoundedRect(sR, 0.0, pageR, pageR, 0.0)
                        : MCanvasSketchbookRender::selectiveRoundedRect(sR, pageR, 0.0, 0.0, pageR);
                    p.fillPath(sp, (i % 2 == 0) ? m_doc->paperColor.darker(116) : m_doc->paperColor.darker(107));
                }
            }
            p.restore();

            // 2) Paint the stationary underlying page solidly underneath the lifting cover (ZERO ghost fade!)
            const int basePg = isFrontCov ? pBookB : pBookA;
            const auto baseSp = isFrontCov ? spB : spA;
            if (basePg >= 0) {
                MCanvasSketchbookRender::paintPage(p, baseHalf, *m_doc, basePg, m_imageCache, baseSp, true, true);
            } else {
                p.fillRect(baseHalf, m_doc->paperColor);
            }

            // 3) Sweeping cast shadow on the stationary page as the cover swings open
            const qreal shAlpha = qBound(0.0, sinO * 125.0, 125.0);
            if (firstHalf) {
                if (vert) {
                    const qreal reach = baseHalf.height() * (0.28 + 0.58 * sinO);
                    QLinearGradient castG(baseHalf.left(), spinePos,
                                          baseHalf.left(), isFrontCov ? (spinePos + reach) : (spinePos - reach));
                    castG.setColorAt(0.0, QColor(10, 8, 6, qRound(shAlpha)));
                    castG.setColorAt(0.55, QColor(10, 8, 6, qRound(shAlpha * 0.42)));
                    castG.setColorAt(1.0, QColor(10, 8, 6, 0));
                    p.fillRect(baseHalf, castG);
                } else {
                    const qreal reach = baseHalf.width() * (0.28 + 0.58 * sinO);
                    QLinearGradient castG(spinePos, baseHalf.top(),
                                          isFrontCov ? (spinePos + reach) : (spinePos - reach), baseHalf.top());
                    castG.setColorAt(0.0, QColor(10, 8, 6, qRound(shAlpha)));
                    castG.setColorAt(0.55, QColor(10, 8, 6, qRound(shAlpha * 0.42)));
                    castG.setColorAt(1.0, QColor(10, 8, 6, 0));
                    p.fillRect(baseHalf, castG);
                }
            }

            // 4) Draw the 3D perspective swinging cover (openT < 0.5) -> inside page (openT >= 0.5)!
            const bool leafOnSlotB = (isFrontCov && firstHalf) || (!isFrontCov && !firstHalf);
            const QPixmap &leafPix = firstHalf ? m_flipFrontPix : m_flipBackPix;
            const QRectF refRect = leafOnSlotB ? curSlotB : curSlotA;
            QPolygonF dstQuad;
            if (vert) {
                const qreal lift = sinO * refRect.width() * 0.082;
                if (leafOnSlotB) {
                    const qreal outerY = spinePos + cosAbsO * refRect.height();
                    dstQuad << QPointF(refRect.left(), spinePos)
                            << QPointF(refRect.right(), spinePos)
                            << QPointF(refRect.right() + lift, outerY)
                            << QPointF(refRect.left() - lift, outerY);
                } else {
                    const qreal outerY = spinePos - cosAbsO * refRect.height();
                    dstQuad << QPointF(refRect.left() - lift, outerY)
                            << QPointF(refRect.right() + lift, outerY)
                            << QPointF(refRect.right(), spinePos)
                            << QPointF(refRect.left(), spinePos);
                }
            } else {
                const qreal liftTop = sinO * refRect.height() * 0.068;
                const qreal liftBot = sinO * refRect.height() * 0.088;
                if (leafOnSlotB) {
                    const qreal outerX = spinePos + cosAbsO * refRect.width();
                    dstQuad << QPointF(spinePos, refRect.top())
                            << QPointF(outerX, refRect.top() - liftTop)
                            << QPointF(outerX, refRect.bottom() + liftBot)
                            << QPointF(spinePos, refRect.bottom());
                } else {
                    const qreal outerX = spinePos - cosAbsO * refRect.width();
                    dstQuad << QPointF(outerX, refRect.top() - liftTop)
                            << QPointF(spinePos, refRect.top())
                            << QPointF(spinePos, refRect.bottom())
                            << QPointF(outerX, refRect.bottom() + liftBot);
                }
            }
            drawPerspectiveLeaf(p, leafPix, refRect.size(), dstQuad, leafOnSlotB, vert, sinO, cosAbsO);
            return;
        }

        // Book Spread <-> Spread
        QRectF aFrom, bFrom, aTo, bTo;
        int pFromA = -1, pFromB = -1, pToA = -1, pToB = -1;
        computePageRects(m_flipFromIndex, &aFrom, &bFrom, &pFromA, &pFromB);
        computePageRects(m_flipTargetIndex, &aTo, &bTo, &pToA, &pToB);

        const QRectF outer = bFrom.isNull() ? aFrom : aFrom.united(bFrom);
        paintBookShell(p, outer, m_flipTargetIndex);

        // Single-Page mode: realistic 3D perspective page peel lifting around the binding edge
        if (m_doc->layoutMode == MCanvasBookLayoutMode::SinglePage) {
            const auto sp = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;
            const int basePg = m_flipForward ? pToA : pFromA;
            MCanvasSketchbookRender::paintPage(p, aTo, *m_doc, basePg, m_imageCache, sp, true, true);

            // Peel progress: forward lifts old page away (0->1); backward folds new page back down (1->0)
            const qreal peelT = m_flipForward ? t : (1.0 - t);
            const qreal ang = peelT * (M_PI * 0.52);
            const qreal cP = qMax(0.02, qCos(ang));
            const qreal sP = qSin(ang);

            // Directional shadow under the lifting single page
            if (vert) {
                QLinearGradient shG(aFrom.left(), aFrom.top(), aFrom.left(), aFrom.top() + aFrom.height() * (cP + 0.35 * sP));
                shG.setColorAt(0.0, QColor(10, 8, 6, qRound(sP * 110)));
                shG.setColorAt(1.0, QColor(10, 8, 6, 0));
                p.fillRect(aFrom, shG);
            } else {
                QLinearGradient shG(aFrom.left(), aFrom.top(), aFrom.left() + aFrom.width() * (cP + 0.35 * sP), aFrom.top());
                shG.setColorAt(0.0, QColor(10, 8, 6, qRound(sP * 110)));
                shG.setColorAt(1.0, QColor(10, 8, 6, 0));
                p.fillRect(aFrom, shG);
            }

            QPolygonF quad;
            if (vert) {
                const qreal lift = sP * aFrom.width() * 0.085;
                const qreal outerY = aFrom.top() + cP * aFrom.height();
                quad << QPointF(aFrom.left(), aFrom.top())
                     << QPointF(aFrom.right(), aFrom.top())
                     << QPointF(aFrom.right() + lift, outerY)
                     << QPointF(aFrom.left() - lift, outerY);
            } else {
                const qreal lift = sP * aFrom.height() * 0.085;
                const qreal outerX = aFrom.left() + cP * aFrom.width();
                quad << QPointF(aFrom.left(), aFrom.top())
                     << QPointF(outerX, aFrom.top() - lift * 0.72)
                     << QPointF(outerX, aFrom.bottom() + lift * 0.92)
                     << QPointF(aFrom.left(), aFrom.bottom());
            }
            drawPerspectiveLeaf(p, m_flipFrontPix, aFrom.size(), quad, true, vert, sP, cP);
            return;
        }

        // Two-Page Spread: true 3D spine-hinged perspective trapezoid leaf + sweeping cast shadow!
        bool sweepBtoA = m_flipForward;
        if (m_doc->flipDir == MCanvasBookFlipDir::LeftToRight ||
            m_doc->flipDir == MCanvasBookFlipDir::TopToBottom) {
            sweepBtoA = !m_flipForward;
        }

        const auto spA = vert ? MCanvasSketchbookRender::SpineBottom : MCanvasSketchbookRender::SpineRight;
        const auto spB = vert ? MCanvasSketchbookRender::SpineTop : MCanvasSketchbookRender::SpineLeft;

        // 1) Draw underlying static spread halves
        const int basePageA = sweepBtoA ? pFromA : pToA;
        const int basePageB = sweepBtoA ? pToB : pFromB;

        if (basePageA >= 0) MCanvasSketchbookRender::paintPage(p, aFrom, *m_doc, basePageA, m_imageCache, spA, true, true);
        else p.fillRect(aFrom, m_doc->paperColor);
        if (basePageB >= 0) MCanvasSketchbookRender::paintPage(p, bFrom, *m_doc, basePageB, m_imageCache, spB, true, true);
        else p.fillRect(bFrom, m_doc->paperColor);

        // 2) Sweeping directional cast shadow on the underlying page beneath the turning leaf
        const bool firstHalf = (t < 0.5);
        const bool leafOnSlotB = (firstHalf && sweepBtoA) || (!firstHalf && !sweepBtoA);
        const QRectF shadowPage = leafOnSlotB ? bFrom : aFrom;
        const qreal shadowAlpha = qBound(0.0, sinT * 115.0, 115.0);
        if (vert) {
            const qreal spineY = aFrom.bottom();
            const qreal reach = shadowPage.height() * (0.28 + 0.55 * sinT);
            QLinearGradient castG(shadowPage.left(), spineY,
                                  shadowPage.left(), leafOnSlotB ? (spineY + reach) : (spineY - reach));
            castG.setColorAt(0.0, QColor(12, 10, 8, qRound(shadowAlpha)));
            castG.setColorAt(0.55, QColor(12, 10, 8, qRound(shadowAlpha * 0.42)));
            castG.setColorAt(1.0, QColor(12, 10, 8, 0));
            p.fillRect(shadowPage, castG);
        } else {
            const qreal spineX = aFrom.right();
            const qreal reach = shadowPage.width() * (0.28 + 0.55 * sinT);
            QLinearGradient castG(spineX, shadowPage.top(),
                                  leafOnSlotB ? (spineX + reach) : (spineX - reach), shadowPage.top());
            castG.setColorAt(0.0, QColor(12, 10, 8, qRound(shadowAlpha)));
            castG.setColorAt(0.55, QColor(12, 10, 8, qRound(shadowAlpha * 0.42)));
            castG.setColorAt(1.0, QColor(12, 10, 8, 0));
            p.fillRect(shadowPage, castG);
        }

        // 3) Build 3D perspective trapezoid quad for the turning leaf (front face for t<0.5, back face for t>=0.5)
        const QPixmap &leafPix = firstHalf ? m_flipFrontPix : m_flipBackPix;
        const QRectF refRect = leafOnSlotB ? bFrom : aFrom;
        QPolygonF dstQuad;

        if (vert) {
            const qreal spineY = aFrom.bottom();
            const qreal lift = sinT * refRect.width() * 0.082;
            if (leafOnSlotB) {
                // Hinged on TOP spine (spineY), outer edge extends downward
                const qreal outerY = spineY + cosAbs * refRect.height();
                dstQuad << QPointF(refRect.left(), spineY)
                        << QPointF(refRect.right(), spineY)
                        << QPointF(refRect.right() + lift, outerY)
                        << QPointF(refRect.left() - lift, outerY);
            } else {
                // Hinged on BOTTOM spine (spineY), outer edge extends upward
                const qreal outerY = spineY - cosAbs * refRect.height();
                dstQuad << QPointF(refRect.left() - lift, outerY)
                        << QPointF(refRect.right() + lift, outerY)
                        << QPointF(refRect.right(), spineY)
                        << QPointF(refRect.left(), spineY);
            }
        } else {
            const qreal spineX = aFrom.right();
            const qreal liftTop = sinT * refRect.height() * 0.068;
            const qreal liftBot = sinT * refRect.height() * 0.088;
            if (leafOnSlotB) {
                // Hinged on LEFT spine (spineX), outer edge extends right
                const qreal outerX = spineX + cosAbs * refRect.width();
                dstQuad << QPointF(spineX, refRect.top())
                        << QPointF(outerX, refRect.top() - liftTop)
                        << QPointF(outerX, refRect.bottom() + liftBot)
                        << QPointF(spineX, refRect.bottom());
            } else {
                // Hinged on RIGHT spine (spineX), outer edge extends left
                const qreal outerX = spineX - cosAbs * refRect.width();
                dstQuad << QPointF(outerX, refRect.top() - liftTop)
                        << QPointF(spineX, refRect.top())
                        << QPointF(spineX, refRect.bottom())
                        << QPointF(outerX, refRect.bottom() + liftBot);
            }
        }

        drawPerspectiveLeaf(p, leafPix, refRect.size(), dstQuad, leafOnSlotB, vert, sinT, cosAbs);
    }

    MCanvasSketchbookDoc *m_doc {nullptr};
    QImage m_coverImage;
    QHash<QString, QImage> m_imageCache;
    QHash<QString, QMovie *> m_movies;

    int m_viewIndex {0};
    int m_activePageIndex {0};
    bool m_previewMode {false};

    // Flip animation state (with HiDPI pre-rendered turning leaf pixmaps)
    QVariantAnimation *m_flipAnim {nullptr};
    bool m_flipping {false};
    bool m_flipCancelling {false};
    bool m_interactiveFlip {false};
    bool m_cornerDragArmed {false};
    bool m_cornerDragForward {true};
    bool m_flipSoundEnabled {false};
    int m_deskTheme {0};
    QList<QPair<QRectF, int>> m_chapterTabHits;
    QPointF m_cornerDragStart;
    QRectF m_cornerDragBookRect;
    bool m_flipForward {true};

    // Real-time pointer-reactive 2D/3D corner-curl state
    bool m_curlMode {false};
    bool m_curlCancelling {false};
    bool m_curlSweepBtoA {true};
    QRectF m_curlPageRect;
    QPointF m_curlCorner;
    QPointF m_curlHingeNear;
    QPointF m_curlHingeFar;
    QPointF m_curlInwardDir;
    QPointF m_curlTargetRest;
    qreal m_curlReachNear {100.0};
    qreal m_curlReachFar {140.0};
    QPointF m_curlPointerPos;
    QPointF m_curlAnimStartPos;
    QPointF m_curlAnimEndPos;

    // Hover dog-ear corner peek state
    bool m_hoverCornerActive {false};
    bool m_hoverCornerForward {true};
    QPointF m_hoverPos;
    int m_flipFromIndex {0};
    int m_flipTargetIndex {0};
    qreal m_flipProgress {0.0};
    QPixmap m_flipFrontPix;
    QPixmap m_flipBackPix;
    int m_pendingSelectPage {-1};
    QString m_pendingSelectItemId;

    // Selection & drag state
    int m_selectedPage {-1};
    int m_dragHoverPage {-1};
    QString m_selectedItemId;
    DragMode m_dragMode {DragNone};
    QPointF m_dragStartPos;
    MCanvasSketchbookItem m_dragOrigItem;
    QRectF m_dragPageRect;
};

// =============================================================================
// MCanvasSketchbookWidget (Full Studio Wrapper)
// =============================================================================
MCanvasSketchbookWidget::MCanvasSketchbookWidget(KisMainWindow *mainWindow, QWidget *parent)
    : QWidget(parent)
    , m_mainWindow(mainWindow)
{
    setObjectName(QStringLiteral("mcanvasSketchbookStudio"));
    setAutoFillBackground(true);
    setStyleSheet(QStringLiteral("QWidget#mcanvasSketchbookStudio { background-color: #0E0E11; }"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    const bool isLight = (MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight);

    // ===== Compact Top Studio Header Bar =====
    m_headerBar = new QWidget(this);
    m_headerBar->setFixedHeight(52);
    m_headerBar->setAutoFillBackground(true);
    m_headerBar->setStyleSheet(QStringLiteral(
        "QWidget { background-color: #121218; border-bottom: 1px solid rgba(255,255,255,18); }"));
    m_headerBar->installEventFilter(this);

    auto *hLay = new QHBoxLayout(m_headerBar);
    hLay->setContentsMargins(16, 6, 14, 6);
    hLay->setSpacing(8);

    auto *backBtn = new QPushButton(tr("← Gallery"), m_headerBar);
    backBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(backBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onBackToGallery);
    hLay->addWidget(backBtn);

    m_saveDot = new QLabel(m_headerBar);
    m_saveDot->setFixedSize(8, 8);
    m_saveDot->setStyleSheet(QStringLiteral("background-color:#22C55E; border-radius:4px; border:none;"));
    hLay->addWidget(m_saveDot);

    m_titleLabel = new QLabel(tr("Sketchbook"), m_headerBar);
    m_titleLabel->setStyleSheet(QStringLiteral(
        "color:#FFFFFF; font-size:15px; font-weight:700; background:transparent; border:none; padding:0 4px;"));
    hLay->addWidget(m_titleLabel);

    hLay->addStretch(1);

    // View mode switch: Cover | Book | Overview
    auto *modePill = new QFrame(m_headerBar);
    modePill->setStyleSheet(QStringLiteral(
        "QFrame { background-color: rgba(255,255,255,10); border: 1px solid rgba(255,255,255,18); border-radius: 14px; }"));
    auto *mLay = new QHBoxLayout(modePill);
    mLay->setContentsMargins(3, 2, 3, 2);
    mLay->setSpacing(2);

    const QString modeBtnQss = QStringLiteral(
        "QPushButton { background:transparent; color:#AEAEB2; border:none; border-radius:11px; "
        "min-height:24px; max-height:24px; padding:0 12px; font-size:12px; font-weight:600; }"
        "QPushButton:hover { color:#FFFFFF; background:rgba(255,255,255,14); }"
        "QPushButton:checked { background:palette(highlight); color:#FFFFFF; }");

    m_coverModeBtn = new QPushButton(tr("Cover"), modePill);
    m_coverModeBtn->setCheckable(true);
    m_coverModeBtn->setStyleSheet(modeBtnQss);
    connect(m_coverModeBtn, &QPushButton::clicked, this, [this]() { onSwitchTopMode(0); });

    m_bookModeBtn = new QPushButton(tr("Pages"), modePill);
    m_bookModeBtn->setCheckable(true);
    m_bookModeBtn->setChecked(true);
    m_bookModeBtn->setStyleSheet(modeBtnQss);
    connect(m_bookModeBtn, &QPushButton::clicked, this, [this]() { onSwitchTopMode(1); });

    m_overviewModeBtn = new QPushButton(tr("Overview"), modePill);
    m_overviewModeBtn->setCheckable(true);
    m_overviewModeBtn->setStyleSheet(modeBtnQss);
    connect(m_overviewModeBtn, &QPushButton::clicked, this, [this]() { onSwitchTopMode(2); });

    mLay->addWidget(m_coverModeBtn);
    mLay->addWidget(m_bookModeBtn);
    mLay->addWidget(m_overviewModeBtn);
    hLay->addWidget(modePill);

    hLay->addStretch(1);

    m_propsBtn = new QPushButton(tr("Book && Page Settings"), m_headerBar);
    m_propsBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    m_propsBtn->setToolTip(tr("Edit page size, layout, 4-way flip direction, paper & cover design anytime"));
    connect(m_propsBtn, &QPushButton::clicked, this, [this]() { onOpenProperties(0); });
    hLay->addWidget(m_propsBtn);

    m_previewBtn = new QPushButton(tr("Preview"), m_headerBar);
    m_previewBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    m_previewBtn->setCheckable(true);
    connect(m_previewBtn, &QPushButton::toggled, this, &MCanvasSketchbookWidget::onTogglePreviewMode);
    hLay->addWidget(m_previewBtn);

    m_presentBtn = new QPushButton(tr("🎬 Present"), m_headerBar);
    m_presentBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    m_presentBtn->setCheckable(true);
    m_presentBtn->setToolTip(tr("Portfolio Cinema Mode with Desk Lighting & Auto-Flip Slideshow (Esc to exit)"));
    connect(m_presentBtn, &QPushButton::toggled, this, &MCanvasSketchbookWidget::onTogglePresentationMode);
    hLay->addWidget(m_presentBtn);

    m_chaptersBtn = new QPushButton(tr("Chapters ▾"), m_headerBar);
    m_chaptersBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    m_chaptersBtn->setToolTip(tr("Jump to a colored chapter tab or tag this page"));
    connect(m_chaptersBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onChapterTabMenu);
    hLay->addWidget(m_chaptersBtn);

    m_soundBtn = new QPushButton(tr("SFX"), m_headerBar);
    m_soundBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    m_soundBtn->setCheckable(true);
    m_soundBtn->setToolTip(tr("Toggle subtle tactile paper-turn sound effect"));
    connect(m_soundBtn, &QPushButton::toggled, this, [this](bool on) {
        if (m_stage) m_stage->setFlipSoundEnabled(on);
    });
    hLay->addWidget(m_soundBtn);

    auto *saveBtn = new QPushButton(tr("Save"), m_headerBar);
    saveBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(saveBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onSave);
    hLay->addWidget(saveBtn);

    auto *exportBtn = new QPushButton(tr("Export"), m_headerBar);
    exportBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    auto *exportMenu = new QMenu(exportBtn);
    exportMenu->addAction(tr("Export as PDF (.pdf)…"), this, &MCanvasSketchbookWidget::onExportPdf);
    exportMenu->addAction(tr("Export Interactive Web Book (.html)…"), this, &MCanvasSketchbookWidget::onExportWeb);
    exportMenu->addAction(tr("Export Storyboard Animatic (.mp4)…"), this, &MCanvasSketchbookWidget::onExportAnimatic);
    exportBtn->setMenu(exportMenu);
    hLay->addWidget(exportBtn);

#ifndef Q_OS_ANDROID
    auto *sep = new QFrame(m_headerBar);
    sep->setFixedSize(1, 20);
    sep->setStyleSheet(QStringLiteral("background-color:rgba(255,255,255,25); border:none;"));
    hLay->addWidget(sep);

    auto *minBtn = new QToolButton(m_headerBar);
    minBtn->setObjectName(QStringLiteral("mcanvasWinBtn"));
    minBtn->setText(QStringLiteral("─"));
    connect(minBtn, &QToolButton::clicked, this, [this]() { if (m_mainWindow) m_mainWindow->showMinimized(); });

    auto *maxBtn = new QToolButton(m_headerBar);
    maxBtn->setObjectName(QStringLiteral("mcanvasWinBtn"));
    maxBtn->setText(QStringLiteral("□"));
    connect(maxBtn, &QToolButton::clicked, this, [this]() {
        if (!m_mainWindow) return;
        if (m_mainWindow->isMaximized()) m_mainWindow->showNormal();
        else m_mainWindow->showMaximized();
    });

    auto *closeBtn = new QToolButton(m_headerBar);
    closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
    closeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), isLight, 16));
    closeBtn->setIconSize(QSize(16, 16));
    connect(closeBtn, &QToolButton::clicked, this, [this]() {
        onSave();
        if (m_mainWindow) m_mainWindow->close();
    });

    hLay->addWidget(minBtn);
    hLay->addWidget(maxBtn);
    hLay->addWidget(closeBtn);
#endif

    root->addWidget(m_headerBar);

    // ===== Center Stack: 3D Book Stage + Overview Grid =====
    m_centerStack = new QStackedWidget(this);

    auto *stageHost = new QWidget(m_centerStack);
    auto *stageLay = new QVBoxLayout(stageHost);
    stageLay->setContentsMargins(0, 0, 0, 0);
    stageLay->setSpacing(0);

    m_stage = new MCanvasBookStage(&m_doc, stageHost);
    connect(m_stage, &MCanvasBookStage::selectionChanged, this, &MCanvasSketchbookWidget::onSelectionChanged);
    connect(m_stage, &MCanvasBookStage::viewIndexChanged, this, &MCanvasSketchbookWidget::onViewIndexChanged);
    connect(m_stage, &MCanvasBookStage::activePageChanged, this, &MCanvasSketchbookWidget::onActivePageChanged);
    connect(m_stage, &MCanvasBookStage::documentModified, this, &MCanvasSketchbookWidget::markDirty);
    connect(m_stage, &MCanvasBookStage::requestEditCover, this, [this]() { onOpenProperties(2); });
    connect(m_stage, &MCanvasBookStage::filesDroppedOnPage, this, [this](int pgIdx, const QStringList &files, const QPointF &normPos) {
        if (pgIdx < 0 || pgIdx >= m_doc.pages.size()) return;
        int added = 0;
        for (const QString &f : files) {
            MCanvasSketchbookItem item;
            if (MCanvasSketchbookStore::importMediaIntoBundle(m_doc, f, &item)) {
                item.x = qBound(0.02, normPos.x() - item.w * 0.5 + added * 0.03, 0.92 - item.w);
                item.y = qBound(0.02, normPos.y() - item.h * 0.5 + added * 0.03, 0.92 - item.h);
                m_doc.pages[pgIdx].items.append(item);
                m_stage->setSelectedItem(pgIdx, item.id);
                ++added;
            }
        }
        if (added > 0) {
            markDirty();
            m_stage->refreshAfterEdit();
        }
    });
    stageLay->addWidget(m_stage, 1);

    // Floating Contextual Selected-Item Inspector Bar (parented to m_stage)
    m_itemBar = new QFrame(m_stage);
    m_itemBar->setObjectName(QStringLiteral("mcanvasPill"));
    m_itemBar->hide();
    auto *ibLay = new QHBoxLayout(m_itemBar);
    ibLay->setContentsMargins(10, 5, 10, 5);
    ibLay->setSpacing(6);

    auto *fitPageBtn = new QPushButton(tr("Fit Page"), m_itemBar);
    fitPageBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(fitPageBtn, &QPushButton::clicked, this, [this]() {
        if (m_selPageIndex < 0 || m_selPageIndex >= m_doc.pages.size()) return;
        for (auto &it : m_doc.pages[m_selPageIndex].items) {
            if (it.id == m_selItemId) {
                it.x = 0.05; it.y = 0.05; it.w = 0.90; it.h = 0.90; it.rotation = 0.0;
                markDirty(); m_stage->update();
                break;
            }
        }
    });
    ibLay->addWidget(fitPageBtn);

    m_otherPageBtn = new QPushButton(tr("⇄ Other Page"), m_itemBar);
    m_otherPageBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    m_otherPageBtn->setToolTip(tr("Send this artwork to the opposite page of the current spread"));
    connect(m_otherPageBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onMoveSelectedToOtherSpreadPage);
    ibLay->addWidget(m_otherPageBtn);

    m_movePageBtn = new QPushButton(tr("Move to Page ▾"), m_itemBar);
    m_movePageBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    m_movePageBtn->setToolTip(tr("Move this artwork to any page in the sketchbook"));
    connect(m_movePageBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onMoveSelectedToAnyPage);
    ibLay->addWidget(m_movePageBtn);

    m_frameBtn = new QPushButton(tr("Frame ▾"), m_itemBar);
    m_frameBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    m_frameBtn->setToolTip(tr("Add Washi Tape, Polaroid Frame, or Clean Gallery Border"));
    connect(m_frameBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onSelectItemFrameMenu);
    ibLay->addWidget(m_frameBtn);

    m_multiplyBtn = new QPushButton(tr("Multiply Paper"), m_itemBar);
    m_multiplyBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    m_multiplyBtn->setCheckable(true);
    m_multiplyBtn->setToolTip(tr("Blend white-background sketches seamlessly onto the sketchbook paper"));
    connect(m_multiplyBtn, &QPushButton::toggled, this, [this](bool on) {
        if (m_selPageIndex < 0 || m_selPageIndex >= m_doc.pages.size()) return;
        for (auto &it : m_doc.pages[m_selPageIndex].items) {
            if (it.id == m_selItemId) {
                it.multiplyBlend = on;
                markDirty(); m_stage->update();
                break;
            }
        }
    });
    ibLay->addWidget(m_multiplyBtn);

    auto *opLbl = new QLabel(tr("Opacity"), m_itemBar);
    opLbl->setStyleSheet(QStringLiteral("color:#AEAEB2; font-size:11px; background:transparent; border:none;"));
    ibLay->addWidget(opLbl);

    m_itemOpacitySlider = new QSlider(Qt::Horizontal, m_itemBar);
    m_itemOpacitySlider->setRange(10, 100);
    m_itemOpacitySlider->setFixedWidth(78);
    connect(m_itemOpacitySlider, &QSlider::valueChanged, this, [this](int val) {
        if (m_selPageIndex < 0 || m_selPageIndex >= m_doc.pages.size()) return;
        for (auto &it : m_doc.pages[m_selPageIndex].items) {
            if (it.id == m_selItemId) {
                it.opacity = val / 100.0;
                markDirty(); m_stage->update();
                break;
            }
        }
    });
    ibLay->addWidget(m_itemOpacitySlider);

    auto *frontBtn = new QPushButton(tr("↑ Front"), m_itemBar);
    frontBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(frontBtn, &QPushButton::clicked, this, [this]() {
        if (m_selPageIndex < 0 || m_selPageIndex >= m_doc.pages.size()) return;
        auto &list = m_doc.pages[m_selPageIndex].items;
        for (int i = 0; i < list.size() - 1; ++i) {
            if (list[i].id == m_selItemId) {
                list.move(i, list.size() - 1);
                markDirty(); m_stage->update();
                break;
            }
        }
    });
    ibLay->addWidget(frontBtn);

    auto *backLayerBtn = new QPushButton(tr("↓ Back"), m_itemBar);
    backLayerBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(backLayerBtn, &QPushButton::clicked, this, [this]() {
        if (m_selPageIndex < 0 || m_selPageIndex >= m_doc.pages.size()) return;
        auto &list = m_doc.pages[m_selPageIndex].items;
        for (int i = 1; i < list.size(); ++i) {
            if (list[i].id == m_selItemId) {
                list.move(i, 0);
                markDirty(); m_stage->update();
                break;
            }
        }
    });
    ibLay->addWidget(backLayerBtn);

    m_playPauseBtn = new QPushButton(tr("Pause"), m_itemBar);
    m_playPauseBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    m_playPauseBtn->hide();
    connect(m_playPauseBtn, &QPushButton::clicked, this, [this]() {
        m_stage->toggleSelectedMoviePlayback();
        m_playPauseBtn->setText(m_stage->isSelectedMoviePlaying() ? tr("Pause") : tr("Play"));
    });
    ibLay->addWidget(m_playPauseBtn);

    auto *delItemBtn = new QPushButton(tr("Delete"), m_itemBar);
    delItemBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background:rgba(239,68,68,45); color:#FCA5A5; border:1px solid rgba(239,68,68,90); "
        "border-radius:10px; padding:4px 10px; font-size:11px; font-weight:600; }"
        "QPushButton:hover { background:#EF4444; color:#FFFFFF; }"));
    connect(delItemBtn, &QPushButton::clicked, this, [this]() {
        if (m_selPageIndex < 0 || m_selPageIndex >= m_doc.pages.size()) return;
        auto &list = m_doc.pages[m_selPageIndex].items;
        for (int i = 0; i < list.size(); ++i) {
            if (list[i].id == m_selItemId) {
                const QString id = list[i].id;
                list.removeAt(i);
                m_stage->invalidateItemCache(id);
                m_stage->setSelectedItem(-1, QString());
                markDirty();
                break;
            }
        }
    });
    ibLay->addWidget(delItemBtn);

    // Floating Dark Pill Toolbar directly beneath the open sketchbook spine (like Jens Claessens' reference!)
    m_bottomPill = new QFrame(m_stage);
    m_bottomPill->setObjectName(QStringLiteral("mcanvasBottomPill"));
    auto *bpLay = new QHBoxLayout(m_bottomPill);
    bpLay->setContentsMargins(10, 6, 10, 6);
    bpLay->setSpacing(6);

    m_prevBtn = new QToolButton(m_bottomPill);
    m_prevBtn->setObjectName(QStringLiteral("mcanvasIconBtn"));
    m_prevBtn->setText(QStringLiteral("◀"));
    m_prevBtn->setToolTip(tr("Previous Page / Spread"));
    connect(m_prevBtn, &QToolButton::clicked, m_stage, &MCanvasBookStage::stepBackward);
    bpLay->addWidget(m_prevBtn);

    m_pageIndicator = new QLabel(tr("Spread 1 / 3"), m_bottomPill);
    m_pageIndicator->setStyleSheet(QStringLiteral(
        "color:#F2F2F7; font-size:12px; font-weight:600; padding:0 8px; background:transparent; border:none;"));
    bpLay->addWidget(m_pageIndicator);

    m_nextBtn = new QToolButton(m_bottomPill);
    m_nextBtn->setObjectName(QStringLiteral("mcanvasIconBtn"));
    m_nextBtn->setText(QStringLiteral("▶"));
    m_nextBtn->setToolTip(tr("Next Page / Spread"));
    connect(m_nextBtn, &QToolButton::clicked, m_stage, &MCanvasBookStage::stepForward);
    bpLay->addWidget(m_nextBtn);

    m_editControlsGroup = new QWidget(m_bottomPill);
    auto *ecLay = new QHBoxLayout(m_editControlsGroup);
    ecLay->setContentsMargins(0, 0, 0, 0);
    ecLay->setSpacing(6);

    auto *bSep = new QFrame(m_editControlsGroup);
    bSep->setFixedSize(1, 20);
    bSep->setStyleSheet(QStringLiteral("background:rgba(255,255,255,24); border:none;"));
    ecLay->addWidget(bSep);

    // Explicit Left / Right (or Top / Bottom) target page selector so adding artworks works on BOTH sides!
    m_targetPageWrap = new QFrame(m_editControlsGroup);
    m_targetPageWrap->setStyleSheet(QStringLiteral(
        "QFrame { background: rgba(255,255,255,10); border: 1px solid rgba(255,255,255,20); border-radius: 13px; }"));
    auto *tpLay = new QHBoxLayout(m_targetPageWrap);
    tpLay->setContentsMargins(2, 2, 2, 2);
    tpLay->setSpacing(2);

    const QString targetPageQss = QStringLiteral(
        "QPushButton { background:transparent; color:#AEAEB2; border:none; border-radius:10px; "
        "min-height:22px; max-height:22px; padding:0 9px; font-size:11px; font-weight:600; }"
        "QPushButton:hover { color:#FFFFFF; background:rgba(255,255,255,16); }"
        "QPushButton:checked { background:palette(highlight); color:#FFFFFF; }");

    m_targetPageABtn = new QPushButton(tr("Left · P1"), m_targetPageWrap);
    m_targetPageABtn->setCheckable(true);
    m_targetPageABtn->setStyleSheet(targetPageQss);
    m_targetPageABtn->setToolTip(tr("Target this side when adding artworks, GIFs, videos or notes"));
    connect(m_targetPageABtn, &QPushButton::clicked, this, [this]() {
        int pa = -1, pb = -1;
        m_stage->currentSpreadSlots(&pa, &pb);
        if (pa >= 0) {
            m_stage->setSelectedItem(-1, QString());
            m_stage->setActivePageIndex(pa);
        }
    });

    m_targetPageBBtn = new QPushButton(tr("Right · P2"), m_targetPageWrap);
    m_targetPageBBtn->setCheckable(true);
    m_targetPageBBtn->setStyleSheet(targetPageQss);
    m_targetPageBBtn->setToolTip(tr("Target this side when adding artworks, GIFs, videos or notes"));
    connect(m_targetPageBBtn, &QPushButton::clicked, this, [this]() {
        int pa = -1, pb = -1;
        m_stage->currentSpreadSlots(&pa, &pb);
        if (pb >= 0) {
            m_stage->setSelectedItem(-1, QString());
            m_stage->setActivePageIndex(pb);
        }
    });

    tpLay->addWidget(m_targetPageABtn);
    tpLay->addWidget(m_targetPageBBtn);
    ecLay->addWidget(m_targetPageWrap);

    m_paintPageBtn = new QPushButton(tr("✎ Paint Page"), m_editControlsGroup);
    m_paintPageBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    m_paintPageBtn->setToolTip(tr("Draw directly onto the active sketchbook page using mCanvas's full brush engine"));
    connect(m_paintPageBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onPaintActivePage);
    ecLay->addWidget(m_paintPageBtn);

    auto *importBtn = new QPushButton(tr("+ Art / GIF / Video"), m_editControlsGroup);
    importBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(importBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onImportMediaDialog);
    ecLay->addWidget(importBtn);

    auto *recentBtn = new QPushButton(tr("+ Recent Art"), m_editControlsGroup);
    recentBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(recentBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onImportFromRecents);
    ecLay->addWidget(recentBtn);

    auto *noteBtn = new QPushButton(tr("+ Note"), m_editControlsGroup);
    noteBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(noteBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onAddTextNote);
    ecLay->addWidget(noteBtn);

    auto *stickerBtn = new QPushButton(tr("+ Sticker ▾"), m_editControlsGroup);
    stickerBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    stickerBtn->setToolTip(tr("Add Sticky Notes, Washi Tape, Date Stamp, Palette Card, Arrow, Speech Bubble, or Paper Clip"));
    connect(stickerBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onAddStickerMenu);
    ecLay->addWidget(stickerBtn);

    m_voiceNoteBtn = new QPushButton(tr("♪ Voice"), m_editControlsGroup);
    m_voiceNoteBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    m_voiceNoteBtn->setToolTip(tr("Attach or play an audio voice note on this page"));
    connect(m_voiceNoteBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onPageVoiceNoteMenu);
    ecLay->addWidget(m_voiceNoteBtn);

    m_paperTplBtn = new QPushButton(tr("Paper ▾"), m_editControlsGroup);
    m_paperTplBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    m_paperTplBtn->setToolTip(tr("Choose paper template (Dot Grid, Graph, Lined, Isometric, Storyboard, Comic)"));
    connect(m_paperTplBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onSelectPaperTemplateMenu);
    ecLay->addWidget(m_paperTplBtn);

    auto *addPageBtn = new QPushButton(tr("+ Add Page"), m_editControlsGroup);
    addPageBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(addPageBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onAddPages);
    ecLay->addWidget(addPageBtn);

    auto *designCovBtn = new QPushButton(tr("Design Cover"), m_editControlsGroup);
    designCovBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(designCovBtn, &QPushButton::clicked, this, [this]() { onOpenProperties(2); });
    ecLay->addWidget(designCovBtn);

    bpLay->addWidget(m_editControlsGroup);

    // Floating Cinema Presentation Mode control pill (visible only in Presentation Mode)
    m_presentBar = new QFrame(stageHost);
    m_presentBar->setObjectName(QStringLiteral("mcanvasHudPill"));
    m_presentBar->setStyleSheet(QStringLiteral(
        "QFrame#mcanvasHudPill { background: rgba(16,16,22,220); border: 1px solid rgba(255,255,255,28); border-radius: 20px; }"));
    auto *prLay = new QHBoxLayout(m_presentBar);
    prLay->setContentsMargins(12, 6, 12, 6);
    prLay->setSpacing(8);

    m_autoFlipBtn = new QPushButton(tr("▶ Auto-Flip (4s)"), m_presentBar);
    m_autoFlipBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    m_autoFlipBtn->setCheckable(true);
    connect(m_autoFlipBtn, &QPushButton::toggled, this, &MCanvasSketchbookWidget::onToggleAutoSlideshow);
    prLay->addWidget(m_autoFlipBtn);

    m_deskThemeBtn = new QPushButton(tr("Desk: Obsidian"), m_presentBar);
    m_deskThemeBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(m_deskThemeBtn, &QPushButton::clicked, this, &MCanvasSketchbookWidget::onCycleDeskTheme);
    prLay->addWidget(m_deskThemeBtn);

    auto *exitPresentBtn = new QPushButton(tr("Exit Present (Esc)"), m_presentBar);
    exitPresentBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(exitPresentBtn, &QPushButton::clicked, this, [this]() {
        if (m_presentBtn) m_presentBtn->setChecked(false);
        else onTogglePresentationMode(false);
    });
    prLay->addWidget(exitPresentBtn);
    m_presentBar->hide();

    m_slideshowTimer = new QTimer(this);
    m_slideshowTimer->setInterval(4000);
    connect(m_slideshowTimer, &QTimer::timeout, this, [this]() {
        if (!m_stage || !m_presentationMode) return;
        if (m_stage->viewIndex() < m_doc.spreadCount()) {
            m_stage->stepForward();
        } else {
            m_stage->jumpToViewIndex(-1, true);
        }
    });

    m_stage->installEventFilter(this);
    m_centerStack->addWidget(stageHost);

    // ===== Page Overview Grid (Stack Index 1) =====
    m_overviewScroll = new QScrollArea(m_centerStack);
    m_overviewScroll->setWidgetResizable(true);
    m_overviewScroll->setFrameShape(QFrame::NoFrame);
    m_overviewScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: #101016; }"));
    m_overviewContainer = new QWidget(m_overviewScroll);
    auto *ovOuter = new QVBoxLayout(m_overviewContainer);
    ovOuter->setContentsMargins(28, 22, 28, 28);
    ovOuter->setSpacing(14);

    auto *ovTop = new QHBoxLayout();
    auto *ovLbl = new QLabel(tr("ALL SKETCHBOOK PAGES — Click to jump, reorder, duplicate or remove"), m_overviewContainer);
    ovLbl->setStyleSheet(QStringLiteral("color:#AEAEB2; font-size:12px; font-weight:700; letter-spacing:0.6px; background:transparent;"));
    ovTop->addWidget(ovLbl);
    ovTop->addStretch(1);
    auto *ovAddBtn = new QPushButton(tr("+ Add New Page"), m_overviewContainer);
    ovAddBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(ovAddBtn, &QPushButton::clicked, this, [this]() {
        onAddPages();
        rebuildOverviewGrid();
    });
    ovTop->addWidget(ovAddBtn);
    ovOuter->addLayout(ovTop);

    m_overviewGrid = new QGridLayout();
    m_overviewGrid->setSpacing(16);
    ovOuter->addLayout(m_overviewGrid);
    ovOuter->addStretch(1);
    m_overviewScroll->setWidget(m_overviewContainer);
    m_centerStack->addWidget(m_overviewScroll);

    root->addWidget(m_centerStack, 1);
}

MCanvasSketchbookWidget::~MCanvasSketchbookWidget() = default;

void MCanvasSketchbookWidget::openSketchbook(const MCanvasSketchbookDoc &doc)
{
    m_doc = doc;
    m_dirty = false;
    m_previewMode = false;
    if (m_previewBtn) m_previewBtn->setChecked(false);

    // Auto-upgrade any painted page whose .kra contains animation keyframes into a live looping GIF
    bool upgradedAnim = false;
    for (int pi = 0; pi < m_doc.pages.size(); ++pi) {
        MCanvasSketchbookPage &pg = m_doc.pages[pi];
        if (pg.paintedKraRelPath.isEmpty()) continue;
        const QString kraAbs = m_doc.assetAbsolutePath(pg.paintedKraRelPath);
        if (kraAbs.isEmpty() || !QFileInfo::exists(kraAbs)) continue;

        const QString paintedId = QStringLiteral("painted_%1").arg(pg.id);
        int paintedItemIdx = -1;
        for (int ii = 0; ii < pg.items.size(); ++ii) {
            if (pg.items[ii].id == paintedId) {
                paintedItemIdx = ii;
                break;
            }
        }
        if (paintedItemIdx >= 0 && pg.items[paintedItemIdx].kind == MCanvasBookMediaKind::Image &&
            MCanvasSketchbookStore::isAnimatedArtworkFile(kraAbs)) {
            const QString gifRel = QStringLiteral("assets/painted_page_%1.gif").arg(pg.id);
            const QString gifAbs = m_doc.assetAbsolutePath(gifRel);
            const QString posterRel = pg.items[paintedItemIdx].assetRelPath;
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const bool renderedGif = MCanvasSketchbookStore::renderKraFileAnimationToGif(
                kraAbs, gifAbs, QString(), 720, true);
            QApplication::restoreOverrideCursor();
            if (renderedGif) {
                pg.items[paintedItemIdx].kind = MCanvasBookMediaKind::Gif;
                pg.items[paintedItemIdx].assetRelPath = gifRel;
                if (!posterRel.isEmpty()) {
                    pg.items[paintedItemIdx].posterRelPath = posterRel;
                }
                upgradedAnim = true;
            }
        }
    }
    if (upgradedAnim) {
        MCanvasSketchbookStore::saveSketchbook(m_doc);
    }

    m_centerStack->setCurrentIndex(0);
    m_stage->setPreviewMode(false);
    m_stage->reloadDocument(true);
    updateTopAndBottomBars();
    setFocus();
}

void MCanvasSketchbookWidget::markDirty()
{
    m_dirty = true;
    if (m_saveDot) {
        m_saveDot->setStyleSheet(QStringLiteral("background-color:#F59E0B; border-radius:4px; border:none;"));
        m_saveDot->setToolTip(tr("Unsaved sketchbook changes"));
    }
}

void MCanvasSketchbookWidget::onSave()
{
    if (m_doc.bundleDir.isEmpty()) return;
    QString err;
    if (MCanvasSketchbookStore::saveSketchbook(m_doc, &err)) {
        m_dirty = false;
        if (m_saveDot) {
            m_saveDot->setStyleSheet(QStringLiteral("background-color:#22C55E; border-radius:4px; border:none;"));
            m_saveDot->setToolTip(tr("Saved"));
        }
    } else {
        MCanvasNotificationManager::instance()->notify(
            tr("Sketchbook Save Failed"), err, MCanvasNoticeKind::Warning);
    }
}

void MCanvasSketchbookWidget::onBackToGallery()
{
    onSave();
    Q_EMIT closedAndSaved();
}

int MCanvasSketchbookWidget::activeEditPageIndex() const
{
    return m_stage ? m_stage->primaryActivePageIndex() : 0;
}

void MCanvasSketchbookWidget::onOpenProperties(int initialTab)
{
    MCanvasSketchbookPropertiesDialog dlg(m_doc, false, activeEditPageIndex(), initialTab, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_doc = dlg.resultDoc();
        const QString newCovSrc = dlg.pendingCoverImageSourcePath();
        if (!newCovSrc.isEmpty()) {
            QString rel;
            if (MCanvasSketchbookStore::importCoverImageIntoBundle(m_doc, newCovSrc, &rel)) {
                m_doc.cover.coverImageRelPath = rel;
            }
        }
        markDirty();
        onSave();
        m_stage->refreshAfterEdit();
        updateTopAndBottomBars();
        if (m_centerStack->currentIndex() == 1) {
            rebuildOverviewGrid();
        }
    }
}

void MCanvasSketchbookWidget::onImportMediaDialog()
{
    if (m_stage->viewIndex() < 0 || m_stage->viewIndex() >= m_doc.spreadCount()) {
        m_stage->jumpToViewIndex(0, false);
    }
    const QStringList files = QFileDialog::getOpenFileNames(
        this,
        tr("Import Artworks, Images, GIFs or Videos"),
        QString(),
        tr("All Supported Media (*.kra *.krz *.ora *.png *.jpg *.jpeg *.webp *.bmp *.svg *.gif *.mp4 *.webm *.mov *.mkv *.avi);;"
           "Artworks & Images (*.kra *.krz *.ora *.png *.jpg *.jpeg *.webp *.bmp *.svg);;"
           "Animated GIFs (*.gif);;"
           "Videos (*.mp4 *.webm *.mov *.mkv *.avi)"));
    if (files.isEmpty()) return;

    int targetPg = activeEditPageIndex();
    if (targetPg < 0 || targetPg >= m_doc.pages.size()) targetPg = 0;

    int added = 0;
    int animCount = 0;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (const QString &f : files) {
        MCanvasSketchbookItem item;
        QString err;
        if (MCanvasSketchbookStore::importMediaIntoBundle(m_doc, f, &item, &err)) {
            // Offset slightly if importing multiple items onto the same page
            item.x = qBound(0.03, item.x + added * 0.03, 0.90 - item.w);
            item.y = qBound(0.03, item.y + added * 0.03, 0.90 - item.h);
            if (item.kind == MCanvasBookMediaKind::Gif) ++animCount;
            m_doc.pages[targetPg].items.append(item);
            m_stage->setSelectedItem(targetPg, item.id);
            ++added;
        }
    }
    QApplication::restoreOverrideCursor();
    if (added > 0) {
        markDirty();
        onSave();
        m_stage->refreshAfterEdit();
        if (animCount > 0) {
            MCanvasNotificationManager::instance()->notify(
                tr("Live Animation Added"),
                animCount == 1 ? tr("Imported animation as a live looping GIF on Page %1.").arg(targetPg + 1)
                               : tr("Imported %1 items (%2 playing live as GIFs).").arg(added).arg(animCount),
                MCanvasNoticeKind::Success);
        }
    }
}

void MCanvasSketchbookWidget::onImportFromRecents()
{
    MCanvasRecentArtPickerDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) {
        if (dlg.browseFilesRequested()) {
            onImportMediaDialog();
        }
        return;
    }

    const QStringList chosen = dlg.selectedPaths();
    if (chosen.isEmpty()) return;

    if (m_stage->viewIndex() < 0 || m_stage->viewIndex() >= m_doc.spreadCount()) {
        m_stage->jumpToViewIndex(0, false);
    }
    const int targetPg = qBound(0, activeEditPageIndex(), m_doc.pages.size() - 1);

    int added = 0;
    int animCount = 0;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (const QString &path : chosen) {
        MCanvasSketchbookItem item;
        QString err;
        if (MCanvasSketchbookStore::importMediaIntoBundle(m_doc, path, &item, &err)) {
            item.x = qBound(0.03, item.x + added * 0.03, 0.90 - item.w);
            item.y = qBound(0.03, item.y + added * 0.03, 0.90 - item.h);
            if (item.kind == MCanvasBookMediaKind::Gif) ++animCount;
            m_doc.pages[targetPg].items.append(item);
            m_stage->setSelectedItem(targetPg, item.id);
            ++added;
        }
    }
    QApplication::restoreOverrideCursor();

    if (added > 0) {
        markDirty();
        onSave();
        m_stage->refreshAfterEdit();
        MCanvasNotificationManager::instance()->notify(
            animCount > 0 ? tr("Live Animation Added") : tr("Artwork Added"),
            animCount > 0
                ? (added == 1 ? tr("Imported animation as a live looping GIF on Page %1.").arg(targetPg + 1)
                              : tr("Added %1 artworks (%2 playing live as GIFs) to Page %3.").arg(added).arg(animCount).arg(targetPg + 1))
                : (added == 1 ? tr("Added artwork to Page %1.").arg(targetPg + 1)
                              : tr("Added %1 artworks to Page %2.").arg(added).arg(targetPg + 1)),
            MCanvasNoticeKind::Success);
    }
}

void MCanvasSketchbookWidget::onAddTextNote()
{
    if (m_stage->viewIndex() < 0 || m_stage->viewIndex() >= m_doc.spreadCount()) {
        m_stage->jumpToViewIndex(0, false);
    }
    bool ok = false;
    const QString text = QInputDialog::getMultiLineText(
        this, tr("Add Sketchbook Note"), tr("Caption / Note:"), tr("Study Notes"), &ok);
    if (!ok || text.trimmed().isEmpty()) return;

    const int targetPg = qBound(0, activeEditPageIndex(), m_doc.pages.size() - 1);
    MCanvasSketchbookItem note;
    note.id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
    note.kind = MCanvasBookMediaKind::TextNote;
    note.text = text;
    note.x = 0.12;
    note.y = 0.78;
    note.w = 0.76;
    note.h = 0.14;
    note.fontSize = 26;
    const QColor pgCol = m_doc.pages[targetPg].useCustomBg ? m_doc.pages[targetPg].customBgColor : m_doc.paperColor;
    note.textColor = (pgCol.lightness() < 120) ? QColor("#F2F2F7") : QColor("#26221E");

    m_doc.pages[targetPg].items.append(note);
    m_stage->setSelectedItem(targetPg, note.id);
    markDirty();
    onSave();
    m_stage->refreshAfterEdit();
}

void MCanvasSketchbookWidget::onAddStickerMenu()
{
    if (m_stage->viewIndex() < 0 || m_stage->viewIndex() >= m_doc.spreadCount()) {
        m_stage->jumpToViewIndex(0, false);
    }
    const int targetPg = qBound(0, activeEditPageIndex(), m_doc.pages.size() - 1);

    QMenu menu(this);
    const QList<QPair<int, QString>> stamps = {
        {0, tr("📝  Yellow Sticky Note…")},
        {1, tr("🏷  Washi Tape Strip")},
        {2, tr("📅  Vintage Date Stamp")},
        {3, tr("🎨  5-Color Palette Swatch Card")},
        {4, tr("↪  Hand-Inked Callout Arrow")},
        {5, tr("💬  Comic Speech Bubble…")},
        {6, tr("📎  Metallic Paper Clip")},
    };
    for (const auto &st : stamps) {
        QAction *a = menu.addAction(st.second);
        connect(a, &QAction::triggered, this, [this, targetPg, kind = st.first]() {
            QString customTxt;
            if (kind == 0) {
                bool ok = false;
                customTxt = QInputDialog::getMultiLineText(this, tr("Sticky Note"), tr("Note text:"), tr("Study Notes\n• Check silhouette"), &ok);
                if (!ok) return;
            } else if (kind == 5) {
                bool ok = false;
                customTxt = QInputDialog::getText(this, tr("Speech Bubble"), tr("Dialogue text:"), QLineEdit::Normal, tr("Great gesture!"), &ok);
                if (!ok) return;
            }
            MCanvasSketchbookItem item;
            if (MCanvasSketchbookStore::createStickerItem(m_doc, kind, customTxt, QList<QColor>(), &item)) {
                m_doc.pages[targetPg].items.append(item);
                m_stage->setSelectedItem(targetPg, item.id);
                markDirty();
                onSave();
                m_stage->refreshAfterEdit();
            }
        });
    }
    menu.exec(QCursor::pos());
}

void MCanvasSketchbookWidget::onChapterTabMenu()
{
    QMenu menu(this);
    bool hasAnyChapters = false;
    for (int i = 0; i < m_doc.pages.size(); ++i) {
        const QString &ct = m_doc.pages[i].chapterTitle;
        if (ct.trimmed().isEmpty()) continue;
        hasAnyChapters = true;
        QAction *jumpAct = menu.addAction(tr("Jump: %1 (Page %2)").arg(ct).arg(i + 1));
        connect(jumpAct, &QAction::triggered, this, [this, i]() {
            if (m_centerStack->currentIndex() != 0) onSwitchTopMode(1);
            const int v = (m_doc.layoutMode == MCanvasBookLayoutMode::SinglePage) ? i : (i / 2);
            m_stage->jumpToViewIndex(v, true);
        });
    }
    if (hasAnyChapters) menu.addSeparator();

    const int targetPg = qBound(0, activeEditPageIndex(), m_doc.pages.size() - 1);
    const QList<QPair<QString, QColor>> presets = {
        {tr("Characters"),      QColor("#7C5CFF")},
        {tr("Environments"),    QColor("#10B981")},
        {tr("Gesture Studies"), QColor("#F59E0B")},
        {tr("Thumbnails"),      QColor("#EC4899")},
        {tr("Storyboard"),      QColor("#3B82F6")},
    };
    QMenu *setMenu = menu.addMenu(tr("Tag Page %1 as Chapter").arg(targetPg + 1));
    for (const auto &pr : presets) {
        QAction *a = setMenu->addAction(pr.first);
        connect(a, &QAction::triggered, this, [this, targetPg, pr]() {
            m_doc.pages[targetPg].chapterTitle = pr.first;
            m_doc.pages[targetPg].chapterColor = pr.second;
            markDirty();
            onSave();
            m_stage->update();
        });
    }
    setMenu->addSeparator();
    QAction *customAct = setMenu->addAction(tr("Custom Chapter Name & Color…"));
    connect(customAct, &QAction::triggered, this, [this, targetPg]() {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr("Chapter Ribbon Tab"), tr("Chapter Title:"), QLineEdit::Normal,
            m_doc.pages[targetPg].chapterTitle, &ok).trimmed().left(20);
        if (!ok || name.isEmpty()) return;
        const QColor col = QColorDialog::getColor(m_doc.pages[targetPg].chapterColor, this, tr("Chapter Ribbon Color"));
        m_doc.pages[targetPg].chapterTitle = name;
        if (col.isValid()) m_doc.pages[targetPg].chapterColor = col;
        markDirty();
        onSave();
        m_stage->update();
    });

    if (!m_doc.pages[targetPg].chapterTitle.isEmpty()) {
        QAction *clrAct = menu.addAction(tr("Remove Chapter Tab from Page %1").arg(targetPg + 1));
        connect(clrAct, &QAction::triggered, this, [this, targetPg]() {
            m_doc.pages[targetPg].chapterTitle.clear();
            markDirty();
            onSave();
            m_stage->update();
        });
    }
    menu.exec(QCursor::pos());
}

void MCanvasSketchbookWidget::onPageVoiceNoteMenu()
{
    const int targetPg = qBound(0, activeEditPageIndex(), m_doc.pages.size() - 1);
    MCanvasSketchbookPage &pg = m_doc.pages[targetPg];

    QMenu menu(this);
    if (!pg.audioRelPath.isEmpty()) {
        const bool isPlaying = (m_audioPlayerProc && m_audioPlayerProc->state() != QProcess::NotRunning);
        QAction *playAct = menu.addAction(isPlaying ? tr("■ Stop Playing \"%1\"").arg(pg.audioLabel)
                                                    : tr("▶ Play Voice Note: %1").arg(pg.audioLabel));
        connect(playAct, &QAction::triggered, this, [this, targetPg, isPlaying]() {
            if (m_audioPlayerProc) {
                m_audioPlayerProc->kill();
                m_audioPlayerProc->deleteLater();
                m_audioPlayerProc = nullptr;
            }
            if (isPlaying) return;
            const QString abs = m_doc.assetAbsolutePath(m_doc.pages[targetPg].audioRelPath);
            if (abs.isEmpty() || !QFileInfo::exists(abs)) return;
            QString player = QStandardPaths::findExecutable(QStringLiteral("ffplay"));
            QStringList args;
            if (!player.isEmpty()) {
                args = QStringList{QStringLiteral("-nodisp"), QStringLiteral("-autoexit"), QStringLiteral("-loglevel"), QStringLiteral("quiet"), abs};
            } else {
                player = QStandardPaths::findExecutable(QStringLiteral("paplay"));
                if (!player.isEmpty()) args = QStringList{abs};
            }
            if (!player.isEmpty()) {
                m_audioPlayerProc = new QProcess(this);
                connect(m_audioPlayerProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                        this, [this]() {
                            if (m_audioPlayerProc) {
                                m_audioPlayerProc->deleteLater();
                                m_audioPlayerProc = nullptr;
                            }
                        });
                m_audioPlayerProc->start(player, args);
            } else {
                QDesktopServices::openUrl(QUrl::fromLocalFile(abs));
            }
        });
        menu.addSeparator();
    }

    QAction *attachAct = menu.addAction(tr("Attach Voice Memo / Audio File…"));
    connect(attachAct, &QAction::triggered, this, [this, targetPg]() {
        const QString src = QFileDialog::getOpenFileName(
            this, tr("Attach Page Voice Note"),
            QStandardPaths::writableLocation(QStandardPaths::MusicLocation),
            tr("Audio Files (*.mp3 *.wav *.ogg *.m4a *.flac)"));
        if (src.isEmpty()) return;
        QString rel;
        if (MCanvasSketchbookStore::importAudioIntoBundle(m_doc, src, &rel)) {
            m_doc.pages[targetPg].audioRelPath = rel;
            m_doc.pages[targetPg].audioLabel = QFileInfo(src).completeBaseName();
            markDirty();
            onSave();
            updateTopAndBottomBars();
            MCanvasNotificationManager::instance()->notify(
                tr("Voice Note Attached"), tr("Attached \"%1\" to Page %2.").arg(m_doc.pages[targetPg].audioLabel).arg(targetPg + 1),
                MCanvasNoticeKind::Success);
        }
    });

    if (!pg.audioRelPath.isEmpty()) {
        QAction *rmAct = menu.addAction(tr("Remove Voice Note from Page %1").arg(targetPg + 1));
        connect(rmAct, &QAction::triggered, this, [this, targetPg]() {
            m_doc.pages[targetPg].audioRelPath.clear();
            m_doc.pages[targetPg].audioLabel.clear();
            markDirty();
            onSave();
            updateTopAndBottomBars();
        });
    }
    menu.exec(QCursor::pos());
}

void MCanvasSketchbookWidget::onTogglePresentationMode(bool on)
{
    m_presentationMode = on;
    if (m_headerBar) m_headerBar->setVisible(!on);
    if (m_bottomPill) m_bottomPill->setVisible(!on);
    if (m_itemBar && on) m_itemBar->hide();
    if (m_presentBar) {
        m_presentBar->setVisible(on);
        if (on && m_presentBar->parentWidget()) {
            m_presentBar->adjustSize();
            const int x = (m_presentBar->parentWidget()->width() - m_presentBar->width()) / 2;
            const int y = m_presentBar->parentWidget()->height() - m_presentBar->height() - 18;
            m_presentBar->move(qMax(12, x), qMax(12, y));
            m_presentBar->raise();
        }
    }
    if (m_stage) m_stage->setPreviewMode(on || m_previewMode);
    if (!on && m_slideshowTimer) {
        m_slideshowTimer->stop();
        if (m_autoFlipBtn) m_autoFlipBtn->setChecked(false);
    }
}

void MCanvasSketchbookWidget::onCycleDeskTheme()
{
    m_deskTheme = (m_deskTheme + 1) % 4;
    if (m_stage) m_stage->setDeskTheme(m_deskTheme);
    static const char *kNames[4] = {"Desk: Obsidian", "Desk: Warm Wood", "Desk: Dark Slate", "Desk: Drafting Table"};
    if (m_deskThemeBtn) m_deskThemeBtn->setText(tr(kNames[m_deskTheme]));
}

void MCanvasSketchbookWidget::onToggleAutoSlideshow(bool on)
{
    if (!m_slideshowTimer) return;
    if (on) {
        m_slideshowTimer->start();
        if (m_autoFlipBtn) m_autoFlipBtn->setText(tr("⏸ Auto-Flip ON"));
    } else {
        m_slideshowTimer->stop();
        if (m_autoFlipBtn) m_autoFlipBtn->setText(tr("▶ Auto-Flip (4s)"));
    }
}

void MCanvasSketchbookWidget::onAddPages()
{
    const int addCount = (m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread) ? 2 : 1;
    for (int i = 0; i < addCount; ++i) {
        MCanvasSketchbookPage pg;
        pg.id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
        pg.customBgColor = m_doc.paperColor;
        m_doc.pages.append(pg);
    }
    markDirty();
    onSave();
    m_stage->jumpToViewIndex(m_doc.spreadCount() - 1, true);
    updateTopAndBottomBars();
}

void MCanvasSketchbookWidget::onTogglePreviewMode(bool preview)
{
    m_previewMode = preview;
    if (preview) {
        m_centerStack->setCurrentIndex(0);
    }
    m_stage->setPreviewMode(preview);
    m_editControlsGroup->setVisible(!preview);
    m_itemBar->hide();
    updateTopAndBottomBars();
}

void MCanvasSketchbookWidget::onSwitchTopMode(int mode)
{
    m_coverModeBtn->setChecked(mode == 0);
    m_bookModeBtn->setChecked(mode == 1);
    m_overviewModeBtn->setChecked(mode == 2);

    if (mode == 0) {
        m_centerStack->setCurrentIndex(0);
        m_stage->jumpToViewIndex(-1, true);
    } else if (mode == 1) {
        m_centerStack->setCurrentIndex(0);
        if (m_stage->viewIndex() < 0 || m_stage->viewIndex() >= m_doc.spreadCount()) {
            m_stage->jumpToViewIndex(0, true);
        }
    } else {
        m_centerStack->setCurrentIndex(1);
        rebuildOverviewGrid();
    }
}

void MCanvasSketchbookWidget::onExportPdf()
{
    onSave();
    MCanvasSketchbookExportDialog optDlg(MCanvasSketchbookExportDialog::PdfMode, m_doc, this);
    if (optDlg.exec() != QDialog::Accepted) return;

    const QString suggested = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                                  .filePath(m_doc.cover.title + QStringLiteral(".pdf"));
    const QString outPath = QFileDialog::getSaveFileName(this, tr("Save Sketchbook PDF"), suggested, tr("PDF Document (*.pdf)"));
    if (outPath.isEmpty()) return;

    QString err;
    if (MCanvasSketchbookExport::exportToPdf(m_doc, outPath, optDlg.pdfOptions(), &err)) {
        MCanvasNotificationManager::instance()->notify(
            tr("PDF Exported"), tr("Saved to %1").arg(QFileInfo(outPath).fileName()), MCanvasNoticeKind::Success);
    } else {
        MCanvasNotificationManager::instance()->notify(tr("PDF Export Failed"), err, MCanvasNoticeKind::Warning);
    }
}

void MCanvasSketchbookWidget::onExportWeb()
{
    onSave();
    MCanvasSketchbookExportDialog optDlg(MCanvasSketchbookExportDialog::WebMode, m_doc, this);
    if (optDlg.exec() != QDialog::Accepted) return;

    const auto webOpts = optDlg.webOptions();
    QString outPath;
    if (webOpts.singleFileHtml) {
        const QString suggested = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                                      .filePath(m_doc.cover.title + QStringLiteral("_webbook.html"));
        outPath = QFileDialog::getSaveFileName(this, tr("Save Interactive Web Book"), suggested, tr("HTML Web Book (*.html)"));
    } else {
        outPath = QFileDialog::getExistingDirectory(this, tr("Choose Web Export Folder"));
        if (!outPath.isEmpty()) {
            outPath = QDir(outPath).filePath(m_doc.cover.title + QStringLiteral("_webbook"));
        }
    }
    if (outPath.isEmpty()) return;

    QString err;
    if (MCanvasSketchbookExport::exportToWeb(m_doc, outPath, webOpts, &err)) {
        const QString launchFile = webOpts.singleFileHtml ? outPath : QDir(outPath).filePath(QStringLiteral("index.html"));
        MCanvasNotificationManager::instance()->notify(
            tr("Web Sketchbook Exported"),
            tr("Interactive flipbook saved to %1").arg(QFileInfo(launchFile).fileName()),
            MCanvasNoticeKind::Success);
        QDesktopServices::openUrl(QUrl::fromLocalFile(launchFile));
    } else {
        MCanvasNotificationManager::instance()->notify(tr("Web Export Failed"), err, MCanvasNoticeKind::Warning);
    }
}

void MCanvasSketchbookWidget::onExportAnimatic()
{
    onSave();
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Export Storyboard Animatic (MP4)"));
    dlg.setMinimumWidth(440);
    auto *lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(20, 16, 20, 18);
    lay->setSpacing(12);

    auto *hint = new QLabel(tr("Turn your Sketchbook pages into a timed MP4 Storyboard Animatic with smooth crossfades and optional voice/music track."), &dlg);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 12px; background: transparent;"));
    lay->addWidget(hint);

    auto *resCombo = new QComboBox(&dlg);
    resCombo->addItem(tr("16:9 HD Landscape (1920×1080)"), QSize(1920, 1080));
    resCombo->addItem(tr("9:16 Vertical Reels/Shorts (1080×1920)"), QSize(1080, 1920));
    resCombo->addItem(tr("1:1 Square (1080×1080)"), QSize(1080, 1080));
    lay->addWidget(resCombo);

    auto *durRow = new QHBoxLayout();
    durRow->addWidget(new QLabel(tr("Seconds per Page:"), &dlg));
    auto *durSpin = new QDoubleSpinBox(&dlg);
    durSpin->setRange(0.5, 15.0);
    durSpin->setSingleStep(0.5);
    durSpin->setValue(2.5);
    durSpin->setSuffix(tr(" sec"));
    durRow->addWidget(durSpin, 1);
    lay->addLayout(durRow);

    auto *xfadeCheck = new QCheckBox(tr("Smooth Crossfade Transitions (0.4s)"), &dlg);
    xfadeCheck->setChecked(true);
    lay->addWidget(xfadeCheck);

    auto *coverCheck = new QCheckBox(tr("Include Front Cover Title Card"), &dlg);
    coverCheck->setChecked(true);
    lay->addWidget(coverCheck);

    auto *audRow = new QHBoxLayout();
    auto *audEdit = new QLineEdit(&dlg);
    audEdit->setPlaceholderText(tr("Optional audio / dialogue track (.mp3, .wav, .ogg)…"));
    auto *audBrowse = new QPushButton(tr("Audio…"), &dlg);
    audBrowse->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(audBrowse, &QPushButton::clicked, &dlg, [&]() {
        const QString p = QFileDialog::getOpenFileName(&dlg, tr("Select Audio Track"), QString(), tr("Audio (*.mp3 *.wav *.ogg *.m4a *.flac)"));
        if (!p.isEmpty()) audEdit->setText(p);
    });
    audRow->addWidget(audEdit, 1);
    audRow->addWidget(audBrowse);
    lay->addLayout(audRow);

    auto *btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    auto *cancelBtn = new QPushButton(tr("Cancel"), &dlg);
    cancelBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    auto *goBtn = new QPushButton(tr("Export Animatic MP4…"), &dlg);
    goBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(goBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(goBtn);
    lay->addLayout(btnRow);

    if (dlg.exec() != QDialog::Accepted) return;

    const QString suggested = QDir(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation))
                                  .filePath(m_doc.cover.title + QStringLiteral("_Animatic.mp4"));
    const QString outPath = QFileDialog::getSaveFileName(this, tr("Save Storyboard Animatic"), suggested, tr("MP4 Video (*.mp4)"));
    if (outPath.isEmpty()) return;

    MCanvasSketchbookExport::AnimaticExportOptions opts;
    opts.resolution = resCombo->currentData().toSize();
    opts.secondsPerPage = durSpin->value();
    opts.crossfade = xfadeCheck->isChecked();
    opts.includeCover = coverCheck->isChecked();
    opts.audioFilePath = audEdit->text().trimmed();

    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString err;
    const bool ok = MCanvasSketchbookExport::exportToAnimatic(m_doc, outPath, opts, &err);
    QApplication::restoreOverrideCursor();

    if (ok) {
        MCanvasNotificationManager::instance()->notify(
            tr("Storyboard Animatic Ready!"), tr("Saved %1").arg(QFileInfo(outPath).fileName()), MCanvasNoticeKind::Success);
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(outPath).absolutePath()));
    } else {
        MCanvasNotificationManager::instance()->notify(tr("Animatic Export Failed"), err, MCanvasNoticeKind::Warning);
    }
}

void MCanvasSketchbookWidget::onSelectionChanged(int pageIndex, const QString &itemId)
{
    m_selPageIndex = pageIndex;
    m_selItemId = itemId;

    if (m_previewMode || pageIndex < 0 || pageIndex >= m_doc.pages.size() || itemId.isEmpty()) {
        m_itemBar->hide();
        return;
    }

    for (const MCanvasSketchbookItem &it : m_doc.pages[pageIndex].items) {
        if (it.id == itemId) {
            if (m_frameBtn) {
                m_frameBtn->setVisible(it.kind != MCanvasBookMediaKind::TextNote);
                m_frameBtn->setText(it.frameStyle == MCanvasItemFrameStyle::None
                    ? tr("Frame ▾")
                    : MCanvasSketchbookStore::frameStyleLabel(it.frameStyle) + QStringLiteral(" ▾"));
            }
            m_multiplyBtn->blockSignals(true);
            m_multiplyBtn->setChecked(it.multiplyBlend);
            m_multiplyBtn->setVisible(it.kind != MCanvasBookMediaKind::TextNote);
            m_multiplyBtn->blockSignals(false);

            m_itemOpacitySlider->blockSignals(true);
            m_itemOpacitySlider->setValue(qRound(it.opacity * 100.0));
            m_itemOpacitySlider->blockSignals(false);

            const bool isAnim = (it.kind == MCanvasBookMediaKind::Gif ||
                                 (it.kind == MCanvasBookMediaKind::Video && !it.previewRelPath.isEmpty()));
            m_playPauseBtn->setVisible(isAnim);
            if (isAnim) {
                m_playPauseBtn->setText(m_stage->isSelectedMoviePlaying() ? tr("Pause") : tr("Play"));
            }

            // Update 1-click "⇄ Other Page" button when in a Two-Page Spread with a valid partner page
            int pa = -1, pb = -1;
            m_stage->currentSpreadSlots(&pa, &pb);
            const bool hasPartner = (m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread &&
                                     pa >= 0 && pb >= 0 && (pageIndex == pa || pageIndex == pb));
            if (m_otherPageBtn) {
                m_otherPageBtn->setVisible(hasPartner);
                if (hasPartner) {
                    const bool onSlotA = (pageIndex == pa);
                    if (m_doc.isVerticalFlip()) {
                        m_otherPageBtn->setText(onSlotA ? tr("⇄ Bottom Page") : tr("⇄ Top Page"));
                    } else {
                        m_otherPageBtn->setText(onSlotA ? tr("⇄ Right Page") : tr("⇄ Left Page"));
                    }
                }
            }
            if (m_movePageBtn) {
                m_movePageBtn->setVisible(m_doc.pages.size() > 1);
            }

            m_itemBar->adjustSize();
            m_itemBar->move(qMax(12, (m_stage->width() - m_itemBar->width()) / 2), 10);
            m_itemBar->show();
            m_itemBar->raise();
            return;
        }
    }
    m_itemBar->hide();
}

void MCanvasSketchbookWidget::onViewIndexChanged()
{
    updateTopAndBottomBars();
}

void MCanvasSketchbookWidget::onActivePageChanged()
{
    updateTopAndBottomBars();
}

void MCanvasSketchbookWidget::onMoveSelectedToOtherSpreadPage()
{
    if (!m_stage || m_selPageIndex < 0 || m_selItemId.isEmpty()) return;
    int pa = -1, pb = -1;
    m_stage->currentSpreadSlots(&pa, &pb);
    int target = -1;
    if (m_selPageIndex == pa && pb >= 0) target = pb;
    else if (m_selPageIndex == pb && pa >= 0) target = pa;
    if (target >= 0) {
        moveSelectedItemToPage(target);
    }
}

void MCanvasSketchbookWidget::onMoveSelectedToAnyPage()
{
    if (!m_stage || m_selPageIndex < 0 || m_selItemId.isEmpty()) return;
    QMenu menu(this);
    for (int i = 0; i < m_doc.pages.size(); ++i) {
        const int cnt = m_doc.pages[i].items.size();
        QString label = tr("Page %1").arg(i + 1);
        if (i == m_selPageIndex) {
            label += tr("  (Current)");
        } else if (cnt > 0) {
            label += tr("  (%1 %2)").arg(cnt).arg(cnt == 1 ? tr("item") : tr("items"));
        }
        QAction *act = menu.addAction(label);
        if (i == m_selPageIndex) {
            act->setEnabled(false);
        } else {
            connect(act, &QAction::triggered, this, [this, i]() { moveSelectedItemToPage(i); });
        }
    }
    menu.addSeparator();
    QAction *newPgAct = menu.addAction(tr("+ Move to New Page at End"));
    connect(newPgAct, &QAction::triggered, this, [this]() {
        const int targetIdx = m_doc.pages.size();
        const int addCount = (m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread) ? 2 : 1;
        for (int k = 0; k < addCount; ++k) {
            MCanvasSketchbookPage pg;
            pg.id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
            pg.customBgColor = m_doc.paperColor;
            m_doc.pages.append(pg);
        }
        moveSelectedItemToPage(targetIdx);
    });

    if (m_movePageBtn) {
        menu.exec(m_movePageBtn->mapToGlobal(QPoint(0, m_movePageBtn->height() + 4)));
    } else {
        menu.exec(QCursor::pos());
    }
}

void MCanvasSketchbookWidget::moveSelectedItemToPage(int targetPageIndex)
{
    if (!m_stage || m_selPageIndex < 0 || m_selItemId.isEmpty()) return;
    if (targetPageIndex < 0 || targetPageIndex >= m_doc.pages.size() || targetPageIndex == m_selPageIndex) return;

    auto &srcList = m_doc.pages[m_selPageIndex].items;
    MCanvasSketchbookItem moved;
    bool found = false;
    for (int i = 0; i < srcList.size(); ++i) {
        if (srcList[i].id == m_selItemId) {
            moved = srcList.takeAt(i);
            found = true;
            break;
        }
    }
    if (!found) return;

    // Keep item comfortably inside destination page bounds
    moved.x = qBound(0.02, moved.x, qMax(0.02, 0.96 - moved.w));
    moved.y = qBound(0.02, moved.y, qMax(0.02, 0.96 - moved.h));
    m_doc.pages[targetPageIndex].items.append(moved);

    markDirty();
    onSave();

    const int targetSpread = (m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread)
                                 ? (targetPageIndex / 2)
                                 : targetPageIndex;
    m_stage->jumpAndSelectItem(targetSpread, targetPageIndex, moved.id, true);
    updateTopAndBottomBars();
}

void MCanvasSketchbookWidget::onPaintActivePage()
{
    if (m_doc.pages.isEmpty()) return;
    if (m_stage->viewIndex() < 0 || m_stage->viewIndex() >= m_doc.spreadCount()) {
        m_stage->jumpToViewIndex(0, false);
    }
    onSave();
    const int pgIdx = qBound(0, activeEditPageIndex(), m_doc.pages.size() - 1);
    MCanvasSketchbookPage &pg = m_doc.pages[pgIdx];
    if (pg.id.isEmpty()) {
        pg.id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
    }
    if (pg.paintedKraRelPath.isEmpty()) {
        pg.paintedKraRelPath = QStringLiteral("assets/painted_page_%1.kra").arg(pg.id);
    }
    QDir(m_doc.bundleDir).mkpath(QStringLiteral("assets"));
    onSave();
    Q_EMIT requestPaintPageInStudio(m_doc, pgIdx);
}

void MCanvasSketchbookWidget::applyPaintedPageImage(int pageIndex,
                                                    const QString &kraRelPath,
                                                    const QImage &rendered,
                                                    const QString &animGifRelPath)
{
    if (pageIndex < 0 || pageIndex >= m_doc.pages.size() || rendered.isNull()) return;
    MCanvasSketchbookPage &pg = m_doc.pages[pageIndex];
    if (!kraRelPath.isEmpty()) {
        pg.paintedKraRelPath = kraRelPath;
    }
    QDir(m_doc.bundleDir).mkpath(QStringLiteral("assets"));
    const QString pngRel = QStringLiteral("assets/painted_page_%1.png").arg(pg.id);
    const QString pngAbs = m_doc.assetAbsolutePath(pngRel);
    rendered.save(pngAbs, "PNG");

    const QString paintedId = QStringLiteral("painted_%1").arg(pg.id);
    const bool hasLiveGif = !animGifRelPath.isEmpty() &&
                            QFileInfo::exists(m_doc.assetAbsolutePath(animGifRelPath)) &&
                            QFileInfo(m_doc.assetAbsolutePath(animGifRelPath)).size() > 0;
    if (!hasLiveGif) {
        QFile::remove(m_doc.assetAbsolutePath(QStringLiteral("assets/painted_page_%1.gif").arg(pg.id)));
    }

    // Static images & text notes are now live editable layers inside painted_page_<id>.kra
    // and composited cleanly into rendered PNG/GIF (preventing double-rendering), while live
    // animated GIFs & Videos remain active overlays on top of the painted artwork!
    QList<MCanvasSketchbookItem> keptAnimated;
    for (const MCanvasSketchbookItem &it : pg.items) {
        if (it.id == paintedId) continue;
        if (it.kind == MCanvasBookMediaKind::Gif || it.kind == MCanvasBookMediaKind::Video) {
            keptAnimated.append(it);
        } else {
            m_stage->invalidateItemCache(it.id);
        }
    }

    MCanvasSketchbookItem compositeItem;
    compositeItem.id = paintedId;
    if (hasLiveGif) {
        compositeItem.kind = MCanvasBookMediaKind::Gif;
        compositeItem.assetRelPath = animGifRelPath;
        compositeItem.posterRelPath = pngRel;
    } else {
        compositeItem.kind = MCanvasBookMediaKind::Image;
        compositeItem.assetRelPath = pngRel;
    }
    compositeItem.originalName = tr("Painted Page %1").arg(pageIndex + 1);
    compositeItem.x = 0.0;
    compositeItem.y = 0.0;
    compositeItem.w = 1.0;
    compositeItem.h = 1.0;
    compositeItem.rotation = 0.0;
    compositeItem.opacity = 1.0;
    compositeItem.multiplyBlend = false;

    pg.items.clear();
    pg.items.append(compositeItem);
    for (const MCanvasSketchbookItem &anim : keptAnimated) {
        pg.items.append(anim);
    }

    m_stage->invalidateItemCache(paintedId);
    markDirty();
    onSave();
    const int targetSpread = (m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread)
                                 ? (pageIndex / 2)
                                 : pageIndex;
    m_stage->jumpToViewIndex(targetSpread, false);
    m_stage->setActivePageIndex(pageIndex);
    m_stage->refreshAfterEdit();
    updateTopAndBottomBars();
}

void MCanvasSketchbookWidget::onSelectPaperTemplateMenu()
{
    if (m_doc.pages.isEmpty()) return;
    const int pgIdx = qBound(0, activeEditPageIndex(), m_doc.pages.size() - 1);
    const MCanvasPaperTemplate cur = m_doc.pages[pgIdx].paperTemplate;

    QMenu menu(this);
    const MCanvasPaperTemplate allTpls[] = {
        MCanvasPaperTemplate::Blank,
        MCanvasPaperTemplate::DotGrid,
        MCanvasPaperTemplate::SquareGrid,
        MCanvasPaperTemplate::Lined,
        MCanvasPaperTemplate::Isometric,
        MCanvasPaperTemplate::Storyboard2x2,
        MCanvasPaperTemplate::Comic3Panel
    };
    for (MCanvasPaperTemplate tpl : allTpls) {
        QAction *a = menu.addAction(MCanvasSketchbookStore::paperTemplateLabel(tpl));
        a->setCheckable(true);
        a->setChecked(tpl == cur);
        connect(a, &QAction::triggered, this, [this, pgIdx, tpl]() {
            m_doc.pages[pgIdx].paperTemplate = tpl;
            markDirty();
            onSave();
            m_stage->update();
            updateTopAndBottomBars();
        });
    }
    menu.addSeparator();
    QAction *applyAll = menu.addAction(tr("Apply Current Template to All Pages"));
    connect(applyAll, &QAction::triggered, this, [this, cur]() {
        for (MCanvasSketchbookPage &pg : m_doc.pages) {
            pg.paperTemplate = cur;
        }
        markDirty();
        onSave();
        m_stage->update();
    });

    if (m_paperTplBtn) {
        menu.exec(m_paperTplBtn->mapToGlobal(QPoint(0, -menu.sizeHint().height() - 4)));
    } else {
        menu.exec(QCursor::pos());
    }
}

void MCanvasSketchbookWidget::onSelectItemFrameMenu()
{
    if (m_selPageIndex < 0 || m_selPageIndex >= m_doc.pages.size() || m_selItemId.isEmpty()) return;
    MCanvasItemFrameStyle cur = MCanvasItemFrameStyle::None;
    for (const auto &it : m_doc.pages[m_selPageIndex].items) {
        if (it.id == m_selItemId) { cur = it.frameStyle; break; }
    }

    QMenu menu(this);
    const MCanvasItemFrameStyle allStyles[] = {
        MCanvasItemFrameStyle::None,
        MCanvasItemFrameStyle::WashiTop,
        MCanvasItemFrameStyle::WashiCorners,
        MCanvasItemFrameStyle::Polaroid,
        MCanvasItemFrameStyle::CleanBorder
    };
    for (MCanvasItemFrameStyle st : allStyles) {
        QAction *a = menu.addAction(MCanvasSketchbookStore::frameStyleLabel(st));
        a->setCheckable(true);
        a->setChecked(st == cur);
        connect(a, &QAction::triggered, this, [this, st]() {
            if (m_selPageIndex < 0 || m_selPageIndex >= m_doc.pages.size()) return;
            for (auto &it : m_doc.pages[m_selPageIndex].items) {
                if (it.id == m_selItemId) {
                    it.frameStyle = st;
                    markDirty();
                    onSave();
                    m_stage->update();
                    onSelectionChanged(m_selPageIndex, m_selItemId);
                    break;
                }
            }
        });
    }

    if (m_frameBtn) {
        menu.exec(m_frameBtn->mapToGlobal(QPoint(0, m_frameBtn->height() + 4)));
    } else {
        menu.exec(QCursor::pos());
    }
}

void MCanvasSketchbookWidget::updateTopAndBottomBars()
{
    if (m_titleLabel) {
        m_titleLabel->setText(m_doc.cover.title);
    }

    const int vIdx = m_stage ? m_stage->viewIndex() : 0;
    const int totalS = m_doc.spreadCount();
    if (m_pageIndicator) {
        if (vIdx == -1) {
            m_pageIndicator->setText(tr("Front Cover"));
        } else if (vIdx >= totalS) {
            m_pageIndicator->setText(tr("Back Cover"));
        } else if (m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread) {
            m_pageIndicator->setText(tr("Spread %1 / %2").arg(vIdx + 1).arg(totalS));
        } else {
            m_pageIndicator->setText(tr("Page %1 / %2").arg(vIdx + 1).arg(totalS));
        }
    }
    if (m_prevBtn) m_prevBtn->setEnabled(vIdx > -1);
    if (m_nextBtn) m_nextBtn->setEnabled(vIdx < totalS);

    // Sync explicit Left/Right (or Top/Bottom) active page target pills
    if (m_targetPageWrap && m_stage) {
        int pa = -1, pb = -1;
        m_stage->currentSpreadSlots(&pa, &pb);
        const bool showSplit = (!m_previewMode &&
                                m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread &&
                                vIdx >= 0 && vIdx < totalS && pa >= 0 && pb >= 0);
        m_targetPageWrap->setVisible(showSplit);
        if (showSplit) {
            const bool vert = m_doc.isVerticalFlip();
            const int activePg = m_stage->primaryActivePageIndex();
            m_targetPageABtn->setText(vert ? tr("Top · P%1").arg(pa + 1) : tr("Left · P%1").arg(pa + 1));
            m_targetPageBBtn->setText(vert ? tr("Bottom · P%1").arg(pb + 1) : tr("Right · P%1").arg(pb + 1));
            m_targetPageABtn->setChecked(activePg == pa);
            m_targetPageBBtn->setChecked(activePg == pb);
        }
    }

    if (m_voiceNoteBtn && !m_doc.pages.isEmpty()) {
        const int curPg = qBound(0, activeEditPageIndex(), m_doc.pages.size() - 1);
        const bool hasAudio = !m_doc.pages[curPg].audioRelPath.isEmpty();
        m_voiceNoteBtn->setText(hasAudio ? tr("▶ ♪ Voice") : tr("♪ Voice"));
    }

    if (m_centerStack->currentIndex() == 0) {
        m_coverModeBtn->setChecked(vIdx == -1 || vIdx >= totalS);
        m_bookModeBtn->setChecked(vIdx >= 0 && vIdx < totalS);
        m_overviewModeBtn->setChecked(false);
    }

    if (m_bottomPill && m_stage && !m_presentationMode) {
        m_bottomPill->adjustSize();
        m_bottomPill->move(qMax(12, (m_stage->width() - m_bottomPill->width()) / 2),
                           qMax(12, m_stage->height() - m_bottomPill->height() - 16));
        m_bottomPill->show();
        m_bottomPill->raise();
    }
    if (m_presentBar && m_stage && m_presentationMode) {
        m_presentBar->adjustSize();
        m_presentBar->move(qMax(12, (m_stage->width() - m_presentBar->width()) / 2),
                           qMax(12, m_stage->height() - m_presentBar->height() - 16));
        m_presentBar->show();
        m_presentBar->raise();
    }
}

void MCanvasSketchbookWidget::rebuildOverviewGrid()
{
    while (QLayoutItem *li = m_overviewGrid->takeAt(0)) {
        if (li->widget()) li->widget()->deleteLater();
        delete li;
    }

    // Resolve images once for thumbnail rendering
    QHash<QString, QImage> imgs;
    for (const MCanvasSketchbookPage &pg : m_doc.pages) {
        for (const MCanvasSketchbookItem &it : pg.items) {
            if (it.kind == MCanvasBookMediaKind::TextNote) continue;
            const QString p = !it.posterRelPath.isEmpty()
                                  ? m_doc.assetAbsolutePath(it.posterRelPath)
                                  : m_doc.assetAbsolutePath(it.assetRelPath);
            QImage im = MCanvasSketchbookStore::loadArtworkOrImageFile(p);
            if (!im.isNull()) imgs.insert(it.id, im.scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }

    const int cols = qMax(2, qMin(5, width() / 220));
    for (int i = 0; i < m_doc.pages.size(); ++i) {
        auto *card = new QFrame(m_overviewContainer);
        card->setObjectName(QStringLiteral("mcanvasCard"));
        auto *cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(10, 10, 10, 10);
        cLay->setSpacing(6);

        // Render miniature page preview
        const qreal aspect = qBound(0.6, qreal(m_doc.pageWidthPx) / qMax(1, m_doc.pageHeightPx), 1.5);
        const int tw = 164;
        const int th = qBound(100, qRound(tw / aspect), 220);
        QPixmap pm(tw, th);
        pm.fill(Qt::transparent);
        {
            QPainter pp(&pm);
            MCanvasSketchbookRender::paintPage(pp, QRectF(0, 0, tw, th), m_doc, i, imgs,
                                               MCanvasSketchbookRender::SpineNone, true, true);
        }

        auto *thumbBtn = new QToolButton(card);
        thumbBtn->setIcon(QIcon(pm));
        thumbBtn->setIconSize(QSize(tw, th));
        thumbBtn->setFixedSize(tw + 6, th + 6);
        thumbBtn->setStyleSheet(QStringLiteral("QToolButton { background:transparent; border:none; }"));
        thumbBtn->setCursor(Qt::PointingHandCursor);
        connect(thumbBtn, &QToolButton::clicked, this, [this, i]() {
            const int targetSpread = (m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread) ? (i / 2) : i;
            m_centerStack->setCurrentIndex(0);
            m_stage->jumpToViewIndex(targetSpread, false);
            m_stage->setActivePageIndex(i);
        });
        cLay->addWidget(thumbBtn, 0, Qt::AlignCenter);

        auto *ctrlRow = new QHBoxLayout();
        ctrlRow->setSpacing(4);
        auto *pgLbl = new QLabel(tr("Page %1").arg(i + 1), card);
        pgLbl->setStyleSheet(QStringLiteral("color:#F2F2F7; font-size:12px; font-weight:600; background:transparent; border:none;"));
        ctrlRow->addWidget(pgLbl);
        ctrlRow->addStretch(1);

        auto *mvLeft = new QToolButton(card);
        mvLeft->setText(QStringLiteral("←"));
        mvLeft->setEnabled(i > 0);
        mvLeft->setToolTip(tr("Move page earlier"));
        connect(mvLeft, &QToolButton::clicked, this, [this, i]() {
            m_doc.pages.swapItemsAt(i, i - 1);
            markDirty(); onSave(); m_stage->refreshAfterEdit(); rebuildOverviewGrid();
        });
        ctrlRow->addWidget(mvLeft);

        auto *mvRight = new QToolButton(card);
        mvRight->setText(QStringLiteral("→"));
        mvRight->setEnabled(i + 1 < m_doc.pages.size());
        mvRight->setToolTip(tr("Move page later"));
        connect(mvRight, &QToolButton::clicked, this, [this, i]() {
            m_doc.pages.swapItemsAt(i, i + 1);
            markDirty(); onSave(); m_stage->refreshAfterEdit(); rebuildOverviewGrid();
        });
        ctrlRow->addWidget(mvRight);

        auto *delBtn = new QToolButton(card);
        delBtn->setText(QStringLiteral("✕"));
        delBtn->setEnabled(m_doc.pages.size() > 1);
        delBtn->setToolTip(tr("Delete page"));
        connect(delBtn, &QToolButton::clicked, this, [this, i]() {
            if (m_doc.pages.size() <= 1) return;
            m_doc.pages.removeAt(i);
            markDirty(); onSave(); m_stage->refreshAfterEdit(); rebuildOverviewGrid();
        });
        ctrlRow->addWidget(delBtn);

        cLay->addLayout(ctrlRow);
        m_overviewGrid->addWidget(card, i / cols, i % cols);
    }
}

void MCanvasSketchbookWidget::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && m_presentationMode) {
        if (m_presentBtn) m_presentBtn->setChecked(false);
        else onTogglePresentationMode(false);
        return;
    }
    if (m_centerStack->currentIndex() == 0 && m_stage) {
        const bool reverse = (m_doc.flipDir == MCanvasBookFlipDir::LeftToRight ||
                              m_doc.flipDir == MCanvasBookFlipDir::TopToBottom);
        if (event->key() == Qt::Key_Right || event->key() == Qt::Key_Down || event->key() == Qt::Key_PageDown) {
            reverse ? m_stage->stepBackward() : m_stage->stepForward();
            return;
        }
        if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Up || event->key() == Qt::Key_PageUp) {
            reverse ? m_stage->stepForward() : m_stage->stepBackward();
            return;
        }
        if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
            if (!m_previewMode && m_selPageIndex >= 0 && !m_selItemId.isEmpty() && m_selPageIndex < m_doc.pages.size()) {
                auto &list = m_doc.pages[m_selPageIndex].items;
                for (int i = 0; i < list.size(); ++i) {
                    if (list[i].id == m_selItemId) {
                        const QString id = list[i].id;
                        list.removeAt(i);
                        m_stage->invalidateItemCache(id);
                        m_stage->setSelectedItem(-1, QString());
                        markDirty();
                        return;
                    }
                }
            }
        }
        if (event->key() == Qt::Key_Escape && m_previewMode) {
            m_previewBtn->setChecked(false);
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

bool MCanvasSketchbookWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_stage && event->type() == QEvent::Resize) {
        updateTopAndBottomBars();
        if (m_itemBar->isVisible()) {
            m_itemBar->move(qMax(12, (m_stage->width() - m_itemBar->width()) / 2), 10);
        }
    }
#ifndef Q_OS_ANDROID
    if (watched == m_headerBar && m_mainWindow) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            if (m_mainWindow->isMaximized()) m_mainWindow->showNormal();
            else m_mainWindow->showMaximized();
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
#endif
    return QWidget::eventFilter(watched, event);
}

#include "MCanvasSketchbookWidget.moc"
#include "moc_MCanvasSketchbookWidget.cpp"
