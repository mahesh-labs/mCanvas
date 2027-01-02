/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef MCANVAS_GALLERY_WIDGET_H
#define MCANVAS_GALLERY_WIDGET_H

#include "MCanvasSketchbookModel.h"

#include <QHash>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QPersistentModelIndex>
#include <QPoint>
#include <QWidget>

class KisMainWindow;
class QComboBox;
class QLabel;
class QLineEdit;
class QListView;
class QModelIndex;
class QPushButton;
class QStandardItemModel;
class QTimer;

/**
 * Clean, mobile-friendly Artwork & Sketchbook Gallery replacing Krita's Welcome Page
 * when Minimal Studio Mode is active.
 */
class MCanvasGalleryWidget : public QWidget
{
    Q_OBJECT

public:
    explicit MCanvasGalleryWidget(KisMainWindow *mainWindow, QWidget *parent = nullptr);

    void refreshLibrary();

Q_SIGNALS:
    void requestSwitchToClassicUI();
    void requestOpenSketchbook(const QString &bundleDir);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private Q_SLOTS:
    void onNewSketchbookClicked();
    void onItemClicked(const QModelIndex &index);
    void onItemContextMenu(const QPoint &pos);
    void showItemMenu(const QModelIndex &index, const QPoint &globalPos);
    void onRecentModelDataChanged(const QModelIndex &topLeft, const QModelIndex &bottomRight);
    void rebuildUnifiedModel();
    void setFilterMode(int mode); // 0=All, 1=Sketchbooks, 2=Artworks

private:
    void createPresetCanvas(const QString &title, int width, int height, double dpi);

    KisMainWindow *m_mainWindow {nullptr};
    QWidget *m_headerBar {nullptr};
    QListView *m_gridView {nullptr};
    QStandardItemModel *m_unifiedModel {nullptr};
    QLabel *m_emptyLabel {nullptr};
    QPushButton *m_resumeBtn {nullptr};

    QPushButton *m_filterAllBtn {nullptr};
    QPushButton *m_filterBooksBtn {nullptr};
    QPushButton *m_filterArtBtn {nullptr};
    QLineEdit *m_searchEdit {nullptr};
    QComboBox *m_tagFilterCombo {nullptr};
    QComboBox *m_sortCombo {nullptr};
    QLabel *m_syncBadge {nullptr};
    int m_filterMode {0}; // 0=All, 1=Sketchbooks, 2=Artworks
    QString m_searchQuery;
    QString m_activeTagFilter;
    int m_sortMode {0}; // 0=Newest, 1=Name A-Z, 2=Type
    QHash<QString, QString> m_itemTags;

    void loadItemTags();
    void saveItemTags() const;
    void setItemTag(const QString &path, const QString &tag);
    void showItemInfoDialog(const QString &path, bool isBook);
    void saveArtworkSnapshot(const QString &path);
    void restoreArtworkSnapshot(const QString &path);

    QList<MCanvasSketchbookSummary> m_sketchbooks;
    QHash<QString, QImage> m_coverImageCache;
    QHash<QString, QIcon> m_artworkThumbCache;

    // Touch long-press & card "..." menu button interaction
    QTimer *m_longPressTimer {nullptr};
    QPersistentModelIndex m_pressIndex;
    QPersistentModelIndex m_hoveredMenuIndex;
    QPoint m_pressPos;
    bool m_longPressTriggered {false};
    bool m_suppressNextClick {false};
};

#endif // MCANVAS_GALLERY_WIDGET_H
