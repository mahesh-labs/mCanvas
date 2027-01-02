/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_NEW_CANVAS_DIALOG_H
#define MCANVAS_NEW_CANVAS_DIALOG_H

#include <QColor>
#include <QDialog>
#include <QList>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QWidget;

struct MCanvasCustomTemplate {
    QString name;
    int widthPx {2048};
    int heightPx {2048};
    int unitIndex {0};
    double dpi {300.0};
    QString colorModelId {QStringLiteral("RGBA")};
    QString colorDepthId {QStringLiteral("U8")};
    QString profileName;
    int initialLayers {2};
    int bgStyleIndex {0};
    QString bgColorHex {QStringLiteral("#ffffff")};
    int bgOpacityPercent {100};
    QString title;
    QString description;
};

/**
 * Minimal, touch-friendly New Canvas dialog exposing all Krita document creation features:
 *  - Quick presets + User-saved custom templates (saves full canvas data!)
 *  - Dimensions (px / in / cm / mm), Swap orientation, DPI
 *  - Full Color Model, Bit Depth, and ICC Color Profile selection
 *  - Background Color, Opacity, Background Style (Raster / Canvas / Fill), Layers, Title & Description
 *  - Create from Clipboard + Access to Krita Templates
 */
class MCanvasNewCanvasDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MCanvasNewCanvasDialog(QWidget *parent = nullptr);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private Q_SLOTS:
    void onColorModelChanged();
    void onColorDepthChanged();
    void onUnitChanged(int newUnitIndex);
    void onSwapDimensions();
    void onPickBgColor();
    void onSaveAsTemplate();
    void onCreateCanvas();
    void onCreateFromClipboard();
    void onOpenKritaTemplates();
    void updateInfoSummary();

private:
    void populateColorModels();
    void populateColorDepths();
    void populateProfiles();
    void loadCustomTemplates();
    void saveCustomTemplates() const;
    void rebuildCustomTemplatesGrid();
    void applyCustomTemplate(const MCanvasCustomTemplate &tpl);
    void deleteCustomTemplate(int index);
    int widthInPixels() const;
    int heightInPixels() const;
    void applyPreset(const QString &name, int widthPx, int heightPx, double dpi);

    QStackedWidget *m_tabs {nullptr};

    // Custom Canvas tab
    QLineEdit *m_titleEdit {nullptr};
    QDoubleSpinBox *m_widthSpin {nullptr};
    QDoubleSpinBox *m_heightSpin {nullptr};
    QComboBox *m_unitCombo {nullptr};
    QDoubleSpinBox *m_dpiSpin {nullptr};

    QComboBox *m_modelCombo {nullptr};
    QComboBox *m_depthCombo {nullptr};
    QComboBox *m_profileCombo {nullptr};

    QSpinBox *m_layersSpin {nullptr};
    QComboBox *m_bgStyleCombo {nullptr};
    QPushButton *m_bgColorBtn {nullptr};
    QSlider *m_bgOpacitySlider {nullptr};
    QLabel *m_bgOpacityLabel {nullptr};
    QCheckBox *m_paperGrainCheck {nullptr};
    QComboBox *m_paperTemplateCombo {nullptr};
    QLineEdit *m_descEdit {nullptr};

    // Custom saved templates UI
    QWidget *m_customTplContainer {nullptr};
    QGridLayout *m_customTplGrid {nullptr};
    QLabel *m_customTplEmptyLabel {nullptr};
    QList<MCanvasCustomTemplate> m_customTemplates;

    QWidget *m_dragHeader {nullptr};
    QLabel *m_summaryLabel {nullptr};
    QColor m_bgColor {Qt::white};
    int m_lastUnitIndex {0}; // 0=px, 1=in, 2=cm, 3=mm
};

#endif // MCANVAS_NEW_CANVAS_DIALOG_H
