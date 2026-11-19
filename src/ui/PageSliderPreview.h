#pragma once

#include <QIcon>
#include <QList>
#include <QRect>
#include <QSize>
#include <QWidget>

#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

class QPainter;

namespace tsuzuku {

class ThumbnailService;

// The thumbnails shown while the page slider is dragged
// (docs/milestones/M7-preview-mode.md, 頁面滑桿的縮圖預覽 and 圖 9): in the
// middle the page the slider points at, larger and framed in the accent
// colour; on either side as many of the pages before and after it as fit, as
// many on each side. Left to right as the slider, whatever the reading
// direction, each with its number under it; the places beyond the first and
// the last page stay empty. On a translucent background, over the bottom of
// the page. The thumbnails come from the ThumbnailService, the target's first;
// once hidden, the jobs not started are dropped.
class PageSliderPreview : public QWidget {
    Q_OBJECT

public:
    // The height of the target's thumbnail: a step of the thumbnail size
    // (kThumbnailSizeSteps), the largest within a quarter of the view's,
    // within these steps. The thumbnails made for one size of the window
    // serve the others of the same step, and the thumbnail mode's of that
    // size too (M7-R2). The others are 2/3 of it.
    static constexpr int kMinTargetSize = 128;
    static constexpr int kMaxTargetSize = 200;

    explicit PageSliderPreview(QWidget* parent = nullptr);

    // Where the thumbnails come from; none until set (they show as loading).
    void SetThumbnailService(ThumbnailService* service);

    // The pages, and the one the slider points at (from 0; out of range, the
    // nearest).
    void SetPages(const QList<VfsNode>& pages, int target);
    void SetTarget(int index);
    int GetTarget() const { return target_; }

    // For a view of height view_height.
    static int TargetSizeFor(int view_height);
    // Within the limits.
    void SetTargetSize(int size);
    int GetTargetSize() const { return target_size_; }

    // The page in each place, from left to right (from 0), or -1 for a place
    // left empty; the target is in the middle one.
    QList<int> GetPlaces() const;
    // Where the thumbnail of the place goes, in the order of GetPlaces().
    QRect GetPlaceRect(int place) const;
    // The square the thumbnails are made for, in physical pixels: the
    // target's height. The others are drawn from them, smaller.
    QSize GetThumbnailBox() const;

    // As high as the target and its number need; as wide as it is given.
    QSize sizeHint() const override;

protected:
    void changeEvent(QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    int GetSideSize() const { return target_size_ * 2 / 3; }
    // The places on each side of the target that fit in the width.
    int GetSideCount() const;
    // Asks for the thumbnails of the places: the target's, then outwards,
    // the nearest first.
    void Request();
    void OnThumbnailChanged(const VfsPath& path);
    void DrawPlace(QPainter& painter, const QRect& cell, int page) const;
    int GetNumberTop() const;

    ThumbnailService* service_ = nullptr;
    QList<VfsNode> pages_;
    int target_ = 0;
    int target_size_ = kMinTargetSize;
    QIcon loading_icon_;
    QIcon error_icon_;
};

}  // namespace tsuzuku
