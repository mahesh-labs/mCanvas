/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_POPOVER_H
#define MCANVAS_POPOVER_H

#include <QDockWidget>
#include <QFrame>
#include <QPointer>

class QLabel;
class QToolButton;
class QVBoxLayout;

/**
 * Floating obsidian popover sheet rendered as an in-window overlay child
 * (works identically on Wayland, X11, Windows, macOS, and Android).
 *
 * Can host either:
 *  - Any existing Krita QDockWidget's inner widget (reparented safely and
 *    restored on close), or
 *  - A custom mCanvas sheet widget (Actions, Filters, Tools, Docs).
 */
class MCanvasPopover : public QFrame
{
    Q_OBJECT

public:
    explicit MCanvasPopover(QWidget *parent = nullptr);
    ~MCanvasPopover() override;

    void hostDocker(QDockWidget *dock, const QString &titleOverride = QString());
    void hostCustomWidget(QWidget *widget, const QString &title, const QString &key);
    void setTopAccessoryWidget(QWidget *accessory);
    void releaseContent();

    QString activeKey() const { return m_activeKey; }
    bool isPinned() const { return m_pinned; }
    void setPinned(bool pinned);

    void showAnchored(const QRect &anchorRect, const QSize &preferredSize, Qt::Alignment horizontalAlign);
    void repositionInParent();

Q_SIGNALS:
    void closed();

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    QWidget *m_grabHandleRow {nullptr};
    QWidget *m_header {nullptr};
    QLabel *m_titleLabel {nullptr};
    QToolButton *m_pinButton {nullptr};
    QToolButton *m_closeButton {nullptr};
    QWidget *m_bodyContainer {nullptr};
    QVBoxLayout *m_bodyLayout {nullptr};

    QPointer<QDockWidget> m_hostedDock;
    QPointer<QWidget> m_hostedDockInner;
    QPointer<QWidget> m_customWidget;
    QPointer<QWidget> m_accessoryWidget;

    QString m_activeKey;
    bool m_pinned {false};
    QRect m_lastAnchor;
    QSize m_lastPreferredSize {360, 500};
    Qt::Alignment m_lastAlign {Qt::AlignLeft};
};

#endif // MCANVAS_POPOVER_H
