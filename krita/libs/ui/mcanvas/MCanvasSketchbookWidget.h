/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_SKETCHBOOK_WIDGET_H
#define MCANVAS_SKETCHBOOK_WIDGET_H

#include "MCanvasSketchbookModel.h"

#include <QWidget>

class KisMainWindow;
class MCanvasBookStage;
class QFrame;
class QGridLayout;
class QLabel;
class QProcess;
class QPushButton;
class QScrollArea;
class QSlider;
class QStackedWidget;
class QTimer;
class QToolButton;

/**
 * Full-window tactile Sketchbook Studio hosted inside KisMainWindow:
 *  - Moleskine-style open 2-page spread or single-page sketchpad
 *  - 3D spine-hinged page flips in all 4 directions (RTL, LTR, Up, Down)
 *  - Drag/drop & import of .kra artworks, images, animated GIFs, videos, and text notes
 *  - Freeform move/resize/rotate/Multiply-blend arrangement on pages
 *  - Edit Book/Page/Flip/Cover properties anytime
 *  - Distraction-free Book Reader Preview mode
 *  - Export as PDF (300 DPI) and interactive HTML5 Web Flipbook
 */
class MCanvasSketchbookWidget : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasSketchbookWidget(KisMainWindow *mainWindow, QWidget *parent = nullptr);
    ~MCanvasSketchbookWidget() override;

    void openSketchbook(const MCanvasSketchbookDoc &doc);
    bool hasOpenSketchbook() const { return !m_doc.bundleDir.isEmpty(); }
    const MCanvasSketchbookDoc &document() const { return m_doc; }

    /**
     * Called by MCanvasOverlay after the user finishes painting a sketchbook page
     * in the full drawing studio and taps "← Return to Sketchbook".
     * If animGifRelPath is non-empty, the page plays live as a looping GIF!
     */
    void applyPaintedPageImage(int pageIndex,
                               const QString &kraRelPath,
                               const QImage &rendered,
                               const QString &animGifRelPath = QString());

Q_SIGNALS:
    void closedAndSaved();
    void requestPaintPageInStudio(const MCanvasSketchbookDoc &bookDoc,
                                  int pageIndex);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private Q_SLOTS:
    void onSave();
    void onBackToGallery();
    void onOpenProperties(int initialTab = 0);
    void onImportMediaDialog();
    void onImportFromRecents();
    void onAddTextNote();
    void onAddStickerMenu();
    void onChapterTabMenu();
    void onPageVoiceNoteMenu();
    void onTogglePresentationMode(bool on);
    void onCycleDeskTheme();
    void onToggleAutoSlideshow(bool on);
    void onAddPages();
    void onTogglePreviewMode(bool preview);
    void onSwitchTopMode(int mode); // 0=Cover, 1=Pages, 2=Overview
    void onExportPdf();
    void onExportWeb();
    void onExportAnimatic();
    void onSelectionChanged(int pageIndex, const QString &itemId);
    void onViewIndexChanged();
    void onActivePageChanged();
    void onMoveSelectedToOtherSpreadPage();
    void onMoveSelectedToAnyPage();
    void onPaintActivePage();
    void onSelectPaperTemplateMenu();
    void onSelectItemFrameMenu();

private:
    void markDirty();
    void rebuildOverviewGrid();
    void updateTopAndBottomBars();
    void moveSelectedItemToPage(int targetPageIndex);
    int activeEditPageIndex() const;

    KisMainWindow *m_mainWindow {nullptr};
    MCanvasSketchbookDoc m_doc;
    bool m_dirty {false};
    bool m_previewMode {false};

    // Header chrome
    QWidget *m_headerBar {nullptr};
    QLabel *m_titleLabel {nullptr};
    QLabel *m_saveDot {nullptr};
    QPushButton *m_coverModeBtn {nullptr};
    QPushButton *m_bookModeBtn {nullptr};
    QPushButton *m_overviewModeBtn {nullptr};
    QPushButton *m_previewBtn {nullptr};
    QPushButton *m_presentBtn {nullptr};
    QPushButton *m_soundBtn {nullptr};
    QPushButton *m_propsBtn {nullptr};
    QPushButton *m_chaptersBtn {nullptr};
    QFrame *m_presentBar {nullptr};
    QPushButton *m_autoFlipBtn {nullptr};
    QPushButton *m_deskThemeBtn {nullptr};
    QTimer *m_slideshowTimer {nullptr};
    QProcess *m_audioPlayerProc {nullptr};
    bool m_presentationMode {false};
    int m_deskTheme {0}; // 0=Obsidian, 1=Warm Wood, 2=Dark Slate, 3=Drafting Table

    // Center content stack: 0 = 3D Book Stage, 1 = Page Overview Grid
    QStackedWidget *m_centerStack {nullptr};
    MCanvasBookStage *m_stage {nullptr};
    QScrollArea *m_overviewScroll {nullptr};
    QWidget *m_overviewContainer {nullptr};
    QGridLayout *m_overviewGrid {nullptr};

    // Contextual selected-item floating bar
    QFrame *m_itemBar {nullptr};
    QPushButton *m_otherPageBtn {nullptr};
    QPushButton *m_movePageBtn {nullptr};
    QPushButton *m_frameBtn {nullptr};
    QPushButton *m_multiplyBtn {nullptr};
    QPushButton *m_playPauseBtn {nullptr};
    QSlider *m_itemOpacitySlider {nullptr};
    int m_selPageIndex {-1};
    QString m_selItemId;

    // Bottom floating pill toolbar beneath the spine
    QFrame *m_bottomPill {nullptr};
    QToolButton *m_prevBtn {nullptr};
    QLabel *m_pageIndicator {nullptr};
    QToolButton *m_nextBtn {nullptr};
    QWidget *m_editControlsGroup {nullptr};
    QFrame *m_targetPageWrap {nullptr};
    QPushButton *m_targetPageABtn {nullptr};
    QPushButton *m_targetPageBBtn {nullptr};
    QPushButton *m_paperTplBtn {nullptr};
    QPushButton *m_voiceNoteBtn {nullptr};
    QPushButton *m_paintPageBtn {nullptr};
};

#endif // MCANVAS_SKETCHBOOK_WIDGET_H
