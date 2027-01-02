/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "MCanvasPopover.h"
#include "MCanvasIcons.h"
#include "MCanvasTheme.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

MCanvasPopover::MCanvasPopover(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("mcanvasPopover"));
    setFrameShape(QFrame::NoFrame);
    hide();

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // Subtle mobile bottom-sheet grab handle (shown automatically on compact/phone widths < 640px)
    m_grabHandleRow = new QWidget(this);
    m_grabHandleRow->setFixedHeight(14);
    m_grabHandleRow->setStyleSheet(QStringLiteral("background-color: #1E1E27; border-top-left-radius: 15px; border-top-right-radius: 15px;"));
    auto *grabLayout = new QHBoxLayout(m_grabHandleRow);
    grabLayout->setContentsMargins(0, 6, 0, 2);
    grabLayout->setAlignment(Qt::AlignCenter);
    auto *pill = new QFrame(m_grabHandleRow);
    pill->setFixedSize(40, 4);
    pill->setStyleSheet(QStringLiteral("background-color: rgba(255, 255, 255, 70); border-radius: 2px; border: none;"));
    grabLayout->addWidget(pill);
    m_grabHandleRow->hide();
    rootLayout->addWidget(m_grabHandleRow);

    m_header = new QWidget(this);
    m_header->setObjectName(QStringLiteral("mcanvasPopoverHeader"));
    m_header->setFixedHeight(44);

    auto *headerLayout = new QHBoxLayout(m_header);
    headerLayout->setContentsMargins(14, 0, 10, 0);
    headerLayout->setSpacing(6);

    m_titleLabel = new QLabel(m_header);
    m_titleLabel->setObjectName(QStringLiteral("mcanvasPopoverTitle"));
    headerLayout->addWidget(m_titleLabel, 1);

    const bool isLight = (MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight);

    m_pinButton = new QToolButton(m_header);
    m_pinButton->setObjectName(QStringLiteral("mcanvasPopoverHeaderBtn"));
    m_pinButton->setIcon(MCanvasIcons::icon(QStringLiteral("pin"), isLight, 16));
    m_pinButton->setIconSize(QSize(16, 16));
    m_pinButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_pinButton->setToolTip(tr("Pin panel open while drawing"));
    m_pinButton->setCheckable(true);
    connect(m_pinButton, &QToolButton::toggled, this, &MCanvasPopover::setPinned);
    headerLayout->addWidget(m_pinButton);

    m_closeButton = new QToolButton(m_header);
    m_closeButton->setObjectName(QStringLiteral("mcanvasPopoverHeaderBtn"));
    m_closeButton->setIcon(MCanvasIcons::icon(QStringLiteral("close"), isLight, 16));
    m_closeButton->setIconSize(QSize(16, 16));
    m_closeButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_closeButton->setToolTip(tr("Close panel"));
    connect(m_closeButton, &QToolButton::clicked, this, [this]() {
        releaseContent();
        hide();
        Q_EMIT closed();
    });
    headerLayout->addWidget(m_closeButton);

    rootLayout->addWidget(m_header);

    m_bodyContainer = new QWidget(this);
    m_bodyLayout = new QVBoxLayout(m_bodyContainer);
    m_bodyLayout->setContentsMargins(8, 8, 8, 8);
    m_bodyLayout->setSpacing(0);
    rootLayout->addWidget(m_bodyContainer, 1);
}

MCanvasPopover::~MCanvasPopover()
{
    releaseContent();
}

void MCanvasPopover::releaseContent()
{
    if (m_hostedDock && m_hostedDockInner) {
        m_bodyLayout->removeWidget(m_hostedDockInner);
        m_hostedDockInner->setParent(m_hostedDock);
        m_hostedDock->setWidget(m_hostedDockInner);
        m_hostedDock->hide();
    }
    m_hostedDock = nullptr;
    m_hostedDockInner = nullptr;

    if (m_customWidget) {
        m_bodyLayout->removeWidget(m_customWidget);
        m_customWidget->deleteLater();
        m_customWidget = nullptr;
    }

    if (m_accessoryWidget) {
        m_bodyLayout->removeWidget(m_accessoryWidget);
        m_accessoryWidget->deleteLater();
        m_accessoryWidget = nullptr;
    }

    m_activeKey.clear();
}

void MCanvasPopover::setTopAccessoryWidget(QWidget *accessory)
{
    if (m_accessoryWidget) {
        m_bodyLayout->removeWidget(m_accessoryWidget);
        m_accessoryWidget->deleteLater();
        m_accessoryWidget = nullptr;
    }
    if (!accessory) return;
    m_accessoryWidget = accessory;
    accessory->setParent(m_bodyContainer);
    m_bodyLayout->insertWidget(0, accessory);
    accessory->show();
}

void MCanvasPopover::hostDocker(QDockWidget *dock, const QString &titleOverride)
{
    releaseContent();
    if (!dock) {
        return;
    }

    QWidget *inner = dock->widget();
    if (!inner) {
        return;
    }

    m_hostedDock = dock;
    m_hostedDockInner = inner;
    m_activeKey = QStringLiteral("docker:") + dock->objectName();

    dock->setWidget(nullptr);
    inner->setParent(m_bodyContainer);
    m_bodyLayout->addWidget(inner);
    inner->show();

    const QString title = titleOverride.isEmpty() ? dock->windowTitle().remove(QLatin1Char('&')) : titleOverride;
    m_titleLabel->setText(title);
}

void MCanvasPopover::hostCustomWidget(QWidget *widget, const QString &title, const QString &key)
{
    releaseContent();
    if (!widget) {
        return;
    }

    m_customWidget = widget;
    m_activeKey = key;
    widget->setParent(m_bodyContainer);
    m_bodyLayout->addWidget(widget);
    widget->show();
    m_titleLabel->setText(title);
}

void MCanvasPopover::setPinned(bool pinned)
{
    m_pinned = pinned;
    if (m_pinButton->isChecked() != pinned) {
        m_pinButton->setChecked(pinned);
    }
}

void MCanvasPopover::showAnchored(const QRect &anchorRect, const QSize &preferredSize, Qt::Alignment horizontalAlign)
{
    const bool isLight = (MCanvasTheme::loadConfig().themeMode == MCanvasTheme::StudioLight);
    if (m_pinButton) {
        m_pinButton->setIcon(MCanvasIcons::icon(QStringLiteral("pin"), isLight, 16));
    }
    if (m_closeButton) {
        m_closeButton->setIcon(MCanvasIcons::icon(QStringLiteral("close"), isLight, 16));
    }
    m_lastAnchor = anchorRect;
    m_lastPreferredSize = preferredSize;
    m_lastAlign = horizontalAlign;
    repositionInParent();
    show();
    raise();
}

void MCanvasPopover::repositionInParent()
{
    QWidget *p = parentWidget();
    if (!p) {
        return;
    }

    // Adaptive Mobile / Compact Phone Breakpoint (< 640px wide): full-width Bottom Sheet!
    const bool isPhoneLayout = p->width() < 640;
    if (m_grabHandleRow) {
        m_grabHandleRow->setVisible(isPhoneLayout);
    }

    if (isPhoneLayout) {
        const int margin = 8;
        const int w = qMax(260, p->width() - 2 * margin);
        const int h = qBound(240, qMin(m_lastPreferredSize.height(), int(p->height() * 0.58)), p->height() - 80);
        setGeometry(margin, p->height() - h - margin, w, h);
        return;
    }

    const int margin = 14;
    const int gap = 10;
    const int maxW = qMax(260, p->width() - 2 * margin);
    const int maxH = qMax(240, p->height() - 96);
    const int w = qMin(m_lastPreferredSize.width(), maxW);
    const int h = qMin(m_lastPreferredSize.height(), maxH);

    int x = m_lastAnchor.left();
    int y = m_lastAnchor.bottom() + gap;

    const bool anchorIsVertical = m_lastAnchor.height() > m_lastAnchor.width() + 24;
    if (anchorIsVertical) {
        // Anchor is snapped to Left or Right edge: open beside it!
        if (m_lastAnchor.center().x() < p->width() / 2) {
            x = m_lastAnchor.right() + gap;
        } else {
            x = m_lastAnchor.left() - w - gap;
        }
        y = m_lastAnchor.top();
    } else {
        // Anchor is snapped to Top or Bottom edge: open below or above it!
        if (m_lastAlign == Qt::AlignRight) {
            x = m_lastAnchor.right() - w;
        } else if (m_lastAlign == Qt::AlignHCenter) {
            x = m_lastAnchor.center().x() - w / 2;
        }
        if (m_lastAnchor.center().y() > p->height() / 2) {
            y = m_lastAnchor.top() - h - gap;
        } else {
            y = m_lastAnchor.bottom() + gap;
        }
    }

    x = qBound(margin, x, qMax(margin, p->width() - w - margin));
    y = qBound(margin, y, qMax(margin, p->height() - h - margin));

    setGeometry(x, y, w, h);
}

void MCanvasPopover::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        releaseContent();
        hide();
        Q_EMIT closed();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}
