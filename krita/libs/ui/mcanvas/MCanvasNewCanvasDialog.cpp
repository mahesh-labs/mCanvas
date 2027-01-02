/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasNewCanvasDialog.h"
#include "MCanvasIcons.h"
#include "MCanvasSketchbookExport.h"
#include "MCanvasTheme.h"

#include "KisDocument.h"
#include "KisPart.h"
#include "dialogs/KisDlgCreateNewDocument.h"
#include "kis_annotation.h"
#include "kis_clipboard.h"
#include "kis_config.h"
#include "kis_image.h"
#include "kis_paint_device.h"
#include "kis_paint_layer.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <KoColor.h>
#include <KoColorProfile.h>
#include <KoColorSpace.h>
#include <KoColorSpaceRegistry.h>

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWindow>
#include <QtMath>

namespace {

qreal toPixels(qreal val, int unitIndex, qreal dpi)
{
    switch (unitIndex) {
    case 1: return val * dpi;               // inches
    case 2: return val * dpi / 2.54;        // cm
    case 3: return val * dpi / 25.4;        // mm
    default: return val;                    // px
    }
}

qreal fromPixels(qreal px, int unitIndex, qreal dpi)
{
    const qreal safeDpi = qMax(1.0, dpi);
    switch (unitIndex) {
    case 1: return px / safeDpi;
    case 2: return px * 2.54 / safeDpi;
    case 3: return px * 25.4 / safeDpi;
    default: return px;
    }
}

QLabel *sectionHeader(const QString &text, QWidget *parent)
{
    auto *lbl = new QLabel(text.toUpper(), parent);
    lbl->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 11px; font-weight: 700; letter-spacing: 0.9px; "
        "padding-top: 6px; background: transparent;"));
    return lbl;
}

} // namespace

MCanvasNewCanvasDialog::MCanvasNewCanvasDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("New Canvas"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setModal(true);
    resize(580, 660);
    setMinimumSize(440, 520);

    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(14, 14, 14, 14);

    auto *frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("mcanvasDialogFrame"));
    auto *shadow = new QGraphicsDropShadowEffect(frame);
    shadow->setBlurRadius(32);
    shadow->setOffset(0, 10);
    shadow->setColor(QColor(0, 0, 0, 180));
    frame->setGraphicsEffect(shadow);
    outerLayout->addWidget(frame);

    auto *root = new QVBoxLayout(frame);
    root->setContentsMargins(20, 16, 20, 18);
    root->setSpacing(14);

    // ===== Draggable Custom Header =====
    m_dragHeader = new QWidget(frame);
    m_dragHeader->setCursor(Qt::OpenHandCursor);
    m_dragHeader->installEventFilter(this);
    auto *topRow = new QHBoxLayout(m_dragHeader);
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(10);

    auto *brandLbl = new QLabel(m_dragHeader);
    QIcon brandIc(QStringLiteral(":/krita-branding.svgz"));
    if (!brandIc.isNull()) {
        brandLbl->setPixmap(brandIc.pixmap(24, 24));
    }
    brandLbl->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    topRow->addWidget(brandLbl);

    auto *heading = new QLabel(tr("New Canvas"), m_dragHeader);
    heading->setStyleSheet(QStringLiteral(
        "color: #FFFFFF; font-size: 18px; font-weight: 700; background: transparent; border: none;"));
    topRow->addWidget(heading);
    topRow->addStretch(1);

    auto *templatesBtn = new QPushButton(tr("Templates…"), m_dragHeader);
    templatesBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    templatesBtn->setCursor(Qt::ArrowCursor);
    templatesBtn->setToolTip(tr("Browse all Krita comic, animation & design templates"));
    connect(templatesBtn, &QPushButton::clicked, this, &MCanvasNewCanvasDialog::onOpenKritaTemplates);
    topRow->addWidget(templatesBtn);

    auto *closeBtn = new QToolButton(m_dragHeader);
    closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
    closeBtn->setCursor(Qt::ArrowCursor);
    closeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight, 16));
    closeBtn->setIconSize(QSize(16, 16));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    closeBtn->setToolTip(tr("Close"));
    connect(closeBtn, &QToolButton::clicked, this, &QDialog::reject);
    topRow->addWidget(closeBtn);

    root->addWidget(m_dragHeader);

    auto *segFrame = new QFrame(frame);
    segFrame->setStyleSheet(QStringLiteral(
        "QFrame { background-color: #0E0E13; border: 1px solid rgba(255,255,255,14); border-radius: 12px; }"));
    auto *segLayout = new QHBoxLayout(segFrame);
    segLayout->setContentsMargins(4, 4, 4, 4);
    segLayout->setSpacing(4);

    auto *tabGroup = new QButtonGroup(this);
    tabGroup->setExclusive(true);

    const QStringList tabLabels = {tr("Dimensions"), tr("Color && Depth"), tr("Content"), tr("Clipboard")};
    for (int i = 0; i < tabLabels.size(); ++i) {
        auto *btn = new QPushButton(tabLabels[i], segFrame);
        btn->setObjectName(QStringLiteral("mcanvasSegBtn"));
        btn->setCheckable(true);
        if (i == 0) btn->setChecked(true);
        tabGroup->addButton(btn, i);
        segLayout->addWidget(btn, 1);
    }
    root->addWidget(segFrame);

    m_tabs = new QStackedWidget(this);
    connect(tabGroup, &QButtonGroup::idClicked, m_tabs, &QStackedWidget::setCurrentIndex);

    // ===== Tab 0: Dimensions & Presets (scrollable so custom templates never clip) =====
    auto *dimScroll = new QScrollArea(this);
    dimScroll->setWidgetResizable(true);
    dimScroll->setFrameShape(QFrame::NoFrame);
    dimScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    dimScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));

    auto *dimPage = new QWidget(dimScroll);
    auto *dimLayout = new QVBoxLayout(dimPage);
    dimLayout->setContentsMargins(2, 4, 6, 4);
    dimLayout->setSpacing(10);

    dimLayout->addWidget(sectionHeader(tr("Quick Presets"), dimPage));
    auto *presetGrid = new QGridLayout();
    presetGrid->setSpacing(6);

    const QSize screenSz = screen() ? screen()->geometry().size() : QSize(1920, 1080);
    struct PresetDef { QString label; int w; int h; double dpi; };
    const QList<PresetDef> presets = {
        {tr("Screen"), screenSz.width(), screenSz.height(), 150.0},
        {tr("Square 2K"), 2048, 2048, 300.0},
        {tr("HD 1080p"), 1920, 1080, 150.0},
        {tr("4K UHD"), 3840, 2160, 150.0},
        {tr("Portrait 4:5"), 1600, 2000, 300.0},
        {tr("A4 300 DPI"), 2480, 3508, 300.0},
        {tr("A3 300 DPI"), 3508, 4961, 300.0},
        {tr("Animation HD"), 1920, 1080, 72.0},
    };
    for (int i = 0; i < presets.size(); ++i) {
        const auto &pr = presets[i];
        auto *chip = new QPushButton(pr.label, dimPage);
        chip->setObjectName(QStringLiteral("mcanvasChipBtn"));
        connect(chip, &QPushButton::clicked, this, [this, pr]() {
            applyPreset(pr.label, pr.w, pr.h, pr.dpi);
        });
        presetGrid->addWidget(chip, i / 4, i % 4);
    }
    dimLayout->addLayout(presetGrid);

    // Custom Saved Templates section
    dimLayout->addWidget(sectionHeader(tr("My Templates"), dimPage));

    m_customTplContainer = new QWidget(dimPage);
    auto *customTplOuter = new QVBoxLayout(m_customTplContainer);
    customTplOuter->setContentsMargins(0, 0, 0, 0);
    customTplOuter->setSpacing(6);

    m_customTplGrid = new QGridLayout();
    m_customTplGrid->setSpacing(6);
    customTplOuter->addLayout(m_customTplGrid);

    m_customTplEmptyLabel = new QLabel(
        tr("Save your current canvas setup as a reusable template (right-click a saved template to delete)."),
        m_customTplContainer);
    m_customTplEmptyLabel->setWordWrap(true);
    m_customTplEmptyLabel->setStyleSheet(QStringLiteral("color: #636366; font-size: 11px; padding: 2px 4px; background: transparent;"));
    customTplOuter->addWidget(m_customTplEmptyLabel);
    dimLayout->addWidget(m_customTplContainer);

    dimLayout->addWidget(sectionHeader(tr("Canvas Size"), dimPage));
    auto *sizeCard = new QFrame(dimPage);
    sizeCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *sizeGrid = new QGridLayout(sizeCard);
    sizeGrid->setContentsMargins(14, 14, 14, 14);
    sizeGrid->setSpacing(10);

    m_widthSpin = new QDoubleSpinBox(sizeCard);
    m_widthSpin->setRange(1.0, 100000.0);
    m_widthSpin->setDecimals(0);
    m_widthSpin->setValue(2048.0);

    m_heightSpin = new QDoubleSpinBox(sizeCard);
    m_heightSpin->setRange(1.0, 100000.0);
    m_heightSpin->setDecimals(0);
    m_heightSpin->setValue(2048.0);

    auto *swapBtn = new QPushButton(QStringLiteral("⇄"), sizeCard);
    swapBtn->setFixedSize(40, 36);
    swapBtn->setToolTip(tr("Swap Width and Height"));
    connect(swapBtn, &QPushButton::clicked, this, &MCanvasNewCanvasDialog::onSwapDimensions);

    m_unitCombo = new QComboBox(sizeCard);
    m_unitCombo->addItems({tr("Pixels (px)"), tr("Inches (in)"), tr("Centimeters (cm)"), tr("Millimeters (mm)")});
    connect(m_unitCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MCanvasNewCanvasDialog::onUnitChanged);

    m_dpiSpin = new QDoubleSpinBox(sizeCard);
    m_dpiSpin->setRange(1.0, 2400.0);
    m_dpiSpin->setDecimals(1);
    m_dpiSpin->setValue(300.0);
    m_dpiSpin->setSuffix(QStringLiteral(" ppi"));

    sizeGrid->addWidget(new QLabel(tr("Width"), sizeCard), 0, 0);
    sizeGrid->addWidget(new QLabel(tr("Height"), sizeCard), 0, 2);
    sizeGrid->addWidget(m_widthSpin, 1, 0);
    sizeGrid->addWidget(swapBtn, 1, 1);
    sizeGrid->addWidget(m_heightSpin, 1, 2);
    sizeGrid->addWidget(new QLabel(tr("Units"), sizeCard), 2, 0);
    sizeGrid->addWidget(new QLabel(tr("Resolution"), sizeCard), 2, 2);
    sizeGrid->addWidget(m_unitCombo, 3, 0);
    sizeGrid->addWidget(m_dpiSpin, 3, 2);
    sizeGrid->setColumnStretch(0, 1);
    sizeGrid->setColumnStretch(2, 1);

    dimLayout->addWidget(sizeCard);

    connect(m_widthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &MCanvasNewCanvasDialog::updateInfoSummary);
    connect(m_heightSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &MCanvasNewCanvasDialog::updateInfoSummary);
    connect(m_dpiSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &MCanvasNewCanvasDialog::updateInfoSummary);

    dimLayout->addStretch(1);
    dimScroll->setWidget(dimPage);
    m_tabs->addWidget(dimScroll);

    // ===== Tab 1: Color Model, Bit Depth & ICC Profile =====
    auto *colorPage = new QWidget(this);
    auto *colorLayout = new QVBoxLayout(colorPage);
    colorLayout->setContentsMargins(2, 4, 2, 4);
    colorLayout->setSpacing(10);

    colorLayout->addWidget(sectionHeader(tr("Color Space"), colorPage));
    auto *colorCard = new QFrame(colorPage);
    colorCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *colorForm = new QFormLayout(colorCard);
    colorForm->setContentsMargins(14, 14, 14, 14);
    colorForm->setSpacing(12);

    m_modelCombo = new QComboBox(colorCard);
    m_depthCombo = new QComboBox(colorCard);
    m_profileCombo = new QComboBox(colorCard);

    colorForm->addRow(tr("Color Model"), m_modelCombo);
    colorForm->addRow(tr("Bit Depth"), m_depthCombo);
    colorForm->addRow(tr("Color Profile"), m_profileCombo);

    colorLayout->addWidget(colorCard);
    colorLayout->addStretch(1);
    m_tabs->addWidget(colorPage);

    populateColorModels();
    connect(m_modelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MCanvasNewCanvasDialog::onColorModelChanged);
    connect(m_depthCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MCanvasNewCanvasDialog::onColorDepthChanged);

    // ===== Tab 2: Content & Background =====
    auto *contentPage = new QWidget(this);
    auto *contentLayout = new QVBoxLayout(contentPage);
    contentLayout->setContentsMargins(2, 4, 2, 4);
    contentLayout->setSpacing(10);

    contentLayout->addWidget(sectionHeader(tr("Document & Background"), contentPage));
    auto *contentCard = new QFrame(contentPage);
    contentCard->setObjectName(QStringLiteral("mcanvasCard"));
    auto *contentForm = new QFormLayout(contentCard);
    contentForm->setContentsMargins(14, 14, 14, 14);
    contentForm->setSpacing(12);

    KisConfig cfg(true);
    m_bgColor = cfg.defaultBackgroundColor();

    m_titleEdit = new QLineEdit(tr("Untitled Artwork"), contentCard);
    m_layersSpin = new QSpinBox(contentCard);
    m_layersSpin->setRange(1, 100);
    m_layersSpin->setValue(qMax(1, cfg.numDefaultLayers()));

    m_bgStyleCombo = new QComboBox(contentCard);
    m_bgStyleCombo->addItems({tr("As First Raster Layer"), tr("As Canvas Color"), tr("As Fill Layer")});
    m_bgStyleCombo->setCurrentIndex(cfg.defaultBackgroundStyle() == KisConfig::CANVAS_COLOR ? 1
                                    : (cfg.defaultBackgroundStyle() == KisConfig::FILL_LAYER ? 2 : 0));

    auto *bgRow = new QHBoxLayout();
    m_bgColorBtn = new QPushButton(contentCard);
    m_bgColorBtn->setFixedSize(48, 32);
    m_bgColorBtn->setStyleSheet(QStringLiteral("background-color: %1; border-radius: 8px; border: 1px solid rgba(255,255,255,60);")
                                .arg(m_bgColor.name()));
    connect(m_bgColorBtn, &QPushButton::clicked, this, &MCanvasNewCanvasDialog::onPickBgColor);

    m_bgOpacitySlider = new QSlider(Qt::Horizontal, contentCard);
    m_bgOpacitySlider->setRange(0, 100);
    m_bgOpacitySlider->setValue(qRound(cfg.defaultBackgroundOpacity() * 100.0 / 255.0));
    m_bgOpacityLabel = new QLabel(QStringLiteral("%1%").arg(m_bgOpacitySlider->value()), contentCard);
    connect(m_bgOpacitySlider, &QSlider::valueChanged, this, [this](int val) {
        m_bgOpacityLabel->setText(QStringLiteral("%1%").arg(val));
    });

    bgRow->addWidget(m_bgColorBtn);
    bgRow->addWidget(m_bgOpacitySlider, 1);
    bgRow->addWidget(m_bgOpacityLabel);

    // Quick Sketchbook Paper Stock Swatches right inside New Canvas -> Content
    auto *paperSwatchesRow = new QHBoxLayout();
    paperSwatchesRow->setSpacing(6);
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
        auto *b = new QPushButton(contentCard);
        b->setToolTip(sw.first);
        b->setFixedSize(24, 24);
        b->setStyleSheet(QStringLiteral(
            "QPushButton { background:%1; border:2px solid rgba(255,255,255,60); border-radius:12px; }"
            "QPushButton:hover { border-color:#FFFFFF; }").arg(sw.second.name()));
        connect(b, &QPushButton::clicked, this, [this, col = sw.second]() {
            m_bgColor = col;
            m_bgColorBtn->setStyleSheet(QStringLiteral(
                "background-color: %1; border-radius: 8px; border: 1px solid rgba(255,255,255,60);")
                .arg(m_bgColor.name()));
            m_bgOpacitySlider->setValue(100);
        });
        paperSwatchesRow->addWidget(b);
    }
    paperSwatchesRow->addStretch(1);

    m_paperTemplateCombo = new QComboBox(contentCard);
    m_paperTemplateCombo->addItem(tr("Blank Paper"), int(MCanvasPaperTemplate::Blank));
    m_paperTemplateCombo->addItem(tr("Dot Grid"), int(MCanvasPaperTemplate::DotGrid));
    m_paperTemplateCombo->addItem(tr("Graph Grid"), int(MCanvasPaperTemplate::SquareGrid));
    m_paperTemplateCombo->addItem(tr("Ruled Lined"), int(MCanvasPaperTemplate::Lined));
    m_paperTemplateCombo->addItem(tr("Isometric Grid"), int(MCanvasPaperTemplate::Isometric));
    m_paperTemplateCombo->addItem(tr("Storyboard 2×2"), int(MCanvasPaperTemplate::Storyboard2x2));
    m_paperTemplateCombo->addItem(tr("Comic 3-Panel"), int(MCanvasPaperTemplate::Comic3Panel));

    m_paperGrainCheck = new QCheckBox(tr("Subtle paper grain / tooth texture"), contentCard);
    m_paperGrainCheck->setChecked(false);

    m_descEdit = new QLineEdit(contentCard);
    m_descEdit->setPlaceholderText(tr("Optional artwork notes…"));

    contentForm->addRow(tr("Title"), m_titleEdit);
    contentForm->addRow(tr("Initial Layers"), m_layersSpin);
    contentForm->addRow(tr("Background Mode"), m_bgStyleCombo);
    contentForm->addRow(tr("Color & Opacity"), bgRow);
    contentForm->addRow(tr("Paper Stock"), paperSwatchesRow);
    contentForm->addRow(tr("Paper Template"), m_paperTemplateCombo);
    contentForm->addRow(QString(), m_paperGrainCheck);
    contentForm->addRow(tr("Description"), m_descEdit);

    contentLayout->addWidget(contentCard);
    contentLayout->addStretch(1);
    m_tabs->addWidget(contentPage);

    // ===== Tab 3: Create from Clipboard =====
    auto *clipPage = new QWidget(this);
    auto *clipLayout = new QVBoxLayout(clipPage);
    clipLayout->setContentsMargins(12, 20, 12, 12);
    clipLayout->setSpacing(14);
    clipLayout->setAlignment(Qt::AlignCenter);

    const bool hasClip = KisClipboard::instance()->hasImage();
    auto *clipStatus = new QLabel(
        hasClip ? tr("Image detected on your clipboard.\nTap below to create a canvas matching its exact size.")
                : tr("No image currently on clipboard.\nCopy any image to create a canvas directly from it."),
        clipPage);
    clipStatus->setAlignment(Qt::AlignCenter);
    clipStatus->setWordWrap(true);
    clipStatus->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 14px; background: transparent;"));
    clipLayout->addWidget(clipStatus);

    auto *clipBtn = new QPushButton(tr("Create Canvas from Clipboard"), clipPage);
    clipBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    clipBtn->setEnabled(hasClip);
    connect(clipBtn, &QPushButton::clicked, this, &MCanvasNewCanvasDialog::onCreateFromClipboard);
    clipLayout->addWidget(clipBtn, 0, Qt::AlignCenter);
    clipLayout->addStretch(1);
    m_tabs->addWidget(clipPage);

    root->addWidget(m_tabs, 1);

    // ===== Bottom Summary & Create Bar =====
    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setStyleSheet(QStringLiteral(
        "color: #8E8E93; font-size: 12px; padding: 2px 4px; background: transparent;"));
    root->addWidget(m_summaryLabel);

    auto *footer = new QHBoxLayout();
    footer->setSpacing(10);
    auto *cancelBtn = new QPushButton(tr("Cancel"), this);
    cancelBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    auto *saveTplBtn = new QPushButton(tr("+ Save as Template"), this);
    saveTplBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    saveTplBtn->setToolTip(tr("Save current canvas settings as a new reusable template"));
    connect(saveTplBtn, &QPushButton::clicked, this, &MCanvasNewCanvasDialog::onSaveAsTemplate);

    auto *createBtn = new QPushButton(tr("Create Canvas"), this);
    createBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    createBtn->setDefault(true);
    connect(createBtn, &QPushButton::clicked, this, &MCanvasNewCanvasDialog::onCreateCanvas);

    footer->addWidget(cancelBtn);
    footer->addWidget(saveTplBtn);
    footer->addStretch(1);
    footer->addWidget(createBtn);
    root->addLayout(footer);

    loadCustomTemplates();
    rebuildCustomTemplatesGrid();
    updateInfoSummary();
}

void MCanvasNewCanvasDialog::populateColorModels()
{
    m_modelCombo->blockSignals(true);
    m_modelCombo->clear();
    const QList<KoID> models = KoColorSpaceRegistry::instance()->colorModelsList(KoColorSpaceRegistry::OnlyUserVisible);
    int defaultIdx = 0;
    for (int i = 0; i < models.size(); ++i) {
        m_modelCombo->addItem(models[i].name(), models[i].id());
        if (models[i].id() == QStringLiteral("RGBA")) {
            defaultIdx = i;
        }
    }
    m_modelCombo->setCurrentIndex(defaultIdx);
    m_modelCombo->blockSignals(false);
    populateColorDepths();
}

void MCanvasNewCanvasDialog::populateColorDepths()
{
    m_depthCombo->blockSignals(true);
    m_depthCombo->clear();
    const QString modelId = m_modelCombo->currentData().toString();
    const QList<KoID> depths = KoColorSpaceRegistry::instance()->colorDepthList(modelId, KoColorSpaceRegistry::OnlyUserVisible);
    int defaultIdx = 0;
    for (int i = 0; i < depths.size(); ++i) {
        m_depthCombo->addItem(depths[i].name(), depths[i].id());
        if (depths[i].id() == QStringLiteral("U8")) {
            defaultIdx = i;
        }
    }
    m_depthCombo->setCurrentIndex(defaultIdx);
    m_depthCombo->blockSignals(false);
    populateProfiles();
}

void MCanvasNewCanvasDialog::populateProfiles()
{
    m_profileCombo->blockSignals(true);
    m_profileCombo->clear();
    const QString modelId = m_modelCombo->currentData().toString();
    const QString depthId = m_depthCombo->currentData().toString();
    const QString csId = KoColorSpaceRegistry::instance()->colorSpaceId(modelId, depthId);
    const QString defaultProf = KoColorSpaceRegistry::instance()->defaultProfileForColorSpace(csId);
    const QList<const KoColorProfile *> profiles = KoColorSpaceRegistry::instance()->profilesFor(csId);

    int defaultIdx = 0;
    for (int i = 0; i < profiles.size(); ++i) {
        if (!profiles[i]) continue;
        m_profileCombo->addItem(profiles[i]->name(), profiles[i]->name());
        if (profiles[i]->name() == defaultProf) {
            defaultIdx = m_profileCombo->count() - 1;
        }
    }
    if (m_profileCombo->count() > 0) {
        m_profileCombo->setCurrentIndex(defaultIdx);
    }
    m_profileCombo->blockSignals(false);
    updateInfoSummary();
}

void MCanvasNewCanvasDialog::onColorModelChanged()
{
    populateColorDepths();
}

void MCanvasNewCanvasDialog::onColorDepthChanged()
{
    populateProfiles();
}

void MCanvasNewCanvasDialog::onUnitChanged(int newUnitIndex)
{
    const qreal dpi = m_dpiSpin->value();
    const qreal wPx = toPixels(m_widthSpin->value(), m_lastUnitIndex, dpi);
    const qreal hPx = toPixels(m_heightSpin->value(), m_lastUnitIndex, dpi);

    m_lastUnitIndex = newUnitIndex;
    const int decimals = (newUnitIndex == 0) ? 0 : 2;
    m_widthSpin->setDecimals(decimals);
    m_heightSpin->setDecimals(decimals);
    m_widthSpin->setValue(fromPixels(wPx, newUnitIndex, dpi));
    m_heightSpin->setValue(fromPixels(hPx, newUnitIndex, dpi));
    updateInfoSummary();
}

void MCanvasNewCanvasDialog::onSwapDimensions()
{
    const qreal w = m_widthSpin->value();
    m_widthSpin->setValue(m_heightSpin->value());
    m_heightSpin->setValue(w);
}

void MCanvasNewCanvasDialog::onPickBgColor()
{
    const QColor chosen = QColorDialog::getColor(m_bgColor, this, tr("Canvas Background Color"));
    if (chosen.isValid()) {
        m_bgColor = chosen;
        m_bgColorBtn->setStyleSheet(QStringLiteral(
            "background-color: %1; border-radius: 8px; border: 1px solid rgba(255,255,255,60);")
            .arg(m_bgColor.name()));
    }
}

void MCanvasNewCanvasDialog::loadCustomTemplates()
{
    m_customTemplates.clear();
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    const QString raw = grp.readEntry(QStringLiteral("CustomTemplatesJson"), QString());
    if (raw.isEmpty()) {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
    if (!doc.isArray()) {
        return;
    }
    const QJsonArray arr = doc.array();
    for (const QJsonValue &val : arr) {
        if (!val.isObject()) continue;
        const QJsonObject o = val.toObject();
        MCanvasCustomTemplate tpl;
        tpl.name = o.value(QStringLiteral("name")).toString().trimmed();
        if (tpl.name.isEmpty()) continue;
        tpl.widthPx = qMax(1, o.value(QStringLiteral("widthPx")).toInt(2048));
        tpl.heightPx = qMax(1, o.value(QStringLiteral("heightPx")).toInt(2048));
        tpl.unitIndex = qBound(0, o.value(QStringLiteral("unitIndex")).toInt(0), 3);
        tpl.dpi = qBound(1.0, o.value(QStringLiteral("dpi")).toDouble(300.0), 2400.0);
        tpl.colorModelId = o.value(QStringLiteral("colorModelId")).toString(QStringLiteral("RGBA"));
        tpl.colorDepthId = o.value(QStringLiteral("colorDepthId")).toString(QStringLiteral("U8"));
        tpl.profileName = o.value(QStringLiteral("profileName")).toString();
        tpl.initialLayers = qBound(1, o.value(QStringLiteral("initialLayers")).toInt(2), 100);
        tpl.bgStyleIndex = qBound(0, o.value(QStringLiteral("bgStyleIndex")).toInt(0), 2);
        tpl.bgColorHex = o.value(QStringLiteral("bgColorHex")).toString(QStringLiteral("#ffffff"));
        tpl.bgOpacityPercent = qBound(0, o.value(QStringLiteral("bgOpacityPercent")).toInt(100), 100);
        tpl.title = o.value(QStringLiteral("title")).toString();
        tpl.description = o.value(QStringLiteral("description")).toString();
        m_customTemplates.append(tpl);
    }
}

void MCanvasNewCanvasDialog::saveCustomTemplates() const
{
    QJsonArray arr;
    for (const MCanvasCustomTemplate &tpl : m_customTemplates) {
        QJsonObject o;
        o.insert(QStringLiteral("name"), tpl.name);
        o.insert(QStringLiteral("widthPx"), tpl.widthPx);
        o.insert(QStringLiteral("heightPx"), tpl.heightPx);
        o.insert(QStringLiteral("unitIndex"), tpl.unitIndex);
        o.insert(QStringLiteral("dpi"), tpl.dpi);
        o.insert(QStringLiteral("colorModelId"), tpl.colorModelId);
        o.insert(QStringLiteral("colorDepthId"), tpl.colorDepthId);
        o.insert(QStringLiteral("profileName"), tpl.profileName);
        o.insert(QStringLiteral("initialLayers"), tpl.initialLayers);
        o.insert(QStringLiteral("bgStyleIndex"), tpl.bgStyleIndex);
        o.insert(QStringLiteral("bgColorHex"), tpl.bgColorHex);
        o.insert(QStringLiteral("bgOpacityPercent"), tpl.bgOpacityPercent);
        o.insert(QStringLiteral("title"), tpl.title);
        o.insert(QStringLiteral("description"), tpl.description);
        arr.append(o);
    }
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    grp.writeEntry(QStringLiteral("CustomTemplatesJson"),
                   QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
    grp.sync();
}

void MCanvasNewCanvasDialog::rebuildCustomTemplatesGrid()
{
    if (!m_customTplGrid) {
        return;
    }
    while (QLayoutItem *item = m_customTplGrid->takeAt(0)) {
        if (item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
    }

    const bool empty = m_customTemplates.isEmpty();
    if (m_customTplEmptyLabel) {
        m_customTplEmptyLabel->setVisible(empty);
    }

    for (int i = 0; i < m_customTemplates.size(); ++i) {
        const MCanvasCustomTemplate tpl = m_customTemplates[i];
        auto *chip = new QPushButton(tpl.name, m_customTplContainer);
        chip->setObjectName(QStringLiteral("mcanvasTemplateChipBtn"));
        chip->setToolTip(tr("%1 × %2 px  •  %3 ppi  •  %4/%5  •  %6 layers\nClick to apply • Right-click to delete")
                             .arg(tpl.widthPx)
                             .arg(tpl.heightPx)
                             .arg(qRound(tpl.dpi))
                             .arg(tpl.colorModelId, tpl.colorDepthId)
                             .arg(tpl.initialLayers));
        connect(chip, &QPushButton::clicked, this, [this, i]() {
            if (i >= 0 && i < m_customTemplates.size()) {
                applyCustomTemplate(m_customTemplates[i]);
            }
        });
        chip->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(chip, &QPushButton::customContextMenuRequested, this, [this, chip, i](const QPoint &pt) {
            QMenu menu(this);
            QAction *applyAct = menu.addAction(tr("Apply Template"));
            QAction *delAct = menu.addAction(tr("Delete Template"));
            QAction *chosen = menu.exec(chip->mapToGlobal(pt));
            if (chosen == applyAct && i >= 0 && i < m_customTemplates.size()) {
                applyCustomTemplate(m_customTemplates[i]);
            } else if (chosen == delAct) {
                deleteCustomTemplate(i);
            }
        });
        m_customTplGrid->addWidget(chip, i / 3, i % 3);
    }
}

void MCanvasNewCanvasDialog::applyCustomTemplate(const MCanvasCustomTemplate &tpl)
{
    m_dpiSpin->setValue(tpl.dpi);
    m_unitCombo->setCurrentIndex(0);
    m_widthSpin->setValue(tpl.widthPx);
    m_heightSpin->setValue(tpl.heightPx);
    if (tpl.unitIndex != 0) {
        m_unitCombo->setCurrentIndex(tpl.unitIndex);
    }

    // Color model -> bit depth -> ICC profile
    int modelIdx = m_modelCombo->findData(tpl.colorModelId);
    if (modelIdx >= 0) {
        m_modelCombo->setCurrentIndex(modelIdx);
        populateColorDepths();
    }
    int depthIdx = m_depthCombo->findData(tpl.colorDepthId);
    if (depthIdx >= 0) {
        m_depthCombo->setCurrentIndex(depthIdx);
        populateProfiles();
    }
    if (!tpl.profileName.isEmpty()) {
        int profIdx = m_profileCombo->findData(tpl.profileName);
        if (profIdx >= 0) {
            m_profileCombo->setCurrentIndex(profIdx);
        }
    }

    // Content & background
    m_layersSpin->setValue(tpl.initialLayers);
    m_bgStyleCombo->setCurrentIndex(tpl.bgStyleIndex);
    QColor bg(tpl.bgColorHex);
    if (bg.isValid()) {
        m_bgColor = bg;
        m_bgColorBtn->setStyleSheet(QStringLiteral(
            "background-color: %1; border-radius: 8px; border: 1px solid rgba(255,255,255,60);")
            .arg(m_bgColor.name()));
    }
    m_bgOpacitySlider->setValue(tpl.bgOpacityPercent);
    if (!tpl.title.isEmpty()) {
        m_titleEdit->setText(tpl.title);
    }
    m_descEdit->setText(tpl.description);

    updateInfoSummary();
}

void MCanvasNewCanvasDialog::deleteCustomTemplate(int index)
{
    if (index < 0 || index >= m_customTemplates.size()) {
        return;
    }
    m_customTemplates.removeAt(index);
    saveCustomTemplates();
    rebuildCustomTemplatesGrid();
}

void MCanvasNewCanvasDialog::onSaveAsTemplate()
{
    const QString suggested = (!m_titleEdit->text().trimmed().isEmpty()
                               && m_titleEdit->text().trimmed() != tr("Untitled Artwork"))
                                  ? m_titleEdit->text().trimmed()
                                  : QStringLiteral("%1×%2 %3ppi")
                                        .arg(widthInPixels())
                                        .arg(heightInPixels())
                                        .arg(qRound(m_dpiSpin->value()));

    bool ok = false;
    const QString name = QInputDialog::getText(
                             this,
                             tr("Save Canvas as Template"),
                             tr("Template Name:"),
                             QLineEdit::Normal,
                             suggested,
                             &ok)
                             .trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }

    MCanvasCustomTemplate tpl;
    tpl.name = name;
    tpl.widthPx = widthInPixels();
    tpl.heightPx = heightInPixels();
    tpl.unitIndex = m_unitCombo->currentIndex();
    tpl.dpi = m_dpiSpin->value();
    tpl.colorModelId = m_modelCombo->currentData().toString();
    tpl.colorDepthId = m_depthCombo->currentData().toString();
    tpl.profileName = m_profileCombo->currentData().toString();
    tpl.initialLayers = m_layersSpin->value();
    tpl.bgStyleIndex = m_bgStyleCombo->currentIndex();
    tpl.bgColorHex = m_bgColor.name();
    tpl.bgOpacityPercent = m_bgOpacitySlider->value();
    tpl.title = m_titleEdit->text().trimmed();
    tpl.description = m_descEdit->text();

    // Update existing template with same name or append new one
    bool updated = false;
    for (int i = 0; i < m_customTemplates.size(); ++i) {
        if (m_customTemplates[i].name.compare(name, Qt::CaseInsensitive) == 0) {
            m_customTemplates[i] = tpl;
            updated = true;
            break;
        }
    }
    if (!updated) {
        m_customTemplates.append(tpl);
    }

    saveCustomTemplates();
    rebuildCustomTemplatesGrid();
}

void MCanvasNewCanvasDialog::applyPreset(const QString &name, int widthPx, int heightPx, double dpi)
{
    m_dpiSpin->setValue(dpi);
    m_unitCombo->setCurrentIndex(0);
    m_widthSpin->setValue(widthPx);
    m_heightSpin->setValue(heightPx);
    if (m_titleEdit->text().isEmpty() || m_titleEdit->text() == tr("Untitled Artwork")) {
        m_titleEdit->setText(name);
    }
    updateInfoSummary();
}

int MCanvasNewCanvasDialog::widthInPixels() const
{
    return qMax(1, qRound(toPixels(m_widthSpin->value(), m_unitCombo->currentIndex(), m_dpiSpin->value())));
}

int MCanvasNewCanvasDialog::heightInPixels() const
{
    return qMax(1, qRound(toPixels(m_heightSpin->value(), m_unitCombo->currentIndex(), m_dpiSpin->value())));
}

void MCanvasNewCanvasDialog::updateInfoSummary()
{
    if (!m_summaryLabel || !m_widthSpin || !m_heightSpin || !m_dpiSpin || !m_modelCombo || !m_depthCombo) {
        return;
    }
    const int w = widthInPixels();
    const int h = heightInPixels();
    const QString model = m_modelCombo->currentText();
    const QString depth = m_depthCombo->currentText();
    m_summaryLabel->setText(tr("%1 × %2 px  •  %3 ppi  •  %4 (%5)")
                                .arg(w)
                                .arg(h)
                                .arg(qRound(m_dpiSpin->value()))
                                .arg(model, depth));
}

void MCanvasNewCanvasDialog::onCreateCanvas()
{
    KisDocument *doc = KisPart::instance()->createDocument();
    if (!doc) {
        return;
    }

    const QString modelId = m_modelCombo->currentData().toString();
    const QString depthId = m_depthCombo->currentData().toString();
    const QString profName = m_profileCombo->currentData().toString();

    const KoColorSpace *cs = KoColorSpaceRegistry::instance()->colorSpace(modelId, depthId, profName);
    if (!cs) {
        cs = KoColorSpaceRegistry::instance()->rgb8();
    }

    QColor bg = m_bgColor;
    bg.setAlpha(qRound(m_bgOpacitySlider->value() * 255.0 / 100.0));
    KoColor koBg(bg, cs);

    KisConfig::BackgroundStyle style = KisConfig::RASTER_LAYER;
    if (m_bgStyleCombo->currentIndex() == 1) {
        style = KisConfig::CANVAS_COLOR;
    } else if (m_bgStyleCombo->currentIndex() == 2) {
        style = KisConfig::FILL_LAYER;
    }

    const QString title = m_titleEdit->text().trimmed().isEmpty()
                              ? tr("Untitled Artwork")
                              : m_titleEdit->text().trimmed();

    doc->newImage(title,
                  widthInPixels(),
                  heightInPixels(),
                  cs,
                  koBg,
                  style,
                  m_layersSpin->value(),
                  m_descEdit->text(),
                  m_dpiSpin->value() / 72.0);

    // If user chose sketchbook paper grain or a paper template, generate the locked Paper Background layer & persist metadata
    const MCanvasPaperTemplate tpl = m_paperTemplateCombo
        ? static_cast<MCanvasPaperTemplate>(qBound(0, m_paperTemplateCombo->currentData().toInt(), 6))
        : MCanvasPaperTemplate::Blank;
    const bool wantGrain = m_paperGrainCheck && m_paperGrainCheck->isChecked();
    if (KisImageSP img = doc->image()) {
        QJsonObject meta;
        meta.insert(QStringLiteral("enablePaperLayer"), bg.alpha() > 0);
        meta.insert(QStringLiteral("paperColor"), m_bgColor.name());
        meta.insert(QStringLiteral("paperGrain"), wantGrain);
        meta.insert(QStringLiteral("paperTemplate"), int(tpl));
        meta.insert(QStringLiteral("unitIndex"), m_unitCombo ? m_unitCombo->currentIndex() : 0);
        img->addAnnotation(new KisAnnotation(QStringLiteral("mcanvas-page-props"),
                                             QStringLiteral("mCanvas Page Properties"),
                                             QJsonDocument(meta).toJson(QJsonDocument::Compact)));

        if (bg.alpha() > 0 && (wantGrain || tpl != MCanvasPaperTemplate::Blank) && img->root()) {
            MCanvasSketchbookDoc tmpBook;
            tmpBook.pageWidthPx = img->width();
            tmpBook.pageHeightPx = img->height();
            tmpBook.paperColor = m_bgColor;
            tmpBook.paperGrain = wantGrain;
            tmpBook.roundedCorners = false;
            MCanvasSketchbookPage tmpPg;
            tmpPg.id = QStringLiteral("new_doc_page");
            tmpPg.useCustomBg = true;
            tmpPg.customBgColor = m_bgColor;
            tmpPg.showPaperGrain = wantGrain;
            tmpPg.paperTemplate = tpl;
            tmpBook.pages.append(tmpPg);

            const QImage bgImg = MCanvasSketchbookRender::renderPageBackgroundImage(
                tmpBook, 0, QSize(img->width(), img->height()));

            KisPaintLayerSP paperLayer = new KisPaintLayer(img, QStringLiteral("Paper Background"), OPACITY_OPAQUE_U8);
            paperLayer->paintDevice()->convertFromQImage(bgImg, nullptr);
            paperLayer->setUserLocked(true);
            img->addNode(paperLayer, img->root(), KisNodeSP());

            // Hide default plain solid Background layer if created above our textured/templated Paper Background
            for (KisNodeSP ch = img->root()->firstChild(); ch; ch = ch->nextSibling()) {
                if (ch.data() != paperLayer.data() && (ch->name() == QStringLiteral("Background") || ch->name() == i18n("Background"))) {
                    ch->setVisible(false);
                }
            }
            img->refreshGraphAsync();
        }
    }

    KisConfig cfg(false);
    cfg.setNumDefaultLayers(m_layersSpin->value());
    cfg.setDefaultBackgroundOpacity(bg.alpha());
    cfg.setDefaultBackgroundColor(m_bgColor);
    cfg.setDefaultBackgroundStyle(style);

    KisPart::instance()->startCustomDocument(doc);
    accept();
}

void MCanvasNewCanvasDialog::onCreateFromClipboard()
{
    if (!KisClipboard::instance()->hasImage()) {
        return;
    }
    accept();
    auto *dlg = new KisDlgCreateNewDocument(parentWidget());
    dlg->SelectPage(KisDlgCreateNewDocument::Page::CreateFromClipboard);
    dlg->exec();
    dlg->deleteLater();
}

void MCanvasNewCanvasDialog::onOpenKritaTemplates()
{
    accept();
    auto *dlg = new KisDlgCreateNewDocument(parentWidget());
    dlg->exec();
    dlg->deleteLater();
}

bool MCanvasNewCanvasDialog::eventFilter(QObject *watched, QEvent *event)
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
