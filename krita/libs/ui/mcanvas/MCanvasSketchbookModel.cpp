/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasSketchbookModel.h"
#include "MCanvasTheme.h"

#include "KisDocument.h"
#include "KisPart.h"
#include "kis_image.h"
#include "kis_image_animation_interface.h"
#include "kis_keyframe_channel.h"
#include "kis_node.h"
#include "kis_paint_device.h"
#include "kis_time_span.h"

#include <KoStore.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QScopedPointer>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>
#include <algorithm>
#include <climits>
#include <functional>

namespace {

QString makeId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
}

QString sanitizeSlug(QString name)
{
    name = name.trimmed();
    name.replace(QRegularExpression(QStringLiteral("[^a-zA-Z0-9_\\- ]")), QStringLiteral("_"));
    name.replace(QLatin1Char(' '), QLatin1Char('_'));
    if (name.isEmpty()) {
        name = QStringLiteral("Sketchbook");
    }
    return name.left(42);
}

bool isKraOrOraExtension(const QString &ext)
{
    return ext == QLatin1String("kra") || ext == QLatin1String("krz") || ext == QLatin1String("ora");
}

bool isVideoExtension(const QString &ext)
{
    return ext == QLatin1String("mp4") || ext == QLatin1String("webm") ||
           ext == QLatin1String("mov") || ext == QLatin1String("mkv") ||
           ext == QLatin1String("avi") || ext == QLatin1String("m4v");
}

bool isGifExtension(const QString &ext)
{
    return ext == QLatin1String("gif");
}

QString findFfmpegExecutable()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (!found.isEmpty()) {
        return found;
    }
#ifdef Q_OS_WIN
    const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ffmpeg.exe"));
    if (QFileInfo::exists(beside)) {
        return beside;
    }
#endif
    return QString();
}

QJsonObject itemToJson(const MCanvasSketchbookItem &it)
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), it.id);
    o.insert(QStringLiteral("kind"), int(it.kind));
    o.insert(QStringLiteral("assetRelPath"), it.assetRelPath);
    o.insert(QStringLiteral("posterRelPath"), it.posterRelPath);
    o.insert(QStringLiteral("previewRelPath"), it.previewRelPath);
    o.insert(QStringLiteral("originalName"), it.originalName);
    o.insert(QStringLiteral("x"), it.x);
    o.insert(QStringLiteral("y"), it.y);
    o.insert(QStringLiteral("w"), it.w);
    o.insert(QStringLiteral("h"), it.h);
    o.insert(QStringLiteral("rotation"), it.rotation);
    o.insert(QStringLiteral("opacity"), it.opacity);
    o.insert(QStringLiteral("multiplyBlend"), it.multiplyBlend);
    o.insert(QStringLiteral("frameStyle"), int(it.frameStyle));
    o.insert(QStringLiteral("text"), it.text);
    o.insert(QStringLiteral("textColor"), it.textColor.name(QColor::HexArgb));
    o.insert(QStringLiteral("fontSize"), it.fontSize);
    o.insert(QStringLiteral("bold"), it.bold);
    return o;
}

MCanvasSketchbookItem itemFromJson(const QJsonObject &o)
{
    MCanvasSketchbookItem it;
    it.id = o.value(QStringLiteral("id")).toString(makeId());
    it.kind = static_cast<MCanvasBookMediaKind>(qBound(0, o.value(QStringLiteral("kind")).toInt(0), 3));
    it.assetRelPath = o.value(QStringLiteral("assetRelPath")).toString();
    it.posterRelPath = o.value(QStringLiteral("posterRelPath")).toString();
    it.previewRelPath = o.value(QStringLiteral("previewRelPath")).toString();
    it.originalName = o.value(QStringLiteral("originalName")).toString();
    it.x = o.value(QStringLiteral("x")).toDouble(0.08);
    it.y = o.value(QStringLiteral("y")).toDouble(0.08);
    it.w = qMax(0.04, o.value(QStringLiteral("w")).toDouble(0.84));
    it.h = qMax(0.04, o.value(QStringLiteral("h")).toDouble(0.84));
    it.rotation = o.value(QStringLiteral("rotation")).toDouble(0.0);
    it.opacity = qBound(0.05, o.value(QStringLiteral("opacity")).toDouble(1.0), 1.0);
    it.multiplyBlend = o.value(QStringLiteral("multiplyBlend")).toBool(false);
    it.frameStyle = static_cast<MCanvasItemFrameStyle>(qBound(0, o.value(QStringLiteral("frameStyle")).toInt(0), 4));
    it.text = o.value(QStringLiteral("text")).toString();
    const QColor tc(o.value(QStringLiteral("textColor")).toString(QStringLiteral("#2A2622")));
    if (tc.isValid()) it.textColor = tc;
    it.fontSize = qBound(8, o.value(QStringLiteral("fontSize")).toInt(22), 180);
    it.bold = o.value(QStringLiteral("bold")).toBool(false);
    return it;
}

QJsonObject coverToJson(const MCanvasSketchbookCover &c)
{
    QJsonObject o;
    o.insert(QStringLiteral("title"), c.title);
    o.insert(QStringLiteral("subtitle"), c.subtitle);
    o.insert(QStringLiteral("coverColor"), c.coverColor.name());
    o.insert(QStringLiteral("textColor"), c.textColor.name());
    o.insert(QStringLiteral("ribbonColor"), c.ribbonColor.name());
    o.insert(QStringLiteral("bandColor"), c.bandColor.name());
    o.insert(QStringLiteral("showElasticBand"), c.showElasticBand);
    o.insert(QStringLiteral("showRibbon"), c.showRibbon);
    o.insert(QStringLiteral("fontStyle"), c.fontStyle);
    o.insert(QStringLiteral("coverImageFit"), c.coverImageFit);
    o.insert(QStringLiteral("coverImageRelPath"), c.coverImageRelPath);
    o.insert(QStringLiteral("coverImageOpacity"), c.coverImageOpacity);
    return o;
}

MCanvasSketchbookCover coverFromJson(const QJsonObject &o)
{
    MCanvasSketchbookCover c;
    c.title = o.value(QStringLiteral("title")).toString(QStringLiteral("My Sketchbook"));
    c.subtitle = o.value(QStringLiteral("subtitle")).toString();
    const QColor cc(o.value(QStringLiteral("coverColor")).toString(QStringLiteral("#1D1C24")));
    if (cc.isValid()) c.coverColor = cc;
    const QColor tc(o.value(QStringLiteral("textColor")).toString(QStringLiteral("#E8DCC8")));
    if (tc.isValid()) c.textColor = tc;
    const QColor rc(o.value(QStringLiteral("ribbonColor")).toString(QStringLiteral("#B91C1C")));
    if (rc.isValid()) c.ribbonColor = rc;
    const QColor bc(o.value(QStringLiteral("bandColor")).toString(QStringLiteral("#101015")));
    if (bc.isValid()) c.bandColor = bc;
    c.showElasticBand = o.value(QStringLiteral("showElasticBand")).toBool(true);
    c.showRibbon = o.value(QStringLiteral("showRibbon")).toBool(true);
    c.fontStyle = qBound(0, o.value(QStringLiteral("fontStyle")).toInt(0), 2);
    c.coverImageFit = qBound(0, o.value(QStringLiteral("coverImageFit")).toInt(0), 2);
    c.coverImageRelPath = o.value(QStringLiteral("coverImageRelPath")).toString();
    c.coverImageOpacity = qBound(0.05, o.value(QStringLiteral("coverImageOpacity")).toDouble(1.0), 1.0);
    return c;
}

} // namespace

QString MCanvasSketchbookDoc::assetAbsolutePath(const QString &relPath) const
{
    if (relPath.isEmpty()) {
        return QString();
    }
    if (QFileInfo(relPath).isAbsolute()) {
        return relPath;
    }
    return QDir(bundleDir).filePath(relPath);
}

bool MCanvasSketchbookDoc::isVerticalFlip() const
{
    return flipDir == MCanvasBookFlipDir::BottomToTop || flipDir == MCanvasBookFlipDir::TopToBottom;
}

int MCanvasSketchbookDoc::spreadCount() const
{
    if (pages.isEmpty()) {
        return 0;
    }
    if (layoutMode == MCanvasBookLayoutMode::SinglePage) {
        return pages.size();
    }
    return (pages.size() + 1) / 2;
}

namespace MCanvasSketchbookStore {

QString sketchbooksRootDir()
{
    const QString customSync = MCanvasTheme::loadConfig().customSyncFolder.trimmed();
    if (!customSync.isEmpty()) {
        QDir syncDir(QDir(customSync).filePath(QStringLiteral("Sketchbooks")));
        if (syncDir.exists() || syncDir.mkpath(QStringLiteral("."))) {
            return syncDir.absolutePath();
        }
    }
#ifdef Q_OS_ANDROID
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty()) base = QDir::homePath();
    QDir dir(base + QStringLiteral("/sketchbooks"));
#else
    QString base = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (base.isEmpty()) base = QDir::homePath();
    QDir dir(base + QStringLiteral("/mCanvas/Sketchbooks"));
#endif
    if (!dir.exists()) {
        dir.mkpath(QStringLiteral("."));
    }
    return dir.absolutePath();
}

QString createNewBundleDir(const QString &title)
{
    const QString root = sketchbooksRootDir();
    const QString slug = sanitizeSlug(title);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    QString candidate = QDir(root).filePath(QStringLiteral("%1_%2.mcb").arg(slug, stamp));
    QDir().mkpath(candidate + QStringLiteral("/assets"));
    return candidate;
}

MCanvasSketchbookDoc createDefaultDoc(const QString &title, int initialPages)
{
    MCanvasSketchbookDoc doc;
    doc.cover.title = title.trimmed().isEmpty() ? QStringLiteral("My Sketchbook") : title.trimmed();
    doc.pageWidthPx = 1600;
    doc.pageHeightPx = 2000;
    doc.unitIndex = 0;
    doc.dpi = 300.0;
    doc.layoutMode = MCanvasBookLayoutMode::TwoPageSpread;
    doc.flipDir = MCanvasBookFlipDir::RightToLeft;
    doc.paperColor = QColor(QStringLiteral("#F4EFE6"));
    doc.paperGrain = true;
    doc.roundedCorners = true;
    doc.modifiedAt = QDateTime::currentDateTime();

    const int count = qBound(1, initialPages, 120);
    for (int i = 0; i < count; ++i) {
        MCanvasSketchbookPage pg;
        pg.id = makeId();
        pg.customBgColor = doc.paperColor;
        doc.pages.append(pg);
    }
    return doc;
}

bool saveSketchbook(MCanvasSketchbookDoc &doc, QString *errorOut)
{
    if (doc.bundleDir.isEmpty()) {
        doc.bundleDir = createNewBundleDir(doc.cover.title);
    }
    QDir dir(doc.bundleDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        if (errorOut) *errorOut = QStringLiteral("Could not create sketchbook folder.");
        return false;
    }
    dir.mkpath(QStringLiteral("assets"));

    doc.modifiedAt = QDateTime::currentDateTime();

    QJsonObject root;
    root.insert(QStringLiteral("formatVersion"), 1);
    root.insert(QStringLiteral("pageWidthPx"), doc.pageWidthPx);
    root.insert(QStringLiteral("pageHeightPx"), doc.pageHeightPx);
    root.insert(QStringLiteral("unitIndex"), doc.unitIndex);
    root.insert(QStringLiteral("dpi"), doc.dpi);
    root.insert(QStringLiteral("layoutMode"), int(doc.layoutMode));
    root.insert(QStringLiteral("flipDir"), int(doc.flipDir));
    root.insert(QStringLiteral("paperColor"), doc.paperColor.name());
    root.insert(QStringLiteral("paperGrain"), doc.paperGrain);
    root.insert(QStringLiteral("roundedCorners"), doc.roundedCorners);
    root.insert(QStringLiteral("modifiedAt"), doc.modifiedAt.toString(Qt::ISODate));
    root.insert(QStringLiteral("cover"), coverToJson(doc.cover));

    QJsonArray pagesArr;
    for (const MCanvasSketchbookPage &pg : doc.pages) {
        QJsonObject po;
        po.insert(QStringLiteral("id"), pg.id.isEmpty() ? makeId() : pg.id);
        po.insert(QStringLiteral("useCustomBg"), pg.useCustomBg);
        po.insert(QStringLiteral("customBgColor"), pg.customBgColor.name());
        po.insert(QStringLiteral("showPaperGrain"), pg.showPaperGrain);
        po.insert(QStringLiteral("paperTemplate"), int(pg.paperTemplate));
        if (!pg.paintedKraRelPath.isEmpty()) {
            po.insert(QStringLiteral("paintedKraRelPath"), pg.paintedKraRelPath);
        }
        QJsonArray itemsArr;
        for (const MCanvasSketchbookItem &it : pg.items) {
            itemsArr.append(itemToJson(it));
        }
        po.insert(QStringLiteral("items"), itemsArr);
        pagesArr.append(po);
    }
    root.insert(QStringLiteral("pages"), pagesArr);

    QFile f(dir.filePath(QStringLiteral("sketchbook.json")));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();
    return true;
}

bool loadSketchbook(const QString &bundleDir, MCanvasSketchbookDoc *outDoc, QString *errorOut)
{
    if (!outDoc) return false;
    QFile f(QDir(bundleDir).filePath(QStringLiteral("sketchbook.json")));
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Could not read sketchbook.json");
        return false;
    }
    const QJsonDocument jdoc = QJsonDocument::fromJson(f.readAll());
    if (!jdoc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid sketchbook JSON.");
        return false;
    }

    const QJsonObject root = jdoc.object();
    MCanvasSketchbookDoc doc;
    doc.bundleDir = QFileInfo(bundleDir).absoluteFilePath();
    doc.pageWidthPx = qBound(100, root.value(QStringLiteral("pageWidthPx")).toInt(1600), 20000);
    doc.pageHeightPx = qBound(100, root.value(QStringLiteral("pageHeightPx")).toInt(2000), 20000);
    doc.unitIndex = qBound(0, root.value(QStringLiteral("unitIndex")).toInt(0), 3);
    doc.dpi = qBound(36.0, root.value(QStringLiteral("dpi")).toDouble(300.0), 2400.0);
    doc.layoutMode = static_cast<MCanvasBookLayoutMode>(qBound(0, root.value(QStringLiteral("layoutMode")).toInt(0), 1));
    doc.flipDir = static_cast<MCanvasBookFlipDir>(qBound(0, root.value(QStringLiteral("flipDir")).toInt(0), 3));
    const QColor pc(root.value(QStringLiteral("paperColor")).toString(QStringLiteral("#F4EFE6")));
    if (pc.isValid()) doc.paperColor = pc;
    doc.paperGrain = root.value(QStringLiteral("paperGrain")).toBool(true);
    doc.roundedCorners = root.value(QStringLiteral("roundedCorners")).toBool(true);
    doc.modifiedAt = QDateTime::fromString(root.value(QStringLiteral("modifiedAt")).toString(), Qt::ISODate);
    if (!doc.modifiedAt.isValid()) {
        doc.modifiedAt = QFileInfo(f).lastModified();
    }
    doc.cover = coverFromJson(root.value(QStringLiteral("cover")).toObject());

    const QJsonArray pagesArr = root.value(QStringLiteral("pages")).toArray();
    for (const QJsonValue &pv : pagesArr) {
        const QJsonObject po = pv.toObject();
        MCanvasSketchbookPage pg;
        pg.id = po.value(QStringLiteral("id")).toString(makeId());
        pg.useCustomBg = po.value(QStringLiteral("useCustomBg")).toBool(false);
        const QColor bg(po.value(QStringLiteral("customBgColor")).toString(doc.paperColor.name()));
        pg.customBgColor = bg.isValid() ? bg : doc.paperColor;
        pg.showPaperGrain = po.value(QStringLiteral("showPaperGrain")).toBool(true);
        pg.paperTemplate = static_cast<MCanvasPaperTemplate>(qBound(0, po.value(QStringLiteral("paperTemplate")).toInt(0), 6));
        pg.paintedKraRelPath = po.value(QStringLiteral("paintedKraRelPath")).toString();
        const QJsonArray itemsArr = po.value(QStringLiteral("items")).toArray();
        for (const QJsonValue &iv : itemsArr) {
            pg.items.append(itemFromJson(iv.toObject()));
        }
        doc.pages.append(pg);
    }
    if (doc.pages.isEmpty()) {
        MCanvasSketchbookPage blank;
        blank.id = makeId();
        blank.customBgColor = doc.paperColor;
        doc.pages.append(blank);
    }

    *outDoc = doc;
    return true;
}

bool deleteSketchbook(const QString &bundleDir)
{
    if (bundleDir.isEmpty() || !bundleDir.endsWith(QStringLiteral(".mcb"))) {
        return false;
    }
    return QDir(bundleDir).removeRecursively();
}

QList<MCanvasSketchbookSummary> listSavedSketchbooks()
{
    QList<MCanvasSketchbookSummary> result;
    QDir root(sketchbooksRootDir());
    const QFileInfoList entries = root.entryInfoList(
        QStringList{QStringLiteral("*.mcb")},
        QDir::Dirs | QDir::NoDotAndDotDot,
        QDir::Time);

    for (const QFileInfo &fi : entries) {
        MCanvasSketchbookDoc doc;
        if (!loadSketchbook(fi.absoluteFilePath(), &doc)) {
            continue;
        }
        MCanvasSketchbookSummary sum;
        sum.bundleDir = doc.bundleDir;
        sum.title = doc.cover.title;
        sum.subtitle = doc.cover.subtitle;
        sum.pageCount = doc.pages.size();
        sum.pageWidthPx = doc.pageWidthPx;
        sum.pageHeightPx = doc.pageHeightPx;
        sum.layoutMode = doc.layoutMode;
        sum.flipDir = doc.flipDir;
        sum.coverColor = doc.cover.coverColor;
        sum.textColor = doc.cover.textColor;
        sum.paperColor = doc.paperColor;
        sum.ribbonColor = doc.cover.ribbonColor;
        sum.bandColor = doc.cover.bandColor;
        sum.showElasticBand = doc.cover.showElasticBand;
        sum.showRibbon = doc.cover.showRibbon;
        sum.fontStyle = doc.cover.fontStyle;
        sum.coverImageFit = doc.cover.coverImageFit;
        sum.coverImageAbsPath = doc.assetAbsolutePath(doc.cover.coverImageRelPath);
        sum.coverImageOpacity = doc.cover.coverImageOpacity;
        sum.modifiedAt = doc.modifiedAt;
        result.append(sum);
    }

    std::sort(result.begin(), result.end(), [](const MCanvasSketchbookSummary &a, const MCanvasSketchbookSummary &b) {
        return a.modifiedAt > b.modifiedAt;
    });
    return result;
}

QImage loadArtworkOrImageFile(const QString &filePath)
{
    const QFileInfo fi(filePath);
    if (!fi.exists()) {
        return QImage();
    }
    const QString ext = fi.suffix().toLower();
    if (isKraOrOraExtension(ext)) {
        QScopedPointer<KoStore> store(KoStore::createStore(filePath, KoStore::Read, QByteArray(), KoStore::Zip));
        if (store && !store->bad()) {
            const QStringList candidates = {
                QStringLiteral("mergedimage.png"),
                QStringLiteral("Thumbnails/thumbnail.png"),
                QStringLiteral("preview.png")
            };
            for (const QString &entry : candidates) {
                if (store->hasFile(entry) && store->open(entry)) {
                    const QByteArray data = store->read(store->size());
                    store->close();
                    QImage img;
                    if (img.loadFromData(data)) {
                        return img;
                    }
                }
            }
        }
        return QImage();
    }

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    return reader.read();
}

bool isAnimatedArtworkFile(const QString &filePath)
{
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        return false;
    }
    const QString ext = fi.suffix().toLower();
    if (isGifExtension(ext) || isVideoExtension(ext)) {
        return true;
    }
    if (ext == QLatin1String("kra") || ext == QLatin1String("krz")) {
        QScopedPointer<KoStore> store(KoStore::createStore(filePath, KoStore::Read, QByteArray(), KoStore::Zip));
        if (!store || store->bad()) {
            return false;
        }
        if (!store->hasFile(QStringLiteral("maindoc.xml")) || !store->open(QStringLiteral("maindoc.xml"))) {
            return false;
        }
        const QByteArray xmlBytes = store->read(store->size());
        store->close();

        // Fast inspect: Krita animated layers reference keyframe XML files via keyframes="..."
        const QString xml = QString::fromUtf8(xmlBytes);
        static const QRegularExpression kfAttrRx(QStringLiteral("keyframes=\"([^\"]+)\""));
        QRegularExpressionMatchIterator it = kfAttrRx.globalMatch(xml);
        if (!it.hasNext()) {
            return false;
        }
        // Check whether any referenced keyframes file has >= 2 keyframes
        QString docPrefix;
        static const QRegularExpression imgNameRx(QStringLiteral("<IMAGE[^>]+name=\"([^\"]+)\""));
        const QRegularExpressionMatch imgMatch = imgNameRx.match(xml);
        if (imgMatch.hasMatch()) {
            docPrefix = imgMatch.captured(1) + QStringLiteral("/layers/");
        }
        while (it.hasNext()) {
            const QString relKf = it.next().captured(1);
            const QStringList candidates = {
                docPrefix + relKf,
                QStringLiteral("layers/") + relKf,
                relKf
            };
            for (const QString &cand : candidates) {
                if (store->hasFile(cand) && store->open(cand)) {
                    const QByteArray kfBytes = store->read(store->size());
                    store->close();
                    if (kfBytes.count("<keyframe") >= 2) {
                        return true;
                    }
                    break;
                }
            }
        }
    }
    return false;
}

bool importMediaIntoBundle(const MCanvasSketchbookDoc &doc,
                           const QString &sourceFilePath,
                           MCanvasSketchbookItem *outItem,
                           QString *errorOut)
{
    if (!outItem || doc.bundleDir.isEmpty()) {
        return false;
    }
    const QFileInfo fi(sourceFilePath);
    if (!fi.exists()) {
        if (errorOut) *errorOut = QStringLiteral("Source file does not exist.");
        return false;
    }

    QDir assetsDir(QDir(doc.bundleDir).filePath(QStringLiteral("assets")));
    assetsDir.mkpath(QStringLiteral("."));

    const QString ext = fi.suffix().toLower();
    const QString uid = makeId();

    MCanvasSketchbookItem item;
    item.id = uid;
    item.originalName = fi.fileName();

    QSize mediaSize(doc.pageWidthPx, doc.pageHeightPx);

    if (isKraOrOraExtension(ext)) {
        // If this .kra/.krz file is an animation, render its frames into a live looping GIF for Sketchbook playback!
        bool importedAsAnimGif = false;
        const QString ffmpeg = findFfmpegExecutable();
        if (!ffmpeg.isEmpty() && isAnimatedArtworkFile(sourceFilePath)) {
            QScopedPointer<KisDocument> animDoc(KisPart::instance()->createDocument());
            if (animDoc) {
                animDoc->setFileBatchMode(true);
                if (animDoc->openPath(sourceFilePath, KisDocument::DontAddToRecent) && animDoc->image()) {
                    KisImageSP img = animDoc->image();
                    KisImageAnimationInterface *anim = img->animationInterface();
                    if (anim && anim->hasAnimation()) {
                        // Scan actual keyframe times across all layers to avoid long empty trailing hold tails
                        int minKey = INT_MAX;
                        int maxKey = -1;
                        int totalKeys = 0;
                        std::function<void(KisNodeSP)> scanNode = [&](KisNodeSP n) {
                            if (!n) return;
                            const auto channels = n->keyframeChannels();
                            for (KisKeyframeChannel *ch : channels) {
                                if (!ch) continue;
                                const QSet<int> times = ch->allKeyframeTimes();
                                totalKeys += times.size();
                                for (int t : times) {
                                    if (t < minKey) minKey = t;
                                    if (t > maxKey) maxKey = t;
                                }
                            }
                            for (KisNodeSP c = n->firstChild(); c; c = c->nextSibling()) {
                                scanNode(c);
                            }
                        };
                        scanNode(img->root());

                        const KisTimeSpan docRange = anim->documentPlaybackRange();
                        int startF = (docRange.isValid()) ? docRange.start() : (minKey < INT_MAX ? minKey : 0);
                        int endF = (docRange.isValid() && !docRange.isInfinite())
                                       ? docRange.end()
                                       : qMax(maxKey, anim->totalLength() - 1);
                        if (maxKey > startF && endF > maxKey + 24) {
                            endF = maxKey + 1;
                        }

                        if (totalKeys >= 2 && endF > startF) {
                            const int totalSpan = endF - startF + 1;
                            const int step = qMax(1, (totalSpan + 149) / 150);
                            const int fps = qBound(1, qRound(double(qMax(1, anim->framerate())) / double(step)), 30);

                            QTemporaryDir tmpDir;
                            if (tmpDir.isValid()) {
                                int frameIdx = 0;
                                const QString posterRel = QStringLiteral("assets/gif_%1_poster.png").arg(uid);
                                const QString posterAbs = QDir(doc.bundleDir).filePath(posterRel);

                                for (int f = startF; f <= endF; f += step) {
                                    anim->switchCurrentTimeAsync(f, KisImageAnimationInterface::STAO_FORCE_REGENERATION);
                                    img->waitForDone();
                                    QImage frameImg = img->projection()->convertToQImage(nullptr, img->bounds());
                                    if (frameImg.isNull()) continue;
                                    if (frameImg.width() > 720 || frameImg.height() > 720) {
                                        frameImg = frameImg.scaled(720, 720, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                                    }
                                    if (frameIdx == 0) {
                                        frameImg.save(posterAbs, "PNG");
                                    }
                                    frameImg.save(
                                        QDir(tmpDir.path()).filePath(QStringLiteral("frame_%1.png").arg(frameIdx, 4, 10, QLatin1Char('0'))),
                                        "PNG");
                                    ++frameIdx;
                                }

                                if (frameIdx >= 2) {
                                    const QString gifRel = QStringLiteral("assets/gif_%1.gif").arg(uid);
                                    const QString gifAbs = QDir(doc.bundleDir).filePath(gifRel);
                                    QProcess proc;
                                    proc.start(ffmpeg, {
                                        QStringLiteral("-y"),
                                        QStringLiteral("-framerate"), QString::number(fps),
                                        QStringLiteral("-i"), QDir(tmpDir.path()).filePath(QStringLiteral("frame_%04d.png")),
                                        QStringLiteral("-vf"), QStringLiteral("split[s0][s1];[s0]palettegen=max_colors=256:reserve_transparent=1[p];[s1][p]paletteuse=alpha_threshold=128:dither=bayer"),
                                        QStringLiteral("-loop"), QStringLiteral("0"),
                                        gifAbs
                                    });
                                    if (proc.waitForFinished(45000) && QFileInfo::exists(gifAbs) && QFileInfo(gifAbs).size() > 0) {
                                        item.kind = MCanvasBookMediaKind::Gif;
                                        item.assetRelPath = gifRel;
                                        if (QFileInfo::exists(posterAbs)) {
                                            item.posterRelPath = posterRel;
                                        }
                                        mediaSize = img->bounds().size();
                                        importedAsAnimGif = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        if (!importedAsAnimGif) {
            const QImage img = loadArtworkOrImageFile(sourceFilePath);
            if (img.isNull()) {
                if (errorOut) *errorOut = QStringLiteral("Could not extract preview image from artwork file.");
                return false;
            }
            const QString rel = QStringLiteral("assets/art_%1.png").arg(uid);
            if (!img.save(QDir(doc.bundleDir).filePath(rel), "PNG")) {
                if (errorOut) *errorOut = QStringLiteral("Failed to save extracted artwork PNG.");
                return false;
            }
            item.kind = MCanvasBookMediaKind::Image;
            item.assetRelPath = rel;
            mediaSize = img.size();
        }
    } else if (isGifExtension(ext)) {
        const QString rel = QStringLiteral("assets/gif_%1.gif").arg(uid);
        const QString dst = QDir(doc.bundleDir).filePath(rel);
        QFile::remove(dst);
        if (!QFile::copy(sourceFilePath, dst)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to copy GIF into sketchbook.");
            return false;
        }
        item.kind = MCanvasBookMediaKind::Gif;
        item.assetRelPath = rel;
        QImageReader reader(dst);
        if (reader.size().isValid()) {
            mediaSize = reader.size();
        }
        // Save first-frame poster for crisp PDF export
        const QImage firstFrame = reader.read();
        if (!firstFrame.isNull()) {
            const QString posterRel = QStringLiteral("assets/gif_%1_poster.png").arg(uid);
            if (firstFrame.save(QDir(doc.bundleDir).filePath(posterRel), "PNG")) {
                item.posterRelPath = posterRel;
            }
        }
    } else if (isVideoExtension(ext)) {
        const QString rel = QStringLiteral("assets/vid_%1.%2").arg(uid, ext);
        const QString dst = QDir(doc.bundleDir).filePath(rel);
        QFile::remove(dst);
        if (!QFile::copy(sourceFilePath, dst)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to copy video into sketchbook.");
            return false;
        }
        item.kind = MCanvasBookMediaKind::Video;
        item.assetRelPath = rel;

        // Extract high-res poster PNG + looping animated GIF preview via ffmpeg if available
        const QString ffmpeg = findFfmpegExecutable();
        if (!ffmpeg.isEmpty()) {
            const QString posterRel = QStringLiteral("assets/vid_%1_poster.png").arg(uid);
            const QString posterAbs = QDir(doc.bundleDir).filePath(posterRel);
            QProcess p1;
            p1.start(ffmpeg, {
                QStringLiteral("-y"), QStringLiteral("-i"), dst,
                QStringLiteral("-vframes"), QStringLiteral("1"),
                posterAbs
            });
            if (p1.waitForFinished(15000) && QFileInfo::exists(posterAbs)) {
                item.posterRelPath = posterRel;
                QImage pImg(posterAbs);
                if (!pImg.isNull()) {
                    mediaSize = pImg.size();
                }
            }

            // Generate smooth looping GIF preview (capped to 10s, 12fps, 480px max width) for live QPainter playback
            const QString prevRel = QStringLiteral("assets/vid_%1_loop.gif").arg(uid);
            const QString prevAbs = QDir(doc.bundleDir).filePath(prevRel);
            QProcess p2;
            p2.start(ffmpeg, {
                QStringLiteral("-y"), QStringLiteral("-t"), QStringLiteral("10"),
                QStringLiteral("-i"), dst,
                QStringLiteral("-vf"), QStringLiteral("fps=12,scale='min(480,iw)':-1:flags=lanczos,split[s0][s1];[s0]palettegen=max_colors=128[p];[s1][p]paletteuse"),
                QStringLiteral("-loop"), QStringLiteral("0"),
                prevAbs
            });
            if (p2.waitForFinished(25000) && QFileInfo::exists(prevAbs)) {
                item.previewRelPath = prevRel;
            }
        }
    } else {
        // Standard raster image (PNG, JPG, WebP, BMP, TIFF, SVG)
        const QImage img = loadArtworkOrImageFile(sourceFilePath);
        if (img.isNull()) {
            if (errorOut) *errorOut = QStringLiteral("Unsupported or unreadable image format.");
            return false;
        }
        const QString safeExt = ext.isEmpty() ? QStringLiteral("png") : ext;
        const QString rel = QStringLiteral("assets/img_%1.%2").arg(uid, safeExt);
        const QString dst = QDir(doc.bundleDir).filePath(rel);
        QFile::remove(dst);
        if (!QFile::copy(sourceFilePath, dst)) {
            if (!img.save(dst, "PNG")) {
                if (errorOut) *errorOut = QStringLiteral("Failed to save image into sketchbook.");
                return false;
            }
        }
        item.kind = MCanvasBookMediaKind::Image;
        item.assetRelPath = rel;
        mediaSize = img.size();
    }

    // Fit nicely inside the page with comfortable margins while preserving original aspect ratio
    const qreal pageAspect = qreal(qMax(1, doc.pageWidthPx)) / qreal(qMax(1, doc.pageHeightPx));
    const qreal imgAspect = qreal(qMax(1, mediaSize.width())) / qreal(qMax(1, mediaSize.height()));
    const qreal maxBox = 0.80;
    qreal normW = maxBox;
    qreal normH = (normW * pageAspect) / imgAspect;
    if (normH > maxBox) {
        normH = maxBox;
        normW = (normH * imgAspect) / pageAspect;
    }
    item.w = qBound(0.12, normW, 0.94);
    item.h = qBound(0.12, normH, 0.94);
    item.x = (1.0 - item.w) * 0.5;
    item.y = (1.0 - item.h) * 0.5;

    *outItem = item;
    return true;
}

bool importCoverImageIntoBundle(const MCanvasSketchbookDoc &doc,
                                const QString &sourceFilePath,
                                QString *outRelPath,
                                QString *errorOut)
{
    if (!outRelPath || doc.bundleDir.isEmpty()) return false;
    const QImage img = loadArtworkOrImageFile(sourceFilePath);
    if (img.isNull()) {
        if (errorOut) *errorOut = QStringLiteral("Could not load cover image.");
        return false;
    }
    QDir(doc.bundleDir).mkpath(QStringLiteral("assets"));
    const QString rel = QStringLiteral("assets/cover_%1.png").arg(makeId());
    if (!img.save(QDir(doc.bundleDir).filePath(rel), "PNG")) {
        if (errorOut) *errorOut = QStringLiteral("Failed to write cover image.");
        return false;
    }
    *outRelPath = rel;
    return true;
}

QString flipDirectionLabel(MCanvasBookFlipDir dir)
{
    switch (dir) {
    case MCanvasBookFlipDir::RightToLeft: return QStringLiteral("Right → Left (Western Book)");
    case MCanvasBookFlipDir::LeftToRight: return QStringLiteral("Left → Right (Manga / RTL)");
    case MCanvasBookFlipDir::BottomToTop: return QStringLiteral("Bottom → Top (Top-Bound Pad)");
    case MCanvasBookFlipDir::TopToBottom: return QStringLiteral("Top → Bottom (Bottom-Bound Pad)");
    }
    return QStringLiteral("Right → Left");
}

QString paperTemplateLabel(MCanvasPaperTemplate tpl)
{
    switch (tpl) {
    case MCanvasPaperTemplate::Blank:         return QStringLiteral("Blank Paper");
    case MCanvasPaperTemplate::DotGrid:       return QStringLiteral("Dot Grid");
    case MCanvasPaperTemplate::SquareGrid:    return QStringLiteral("Graph Grid");
    case MCanvasPaperTemplate::Lined:         return QStringLiteral("Ruled Lined");
    case MCanvasPaperTemplate::Isometric:     return QStringLiteral("Isometric Grid");
    case MCanvasPaperTemplate::Storyboard2x2: return QStringLiteral("Storyboard 2×2");
    case MCanvasPaperTemplate::Comic3Panel:   return QStringLiteral("Comic 3-Panel");
    }
    return QStringLiteral("Blank Paper");
}

QString frameStyleLabel(MCanvasItemFrameStyle style)
{
    switch (style) {
    case MCanvasItemFrameStyle::None:         return QStringLiteral("No Frame");
    case MCanvasItemFrameStyle::WashiTop:     return QStringLiteral("Washi Tape (Top)");
    case MCanvasItemFrameStyle::WashiCorners: return QStringLiteral("Washi Tape (Corners)");
    case MCanvasItemFrameStyle::Polaroid:     return QStringLiteral("Polaroid Frame");
    case MCanvasItemFrameStyle::CleanBorder:  return QStringLiteral("Gallery Border");
    }
    return QStringLiteral("No Frame");
}

} // namespace MCanvasSketchbookStore
