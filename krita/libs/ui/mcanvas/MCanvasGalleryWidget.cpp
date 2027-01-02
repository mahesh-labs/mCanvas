/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasGalleryWidget.h"

#include "MCanvasNotifications.h"
#include "MCanvasSketchbookDialogs.h"
#include "MCanvasSketchbookExport.h"
#include "MCanvasTheme.h"

#include "KisDocument.h"
#include "KisMainWindow.h"
#include "KisPart.h"
#include "kis_config.h"
#include "kis_icon_utils.h"
#include "utils/KisRecentDocumentsModelWrapper.h"
#include "utils/KisRecentFileIconCache.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <KoColor.h>
#include <KoColorSpaceRegistry.h>

#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>

namespace {

enum GalleryItemRoles {
    RoleIsSketchbook = Qt::UserRole + 101,
    RoleFilePath     = Qt::UserRole + 102,
    RoleBookIndex    = Qt::UserRole + 103,
    RoleItemTag      = Qt::UserRole + 104,
    RoleModTimeMs    = Qt::UserRole + 105
};

QColor colorForCollectionTag(const QString &tag)
{
    if (tag == QLatin1String("Client Work")) return QColor("#3B82F6");
    if (tag == QLatin1String("Studies"))     return QColor("#10B981");
    if (tag == QLatin1String("Animations"))  return QColor("#F59E0B");
    if (tag == QLatin1String("Personal"))    return QColor("#EC4899");
    return QColor("#7C5CFF");
}

class GalleryCardDelegate : public QStyledItemDelegate
{
public:
    GalleryCardDelegate(const QList<MCanvasSketchbookSummary> *books,
                        const QHash<QString, QImage> *coverCache,
                        const QPersistentModelIndex *hoveredMenuIndex,
                        QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
        , m_books(books)
        , m_coverCache(coverCache)
        , m_hoveredMenuIndex(hoveredMenuIndex)
    {
    }

    static QRect menuButtonRect(const QRect &itemRect)
    {
        const QRect card = itemRect.adjusted(8, 8, -8, -8);
        return QRect(card.right() - 36, card.bottom() - 38, 28, 28);
    }

    static QRect menuButtonHitRect(const QRect &itemRect)
    {
        return menuButtonRect(itemRect).adjusted(-6, -6, 6, 6);
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(232, 218);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRectF cardRect = QRectF(option.rect).adjusted(8, 8, -8, -8);
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool selected = option.state & QStyle::State_Selected;
        const bool isBook = index.data(RoleIsSketchbook).toBool();

        const QColor accent = MCanvasTheme::loadConfig().accentColor;

        // Card container
        QPainterPath cardPath;
        cardPath.addRoundedRect(cardRect, 14.0, 14.0);
        painter->fillPath(cardPath, hovered ? QColor("#22222C") : QColor("#181820"));
        QColor borderColor = selected ? accent
                                      : (hovered ? QColor(255, 255, 255, 52) : QColor(255, 255, 255, 20));
        painter->setPen(QPen(borderColor, selected ? 1.8 : 1.0));
        painter->drawPath(cardPath);

        // Thumbnail preview area
        const QRectF thumbRect(cardRect.left() + 10, cardRect.top() + 10,
                               cardRect.width() - 20, cardRect.height() - 58);
        QPainterPath thumbPath;
        thumbPath.addRoundedRect(thumbRect, 10.0, 10.0);
        painter->fillPath(thumbPath, QColor("#111116"));

        if (isBook && m_books) {
            const int bIdx = index.data(RoleBookIndex).toInt();
            if (bIdx >= 0 && bIdx < m_books->size()) {
                const MCanvasSketchbookSummary &sum = m_books->at(bIdx);
                const QImage covImg = m_coverCache ? m_coverCache->value(sum.bundleDir) : QImage();
                painter->save();
                painter->setClipPath(thumbPath);
                MCanvasSketchbookRender::paintClosedBookThumbnail(*painter, thumbRect, sum, covImg, hovered);
                painter->restore();
            }
        } else {
            const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            if (!icon.isNull()) {
                const QPixmap pm = icon.pixmap(thumbRect.size().toSize() * 2);
                if (!pm.isNull()) {
                    QPixmap scaled = pm.scaled(thumbRect.size().toSize(),
                                               Qt::KeepAspectRatio,
                                               Qt::SmoothTransformation);
                    const QPointF drawPos(
                        thumbRect.center().x() - scaled.width() / 2.0,
                        thumbRect.center().y() - scaled.height() / 2.0);
                    painter->save();
                    painter->setClipPath(thumbPath);
                    painter->drawPixmap(drawPos, scaled);
                    painter->restore();
                }
            }
        }

        // Optional Collection / Tag badge in top-left of thumbnail
        const QString itemTag = index.data(RoleItemTag).toString();
        if (!itemTag.isEmpty()) {
            QFont tagF = option.font;
            tagF.setPixelSize(9);
            tagF.setWeight(QFont::Bold);
            painter->setFont(tagF);
            const int tw = painter->fontMetrics().horizontalAdvance(itemTag);
            const QRectF tr(thumbRect.left() + 6.0, thumbRect.top() + 6.0, tw + 12.0, 17.0);
            painter->setPen(Qt::NoPen);
            painter->setBrush(colorForCollectionTag(itemTag));
            painter->drawRoundedRect(tr, 8.5, 8.5);
            painter->setPen(QColor("#FFFFFF"));
            painter->drawText(tr, Qt::AlignCenter, itemTag);
        }

        // Title (leave room on right for touch-friendly "..." menu button)
        const QString title = index.data(Qt::DisplayRole).toString();
        const QString fullPath = index.data(RoleFilePath).toString();
        const QString displayTitle = title.isEmpty() ? QFileInfo(fullPath).fileName() : title;

        QFont titleFont = option.font;
        titleFont.setPixelSize(13);
        titleFont.setWeight(QFont::DemiBold);
        painter->setFont(titleFont);
        painter->setPen(QColor("#F2F2F7"));

        const QRectF textRect(cardRect.left() + 12, thumbRect.bottom() + 8,
                              cardRect.width() - 54, 20);
        const QString elided = painter->fontMetrics().elidedText(
            displayTitle, Qt::ElideRight, int(textRect.width()));
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);

        // Subtitle (for sketchbooks: page count + spread mode; for artworks: folder name)
        QString subText;
        if (isBook && m_books) {
            const int bIdx = index.data(RoleBookIndex).toInt();
            if (bIdx >= 0 && bIdx < m_books->size()) {
                const MCanvasSketchbookSummary &sum = m_books->at(bIdx);
                const QString layStr = (sum.layoutMode == MCanvasBookLayoutMode::TwoPageSpread)
                                           ? QStringLiteral("Spread") : QStringLiteral("Single");
                subText = QStringLiteral("Sketchbook · %1 pages · %2").arg(sum.pageCount).arg(layStr);
            }
        } else {
            subText = QFileInfo(fullPath).dir().dirName();
        }

        if (!subText.isEmpty()) {
            QFont subFont = option.font;
            subFont.setPixelSize(11);
            painter->setFont(subFont);
            painter->setPen(isBook ? accent.lighter(135) : QColor("#8E8E93"));
            const QRectF subRect(cardRect.left() + 12, textRect.bottom(),
                                 cardRect.width() - 54, 16);
            painter->drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter,
                              painter->fontMetrics().elidedText(subText, Qt::ElideRight, int(subRect.width())));
        }

        // Touch-friendly "..." menu button in bottom-right corner of every card
        const QRectF btnRect = menuButtonRect(option.rect);
        const bool menuHovered = m_hoveredMenuIndex && m_hoveredMenuIndex->isValid() && (*m_hoveredMenuIndex == index);
        QPainterPath btnPath;
        btnPath.addRoundedRect(btnRect, 8.0, 8.0);
        painter->fillPath(btnPath, menuHovered ? QColor(255, 255, 255, 36)
                                               : (hovered ? QColor(255, 255, 255, 18) : QColor(255, 255, 255, 10)));
        painter->setPen(QPen(menuHovered ? QColor(255, 255, 255, 85) : QColor(255, 255, 255, 26), 1.0));
        painter->drawPath(btnPath);

        // Crisp 3 horizontal dots (works identically across all OS fonts & Android)
        painter->setPen(Qt::NoPen);
        painter->setBrush(menuHovered ? QColor("#FFFFFF") : QColor("#D1D1D6"));
        const qreal cy = btnRect.center().y();
        const qreal cx = btnRect.center().x();
        const qreal dotR = 1.65;
        painter->drawEllipse(QPointF(cx - 5.5, cy), dotR, dotR);
        painter->drawEllipse(QPointF(cx,       cy), dotR, dotR);
        painter->drawEllipse(QPointF(cx + 5.5, cy), dotR, dotR);

        painter->restore();
    }

private:
    const QList<MCanvasSketchbookSummary> *m_books {nullptr};
    const QHash<QString, QImage> *m_coverCache {nullptr};
    const QPersistentModelIndex *m_hoveredMenuIndex {nullptr};
};

} // namespace

MCanvasGalleryWidget::MCanvasGalleryWidget(KisMainWindow *mainWindow, QWidget *parent)
    : QWidget(parent)
    , m_mainWindow(mainWindow)
{
    setObjectName(QStringLiteral("mcanvasGallery"));
    setAcceptDrops(true);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(28, 24, 28, 20);
    root->setSpacing(18);

    // ===== Draggable Custom Header Bar with Window Controls =====
    m_headerBar = new QWidget(this);
    m_headerBar->installEventFilter(this);
    auto *header = new QHBoxLayout(m_headerBar);
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);

    auto *brandBox = new QHBoxLayout();
    brandBox->setSpacing(10);

    auto *logoLabel = new QLabel(m_headerBar);
    QIcon brandIcon(QStringLiteral(":/krita-branding.svgz"));
    if (brandIcon.isNull()) {
        brandIcon = KisIconUtils::loadIcon(QStringLiteral("krita-branding"));
    }
    if (!brandIcon.isNull()) {
        logoLabel->setPixmap(brandIcon.pixmap(34, 34));
    }
    logoLabel->setStyleSheet(QStringLiteral("background: transparent;"));
    brandBox->addWidget(logoLabel);

    auto *titleLabel = new QLabel(QStringLiteral("mCanvas"), m_headerBar);
    titleLabel->setStyleSheet(QStringLiteral(
        "color: #FFFFFF; font-size: 22px; font-weight: 700; letter-spacing: -0.4px; background: transparent;"));
    brandBox->addWidget(titleLabel);

    header->addLayout(brandBox);
    header->addStretch(1);

    m_resumeBtn = new QPushButton(tr("Resume Canvas →"), m_headerBar);
    m_resumeBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    m_resumeBtn->setVisible(false);
    connect(m_resumeBtn, &QPushButton::clicked, this, [this]() {
        if (m_mainWindow && m_mainWindow->viewCount() > 0) {
            m_mainWindow->showWelcomeScreen(false);
        }
    });
    header->addWidget(m_resumeBtn);

    auto *classicBtn = new QPushButton(tr("Classic UI"), m_headerBar);
    classicBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    classicBtn->setToolTip(tr("Switch back to classic Krita desktop layout"));
    connect(classicBtn, &QPushButton::clicked, this, &MCanvasGalleryWidget::requestSwitchToClassicUI);
    header->addWidget(classicBtn);

    auto *openBtn = new QPushButton(tr("Open"), m_headerBar);
    openBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(openBtn, &QPushButton::clicked, this, [this]() {
        if (m_mainWindow) {
            m_mainWindow->slotFileOpen(false);
        }
    });
    header->addWidget(openBtn);

    auto *newBookBtn = new QPushButton(tr("+ New Sketchbook"), m_headerBar);
    newBookBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    newBookBtn->setToolTip(tr("Create a multi-page interactive sketchbook with custom cover, 3D flips, PDF & Web export"));
    connect(newBookBtn, &QPushButton::clicked, this, &MCanvasGalleryWidget::onNewSketchbookClicked);
    header->addWidget(newBookBtn);

    auto *newBtn = new QPushButton(tr("+ New Canvas"), m_headerBar);
    newBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(newBtn, &QPushButton::clicked, this, [this]() {
        if (m_mainWindow) {
            m_mainWindow->slotFileNew();
        }
    });
    header->addWidget(newBtn);

#ifndef Q_OS_ANDROID
    auto *sep = new QFrame(m_headerBar);
    sep->setFixedSize(1, 22);
    sep->setStyleSheet(QStringLiteral("background-color: rgba(255,255,255,28); border: none;"));
    header->addSpacing(4);
    header->addWidget(sep);
    header->addSpacing(2);

    auto *minBtn = new QToolButton(m_headerBar);
    minBtn->setObjectName(QStringLiteral("mcanvasWinBtn"));
    minBtn->setText(QStringLiteral("─"));
    minBtn->setToolTip(tr("Minimize"));
    connect(minBtn, &QToolButton::clicked, this, [this]() {
        if (m_mainWindow) m_mainWindow->showMinimized();
    });

    auto *maxBtn = new QToolButton(m_headerBar);
    maxBtn->setObjectName(QStringLiteral("mcanvasWinBtn"));
    maxBtn->setText(QStringLiteral("□"));
    maxBtn->setToolTip(tr("Maximize / Restore"));
    connect(maxBtn, &QToolButton::clicked, this, [this]() {
        if (!m_mainWindow) return;
        if (m_mainWindow->isMaximized()) m_mainWindow->showNormal();
        else m_mainWindow->showMaximized();
    });

    auto *closeBtn = new QToolButton(m_headerBar);
    closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
    closeBtn->setText(QStringLiteral("✕"));
    closeBtn->setToolTip(tr("Close mCanvas"));
    connect(closeBtn, &QToolButton::clicked, this, [this]() {
        if (m_mainWindow) m_mainWindow->close();
    });

    header->addWidget(minBtn);
    header->addWidget(maxBtn);
    header->addWidget(closeBtn);
#endif

    root->addWidget(m_headerBar);

    // ===== Quick-Start Canvas Presets Strip =====
    auto *presetsTitle = new QLabel(tr("QUICK START CANVAS"), this);
    presetsTitle->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 11px; font-weight: 700; letter-spacing: 1px; background: transparent;"));
    root->addWidget(presetsTitle);

    auto *presetScroll = new QScrollArea(this);
    presetScroll->setFrameShape(QFrame::NoFrame);
    presetScroll->setWidgetResizable(true);
    presetScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    presetScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    presetScroll->setFixedHeight(52);
    presetScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));

    auto *presetContainer = new QWidget(presetScroll);
    auto *presetRow = new QHBoxLayout(presetContainer);
    presetRow->setContentsMargins(0, 2, 0, 2);
    presetRow->setSpacing(10);

    struct CanvasPreset { QString label; int w; int h; double dpi; };
    const QSize screenSz = screen() ? screen()->geometry().size() : QSize(1920, 1080);
    const QList<CanvasPreset> presets = {
        {tr("Screen (%1×%2)").arg(screenSz.width()).arg(screenSz.height()), screenSz.width(), screenSz.height(), 150.0},
        {tr("Square 2048"), 2048, 2048, 300.0},
        {tr("HD 1920×1080"), 1920, 1080, 150.0},
        {tr("4K 3840×2160"), 3840, 2160, 150.0},
        {tr("Portrait 4:5"), 1600, 2000, 300.0},
        {tr("A4 Print 300 DPI"), 2480, 3508, 300.0},
    };

    for (const CanvasPreset &cp : presets) {
        auto *chip = new QPushButton(cp.label, presetContainer);
        chip->setObjectName(QStringLiteral("mcanvasChipBtn"));
        connect(chip, &QPushButton::clicked, this, [this, cp]() {
            createPresetCanvas(cp.label, cp.w, cp.h, cp.dpi);
        });
        presetRow->addWidget(chip);
    }

    auto *customChip = new QPushButton(tr("Custom Size…"), presetContainer);
    customChip->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(customChip, &QPushButton::clicked, this, [this]() {
        if (m_mainWindow) {
            m_mainWindow->slotFileNew();
        }
    });
    presetRow->addWidget(customChip);
    presetRow->addStretch(1);

    presetScroll->setWidget(presetContainer);
    root->addWidget(presetScroll);

    // ===== Library Header (Sketchbooks & Recent Artworks + Search + Tags + Sort + Filter Pills) =====
    auto *libHeaderRow = new QHBoxLayout();
    libHeaderRow->setContentsMargins(0, 0, 0, 0);
    libHeaderRow->setSpacing(8);

    auto *recentsTitle = new QLabel(tr("SKETCHBOOKS & RECENT ARTWORKS"), this);
    recentsTitle->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 11px; font-weight: 700; letter-spacing: 1px; background: transparent;"));
    libHeaderRow->addWidget(recentsTitle);

    m_syncBadge = new QLabel(this);
    m_syncBadge->setStyleSheet(QStringLiteral(
        "background: rgba(34,197,94,32); color: #86EFAC; border: 1px solid rgba(34,197,94,75); "
        "border-radius: 9px; padding: 2px 8px; font-size: 10px; font-weight: 700;"));
    m_syncBadge->hide();
    libHeaderRow->addWidget(m_syncBadge);

    libHeaderRow->addStretch(1);

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Search library…"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFixedWidth(185);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &q) {
        m_searchQuery = q.trimmed();
        rebuildUnifiedModel();
    });
    libHeaderRow->addWidget(m_searchEdit);

    m_tagFilterCombo = new QComboBox(this);
    m_tagFilterCombo->addItem(tr("All Collections"), QString());
    m_tagFilterCombo->addItem(tr("Client Work"), QStringLiteral("Client Work"));
    m_tagFilterCombo->addItem(tr("Studies"), QStringLiteral("Studies"));
    m_tagFilterCombo->addItem(tr("Animations"), QStringLiteral("Animations"));
    m_tagFilterCombo->addItem(tr("Personal"), QStringLiteral("Personal"));
    connect(m_tagFilterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        m_activeTagFilter = m_tagFilterCombo->currentData().toString();
        rebuildUnifiedModel();
    });
    libHeaderRow->addWidget(m_tagFilterCombo);

    m_sortCombo = new QComboBox(this);
    m_sortCombo->addItem(tr("Sort: Newest"), 0);
    m_sortCombo->addItem(tr("Sort: Name A–Z"), 1);
    m_sortCombo->addItem(tr("Sort: Type"), 2);
    connect(m_sortCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_sortMode = qBound(0, idx, 2);
        rebuildUnifiedModel();
    });
    libHeaderRow->addWidget(m_sortCombo);

    auto makeFilterBtn = [this](const QString &label, int mode) {
        auto *b = new QPushButton(label, this);
        b->setObjectName(QStringLiteral("mcanvasChipBtn"));
        b->setCheckable(true);
        b->setChecked(mode == 0);
        connect(b, &QPushButton::clicked, this, [this, mode]() { setFilterMode(mode); });
        return b;
    };
    m_filterAllBtn = makeFilterBtn(tr("All"), 0);
    m_filterBooksBtn = makeFilterBtn(tr("Sketchbooks"), 1);
    m_filterArtBtn = makeFilterBtn(tr("Artworks"), 2);
    libHeaderRow->addWidget(m_filterAllBtn);
    libHeaderRow->addWidget(m_filterBooksBtn);
    libHeaderRow->addWidget(m_filterArtBtn);
    root->addLayout(libHeaderRow);

    // ===== Unified Grid (3D Book Cards + Flat Artwork Cards) =====
    m_unifiedModel = new QStandardItemModel(this);

    m_gridView = new QListView(this);
    m_gridView->setObjectName(QStringLiteral("mcanvasGalleryGrid"));
    m_gridView->setViewMode(QListView::IconMode);
    m_gridView->setResizeMode(QListView::Adjust);
    m_gridView->setMovement(QListView::Static);
    m_gridView->setWrapping(true);
    m_gridView->setUniformItemSizes(true);
    m_gridView->setSpacing(6);
    m_gridView->setMouseTracking(true);
    m_gridView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_gridView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_gridView->setItemDelegate(new GalleryCardDelegate(&m_sketchbooks, &m_coverImageCache, &m_hoveredMenuIndex, m_gridView));
    m_gridView->setModel(m_unifiedModel);
    m_gridView->viewport()->setMouseTracking(true);
    m_gridView->viewport()->installEventFilter(this);

    m_longPressTimer = new QTimer(this);
    m_longPressTimer->setSingleShot(true);
    m_longPressTimer->setInterval(480);
    connect(m_longPressTimer, &QTimer::timeout, this, [this]() {
        if (m_pressIndex.isValid() && m_gridView && m_gridView->viewport()) {
            m_longPressTriggered = true;
            m_suppressNextClick = true;
            showItemMenu(m_pressIndex, m_gridView->viewport()->mapToGlobal(m_pressPos));
        }
    });

    connect(m_gridView, &QListView::clicked, this, &MCanvasGalleryWidget::onItemClicked);
    connect(m_gridView, &QListView::customContextMenuRequested, this, &MCanvasGalleryWidget::onItemContextMenu);

    KisRecentDocumentsModelWrapper *recentWrapper = KisRecentDocumentsModelWrapper::instance();
    connect(recentWrapper, &KisRecentDocumentsModelWrapper::sigModelIsUpToDate,
            this, &MCanvasGalleryWidget::rebuildUnifiedModel);
    connect(&recentWrapper->model(), &QAbstractItemModel::rowsInserted,
            this, &MCanvasGalleryWidget::rebuildUnifiedModel);
    connect(&recentWrapper->model(), &QAbstractItemModel::rowsRemoved,
            this, &MCanvasGalleryWidget::rebuildUnifiedModel);
    connect(&recentWrapper->model(), &QAbstractItemModel::dataChanged,
            this, &MCanvasGalleryWidget::onRecentModelDataChanged);

    m_emptyLabel = new QLabel(
        tr("No sketchbooks or artworks yet.\nPress + New Sketchbook, + New Canvas, tap a preset above, or drop an image file here."),
        this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 15px; padding: 48px; background: #14141A; "
        "border: 1px dashed rgba(255,255,255,24); border-radius: 18px;"));

    root->addWidget(m_gridView, 1);
    root->addWidget(m_emptyLabel, 1);

    refreshLibrary();
}

void MCanvasGalleryWidget::refreshLibrary()
{
    loadItemTags();
    if (m_syncBadge) {
        const QString syncDir = MCanvasTheme::loadConfig().customSyncFolder.trimmed();
        if (!syncDir.isEmpty() && QDir(syncDir).exists()) {
            m_syncBadge->setText(tr("☁ Sync: %1").arg(QDir(syncDir).dirName()));
            m_syncBadge->setToolTip(tr("Library synced with %1").arg(syncDir));
            m_syncBadge->show();
        } else {
            m_syncBadge->hide();
        }
    }

    m_sketchbooks = MCanvasSketchbookStore::listSavedSketchbooks();
    m_coverImageCache.clear();
    for (const MCanvasSketchbookSummary &sum : m_sketchbooks) {
        if (!sum.coverImageAbsPath.isEmpty()) {
            QImage img = MCanvasSketchbookStore::loadArtworkOrImageFile(sum.coverImageAbsPath);
            if (!img.isNull()) {
                m_coverImageCache.insert(sum.bundleDir,
                    img.scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
        }
    }
    rebuildUnifiedModel();
}

void MCanvasGalleryWidget::setFilterMode(int mode)
{
    m_filterMode = qBound(0, mode, 2);
    if (m_filterAllBtn) m_filterAllBtn->setChecked(m_filterMode == 0);
    if (m_filterBooksBtn) m_filterBooksBtn->setChecked(m_filterMode == 1);
    if (m_filterArtBtn) m_filterArtBtn->setChecked(m_filterMode == 2);
    rebuildUnifiedModel();
}

void MCanvasGalleryWidget::onRecentModelDataChanged(const QModelIndex &topLeft, const QModelIndex &bottomRight)
{
    if (!m_unifiedModel || !topLeft.isValid() || !bottomRight.isValid()) {
        return;
    }
    auto &recentModel = KisRecentDocumentsModelWrapper::instance()->model();
    for (int r = topLeft.row(); r <= bottomRight.row(); ++r) {
        const QModelIndex srcIdx = recentModel.index(r, 0);
        if (!srcIdx.isValid()) continue;
        const QString path = srcIdx.data(Qt::ToolTipRole).toString();
        const QIcon icon = qvariant_cast<QIcon>(srcIdx.data(Qt::DecorationRole));
        if (path.isEmpty() || icon.isNull()) continue;
        for (int i = 0; i < m_unifiedModel->rowCount(); ++i) {
            QStandardItem *item = m_unifiedModel->item(i);
            if (item && !item->data(RoleIsSketchbook).toBool() &&
                item->data(RoleFilePath).toString() == path) {
                item->setIcon(icon);
                break;
            }
        }
    }
}

void MCanvasGalleryWidget::rebuildUnifiedModel()
{
    m_unifiedModel->clear();

    // 1. Add Saved Sketchbooks (distinct 3D book-shaped cards!)
    if (m_filterMode == 0 || m_filterMode == 1) {
        for (int i = 0; i < m_sketchbooks.size(); ++i) {
            const MCanvasSketchbookSummary &sum = m_sketchbooks.at(i);
            const QString tag = m_itemTags.value(sum.bundleDir);
            if (!m_activeTagFilter.isEmpty() && tag != m_activeTagFilter) continue;
            if (!m_searchQuery.isEmpty() && !sum.title.contains(m_searchQuery, Qt::CaseInsensitive) &&
                !tag.contains(m_searchQuery, Qt::CaseInsensitive)) {
                continue;
            }
            auto *item = new QStandardItem(sum.title);
            item->setData(true, RoleIsSketchbook);
            item->setData(sum.bundleDir, RoleFilePath);
            item->setData(i, RoleBookIndex);
            item->setData(tag, RoleItemTag);
            item->setData(sum.modifiedAt.toMSecsSinceEpoch(), RoleModTimeMs);
            item->setToolTip(tr("%1 (%2 pages)\n%3").arg(sum.title).arg(sum.pageCount).arg(sum.bundleDir));
            m_unifiedModel->appendRow(item);
        }
    }

    // 2. Add Recent Artworks + Artworks saved in mCanvas folders right alongside Sketchbooks
    if (m_filterMode == 0 || m_filterMode == 2) {
        QSet<QString> seenPaths;
        auto canonicalKey = [](const QString &p) -> QString {
            const QFileInfo fi(p);
            const QString canon = fi.canonicalFilePath();
            return canon.isEmpty() ? fi.absoluteFilePath() : canon;
        };
        auto isInternalSketchbookAsset = [](const QString &p) -> bool {
            return p.contains(QStringLiteral(".mcb/")) || p.contains(QStringLiteral(".mcb\\"));
        };
        auto thumbnailForFile = [this](const QString &absPath, const QFileInfo &fi) -> QIcon {
            const QString cacheKey = absPath + QLatin1Char('|') + QString::number(fi.lastModified().toMSecsSinceEpoch());
            auto it = m_artworkThumbCache.constFind(cacheKey);
            if (it != m_artworkThumbCache.constEnd()) {
                return it.value();
            }
            QIcon ic;
            const QImage img = MCanvasSketchbookStore::loadArtworkOrImageFile(absPath);
            if (!img.isNull()) {
                const QPixmap pm = QPixmap::fromImage(
                    img.scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                ic = QIcon(pm);
            } else {
                ic = KisRecentFileIconCache::instance()->getOrQueueFileIcon(QUrl::fromLocalFile(absPath));
                if (ic.isNull()) {
                    ic = KisIconUtils::loadIcon(QStringLiteral("image-x-generic"));
                }
            }
            m_artworkThumbCache.insert(cacheKey, ic);
            return ic;
        };

        auto &recentModel = KisRecentDocumentsModelWrapper::instance()->model();
        const int rows = recentModel.rowCount();
        for (int r = 0; r < rows; ++r) {
            const QModelIndex srcIdx = recentModel.index(r, 0);
            const QString title = srcIdx.data(Qt::DisplayRole).toString();
            const QString path = srcIdx.data(Qt::ToolTipRole).toString();
            if (path.isEmpty() || isInternalSketchbookAsset(path)) {
                continue;
            }
            const QFileInfo fi(path);
            if (!fi.exists() || !fi.isFile()) {
                continue;
            }
            const QString key = canonicalKey(path);
            if (seenPaths.contains(key)) {
                continue;
            }
            seenPaths.insert(key);

            const QString dispName = title.isEmpty() ? fi.fileName() : title;
            const QString tag = m_itemTags.value(fi.absoluteFilePath());
            if (!m_activeTagFilter.isEmpty() && tag != m_activeTagFilter) continue;
            if (!m_searchQuery.isEmpty() && !dispName.contains(m_searchQuery, Qt::CaseInsensitive) &&
                !tag.contains(m_searchQuery, Qt::CaseInsensitive)) {
                continue;
            }
            QIcon icon = qvariant_cast<QIcon>(srcIdx.data(Qt::DecorationRole));
            // Trigger fresh thumbnail if Krita's lazy cache returned empty/placeholder
            if (icon.isNull()) {
                icon = thumbnailForFile(fi.absoluteFilePath(), fi);
            }
            auto *item = new QStandardItem(icon, dispName);
            item->setData(false, RoleIsSketchbook);
            item->setData(path, RoleFilePath);
            item->setData(-1, RoleBookIndex);
            item->setData(tag, RoleItemTag);
            item->setData(fi.lastModified().toMSecsSinceEpoch(), RoleModTimeMs);
            item->setToolTip(path);
            m_unifiedModel->appendRow(item);
        }

        // Also scan mCanvas artwork folders (custom sync folder + default mCanvas folder)
        // so saved/auto-saved artworks always appear even if not yet in Krita's recents list
        QStringList artworkDirs;
        const QString customSync = MCanvasTheme::loadConfig().customSyncFolder.trimmed();
        if (!customSync.isEmpty()) {
            artworkDirs.append(QDir(customSync).filePath(QStringLiteral("Artworks")));
        }
#ifdef Q_OS_ANDROID
        QString defaultBase = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (defaultBase.isEmpty()) defaultBase = QDir::homePath();
        artworkDirs.append(defaultBase + QStringLiteral("/artworks"));
#else
        QString defaultBase = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        if (defaultBase.isEmpty()) defaultBase = QDir::homePath();
        artworkDirs.append(defaultBase + QStringLiteral("/mCanvas"));
#endif

        static const QStringList kArtFilters = {
            QStringLiteral("*.kra"), QStringLiteral("*.krz"), QStringLiteral("*.ora"),
            QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
            QStringLiteral("*.webp"), QStringLiteral("*.psd"), QStringLiteral("*.tif"),
            QStringLiteral("*.tiff")
        };

        QFileInfoList extraFiles;
        for (const QString &dirPath : artworkDirs) {
            QDir d(dirPath);
            if (!d.exists()) continue;
            const QFileInfoList entries = d.entryInfoList(kArtFilters, QDir::Files | QDir::Readable, QDir::Time);
            for (const QFileInfo &fi : entries) {
                const QString abs = fi.absoluteFilePath();
                if (isInternalSketchbookAsset(abs)) continue;
                const QString key = canonicalKey(abs);
                if (seenPaths.contains(key)) continue;
                seenPaths.insert(key);
                extraFiles.append(fi);
            }
        }

        std::sort(extraFiles.begin(), extraFiles.end(), [](const QFileInfo &a, const QFileInfo &b) {
            return a.lastModified() > b.lastModified();
        });

        for (const QFileInfo &fi : extraFiles) {
            const QString abs = fi.absoluteFilePath();
            const QString tag = m_itemTags.value(abs);
            if (!m_activeTagFilter.isEmpty() && tag != m_activeTagFilter) continue;
            if (!m_searchQuery.isEmpty() && !fi.fileName().contains(m_searchQuery, Qt::CaseInsensitive) &&
                !tag.contains(m_searchQuery, Qt::CaseInsensitive)) {
                continue;
            }
            const QIcon icon = thumbnailForFile(abs, fi);
            auto *item = new QStandardItem(icon, fi.fileName());
            item->setData(false, RoleIsSketchbook);
            item->setData(abs, RoleFilePath);
            item->setData(-1, RoleBookIndex);
            item->setData(tag, RoleItemTag);
            item->setData(fi.lastModified().toMSecsSinceEpoch(), RoleModTimeMs);
            item->setToolTip(abs);
            m_unifiedModel->appendRow(item);
        }
    }

    // Apply Sort Mode (0=Newest, 1=Name A-Z, 2=Type: Sketchbooks first then Artworks)
    if (m_sortMode == 1 || m_sortMode == 0) {
        QList<QStandardItem *> items;
        while (m_unifiedModel->rowCount() > 0) {
            items.append(m_unifiedModel->takeRow(0).first());
        }
        if (m_sortMode == 1) {
            std::sort(items.begin(), items.end(), [](QStandardItem *a, QStandardItem *b) {
                return a->text().compare(b->text(), Qt::CaseInsensitive) < 0;
            });
        } else {
            std::sort(items.begin(), items.end(), [](QStandardItem *a, QStandardItem *b) {
                return a->data(RoleModTimeMs).toLongLong() > b->data(RoleModTimeMs).toLongLong();
            });
        }
        for (QStandardItem *it : items) {
            m_unifiedModel->appendRow(it);
        }
    }

    const bool empty = (m_unifiedModel->rowCount() == 0);
    m_gridView->setVisible(!empty);
    m_emptyLabel->setVisible(empty);
}

void MCanvasGalleryWidget::onNewSketchbookClicked()
{
    MCanvasSketchbookDoc draft = MCanvasSketchbookStore::createDefaultDoc(tr("My Sketchbook"), 6);
    MCanvasSketchbookPropertiesDialog dlg(draft, true, -1, 0, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    MCanvasSketchbookDoc doc = dlg.resultDoc();
    const int targetPages = qBound(1, dlg.initialPageCount(), 100);
    doc.pages.clear();
    for (int i = 0; i < targetPages; ++i) {
        MCanvasSketchbookPage pg;
        pg.id = QStringLiteral("p%1").arg(i + 1);
        pg.customBgColor = doc.paperColor;
        doc.pages.append(pg);
    }

    doc.bundleDir = MCanvasSketchbookStore::createNewBundleDir(doc.cover.title);
    const QString covSrc = dlg.pendingCoverImageSourcePath();
    if (!covSrc.isEmpty()) {
        QString rel;
        if (MCanvasSketchbookStore::importCoverImageIntoBundle(doc, covSrc, &rel)) {
            doc.cover.coverImageRelPath = rel;
        }
    }

    QString err;
    if (!MCanvasSketchbookStore::saveSketchbook(doc, &err)) {
        MCanvasNotificationManager::instance()->notify(
            tr("Could Not Create Sketchbook"), err, MCanvasNoticeKind::Warning);
        return;
    }

    refreshLibrary();
    Q_EMIT requestOpenSketchbook(doc.bundleDir);
}

void MCanvasGalleryWidget::createPresetCanvas(const QString &title, int width, int height, double dpi)
{
    KisDocument *doc = KisPart::instance()->createDocument();
    if (!doc) return;

    const KoColorSpace *cs = KoColorSpaceRegistry::instance()->rgb8();
    KoColor bgColor(Qt::white, cs);
    doc->newImage(title, width, height, cs, bgColor, KisConfig::RASTER_LAYER, 2, QString(), dpi / 72.0);
    KisPart::instance()->startCustomDocument(doc);
}

void MCanvasGalleryWidget::onItemClicked(const QModelIndex &index)
{
    if (m_suppressNextClick) {
        m_suppressNextClick = false;
        return;
    }
    if (!index.isValid() || !m_mainWindow) return;
    const bool isBook = index.data(RoleIsSketchbook).toBool();
    const QString path = index.data(RoleFilePath).toString();
    if (path.isEmpty()) return;

    if (isBook) {
        Q_EMIT requestOpenSketchbook(path);
    } else {
        m_mainWindow->openDocument(path, KisMainWindow::None);
    }
}

void MCanvasGalleryWidget::onItemContextMenu(const QPoint &pos)
{
    if (!m_mainWindow || !m_gridView) return;
    const QModelIndex index = m_gridView->indexAt(pos);
    if (!index.isValid()) return;
    showItemMenu(index, m_gridView->viewport()->mapToGlobal(pos));
}

void MCanvasGalleryWidget::showItemMenu(const QModelIndex &index, const QPoint &globalPos)
{
    if (!m_mainWindow || !index.isValid()) return;

    const bool isBook = index.data(RoleIsSketchbook).toBool();
    const QString path = index.data(RoleFilePath).toString();
    const QString displayTitle = index.data(Qt::DisplayRole).toString();

    if (isBook) {
        QMenu menu(this);
        QAction *openAct = menu.addAction(tr("Open Sketchbook"));
        QAction *renameAct = menu.addAction(tr("Rename…"));
        QAction *propsAct = menu.addAction(tr("Page & Book Properties…"));
        QAction *infoAct = menu.addAction(tr("Info…"));
        QMenu *tagMenu = menu.addMenu(tr("Collection Tag"));
        const QStringList tags = {QStringLiteral("Client Work"), QStringLiteral("Studies"),
                                  QStringLiteral("Animations"), QStringLiteral("Personal")};
        for (const QString &tg : tags) {
            QAction *ta = tagMenu->addAction(tg);
            connect(ta, &QAction::triggered, this, [this, path, tg]() { setItemTag(path, tg); });
        }
        tagMenu->addSeparator();
        QAction *clrTag = tagMenu->addAction(tr("Clear Tag"));
        connect(clrTag, &QAction::triggered, this, [this, path]() { setItemTag(path, QString()); });
        menu.addSeparator();
        QAction *pdfAct = menu.addAction(tr("Export as PDF…"));
        QAction *webAct = menu.addAction(tr("Export Interactive Web Book…"));
#ifndef Q_OS_ANDROID
        QAction *folderAct = menu.addAction(tr("Show in Folder"));
#else
        QAction *folderAct = nullptr;
#endif
        menu.addSeparator();
        QAction *delAct = menu.addAction(tr("Delete Sketchbook"));

        QAction *chosen = menu.exec(globalPos);
        if (!chosen) return;

        if (chosen == openAct) {
            Q_EMIT requestOpenSketchbook(path);
        } else if (chosen == infoAct) {
            showItemInfoDialog(path, true);
        } else if (chosen == renameAct) {
            MCanvasSketchbookDoc doc;
            if (!MCanvasSketchbookStore::loadSketchbook(path, &doc)) return;
            bool ok = false;
            const QString newTitle = QInputDialog::getText(
                this,
                tr("Rename Sketchbook"),
                tr("Sketchbook Name (max 36 chars):"),
                QLineEdit::Normal,
                doc.cover.title,
                &ok).trimmed().left(36);
            if (!ok || newTitle.isEmpty() || newTitle == doc.cover.title) return;
            doc.cover.title = newTitle;
            QString err;
            if (MCanvasSketchbookStore::saveSketchbook(doc, &err)) {
                refreshLibrary();
                MCanvasNotificationManager::instance()->notify(
                    tr("Sketchbook Renamed"), tr("Renamed to \"%1\"").arg(newTitle), MCanvasNoticeKind::Success);
            } else {
                MCanvasNotificationManager::instance()->notify(
                    tr("Rename Failed"), err, MCanvasNoticeKind::Warning);
            }
        } else if (chosen == propsAct) {
            MCanvasSketchbookDoc doc;
            if (!MCanvasSketchbookStore::loadSketchbook(path, &doc)) return;
            MCanvasSketchbookPropertiesDialog dlg(doc, false, -1, 0, this);
            if (dlg.exec() == QDialog::Accepted) {
                MCanvasSketchbookDoc updated = dlg.resultDoc();
                const QString covSrc = dlg.pendingCoverImageSourcePath();
                if (!covSrc.isEmpty()) {
                    QString rel;
                    if (MCanvasSketchbookStore::importCoverImageIntoBundle(updated, covSrc, &rel)) {
                        updated.cover.coverImageRelPath = rel;
                    }
                }
                QString err;
                if (MCanvasSketchbookStore::saveSketchbook(updated, &err)) {
                    refreshLibrary();
                    MCanvasNotificationManager::instance()->notify(
                        tr("Sketchbook Updated"), tr("Saved properties for \"%1\"").arg(updated.cover.title), MCanvasNoticeKind::Success);
                } else {
                    MCanvasNotificationManager::instance()->notify(
                        tr("Save Failed"), err, MCanvasNoticeKind::Warning);
                }
            }
        } else if (chosen == pdfAct || chosen == webAct) {
            MCanvasSketchbookDoc doc;
            if (!MCanvasSketchbookStore::loadSketchbook(path, &doc)) return;
            if (chosen == pdfAct) {
                MCanvasSketchbookExportDialog dlg(MCanvasSketchbookExportDialog::PdfMode, doc, this);
                if (dlg.exec() == QDialog::Accepted) {
                    const QString out = QFileDialog::getSaveFileName(
                        this, tr("Save PDF"),
                        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                            .filePath(doc.cover.title + QStringLiteral(".pdf")),
                        tr("PDF Document (*.pdf)"));
                    if (!out.isEmpty()) {
                        MCanvasSketchbookExport::exportToPdf(doc, out, dlg.pdfOptions());
                    }
                }
            } else {
                MCanvasSketchbookExportDialog dlg(MCanvasSketchbookExportDialog::WebMode, doc, this);
                if (dlg.exec() == QDialog::Accepted) {
                    const auto wopts = dlg.webOptions();
                    QString out = wopts.singleFileHtml
                        ? QFileDialog::getSaveFileName(
                              this, tr("Save Web Book"),
                              QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                                  .filePath(doc.cover.title + QStringLiteral("_webbook.html")),
                              tr("HTML Web Book (*.html)"))
                        : QFileDialog::getExistingDirectory(this, tr("Choose Web Export Folder"));
                    if (!out.isEmpty()) {
                        if (!wopts.singleFileHtml) out = QDir(out).filePath(doc.cover.title + QStringLiteral("_webbook"));
                        if (MCanvasSketchbookExport::exportToWeb(doc, out, wopts)) {
                            QDesktopServices::openUrl(QUrl::fromLocalFile(
                                wopts.singleFileHtml ? out : QDir(out).filePath(QStringLiteral("index.html"))));
                        }
                    }
                }
            }
        } else if (folderAct && chosen == folderAct) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        } else if (chosen == delAct) {
            if (QMessageBox::question(this, tr("Delete Sketchbook"),
                                      tr("Permanently delete \"%1\" and its imported pages?").arg(displayTitle))
                == QMessageBox::Yes) {
                MCanvasSketchbookStore::deleteSketchbook(path);
                refreshLibrary();
            }
        }
        return;
    }

    // ===== Normal Artwork Item Menu =====
    const QFileInfo fi(path);
    QMenu menu(this);
    QAction *openAct = menu.addAction(tr("Open Artwork"));
    QAction *renameAct = menu.addAction(tr("Rename…"));
    QAction *dupAct = menu.addAction(tr("Duplicate"));
    QAction *infoAct = menu.addAction(tr("Info…"));
    QMenu *snapMenu = menu.addMenu(tr("Version Snapshots"));
    QAction *saveSnapAct = snapMenu->addAction(tr("Save Snapshot Now"));
    QAction *restoreSnapAct = snapMenu->addAction(tr("Restore Snapshot…"));
    QMenu *tagMenu = menu.addMenu(tr("Collection Tag"));
    const QStringList tags = {QStringLiteral("Client Work"), QStringLiteral("Studies"),
                              QStringLiteral("Animations"), QStringLiteral("Personal")};
    for (const QString &tg : tags) {
        QAction *ta = tagMenu->addAction(tg);
        connect(ta, &QAction::triggered, this, [this, path, tg]() { setItemTag(QFileInfo(path).absoluteFilePath(), tg); });
    }
    tagMenu->addSeparator();
    QAction *clrTag = tagMenu->addAction(tr("Clear Tag"));
    connect(clrTag, &QAction::triggered, this, [this, path]() { setItemTag(QFileInfo(path).absoluteFilePath(), QString()); });
#ifndef Q_OS_ANDROID
    QAction *folderAct = menu.addAction(tr("Show in Folder"));
#else
    QAction *folderAct = nullptr;
#endif
    menu.addSeparator();
    QAction *forgetAct = menu.addAction(tr("Remove from Recents"));
    QAction *deleteAct = menu.addAction(tr("Delete File…"));

    QAction *chosen = menu.exec(globalPos);
    if (!chosen || path.isEmpty()) return;

    if (chosen == openAct) {
        m_mainWindow->openDocument(path, KisMainWindow::None);
    } else if (chosen == infoAct) {
        showItemInfoDialog(path, false);
    } else if (chosen == saveSnapAct) {
        saveArtworkSnapshot(path);
    } else if (chosen == restoreSnapAct) {
        restoreArtworkSnapshot(path);
    } else if (chosen == renameAct) {
        bool ok = false;
        const QString base = fi.completeBaseName();
        const QString ext = fi.suffix();
        const QString rawInput = QInputDialog::getText(
            this,
            tr("Rename Artwork"),
            tr("New file name:"),
            QLineEdit::Normal,
            base,
            &ok).trimmed();
        if (!ok || rawInput.isEmpty()) return;

        // Sanitize illegal path separators and preserve original extension if omitted
        QString cleanName = rawInput;
        cleanName.replace(QLatin1Char('/'), QLatin1Char('_'));
        cleanName.replace(QLatin1Char('\\'), QLatin1Char('_'));
        if (!ext.isEmpty() && !cleanName.endsWith(QLatin1Char('.') + ext, Qt::CaseInsensitive)) {
            cleanName += QLatin1Char('.') + ext;
        }
        const QString newPath = fi.dir().filePath(cleanName);
        if (newPath == path) return;
        if (QFileInfo::exists(newPath)) {
            MCanvasNotificationManager::instance()->notify(
                tr("Rename Failed"),
                tr("A file named \"%1\" already exists in this folder.").arg(cleanName),
                MCanvasNoticeKind::Warning);
            return;
        }
        if (QFile::rename(path, newPath)) {
            m_mainWindow->removeRecentFile(path);
            const QUrl newUrl = QUrl::fromLocalFile(newPath);
            KisPart::instance()->addRecentURLToAllMainWindows(newUrl);
            KisRecentFileIconCache::instance()->reloadFileIcon(newUrl);
            refreshLibrary();
            MCanvasNotificationManager::instance()->notify(
                tr("Artwork Renamed"), tr("Renamed to %1").arg(cleanName), MCanvasNoticeKind::Success);
        } else {
            MCanvasNotificationManager::instance()->notify(
                tr("Rename Failed"),
                tr("Could not rename \"%1\". Check file permissions or close it first.").arg(fi.fileName()),
                MCanvasNoticeKind::Warning);
        }
    } else if (chosen == dupAct) {
        const QString base = fi.completeBaseName();
        const QString ext = fi.suffix();
        QString candidate;
        for (int n = 1; n < 1000; ++n) {
            const QString suffixTag = (n == 1) ? QStringLiteral("_copy") : QStringLiteral("_copy%1").arg(n);
            QString fname = base + suffixTag;
            if (!ext.isEmpty()) {
                fname += QLatin1Char('.') + ext;
            }
            const QString full = fi.dir().filePath(fname);
            if (!QFileInfo::exists(full)) {
                candidate = full;
                break;
            }
        }
        if (!candidate.isEmpty() && QFile::copy(path, candidate)) {
            const QUrl dupUrl = QUrl::fromLocalFile(candidate);
            KisPart::instance()->addRecentURLToAllMainWindows(dupUrl);
            KisRecentFileIconCache::instance()->reloadFileIcon(dupUrl);
            refreshLibrary();
            MCanvasNotificationManager::instance()->notify(
                tr("Artwork Duplicated"), tr("Created %1").arg(QFileInfo(candidate).fileName()), MCanvasNoticeKind::Success);
        } else {
            MCanvasNotificationManager::instance()->notify(
                tr("Duplicate Failed"), tr("Could not duplicate \"%1\".").arg(fi.fileName()), MCanvasNoticeKind::Warning);
        }
    } else if (folderAct && chosen == folderAct) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absolutePath()));
    } else if (chosen == forgetAct) {
        m_mainWindow->removeRecentFile(path);
        refreshLibrary();
    } else if (chosen == deleteAct) {
        if (QMessageBox::question(this,
                                  tr("Delete Artwork"),
                                  tr("Permanently delete \"%1\" from disk?\n\n%2").arg(fi.fileName(), path))
            == QMessageBox::Yes) {
            if (QFile::remove(path)) {
                m_mainWindow->removeRecentFile(path);
                refreshLibrary();
                MCanvasNotificationManager::instance()->notify(
                    tr("Artwork Deleted"), tr("Deleted %1").arg(fi.fileName()), MCanvasNoticeKind::Info);
            } else {
                MCanvasNotificationManager::instance()->notify(
                    tr("Delete Failed"), tr("Could not delete \"%1\".").arg(fi.fileName()), MCanvasNoticeKind::Warning);
            }
        }
    }
}

void MCanvasGalleryWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_resumeBtn && m_mainWindow) {
        m_resumeBtn->setVisible(m_mainWindow->viewCount() > 0);
    }
    refreshLibrary();
}

bool MCanvasGalleryWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (m_gridView && watched == m_gridView->viewport()) {
        if (event->type() == QEvent::MouseMove) {
            auto *me = static_cast<QMouseEvent *>(event);
            const QPoint pos = me->pos();
            if (m_longPressTimer && m_longPressTimer->isActive() &&
                (pos - m_pressPos).manhattanLength() > 12) {
                m_longPressTimer->stop();
            }
            const QModelIndex idx = m_gridView->indexAt(pos);
            QPersistentModelIndex newHover;
            if (idx.isValid() && GalleryCardDelegate::menuButtonHitRect(m_gridView->visualRect(idx)).contains(pos)) {
                newHover = idx;
            }
            if (newHover != m_hoveredMenuIndex) {
                m_hoveredMenuIndex = newHover;
                m_gridView->viewport()->setCursor(newHover.isValid() ? Qt::PointingHandCursor : Qt::ArrowCursor);
                m_gridView->viewport()->update();
            }
        } else if (event->type() == QEvent::Leave) {
            if (m_hoveredMenuIndex.isValid()) {
                m_hoveredMenuIndex = QPersistentModelIndex();
                m_gridView->viewport()->setCursor(Qt::ArrowCursor);
                m_gridView->viewport()->update();
            }
        } else if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                const QPoint pos = me->pos();
                const QModelIndex idx = m_gridView->indexAt(pos);
                m_longPressTriggered = false;
                m_suppressNextClick = false;
                if (idx.isValid()) {
                    const QRect itemRect = m_gridView->visualRect(idx);
                    if (GalleryCardDelegate::menuButtonHitRect(itemRect).contains(pos)) {
                        m_suppressNextClick = true;
                        const QRect btnRect = GalleryCardDelegate::menuButtonRect(itemRect);
                        showItemMenu(idx, m_gridView->viewport()->mapToGlobal(btnRect.bottomRight()));
                        return true;
                    }
                    m_pressIndex = idx;
                    m_pressPos = pos;
                    if (m_longPressTimer) {
                        m_longPressTimer->start();
                    }
                }
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            if (m_longPressTimer) {
                m_longPressTimer->stop();
            }
            if (m_longPressTriggered) {
                m_longPressTriggered = false;
                m_suppressNextClick = true;
                return true;
            }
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

void MCanvasGalleryWidget::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MCanvasGalleryWidget::dropEvent(QDropEvent *event)
{
    if (!m_mainWindow || !event->mimeData()->hasUrls()) return;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (!url.isLocalFile()) continue;
        const QString local = url.toLocalFile();
        if (local.endsWith(QStringLiteral(".mcb")) && QFileInfo(local).isDir()) {
            Q_EMIT requestOpenSketchbook(local);
            break;
        }
        m_mainWindow->openDocument(local, KisMainWindow::None);
    }
    event->acceptProposedAction();
}

void MCanvasGalleryWidget::loadItemTags()
{
    m_itemTags.clear();
    const QString json = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"))
                             .readEntry(QStringLiteral("ItemTagsJson"), QString());
    if (json.isEmpty()) return;
    const QJsonDocument d = QJsonDocument::fromJson(json.toUtf8());
    if (!d.isObject()) return;
    const QJsonObject o = d.object();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
        const QString val = it.value().toString().trimmed();
        if (!val.isEmpty()) m_itemTags.insert(it.key(), val);
    }
}

void MCanvasGalleryWidget::saveItemTags() const
{
    QJsonObject o;
    for (auto it = m_itemTags.constBegin(); it != m_itemTags.constEnd(); ++it) {
        if (!it.value().isEmpty()) o.insert(it.key(), it.value());
    }
    KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"))
        .writeEntry(QStringLiteral("ItemTagsJson"), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

void MCanvasGalleryWidget::setItemTag(const QString &path, const QString &tag)
{
    if (path.isEmpty()) return;
    if (tag.isEmpty()) m_itemTags.remove(path);
    else m_itemTags.insert(path, tag);
    saveItemTags();
    rebuildUnifiedModel();
}

void MCanvasGalleryWidget::showItemInfoDialog(const QString &path, bool isBook)
{
    const QFileInfo fi(path);
    QString details;
    if (isBook) {
        MCanvasSketchbookDoc doc;
        if (MCanvasSketchbookStore::loadSketchbook(path, &doc)) {
            details = tr("Type: Interactive 3D Sketchbook (.mcb)\n"
                         "Title: %1\n"
                         "Pages: %2 (%3)\n"
                         "Page Size: %4 × %5 px (%6 DPI)\n"
                         "Collection: %7\n"
                         "Modified: %8\n"
                         "Location: %9")
                          .arg(doc.cover.title)
                          .arg(doc.pages.size())
                          .arg(doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread ? tr("Two-Page Spread") : tr("Single Page"))
                          .arg(doc.pageWidthPx).arg(doc.pageHeightPx).arg(qRound(doc.dpi))
                          .arg(m_itemTags.value(path, tr("None")))
                          .arg(doc.modifiedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm")))
                          .arg(path);
        }
    } else {
        const double kb = double(fi.size()) / 1024.0;
        const QString sizeStr = (kb >= 1024.0) ? tr("%1 MB").arg(kb / 1024.0, 0, 'f', 2) : tr("%1 KB").arg(kb, 0, 'f', 1);
        const QImage preview = MCanvasSketchbookStore::loadArtworkOrImageFile(path);
        const QString dimStr = preview.isNull() ? tr("Unknown") : tr("%1 × %2 px").arg(preview.width()).arg(preview.height());
        details = tr("File: %1\n"
                     "Dimensions: %2\n"
                     "File Size: %3\n"
                     "Collection: %4\n"
                     "Modified: %5\n"
                     "Location: %6")
                      .arg(fi.fileName(), dimStr, sizeStr,
                           m_itemTags.value(fi.absoluteFilePath(), tr("None")),
                           fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                           fi.absoluteFilePath());
    }
    QMessageBox::information(this, tr("Artwork Info"), details);
}

void MCanvasGalleryWidget::saveArtworkSnapshot(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.exists()) return;
    QDir snapDir(fi.dir().filePath(QStringLiteral(".mcanvas_snapshots/") + fi.completeBaseName()));
    snapDir.mkpath(QStringLiteral("."));
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    const QString dst = snapDir.filePath(QStringLiteral("snap_%1.%2").arg(stamp, fi.suffix()));
    if (QFile::copy(path, dst)) {
        MCanvasNotificationManager::instance()->notify(
            tr("Snapshot Saved"),
            tr("Saved version snapshot for %1").arg(fi.fileName()),
            MCanvasNoticeKind::Success);
    } else {
        MCanvasNotificationManager::instance()->notify(
            tr("Snapshot Failed"), tr("Could not write version snapshot."), MCanvasNoticeKind::Warning);
    }
}

void MCanvasGalleryWidget::restoreArtworkSnapshot(const QString &path)
{
    const QFileInfo fi(path);
    QDir snapDir(fi.dir().filePath(QStringLiteral(".mcanvas_snapshots/") + fi.completeBaseName()));
    const QFileInfoList snaps = snapDir.entryInfoList(QDir::Files, QDir::Time);
    if (snaps.isEmpty()) {
        MCanvasNotificationManager::instance()->notify(
            tr("No Snapshots Yet"),
            tr("Use Version Snapshots → Save Snapshot Now before making big changes."),
            MCanvasNoticeKind::Info);
        return;
    }

    QStringList labels;
    for (const QFileInfo &sf : snaps) {
        const double kb = double(sf.size()) / 1024.0;
        labels.append(tr("%1  (%2 KB)").arg(sf.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")))
                                       .arg(kb, 0, 'f', 0));
    }
    bool ok = false;
    const QString picked = QInputDialog::getItem(this, tr("Restore Version Snapshot"),
                                                 tr("Choose snapshot to restore for \"%1\":\n(Current version will be backed up first)").arg(fi.fileName()),
                                                 labels, 0, false, &ok);
    if (!ok) return;
    const int idx = labels.indexOf(picked);
    if (idx < 0 || idx >= snaps.size()) return;

    // Auto-backup current file before restoring so restoring is 100% safe!
    saveArtworkSnapshot(path);
    QFile::remove(path);
    if (QFile::copy(snaps[idx].absoluteFilePath(), path)) {
        KisRecentFileIconCache::instance()->reloadFileIcon(QUrl::fromLocalFile(path));
        refreshLibrary();
        MCanvasNotificationManager::instance()->notify(
            tr("Snapshot Restored"),
            tr("Restored %1 from %2").arg(fi.fileName(), snaps[idx].lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"))),
            MCanvasNoticeKind::Success);
    }
}

#include "moc_MCanvasGalleryWidget.cpp"
