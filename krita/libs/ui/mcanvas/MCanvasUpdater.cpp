/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasUpdater.h"

#include "MCanvasCompat.h"
#include "MCanvasNotifications.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>

#ifdef Q_OS_ANDROID
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QJniObject>
#else
#include <QAndroidJniObject>
#endif
#endif

namespace {

struct AssetCandidate {
    QString name;
    QUrl url;
    qint64 size {0};
};

AssetCandidate pickBestAssetForCurrentPlatform(const QJsonArray &assets)
{
    QList<AssetCandidate> all;
    for (const QJsonValue &v : assets) {
        if (!v.isObject()) continue;
        const QJsonObject o = v.toObject();
        AssetCandidate c;
        c.name = o.value(QStringLiteral("name")).toString();
        c.url = QUrl(o.value(QStringLiteral("browser_download_url")).toString());
        c.size = o.value(QStringLiteral("size")).toVariant().toLongLong();
        if (!c.name.isEmpty() && c.url.isValid()) {
            all.append(c);
        }
    }

    auto findMatching = [&all](const QStringList &requiredTokens, const QString &suffix) -> AssetCandidate {
        for (const AssetCandidate &c : all) {
            const QString lower = c.name.toLower();
            if (!suffix.isEmpty() && !lower.endsWith(suffix)) {
                continue;
            }
            bool ok = true;
            for (const QString &tok : requiredTokens) {
                if (!lower.contains(tok)) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                return c;
            }
        }
        return {};
    };

#if defined(Q_OS_ANDROID)
    const QString abi = MCanvasUpdater::currentAbiTag().toLower();
    AssetCandidate exact = findMatching({abi}, QStringLiteral(".apk"));
    if (exact.url.isValid()) return exact;
    AssetCandidate universal = findMatching({QStringLiteral("universal")}, QStringLiteral(".apk"));
    if (universal.url.isValid()) return universal;
    return findMatching({}, QStringLiteral(".apk"));
#elif defined(Q_OS_WIN)
    for (const QString &suf : {QStringLiteral(".exe"), QStringLiteral(".msix"), QStringLiteral(".msi"), QStringLiteral(".zip")}) {
        AssetCandidate hit = findMatching({}, suf);
        if (hit.url.isValid()) return hit;
    }
    return {};
#elif defined(Q_OS_MACOS)
    for (const QString &suf : {QStringLiteral(".dmg"), QStringLiteral(".pkg")}) {
        AssetCandidate hit = findMatching({}, suf);
        if (hit.url.isValid()) return hit;
    }
    return {};
#else
    AssetCandidate appImg = findMatching({}, QStringLiteral(".appimage"));
    if (appImg.url.isValid()) return appImg;
    AssetCandidate tarGz = findMatching({QStringLiteral("linux")}, QStringLiteral(".tar.gz"));
    if (tarGz.url.isValid()) return tarGz;
    return findMatching({QStringLiteral("linux")}, QStringLiteral(".tar.xz"));
#endif
}

} // namespace

MCanvasUpdater::MCanvasUpdater(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
{
}

MCanvasUpdater *MCanvasUpdater::instance()
{
    static MCanvasUpdater s_instance;
    return &s_instance;
}

void MCanvasUpdater::setHostWindow(QWidget *hostWindow)
{
    m_hostWindow = hostWindow;
}

QString MCanvasUpdater::currentVersion()
{
    return QStringLiteral(MCANVAS_APP_VERSION);
}

QString MCanvasUpdater::currentAbiTag()
{
#if defined(Q_OS_ANDROID)
#if defined(Q_PROCESSOR_ARM_64)
    return QStringLiteral("arm64-v8a");
#elif defined(Q_PROCESSOR_X86_64)
    return QStringLiteral("x86_64");
#elif defined(Q_PROCESSOR_ARM)
    return QStringLiteral("armeabi-v7a");
#else
    return QSysInfo::currentCpuArchitecture();
#endif
#else
    return QSysInfo::currentCpuArchitecture();
#endif
}

void MCanvasUpdater::checkForUpdates(bool userInitiated)
{
    if (m_checking) {
        return;
    }

    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    if (!userInitiated && !grp.readEntry(QStringLiteral("AutoCheckUpdates"), true)) {
        return;
    }

    m_checking = true;
    const QUrl apiUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest")
                          .arg(QStringLiteral(MCANVAS_GITHUB_REPO)));
    QNetworkRequest req(apiUrl);
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("mCanvas/%1 (%2)").arg(currentVersion(), MCanvasNotificationManager::currentPlatformTag()));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, userInitiated]() {
        m_checking = false;
        reply->deleteLater();

        const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            if (userInitiated) {
                if (httpStatus == 404) {
                    MCanvasNotificationManager::instance()->notify(
                        tr("mCanvas is Up to Date"),
                        tr("Current version: v%1 (no GitHub releases published yet).").arg(currentVersion()),
                        MCanvasNoticeKind::Info);
                } else {
                    MCanvasNotificationManager::instance()->notify(
                        tr("Update Check Failed"),
                        tr("Could not reach GitHub Releases (%1). Please check your internet connection.")
                            .arg(reply->errorString()),
                        MCanvasNoticeKind::Warning);
                }
            }
            return;
        }

        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject()) {
            return;
        }
        const QJsonObject root = doc.object();
        const QString tag = root.value(QStringLiteral("tag_name")).toString().trimmed();
        if (tag.isEmpty()) {
            return;
        }

        if (!MCanvasNotificationManager::isVersionOlder(currentVersion(), tag)) {
            if (userInitiated) {
                MCanvasNotificationManager::instance()->notify(
                    tr("You're Up to Date"),
                    tr("mCanvas v%1 is the latest version.").arg(currentVersion()),
                    MCanvasNoticeKind::Success);
            }
            return;
        }

        KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
        const QString skippedTag = grp.readEntry(QStringLiteral("SkippedUpdateVersion"), QString());
        if (!userInitiated && !skippedTag.isEmpty() && skippedTag == tag) {
            return;
        }

        MCanvasReleaseInfo rel;
        rel.version = tag;
        rel.title = root.value(QStringLiteral("name")).toString().trimmed();
        if (rel.title.isEmpty()) {
            rel.title = tr("mCanvas %1 Available").arg(tag);
        }
        rel.releaseNotes = root.value(QStringLiteral("body")).toString().trimmed();
        if (rel.releaseNotes.isEmpty()) {
            rel.releaseNotes = tr("A new version of mCanvas (%1) is ready to install.").arg(tag);
        }
        rel.releasePageUrl = QUrl(root.value(QStringLiteral("html_url")).toString());

        const AssetCandidate asset = pickBestAssetForCurrentPlatform(root.value(QStringLiteral("assets")).toArray());
        rel.assetName = asset.name;
        rel.assetDownloadUrl = asset.url;
        rel.assetSizeBytes = asset.size;

        Q_EMIT updateAvailable(rel);

        MCanvasNotificationManager::instance()->notify(
            tr("Update Available: %1").arg(rel.version),
            tr("New mCanvas release is ready to install right inside the app."),
            MCanvasNoticeKind::Update,
            tr("Install"),
            [this, rel]() { showUpdateDialog(rel); },
            false,
            9000,
            QStringLiteral("update:") + rel.version);

        if (userInitiated) {
            showUpdateDialog(rel);
        }
    });
}

void MCanvasUpdater::showUpdateDialog(const MCanvasReleaseInfo &release)
{
    const QString headerMsg = tr("Version %1 (installed: v%2)\n\n%3")
                                  .arg(release.version, currentVersion(), release.releaseNotes);

    auto *dlg = new MCanvasPopupDialog(release.title, headerMsg, MCanvasNoticeKind::Update, m_hostWindow);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);

    if (release.assetDownloadUrl.isValid()) {
        dlg->setPrimaryAction(
            tr("Download & Install"),
            [this, release, dlg]() {
                downloadAndInstall(release, dlg);
            },
            false);
    } else if (release.releasePageUrl.isValid()) {
        dlg->setPrimaryAction(
            tr("Open Release Page"),
            [release]() {
                QDesktopServices::openUrl(release.releasePageUrl);
            },
            true);
    }

    dlg->setSecondaryAction(
        tr("Later"),
        [this]() {
            if (m_activeDownload) {
                m_activeDownload->abort();
            }
        },
        true);

    dlg->show();
    dlg->raise();
}

void MCanvasUpdater::downloadAndInstall(const MCanvasReleaseInfo &release, MCanvasPopupDialog *dialog)
{
    if (!release.assetDownloadUrl.isValid()) {
        return;
    }

    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cacheDir.isEmpty()) {
        cacheDir = QDir::tempPath();
    }
    QDir updatesDir(cacheDir + QStringLiteral("/updates"));
    updatesDir.mkpath(QStringLiteral("."));
    const QString targetPath = updatesDir.filePath(release.assetName);

    auto *outFile = new QFile(targetPath, this);
    if (!outFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        outFile->deleteLater();
        MCanvasNotificationManager::instance()->notify(
            tr("Download Error"),
            tr("Could not create update file at %1").arg(targetPath),
            MCanvasNoticeKind::Warning);
        return;
    }

    if (dialog) {
        dialog->setPrimaryEnabled(false);
        dialog->setPrimaryText(tr("Downloading…"));
        dialog->setProgressVisible(true);
        dialog->setProgress(0, tr("Connecting to download %1…").arg(release.assetName));
    }

    QNetworkRequest req(release.assetDownloadUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("mCanvas/%1").arg(currentVersion()));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_net->get(req);
    m_activeDownload = reply;
    QPointer<MCanvasPopupDialog> safeDlg(dialog);

    connect(reply, &QNetworkReply::readyRead, this, [reply, outFile]() {
        if (outFile->isOpen()) {
            outFile->write(reply->readAll());
        }
    });

    connect(reply, &QNetworkReply::downloadProgress, this, [safeDlg, release](qint64 rec, qint64 total) {
        if (!safeDlg) return;
        const qint64 denom = (total > 0) ? total : release.assetSizeBytes;
        const int pct = (denom > 0) ? qBound(0, int((rec * 100) / denom), 100) : 0;
        const double recMb = double(rec) / (1024.0 * 1024.0);
        const double totMb = double(denom) / (1024.0 * 1024.0);
        const QString status = (denom > 0)
                                   ? tr("Downloading %1 — %2 / %3 MB (%4%)")
                                         .arg(release.assetName)
                                         .arg(recMb, 0, 'f', 1)
                                         .arg(totMb, 0, 'f', 1)
                                         .arg(pct)
                                   : tr("Downloading %1 — %2 MB…")
                                         .arg(release.assetName)
                                         .arg(recMb, 0, 'f', 1);
        safeDlg->setProgress(pct, status);
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, outFile, targetPath, safeDlg]() {
        if (outFile->isOpen()) {
            outFile->write(reply->readAll());
            outFile->flush();
            outFile->close();
        }
        outFile->deleteLater();
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            QFile::remove(targetPath);
            if (reply->error() != QNetworkReply::OperationCanceledError) {
                if (safeDlg) {
                    safeDlg->setProgress(0, tr("Download failed: %1").arg(reply->errorString()));
                    safeDlg->setPrimaryEnabled(true);
                    safeDlg->setPrimaryText(tr("Retry Download"));
                }
            }
            return;
        }

        if (safeDlg) {
            safeDlg->setProgress(100, tr("Download complete! Launching installer…"));
        }

        QString errMsg;
        if (launchPlatformInstaller(targetPath, &errMsg)) {
            MCanvasNotificationManager::instance()->notify(
                tr("Installer Launched"),
                tr("Follow the prompt to finish updating mCanvas."),
                MCanvasNoticeKind::Success);
            if (safeDlg) {
                safeDlg->accept();
            }
        } else {
            if (safeDlg) {
                safeDlg->setProgress(100, errMsg);
                safeDlg->setPrimaryEnabled(true);
                safeDlg->setPrimaryText(tr("Open Folder"));
                safeDlg->setPrimaryAction(
                    tr("Open Folder"),
                    [targetPath]() {
                        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(targetPath).absolutePath()));
                    },
                    true);
            }
        }
    });
}

bool MCanvasUpdater::launchPlatformInstaller(const QString &downloadedFilePath, QString *errorOut)
{
#if defined(Q_OS_ANDROID)
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const jboolean ok = QJniObject::callStaticMethod<jboolean>(
        "org/mcanvas/app/MCanvasUpdateInstaller",
        "installApk",
        "(Ljava/lang/String;)Z",
        QJniObject::fromString(downloadedFilePath).object<jstring>());
#else
    const jboolean ok = QAndroidJniObject::callStaticMethod<jboolean>(
        "org/mcanvas/app/MCanvasUpdateInstaller",
        "installApk",
        "(Ljava/lang/String;)Z",
        QAndroidJniObject::fromString(downloadedFilePath).object<jstring>());
#endif
    if (!ok && errorOut) {
        *errorOut = tr("Please grant \"Install Unknown Apps\" permission for mCanvas in Android Settings, then tap install again.");
    }
    return bool(ok);

#elif defined(Q_OS_WIN)
    if (downloadedFilePath.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
        if (QProcess::startDetached(downloadedFilePath, {})) {
            return true;
        }
    }
    if (QDesktopServices::openUrl(QUrl::fromLocalFile(downloadedFilePath))) {
        return true;
    }
    if (errorOut) *errorOut = tr("Downloaded update to %1").arg(downloadedFilePath);
    return false;

#elif defined(Q_OS_MACOS)
    if (QDesktopServices::openUrl(QUrl::fromLocalFile(downloadedFilePath))) {
        return true;
    }
    if (errorOut) *errorOut = tr("Downloaded update to %1").arg(downloadedFilePath);
    return false;

#else
    // Linux: if AppImage, mark executable & launch directly; otherwise open file/folder
    if (downloadedFilePath.endsWith(QStringLiteral(".appimage"), Qt::CaseInsensitive)) {
        QFile::setPermissions(downloadedFilePath,
                              QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                              QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
        if (QProcess::startDetached(downloadedFilePath, {})) {
            return true;
        }
    }
    if (QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(downloadedFilePath).absolutePath()))) {
        return true;
    }
    if (errorOut) *errorOut = tr("Downloaded update to %1").arg(downloadedFilePath);
    return false;
#endif
}
