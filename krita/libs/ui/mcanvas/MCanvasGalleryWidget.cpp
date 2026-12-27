/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasGalleryWidget.h"

#include "KisDocument.h"
#include "KisMainWindow.h"
#include "KisPart.h"
#include "kis_config.h"
#include "kis_icon_utils.h"
#include "utils/KisRecentDocumentsModelWrapper.h"

#include <KoColor.h>
#include <KoColorSpaceRegistry.h>

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

namespace {

class GalleryCardDelegate : public QStyledItemDelegate
{
public:
    explicit GalleryCardDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(228, 210);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRectF cardRect = QRectF(option.rect).adjusted(8, 8, -8, -8);
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool selected = option.state & QStyle::State_Selected;

        // Card container
        QPainterPath cardPath;
        cardPath.addRoundedRect(cardRect, 14.0, 14.0);
        painter->fillPath(cardPath, hovered ? QColor("#22222C") : QColor("#181820"));
        QColor borderColor = selected ? QColor("#3B82F6")
                                      : (hovered ? QColor(255, 255, 255, 48) : QColor(255, 255, 255, 20));
        painter->setPen(QPen(borderColor, selected ? 1.8 : 1.0));
        painter->drawPath(cardPath);

        // Thumbnail preview area
        const QRectF thumbRect(cardRect.left() + 10, cardRect.top() + 10,
                               cardRect.width() - 20, cardRect.height() - 56);
        QPainterPath thumbPath;
        thumbPath.addRoundedRect(thumbRect, 10.0, 10.0);
        painter->fillPath(thumbPath, QColor("#111116"));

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

        // Document title
        const QString title = index.data(Qt::DisplayRole).toString();
        const QString fullPath = index.data(Qt::ToolTipRole).toString();
        const QString displayTitle = title.isEmpty() ? QFileInfo(fullPath).fileName() : title;

        QFont titleFont = option.font;
        titleFont.setPixelSize(13);
        titleFont.setWeight(QFont::DemiBold);
        painter->setFont(titleFont);
        painter->setPen(QColor("#F2F2F7"));

        const QRectF textRect(cardRect.left() + 12, thumbRect.bottom() + 8,
                              cardRect.width() - 24, 20);
        const QString elided = painter->fontMetrics().elidedText(
            displayTitle, Qt::ElideRight, int(textRect.width()));
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);

        // Subtle folder hint
        const QString dirName = QFileInfo(fullPath).dir().dirName();
        if (!dirName.isEmpty()) {
            QFont subFont = option.font;
            subFont.setPixelSize(11);
            painter->setFont(subFont);
            painter->setPen(QColor("#8E8E93"));
            const QRectF subRect(cardRect.left() + 12, textRect.bottom(),
                                 cardRect.width() - 24, 16);
            painter->drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter,
                              painter->fontMetrics().elidedText(dirName, Qt::ElideRight, int(subRect.width())));
        }

        painter->restore();
    }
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

    auto *newBtn = new QPushButton(tr("+ New Canvas"), m_headerBar);
    newBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(newBtn, &QPushButton::clicked, this, [this]() {
        if (m_mainWindow) {
            m_mainWindow->slotFileNew();
        }
    });
    header->addWidget(newBtn);

#ifndef Q_OS_ANDROID
    // Subtle divider + custom frameless window controls (Min / Max / Close)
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
        if (m_mainWindow->isMaximized()) {
            m_mainWindow->showNormal();
        } else {
            m_mainWindow->showMaximized();
        }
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

    struct CanvasPreset {
        QString label;
        int w;
        int h;
        double dpi;
    };

    const QSize screenSz = screen() ? screen()->geometry().size() : QSize(1920, 1080);
    const QList<CanvasPreset> presets = {
        {tr("Screen (%1×%2)").arg(screenSz.width()).arg(screenSz.height()), screenSz.width(), screenSz.height(), 150.0},
        {tr("Square 2048"), 2048, 2048, 300.0},
        {tr("HD 1920×1080"), 1920, 1080, 150.0},
        {tr("4K 3840×2160"), 3840, 2160, 300.0},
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

    // ===== Recent Artworks Grid =====
    auto *recentsTitle = new QLabel(tr("RECENT ARTWORKS"), this);
    recentsTitle->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 11px; font-weight: 700; letter-spacing: 1px; background: transparent;"));
    root->addWidget(recentsTitle);

    m_gridView = new QListView(this);
    m_gridView->setObjectName(QStringLiteral("mcanvasGalleryGrid"));
    m_gridView->setViewMode(QListView::IconMode);
    m_gridView->setResizeMode(QListView::Adjust);
    m_gridView->setMovement(QListView::Static);
    m_gridView->setWrapping(true);
    m_gridView->setUniformItemSizes(true);
    m_gridView->setSpacing(6);
    m_gridView->setMouseTracking(true);
    m_gridView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_gridView->setItemDelegate(new GalleryCardDelegate(m_gridView));

    KisRecentDocumentsModelWrapper *recentWrapper = KisRecentDocumentsModelWrapper::instance();
    m_gridView->setModel(&recentWrapper->model());
    connect(m_gridView, &QListView::clicked, this, &MCanvasGalleryWidget::onRecentClicked);
    connect(m_gridView, &QListView::customContextMenuRequested, this, &MCanvasGalleryWidget::onRecentContextMenu);
    connect(recentWrapper, &KisRecentDocumentsModelWrapper::sigModelIsUpToDate,
            this, &MCanvasGalleryWidget::updateEmptyState);
    connect(&recentWrapper->model(), &QAbstractItemModel::rowsInserted, this, &MCanvasGalleryWidget::updateEmptyState);
    connect(&recentWrapper->model(), &QAbstractItemModel::rowsRemoved, this, &MCanvasGalleryWidget::updateEmptyState);

    m_emptyLabel = new QLabel(
        tr("No recent artworks yet.\nTap a Quick Start preset above, press + New Canvas, or drop an image file here."),
        this);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 15px; padding: 48px; background: #14141A; "
        "border: 1px dashed rgba(255,255,255,24); border-radius: 18px;"));

    root->addWidget(m_gridView, 1);
    root->addWidget(m_emptyLabel, 1);

    updateEmptyState();
}

void MCanvasGalleryWidget::createPresetCanvas(const QString &title, int width, int height, double dpi)
{
    KisDocument *doc = KisPart::instance()->createDocument();
    if (!doc) {
        return;
    }

    const KoColorSpace *cs = KoColorSpaceRegistry::instance()->rgb8();
    KoColor bgColor(Qt::white, cs);
    doc->newImage(title,
                  width,
                  height,
                  cs,
                  bgColor,
                  KisConfig::RASTER_LAYER,
                  2,
                  QString(),
                  dpi / 72.0);
    KisPart::instance()->startCustomDocument(doc);
}

void MCanvasGalleryWidget::onRecentClicked(const QModelIndex &index)
{
    if (!index.isValid() || !m_mainWindow) {
        return;
    }
    const QString fileUrl = index.data(Qt::ToolTipRole).toString();
    if (!fileUrl.isEmpty()) {
        m_mainWindow->openDocument(fileUrl, KisMainWindow::None);
    }
}

void MCanvasGalleryWidget::onRecentContextMenu(const QPoint &pos)
{
    if (!m_mainWindow) {
        return;
    }
    const QModelIndex index = m_gridView->indexAt(pos);
    if (!index.isValid()) {
        return;
    }

    QMenu menu(this);
    QAction *openAct = menu.addAction(tr("Open Artwork"));
    QAction *forgetAct = menu.addAction(tr("Remove from Recents"));
    QAction *chosen = menu.exec(m_gridView->viewport()->mapToGlobal(pos));
    const QString fileUrl = index.data(Qt::ToolTipRole).toString();
    if (chosen == openAct && !fileUrl.isEmpty()) {
        m_mainWindow->openDocument(fileUrl, KisMainWindow::None);
    } else if (chosen == forgetAct && !fileUrl.isEmpty()) {
        m_mainWindow->removeRecentFile(fileUrl);
    }
}

void MCanvasGalleryWidget::updateEmptyState()
{
    const bool empty = KisRecentDocumentsModelWrapper::instance()->model().rowCount() == 0;
    m_gridView->setVisible(!empty);
    m_emptyLabel->setVisible(empty);
}

void MCanvasGalleryWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_resumeBtn && m_mainWindow) {
        m_resumeBtn->setVisible(m_mainWindow->viewCount() > 0);
    }
    updateEmptyState();
}

bool MCanvasGalleryWidget::eventFilter(QObject *watched, QEvent *event)
{
#ifndef Q_OS_ANDROID
    if (watched == m_headerBar && m_mainWindow) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            if (m_mainWindow->isMaximized()) {
                m_mainWindow->showNormal();
            } else {
                m_mainWindow->showMaximized();
            }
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
    if (!m_mainWindow || !event->mimeData()->hasUrls()) {
        return;
    }
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            m_mainWindow->openDocument(url.toLocalFile(), KisMainWindow::None);
        }
    }
    event->acceptProposedAction();
}
