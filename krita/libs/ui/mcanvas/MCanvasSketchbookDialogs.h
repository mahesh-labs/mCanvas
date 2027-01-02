/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_SKETCHBOOK_DIALOGS_H
#define MCANVAS_SKETCHBOOK_DIALOGS_H

#include "MCanvasSketchbookExport.h"
#include "MCanvasSketchbookModel.h"

#include <QDialog>
#include <QIcon>
#include <QImage>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QStandardItemModel;
class QWidget;

/**
 * Unified minimal dialog for creating a New Sketchbook OR editing any
 * Book, Page, Layout, Flip Direction, and Cover Design properties at any time.
 */
class MCanvasSketchbookPropertiesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MCanvasSketchbookPropertiesDialog(const MCanvasSketchbookDoc &initialDoc,
                                               bool creatingNew,
                                               int activePageIndex = -1,
                                               int initialTab = 0,
                                               QWidget *parent = nullptr);

    MCanvasSketchbookDoc resultDoc() const { return m_doc; }
    int initialPageCount() const;
    QString pendingCoverImageSourcePath() const { return m_pendingCoverSourcePath; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applyPageSizePreset(int wPx, int hPx, double dpi);
    void onUnitChanged(int newUnit);
    void onSwapDimensions();
    void updateSummaryAndPreview();
    void refreshCoverPreviewImage();

    MCanvasSketchbookDoc m_doc;
    bool m_creatingNew {true};
    int m_activePageIndex {-1};
    int m_currentUnit {0};
    bool m_updatingSpins {false};
    QString m_pendingCoverSourcePath;
    QImage m_coverPreviewImg;

    QWidget *m_dragHeader {nullptr};
    QStackedWidget *m_tabs {nullptr};

    // Tab 0: Page Size (all New Canvas options)
    QDoubleSpinBox *m_widthSpin {nullptr};
    QDoubleSpinBox *m_heightSpin {nullptr};
    QComboBox *m_unitCombo {nullptr};
    QDoubleSpinBox *m_dpiSpin {nullptr};
    QLabel *m_summaryLabel {nullptr};

    // Tab 1: Layout, 4-Way Flip & Paper
    QComboBox *m_layoutCombo {nullptr};
    QComboBox *m_flipDirCombo {nullptr};
    QCheckBox *m_paperGrainCheck {nullptr};
    QCheckBox *m_roundedCornersCheck {nullptr};
    QSpinBox *m_initialPagesSpin {nullptr};
    QPushButton *m_paperColorBtn {nullptr};

    // Optional per-page override controls when editing an open sketchbook
    QCheckBox *m_pageCustomBgCheck {nullptr};
    QPushButton *m_pageCustomBgBtn {nullptr};
    QCheckBox *m_pageGrainCheck {nullptr};

    // Tab 2: Cover Designer
    QWidget *m_coverPreviewWidget {nullptr};
    QLineEdit *m_titleEdit {nullptr};
    QLineEdit *m_subtitleEdit {nullptr};
    QComboBox *m_fontStyleCombo {nullptr};
    QComboBox *m_coverImgFitCombo {nullptr};
    QSlider *m_coverImgOpacitySlider {nullptr};
    QCheckBox *m_elasticBandCheck {nullptr};
    QCheckBox *m_ribbonCheck {nullptr};
    QPushButton *m_coverColorBtn {nullptr};
    QPushButton *m_textColorBtn {nullptr};
    QPushButton *m_ribbonColorBtn {nullptr};
};

/**
 * Compact minimal export dialog for PDF and Web Flipbook export options.
 */
class MCanvasSketchbookExportDialog : public QDialog
{
    Q_OBJECT

public:
    enum Mode { PdfMode = 0, WebMode = 1 };

    explicit MCanvasSketchbookExportDialog(Mode mode,
                                           const MCanvasSketchbookDoc &doc,
                                           QWidget *parent = nullptr);

    MCanvasSketchbookExport::PdfExportOptions pdfOptions() const;
    MCanvasSketchbookExport::WebExportOptions webOptions() const;

private:
    Mode m_mode {PdfMode};
    QCheckBox *m_spreadsCheck {nullptr};
    QCheckBox *m_coverCheck {nullptr};
    QCheckBox *m_spineCheck {nullptr};
    QCheckBox *m_pageNumCheck {nullptr};
    QComboBox *m_dpiCombo {nullptr};
    QComboBox *m_webFormatCombo {nullptr};
};

/**
 * Sketchbook-like page properties (size, DPI, paper color, grain texture, and
 * paper templates/guides) for normal mCanvas documents.
 */
struct MCanvasDocumentPageProps {
    int widthPx {2048};
    int heightPx {2048};
    double dpi {300.0};
    int unitIndex {0}; // 0=px, 1=in, 2=cm, 3=mm
    int resizeMode {0}; // 0=Crop/Expand Canvas (Center), 1=Scale Artwork

    bool enablePaperLayer {true};
    QColor paperColor {QColor(QStringLiteral("#FAF9F6"))};
    bool paperGrain {false};
    MCanvasPaperTemplate paperTemplate {MCanvasPaperTemplate::Blank};
};

/**
 * Frameless, touch-friendly Page Properties dialog for normal documents:
 *  - Tab 0: Paper Stock, Grain Texture, and 7 Paper Templates with Live Preview
 *  - Tab 1: Page Size Presets, Custom Dimensions (px/in/cm/mm), Swap, DPI & Resize Mode
 */
class MCanvasDocumentPagePropertiesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MCanvasDocumentPagePropertiesDialog(const MCanvasDocumentPageProps &initialProps,
                                                 QWidget *parent = nullptr);

    MCanvasDocumentPageProps resultProps() const { return m_props; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applySizePreset(int wPx, int hPx, double dpi);
    void onUnitChanged(int newUnit);
    void onSwapDimensions();
    void updateSummaryAndPreview();

    MCanvasDocumentPageProps m_props;
    int m_currentUnit {0};
    bool m_updatingSpins {false};

    QWidget *m_dragHeader {nullptr};
    QStackedWidget *m_tabs {nullptr};
    QWidget *m_pagePreviewWidget {nullptr};
    QLabel *m_summaryLabel {nullptr};

    // Tab 0: Paper Stock & Templates
    QCheckBox *m_enablePaperCheck {nullptr};
    QPushButton *m_paperColorBtn {nullptr};
    QCheckBox *m_paperGrainCheck {nullptr};
    QButtonGroup *m_templateGroup {nullptr};

    // Tab 1: Page Size & Resolution
    QDoubleSpinBox *m_widthSpin {nullptr};
    QDoubleSpinBox *m_heightSpin {nullptr};
    QComboBox *m_unitCombo {nullptr};
    QDoubleSpinBox *m_dpiSpin {nullptr};
    QComboBox *m_resizeModeCombo {nullptr};
};

/**
 * Visual thumbnail gallery popup (matching the Landing Page cards) for picking
 * one or more recent / saved artworks (including animated .kra -> live GIF)
 * to add onto a Sketchbook page.
 */
class MCanvasRecentArtPickerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MCanvasRecentArtPickerDialog(QWidget *parent = nullptr);

    QStringList selectedPaths() const { return m_selectedPaths; }
    bool browseFilesRequested() const { return m_browseRequested; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void populateArtworks();
    void applyFilter(const QString &query);
    void updateSelectionSummary();

    QWidget *m_dragHeader {nullptr};
    QLineEdit *m_searchEdit {nullptr};
    QListView *m_gridView {nullptr};
    QStandardItemModel *m_model {nullptr};
    QLabel *m_emptyLabel {nullptr};
    QLabel *m_countLabel {nullptr};
    QPushButton *m_addBtn {nullptr};

    struct Entry {
        QString title;
        QString path;
        QString folder;
        QIcon thumb;
        bool isAnimated {false};
    };
    QList<Entry> m_entries;
    QStringList m_selectedPaths;
    bool m_browseRequested {false};
};

#endif // MCANVAS_SKETCHBOOK_DIALOGS_H
