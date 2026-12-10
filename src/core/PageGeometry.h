#pragma once

#include <QList>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QSizeF>

#include <array>

#include "core/AutoRotation.h"
#include "core/DisplayMode.h"
#include "core/ReadingDirection.h"

namespace tsuzuku {

// Where the page of the preview goes (docs/milestones/M7-preview-mode.md,
// 顯示方式與縮放, 旋轉): how much it is scaled and turned, where it is in the
// viewport and how far it scrolls. Pure computation, for the preview panel.
//
// The scale counts physical pixels: at 1 (100%, original size) a pixel of the
// image is a pixel of the screen, also on a screen scaled to 150%. Sizes and
// positions are in logical pixels, as widgets use them; the page lies on whole
// physical pixels, so that the image scaled to GetScaledSize() is drawn 1:1.
// Along an axis where the page is smaller than the viewport it is centred;
// along one where it is larger it scrolls, from 0 to GetMaxScroll().
class PageGeometry {
public:
    // The zoom steps of Ctrl+=, Ctrl+- and Ctrl+wheel, in percent.
    static constexpr std::array<int, 14> kZoomStepPercents{10,  25,  33,  50,  67,  75,  100,
                                                           125, 150, 200, 300, 400, 600, 800};
    // The scales a manual zoom stays within: the smallest and largest steps.
    // A fitting display mode is not limited (a small page is enlarged
    // further), unless it only shrinks (SetShrinkOnly()).
    static constexpr double kMinScale = 0.1;
    static constexpr double kMaxScale = 8.0;

    // The zoom step above (below) scale; scale itself when there is none. A
    // step within 1% of scale counts as scale itself, so that zooming in from
    // 66.9% goes to 75%, not to 67%.
    static double NextZoomStep(double scale);
    static double PreviousZoomStep(double scale);

    // size turned by quarter_turns quarters (clockwise when positive).
    static QSize Rotated(QSize size, int quarter_turns);
    // rect, within an image of size, where it is once the image is turned by
    // quarter_turns quarters (clockwise when positive): within
    // Rotated(size, quarter_turns).
    static QRect Rotated(const QRect& rect, QSize size, int quarter_turns);

    // The viewport: its size in logical pixels and the device pixel ratio of
    // its screen. A fitting display mode fits the page again; a manual zoom
    // keeps its scale. The point of the page at the centre of the viewport
    // stays at the centre, except that an axis scrolled to its start or end
    // stays there: at the top of a page, a taller window still shows the top.
    // A page not turned by hand is turned again as SetAutoRotation() says;
    // turned so, only the point at the centre stays.
    void SetViewport(QSize size, qreal device_pixel_ratio);
    // A new page of image_size pixels: turned only as SetAutoRotation() says,
    // as the display mode shows it (a manual zoom ends), scrolled to its
    // start, or to its end as SetNewPageAtEnd() says. An empty size: no page.
    void SetPage(QSize image_size);
    // Pages shown together (docs/milestones/M13-double-page.md, 排版), as
    // SetPage() shows one: their image sizes in the reading order, one or two
    // (slot 0 first: on the right when the pages go right to left), side by
    // side without a gap. An empty size is the blank page of a shift: as
    // large as the other page, and nothing is drawn there. The fitting
    // display modes scale the two to the same height, the first page's (the
    // first not blank); at original size each is 1:1, the lower one centred
    // beside the other. What follows treats them as one page: they scroll,
    // zoom and turn together. No size but blank ones: no page.
    void SetPages(const QList<QSize>& image_sizes);
    // Shows the page as mode does, ending a manual zoom, from its start.
    void SetDisplayMode(DisplayMode mode);
    // Whether the fitting display modes only shrink the page (viewer.
    // shrink_only; docs/milestones/M27-display-and-switching.md, 設計重點 1):
    // at most at its original size (judged by the pages together, turned as
    // they are), so that a page smaller than the viewport is shown at it,
    // centred. Original size, the custom scale and a manual zoom are not
    // limited. Not unless set. A fitting display mode fits the page again,
    // keeping its place as SetViewport() does.
    void SetShrinkOnly(bool shrink_only);
    bool IsShrinkOnly() const { return shrink_only_; }
    // The scale of the display mode CustomScale (1 is 100%), clamped to
    // kMinScale–kMaxScale; 1 unless set. In that mode the page is shown at it
    // at once, keeping the point of the page at anchor (in the viewport)
    // under it, as ZoomTo() does without zooming by hand.
    void SetCustomScale(double scale, QPointF anchor);
    double GetCustomScale() const { return custom_scale_; }
    // The scale shown, fitted or zoomed by hand, becomes the custom scale and
    // the display mode CustomScale, for the next pages too; the page does not
    // move (unless the scale is clamped). Without a page, the mode only: the
    // custom scale stays.
    void FixScale();
    // Where ScrollToStart() goes; the page does not move.
    void SetReadingDirection(ReadingDirection direction);
    // Whether SetPage() and SetPages() show the new pages at their end
    // (ScrollToEnd()), not at their start: the page before, turned back to
    // (viewer.preview_mode.previous_page_at_end; docs/milestones/
    // M27-display-and-switching.md, 設計重點 5). The page shown does not
    // move; SetDisplayMode() still shows it from its start. Not unless set.
    void SetNewPageAtEnd(bool at_end);
    bool IsNewPageAtEnd() const { return new_page_at_end_; }
    // Turns a page wider than high, shown alone, a quarter as rotation says
    // when the viewport is higher than wide (viewer.preview_mode.auto_rotate;
    // docs/milestones/M27-display-and-switching.md, 設計重點 3); not two pages
    // side by side, nor a page beside the blank page. Judged for each page,
    // and again as the viewport changes, until the page is turned by hand
    // (Rotate()). The page shown is judged at once, turned as Rotate() turns
    // it. None unless set.
    void SetAutoRotation(AutoRotation rotation);
    AutoRotation GetAutoRotation() const { return auto_rotation_; }

    // Turns the page by quarter_turns quarters (clockwise when positive) from
    // where it is, turned automatically or not, keeping the point of the page
    // at the centre of the viewport there; a fitting display mode fits the
    // turned page. Turned by hand, it is not turned automatically again
    // until the next page. Mirrored (Flip()), the page turns as it is seen,
    // mirror and all, as when it is turned automatically. Nothing without a
    // page.
    void Rotate(int quarter_turns);
    // Mirrors the page as it is seen, turned or not (docs/milestones/
    // M27-display-and-switching.md, 設計重點 6): left to right (Qt::Horizontal)
    // or up and down (Qt::Vertical); again, back. The point of the page at the
    // centre of the viewport stays there. Two pages are mirrored together:
    // left to right, they swap places. Until the next page (SetPages()).
    // Nothing without a page.
    void Flip(Qt::Orientation orientation);
    // Whether the page is mirrored so as it is seen. Turned an odd number of
    // quarters, a page mirrored one way is mirrored the other way as seen.
    bool IsFlipped(Qt::Orientation orientation) const;
    // Zooms to scale, clamped to kMinScale–kMaxScale, keeping the point of
    // the page at anchor (in the viewport) under it. Nothing without a page.
    void ZoomTo(double scale, QPointF anchor);
    // Zooms to the next (previous) zoom step; nothing when there is none.
    void ZoomIn(QPointF anchor);
    void ZoomOut(QPointF anchor);

    // Scrolls to the start of the page: the top, at the right edge when the
    // pages go right to left.
    void ScrollToStart();
    // Scrolls to the end of the page, where going on a screen at a time (as
    // Space does) last stops: the bottom of a page higher than the viewport,
    // at the side it starts at; the end of the reading direction of a page
    // only wider (the left edge when the pages go right to left). A page
    // within the viewport does not move.
    void ScrollToEnd();
    // Scrolls to scroll, clamped to 0–GetMaxScroll().
    void SetScroll(QPointF scroll);

    bool HasPage() const { return !slots_.isEmpty(); }
    // The first slot's: SetPage()'s image size.
    QSize GetImageSize() const { return GetSlotImageSize(0); }
    QSize GetViewport() const { return viewport_; }
    qreal GetDevicePixelRatio() const { return device_pixel_ratio_; }
    DisplayMode GetDisplayMode() const { return mode_; }
    ReadingDirection GetReadingDirection() const { return direction_; }
    bool IsZoomedManually() const { return manual_; }
    // Physical pixels per pixel of the image: 1 is 100%.
    double GetScale() const { return scale_; }
    // Quarter turns clockwise, 0–3.
    int GetRotation() const { return rotation_; }

    // The page as shown, turned and scaled, in physical pixels: the size to
    // scale the image to. Empty without a page.
    QSize GetScaledSize() const;
    // The page as shown, in logical pixels.
    QSizeF GetPageSize() const;
    // The viewport in physical pixels, rounded down: a page fitted to it never
    // scrolls by a fraction of a pixel.
    QSizeF GetPhysicalViewport() const;
    // Where the page is in the viewport, on whole physical pixels. Null
    // without a page.
    QRectF GetPageRect() const;
    // The part of the page in view, in physical pixels of the page as shown
    // (turned and scaled: within GetScaledSize()) before it is mirrored
    // (Flip()), as the image is scaled, with as much of the page again beyond
    // each side of the view as margin of the view (0.25: a quarter of it);
    // the whole page when it is all in view. Empty without a page or a
    // viewport (docs/milestones/M11-interpolation.md, 放大時的繪製).
    QRect GetPartInView(double margin = 0.0) const;
    QPointF GetScroll() const { return scroll_; }
    QPointF GetMaxScroll() const;

    // Of the pages shown together (SetPages()), each in its slot (from 0,
    // below GetSlotCount()), as the functions above are of all of them; the
    // blank page as large as the other.
    // 0 without a page, 1 or 2.
    int GetSlotCount() const { return static_cast<int>(slots_.size()); }
    bool IsSlotBlank(int slot) const;
    // The image size given; empty for the blank page and out of range.
    QSize GetSlotImageSize(int slot) const;
    // Physical pixels per pixel of the slot's image. GetScale() is the
    // first page's (the first not blank), as shown with them.
    double GetSlotScale(int slot) const;
    QSize GetSlotScaledSize(int slot) const;
    // Where the slot's page is in the viewport, mirrored as the pages are:
    // the page is drawn there mirrored in it.
    QRectF GetSlotRect(int slot) const;
    // Within GetSlotScaledSize(slot), before it is mirrored.
    QRect GetSlotPartInView(int slot, double margin = 0.0) const;
    // The slot of the page (or of the blank page) at point, in the viewport;
    // -1 for none.
    int GetSlotAt(QPointF point) const;

private:
    // The scale at which the display mode shows the page.
    double GetFitScale() const;
    // Follows the display mode, unless zoomed manually.
    void UpdateScale();
    // Sets what the page is fitted to, keeping its place (SetViewport()).
    void Refit(QSize viewport, qreal device_pixel_ratio, bool shrink_only);
    // The quarter turns the page is to be at: as it is once turned by hand,
    // otherwise as SetAutoRotation() says for it in the viewport.
    int GetJudgedRotation() const;
    // Turns the page to rotation, keeping the point at the centre there.
    void TurnTo(int rotation);
    // Turned from rotation_ to rotation: a page mirrored one way as seen is
    // mirrored the other way once turned an odd number of quarters.
    void TurnMirror(int rotation);
    // rect, within the page as shown before it is mirrored (GetScaledSize()),
    // where it is once mirrored.
    QRect Mirrored(const QRect& rect) const;
    QPointF GetViewportCentre() const;
    // The top left of the page in the viewport, not on whole physical pixels.
    QPointF GetOrigin() const;
    // Where point (in the viewport) is on the page, in fractions of its width
    // and height.
    QPointF GetFractionAt(QPointF point) const;
    // Scrolls so that the point of the page at fraction is at point, as far
    // as the page scrolls.
    void PlaceFractionAt(QPointF fraction, QPointF point);

    // The slot whose page the others are scaled to, the first not blank.
    int GetFirstPageSlot() const;
    // The slot's image size, the blank page's as the other page's.
    QSize GetShownImageSize(int slot) const;
    // How much larger than its image the slot's page is shown than the first
    // page: as high as it, but at original size.
    double GetRelativeScale(int slot) const;
    // All the pages together, at the scale of 1, not turned.
    QSizeF GetUnscaledSize() const;
    // The slot's page scaled, not turned, in physical pixels.
    QSize GetSlotScaledUnturned(int slot) const;
    // Where the slot's page is in all of them scaled, not turned, in
    // physical pixels.
    QRect GetSlotRectUnturned(int slot) const;
    // All of them scaled, not turned, in physical pixels: the pages' widths
    // added up, as high as the highest.
    QSize GetScaledUnturned() const;

    // The image sizes given, in the reading order; empty for the blank page.
    QList<QSize> slots_;
    QSize viewport_{0, 0};
    qreal device_pixel_ratio_ = 1.0;
    DisplayMode mode_ = DisplayMode::FitWindow;
    double custom_scale_ = 1.0;
    bool shrink_only_ = false;
    ReadingDirection direction_ = ReadingDirection::RightToLeft;
    bool new_page_at_end_ = false;
    AutoRotation auto_rotation_ = AutoRotation::None;
    int rotation_ = 0;
    bool rotated_by_hand_ = false;  // the page shown, since it was set
    // Mirrored as seen: left to right, up and down (Flip()).
    bool flipped_horizontally_ = false;
    bool flipped_vertically_ = false;
    bool manual_ = false;
    double scale_ = 1.0;
    QPointF scroll_;
};

}  // namespace tsuzuku
