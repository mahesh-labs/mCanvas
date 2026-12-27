/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_NOTIFICATIONS_H
#define MCANVAS_NOTIFICATIONS_H

#include <QDateTime>
#include <QDialog>
#include <QFrame>
#include <QList>
#include <QObject>
#include <QString>
#include <QWidget>
#include <functional>

class QLabel;
class QNetworkAccessManager;
class QProgressBar;
class QPushButton;
class QTextBrowser;
class QVBoxLayout;

enum class MCanvasNoticeKind {
    Info = 0,
    Success = 1,
    Warning = 2,
    Update = 3,
    Announcement = 4
};

struct MCanvasNotificationItem {
    QString id;
    QString title;
    QString message;
    MCanvasNoticeKind kind {MCanvasNoticeKind::Info};
    QString actionLabel;
    std::function<void()> actionCallback;
    QDateTime timestamp;
    bool read {false};
    bool modalPopup {false};
    int durationMs {5500};
};

/**
 * Cross-platform notification manager for Desktop (Linux/Windows/macOS) & Android:
 *  - In-app floating toast banners
 *  - In-app frameless modal popup dialogs (announcements, alerts, update prompts)
 *  - Notification Center history + unread count badge
 *  - Remote announcements feed (notifications.json) filtered by platform & version
 */
class MCanvasNotificationManager : public QObject
{
    Q_OBJECT

public:
    static MCanvasNotificationManager *instance();

    void notify(const QString &title,
                const QString &message,
                MCanvasNoticeKind kind = MCanvasNoticeKind::Info,
                const QString &actionLabel = QString(),
                const std::function<void()> &actionCallback = nullptr,
                bool modalPopup = false,
                int durationMs = 5500,
                const QString &id = QString());

    void showPopup(const QString &title,
                   const QString &message,
                   MCanvasNoticeKind kind = MCanvasNoticeKind::Announcement,
                   const QString &primaryLabel = QString(),
                   const std::function<void()> &primaryAction = nullptr,
                   const QString &secondaryLabel = QString(),
                   const std::function<void()> &secondaryAction = nullptr);

    void fetchRemoteAnnouncements();

    QList<MCanvasNotificationItem> items() const { return m_items; }
    int unreadCount() const;
    void markAllRead();
    void clearAll();

    static QString currentPlatformTag();
    static bool isVersionOlder(const QString &currentVer, const QString &targetVer);

Q_SIGNALS:
    void toastRequested(const MCanvasNotificationItem &item);
    void popupRequested(const QString &title,
                        const QString &message,
                        MCanvasNoticeKind kind,
                        const QString &primaryLabel,
                        const std::function<void()> &primaryAction,
                        const QString &secondaryLabel,
                        const std::function<void()> &secondaryAction);
    void historyChanged();

private:
    explicit MCanvasNotificationManager(QObject *parent = nullptr);
    void sendNativeNotificationIfBackgrounded(const QString &title, const QString &message);

    QList<MCanvasNotificationItem> m_items;
    QNetworkAccessManager *m_net {nullptr};
};

/**
 * Floating toast banner host anchored inside KisMainWindow (all platforms).
 */
class MCanvasToastHost : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasToastHost(QWidget *parent = nullptr);
    void showToast(const MCanvasNotificationItem &item);
    void repositionInParent();

private:
    QVBoxLayout *m_layout {nullptr};
};

/**
 * Reusable cross-platform frameless in-app popup message dialog
 * (supports announcements, alerts, release notes, and optional progress bar).
 */
class MCanvasPopupDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MCanvasPopupDialog(const QString &title,
                                const QString &message,
                                MCanvasNoticeKind kind = MCanvasNoticeKind::Info,
                                QWidget *parent = nullptr);

    void setPrimaryAction(const QString &label, const std::function<void()> &callback, bool closeOnClick = true);
    void setSecondaryAction(const QString &label, const std::function<void()> &callback, bool closeOnClick = true);
    void setProgressVisible(bool visible);
    void setProgress(int percent, const QString &statusText = QString());
    void setPrimaryEnabled(bool enabled);
    void setPrimaryText(const QString &label);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *m_dragHeader {nullptr};
    QLabel *m_statusLabel {nullptr};
    QProgressBar *m_progressBar {nullptr};
    QPushButton *m_primaryBtn {nullptr};
    QPushButton *m_secondaryBtn {nullptr};
    std::function<void()> m_primaryCb;
    std::function<void()> m_secondaryCb;
    bool m_primaryClose {true};
    bool m_secondaryClose {true};
};

/**
 * Popover sheet listing notification history + quick Check for Updates trigger.
 */
class MCanvasNotificationsSheet : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasNotificationsSheet(QWidget *parent = nullptr);

Q_SIGNALS:
    void requestClosePopover();
    void requestCheckUpdates();

private:
    void rebuildList();
    QVBoxLayout *m_listLayout {nullptr};
};

#endif // MCANVAS_NOTIFICATIONS_H
