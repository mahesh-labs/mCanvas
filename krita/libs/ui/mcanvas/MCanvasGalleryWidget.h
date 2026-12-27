/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_GALLERY_WIDGET_H
#define MCANVAS_GALLERY_WIDGET_H

#include <QWidget>

class KisMainWindow;
class QLabel;
class QListView;
class QModelIndex;

/**
 * Clean, mobile-friendly Artwork Gallery replacing Krita's cluttered Welcome Page
 * when Minimal Studio Mode is active.
 */
class MCanvasGalleryWidget : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasGalleryWidget(KisMainWindow *mainWindow, QWidget *parent = nullptr);

Q_SIGNALS:
    void requestSwitchToClassicUI();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private Q_SLOTS:
    void onRecentClicked(const QModelIndex &index);
    void onRecentContextMenu(const QPoint &pos);
    void updateEmptyState();

private:
    void createPresetCanvas(const QString &title, int width, int height, double dpi);

    KisMainWindow *m_mainWindow {nullptr};
    QWidget *m_headerBar {nullptr};
    QListView *m_gridView {nullptr};
    QLabel *m_emptyLabel {nullptr};
    class QPushButton *m_resumeBtn {nullptr};
};

#endif // MCANVAS_GALLERY_WIDGET_H
