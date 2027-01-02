/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_SKETCHBOOK_DIALOGS_H
#define MCANVAS_SKETCHBOOK_DIALOGS_H

#include "MCanvasSketchbookExport.h"
#include "MCanvasSketchbookModel.h"

#include <QDialog>
#include <QImage>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;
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

#endif // MCANVAS_SKETCHBOOK_DIALOGS_H
