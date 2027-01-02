/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasSketchbookDialogs.h"

#include "MCanvasIcons.h"
#include "MCanvasTheme.h"

#include "kis_icon_utils.h"
#include "utils/KisRecentDocumentsModelWrapper.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>
#include <QtMath>
#include <algorithm>

namespace {

qreal unitToPixels(qreal val, int unitIndex, qreal dpi)
{
    switch (unitIndex) {
    case 1: return val * dpi;        // in
    case 2: return val * dpi / 2.54; // cm
    case 3: return val * dpi / 25.4; // mm
    default: return val;             // px
    }
}

qreal pixelsToUnit(qreal px, int unitIndex, qreal dpi)
{
    const qreal safeDpi = qMax(1.0, dpi);
    switch (unitIndex) {
    case 1: return px / safeDpi;
    case 2: return px * 2.54 / safeDpi;
    case 3: return px * 25.4 / safeDpi;
    default: return px;
    }
}

QLabel *makeSectionTitle(const QString &text, QWidget *parent)
{
    auto *lbl = new QLabel(text.toUpper(), parent);
    lbl->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 11px; font-weight: 700; letter-spacing: 0.9px; "
        "padding-top: 4px; background: transparent; border: none;"));
    return lbl;
}

void styleColorButton(QPushButton *btn, const QColor &col)
{
    if (!btn) return;
    btn->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: %1; border: 2px solid rgba(255,255,255,90); "
        "border-radius: 10px; min-width: 34px; min-height: 24px; } "
        "QPushButton:hover { border-color: #FFFFFF; }").arg(col.name()));
}

class LiveCoverPreviewWidget : public QWidget
{
public:
    explicit LiveCoverPreviewWidget(const MCanvasSketchbookDoc *doc,
                                    const QImage *coverImg,
                                    QWidget *parent = nullptr)
        : QWidget(parent)
        , m_doc(doc)
        , m_coverImg(coverImg)
    {
        setMinimumSize(180, 230);
        setMaximumHeight(240);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor("#121218"));

        if (!m_doc) return;
        const qreal aspect = qBound(0.55,
                                    qreal(qMax(1, m_doc->pageWidthPx)) / qreal(qMax(1, m_doc->pageHeightPx)),
                                    1.45);
        const qreal availW = width() - 44.0;
        const qreal availH = height() - 36.0;
        qreal cw = availH * aspect;
        qreal ch = availH;
        if (cw > availW) {
            cw = availW;
            ch = cw / aspect;
        }
        const QRectF r((width() - cw) * 0.5 - 3.0, (height() - ch) * 0.5 - 4.0, cw, ch);
        MCanvasSketchbookRender::paintFrontCover(p, r, *m_doc, m_coverImg ? *m_coverImg : QImage(), true);
    }

private:
    const MCanvasSketchbookDoc *m_doc {nullptr};
    const QImage *m_coverImg {nullptr};
};

} // namespace

MCanvasSketchbookPropertiesDialog::MCanvasSketchbookPropertiesDialog(const MCanvasSketchbookDoc &initialDoc,
                                                                     bool creatingNew,
                                                                     int activePageIndex,
                                                                     int initialTab,
                                                                     QWidget *parent)
    : QDialog(parent)
    , m_doc(initialDoc)
    , m_creatingNew(creatingNew)
    , m_activePageIndex(activePageIndex)
    , m_currentUnit(qBound(0, initialDoc.unitIndex, 3))
{
    setWindowTitle(creatingNew ? tr("New Sketchbook") : tr("Sketchbook & Page Properties"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setModal(true);
    setProperty("mcanvasDecorated", true);
    setProperty("mcanvasFrameless", true);
    resize(620, 690);
    setMinimumSize(460, 540);

    refreshCoverPreviewImage();

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("mcanvasDialogFrame"));
    outer->addWidget(frame);

    auto *root = new QVBoxLayout(frame);
    root->setContentsMargins(20, 16, 20, 18);
    root->setSpacing(12);

    // ===== Draggable Header =====
    m_dragHeader = new QWidget(frame);
    m_dragHeader->setCursor(Qt::OpenHandCursor);
    m_dragHeader->installEventFilter(this);
    auto *topRow = new QHBoxLayout(m_dragHeader);
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(10);

    auto *heading = new QLabel(creatingNew ? tr("New Sketchbook") : tr("Sketchbook & Page Properties"), m_dragHeader);
    heading->setStyleSheet(QStringLiteral(
        "color: #FFFFFF; font-size: 18px; font-weight: 700; background: transparent; border: none;"));
    topRow->addWidget(heading);
    topRow->addStretch(1);

    const bool isLight = (MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight);
    auto *closeBtn = new QToolButton(m_dragHeader);
    closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
    closeBtn->setCursor(Qt::ArrowCursor);
    closeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), isLight, 16));
    closeBtn->setIconSize(QSize(16, 16));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    connect(closeBtn, &QToolButton::clicked, this, &QDialog::reject);
    topRow->addWidget(closeBtn);
    root->addWidget(m_dragHeader);

    // ===== Segmented Tabs: Page Size | Book & Flip | Cover Designer =====
    auto *segFrame = new QFrame(frame);
    segFrame->setStyleSheet(QStringLiteral(
        "QFrame { background-color: #0E0E13; border: 1px solid rgba(255,255,255,14); border-radius: 12px; }"));
    auto *segLayout = new QHBoxLayout(segFrame);
    segLayout->setContentsMargins(4, 4, 4, 4);
    segLayout->setSpacing(4);

    auto *tabGroup = new QButtonGroup(this);
    tabGroup->setExclusive(true);
    const QStringList tabTitles = {tr("Page Size"), tr("Layout && Flip"), tr("Cover Designer")};
    for (int i = 0; i < tabTitles.size(); ++i) {
        auto *btn = new QPushButton(tabTitles[i], segFrame);
        btn->setObjectName(QStringLiteral("mcanvasSegBtn"));
        btn->setCheckable(true);
        if (i == qBound(0, initialTab, 2)) btn->setChecked(true);
        tabGroup->addButton(btn, i);
        segLayout->addWidget(btn, 1);
    }
    root->addWidget(segFrame);

    m_tabs = new QStackedWidget(frame);
    connect(tabGroup, &QButtonGroup::idClicked, m_tabs, &QStackedWidget::setCurrentIndex);

    // =========================================================================
    // TAB 0: PAGE SIZE (all New Canvas presets, units, swap, DPI)
    // =========================================================================
    auto *sizeScroll = new QScrollArea(m_tabs);
    sizeScroll->setWidgetResizable(true);
    sizeScroll->setFrameShape(QFrame::NoFrame);
    sizeScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    auto *sizePage = new QWidget(sizeScroll);
    auto *sizeLayout = new QVBoxLayout(sizePage);
    sizeLayout->setContentsMargins(2, 4, 6, 4);
    sizeLayout->setSpacing(10);

    sizeLayout->addWidget(makeSectionTitle(tr("Page Size Presets (Per Single Page)"), sizePage));
    auto *presetGrid = new QGridLayout();
    presetGrid->setSpacing(6);

    const QSize screenSz = screen() ? screen()->geometry().size() : QSize(1920, 1080);
    struct PresetDef { QString label; int w; int h; double dpi; };
    const QList<PresetDef> presets = {
        {tr("Moleskine Portrait"), 1600, 2200, 300.0},
        {tr("Moleskine Landscape"), 2200, 1600, 300.0},
        {tr("Square 2K"), 2048, 2048, 300.0},
        {tr("Portrait 4:5"), 1600, 2000, 300.0},
        {tr("A5 300 DPI"), 1748, 2480, 300.0},
        {tr("A4 300 DPI"), 2480, 3508, 300.0},
        {tr("A3 300 DPI"), 3508, 4961, 300.0},
        {tr("Comic US"), 2063, 3075, 300.0},
        {tr("Manga B5"), 2150, 3035, 300.0},
        {tr("HD 1080p"), 1920, 1080, 150.0},
        {tr("4K UHD"), 3840, 2160, 150.0},
        {tr("Screen"), screenSz.width(), screenSz.height(), 150.0},
    };
    for (int i = 0; i < presets.size(); ++i) {
        const auto &pr = presets[i];
        auto *chip = new QPushButton(pr.label, sizePage);
        chip->setObjectName(QStringLiteral("mcanvasChipBtn"));
        connect(chip, &QPushButton::clicked, this, [this, pr]() {
            applyPageSizePreset(pr.w, pr.h, pr.dpi);
        });
        presetGrid->addWidget(chip, i / 3, i % 3);
    }
    sizeLayout->addLayout(presetGrid);

    sizeLayout->addWidget(makeSectionTitle(tr("Custom Page Dimensions"), sizePage));
    auto *dimCard = new QFrame(sizePage);
    dimCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *dimGrid = new QGridLayout(dimCard);
    dimGrid->setContentsMargins(14, 14, 14, 14);
    dimGrid->setSpacing(10);

    m_widthSpin = new QDoubleSpinBox(dimCard);
    m_widthSpin->setRange(1.0, 20000.0);
    m_widthSpin->setDecimals(m_currentUnit == 0 ? 0 : 2);
    m_widthSpin->setValue(pixelsToUnit(m_doc.pageWidthPx, m_currentUnit, m_doc.dpi));

    m_heightSpin = new QDoubleSpinBox(dimCard);
    m_heightSpin->setRange(1.0, 20000.0);
    m_heightSpin->setDecimals(m_currentUnit == 0 ? 0 : 2);
    m_heightSpin->setValue(pixelsToUnit(m_doc.pageHeightPx, m_currentUnit, m_doc.dpi));

    auto *swapBtn = new QPushButton(QStringLiteral("⇄"), dimCard);
    swapBtn->setFixedSize(40, 34);
    swapBtn->setToolTip(tr("Swap Width and Height"));
    connect(swapBtn, &QPushButton::clicked, this, &MCanvasSketchbookPropertiesDialog::onSwapDimensions);

    m_unitCombo = new QComboBox(dimCard);
    m_unitCombo->addItems({tr("Pixels (px)"), tr("Inches (in)"), tr("Centimeters (cm)"), tr("Millimeters (mm)")});
    m_unitCombo->setCurrentIndex(m_currentUnit);
    connect(m_unitCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MCanvasSketchbookPropertiesDialog::onUnitChanged);

    m_dpiSpin = new QDoubleSpinBox(dimCard);
    m_dpiSpin->setRange(36.0, 2400.0);
    m_dpiSpin->setDecimals(1);
    m_dpiSpin->setValue(m_doc.dpi);
    m_dpiSpin->setSuffix(QStringLiteral(" ppi"));

    dimGrid->addWidget(new QLabel(tr("Page Width"), dimCard), 0, 0);
    dimGrid->addWidget(new QLabel(tr("Page Height"), dimCard), 0, 2);
    dimGrid->addWidget(m_widthSpin, 1, 0);
    dimGrid->addWidget(swapBtn, 1, 1);
    dimGrid->addWidget(m_heightSpin, 1, 2);
    dimGrid->addWidget(new QLabel(tr("Units"), dimCard), 2, 0);
    dimGrid->addWidget(new QLabel(tr("Resolution"), dimCard), 2, 2);
    dimGrid->addWidget(m_unitCombo, 3, 0);
    dimGrid->addWidget(m_dpiSpin, 3, 2);
    dimGrid->setColumnStretch(0, 1);
    dimGrid->setColumnStretch(2, 1);
    sizeLayout->addWidget(dimCard);

    connect(m_widthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &MCanvasSketchbookPropertiesDialog::updateSummaryAndPreview);
    connect(m_heightSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &MCanvasSketchbookPropertiesDialog::updateSummaryAndPreview);
    connect(m_dpiSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &MCanvasSketchbookPropertiesDialog::updateSummaryAndPreview);

    sizeLayout->addStretch(1);
    sizeScroll->setWidget(sizePage);
    m_tabs->addWidget(sizeScroll);

    // =========================================================================
    // TAB 1: LAYOUT, 4-WAY PAGE FLIP & PAPER PROPERTIES
    // =========================================================================
    auto *layScroll = new QScrollArea(m_tabs);
    layScroll->setWidgetResizable(true);
    layScroll->setFrameShape(QFrame::NoFrame);
    layScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    auto *layPage = new QWidget(layScroll);
    auto *layLayout = new QVBoxLayout(layPage);
    layLayout->setContentsMargins(2, 4, 6, 4);
    layLayout->setSpacing(10);

    layLayout->addWidget(makeSectionTitle(tr("Book Binding & Flip Direction"), layPage));
    auto *bindCard = new QFrame(layPage);
    bindCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *bindForm = new QFormLayout(bindCard);
    bindForm->setContentsMargins(14, 14, 14, 14);
    bindForm->setSpacing(10);

    m_layoutCombo = new QComboBox(bindCard);
    m_layoutCombo->addItem(tr("Two-Page Spread (Open Book)"), int(MCanvasBookLayoutMode::TwoPageSpread));
    m_layoutCombo->addItem(tr("Single Page (Sketchpad)"), int(MCanvasBookLayoutMode::SinglePage));
    m_layoutCombo->setCurrentIndex(int(m_doc.layoutMode));
    connect(m_layoutCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_doc.layoutMode = static_cast<MCanvasBookLayoutMode>(qBound(0, idx, 1));
        updateSummaryAndPreview();
    });
    bindForm->addRow(tr("Page Layout"), m_layoutCombo);

    m_flipDirCombo = new QComboBox(bindCard);
    m_flipDirCombo->addItem(tr("Right → Left (Western Book)"), int(MCanvasBookFlipDir::RightToLeft));
    m_flipDirCombo->addItem(tr("Left → Right (Manga / RTL Book)"), int(MCanvasBookFlipDir::LeftToRight));
    m_flipDirCombo->addItem(tr("Bottom → Top (Top-Bound Flip Pad)"), int(MCanvasBookFlipDir::BottomToTop));
    m_flipDirCombo->addItem(tr("Top → Bottom (Bottom-Bound Flip Pad)"), int(MCanvasBookFlipDir::TopToBottom));
    m_flipDirCombo->setCurrentIndex(int(m_doc.flipDir));
    connect(m_flipDirCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_doc.flipDir = static_cast<MCanvasBookFlipDir>(qBound(0, idx, 3));
        updateSummaryAndPreview();
    });
    bindForm->addRow(tr("Flip Direction"), m_flipDirCombo);

    if (m_creatingNew) {
        m_initialPagesSpin = new QSpinBox(bindCard);
        m_initialPagesSpin->setRange(1, 100);
        m_initialPagesSpin->setValue(qMax(2, m_doc.pages.size()));
        m_initialPagesSpin->setSuffix(tr(" pages"));
        bindForm->addRow(tr("Initial Pages"), m_initialPagesSpin);
    }
    layLayout->addWidget(bindCard);

    layLayout->addWidget(makeSectionTitle(tr("Book Paper Stock"), layPage));
    auto *paperCard = new QFrame(layPage);
    paperCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *paperV = new QVBoxLayout(paperCard);
    paperV->setContentsMargins(14, 14, 14, 14);
    paperV->setSpacing(10);

    auto *swatchRow = new QHBoxLayout();
    swatchRow->setSpacing(8);
    const QList<QPair<QString, QColor>> paperSwatches = {
        {tr("Warm Cream"), QColor("#F4EFE6")},
        {tr("Natural White"), QColor("#FAF9F6")},
        {tr("Aged Ivory"), QColor("#EAE0CC")},
        {tr("Kraft Tan"), QColor("#D6BE99")},
        {tr("Toned Gray"), QColor("#CFCFD4")},
        {tr("Charcoal"), QColor("#1E1E26")},
    };
    for (const auto &sw : paperSwatches) {
        auto *b = new QPushButton(paperCard);
        b->setToolTip(sw.first);
        b->setFixedSize(28, 28);
        b->setStyleSheet(QStringLiteral(
            "QPushButton { background:%1; border:2px solid rgba(255,255,255,60); border-radius:14px; }"
            "QPushButton:hover { border-color:#FFFFFF; }").arg(sw.second.name()));
        connect(b, &QPushButton::clicked, this, [this, col = sw.second]() {
            m_doc.paperColor = col;
            styleColorButton(m_paperColorBtn, col);
            updateSummaryAndPreview();
        });
        swatchRow->addWidget(b);
    }
    m_paperColorBtn = new QPushButton(tr("Custom…"), paperCard);
    styleColorButton(m_paperColorBtn, m_doc.paperColor);
    connect(m_paperColorBtn, &QPushButton::clicked, this, [this]() {
        const QColor c = QColorDialog::getColor(m_doc.paperColor, this, tr("Paper Color"));
        if (c.isValid()) {
            m_doc.paperColor = c;
            styleColorButton(m_paperColorBtn, c);
            updateSummaryAndPreview();
        }
    });
    swatchRow->addWidget(m_paperColorBtn);
    swatchRow->addStretch(1);
    paperV->addLayout(swatchRow);

    m_paperGrainCheck = new QCheckBox(tr("Subtle paper grain / tooth texture"), paperCard);
    m_paperGrainCheck->setChecked(m_doc.paperGrain);
    connect(m_paperGrainCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_doc.paperGrain = on;
    });
    paperV->addWidget(m_paperGrainCheck);

    m_roundedCornersCheck = new QCheckBox(tr("Rounded Moleskine-style outer page corners"), paperCard);
    m_roundedCornersCheck->setChecked(m_doc.roundedCorners);
    connect(m_roundedCornersCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_doc.roundedCorners = on;
        updateSummaryAndPreview();
    });
    paperV->addWidget(m_roundedCornersCheck);
    layLayout->addWidget(paperCard);

    // Per-page override section when editing an active page inside an open sketchbook
    if (!m_creatingNew && m_activePageIndex >= 0 && m_activePageIndex < m_doc.pages.size()) {
        layLayout->addWidget(makeSectionTitle(tr("Current Page (%1) Override").arg(m_activePageIndex + 1), layPage));
        auto *pgCard = new QFrame(layPage);
        pgCard->setObjectName(QStringLiteral("mcanvasCard"));
        auto *pgRow = new QHBoxLayout(pgCard);
        pgRow->setContentsMargins(14, 12, 14, 12);
        pgRow->setSpacing(10);

        MCanvasSketchbookPage &pg = m_doc.pages[m_activePageIndex];
        m_pageCustomBgCheck = new QCheckBox(tr("Custom color for Page %1").arg(m_activePageIndex + 1), pgCard);
        m_pageCustomBgCheck->setChecked(pg.useCustomBg);
        m_pageCustomBgBtn = new QPushButton(pgCard);
        styleColorButton(m_pageCustomBgBtn, pg.customBgColor);
        m_pageCustomBgBtn->setEnabled(pg.useCustomBg);
        connect(m_pageCustomBgCheck, &QCheckBox::toggled, this, [this](bool on) {
            m_doc.pages[m_activePageIndex].useCustomBg = on;
            m_pageCustomBgBtn->setEnabled(on);
        });
        connect(m_pageCustomBgBtn, &QPushButton::clicked, this, [this]() {
            const QColor c = QColorDialog::getColor(m_doc.pages[m_activePageIndex].customBgColor, this, tr("Page Background"));
            if (c.isValid()) {
                m_doc.pages[m_activePageIndex].customBgColor = c;
                styleColorButton(m_pageCustomBgBtn, c);
            }
        });

        m_pageGrainCheck = new QCheckBox(tr("Paper grain"), pgCard);
        m_pageGrainCheck->setChecked(pg.showPaperGrain);
        connect(m_pageGrainCheck, &QCheckBox::toggled, this, [this](bool on) {
            m_doc.pages[m_activePageIndex].showPaperGrain = on;
        });

        pgRow->addWidget(m_pageCustomBgCheck);
        pgRow->addWidget(m_pageCustomBgBtn);
        pgRow->addStretch(1);
        pgRow->addWidget(m_pageGrainCheck);
        layLayout->addWidget(pgCard);
    }

    layLayout->addStretch(1);
    layScroll->setWidget(layPage);
    m_tabs->addWidget(layScroll);

    // =========================================================================
    // TAB 2: COVER DESIGNER (Live 3D Preview + Material + Cover Art + Strap/Ribbon)
    // =========================================================================
    auto *covScroll = new QScrollArea(m_tabs);
    covScroll->setWidgetResizable(true);
    covScroll->setFrameShape(QFrame::NoFrame);
    covScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    auto *covPage = new QWidget(covScroll);
    auto *covOuter = new QVBoxLayout(covPage);
    covOuter->setContentsMargins(2, 4, 6, 4);
    covOuter->setSpacing(10);

    // Live 3D Book Cover Preview Card
    auto *previewFrame = new QFrame(covPage);
    previewFrame->setObjectName(QStringLiteral("mcanvasCard"));
    auto *previewLay = new QVBoxLayout(previewFrame);
    previewLay->setContentsMargins(8, 8, 8, 8);
    m_coverPreviewWidget = new LiveCoverPreviewWidget(&m_doc, &m_coverPreviewImg, previewFrame);
    previewLay->addWidget(m_coverPreviewWidget);
    covOuter->addWidget(previewFrame);

    auto *covCard = new QFrame(covPage);
    covCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *covForm = new QFormLayout(covCard);
    covForm->setContentsMargins(14, 14, 14, 14);
    covForm->setSpacing(10);

    constexpr int kMaxTitleChars = 36;
    constexpr int kMaxSubtitleChars = 60;

    auto *titleWrap = new QWidget(covCard);
    auto *titleLay = new QHBoxLayout(titleWrap);
    titleLay->setContentsMargins(0, 0, 0, 0);
    titleLay->setSpacing(8);
    m_titleEdit = new QLineEdit(m_doc.cover.title.left(kMaxTitleChars), titleWrap);
    m_titleEdit->setMaxLength(kMaxTitleChars);
    m_titleEdit->setPlaceholderText(tr("Sketchbook Title (max %1 chars)…").arg(kMaxTitleChars));
    auto *titleCountLbl = new QLabel(QStringLiteral("%1 / %2").arg(m_titleEdit->text().length()).arg(kMaxTitleChars), titleWrap);
    titleCountLbl->setFixedWidth(48);
    titleCountLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    titleCountLbl->setStyleSheet(QStringLiteral("color: #8E8E93; font-size: 11px; font-weight: 600; background: transparent;"));
    connect(m_titleEdit, &QLineEdit::textChanged, this, [this, titleCountLbl](const QString &t) {
        m_doc.cover.title = t;
        titleCountLbl->setText(QStringLiteral("%1 / %2").arg(t.length()).arg(kMaxTitleChars));
        titleCountLbl->setStyleSheet(t.length() >= kMaxTitleChars - 4
            ? QStringLiteral("color: #F59E0B; font-size: 11px; font-weight: 600; background: transparent;")
            : QStringLiteral("color: #8E8E93; font-size: 11px; font-weight: 600; background: transparent;"));
        updateSummaryAndPreview();
    });
    titleLay->addWidget(m_titleEdit, 1);
    titleLay->addWidget(titleCountLbl);
    covForm->addRow(tr("Title"), titleWrap);

    auto *subWrap = new QWidget(covCard);
    auto *subLay = new QHBoxLayout(subWrap);
    subLay->setContentsMargins(0, 0, 0, 0);
    subLay->setSpacing(8);
    m_subtitleEdit = new QLineEdit(m_doc.cover.subtitle.left(kMaxSubtitleChars), subWrap);
    m_subtitleEdit->setMaxLength(kMaxSubtitleChars);
    m_subtitleEdit->setPlaceholderText(tr("Author, Vol. 1, 2027… (max %1 chars)").arg(kMaxSubtitleChars));
    auto *subCountLbl = new QLabel(QStringLiteral("%1 / %2").arg(m_subtitleEdit->text().length()).arg(kMaxSubtitleChars), subWrap);
    subCountLbl->setFixedWidth(48);
    subCountLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    subCountLbl->setStyleSheet(QStringLiteral("color: #8E8E93; font-size: 11px; font-weight: 600; background: transparent;"));
    connect(m_subtitleEdit, &QLineEdit::textChanged, this, [this, subCountLbl](const QString &t) {
        m_doc.cover.subtitle = t;
        subCountLbl->setText(QStringLiteral("%1 / %2").arg(t.length()).arg(kMaxSubtitleChars));
        subCountLbl->setStyleSheet(t.length() >= kMaxSubtitleChars - 6
            ? QStringLiteral("color: #F59E0B; font-size: 11px; font-weight: 600; background: transparent;")
            : QStringLiteral("color: #8E8E93; font-size: 11px; font-weight: 600; background: transparent;"));
        updateSummaryAndPreview();
    });
    subLay->addWidget(m_subtitleEdit, 1);
    subLay->addWidget(subCountLbl);
    covForm->addRow(tr("Subtitle"), subWrap);

    // Cover Material Colors
    auto *covSwatches = new QWidget(covCard);
    auto *covSwLay = new QHBoxLayout(covSwatches);
    covSwLay->setContentsMargins(0, 0, 0, 0);
    covSwLay->setSpacing(6);
    const QList<QColor> coverColors = {
        QColor("#1D1C24"), QColor("#3B2820"), QColor("#1D352B"),
        QColor("#5C1E26"), QColor("#22324A"), QColor("#3C2E4F"), QColor("#C8BCA8")
    };
    for (const QColor &c : coverColors) {
        auto *sw = new QPushButton(covSwatches);
        sw->setFixedSize(24, 24);
        sw->setStyleSheet(QStringLiteral(
            "QPushButton { background:%1; border:2px solid rgba(255,255,255,65); border-radius:12px; }"
            "QPushButton:hover { border-color:#FFFFFF; }").arg(c.name()));
        connect(sw, &QPushButton::clicked, this, [this, c]() {
            m_doc.cover.coverColor = c;
            styleColorButton(m_coverColorBtn, c);
            updateSummaryAndPreview();
        });
        covSwLay->addWidget(sw);
    }
    m_coverColorBtn = new QPushButton(covSwatches);
    styleColorButton(m_coverColorBtn, m_doc.cover.coverColor);
    connect(m_coverColorBtn, &QPushButton::clicked, this, [this]() {
        const QColor c = QColorDialog::getColor(m_doc.cover.coverColor, this, tr("Cover Material Color"));
        if (c.isValid()) {
            m_doc.cover.coverColor = c;
            styleColorButton(m_coverColorBtn, c);
            updateSummaryAndPreview();
        }
    });
    covSwLay->addWidget(m_coverColorBtn);
    covSwLay->addStretch(1);
    covForm->addRow(tr("Cover Color"), covSwatches);

    // Typography & Text Color
    auto *typoRow = new QWidget(covCard);
    auto *typoLay = new QHBoxLayout(typoRow);
    typoLay->setContentsMargins(0, 0, 0, 0);
    typoLay->setSpacing(8);
    m_fontStyleCombo = new QComboBox(typoRow);
    m_fontStyleCombo->addItems({tr("Modern Sans"), tr("Editorial Serif"), tr("Studio Mono")});
    m_fontStyleCombo->setCurrentIndex(m_doc.cover.fontStyle);
    connect(m_fontStyleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_doc.cover.fontStyle = idx;
        updateSummaryAndPreview();
    });
    m_textColorBtn = new QPushButton(typoRow);
    styleColorButton(m_textColorBtn, m_doc.cover.textColor);
    m_textColorBtn->setToolTip(tr("Cover Text Color"));
    connect(m_textColorBtn, &QPushButton::clicked, this, [this]() {
        const QColor c = QColorDialog::getColor(m_doc.cover.textColor, this, tr("Cover Text Color"));
        if (c.isValid()) {
            m_doc.cover.textColor = c;
            styleColorButton(m_textColorBtn, c);
            updateSummaryAndPreview();
        }
    });
    typoLay->addWidget(m_fontStyleCombo, 1);
    typoLay->addWidget(m_textColorBtn);
    covForm->addRow(tr("Typography"), typoRow);

    // Cover Artwork Picker + Fit + Opacity
    auto *artRow = new QWidget(covCard);
    auto *artLay = new QHBoxLayout(artRow);
    artLay->setContentsMargins(0, 0, 0, 0);
    artLay->setSpacing(6);
    auto *pickArtBtn = new QPushButton(tr("Choose Image / .kra…"), artRow);
    pickArtBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(pickArtBtn, &QPushButton::clicked, this, [this]() {
        const QString f = QFileDialog::getOpenFileName(
            this,
            tr("Choose Cover Artwork"),
            QString(),
            tr("Artworks & Images (*.kra *.krz *.ora *.png *.jpg *.jpeg *.webp *.bmp)"));
        if (!f.isEmpty()) {
            m_pendingCoverSourcePath = f;
            m_coverPreviewImg = MCanvasSketchbookStore::loadArtworkOrImageFile(f);
            updateSummaryAndPreview();
        }
    });
    auto *clearArtBtn = new QPushButton(tr("Clear"), artRow);
    clearArtBtn->setObjectName(QStringLiteral("mcanvasChipBtn"));
    connect(clearArtBtn, &QPushButton::clicked, this, [this]() {
        m_pendingCoverSourcePath.clear();
        m_doc.cover.coverImageRelPath.clear();
        m_coverPreviewImg = QImage();
        updateSummaryAndPreview();
    });
    m_coverImgFitCombo = new QComboBox(artRow);
    m_coverImgFitCombo->addItems({tr("Framed Inset"), tr("Full Bleed"), tr("Top Half")});
    m_coverImgFitCombo->setCurrentIndex(m_doc.cover.coverImageFit);
    connect(m_coverImgFitCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_doc.cover.coverImageFit = idx;
        updateSummaryAndPreview();
    });
    artLay->addWidget(pickArtBtn);
    artLay->addWidget(clearArtBtn);
    artLay->addWidget(m_coverImgFitCombo, 1);
    covForm->addRow(tr("Cover Art"), artRow);

    m_coverImgOpacitySlider = new QSlider(Qt::Horizontal, covCard);
    m_coverImgOpacitySlider->setRange(15, 100);
    m_coverImgOpacitySlider->setValue(qRound(m_doc.cover.coverImageOpacity * 100.0));
    connect(m_coverImgOpacitySlider, &QSlider::valueChanged, this, [this](int v) {
        m_doc.cover.coverImageOpacity = v / 100.0;
        updateSummaryAndPreview();
    });
    covForm->addRow(tr("Art Opacity"), m_coverImgOpacitySlider);

    // Elastic Band & Ribbon Bookmark
    auto *accRow = new QWidget(covCard);
    auto *accLay = new QHBoxLayout(accRow);
    accLay->setContentsMargins(0, 0, 0, 0);
    accLay->setSpacing(10);
    m_elasticBandCheck = new QCheckBox(tr("Elastic Strap"), accRow);
    m_elasticBandCheck->setChecked(m_doc.cover.showElasticBand);
    connect(m_elasticBandCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_doc.cover.showElasticBand = on;
        updateSummaryAndPreview();
    });
    m_ribbonCheck = new QCheckBox(tr("Ribbon Bookmark"), accRow);
    m_ribbonCheck->setChecked(m_doc.cover.showRibbon);
    connect(m_ribbonCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_doc.cover.showRibbon = on;
        updateSummaryAndPreview();
    });
    m_ribbonColorBtn = new QPushButton(accRow);
    styleColorButton(m_ribbonColorBtn, m_doc.cover.ribbonColor);
    m_ribbonColorBtn->setToolTip(tr("Ribbon Color"));
    connect(m_ribbonColorBtn, &QPushButton::clicked, this, [this]() {
        const QColor c = QColorDialog::getColor(m_doc.cover.ribbonColor, this, tr("Ribbon Bookmark Color"));
        if (c.isValid()) {
            m_doc.cover.ribbonColor = c;
            styleColorButton(m_ribbonColorBtn, c);
            updateSummaryAndPreview();
        }
    });
    accLay->addWidget(m_elasticBandCheck);
    accLay->addWidget(m_ribbonCheck);
    accLay->addWidget(m_ribbonColorBtn);
    accLay->addStretch(1);
    covForm->addRow(tr("Details"), accRow);

    covOuter->addWidget(covCard);
    covOuter->addStretch(1);
    covScroll->setWidget(covPage);
    m_tabs->addWidget(covScroll);

    m_tabs->setCurrentIndex(qBound(0, initialTab, 2));
    root->addWidget(m_tabs, 1);

    // ===== Bottom Summary & Action Row =====
    m_summaryLabel = new QLabel(frame);
    m_summaryLabel->setStyleSheet(QStringLiteral(
        "color: #AEAEB2; font-size: 11px; background: transparent; border: none;"));
    root->addWidget(m_summaryLabel);

    auto *btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    auto *cancelBtn = new QPushButton(tr("Cancel"), frame);
    cancelBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    auto *okBtn = new QPushButton(creatingNew ? tr("Create Sketchbook") : tr("Apply Changes"), frame);
    okBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    okBtn->setDefault(true);
    connect(okBtn, &QPushButton::clicked, this, [this]() {
        m_doc.unitIndex = m_currentUnit;
        m_doc.dpi = m_dpiSpin->value();
        m_doc.pageWidthPx = qBound(100, qRound(unitToPixels(m_widthSpin->value(), m_currentUnit, m_doc.dpi)), 20000);
        m_doc.pageHeightPx = qBound(100, qRound(unitToPixels(m_heightSpin->value(), m_currentUnit, m_doc.dpi)), 20000);
        if (m_doc.cover.title.trimmed().isEmpty()) {
            m_doc.cover.title = tr("My Sketchbook");
        }
        accept();
    });

    btnRow->addWidget(cancelBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(okBtn);
    root->addLayout(btnRow);

    updateSummaryAndPreview();
}

int MCanvasSketchbookPropertiesDialog::initialPageCount() const
{
    return m_initialPagesSpin ? m_initialPagesSpin->value() : m_doc.pages.size();
}

void MCanvasSketchbookPropertiesDialog::applyPageSizePreset(int wPx, int hPx, double dpi)
{
    m_updatingSpins = true;
    m_dpiSpin->setValue(dpi);
    m_widthSpin->setValue(pixelsToUnit(wPx, m_currentUnit, dpi));
    m_heightSpin->setValue(pixelsToUnit(hPx, m_currentUnit, dpi));
    m_updatingSpins = false;
    updateSummaryAndPreview();
}

void MCanvasSketchbookPropertiesDialog::onUnitChanged(int newUnit)
{
    const qreal dpi = m_dpiSpin->value();
    const qreal wPx = unitToPixels(m_widthSpin->value(), m_currentUnit, dpi);
    const qreal hPx = unitToPixels(m_heightSpin->value(), m_currentUnit, dpi);
    m_currentUnit = qBound(0, newUnit, 3);
    m_updatingSpins = true;
    m_widthSpin->setDecimals(m_currentUnit == 0 ? 0 : 2);
    m_heightSpin->setDecimals(m_currentUnit == 0 ? 0 : 2);
    m_widthSpin->setValue(pixelsToUnit(wPx, m_currentUnit, dpi));
    m_heightSpin->setValue(pixelsToUnit(hPx, m_currentUnit, dpi));
    m_updatingSpins = false;
    updateSummaryAndPreview();
}

void MCanvasSketchbookPropertiesDialog::onSwapDimensions()
{
    m_updatingSpins = true;
    const double w = m_widthSpin->value();
    const double h = m_heightSpin->value();
    m_widthSpin->setValue(h);
    m_heightSpin->setValue(w);
    m_updatingSpins = false;
    updateSummaryAndPreview();
}

void MCanvasSketchbookPropertiesDialog::refreshCoverPreviewImage()
{
    if (!m_pendingCoverSourcePath.isEmpty()) {
        m_coverPreviewImg = MCanvasSketchbookStore::loadArtworkOrImageFile(m_pendingCoverSourcePath);
    } else if (!m_doc.cover.coverImageRelPath.isEmpty()) {
        m_coverPreviewImg = MCanvasSketchbookStore::loadArtworkOrImageFile(
            m_doc.assetAbsolutePath(m_doc.cover.coverImageRelPath));
    } else {
        m_coverPreviewImg = QImage();
    }
}

void MCanvasSketchbookPropertiesDialog::updateSummaryAndPreview()
{
    if (m_updatingSpins) return;
    const double dpi = m_dpiSpin->value();
    m_doc.dpi = dpi;
    m_doc.pageWidthPx = qBound(100, qRound(unitToPixels(m_widthSpin->value(), m_currentUnit, dpi)), 20000);
    m_doc.pageHeightPx = qBound(100, qRound(unitToPixels(m_heightSpin->value(), m_currentUnit, dpi)), 20000);

    const QString modeStr = (m_doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread)
                                ? tr("Two-Page Spread") : tr("Single Page");
    m_summaryLabel->setText(tr("Page: %1 × %2 px · %3 ppi · %4 · %5")
                                .arg(m_doc.pageWidthPx)
                                .arg(m_doc.pageHeightPx)
                                .arg(QString::number(dpi, 'f', 0))
                                .arg(modeStr, MCanvasSketchbookStore::flipDirectionLabel(m_doc.flipDir)));
    if (m_coverPreviewWidget) {
        m_coverPreviewWidget->update();
    }
}

bool MCanvasSketchbookPropertiesDialog::eventFilter(QObject *watched, QEvent *event)
{
#ifndef Q_OS_ANDROID
    if (watched == m_dragHeader && event->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && windowHandle()) {
            windowHandle()->startSystemMove();
            return true;
        }
    }
#endif
    return QDialog::eventFilter(watched, event);
}

// =============================================================================
// Export Options Dialog (PDF & Web Flipbook)
// =============================================================================
MCanvasSketchbookExportDialog::MCanvasSketchbookExportDialog(Mode mode,
                                                             const MCanvasSketchbookDoc &doc,
                                                             QWidget *parent)
    : QDialog(parent)
    , m_mode(mode)
{
    setWindowTitle(mode == PdfMode ? tr("Export Sketchbook as PDF") : tr("Export Sketchbook for Web"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setModal(true);
    setProperty("mcanvasDecorated", true);
    setProperty("mcanvasFrameless", true);
    resize(420, mode == PdfMode ? 330 : 240);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("mcanvasDialogFrame"));
    outer->addWidget(frame);

    auto *root = new QVBoxLayout(frame);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    auto *title = new QLabel(mode == PdfMode ? tr("Export PDF") : tr("Export Interactive Web Book"), frame);
    title->setStyleSheet(QStringLiteral("color:#FFFFFF; font-size:17px; font-weight:700; background:transparent; border:none;"));
    root->addWidget(title);

    auto *card = new QFrame(frame);
    card->setObjectName(QStringLiteral("mcanvasCard"));
    auto *lay = new QVBoxLayout(card);
    lay->setContentsMargins(14, 14, 14, 14);
    lay->setSpacing(10);

    if (mode == PdfMode) {
        m_spreadsCheck = new QCheckBox(tr("Export as Two-Page Spreads"), card);
        m_spreadsCheck->setChecked(doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread);
        m_spreadsCheck->setEnabled(doc.layoutMode == MCanvasBookLayoutMode::TwoPageSpread);
        lay->addWidget(m_spreadsCheck);

        m_coverCheck = new QCheckBox(tr("Include Designed Front Cover"), card);
        m_coverCheck->setChecked(true);
        lay->addWidget(m_coverCheck);

        m_spineCheck = new QCheckBox(tr("Include Paper Texture & Spine Shading"), card);
        m_spineCheck->setChecked(true);
        lay->addWidget(m_spineCheck);

        m_pageNumCheck = new QCheckBox(tr("Include Page Numbers"), card);
        m_pageNumCheck->setChecked(true);
        lay->addWidget(m_pageNumCheck);

        auto *dpiRow = new QHBoxLayout();
        dpiRow->addWidget(new QLabel(tr("Export Resolution:"), card));
        m_dpiCombo = new QComboBox(card);
        m_dpiCombo->addItem(tr("150 DPI (Web / Fast)"), 150);
        m_dpiCombo->addItem(tr("300 DPI (Print Quality)"), 300);
        m_dpiCombo->setCurrentIndex(1);
        dpiRow->addWidget(m_dpiCombo, 1);
        lay->addLayout(dpiRow);
    } else {
        auto *info = new QLabel(
            tr("Generates a responsive interactive HTML5 flipbook with 3D page turns, animated GIFs, and native HTML5 video playback."),
            card);
        info->setWordWrap(true);
        info->setStyleSheet(QStringLiteral("color:#AEAEB2; font-size:12px; background:transparent; border:none;"));
        lay->addWidget(info);

        m_webFormatCombo = new QComboBox(card);
        m_webFormatCombo->addItem(tr("Single Self-Contained .html File (share anywhere)"), true);
        m_webFormatCombo->addItem(tr("Web Folder (index.html + assets/ — best for hosting & large videos)"), false);
        lay->addWidget(m_webFormatCombo);
    }
    root->addWidget(card, 1);

    auto *btnRow = new QHBoxLayout();
    auto *cancelBtn = new QPushButton(tr("Cancel"), frame);
    cancelBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    auto *goBtn = new QPushButton(mode == PdfMode ? tr("Choose PDF Location…") : tr("Choose Export Location…"), frame);
    goBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    goBtn->setDefault(true);
    connect(goBtn, &QPushButton::clicked, this, &QDialog::accept);

    btnRow->addWidget(cancelBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(goBtn);
    root->addLayout(btnRow);
}

MCanvasSketchbookExport::PdfExportOptions MCanvasSketchbookExportDialog::pdfOptions() const
{
    MCanvasSketchbookExport::PdfExportOptions o;
    if (m_spreadsCheck) o.twoPageSpreads = m_spreadsCheck->isChecked();
    if (m_coverCheck) o.includeCover = m_coverCheck->isChecked();
    if (m_spineCheck) o.includeSpineShading = m_spineCheck->isChecked();
    if (m_pageNumCheck) o.includePageNumbers = m_pageNumCheck->isChecked();
    if (m_dpiCombo) o.dpi = m_dpiCombo->currentData().toInt();
    return o;
}

MCanvasSketchbookExport::WebExportOptions MCanvasSketchbookExportDialog::webOptions() const
{
    MCanvasSketchbookExport::WebExportOptions o;
    if (m_webFormatCombo) o.singleFileHtml = m_webFormatCombo->currentData().toBool();
    return o;
}

// ============================================================================
// MCanvasDocumentPagePropertiesDialog (Sketchbook-like Page Properties for Normal Docs)
// ============================================================================

namespace {

class LiveDocumentPagePreviewWidget : public QWidget
{
public:
    explicit LiveDocumentPagePreviewWidget(const MCanvasDocumentPageProps *props,
                                           QWidget *parent = nullptr)
        : QWidget(parent)
        , m_props(props)
    {
        setMinimumSize(180, 195);
        setMaximumHeight(210);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.fillRect(rect(), QColor("#121218"));

        if (!m_props) return;
        const qreal aspect = qBound(0.45,
                                    qreal(qMax(1, m_props->widthPx)) / qreal(qMax(1, m_props->heightPx)),
                                    2.1);
        const qreal availW = width() - 40.0;
        const qreal availH = height() - 28.0;
        qreal pw = availH * aspect;
        qreal ph = availH;
        if (pw > availW) {
            pw = availW;
            ph = pw / aspect;
        }
        const QRectF pageRect((width() - pw) * 0.5, (height() - ph) * 0.5, pw, ph);

        // Soft drop shadow
        p.fillRect(pageRect.translated(4.0, 5.0), QColor(0, 0, 0, 115));

        if (!m_props->enablePaperLayer) {
            // Transparency checkerboard preview
            p.save();
            p.setClipRect(pageRect);
            const int cell = 10;
            for (int y = int(pageRect.top()); y < int(pageRect.bottom()) + cell; y += cell) {
                for (int x = int(pageRect.left()); x < int(pageRect.right()) + cell; x += cell) {
                    const bool alt = (((x - int(pageRect.left())) / cell) + ((y - int(pageRect.top())) / cell)) % 2 == 0;
                    p.fillRect(QRect(x, y, cell, cell), alt ? QColor("#3A3A44") : QColor("#26262E"));
                }
            }
            p.restore();
            p.setPen(QPen(QColor(255, 255, 255, 55), 1.0));
            p.drawRect(pageRect);
            return;
        }

        // Render authentic sketchbook paper stock + grain + template preview
        MCanvasSketchbookDoc tmp;
        tmp.pageWidthPx = qMax(100, m_props->widthPx);
        tmp.pageHeightPx = qMax(100, m_props->heightPx);
        tmp.paperColor = m_props->paperColor;
        tmp.paperGrain = m_props->paperGrain;
        tmp.roundedCorners = false;
        MCanvasSketchbookPage pg;
        pg.id = QStringLiteral("preview");
        pg.useCustomBg = true;
        pg.customBgColor = m_props->paperColor;
        pg.showPaperGrain = m_props->paperGrain;
        pg.paperTemplate = m_props->paperTemplate;
        tmp.pages.append(pg);

        const QSize renderSz(qBound(120, qRound(pw * 2.0), 720),
                             qBound(120, qRound(ph * 2.0), 720));
        const QImage previewImg = MCanvasSketchbookRender::renderPageBackgroundImage(tmp, 0, renderSz);
        if (!previewImg.isNull()) {
            p.drawImage(pageRect, previewImg);
        } else {
            p.fillRect(pageRect, m_props->paperColor);
        }
        p.setPen(QPen(QColor(255, 255, 255, 50), 1.0));
        p.drawRect(pageRect);
    }

private:
    const MCanvasDocumentPageProps *m_props {nullptr};
};

} // namespace

MCanvasDocumentPagePropertiesDialog::MCanvasDocumentPagePropertiesDialog(
    const MCanvasDocumentPageProps &initialProps,
    QWidget *parent)
    : QDialog(parent)
    , m_props(initialProps)
    , m_currentUnit(qBound(0, initialProps.unitIndex, 3))
{
    setWindowTitle(tr("Page Properties"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setModal(true);
    setProperty("mcanvasDecorated", true);
    setProperty("mcanvasFrameless", true);
    resize(590, 660);
    setMinimumSize(440, 520);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("mcanvasDialogFrame"));
    outer->addWidget(frame);

    auto *root = new QVBoxLayout(frame);
    root->setContentsMargins(20, 16, 20, 18);
    root->setSpacing(12);

    // ===== Draggable Header =====
    m_dragHeader = new QWidget(frame);
    m_dragHeader->setCursor(Qt::OpenHandCursor);
    m_dragHeader->installEventFilter(this);
    auto *topRow = new QHBoxLayout(m_dragHeader);
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(10);

    auto *heading = new QLabel(tr("Page Properties"), m_dragHeader);
    heading->setStyleSheet(QStringLiteral(
        "color: #FFFFFF; font-size: 18px; font-weight: 700; background: transparent; border: none;"));
    topRow->addWidget(heading);
    topRow->addStretch(1);

    const bool isLight = (MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight);
    auto *closeBtn = new QToolButton(m_dragHeader);
    closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
    closeBtn->setCursor(Qt::ArrowCursor);
    closeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), isLight, 16));
    closeBtn->setIconSize(QSize(16, 16));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    connect(closeBtn, &QToolButton::clicked, this, &QDialog::reject);
    topRow->addWidget(closeBtn);
    root->addWidget(m_dragHeader);

    // ===== Segmented Tabs: Paper & Guides | Page Size & DPI =====
    auto *segFrame = new QFrame(frame);
    segFrame->setStyleSheet(QStringLiteral(
        "QFrame { background-color: #0E0E13; border: 1px solid rgba(255,255,255,14); border-radius: 12px; }"));
    auto *segLayout = new QHBoxLayout(segFrame);
    segLayout->setContentsMargins(4, 4, 4, 4);
    segLayout->setSpacing(4);

    auto *tabGroup = new QButtonGroup(this);
    tabGroup->setExclusive(true);
    const QStringList tabTitles = {tr("Paper && Guides"), tr("Page Size && DPI")};
    for (int i = 0; i < tabTitles.size(); ++i) {
        auto *btn = new QPushButton(tabTitles[i], segFrame);
        btn->setObjectName(QStringLiteral("mcanvasSegBtn"));
        btn->setCheckable(true);
        if (i == 0) btn->setChecked(true);
        tabGroup->addButton(btn, i);
        segLayout->addWidget(btn, 1);
    }
    root->addWidget(segFrame);

    m_tabs = new QStackedWidget(frame);
    connect(tabGroup, &QButtonGroup::idClicked, m_tabs, &QStackedWidget::setCurrentIndex);

    // =========================================================================
    // TAB 0: PAPER STOCK, GRAIN & TEMPLATES (with live preview)
    // =========================================================================
    auto *paperScroll = new QScrollArea(m_tabs);
    paperScroll->setWidgetResizable(true);
    paperScroll->setFrameShape(QFrame::NoFrame);
    paperScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    auto *paperPage = new QWidget(paperScroll);
    auto *paperLayout = new QVBoxLayout(paperPage);
    paperLayout->setContentsMargins(2, 4, 6, 4);
    paperLayout->setSpacing(10);

    auto *previewCard = new QFrame(paperPage);
    previewCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *prevLay = new QVBoxLayout(previewCard);
    prevLay->setContentsMargins(8, 8, 8, 8);
    m_pagePreviewWidget = new LiveDocumentPagePreviewWidget(&m_props, previewCard);
    prevLay->addWidget(m_pagePreviewWidget);
    paperLayout->addWidget(previewCard);

    paperLayout->addWidget(makeSectionTitle(tr("Paper Stock & Color"), paperPage));
    auto *stockCard = new QFrame(paperPage);
    stockCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *stockV = new QVBoxLayout(stockCard);
    stockV->setContentsMargins(14, 12, 14, 12);
    stockV->setSpacing(10);

    m_enablePaperCheck = new QCheckBox(tr("Use Sketchbook Paper Background Layer (locked bottom layer)"), stockCard);
    m_enablePaperCheck->setChecked(m_props.enablePaperLayer);
    connect(m_enablePaperCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_props.enablePaperLayer = on;
        if (m_paperColorBtn) m_paperColorBtn->setEnabled(on);
        if (m_paperGrainCheck) m_paperGrainCheck->setEnabled(on);
        updateSummaryAndPreview();
    });
    stockV->addWidget(m_enablePaperCheck);

    auto *swatchRow = new QHBoxLayout();
    swatchRow->setSpacing(8);
    const QList<QPair<QString, QColor>> paperSwatches = {
        {tr("Pure White"),    QColor("#FFFFFF")},
        {tr("Natural White"), QColor("#FAF9F6")},
        {tr("Warm Cream"),    QColor("#F4EFE6")},
        {tr("Aged Ivory"),    QColor("#EAE0CC")},
        {tr("Kraft Tan"),     QColor("#D6BE99")},
        {tr("Toned Gray"),    QColor("#CFCFD4")},
        {tr("Charcoal"),      QColor("#1E1E26")},
    };
    for (const auto &sw : paperSwatches) {
        auto *b = new QPushButton(stockCard);
        b->setToolTip(sw.first);
        b->setFixedSize(28, 28);
        b->setStyleSheet(QStringLiteral(
            "QPushButton { background:%1; border:2px solid rgba(255,255,255,60); border-radius:14px; }"
            "QPushButton:hover { border-color:#FFFFFF; }").arg(sw.second.name()));
        connect(b, &QPushButton::clicked, this, [this, col = sw.second]() {
            m_props.enablePaperLayer = true;
            if (m_enablePaperCheck) m_enablePaperCheck->setChecked(true);
            m_props.paperColor = col;
            styleColorButton(m_paperColorBtn, col);
            updateSummaryAndPreview();
        });
        swatchRow->addWidget(b);
    }
    m_paperColorBtn = new QPushButton(tr("Custom…"), stockCard);
    styleColorButton(m_paperColorBtn, m_props.paperColor);
    m_paperColorBtn->setEnabled(m_props.enablePaperLayer);
    connect(m_paperColorBtn, &QPushButton::clicked, this, [this]() {
        const QColor c = QColorDialog::getColor(m_props.paperColor, this, tr("Paper Color"));
        if (c.isValid()) {
            m_props.paperColor = c;
            styleColorButton(m_paperColorBtn, c);
            updateSummaryAndPreview();
        }
    });
    swatchRow->addWidget(m_paperColorBtn);
    swatchRow->addStretch(1);
    stockV->addLayout(swatchRow);

    m_paperGrainCheck = new QCheckBox(tr("Subtle paper grain / tooth texture"), stockCard);
    m_paperGrainCheck->setChecked(m_props.paperGrain);
    m_paperGrainCheck->setEnabled(m_props.enablePaperLayer);
    connect(m_paperGrainCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_props.paperGrain = on;
        updateSummaryAndPreview();
    });
    stockV->addWidget(m_paperGrainCheck);
    paperLayout->addWidget(stockCard);

    paperLayout->addWidget(makeSectionTitle(tr("Paper Template & Guides"), paperPage));
    auto *tplCard = new QFrame(paperPage);
    tplCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *tplGrid = new QGridLayout(tplCard);
    tplGrid->setContentsMargins(12, 12, 12, 12);
    tplGrid->setSpacing(6);

    m_templateGroup = new QButtonGroup(this);
    m_templateGroup->setExclusive(true);
    const QList<QPair<MCanvasPaperTemplate, QString>> templates = {
        {MCanvasPaperTemplate::Blank,         tr("Blank Paper")},
        {MCanvasPaperTemplate::DotGrid,       tr("Dot Grid")},
        {MCanvasPaperTemplate::SquareGrid,    tr("Graph Grid")},
        {MCanvasPaperTemplate::Lined,         tr("Ruled Lined")},
        {MCanvasPaperTemplate::Isometric,     tr("Isometric Grid")},
        {MCanvasPaperTemplate::Storyboard2x2, tr("Storyboard 2×2")},
        {MCanvasPaperTemplate::Comic3Panel,   tr("Comic 3-Panel")},
    };
    for (int i = 0; i < templates.size(); ++i) {
        auto *btn = new QPushButton(templates[i].second, tplCard);
        btn->setObjectName(QStringLiteral("mcanvasChipBtn"));
        btn->setCheckable(true);
        btn->setChecked(m_props.paperTemplate == templates[i].first);
        m_templateGroup->addButton(btn, int(templates[i].first));
        tplGrid->addWidget(btn, i / 3, i % 3);
    }
    connect(m_templateGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_props.enablePaperLayer = true;
        if (m_enablePaperCheck) m_enablePaperCheck->setChecked(true);
        m_props.paperTemplate = static_cast<MCanvasPaperTemplate>(qBound(0, id, 6));
        updateSummaryAndPreview();
    });
    paperLayout->addWidget(tplCard);

    paperLayout->addStretch(1);
    paperScroll->setWidget(paperPage);
    m_tabs->addWidget(paperScroll);

    // =========================================================================
    // TAB 1: PAGE SIZE, UNITS, DPI & RESIZE MODE
    // =========================================================================
    auto *sizeScroll = new QScrollArea(m_tabs);
    sizeScroll->setWidgetResizable(true);
    sizeScroll->setFrameShape(QFrame::NoFrame);
    sizeScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    auto *sizePage = new QWidget(sizeScroll);
    auto *sizeLayout = new QVBoxLayout(sizePage);
    sizeLayout->setContentsMargins(2, 4, 6, 4);
    sizeLayout->setSpacing(10);

    sizeLayout->addWidget(makeSectionTitle(tr("Page Size Presets"), sizePage));
    auto *presetGrid = new QGridLayout();
    presetGrid->setSpacing(6);

    const QSize screenSz = screen() ? screen()->geometry().size() : QSize(1920, 1080);
    struct PresetDef { QString label; int w; int h; double dpi; };
    const QList<PresetDef> presets = {
        {tr("Moleskine Portrait"),  1600, 2200, 300.0},
        {tr("Moleskine Landscape"), 2200, 1600, 300.0},
        {tr("Square 2K"),           2048, 2048, 300.0},
        {tr("Portrait 4:5"),        1600, 2000, 300.0},
        {tr("A5 300 DPI"),          1748, 2480, 300.0},
        {tr("A4 300 DPI"),          2480, 3508, 300.0},
        {tr("A3 300 DPI"),          3508, 4961, 300.0},
        {tr("Comic US"),            2063, 3075, 300.0},
        {tr("Manga B5"),            2150, 3035, 300.0},
        {tr("HD 1080p"),            1920, 1080, 150.0},
        {tr("4K UHD"),              3840, 2160, 150.0},
        {tr("Screen"), screenSz.width(), screenSz.height(), 150.0},
    };
    for (int i = 0; i < presets.size(); ++i) {
        const auto &pr = presets[i];
        auto *chip = new QPushButton(pr.label, sizePage);
        chip->setObjectName(QStringLiteral("mcanvasChipBtn"));
        connect(chip, &QPushButton::clicked, this, [this, pr]() {
            applySizePreset(pr.w, pr.h, pr.dpi);
        });
        presetGrid->addWidget(chip, i / 3, i % 3);
    }
    sizeLayout->addLayout(presetGrid);

    sizeLayout->addWidget(makeSectionTitle(tr("Custom Page Dimensions"), sizePage));
    auto *dimCard = new QFrame(sizePage);
    dimCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *dimGrid = new QGridLayout(dimCard);
    dimGrid->setContentsMargins(14, 14, 14, 14);
    dimGrid->setSpacing(10);

    m_widthSpin = new QDoubleSpinBox(dimCard);
    m_widthSpin->setRange(1.0, 20000.0);
    m_widthSpin->setDecimals(m_currentUnit == 0 ? 0 : 2);
    m_widthSpin->setValue(pixelsToUnit(m_props.widthPx, m_currentUnit, m_props.dpi));

    m_heightSpin = new QDoubleSpinBox(dimCard);
    m_heightSpin->setRange(1.0, 20000.0);
    m_heightSpin->setDecimals(m_currentUnit == 0 ? 0 : 2);
    m_heightSpin->setValue(pixelsToUnit(m_props.heightPx, m_currentUnit, m_props.dpi));

    auto *swapBtn = new QPushButton(QStringLiteral("⇄"), dimCard);
    swapBtn->setFixedSize(40, 34);
    swapBtn->setToolTip(tr("Swap Width and Height"));
    connect(swapBtn, &QPushButton::clicked, this, &MCanvasDocumentPagePropertiesDialog::onSwapDimensions);

    m_unitCombo = new QComboBox(dimCard);
    m_unitCombo->addItems({tr("Pixels (px)"), tr("Inches (in)"), tr("Centimeters (cm)"), tr("Millimeters (mm)")});
    m_unitCombo->setCurrentIndex(m_currentUnit);
    connect(m_unitCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MCanvasDocumentPagePropertiesDialog::onUnitChanged);

    m_dpiSpin = new QDoubleSpinBox(dimCard);
    m_dpiSpin->setRange(36.0, 2400.0);
    m_dpiSpin->setDecimals(1);
    m_dpiSpin->setValue(m_props.dpi);
    m_dpiSpin->setSuffix(QStringLiteral(" ppi"));

    m_resizeModeCombo = new QComboBox(dimCard);
    m_resizeModeCombo->addItem(tr("Crop / Expand Canvas (Center)"), 0);
    m_resizeModeCombo->addItem(tr("Scale Artwork to New Size"), 1);
    m_resizeModeCombo->setCurrentIndex(qBound(0, m_props.resizeMode, 1));
    connect(m_resizeModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_props.resizeMode = qBound(0, idx, 1);
    });

    dimGrid->addWidget(new QLabel(tr("Width"), dimCard), 0, 0);
    dimGrid->addWidget(new QLabel(tr("Height"), dimCard), 0, 2);
    dimGrid->addWidget(m_widthSpin, 1, 0);
    dimGrid->addWidget(swapBtn, 1, 1);
    dimGrid->addWidget(m_heightSpin, 1, 2);
    dimGrid->addWidget(new QLabel(tr("Units"), dimCard), 2, 0);
    dimGrid->addWidget(new QLabel(tr("Resolution"), dimCard), 2, 2);
    dimGrid->addWidget(m_unitCombo, 3, 0);
    dimGrid->addWidget(m_dpiSpin, 3, 2);
    dimGrid->addWidget(new QLabel(tr("When Size Changes"), dimCard), 4, 0, 1, 3);
    dimGrid->addWidget(m_resizeModeCombo, 5, 0, 1, 3);
    dimGrid->setColumnStretch(0, 1);
    dimGrid->setColumnStretch(2, 1);
    sizeLayout->addWidget(dimCard);

    connect(m_widthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &MCanvasDocumentPagePropertiesDialog::updateSummaryAndPreview);
    connect(m_heightSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &MCanvasDocumentPagePropertiesDialog::updateSummaryAndPreview);
    connect(m_dpiSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &MCanvasDocumentPagePropertiesDialog::updateSummaryAndPreview);

    sizeLayout->addStretch(1);
    sizeScroll->setWidget(sizePage);
    m_tabs->addWidget(sizeScroll);

    root->addWidget(m_tabs, 1);

    // ===== Summary + Footer =====
    m_summaryLabel = new QLabel(frame);
    m_summaryLabel->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 12px; padding: 2px 4px; background: transparent; border: none;"));
    root->addWidget(m_summaryLabel);

    auto *footer = new QHBoxLayout();
    footer->setSpacing(10);
    auto *cancelBtn = new QPushButton(tr("Cancel"), frame);
    cancelBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    auto *applyBtn = new QPushButton(tr("Apply Page Properties"), frame);
    applyBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    applyBtn->setDefault(true);
    connect(applyBtn, &QPushButton::clicked, this, &QDialog::accept);

    footer->addWidget(cancelBtn);
    footer->addStretch(1);
    footer->addWidget(applyBtn);
    root->addLayout(footer);

    updateSummaryAndPreview();
}

void MCanvasDocumentPagePropertiesDialog::applySizePreset(int wPx, int hPx, double dpi)
{
    m_updatingSpins = true;
    m_props.widthPx = qBound(64, wPx, 20000);
    m_props.heightPx = qBound(64, hPx, 20000);
    m_props.dpi = qBound(36.0, dpi, 2400.0);
    m_dpiSpin->setValue(m_props.dpi);
    m_widthSpin->setValue(pixelsToUnit(m_props.widthPx, m_currentUnit, m_props.dpi));
    m_heightSpin->setValue(pixelsToUnit(m_props.heightPx, m_currentUnit, m_props.dpi));
    m_updatingSpins = false;
    updateSummaryAndPreview();
}

void MCanvasDocumentPagePropertiesDialog::onUnitChanged(int newUnit)
{
    const qreal dpi = m_dpiSpin->value();
    const qreal wPx = unitToPixels(m_widthSpin->value(), m_currentUnit, dpi);
    const qreal hPx = unitToPixels(m_heightSpin->value(), m_currentUnit, dpi);
    m_currentUnit = qBound(0, newUnit, 3);
    m_props.unitIndex = m_currentUnit;

    m_updatingSpins = true;
    const int dec = (m_currentUnit == 0) ? 0 : 2;
    m_widthSpin->setDecimals(dec);
    m_heightSpin->setDecimals(dec);
    m_widthSpin->setValue(pixelsToUnit(wPx, m_currentUnit, dpi));
    m_heightSpin->setValue(pixelsToUnit(hPx, m_currentUnit, dpi));
    m_updatingSpins = false;
    updateSummaryAndPreview();
}

void MCanvasDocumentPagePropertiesDialog::onSwapDimensions()
{
    m_updatingSpins = true;
    const double w = m_widthSpin->value();
    m_widthSpin->setValue(m_heightSpin->value());
    m_heightSpin->setValue(w);
    m_updatingSpins = false;
    updateSummaryAndPreview();
}

void MCanvasDocumentPagePropertiesDialog::updateSummaryAndPreview()
{
    if (m_updatingSpins) return;
    if (m_dpiSpin && m_widthSpin && m_heightSpin) {
        m_props.dpi = qBound(36.0, m_dpiSpin->value(), 2400.0);
        m_props.widthPx = qBound(64, qRound(unitToPixels(m_widthSpin->value(), m_currentUnit, m_props.dpi)), 20000);
        m_props.heightPx = qBound(64, qRound(unitToPixels(m_heightSpin->value(), m_currentUnit, m_props.dpi)), 20000);
    }
    if (m_summaryLabel) {
        const QString paperDesc = m_props.enablePaperLayer
            ? QStringLiteral("%1%2").arg(
                  MCanvasSketchbookStore::paperTemplateLabel(m_props.paperTemplate),
                  m_props.paperGrain ? tr(" · Grain") : QString())
            : tr("Transparent Canvas");
        m_summaryLabel->setText(tr("%1 × %2 px  •  %3 ppi  •  %4")
                                    .arg(m_props.widthPx)
                                    .arg(m_props.heightPx)
                                    .arg(qRound(m_props.dpi))
                                    .arg(paperDesc));
    }
    if (m_pagePreviewWidget) {
        m_pagePreviewWidget->update();
    }
}

bool MCanvasDocumentPagePropertiesDialog::eventFilter(QObject *watched, QEvent *event)
{
#ifndef Q_OS_ANDROID
    if (watched == m_dragHeader && event->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && windowHandle()) {
            windowHandle()->startSystemMove();
            return true;
        }
    }
#endif
    return QDialog::eventFilter(watched, event);
}

// ============================================================================
// MCanvasRecentArtPickerDialog (Visual Thumbnail Grid Picker like Landing Page)
// ============================================================================

namespace {

enum PickerRoles {
    PickerRolePath     = Qt::UserRole + 201,
    PickerRoleFolder   = Qt::UserRole + 202,
    PickerRoleAnimated = Qt::UserRole + 203
};

class RecentArtCardDelegate : public QStyledItemDelegate
{
public:
    explicit RecentArtCardDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(208, 198);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRectF cardRect = QRectF(option.rect).adjusted(7, 7, -7, -7);
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool selected = option.state & QStyle::State_Selected;
        const bool isAnim = index.data(PickerRoleAnimated).toBool();
        const QColor accent = MCanvasTheme::loadConfig().accentColor;

        QPainterPath cardPath;
        cardPath.addRoundedRect(cardRect, 13.0, 13.0);
        painter->fillPath(cardPath, selected ? QColor("#252436")
                                             : (hovered ? QColor("#22222C") : QColor("#181820")));
        const QColor borderCol = selected ? accent
                                          : (hovered ? QColor(255, 255, 255, 56) : QColor(255, 255, 255, 20));
        painter->setPen(QPen(borderCol, selected ? 2.2 : 1.0));
        painter->drawPath(cardPath);

        // Thumbnail preview box
        const QRectF thumbRect(cardRect.left() + 9, cardRect.top() + 9,
                               cardRect.width() - 18, cardRect.height() - 54);
        QPainterPath thumbPath;
        thumbPath.addRoundedRect(thumbRect, 9.0, 9.0);
        painter->fillPath(thumbPath, QColor("#111116"));

        const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        if (!icon.isNull()) {
            const QPixmap pm = icon.pixmap(thumbRect.size().toSize() * 2);
            if (!pm.isNull()) {
                const QPixmap scaled = pm.scaled(thumbRect.size().toSize(),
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

        // ANIM / GIF badge in top-right corner of animated artworks
        if (isAnim) {
            const QString badge = QStringLiteral("ANIM · GIF");
            QFont bf = option.font;
            bf.setPixelSize(9);
            bf.setWeight(QFont::Bold);
            painter->setFont(bf);
            const int tw = painter->fontMetrics().horizontalAdvance(badge);
            const QRectF br(thumbRect.right() - tw - 14.0, thumbRect.top() + 6.0, tw + 10.0, 17.0);
            painter->setPen(Qt::NoPen);
            painter->setBrush(accent);
            painter->drawRoundedRect(br, 8.5, 8.5);
            painter->setPen(QColor("#FFFFFF"));
            painter->drawText(br, Qt::AlignCenter, badge);
        }

        // Selection check circle in top-left corner when selected
        if (selected) {
            const QRectF chk(thumbRect.left() + 6.0, thumbRect.top() + 6.0, 22.0, 22.0);
            painter->setPen(QPen(QColor("#FFFFFF"), 1.5));
            painter->setBrush(accent);
            painter->drawEllipse(chk);
            QFont cf = option.font;
            cf.setPixelSize(12);
            cf.setWeight(QFont::Bold);
            painter->setFont(cf);
            painter->setPen(QColor("#FFFFFF"));
            painter->drawText(chk, Qt::AlignCenter, QStringLiteral("✓"));
        }

        // Title & Folder subtitle
        const QString title = index.data(Qt::DisplayRole).toString();
        const QString folder = index.data(PickerRoleFolder).toString();

        QFont tf = option.font;
        tf.setPixelSize(12);
        tf.setWeight(QFont::DemiBold);
        painter->setFont(tf);
        painter->setPen(QColor("#F2F2F7"));
        const QRectF textR(cardRect.left() + 10, thumbRect.bottom() + 7, cardRect.width() - 20, 18);
        painter->drawText(textR, Qt::AlignLeft | Qt::AlignVCenter,
                          painter->fontMetrics().elidedText(title, Qt::ElideRight, int(textR.width())));

        if (!folder.isEmpty()) {
            QFont sf = option.font;
            sf.setPixelSize(10);
            painter->setFont(sf);
            painter->setPen(isAnim ? accent.lighter(135) : QColor("#8E8E93"));
            const QRectF subR(cardRect.left() + 10, textR.bottom(), cardRect.width() - 20, 15);
            const QString subTxt = isAnim ? QStringLiteral("Animation · %1").arg(folder) : folder;
            painter->drawText(subR, Qt::AlignLeft | Qt::AlignVCenter,
                              painter->fontMetrics().elidedText(subTxt, Qt::ElideRight, int(subR.width())));
        }

        painter->restore();
    }
};

} // namespace

MCanvasRecentArtPickerDialog::MCanvasRecentArtPickerDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Add Artwork to Sketchbook"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setModal(true);
    setProperty("mcanvasDecorated", true);
    setProperty("mcanvasFrameless", true);

    const QSize scr = screen() ? screen()->availableGeometry().size() : QSize(1280, 760);
    resize(qMin(880, qMax(520, scr.width() - 120)),
           qMin(640, qMax(420, scr.height() - 110)));
    setMinimumSize(460, 380);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("mcanvasDialogFrame"));
    outer->addWidget(frame);

    auto *root = new QVBoxLayout(frame);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(12);

    // ===== Draggable Header =====
    m_dragHeader = new QWidget(frame);
    m_dragHeader->setCursor(Qt::OpenHandCursor);
    m_dragHeader->installEventFilter(this);
    auto *topRow = new QHBoxLayout(m_dragHeader);
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(10);

    auto *heading = new QLabel(tr("Add Recent & Saved Artworks"), m_dragHeader);
    heading->setStyleSheet(QStringLiteral(
        "color: #FFFFFF; font-size: 18px; font-weight: 700; background: transparent; border: none;"));
    topRow->addWidget(heading);
    topRow->addStretch(1);

    const bool isLight = (MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight);
    auto *closeBtn = new QToolButton(m_dragHeader);
    closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
    closeBtn->setCursor(Qt::ArrowCursor);
    closeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), isLight, 16));
    closeBtn->setIconSize(QSize(16, 16));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    connect(closeBtn, &QToolButton::clicked, this, &QDialog::reject);
    topRow->addWidget(closeBtn);
    root->addWidget(m_dragHeader);

    // ===== Search Bar + Hint =====
    auto *searchRow = new QHBoxLayout();
    searchRow->setSpacing(10);
    m_searchEdit = new QLineEdit(frame);
    m_searchEdit->setPlaceholderText(tr("Search artworks by name… (animated .kra files auto-play as live GIFs)"));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &MCanvasRecentArtPickerDialog::applyFilter);
    searchRow->addWidget(m_searchEdit, 1);
    root->addLayout(searchRow);

    // ===== Thumbnail Gallery Grid (Landing Page style) =====
    m_model = new QStandardItemModel(this);
    m_gridView = new QListView(frame);
    m_gridView->setObjectName(QStringLiteral("mcanvasGalleryGrid"));
    m_gridView->setViewMode(QListView::IconMode);
    m_gridView->setResizeMode(QListView::Adjust);
    m_gridView->setMovement(QListView::Static);
    m_gridView->setWrapping(true);
    m_gridView->setUniformItemSizes(true);
    m_gridView->setSpacing(4);
    m_gridView->setMouseTracking(true);
    m_gridView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_gridView->setSelectionMode(QAbstractItemView::MultiSelection);
    m_gridView->setItemDelegate(new RecentArtCardDelegate(m_gridView));
    m_gridView->setModel(m_model);

    connect(m_gridView->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this]() { updateSelectionSummary(); });
    connect(m_gridView, &QListView::doubleClicked, this, [this](const QModelIndex &idx) {
        if (!idx.isValid()) return;
        const QString p = idx.data(PickerRolePath).toString();
        if (!p.isEmpty()) {
            m_selectedPaths = QStringList{p};
            accept();
        }
    });

    m_emptyLabel = new QLabel(
        tr("No recent or saved artworks found.\nUse Browse Files… below to pick any image, .kra, GIF, or video."),
        frame);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 14px; padding: 36px; background: #14141A; "
        "border: 1px dashed rgba(255,255,255,22); border-radius: 14px;"));

    root->addWidget(m_gridView, 1);
    root->addWidget(m_emptyLabel, 1);

    // ===== Footer =====
    auto *footer = new QHBoxLayout();
    footer->setSpacing(10);

    auto *browseBtn = new QPushButton(tr("Browse Files…"), frame);
    browseBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        m_browseRequested = true;
        reject();
    });

    m_countLabel = new QLabel(tr("Tap one or more artworks (or double-tap to add)"), frame);
    m_countLabel->setStyleSheet(QStringLiteral("color: #8E8E93; font-size: 12px; background: transparent; border: none;"));

    auto *cancelBtn = new QPushButton(tr("Cancel"), frame);
    cancelBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    m_addBtn = new QPushButton(tr("Add to Page"), frame);
    m_addBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    m_addBtn->setEnabled(false);
    connect(m_addBtn, &QPushButton::clicked, this, [this]() {
        m_selectedPaths.clear();
        const QModelIndexList sel = m_gridView->selectionModel()->selectedIndexes();
        for (const QModelIndex &idx : sel) {
            const QString p = idx.data(PickerRolePath).toString();
            if (!p.isEmpty()) m_selectedPaths.append(p);
        }
        if (!m_selectedPaths.isEmpty()) {
            accept();
        }
    });

    footer->addWidget(browseBtn);
    footer->addSpacing(6);
    footer->addWidget(m_countLabel, 1);
    footer->addWidget(cancelBtn);
    footer->addWidget(m_addBtn);
    root->addLayout(footer);

    populateArtworks();
    applyFilter(QString());
    updateSelectionSummary();
}

void MCanvasRecentArtPickerDialog::populateArtworks()
{
    m_entries.clear();
    QSet<QString> seen;

    auto canonicalKey = [](const QString &p) -> QString {
        const QFileInfo fi(p);
        const QString c = fi.canonicalFilePath();
        return c.isEmpty() ? fi.absoluteFilePath() : c;
    };
    auto isInternalBookAsset = [](const QString &p) -> bool {
        return p.contains(QStringLiteral(".mcb/")) || p.contains(QStringLiteral(".mcb\\"));
    };
    auto buildThumb = [](const QString &absPath, const QIcon &fallback) -> QIcon {
        const QImage img = MCanvasSketchbookStore::loadArtworkOrImageFile(absPath);
        if (!img.isNull()) {
            return QIcon(QPixmap::fromImage(img.scaled(320, 320, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        }
        if (!fallback.isNull()) return fallback;
        return KisIconUtils::loadIcon(QStringLiteral("image-x-generic"));
    };

    // 1. Recent Documents (from Krita's recent model)
    auto &recentModel = KisRecentDocumentsModelWrapper::instance()->model();
    for (int r = 0; r < recentModel.rowCount(); ++r) {
        const QModelIndex srcIdx = recentModel.index(r, 0);
        const QString path = srcIdx.data(Qt::ToolTipRole).toString();
        if (path.isEmpty() || isInternalBookAsset(path)) continue;
        const QFileInfo fi(path);
        if (!fi.exists() || !fi.isFile()) continue;
        const QString key = canonicalKey(path);
        if (seen.contains(key)) continue;
        seen.insert(key);

        Entry e;
        const QString title = srcIdx.data(Qt::DisplayRole).toString();
        e.title = title.isEmpty() ? fi.fileName() : title;
        e.path = fi.absoluteFilePath();
        e.folder = fi.dir().dirName();
        e.thumb = buildThumb(e.path, qvariant_cast<QIcon>(srcIdx.data(Qt::DecorationRole)));
        e.isAnimated = MCanvasSketchbookStore::isAnimatedArtworkFile(e.path);
        m_entries.append(e);
    }

    // 2. Artworks saved inside mCanvas folders (custom sync folder + default Pictures/mCanvas)
    QStringList dirs;
    const QString customSync = MCanvasTheme::loadConfig().customSyncFolder.trimmed();
    if (!customSync.isEmpty()) {
        dirs.append(QDir(customSync).filePath(QStringLiteral("Artworks")));
    }
#ifdef Q_OS_ANDROID
    QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (baseDir.isEmpty()) baseDir = QDir::homePath();
    dirs.append(baseDir + QStringLiteral("/artworks"));
#else
    QString baseDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (baseDir.isEmpty()) baseDir = QDir::homePath();
    dirs.append(baseDir + QStringLiteral("/mCanvas"));
#endif

    static const QStringList kArtFilters = {
        QStringLiteral("*.kra"), QStringLiteral("*.krz"), QStringLiteral("*.ora"),
        QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
        QStringLiteral("*.webp"), QStringLiteral("*.gif"), QStringLiteral("*.psd"),
        QStringLiteral("*.mp4"), QStringLiteral("*.webm"), QStringLiteral("*.mov")
    };

    QFileInfoList extra;
    for (const QString &dPath : dirs) {
        QDir d(dPath);
        if (!d.exists()) continue;
        const QFileInfoList files = d.entryInfoList(kArtFilters, QDir::Files | QDir::Readable, QDir::Time);
        for (const QFileInfo &fi : files) {
            const QString abs = fi.absoluteFilePath();
            if (isInternalBookAsset(abs)) continue;
            const QString key = canonicalKey(abs);
            if (seen.contains(key)) continue;
            seen.insert(key);
            extra.append(fi);
        }
    }
    std::sort(extra.begin(), extra.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified() > b.lastModified();
    });

    for (const QFileInfo &fi : extra) {
        Entry e;
        e.title = fi.fileName();
        e.path = fi.absoluteFilePath();
        e.folder = fi.dir().dirName();
        e.thumb = buildThumb(e.path, QIcon());
        e.isAnimated = MCanvasSketchbookStore::isAnimatedArtworkFile(e.path);
        m_entries.append(e);
    }
}

void MCanvasRecentArtPickerDialog::applyFilter(const QString &query)
{
    m_model->clear();
    const QString q = query.trimmed();
    for (const Entry &e : m_entries) {
        if (!q.isEmpty() &&
            !e.title.contains(q, Qt::CaseInsensitive) &&
            !e.folder.contains(q, Qt::CaseInsensitive)) {
            continue;
        }
        auto *item = new QStandardItem(e.thumb, e.title);
        item->setData(e.path, PickerRolePath);
        item->setData(e.folder, PickerRoleFolder);
        item->setData(e.isAnimated, PickerRoleAnimated);
        item->setToolTip(e.path);
        m_model->appendRow(item);
    }
    const bool empty = (m_model->rowCount() == 0);
    m_gridView->setVisible(!empty);
    m_emptyLabel->setVisible(empty);
    updateSelectionSummary();
}

void MCanvasRecentArtPickerDialog::updateSelectionSummary()
{
    const int n = m_gridView && m_gridView->selectionModel()
                      ? m_gridView->selectionModel()->selectedIndexes().size()
                      : 0;
    if (m_addBtn) {
        m_addBtn->setEnabled(n > 0);
        m_addBtn->setText(n > 1 ? tr("Add %1 Artworks to Page").arg(n) : tr("Add to Page"));
    }
    if (m_countLabel) {
        m_countLabel->setText(n > 0
            ? tr("%1 selected · double-tap any card to add immediately").arg(n)
            : tr("Tap one or more artworks (or double-tap to add)"));
    }
}

bool MCanvasRecentArtPickerDialog::eventFilter(QObject *watched, QEvent *event)
{
#ifndef Q_OS_ANDROID
    if (watched == m_dragHeader && event->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && windowHandle()) {
            windowHandle()->startSystemMove();
            return true;
        }
    }
#endif
    return QDialog::eventFilter(watched, event);
}

#include "moc_MCanvasSketchbookDialogs.cpp"
