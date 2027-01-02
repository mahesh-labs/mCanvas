/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasNotifications.h"

#include "MCanvasCompat.h"
#include "MCanvasIcons.h"
#include "MCanvasTheme.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QApplication>
#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QWindow>

#ifdef Q_OS_ANDROID
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QJniObject>
#else
#include <QAndroidJniObject>
#endif
#endif

namespace {

QString kindGlyph(MCanvasNoticeKind kind)
{
    switch (kind) {
    case MCanvasNoticeKind::Success: return QStringLiteral("✓");
    case MCanvasNoticeKind::Warning: return QStringLiteral("⚠");
    case MCanvasNoticeKind::Update: return QStringLiteral("⬇");
    case MCanvasNoticeKind::Announcement: return QStringLiteral("★");
    default: return QStringLiteral("ℹ");
    }
}

QColor kindColor(MCanvasNoticeKind kind)
{
    const QColor accent = MCanvasTheme::loadConfig().accentColor;
    switch (kind) {
    case MCanvasNoticeKind::Success: return QColor(QStringLiteral("#22C55E"));
    case MCanvasNoticeKind::Warning: return QColor(QStringLiteral("#F59E0B"));
    case MCanvasNoticeKind::Update: return accent.isValid() ? accent : QColor(QStringLiteral("#3B82F6"));
    case MCanvasNoticeKind::Announcement: return accent.isValid() ? accent : QColor(QStringLiteral("#8B5CF6"));
    default: return accent.isValid() ? accent : QColor(QStringLiteral("#3B82F6"));
    }
}

QList<int> parseSemVer(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) {
        s = s.mid(1);
    }
    const int dashIdx = s.indexOf(QLatin1Char('-'));
    if (dashIdx >= 0) {
        s = s.left(dashIdx);
    }
    const QStringList parts = s.split(QLatin1Char('.'));
    QList<int> nums;
    for (int i = 0; i < 3; ++i) {
        nums.append(i < parts.size() ? parts[i].toInt() : 0);
    }
    return nums;
}

} // namespace

// ============================================================================
// MCanvasNotificationManager
// ============================================================================

MCanvasNotificationManager::MCanvasNotificationManager(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
{
}

MCanvasNotificationManager *MCanvasNotificationManager::instance()
{
    static MCanvasNotificationManager s_instance;
    return &s_instance;
}

QString MCanvasNotificationManager::currentPlatformTag()
{
#if defined(Q_OS_ANDROID)
    return QStringLiteral("android");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#else
    return QStringLiteral("linux");
#endif
}

bool MCanvasNotificationManager::isVersionOlder(const QString &currentVer, const QString &targetVer)
{
    const QList<int> a = parseSemVer(currentVer);
    const QList<int> b = parseSemVer(targetVer);
    for (int i = 0; i < 3; ++i) {
        if (a[i] < b[i]) return true;
        if (a[i] > b[i]) return false;
    }
    return false;
}

void MCanvasNotificationManager::notify(const QString &title,
                                        const QString &message,
                                        MCanvasNoticeKind kind,
                                        const QString &actionLabel,
                                        const std::function<void()> &actionCallback,
                                        bool modalPopup,
                                        int durationMs,
                                        const QString &id)
{
    MCanvasNotificationItem item;
    item.id = id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : id;
    item.title = title;
    item.message = message;
    item.kind = kind;
    item.actionLabel = actionLabel;
    item.actionCallback = actionCallback;
    item.timestamp = QDateTime::currentDateTime();
    item.read = false;
    item.modalPopup = modalPopup;
    item.durationMs = durationMs;

    m_items.prepend(item);
    while (m_items.size() > 40) {
        m_items.removeLast();
    }

    Q_EMIT historyChanged();
    if (modalPopup) {
        Q_EMIT popupRequested(title, message, kind, actionLabel, actionCallback, QString(), nullptr);
    } else {
        Q_EMIT toastRequested(item);
    }
    sendNativeNotificationIfBackgrounded(title, message);
}

void MCanvasNotificationManager::showPopup(const QString &title,
                                           const QString &message,
                                           MCanvasNoticeKind kind,
                                           const QString &primaryLabel,
                                           const std::function<void()> &primaryAction,
                                           const QString &secondaryLabel,
                                           const std::function<void()> &secondaryAction)
{
    Q_EMIT popupRequested(title, message, kind, primaryLabel, primaryAction, secondaryLabel, secondaryAction);
}

int MCanvasNotificationManager::unreadCount() const
{
    int count = 0;
    for (const MCanvasNotificationItem &it : m_items) {
        if (!it.read) {
            ++count;
        }
    }
    return count;
}

void MCanvasNotificationManager::markAllRead()
{
    bool changed = false;
    for (MCanvasNotificationItem &it : m_items) {
        if (!it.read) {
            it.read = true;
            changed = true;
        }
    }
    if (changed) {
        Q_EMIT historyChanged();
    }
}

void MCanvasNotificationManager::clearAll()
{
    if (m_items.isEmpty()) {
        return;
    }
    m_items.clear();
    Q_EMIT historyChanged();
}

void MCanvasNotificationManager::fetchRemoteAnnouncements()
{
    KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
    if (!grp.readEntry(QStringLiteral("RemoteNotificationsEnabled"), true)) {
        return;
    }

    const QUrl url(QStringLiteral("https://raw.githubusercontent.com/%1/main/notifications.json")
                       .arg(QStringLiteral(MCANVAS_GITHUB_REPO)));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("mCanvas/%1").arg(QStringLiteral(MCANVAS_APP_VERSION)));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject()) {
            return;
        }

        const QJsonArray notices = doc.object().value(QStringLiteral("notifications")).toArray();
        KConfigGroup grp = KSharedConfig::openConfig()->group(QStringLiteral("mCanvas"));
        QStringList seenIds = grp.readEntry(QStringLiteral("SeenAnnouncements"), QStringList());
        const QString myPlatform = currentPlatformTag();
        const QString myVer = QStringLiteral(MCANVAS_APP_VERSION);
        bool seenModified = false;

        for (const QJsonValue &val : notices) {
            if (!val.isObject()) continue;
            const QJsonObject o = val.toObject();
            const QString id = o.value(QStringLiteral("id")).toString().trimmed();
            const QString title = o.value(QStringLiteral("title")).toString().trimmed();
            const QString body = o.value(QStringLiteral("message")).toString().trimmed();
            if (id.isEmpty() || title.isEmpty() || seenIds.contains(id)) {
                continue;
            }

            // Platform filter ("all", or array containing current platform)
            const QJsonArray plats = o.value(QStringLiteral("platforms")).toArray();
            bool platMatch = plats.isEmpty();
            for (const QJsonValue &pv : plats) {
                const QString p = pv.toString().toLower();
                if (p == QStringLiteral("all") || p == myPlatform) {
                    platMatch = true;
                    break;
                }
            }
            if (!platMatch) {
                continue;
            }

            // Optional maxVersion filter (show only to versions <= maxVersion)
            const QString maxVer = o.value(QStringLiteral("maxVersion")).toString().trimmed();
            if (!maxVer.isEmpty() && isVersionOlder(maxVer, myVer)) {
                continue;
            }

            const bool asPopup = o.value(QStringLiteral("popup")).toBool(false);
            const QString actionLabel = o.value(QStringLiteral("actionLabel")).toString().trimmed();
            const QString actionUrl = o.value(QStringLiteral("actionUrl")).toString().trimmed();
            std::function<void()> cb;
            if (!actionUrl.isEmpty()) {
                cb = [actionUrl]() {
                    QDesktopServices::openUrl(QUrl(actionUrl));
                };
            }

            const QString kindStr = o.value(QStringLiteral("kind")).toString(QStringLiteral("announcement")).toLower();
            MCanvasNoticeKind kind = MCanvasNoticeKind::Announcement;
            if (kindStr == QStringLiteral("warning")) kind = MCanvasNoticeKind::Warning;
            else if (kindStr == QStringLiteral("info")) kind = MCanvasNoticeKind::Info;
            else if (kindStr == QStringLiteral("update")) kind = MCanvasNoticeKind::Update;
            else if (kindStr == QStringLiteral("success")) kind = MCanvasNoticeKind::Success;

            seenIds.append(id);
            seenModified = true;
            notify(title, body, kind, actionLabel, cb, asPopup, 8000, id);
        }

        if (seenModified) {
            grp.writeEntry(QStringLiteral("SeenAnnouncements"), seenIds);
        }
    });
}

void MCanvasNotificationManager::sendNativeNotificationIfBackgrounded(const QString &title, const QString &message)
{
    if (QApplication::applicationState() == Qt::ApplicationActive) {
        return;
    }
#ifdef Q_OS_ANDROID
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QJniObject::callStaticMethod<void>(
        "org/mcanvas/app/MCanvasUpdateInstaller",
        "showNotification",
        "(Ljava/lang/String;Ljava/lang/String;)V",
        QJniObject::fromString(title).object<jstring>(),
        QJniObject::fromString(message).object<jstring>());
#else
    QAndroidJniObject::callStaticMethod<void>(
        "org/mcanvas/app/MCanvasUpdateInstaller",
        "showNotification",
        "(Ljava/lang/String;Ljava/lang/String;)V",
        QAndroidJniObject::fromString(title).object<jstring>(),
        QAndroidJniObject::fromString(message).object<jstring>());
#endif
#else
    Q_UNUSED(title);
    Q_UNUSED(message);
#endif
}

// ============================================================================
// MCanvasToastHost
// ============================================================================

MCanvasToastHost::MCanvasToastHost(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(10);
    m_layout->setSizeConstraint(QLayout::SetMinimumSize);
    hide();
}

void MCanvasToastHost::showToast(const MCanvasNotificationItem &item)
{
    // Cap concurrent visible toasts to 3 so the canvas stays clean
    while (m_layout->count() >= 3) {
        if (QLayoutItem *old = m_layout->takeAt(0)) {
            if (old->widget()) old->widget()->deleteLater();
            delete old;
        }
    }

    const MCanvasTheme::StyleConfig style = MCanvasTheme::loadConfig();
    const int cardR = qBound(8, qRound(style.boxRadius * 0.72), 18);
    const QColor badgeCol = kindColor(item.kind);
    const bool isLight = (style.themeMode == MCanvasTheme::StudioLight);

    auto *toast = new QFrame(this);
    toast->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    toast->setMinimumHeight(56);
    toast->setStyleSheet(QStringLiteral(
        "QFrame { background-color: %1; border: 1px solid %2; border-radius: %3px; padding: 0px; margin: 0px; }")
        .arg(isLight ? QStringLiteral("rgba(255,255,255,248)") : QStringLiteral("rgba(24,24,32,248)"),
             isLight ? QStringLiteral("rgba(0,0,0,28)") : QStringLiteral("rgba(255,255,255,36)"))
        .arg(cardR));

    auto *row = new QHBoxLayout(toast);
    row->setContentsMargins(14, 12, 12, 12);
    row->setSpacing(12);

    auto *badge = new QLabel(kindGlyph(item.kind), toast);
    badge->setFixedSize(30, 30);
    badge->setAlignment(Qt::AlignCenter);
    badge->setStyleSheet(QStringLiteral(
        "background-color: %1; color: #FFFFFF; border-radius: 15px; font-size: 13px; "
        "font-weight: 700; border: none; padding: 0px; margin: 0px;")
        .arg(badgeCol.name()));
    row->addWidget(badge, 0, Qt::AlignVCenter);

    auto *textCol = new QVBoxLayout();
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(3);

    auto *titleLbl = new QLabel(item.title, toast);
    titleLbl->setWordWrap(true);
    titleLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    titleLbl->setMinimumHeight(18);
    titleLbl->setStyleSheet(QStringLiteral(
        "color: %1; font-size: 13px; font-weight: 700; background: transparent; "
        "border: none; padding: 0px; margin: 0px;")
        .arg(isLight ? QStringLiteral("#1C1C1E") : QStringLiteral("#FFFFFF")));
    textCol->addWidget(titleLbl);

    if (!item.message.isEmpty()) {
        auto *msgLbl = new QLabel(item.message, toast);
        msgLbl->setWordWrap(true);
        msgLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        msgLbl->setMinimumHeight(16);
        msgLbl->setStyleSheet(QStringLiteral(
            "color: %1; font-size: 12px; background: transparent; "
            "border: none; padding: 0px; margin: 0px;")
            .arg(isLight ? QStringLiteral("#4B5563") : QStringLiteral("#D1D1D6")));
        textCol->addWidget(msgLbl);
    }
    row->addLayout(textCol, 1);

    auto dismissToast = [this, toast]() {
        if (!toast) return;
        m_layout->removeWidget(toast);
        toast->deleteLater();
        if (m_layout->count() == 0) {
            hide();
        } else {
            repositionInParent();
        }
    };

    if (!item.actionLabel.isEmpty() && item.actionCallback) {
        auto *actBtn = new QPushButton(item.actionLabel, toast);
        actBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
        actBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: %1; color: #FFFFFF; border: none; border-radius: 10px; "
            "padding: 6px 12px; font-size: 12px; font-weight: 600; }")
            .arg(badgeCol.name()));
        const auto cb = item.actionCallback;
        connect(actBtn, &QPushButton::clicked, toast, [cb, dismissToast]() {
            dismissToast();
            cb();
        });
        row->addWidget(actBtn, 0, Qt::AlignVCenter);
    }

    auto *closeBtn = new QToolButton(toast);
    closeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), isLight, 14));
    closeBtn->setIconSize(QSize(14, 14));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    closeBtn->setFixedSize(26, 26);
    closeBtn->setStyleSheet(QStringLiteral(
        "QToolButton { background: transparent; color: #8E8E93; border: none; border-radius: 13px; padding: 0px; }"
        "QToolButton:hover { background: rgba(255,255,255,20); color: #FFFFFF; }"));
    connect(closeBtn, &QToolButton::clicked, toast, dismissToast);
    row->addWidget(closeBtn, 0, Qt::AlignVCenter);

    m_layout->addWidget(toast);
    show();
    repositionInParent();
    raise();

    if (item.durationMs > 0) {
        QPointer<QFrame> safeToast(toast);
        QTimer::singleShot(item.durationMs, this, [this, safeToast]() {
            if (!safeToast) return;
            m_layout->removeWidget(safeToast);
            safeToast->deleteLater();
            if (m_layout->count() == 0) {
                hide();
            } else {
                repositionInParent();
            }
        });
    }
}

void MCanvasToastHost::repositionInParent()
{
    QWidget *p = parentWidget();
    if (!p || !isVisible()) {
        return;
    }
    const int margin = 16;
    const int availW = qMax(260, p->width() - 2 * margin);
    const int targetW = qMin(400, availW);
    setFixedWidth(targetW);

    // Measure every child toast at the exact target width so multi-line wrapped text never clips!
    int totalH = 0;
    const int spacing = m_layout->spacing();
    int visibleCount = 0;
    for (int i = 0; i < m_layout->count(); ++i) {
        QWidget *w = m_layout->itemAt(i)->widget();
        if (!w) continue;
        w->setFixedWidth(targetW);
        if (w->layout()) {
            w->layout()->activate();
        }
        const int h = w->hasHeightForWidth()
                          ? qMax(w->minimumHeight(), w->heightForWidth(targetW))
                          : qMax(w->minimumHeight(), w->sizeHint().height());
        w->setFixedHeight(h);
        if (visibleCount > 0) {
            totalH += spacing;
        }
        totalH += h;
        ++visibleCount;
    }
    m_layout->activate();
    const int finalH = qMax(56, totalH);
    setFixedHeight(finalH);
    resize(targetW, finalH);

    const int x = (p->width() - targetW) / 2;
    const int y = 68;
    move(qMax(margin, x), y);
    raise();
}

// ============================================================================
// MCanvasPopupDialog
// ============================================================================

MCanvasPopupDialog::MCanvasPopupDialog(const QString &title,
                                       const QString &message,
                                       MCanvasNoticeKind kind,
                                       QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(title);
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setProperty("mcanvasDecorated", true);
    setModal(true);

    const QSize scr = screen() ? screen()->availableGeometry().size() : QSize(1280, 720);
    const int dlgW = qMin(460, qMax(300, scr.width() - 32));
    setFixedWidth(dlgW);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(10, 10, 10, 10);

    auto *frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("mcanvasDialogFrame"));
    outer->addWidget(frame);

    auto *root = new QVBoxLayout(frame);
    root->setContentsMargins(20, 16, 20, 18);
    root->setSpacing(12);

    // Header
    m_dragHeader = new QWidget(frame);
    m_dragHeader->setCursor(Qt::OpenHandCursor);
    m_dragHeader->installEventFilter(this);
    auto *headerRow = new QHBoxLayout(m_dragHeader);
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(10);

    auto *badge = new QLabel(kindGlyph(kind), m_dragHeader);
    badge->setFixedSize(30, 30);
    badge->setAlignment(Qt::AlignCenter);
    badge->setStyleSheet(QStringLiteral(
        "background-color: %1; color: #FFFFFF; border-radius: 15px; font-size: 14px; font-weight: 700; border: none;")
        .arg(kindColor(kind).name()));
    headerRow->addWidget(badge);

    auto *titleLbl = new QLabel(title, m_dragHeader);
    titleLbl->setWordWrap(true);
    titleLbl->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 700; background: transparent; border: none;"));
    headerRow->addWidget(titleLbl, 1);

    auto *closeBtn = new QToolButton(m_dragHeader);
    closeBtn->setObjectName(QStringLiteral("mcanvasWinCloseBtn"));
    closeBtn->setIcon(MCanvasIcons::icon(QStringLiteral("close"), MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight, 16));
    closeBtn->setIconSize(QSize(16, 16));
    closeBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    connect(closeBtn, &QToolButton::clicked, this, &QDialog::reject);
    headerRow->addWidget(closeBtn);
    root->addWidget(m_dragHeader);

    // Scrollable message / release notes body
    auto *body = new QTextBrowser(frame);
    body->setOpenExternalLinks(true);
    body->setFrameShape(QFrame::NoFrame);
    body->setPlainText(message);
    body->setMinimumHeight(80);
    body->setMaximumHeight(qMin(260, scr.height() / 3));
    body->setStyleSheet(QStringLiteral(
        "QTextBrowser { background-color: rgba(255,255,255,6); border: 1px solid rgba(255,255,255,14); "
        "border-radius: 10px; padding: 10px; font-size: 13px; }"));
    root->addWidget(body);

    // Optional progress bar (for In-App Update downloads)
    m_statusLabel = new QLabel(frame);
    m_statusLabel->setStyleSheet(QStringLiteral("color: #AEAEB2; font-size: 12px; background: transparent;"));
    m_statusLabel->hide();
    root->addWidget(m_statusLabel);

    m_progressBar = new QProgressBar(frame);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->hide();
    root->addWidget(m_progressBar);

    // Footer buttons
    auto *footer = new QHBoxLayout();
    footer->setSpacing(10);

    m_secondaryBtn = new QPushButton(tr("Dismiss"), frame);
    m_secondaryBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(m_secondaryBtn, &QPushButton::clicked, this, [this]() {
        if (m_secondaryCb) m_secondaryCb();
        if (m_secondaryClose) reject();
    });

    m_primaryBtn = new QPushButton(tr("OK"), frame);
    m_primaryBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    m_primaryBtn->setDefault(true);
    connect(m_primaryBtn, &QPushButton::clicked, this, [this]() {
        if (m_primaryCb) m_primaryCb();
        if (m_primaryClose) accept();
    });

    footer->addWidget(m_secondaryBtn);
    footer->addStretch(1);
    footer->addWidget(m_primaryBtn);
    root->addLayout(footer);

    adjustSize();
}

void MCanvasPopupDialog::setPrimaryAction(const QString &label, const std::function<void()> &callback, bool closeOnClick)
{
    m_primaryBtn->setText(label.isEmpty() ? tr("OK") : label);
    m_primaryCb = callback;
    m_primaryClose = closeOnClick;
}

void MCanvasPopupDialog::setSecondaryAction(const QString &label, const std::function<void()> &callback, bool closeOnClick)
{
    m_secondaryBtn->setText(label.isEmpty() ? tr("Dismiss") : label);
    m_secondaryBtn->setVisible(true);
    m_secondaryCb = callback;
    m_secondaryClose = closeOnClick;
}

void MCanvasPopupDialog::setProgressVisible(bool visible)
{
    m_progressBar->setVisible(visible);
    m_statusLabel->setVisible(visible);
    adjustSize();
}

void MCanvasPopupDialog::setProgress(int percent, const QString &statusText)
{
    m_progressBar->setValue(qBound(0, percent, 100));
    if (!statusText.isEmpty()) {
        m_statusLabel->setText(statusText);
    }
}

void MCanvasPopupDialog::setPrimaryEnabled(bool enabled)
{
    m_primaryBtn->setEnabled(enabled);
}

void MCanvasPopupDialog::setPrimaryText(const QString &label)
{
    m_primaryBtn->setText(label);
}

bool MCanvasPopupDialog::eventFilter(QObject *watched, QEvent *event)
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

// ============================================================================
// MCanvasNotificationsSheet
// ============================================================================

MCanvasNotificationsSheet::MCanvasNotificationsSheet(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(2, 2, 2, 2);
    root->setSpacing(8);

    auto *topRow = new QHBoxLayout();
    topRow->setSpacing(6);

    auto *checkUpdBtn = new QPushButton(tr("Check Updates"), this);
    checkUpdBtn->setObjectName(QStringLiteral("mcanvasPrimaryBtn"));
    connect(checkUpdBtn, &QPushButton::clicked, this, [this]() {
        Q_EMIT requestClosePopover();
        Q_EMIT requestCheckUpdates();
    });

    auto *clearBtn = new QPushButton(tr("Clear"), this);
    clearBtn->setObjectName(QStringLiteral("mcanvasSecondaryBtn"));
    connect(clearBtn, &QPushButton::clicked, this, []() {
        MCanvasNotificationManager::instance()->clearAll();
    });

    topRow->addWidget(checkUpdBtn, 1);
    topRow->addWidget(clearBtn);
    root->addLayout(topRow);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));

    auto *container = new QWidget(scroll);
    m_listLayout = new QVBoxLayout(container);
    m_listLayout->setContentsMargins(2, 2, 2, 6);
    m_listLayout->setSpacing(6);
    scroll->setWidget(container);
    root->addWidget(scroll, 1);

    MCanvasNotificationManager::instance()->markAllRead();
    connect(MCanvasNotificationManager::instance(), &MCanvasNotificationManager::historyChanged,
            this, &MCanvasNotificationsSheet::rebuildList);
    rebuildList();
}

void MCanvasNotificationsSheet::rebuildList()
{
    while (QLayoutItem *it = m_listLayout->takeAt(0)) {
        if (it->widget()) it->widget()->deleteLater();
        delete it;
    }

    const QList<MCanvasNotificationItem> list = MCanvasNotificationManager::instance()->items();
    if (list.isEmpty()) {
        auto *empty = new QLabel(tr("No notifications yet.\nUpdates, auto-save alerts, and studio notices appear here."), this);
        empty->setWordWrap(true);
        empty->setAlignment(Qt::AlignCenter);
        empty->setStyleSheet(QStringLiteral("color: #8E8E93; font-size: 12px; padding: 28px 12px; background: transparent;"));
        m_listLayout->addWidget(empty);
        m_listLayout->addStretch(1);
        return;
    }

    for (const MCanvasNotificationItem &item : list) {
        auto *card = new QFrame(this);
        card->setObjectName(QStringLiteral("mcanvasCard"));
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(12, 10, 12, 10);
        cl->setSpacing(4);

        auto *hdr = new QHBoxLayout();
        auto *ttl = new QLabel(kindGlyph(item.kind) + QStringLiteral("  ") + item.title, card);
        ttl->setStyleSheet(QStringLiteral("font-size: 13px; font-weight: 700; color: #F2F2F7;"));
        auto *ts = new QLabel(item.timestamp.toString(QStringLiteral("HH:mm")), card);
        ts->setStyleSheet(QStringLiteral("font-size: 11px; color: #8E8E93;"));
        hdr->addWidget(ttl, 1);
        hdr->addWidget(ts);
        cl->addLayout(hdr);

        if (!item.message.isEmpty()) {
            auto *msg = new QLabel(item.message, card);
            msg->setWordWrap(true);
            msg->setStyleSheet(QStringLiteral("font-size: 12px; color: #AEAEB2;"));
            cl->addWidget(msg);
        }

        if (!item.actionLabel.isEmpty() && item.actionCallback) {
            auto *btn = new QPushButton(item.actionLabel, card);
            btn->setObjectName(QStringLiteral("mcanvasChipBtn"));
            const auto cb = item.actionCallback;
            connect(btn, &QPushButton::clicked, this, [this, cb]() {
                Q_EMIT requestClosePopover();
                cb();
            });
            cl->addWidget(btn, 0, Qt::AlignLeft);
        }

        m_listLayout->addWidget(card);
    }
    m_listLayout->addStretch(1);
}
