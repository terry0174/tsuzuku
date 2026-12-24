#pragma once

#include <QIcon>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QWidget>

#include <optional>

#include "core/PagePairing.h"
#include "core/ReadingDirection.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

class QPainter;

namespace tsuzuku {

class ThumbnailService;
struct Thumbnail;

// The thumbnails shown while the page slider is dragged
// (docs/milestones/M7-preview-mode.md, 頁面滑桿的縮圖預覽 and 圖 9): in the
// middle the page the slider points at, larger and framed in the accent
// colour; on either side as many of the pages before and after it as fit, as
// many on each side. Left to right as the slider, whatever the reading
// direction, each with its number under it; the places beyond the first and
// the last page stay empty. On a translucent background, over the bottom of
// the page. The thumbnails come from the ThumbnailService, the target's first;
// once hidden, the jobs not started are dropped. A page only in the cloud is
// not read: a cloud in its place, checked again at each drag (shown), as the
// pages shown meanwhile were downloaded (docs/milestones/
// M25-fixes-and-release.md, M25-01). While the keys operate the slider, they
// can be clicked (SetClickable()).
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

    // The pages, and the place the slider points at (from 0; out of range,
    // the nearest): a page, or a spread with SetSpreads().
    void SetPages(const QList<VfsNode>& pages, int target);
    void SetTarget(int index);
    int GetTarget() const { return target_; }
    // The double page (docs/milestones/M13-double-page.md, 圖 7): each place
    // is a spread of the pages, as wide as two pages, its pages side by side
    // as high as each other and in the reading direction (the first on the
    // right when right to left), the blank page's place left empty; a page
    // alone (a spread) as high as the pages, wider. The places still go left
    // to right. Without spreads (none), each place is a page.
    void SetSpreads(const QList<Spread>& spreads, ReadingDirection direction);
    // The text under the place: its pages' numbers, "4–5" for two.
    QString GetPlaceText(int place) const;
    // Of a spread's place: where each of its slots' page goes (the blank
    // page's too), in the order of the slots, as the shapes their
    // thumbnails tell say (3:4 until they are made); none for a page's place.
    QList<QRectF> GetPageRects(int place) const;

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
    // target's height, as the thumbnail mode's of that size (they serve
    // both). The others are drawn from them, smaller. With spreads, a page
    // alone in its place (a wide page, the cover) has one as large as the
    // target's place: a wide page is as high as the pages.
    QSize GetThumbnailBox() const;
    QSize GetAloneThumbnailBox() const;

    // While the keys operate the page slider (docs/milestones/
    // M29.5-tree-jump-redo.md, 設計重點 1): the thumbnails take the mouse,
    // the place under it lit (as a toolbar button) with a pointing hand, and
    // a click of the left button on a place, its thumbnail or its number,
    // PlaceClicked(); elsewhere on them, EmptyClicked(). Pressed anywhere on
    // them and dragged across (M29.5-01), they follow the mouse a place at a
    // time with a closed hand (TargetDragged()), and nothing is clicked as
    // the button is let go. Otherwise, as while the slider is dragged, the
    // mouse goes through them to what is under them.
    void SetClickable(bool clickable);
    bool IsClickable() const { return clickable_; }
    // The place (in the order of GetPlaces()) whose thumbnail or number is at
    // pos, in this widget: within half the gap around them. -1 for none, and
    // for a place left empty.
    int PlaceAt(const QPoint& pos) const;
    // The place under the mouse, lit; -1 for none.
    int GetHoveredPlace() const { return hovered_; }

    // As high as the target and its number need; as wide as it is given.
    QSize sizeHint() const override;

signals:
    // The page (from 0), or the spread with SetSpreads(), of the place
    // clicked.
    void PlaceClicked(int index);
    // Clicked where there is no place (SetClickable()).
    void EmptyClicked();
    // Dragged (SetClickable()): the page (from 0), or the spread, that the
    // drag brings to the middle. The owner sets the target (SetTarget()).
    void TargetDragged(int index);

protected:
    void changeEvent(QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    int GetSideSize() const { return target_size_ * 2 / 3; }
    // How many places there are: pages, or spreads.
    int GetPlaceCount() const;
    // How wide a place of height is: a page of 3:4, or two with spreads.
    int GetPlaceWidth(int height) const;
    // The pages of the place's page or spread (from 0).
    QList<int> GetPagesOfPlace(int place_index) const;
    // The box their thumbnails are made for.
    QSize GetBoxOfPlace(int place_index) const;
    // The place's spread of index (from 0); its text and its pages' rects,
    // without working out the places again (code review).
    void DrawSpread(QPainter& painter, int place, int index) const;
    QString GetTextOf(int place_index) const;
    QList<QRectF> GetPageRectsOf(int place, int place_index) const;
    void DrawNumber(QPainter& painter, const QRect& cell, const QString& text, bool bold) const;
    // The places on each side of the target that fit in the width.
    int GetSideCount() const;
    // Asks for the thumbnails of the places: the target's, then outwards,
    // the nearest first.
    void Request();
    void OnThumbnailChanged(const VfsPath& path);
    void DrawPlace(QPainter& painter, const QRect& cell, int page) const;
    // The icon of a page without its thumbnail (null: not made yet): the
    // loading icon, the cloud for a page only in the cloud (M25-01), what is
    // not supported's (M17-02), the limit's (M25-02), or the error icon.
    const QIcon& IconOf(const Thumbnail* thumbnail) const;
    int GetNumberTop() const;
    // The thumbnail of the place and its number, with half the gap around:
    // lit under the mouse, and where a click goes to the place.
    QRect GetPlaceArea(int place) const;
    // The place lit: -1 for none; the pointing hand over one.
    void SetHovered(int place);
    // Out of a press: no drag, the cursor of the place under pos.
    void EndPress(const QPoint& pos);

    ThumbnailService* service_ = nullptr;
    QList<VfsNode> pages_;
    QList<Spread> spreads_;
    ReadingDirection direction_ = ReadingDirection::RightToLeft;
    int target_ = 0;
    int target_size_ = kMinTargetSize;
    QIcon loading_icon_;
    QIcon error_icon_;
    QIcon unsupported_icon_;  // failed on what is not supported (M17-02)
    QIcon too_large_icon_;    // failed on a limit (M25-02)
    QIcon cloud_icon_;        // only in the cloud, not read (M25-01)
    bool clickable_ = false;
    int hovered_ = -1;                      // the place under the mouse
    int pressed_ = -1;                      // the place the left button was pressed on
    std::optional<QPoint> press_position_;  // where it was pressed, anywhere on them
    int press_target_ = 0;                  // the target then
    bool dragging_ = false;
};

}  // namespace tsuzuku
