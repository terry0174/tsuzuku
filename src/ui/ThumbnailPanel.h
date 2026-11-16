#pragma once

#include <QTimer>
#include <QWidget>

#include "vfs/ContentNavigator.h"

class QLabel;
class QListView;
class QStackedLayout;

namespace tsuzuku {

class ThumbnailDelegate;
class ThumbnailModel;

// The thumbnail view (docs/project_plan.md, 縮圖模式; M3 figures 1 to 3): the
// items of the current location in a grid, or a message when there is nothing
// to show. It follows the navigator; what an activated item opens is up to the
// main window.
class ThumbnailPanel : public QWidget {
    Q_OBJECT

public:
    // thumbnail_size: the side of the square in logical pixels
    // (viewer.thumbnail_mode.thumbnail_size).
    ThumbnailPanel(ContentNavigator& navigator, int thumbnail_size, QWidget* parent = nullptr);

    // Changes the size of the cells; the columns follow the width.
    void SetThumbnailSize(int size);
    int GetThumbnailSize() const { return thumbnail_size_; }
    QSize GetCellSize() const;

    // The prompt to open something: there is no location yet.
    void ShowWelcome();

    // The selected item; nullptr when none.
    const VfsNode* GetSelectedNode() const;

signals:
    // Double-click or Enter on an item.
    void ItemActivated(const tsuzuku::VfsNode& node);
    void SelectedNodeChanged();

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void OnLocationChanged();
    void OnItemsReady();
    void OnLoadingDelayElapsed();
    void ShowList();
    void ShowMessage(const QString& message, const QString& detail = QString());
    void UpdateCellSize();
    void ActivateCurrent();

    ContentNavigator& navigator_;
    int thumbnail_size_;
    ThumbnailModel* model_ = nullptr;
    ThumbnailDelegate* delegate_ = nullptr;
    QListView* list_ = nullptr;
    QWidget* message_page_ = nullptr;
    QLabel* message_ = nullptr;
    QLabel* detail_ = nullptr;
    QStackedLayout* pages_ = nullptr;
    QTimer loading_delay_;
};

}  // namespace tsuzuku
