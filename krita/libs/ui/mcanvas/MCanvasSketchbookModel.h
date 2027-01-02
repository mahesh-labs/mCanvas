/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_SKETCHBOOK_MODEL_H
#define MCANVAS_SKETCHBOOK_MODEL_H

#include <QColor>
#include <QDateTime>
#include <QImage>
#include <QList>
#include <QSize>
#include <QString>

class KisImage;

enum class MCanvasBookLayoutMode {
    TwoPageSpread = 0,
    SinglePage = 1
};

enum class MCanvasBookFlipDir {
    RightToLeft = 0,  // Standard Western book (flip from right edge to left)
    LeftToRight = 1,  // Manga / RTL book (flip from left edge to right)
    BottomToTop = 2,  // Top-bound sketchpad (flip upward)
    TopToBottom = 3   // Bottom-bound flip pad (flip downward)
};

enum class MCanvasBookMediaKind {
    Image = 0,
    Gif = 1,
    Video = 2,
    TextNote = 3
};

enum class MCanvasPaperTemplate {
    Blank = 0,
    DotGrid = 1,
    SquareGrid = 2,
    Lined = 3,
    Isometric = 4,
    Storyboard2x2 = 5,
    Comic3Panel = 6
};

enum class MCanvasItemFrameStyle {
    None = 0,
    WashiTop = 1,
    WashiCorners = 2,
    Polaroid = 3,
    CleanBorder = 4
};

struct MCanvasSketchbookItem {
    QString id;
    MCanvasBookMediaKind kind {MCanvasBookMediaKind::Image};
    QString assetRelPath;    // Relative to bundleDir (e.g. "assets/img_01.png" or "assets/clip.mp4")
    QString posterRelPath;   // High-res PNG poster for videos or flattened .kra preview
    QString previewRelPath;  // Animated WebP/GIF loop extracted for smooth video playback on page
    QString originalName;

    // Normalized coordinates (0.0..1.0) inside the owning page rect so resizing pages preserves layout
    qreal x {0.08};
    qreal y {0.08};
    qreal w {0.84};
    qreal h {0.84};
    qreal rotation {0.0};       // degrees
    qreal opacity {1.0};        // 0.05..1.0
    bool multiplyBlend {false}; // blends white-paper linework into cream paper texture
    MCanvasItemFrameStyle frameStyle {MCanvasItemFrameStyle::None};

    // For TextNote items
    QString text;
    QColor textColor {QColor(QStringLiteral("#2A2622"))};
    int fontSize {22};
    bool bold {false};
};

struct MCanvasSketchbookPage {
    QString id;
    bool useCustomBg {false};
    QColor customBgColor {QColor(QStringLiteral("#F4EFE6"))};
    bool showPaperGrain {true};
    MCanvasPaperTemplate paperTemplate {MCanvasPaperTemplate::Blank};
    QString paintedKraRelPath; // Optional live .kra file for "Paint Directly on Page"
    QString chapterTitle;      // Optional colored chapter ribbon tab label
    QColor chapterColor {QColor(QStringLiteral("#7C5CFF"))};
    QString audioRelPath;      // Optional page voice memo / ambient audio clip
    QString audioLabel;
    QList<MCanvasSketchbookItem> items;
};

struct MCanvasSketchbookCover {
    QString title {QStringLiteral("My Sketchbook")};
    QString subtitle;
    QColor coverColor {QColor(QStringLiteral("#1D1C24"))};
    QColor textColor {QColor(QStringLiteral("#E8DCC8"))};
    QColor ribbonColor {QColor(QStringLiteral("#B91C1C"))};
    QColor bandColor {QColor(QStringLiteral("#101015"))};
    bool showElasticBand {true};
    bool showRibbon {true};
    int fontStyle {0};       // 0=Modern Sans, 1=Editorial Serif, 2=Studio Mono
    int coverImageFit {0};   // 0=Framed Inset, 1=Full Bleed, 2=Top Half
    QString coverImageRelPath;
    qreal coverImageOpacity {1.0};
};

struct MCanvasSketchbookDoc {
    QString bundleDir; // Directory ending in .mcb
    int pageWidthPx {1600};
    int pageHeightPx {2000};
    int unitIndex {0}; // 0=px, 1=in, 2=cm, 3=mm
    double dpi {300.0};

    MCanvasBookLayoutMode layoutMode {MCanvasBookLayoutMode::TwoPageSpread};
    MCanvasBookFlipDir flipDir {MCanvasBookFlipDir::RightToLeft};

    QColor paperColor {QColor(QStringLiteral("#F4EFE6"))}; // Warm Moleskine cream
    bool paperGrain {true};
    bool roundedCorners {true};

    MCanvasSketchbookCover cover;
    QList<MCanvasSketchbookPage> pages;
    QDateTime modifiedAt;

    QString assetAbsolutePath(const QString &relPath) const;
    bool isVerticalFlip() const;
    int spreadCount() const;
};

struct MCanvasSketchbookSummary {
    QString bundleDir;
    QString title;
    QString subtitle;
    int pageCount {0};
    int pageWidthPx {1600};
    int pageHeightPx {2000};
    MCanvasBookLayoutMode layoutMode {MCanvasBookLayoutMode::TwoPageSpread};
    MCanvasBookFlipDir flipDir {MCanvasBookFlipDir::RightToLeft};
    QColor coverColor {QColor(QStringLiteral("#1D1C24"))};
    QColor textColor {QColor(QStringLiteral("#E8DCC8"))};
    QColor paperColor {QColor(QStringLiteral("#F4EFE6"))};
    QColor ribbonColor {QColor(QStringLiteral("#B91C1C"))};
    QColor bandColor {QColor(QStringLiteral("#101015"))};
    bool showElasticBand {true};
    bool showRibbon {true};
    int fontStyle {0};
    int coverImageFit {0};
    QString coverImageAbsPath;
    qreal coverImageOpacity {1.0};
    QDateTime modifiedAt;
};

namespace MCanvasSketchbookStore {

QString sketchbooksRootDir();
QString createNewBundleDir(const QString &title);
MCanvasSketchbookDoc createDefaultDoc(const QString &title = QStringLiteral("My Sketchbook"), int initialPages = 6);

bool saveSketchbook(MCanvasSketchbookDoc &doc, QString *errorOut = nullptr);
bool loadSketchbook(const QString &bundleDir, MCanvasSketchbookDoc *outDoc, QString *errorOut = nullptr);
bool deleteSketchbook(const QString &bundleDir);
QList<MCanvasSketchbookSummary> listSavedSketchbooks();

// Imports .kra/.krz/.ora, PNG/JPG/WebP/BMP/SVG, animated GIF, or MP4/WebM/MOV/MKV into doc.bundleDir/assets/
bool importMediaIntoBundle(const MCanvasSketchbookDoc &doc,
                           const QString &sourceFilePath,
                           MCanvasSketchbookItem *outItem,
                           QString *errorOut = nullptr);

// Imports a cover image (supports .kra/.ora and all raster images) into doc.bundleDir/assets/
bool importCoverImageIntoBundle(const MCanvasSketchbookDoc &doc,
                                const QString &sourceFilePath,
                                QString *outRelPath,
                                QString *errorOut = nullptr);

// Helper to load a crisp QImage from a .kra/.krz/.ora archive or normal image file
QImage loadArtworkOrImageFile(const QString &filePath);

// Fast check whether a file is animated (.gif, video, or .kra/.krz containing animation keyframes)
bool isAnimatedArtworkFile(const QString &filePath);

// Renders an animated KisImage (with >= 2 keyframes) into a live looping GIF (+ optional poster PNG).
// Returns true iff animation frames were found and the GIF was written successfully.
bool renderKisImageAnimationToGif(KisImage *img,
                                  const QString &gifAbsPath,
                                  const QString &posterAbsPath = QString(),
                                  int maxDimPx = 720,
                                  bool hideAnimRefLayers = false,
                                  QSize *outSourceSize = nullptr);

// Convenience overload that opens a .kra/.krz file headless and renders its animation to a looping GIF.
bool renderKraFileAnimationToGif(const QString &kraFilePath,
                                 const QString &gifAbsPath,
                                 const QString &posterAbsPath = QString(),
                                 int maxDimPx = 720,
                                 bool hideAnimRefLayers = false,
                                 QSize *outSourceSize = nullptr);

// Generates a crisp transparent PNG studio sticker/stamp (0=StickyNote, 1=WashiTape, 2=DateStamp,
// 3=PaletteCard, 4=InkArrow, 5=SpeechBubble, 6=PaperClip) inside doc.bundleDir/assets/
bool createStickerItem(const MCanvasSketchbookDoc &doc,
                       int stickerKind,
                       const QString &customText,
                       const QList<QColor> &swatchColors,
                       MCanvasSketchbookItem *outItem);

// Copies an audio voice note into doc.bundleDir/assets/ and returns its relative path
bool importAudioIntoBundle(const MCanvasSketchbookDoc &doc,
                           const QString &sourceAudioPath,
                           QString *outRelPath);

QString flipDirectionLabel(MCanvasBookFlipDir dir);
QString paperTemplateLabel(MCanvasPaperTemplate tpl);
QString frameStyleLabel(MCanvasItemFrameStyle style);

} // namespace MCanvasSketchbookStore

#endif // MCANVAS_SKETCHBOOK_MODEL_H
