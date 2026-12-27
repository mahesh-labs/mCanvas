/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_UPDATER_H
#define MCANVAS_UPDATER_H

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

class MCanvasPopupDialog;
class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QWidget;

struct MCanvasReleaseInfo {
    QString version;
    QString title;
    QString releaseNotes;
    QUrl releasePageUrl;
    QString assetName;
    QUrl assetDownloadUrl;
    qint64 assetSizeBytes {0};
};

/**
 * Cross-platform In-App Updater for Linux, Windows, macOS, and Android:
 *  - Checks GitHub Releases API asynchronously for newer semantic versions
 *  - Selects the exact installer/APK/AppImage/DMG asset for the current OS & ABI
 *  - Downloads inside the app with live progress bar and launches the native installer
 */
class MCanvasUpdater : public QObject
{
    Q_OBJECT

public:
    static MCanvasUpdater *instance();

    void setHostWindow(QWidget *hostWindow);
    void checkForUpdates(bool userInitiated = false);
    void downloadAndInstall(const MCanvasReleaseInfo &release, MCanvasPopupDialog *dialog);

    static QString currentVersion();
    static QString currentAbiTag();

Q_SIGNALS:
    void updateAvailable(const MCanvasReleaseInfo &release);

private:
    explicit MCanvasUpdater(QObject *parent = nullptr);
    void showUpdateDialog(const MCanvasReleaseInfo &release);
    bool launchPlatformInstaller(const QString &downloadedFilePath, QString *errorOut);

    QNetworkAccessManager *m_net {nullptr};
    QPointer<QWidget> m_hostWindow;
    QPointer<QNetworkReply> m_activeDownload;
    bool m_checking {false};
};

#endif // MCANVAS_UPDATER_H
