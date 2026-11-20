#pragma once

#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QSizeF>

#include <array>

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
    // A fitting display mode is not limited (a small page is enlarged further).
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
    void SetViewport(QSize size, qreal device_pixel_ratio);
    // A new page of image_size pixels: not turned, as the display mode shows
    // it (a manual zoom ends), scrolled to its start. An empty size: no page.
    void SetPage(QSize image_size);
    // Shows the page as mode does, ending a manual zoom, from its start.
    void SetDisplayMode(DisplayMode mode);
    // Where ScrollToStart() goes; the page does not move.
    void SetReadingDirection(ReadingDirection direction);

    // Turns the page by quarter_turns quarters (clockwise when positive),
    // keeping the point of the page at the centre of the viewport there; a
    // fitting display mode fits the turned page. Nothing without a page.
    void Rotate(int quarter_turns);
    // Zooms to scale, clamped to kMinScale–kMaxScale, keeping the point of
    // the page at anchor (in the viewport) under it. Nothing without a page.
    void ZoomTo(double scale, QPointF anchor);
    // Zooms to the next (previous) zoom step; nothing when there is none.
    void ZoomIn(QPointF anchor);
    void ZoomOut(QPointF anchor);

    // Scrolls to the start of the page: the top, at the right edge when the
    // pages go right to left.
    void ScrollToStart();
    // Scrolls to scroll, clamped to 0–GetMaxScroll().
    void SetScroll(QPointF scroll);

    bool HasPage() const { return !image_size_.isEmpty(); }
    QSize GetImageSize() const { return image_size_; }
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
    // (turned and scaled: within GetScaledSize()), with as much of the page
    // again beyond each side of the view as margin of the view (0.25: a
    // quarter of it); the whole page when it is all in view. Empty without a
    // page or a viewport (docs/milestones/M11-interpolation.md, 放大時的繪製).
    QRect GetPartInView(double margin = 0.0) const;
    QPointF GetScroll() const { return scroll_; }
    QPointF GetMaxScroll() const;

private:
    // The scale at which the display mode shows the page.
    double GetFitScale() const;
    // Follows the display mode, unless zoomed manually.
    void UpdateScale();
    QPointF GetViewportCentre() const;
    // The top left of the page in the viewport, not on whole physical pixels.
    QPointF GetOrigin() const;
    // Where point (in the viewport) is on the page, in fractions of its width
    // and height.
    QPointF GetFractionAt(QPointF point) const;
    // Scrolls so that the point of the page at fraction is at point, as far
    // as the page scrolls.
    void PlaceFractionAt(QPointF fraction, QPointF point);

    QSize image_size_;
    QSize viewport_{0, 0};
    qreal device_pixel_ratio_ = 1.0;
    DisplayMode mode_ = DisplayMode::FitWindow;
    ReadingDirection direction_ = ReadingDirection::RightToLeft;
    int rotation_ = 0;
    bool manual_ = false;
    double scale_ = 1.0;
    QPointF scroll_;
};

}  // namespace tsuzuku
