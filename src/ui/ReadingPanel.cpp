#include "ui/ReadingPanel.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPolygonF>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTextLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <utility>

#include "core/AnimationSpeed.h"
#include "core/KeyboardShortcutManager.h"
#include "core/PullMeter.h"
#include "image/Resampler.h"
#include "ui/AnimationText.h"
#include "ui/ErrorText.h"
#include "ui/Icons.h"
#include "ui/OverlayScrollBar.h"
#include "ui/PageErrorView.h"
#include "ui/WindowSight.h"
#include "vfs/ContentNavigator.h"

namespace tsuzuku {

namespace {

// A little more than a physical pixel's rounding: a view 0.5 logical pixels
// short of a whole physical pixel at 1.5 is not one short.
constexpr qreal kTolerance = 1e-6;
// ↓ and ↑ scroll a tenth of the view, at least this many logical pixels (as
// in the preview mode).
constexpr double kMinScrollStep = 20.0;
// Space scrolls a view but this part of it, which stays in view.
constexpr double kScreenOverlap = 0.1;
// A line of the wheel, in logical pixels: as in the web browsers on Windows,
// 100 for its 3 lines.
constexpr double kWheelLinePixels = 100.0 / 3.0;
// A glide goes a part of the rest of the way at each tick: about two-thirds
// of it in this long (the time constant of an exponential).
constexpr double kGlideMs = 40.0;
constexpr int kGlideTickMs = 16;
// From further than this many views, a glide starts this many views away.
constexpr qint64 kGlideViews = 2;
// Ctrl+= and Ctrl+- go to the next of these widths: by 10% up to the width
// that fits, then the preview mode's zoom steps (M14-01).
constexpr int kWidthSteps[] = {20, 30, 40, 50, 60, 70, 80, 90, 100, 125, 150, 200, 300, 400};
// The pull on past an end, let go before it is full, springs back in this
// long (docs/milestones/M27-display-and-switching.md, 設計重點 7); its timer
// ticks this often meanwhile.
constexpr qint64 kSpringBackAnimationMs = 200;
constexpr int kPullTickMs = 16;
// A key held at an end pulls full in this long (M27-11, 實作時的決定 69;
// pressed twice in M27-06), as far each moment: the layer in quickly at
// first, as a drag. Before that, held there this long, nothing shown
// (M27-16, the owner: a press there is no pull).
constexpr qint64 kKeyPullFullMs = 500;
constexpr qint64 kKeyHoldMs = 200;
// The icon a pull shows (M27-08; M27-09): this many lines of the font high
// (smaller in a view too narrow or too short for it, M27-10); its lines the
// text's colour at this opacity. Two books side by side this many times as
// wide as high (an arrow in a circle as wide as high).
constexpr qreal kPullIconLines = 2.5;
constexpr qreal kPullBooksAspect = 2.1;
constexpr float kPullIconInkOpacity = 0.85F;
// The accent clear on the layer from this contrast on (WCAG 2.x for
// graphics, 3:1): less (gray, or a colour of one's own like the accent), the
// part a pull fills is outlined and lined in the text's colour, seen as it
// fills (M27-09, code review; on the pages' background before M27-10).
constexpr double kPullIconClearContrast = 3.0;
// The layer the icon is on, over the pages (M27-10): this many lines of room
// around the icon (half as much again at the ends of the books' layer, round),
// half a line between it and the text of letting go, and full, all of that
// at least this many lines from the view's edges. On dark pages the layer
// this far from their colour towards the text's (raised; their colour on
// light ones): the dark theme's #2D2D2D, its accent clear on it (3.04:1) as
// in the drawings the owner chose (at a tenth 2.9, the chevron not lit as
// the accent went through it). Its outline the text's colour at this
// opacity; its shadow this many rings of black at this alpha, each this
// much wider than the last, this much lower than the layer (3 pixels above
// it and 5 below at most: not over the gap between it and the text).
constexpr qreal kPullRoomLines = 0.6;
constexpr qreal kPullEdgeLines = 0.25;
constexpr double kPullLayerLift = 0.08;
constexpr float kPullOutlineOpacity = 0.22F;
constexpr int kPullShadowRings = 5;
constexpr int kPullShadowAlpha = 12;
constexpr qreal kPullShadowSpread = 0.8;
constexpr qreal kPullShadowDrop = 1.0;
// The animation's page at another size (the window's edge dragged): its
// frames made again once the size has rested this long, as the preview
// mode's pages (M12).
constexpr int kRetargetDelayMs = 100;
// The blocks at the ends: this many lines of their font high.
constexpr qreal kEndLines = 6;
// The page width's menu, before and after 100% (docs/milestones/
// M14-reading-mode.md, 圖 4; those wider, M14-01).
constexpr int kMenuWidthsWider[] = {200, 150};
constexpr int kMenuWidths[] = {90, 80, 70, 60, 50};
// The debug overlay's lines again this often while it is shown; the frames
// per second over this long.
constexpr int kOverlayIntervalMs = 250;
constexpr qint64 kFrameWindowMs = 1000;

// The part of area filled up from its bottom as fill goes from 0 to 1.
QRectF FilledUp(const QRectF& area, double fill)
{
    const qreal height = area.height() * std::clamp(fill, 0.0, 1.0);
    return QRectF(area.left(), area.bottom() - height, area.width(), height);
}

QPen IconPen(const QColor& color, qreal width)
{
    return QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

// The colour of the layer a pull shows over pages of colors (M27-10): on
// dark ones (the text lighter) a little towards the text's colour, raised;
// on light ones theirs, raised by its shadow.
QColor PullLayerColor(const PageColors& colors)
{
    const QColor& pages = colors.background;
    const QColor& text = colors.text;
    if (text.lightness() <= pages.lightness()) {
        return pages;
    }
    const auto lift = [](int from, int to) {
        return from + static_cast<int>(std::lround((to - from) * kPullLayerLift));
    };
    return QColor(lift(pages.red(), text.red()), lift(pages.green(), text.green()),
                  lift(pages.blue(), text.blue()));
}

// The layer in rect (M27-10): of colour, its ends round (a circle as wide as
// high), a faint outline in ink, a soft shadow close below it.
void DrawPullLayer(QPainter& painter, const QRectF& rect, const QColor& colour, const QColor& ink)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, kPullShadowAlpha));
    for (int ring = kPullShadowRings; ring >= 1; --ring) {
        const qreal spread = ring * kPullShadowSpread;
        const QRectF shadow =
            rect.adjusted(-spread, -spread, spread, spread).translated(0, kPullShadowDrop);
        painter.drawRoundedRect(shadow, shadow.height() / 2, shadow.height() / 2);
    }
    QColor outline = ink;
    outline.setAlphaF(kPullOutlineOpacity);
    painter.setPen(QPen(outline, 1));
    painter.setBrush(colour);
    painter.drawRoundedRect(rect, rect.height() / 2, rect.height() / 2);
    painter.restore();
}

// The outline and the lines of the part a pull filled in accent, on paper
// (M27-09): the accent and paper, all of it the accent; the accent not clear
// on paper, ink (the lines of the rest).
std::pair<QColor, QColor> FilledLines(const QColor& accent, const QColor& paper, const QColor& ink)
{
    if (ContrastRatio(accent, paper) >= kPullIconClearContrast) {
        return {accent, paper};
    }
    return {ink, ink};
}

// A closed book from the front in rect (M27-09): its cover in line, filled
// with fill (not if it is not valid); the edge of its spine near the left
// and a line of its title in detail.
void DrawClosedBook(QPainter& painter, const QRectF& rect, qreal stroke, const QColor& line,
                    const QColor& fill, const QColor& detail)
{
    const qreal radius = std::min(rect.width(), rect.height()) * 0.1;
    painter.setPen(IconPen(line, stroke));
    painter.setBrush(fill.isValid() ? QBrush(fill) : QBrush(Qt::NoBrush));
    painter.drawRoundedRect(rect, radius, radius);
    painter.setPen(IconPen(detail, stroke));
    const qreal spine = rect.left() + rect.width() * 0.24;
    painter.drawLine(QPointF(spine, rect.top()), QPointF(spine, rect.bottom()));
    const qreal title = rect.top() + rect.height() * 0.3;
    painter.drawLine(QPointF(rect.left() + rect.width() * 0.44, title),
                     QPointF(rect.right() - rect.width() * 0.2, title));
}

// To another folder (圖 1, 圖 2; M27-09): two books side by side in box, a
// chevron from one to the other: forward, this one on the left and the next
// one on the right; else the previous one on the left and this one on the
// right. Their lines in ink. As the pull goes on (progress, 0 to 1; M27-10,
// the owner: A), the accent goes from this one through the chevron onto the
// other one: in a band as wide as a book moving that way, both filled in
// accent, their lines on it in paper (the colour they are on), the chevron
// in accent; the accent not clear on paper, the outlines, the lines and the
// chevron in ink. Full, the other one alone (the other one filling up from
// its edge before, M27-09).
void DrawBooks(QPainter& painter, const QRectF& box, double progress, bool forward,
               const QColor& ink, const QColor& accent, const QColor& paper)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal stroke = std::max(1.5, box.height() / 15);
    QColor lines = ink;
    lines.setAlphaF(kPullIconInkOpacity);
    // Each a little wider than half its height.
    const qreal width = box.height() * 0.72;
    const QRectF left(box.left() + stroke / 2, box.top() + stroke / 2, width - stroke,
                      box.height() - stroke);
    const QRectF right = left.translated(box.width() - width, 0);
    const QPointF middle = box.center();
    const qreal half_height = box.height() * 0.17;
    const qreal half_width = box.height() * (forward ? 0.085 : -0.085);
    const QPolygonF chevron{QPointF(middle.x() - half_width, middle.y() - half_height),
                            QPointF(middle.x() + half_width, middle.y()),
                            QPointF(middle.x() - half_width, middle.y() + half_height)};
    const auto draw = [&](const QColor& line, const QColor& fill, const QColor& detail) {
        DrawClosedBook(painter, left, stroke, line, fill, detail);
        DrawClosedBook(painter, right, stroke, line, fill, detail);
        painter.setPen(IconPen(line, stroke));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(chevron);
    };
    draw(lines, QColor(), lines);
    if (progress > 0) {
        const QRectF from = (forward ? left : right).adjusted(-stroke, -stroke, stroke, stroke);
        const QRectF to = (forward ? right : left).adjusted(-stroke, -stroke, stroke, stroke);
        painter.setClipRect(from.translated((to.left() - from.left()) * std::min(progress, 1.0), 0),
                            Qt::IntersectClip);
        const auto [outline, detail] = FilledLines(accent, paper, lines);
        draw(outline, accent, detail);
    }
    painter.restore();
}

// Back to the first page (圖 1; M27-09): an arrow up to a line in box (as
// wide as high), on the layer, a circle (M27-10), filling up from its bottom
// in accent as the pull goes on (progress, 0 to 1). The arrow in ink, on the
// accent in paper (the colour it is on); the accent not clear on paper, the
// arrow and the filled part's edge in ink.
void DrawBackToTheTop(QPainter& painter, const QRectF& circle, const QRectF& box, double progress,
                      const QColor& ink, const QColor& accent, const QColor& paper)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal stroke = std::max(1.5, box.height() / 15);
    QColor lines = ink;
    lines.setAlphaF(kPullIconInkOpacity);
    const qreal side = box.height();
    const qreal x = box.center().x();
    const auto y = [&box, side](qreal down) {
        return box.top() + side * down;
    };
    const auto arrow = [&](const QColor& colour) {
        painter.setPen(IconPen(colour, stroke));
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(QPointF(x - side * 0.2, y(0.28)), QPointF(x + side * 0.2, y(0.28)));
        painter.drawLine(QPointF(x, y(0.42)), QPointF(x, y(0.74)));
        painter.drawPolyline(QPolygonF{QPointF(x - side * 0.15, y(0.56)), QPointF(x, y(0.41)),
                                       QPointF(x + side * 0.15, y(0.56))});
    };
    arrow(lines);
    if (progress > 0) {
        painter.setClipRect(FilledUp(circle, progress), Qt::IntersectClip);
        const auto [edge, detail] = FilledLines(accent, paper, lines);
        painter.setPen(IconPen(edge, stroke));
        painter.setBrush(accent);
        painter.drawEllipse(circle.adjusted(stroke / 2, stroke / 2, -stroke / 2, -stroke / 2));
        arrow(detail);
    }
    painter.restore();
}

// Whether pos is in rect, its right and bottom edges not: the row below a
// block is the page's (code review, M27-02: QRectF::contains() has them).
bool IsIn(const QRectF& rect, const QPointF& pos)
{
    return pos.x() >= rect.left() && pos.x() < rect.right() && pos.y() >= rect.top() &&
           pos.y() < rect.bottom();
}

// sentence with name for its %1, in font in a line width wide (logical
// pixels): the name elided in the middle to the room the rest leaves, on
// the one line; with too little room (the rest wraps), to a line of its
// own at most. As it is with no width.
QString WithName(const QFont& font, const QString& sentence, const QString& name, qreal width)
{
    if (width <= 0) {
        return sentence.arg(name);
    }
    const QFontMetricsF metrics(font);
    qreal room = width - metrics.horizontalAdvance(sentence.arg(QString())) - 1;
    if (room < width / 3) {
        room = width;
    }
    return sentence.arg(metrics.elidedText(name, Qt::ElideMiddle, room));
}

// text in font wrapped at width as QPainter::drawText() wraps it
// (Qt::TextWordWrap): the ascent of its first line, the descent of its
// last, and the widest line (wider than width with a word wider than it).
// A line is as tall as the fonts in it: with a fallback font taller than
// the font (Chinese in a Latin font, as on Linux) more than QFontMetricsF
// tells (code review, M27-10).
struct LineEnds {
    qreal ascent = 0;
    qreal descent = 0;
    qreal widest = 0;
};

LineEnds GetLineEnds(const QFont& font, const QString& text, qreal width)
{
    QTextLayout layout(text, font);
    LineEnds ends;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
        line.setLineWidth(width);
        if (line.lineNumber() == 0) {
            ends.ascent = line.ascent();
        }
        ends.descent = line.descent();
        ends.widest = std::max(ends.widest, line.naturalTextWidth());
    }
    layout.endLayout();
    return ends;
}

}  // namespace

ReadingPanel::ReadingPanel(ContentNavigator& navigator, const ImageLoader& loader,
                           TaskScheduler& scheduler, std::shared_ptr<ImageCache> cache,
                           QWidget* parent)
    : QAbstractScrollArea(parent),
      navigator_(navigator),
      loader_(loader, scheduler),
      scanner_(loader, scheduler),
      cache_(cache ? std::move(cache) : std::make_shared<ImageCache>())
{
    setObjectName(QStringLiteral("readingPanel"));
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setMouseTracking(true);  // the block under the mouse lit (M27-02)
    // The scroll bars drawn over the pages (docs/milestones/
    // M29.5-tree-jump-redo.md, 設計重點 6): down the column, across the pages
    // wider than the view; dragged or pressed, there at once.
    vertical_bar_ = new OverlayScrollBar(Qt::Vertical, viewport(), this);
    horizontal_bar_ = new OverlayScrollBar(Qt::Horizontal, viewport(), this);
    connect(vertical_bar_, &OverlayScrollBar::ValueRequested, this,
            [this](double value) { SetScroll(layout_.GetMinScroll() + std::llround(value)); });
    connect(horizontal_bar_, &OverlayScrollBar::ValueRequested, this,
            [this](double value) { SetScrollX(std::llround(value)); });
    connect(&navigator_, &ContentNavigator::LocationChanged, this,
            &ReadingPanel::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &ReadingPanel::OnItemsReady);
    connect(&navigator_, &ContentNavigator::SiblingFound, this, &ReadingPanel::OnSiblingFound);
    // The results of a search browsed or not, or more of them (docs/
    // milestones/M29-search-covers-sort.md, M29-14): the next and previous
    // books are others; looked up again, as SetAtLastPage() does.
    connect(&navigator_, &ContentNavigator::ResultsBrowsingChanged, this, [this] {
        if (!pages_.isEmpty()) {
            LookUpNextFolder();
            UpdateHover();  // the blocks may go on no longer, or now
            viewport()->update();
        }
    });
    connect(&navigator_, &ContentNavigator::FolderNotFound, this, &ReadingPanel::OnFolderNotFound);
    connect(&navigator_, &ContentNavigator::FolderSearchCanceled, this,
            &ReadingPanel::OnFolderSearchCanceled);
    // Its listing counts as loading (IsLoading()): told when it starts and
    // ends, as the window asks (code review).
    connect(&navigator_, &ContentNavigator::BusyChanged, this, &ReadingPanel::CheckLoading);
    connect(&scanner_, &PageSizeScanner::ShapesRead, this, &ReadingPanel::OnShapesRead);
    connect(&loader_, &ReadingLoader::PageLoaded, this, &ReadingPanel::OnPageLoaded);
    connect(&loader_, &ReadingLoader::BandScaled, this, &ReadingPanel::OnBandScaled);
    sight_ = new WindowSight(this);
    connect(sight_, &WindowSight::Changed, this, &ReadingPanel::OnSightChanged);
    player_ = std::make_unique<AnimationPlayer>(loader, scheduler);
    retarget_delay_.setSingleShot(true);
    retarget_delay_.setInterval(kRetargetDelayMs);
    connect(&retarget_delay_, &QTimer::timeout, this, [this] {
        if (IsAnimated()) {
            player_->SetTarget(GetFrameTarget(animation_page_));
        }
    });
    connect(player_.get(), &AnimationPlayer::FrameChanged, this,
            &ReadingPanel::OnAnimationFrameChanged);
    connect(player_.get(), &AnimationPlayer::StateChanged, this, [this] {
        UpdateAnimationActions();
        emit AnimationChanged();
    });
    connect(player_.get(), &AnimationPlayer::IndicatorChanged, this,
            &ReadingPanel::AnimationWaitingChanged);
    connect(player_.get(), &AnimationPlayer::TooSlowToPlay, this,
            &ReadingPanel::OnAnimationTooSlow);
    // Damaged (docs/milestones/M24-core-fixes.md, M24-01): told each time it
    // is found, and listed with the errors once.
    connect(player_.get(), &AnimationPlayer::Damaged, this,
            [this](const LoadError& error, int frames_played) {
                emit NoticeShown(AnimationDamageText(error, frames_played));
                emit PageFailed(error);
            });
    // The frames playing count with the pages (M12, 記憶體與快取).
    connect(player_.get(), &AnimationPlayer::BytesChanged, this,
            [this] { cache_->SetReserved(player_->GetBytes()); });
    scroll_timer_.setTimerType(Qt::PreciseTimer);
    scroll_timer_.setInterval(kGlideTickMs);
    connect(&scroll_timer_, &QTimer::timeout, this, &ReadingPanel::OnScrollTick);
    pull_clock_.start();
    pull_timer_.setTimerType(Qt::PreciseTimer);
    pull_timer_.setInterval(kPullTickMs);
    connect(&pull_timer_, &QTimer::timeout, this, &ReadingPanel::OnPullTick);
    overlay_ = new DebugOverlay(viewport());
    overlay_->hide();
    measure_ = new PageErrorView(viewport());
    measure_->hide();
    overlay_timer_.setInterval(kOverlayIntervalMs);
    connect(&overlay_timer_, &QTimer::timeout, this, &ReadingPanel::UpdateDebugOverlay);
    frame_clock_.start();
    pages_ = navigator_.GetImages();
    UpdateLayoutOptions();
    UpdateLayout();
}

void ReadingPanel::SetShortcuts(KeyboardShortcutManager& shortcuts)
{
    const auto make = [this, &shortcuts](KeyAction action, auto handler) {
        QAction* qaction = shortcuts.CreateAction(KeyContext::ReadingMode, action, this);
        addAction(qaction);
        connect(qaction, &QAction::triggered, this, handler);
        actions_[action] = qaction;
        return qaction;
    };
    // Esc, PageDown and PageUp were fixed keys before M26, as in the preview
    // mode. Zooming in and out and the folders with the global keys, the
    // animation with its group's (M26.5).
    make(KeyAction::LeaveMode, &ReadingPanel::LeaveRequested);
    make(KeyAction::ScrollDown, &ReadingPanel::ScrollDown);
    make(KeyAction::ScrollUp, &ReadingPanel::ScrollUp);
    make(KeyAction::PageDown, &ReadingPanel::ScreenDown);
    make(KeyAction::PageUp, &ReadingPanel::ScreenUp);
    make(KeyAction::ScrollToTop, &ReadingPanel::ScrollToTop)->setText(tr("Fi&rst Page"));
    make(KeyAction::ScrollToBottom, &ReadingPanel::ScrollToBottom)->setText(tr("&Last Page"));
    make(KeyAction::NextImage, &ReadingPanel::NextPage)->setText(tr("&Next Page"));
    make(KeyAction::PreviousImage, &ReadingPanel::PreviousPage)->setText(tr("&Previous Page"));
    make(KeyAction::GoToPage, &ReadingPanel::GoToPageRequested)->setText(tr("&Go to Page"));
    make(KeyAction::NextFolder, &ReadingPanel::NextFolder)->setText(tr("Next F&older"));
    make(KeyAction::PreviousFolder, &ReadingPanel::PreviousFolder)->setText(tr("Pre&vious Folder"));
    make(KeyAction::SwitchInterpolation, &ReadingPanel::InterpolationCycleRequested);
    make(KeyAction::ZoomIn, &ReadingPanel::ZoomIn)->setText(tr("Zoom &In"));
    make(KeyAction::ZoomOut, &ReadingPanel::ZoomOut)->setText(tr("&Zoom Out"));
    make(KeyAction::InputZoom, &ReadingPanel::ZoomInputRequested)
        ->setText(tr("&Type In the Width…"));
    make(KeyAction::ToggleControlBars, &ReadingPanel::ControlBarsToggleRequested)
        ->setText(tr("Show or Hide the &Control Bars"));
    // The animation playing (docs/milestones/M16.5-loading-and-reading-animation.md,
    // 閱讀模式的動畫), as in the preview mode.
    make(KeyAction::ToggleAnimation, &ReadingPanel::ToggleAnimation);
    make(KeyAction::NextFrame, &ReadingPanel::NextAnimationFrame)->setText(tr("&Next Frame"));
    make(KeyAction::PreviousFrame, &ReadingPanel::PreviousAnimationFrame)
        ->setText(tr("P&revious Frame"));
    make(KeyAction::SpeedUpAnimation, [this] { ChangeAnimationSpeed(1); })->setText(tr("&Faster"));
    make(KeyAction::SlowDownAnimation, [this] {
        ChangeAnimationSpeed(-1);
    })->setText(tr("S&lower"));
    make(KeyAction::ResetAnimationSpeed, [this] {
        ChooseAnimationSpeed(1.0);
    })->setText(tr("Rese&t Speed"));
    QAction* autoplay = make(KeyAction::ToggleAnimationAutoplay, [this](bool checked) {
        SetAnimationAutoplay(checked);
        emit NoticeShown(checked ? tr("Autoplay: on") : tr("Autoplay: off"));
        emit AnimationSettingsChanged();
    });
    autoplay->setText(tr("A&utoplay"));
    autoplay->setIcon(ThemedIcon(QStringLiteral("autoplay")));
    QAction* loop = make(KeyAction::ToggleAnimationLoop, [this](bool checked) {
        SetAnimationLoop(checked);
        emit NoticeShown(checked ? tr("Loop: on") : tr("Loop: off"));
        emit AnimationSettingsChanged();
    });
    loop->setText(tr("L&oop"));
    loop->setIcon(ThemedIcon(QStringLiteral("loop")));
    for (QAction* action : {autoplay, loop}) {
        action->setCheckable(true);
    }
    UpdateAnimationActions();

    // The page width's menu: fitting (Ctrl+0) is its 100%.
    width_actions_ = new QActionGroup(this);
    const auto width = [this](int percent) {
        auto* action = new QAction(QStringLiteral("%1%").arg(percent), width_actions_);
        action->setObjectName(QStringLiteral("actionPageWidth%1").arg(percent));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this,
                [this, percent] { ChooseWidthPercent(percent); });
    };
    QAction* original = make(KeyAction::ZoomOriginal, &ReadingPanel::ChooseOriginalSize);
    original->setText(tr("&Original Size"));
    original->setCheckable(true);
    width_actions_->addAction(original);
    make(KeyAction::SwitchDisplayMode, &ReadingPanel::ToggleOriginalSize)
        ->setText(tr("&Toggle the Original Size"));
    for (const int percent : kMenuWidthsWider) {
        width(percent);
    }
    QAction* fit = make(KeyAction::ZoomFit, &ReadingPanel::ZoomFit);
    fit->setText(tr("&100% (Window Width)"));
    fit->setCheckable(true);
    width_actions_->addAction(fit);
    for (const int percent : kMenuWidths) {
        width(percent);
    }
    UpdateWidthActions();

    // The blocks at the ends and the notices name the keys of going on, as
    // they are (M27-02; the keys scrolling, M27-06).
    const auto show_keys = [this] {
        const auto key = [this](KeyAction action) {
            return GetAction(action)->shortcut().toString(QKeySequence::NativeText);
        };
        SetGoOnKeys({.next_folder = key(KeyAction::NextFolder),
                     .previous_folder = key(KeyAction::PreviousFolder),
                     .first_page = key(KeyAction::ScrollToTop),
                     .scroll_down = key(KeyAction::ScrollDown),
                     .scroll_up = key(KeyAction::ScrollUp)});
    };
    show_keys();
    // The folders' global, the animation's in their group (M26.5).
    connect(&shortcuts, &KeyboardShortcutManager::ShortcutChanged, this,
            [this, show_keys](KeyContext context, KeyAction action) {
                if (action == KeyAction::NextFolder || action == KeyAction::PreviousFolder ||
                    action == KeyAction::ScrollToTop || action == KeyAction::ScrollDown ||
                    action == KeyAction::ScrollUp) {
                    show_keys();
                }
                if (context == KeyContext::Animation) {
                    UpdateAnimationActions();  // the keys in the toolbar's tooltips
                }
            });
}

QAction* ReadingPanel::GetAction(KeyAction action) const
{
    const auto it = actions_.find(action);
    return it != actions_.end() ? it->second : nullptr;
}

QList<QAction*> ReadingPanel::GetWidthActions() const
{
    return width_actions_ != nullptr ? width_actions_->actions() : QList<QAction*>();
}

void ReadingPanel::ShowPage(const VfsPath& path)
{
    active_ = true;
    // This page, not the first of a folder gone to past the end, once it is
    // listed (M23, as the preview mode does).
    if (opening_folder_) {
        opening_folder_ = false;  // first: not waited for (OnFolderSearchCanceled())
        navigator_.CancelFolderSearch();
    }
    const int index = IndexOf(path);
    if (index < 0) {
        wanted_ = path;  // once listed
        CheckLoading();
        return;
    }
    wanted_ = VfsPath();
    scanner_.Scan(pages_, index, /*animated_too=*/false);
    UpdateLayout();
    // The folders beside looked up again first: the blocks shown at the page
    // say so, not lit meanwhile (code review, M27-02; as OnItemsReady()).
    LookUpNextFolder();
    GoToPage(index);
}

void ReadingPanel::Clear()
{
    CloseAnimation();
    active_ = false;
    wanted_ = VfsPath();
    jumped_ = -1;
    jumped_to_bottom_ = false;
    // No current page until it is shown again (M22): the pages may change
    // meanwhile, and the main window reads them by it when the reading mode
    // is entered again, before a page is shown. Not told: it is being left.
    current_ = -1;
    current_path_ = VfsPath();
    const bool was_loading = loading_;
    loading_ = false;
    StopScrolling();
    past_ = 0;
    spring_start_ = -1;
    pull_timer_.stop();
    pull_shown_ = {};
    key_pull_ = {};  // as OnLocationChanged()
    if (opening_folder_) {
        opening_folder_ = false;
        navigator_.CancelFolderSearch();  // not to go there in another mode
    }
    next_folder_.reset();
    previous_folder_.reset();
    loader_.Cancel();
    scanner_.Stop();
    loaded_.clear();
    asked_.clear();
    bands_.clear();
    UpdateErrorViews();
    cache_->SetKept({});
    UpdateHover();  // nothing goes on
    viewport()->update();
    if (was_loading) {
        emit LoadingChanged();
    }
}

void ReadingPanel::GoToPage(int index)
{
    if (index < 0 || index >= GetPageCount()) {
        return;
    }
    StopScrolling();
    scrolling_down_ = true;  // read on from there
    scroll_ = layout_.ClampScroll(layout_.GetPageTop(index));
    jumped_ = index;
    jumped_scroll_ = scroll_;
    jumped_to_bottom_ = false;
    UpdateView();
}

void ReadingPanel::GoToTheLastPageBottom()
{
    const int last = GetPageCount() - 1;
    if (last < 0) {
        return;
    }
    StopScrolling();
    scrolling_down_ = false;  // nothing below: those above loaded first
    scroll_ = GetLastPageBottomScroll();
    jumped_ = last;
    jumped_scroll_ = scroll_;
    jumped_to_bottom_ = true;
    UpdateView();
}

qint64 ReadingPanel::GetLastPageBottomScroll() const
{
    return layout_.ClampScroll(std::max<qint64>(layout_.GetEndTop() - GetViewHeight(), 0));
}

VfsPath ReadingPanel::GetCurrentPath() const
{
    return current_ >= 0 && current_ < GetPageCount() ? pages_.at(current_).path : VfsPath();
}

void ReadingPanel::SetWidthPercent(int percent)
{
    width_percent_ =
        std::clamp(percent, ReadingLayout::kMinWidthPercent, ReadingLayout::kMaxWidthPercent);
    UpdateLayoutOptions();
    UpdateView();
    UpdateWidthActions();
}

void ReadingPanel::ZoomIn()
{
    const int from = GetShownWidthPercent();
    for (const int step : kWidthSteps) {
        if (step > from) {
            ChooseWidthPercent(step);
            return;
        }
    }
    if (original_size_) {
        ChooseWidthPercent(ReadingLayout::kMaxWidthPercent);
    }
}

void ReadingPanel::ZoomOut()
{
    const int from = GetShownWidthPercent();
    for (auto step = std::rbegin(kWidthSteps); step != std::rend(kWidthSteps); ++step) {
        if (*step < from) {
            ChooseWidthPercent(*step);
            return;
        }
    }
    if (original_size_) {
        ChooseWidthPercent(ReadingLayout::kMinWidthPercent);
    }
}

void ReadingPanel::SetOriginalSize(bool original)
{
    if (original == original_size_) {
        return;
    }
    original_size_ = original;
    UpdateLayoutOptions();
    UpdateView();
    UpdateWidthActions();
}

void ReadingPanel::ChooseOriginalSize()
{
    if (!original_size_) {
        SetOriginalSize(true);
        emit WidthPercentChanged();
    }
    UpdateWidthActions();  // checked again when chosen again
}

void ReadingPanel::ToggleOriginalSize()
{
    if (original_size_) {
        ChooseWidthPercent(width_percent_);
    } else {
        ChooseOriginalSize();
    }
}

void ReadingPanel::SetShrinkOnly(bool shrink_only)
{
    if (shrink_only == shrink_only_) {
        return;
    }
    shrink_only_ = shrink_only;
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetPageBackground(const PageBackground& background)
{
    if (background == background_) {
        return;
    }
    background_ = background;
    // Those shown, those kept to be shown again, and the one that measures.
    const QColor text = GetErrorTextColor();
    for (PageErrorView* view :
         viewport()->findChildren<PageErrorView*>(Qt::FindDirectChildrenOnly)) {
        view->SetTextColor(text);
    }
    viewport()->update();
}

PageColors ReadingPanel::GetPageColors() const
{
    return ColorsOfPages(background_.GetColor(), palette());
}

QColor ReadingPanel::GetErrorTextColor() const
{
    return background_.GetColor() ? GetPageColors().text : QColor();
}

int ReadingPanel::GetShownWidthPercent() const
{
    if (!original_size_) {
        return width_percent_;
    }
    const int page = std::max(current_, 0);
    if (page >= GetPageCount() || layout_.GetFitWidth() <= 0) {
        return ReadingLayout::kFitWidthPercent;
    }
    return std::clamp(
        static_cast<int>(std::lround(100.0 * layout_.GetPageWidth(page) / layout_.GetFitWidth())),
        ReadingLayout::kMinWidthPercent, ReadingLayout::kMaxWidthPercent);
}

void ReadingPanel::ZoomFit()
{
    ChooseWidthPercent(ReadingLayout::kFitWidthPercent);
}

void ReadingPanel::ChooseWidthPercent(int percent)
{
    const int before = width_percent_;
    const bool was_original = original_size_;
    original_size_ = false;  // a width chosen (M14-01)
    SetWidthPercent(percent);
    if (width_percent_ != before || was_original) {
        emit WidthPercentChanged();
    }
}

void ReadingPanel::SetMaxWidth(int pixels)
{
    max_width_ = std::max(pixels, 0);
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetPageGap(int pixels)
{
    gap_ = std::max(pixels, 0);
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetInterpolation(Interpolation interpolation)
{
    if (interpolation == loader_.GetInterpolation()) {
        return;
    }
    loader_.SetInterpolation(interpolation);
    UpdateView();  // scaled with it again
}

void ReadingPanel::SetPreloadPages(int pages)
{
    preload_pages_ = std::max(pages, 0);
    UpdateView();
}

void ReadingPanel::SetScroll(qint64 scroll)
{
    StopScrolling();
    scroll = layout_.ClampScroll(scroll);
    if (scroll != scroll_) {
        scrolling_down_ = scroll > scroll_;
    }
    scroll_ = scroll;
    UpdateView();
}

void ReadingPanel::SetScrollX(qint64 scroll_x)
{
    scroll_x_ = layout_.ClampScrollX(scroll_x);
    UpdateView();
}

qint64 ReadingPanel::GetScrollTarget() const
{
    return scroll_timer_.isActive() ? target_ : scroll_;
}

void ReadingPanel::ScrollDown()
{
    ScrollKey(1, GetScrollStep());
}

void ReadingPanel::ScrollUp()
{
    ScrollKey(-1, GetScrollStep());
}

void ReadingPanel::ScreenDown()
{
    ScrollKey(1, GetScreenStep());
}

void ReadingPanel::ScreenUp()
{
    ScrollKey(-1, GetScreenStep());
}

void ReadingPanel::ScrollToTop()
{
    JumpTo(0, 0);
}

void ReadingPanel::ScrollToBottom()
{
    // The last page's bottom at the view's; a column shorter than the view
    // from its top, the block before it out of view (code review, M27-02).
    JumpTo(GetPageCount() - 1, GetLastPageBottomScroll());
}

void ReadingPanel::NextPage()
{
    // At the end, as a key scrolling there (M27-15, the owner: held, a
    // pull). The next page's top; from the last page, the end; from the
    // block before the first page, the first page's top.
    KeyTowards(1, [this] {
        const qint64 from = GetScrollTarget();
        const int next = from < layout_.GetPageTop(0)
                             ? 0
                             : std::min(layout_.GetPageAt(from) + 1, GetPageCount() - 1);
        JumpTo(next, layout_.GetNextPageScroll(from));
    });
}

void ReadingPanel::PreviousPage()
{
    // As NextPage(). This page's top; at its top, the one before's; at the
    // first page's, the block before it.
    KeyTowards(-1, [this] {
        const qint64 from = GetScrollTarget();
        const int page = layout_.GetPageAt(from);
        JumpTo(page >= 0 && from > layout_.GetPageTop(page) ? page : std::max(page - 1, 0),
               layout_.GetPreviousPageScroll(from));
    });
}

void ReadingPanel::SetSmoothScrolling(bool smooth)
{
    smooth_scrolling_ = smooth;
    if (!smooth && scroll_timer_.isActive()) {
        SetScroll(target_);  // where it went, at once
    }
}

void ReadingPanel::SetAtLastPage(AtLastPage at_last_page)
{
    if (at_last_page == at_last_page_) {
        return;
    }
    at_last_page_ = at_last_page;
    if (!pages_.isEmpty()) {
        LookUpNextFolder();
    }
    UpdateHover();  // the blocks may go on no longer, or now
    viewport()->update();
}

void ReadingPanel::SetGoOnKeys(const GoOnKeys& keys)
{
    go_on_keys_ = keys;
    viewport()->update();
}

QString ReadingPanel::GetEndText(qreal width) const
{
    // docs/milestones/M27-display-and-switching.md, 圖 1 (M27-02: the
    // owner's words; M27-04: two lines, the next folder's name in the
    // second, no key).
    QString text = tr("This is the last page");
    switch (at_last_page_) {
        case AtLastPage::NextFolder:
            if (!next_folder_) {
                break;  // being found
            }
            text += QLatin1Char('\n');
            if (!next_folder_->folder) {
                text += SiblingNotFoundText(1, *next_folder_);
                break;
            }
            text += WithName(font(), tr("Click here or drag the pages up to go to %1"),
                             next_folder_->folder->GetName(), width);
            break;
        case AtLastPage::FirstPage:
            text += QLatin1Char('\n');
            text += go_on_keys_.first_page.isEmpty()
                        ? tr("Click here or drag the pages up to go back to the first page")
                        : tr("Click here or drag the pages up to go back to the first page (%1)")
                              .arg(go_on_keys_.first_page);
            break;
        case AtLastPage::Stay:
            break;
    }
    return text;
}

QString ReadingPanel::GetStartText(qreal width) const
{
    // 圖 2, as the end's.
    QString text = tr("This is the first page");
    if (at_last_page_ != AtLastPage::NextFolder || !previous_folder_) {
        return text;  // going nowhere, or being found
    }
    text += QLatin1Char('\n');
    if (!previous_folder_->folder) {
        return text + SiblingNotFoundText(-1, *previous_folder_);
    }
    return text + WithName(font(), tr("Click here or drag the pages down to go to %1"),
                           previous_folder_->folder->GetName(), width);
}

QString ReadingPanel::GetPullText() const
{
    if (past_ == 0 ||
        !PullMeter::IsFull(static_cast<double>(past_), static_cast<double>(GetViewHeight()))) {
        return {};
    }
    return GetReleaseText(past_ > 0 ? 1 : -1);
}

QString ReadingPanel::GetReleaseText(int direction) const
{
    if (direction < 0) {
        return tr("Release to go to the previous folder");
    }
    return at_last_page_ == AtLastPage::FirstPage ? tr("Release to go back to the first page")
                                                  : tr("Release to go to the next folder");
}

void ReadingPanel::NextFolder()
{
    GoToFolder(1);
}

void ReadingPanel::PreviousFolder()
{
    GoToFolder(-1);
}

const LoadedPage* ReadingPanel::GetLoadedPage(int page) const
{
    const auto it = loaded_.constFind(page);
    return it != loaded_.cend() ? &*it : nullptr;
}

bool ReadingPanel::HasBand(int page, int band) const
{
    const auto it = bands_.constFind(page);
    return it != bands_.cend() && it->images.contains(band);
}

bool ReadingPanel::IsLoading() const
{
    if (!active_) {
        return false;
    }
    if (!wanted_.host.isEmpty() || opening_folder_ || navigator_.IsListing()) {
        return true;
    }
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        if (!loaded_.contains(page)) {
            return true;
        }
    }
    return false;
}

int ReadingPanel::GetPageAt(const QPoint& pos) const
{
    const QPointF in_view = QPointF(pos - GetViewRect().topLeft());
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        if (GetPageRect(page).contains(in_view)) {
            return page;
        }
    }
    return -1;
}

void ReadingPanel::SetDebugOverlayVisible(bool visible)
{
    overlay_visible_ = visible;
    overlay_->setVisible(visible);
    if (visible) {
        overlay_timer_.start();
        UpdateDebugOverlay();
    } else {
        overlay_timer_.stop();
        frame_times_.clear();  // counted while it is shown
    }
}

DebugOverlay::ReadingInfo ReadingPanel::GetDebugInfo() const
{
    DebugOverlay::ReadingInfo info;
    info.current = current_;
    info.page_count = GetPageCount();
    info.width_percent = width_percent_;
    info.original_size = original_size_;
    info.column_width = original_size_ ? layout_.GetContentWidth() : layout_.GetColumnWidth();
    info.scroll = scroll_;
    info.max_scroll = layout_.GetMaxScroll();
    // The frames drawn having moved, in the last second.
    DropOldFrames();
    info.frames_per_second = static_cast<int>(frame_times_.size());
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        DebugOverlay::ReadingPage shown;
        shown.index = page;
        const LoadedPage* loaded = GetLoadedPage(page);
        if (loaded == nullptr) {
            shown.loading = true;
        } else if (loaded->error) {
            shown.failed = true;
        } else {
            shown.source = from_cache_.contains(page) ? DebugOverlay::Source::Cache
                                                      : DebugOverlay::Source::Read;
            shown.read_ms = loaded->read_ms;
            shown.decode_ms = loaded->decode_ms;
            shown.scale_ms = loaded->scale_ms;
            shown.scaled = !loaded->scaled.isNull();
            if (const auto bands = bands_.constFind(page); bands != bands_.cend()) {
                shown.bands = static_cast<int>(bands->images.size());
                shown.band_count = ReadingLoader::GetBandCount(bands->size);
            }
        }
        info.pages.append(shown);
    }
    info.sizes_read = DebugOverlay::SizesRead{scanner_.GetReadCount(), GetPageCount()};
    info.preload_pages = preload_pages_;
    info.page_cache =
        DebugOverlay::CacheUsage{cache_->GetBytes(), cache_->GetMaxBytes(), cache_->GetCount()};
    return info;
}

void ReadingPanel::KeepPagePlace(bool keep)
{
    if (keep == kept_place_.has_value()) {
        return;
    }
    if (keep) {
        kept_place_ = QRect(viewport()->mapTo(window(), QPoint(0, 0)), viewport()->size());
    } else {
        kept_place_.reset();
    }
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::RenamePaths(const QString& from, const QString& to)
{
    const VfsPath before = current_path_;
    for (VfsNode& page : pages_) {
        page.path = RenamedPath(page.path, from, to);
    }
    wanted_ = RenamedPath(wanted_, from, to);
    current_path_ = RenamedPath(current_path_, from, to);
    // Its pages renamed as they show: those being read or kept by the paths
    // before, all read again by the new ones, as F5 does (code review).
    if (current_path_ != before && isVisible()) {
        Reload();
    }
}

void ReadingPanel::Reload()
{
    reported_.clear();
    error_heights_.clear();
    loader_.Cancel();
    cache_->Clear();
    loaded_.clear();
    asked_.clear();
    bands_.clear();
    UpdateErrorViews();
    UpdateView();
}

void ReadingPanel::contextMenuEvent(QContextMenuEvent* event)
{
    // The right button doing an action (M26): the menu with Shift only.
    if (event->reason() == QContextMenuEvent::Mouse && !right_button_opens_menu_ &&
        !event->modifiers().testFlag(Qt::ShiftModifier)) {
        event->accept();
        return;
    }
    // From the keyboard (the menu key, Shift+F10): in the middle of the view.
    emit ContextMenuRequested(event->reason() == QContextMenuEvent::Keyboard
                                  ? viewport()->mapToGlobal(viewport()->rect().center())
                                  : event->globalPos());
    event->accept();
}

void ReadingPanel::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton) {
        // Pressed, as the side buttons (M26).
        emit MouseActionRequested(MouseInput::MiddleClick);
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QAbstractScrollArea::mousePressEvent(event);
        return;
    }
    clicked_on_ = false;  // a press of its own, not the second of a double click
    // Held where it is: the current page is there (M23: still the page a
    // jump glided to). The pages springing back are back at once, and so are
    // those of a pull let go where the panel did not see it, nowhere gone
    // (code review, M27-02), and of a key held (its key let go after this
    // does nothing).
    const bool gliding = IsGliding();
    StopScrolling();
    key_pull_ = {};
    if (spring_start_ >= 0 || past_ != 0) {
        past_ = 0;
        spring_start_ = -1;
        pull_timer_.stop();
        UpdatePullView();
    }
    if (gliding) {
        UpdateView();
    }
    pressed_ = true;
    dragging_ = false;
    press_position_ = event->globalPosition();
    drag_y_ = press_position_.y();
    drag_rest_ = 0;
    drag_x_ = press_position_.x();
    drag_rest_x_ = 0;
    mouse_position_ = event->position();
    UpdateHover();
    pressed_block_ = hovered_;  // a click once let go on it again
    event->accept();
}

void ReadingPanel::mouseMoveEvent(QMouseEvent* event)
{
    mouse_position_ = event->position();
    if (pressed_ && !event->buttons().testFlag(Qt::LeftButton)) {
        // Let go where the panel did not see it (a menu or a dialog came up
        // while it was held): the mouse only moves over it now; no click,
        // and a pull springs back, not on (code review, M27-02).
        pressed_ = false;
        dragging_ = false;
        pressed_block_ = EndBlock::None;
        if (past_ != 0) {
            SpringBack(GetPullShown());
            UpdatePullView();
        }
    }
    if (!pressed_) {
        UpdateHover();
        QAbstractScrollArea::mouseMoveEvent(event);
        return;
    }
    // Moved as far as the system says, a drag: the column follows the mouse
    // from where it was pressed.
    const QPointF position = event->globalPosition();
    if (!dragging_ &&
        (position - press_position_).manhattanLength() >= QApplication::startDragDistance()) {
        dragging_ = true;  // not a click
        pressed_block_ = EndBlock::None;
        UpdateHover();
    }
    if (dragging_) {
        // By as much as it moved since: the pages above may change their size
        // meanwhile, and the view stays on what it shows.
        const double moved = (drag_y_ - position.y()) * GetRatio() + drag_rest_;
        const qint64 step = std::llround(moved);
        drag_rest_ = moved - static_cast<double>(step);
        drag_y_ = position.y();
        // Across too, when wider than the view (M14-01).
        const double across = (drag_x_ - position.x()) * GetRatio() + drag_rest_x_;
        const qint64 step_x = std::llround(across);
        drag_rest_x_ = across - static_cast<double>(step_x);
        drag_x_ = position.x();
        if (step_x != 0 && layout_.GetMaxScrollX() > 0) {
            scroll_x_ = layout_.ClampScrollX(scroll_x_ + step_x);
            if (step == 0) {
                UpdateView();
            }
        }
        if (step != 0) {
            DragBy(step);
        }
    }
    event->accept();
}

void ReadingPanel::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::RightButton && !right_button_opens_menu_ &&
        !event->modifiers().testFlag(Qt::ShiftModifier)) {
        // When the menu would come on Windows (M26).
        emit MouseActionRequested(MouseInput::RightClick);
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton || !pressed_) {
        QAbstractScrollArea::mouseReleaseEvent(event);
        return;
    }
    // Where it is: no inertia (docs/milestones/M14-reading-mode.md, 捲動);
    // pulled on past an end, full, on; else back.
    pressed_ = false;
    dragging_ = false;
    LetGoOfThePull();
    // Pressed and let go on a block that goes on, not dragged: a click on it
    // (M27-02).
    mouse_position_ = event->position();
    UpdateHover();
    const EndBlock pressed = std::exchange(pressed_block_, EndBlock::None);
    if (pressed != EndBlock::None && pressed == hovered_) {
        clicked_on_ = true;  // its second press, not a double click
        GoOn(pressed == EndBlock::Start ? -1 : 1);
    }
    event->accept();
}

void ReadingPanel::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton) {
        mousePressEvent(event);  // the second of two quick presses
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QAbstractScrollArea::mouseDoubleClickEvent(event);
        return;
    }
    event->accept();
    if (key_pull_.direction != 0) {
        CancelKeyPull();  // the second press, as the first (code review, M27-11)
    }
    // After a click on a block that went on (M27-02, the owner): not a
    // double click (full screen by default), nor a press.
    if (std::exchange(clicked_on_, false)) {
        return;
    }
    emit MouseActionRequested(MouseInput::DoubleClick);
}

void ReadingPanel::keyReleaseEvent(QKeyEvent* event)
{
    // Not the system's repeat of a key held: some send a release before
    // each repeated press (X11, Wayland), marked repeated as it is. The
    // physical key: Qt's may be another with the modifiers let go first.
    if (key_pull_.direction != 0 && !event->isAutoRepeat() &&
        IsTheKeyPulling(event->key(), event->nativeScanCode())) {
        LetGoOfTheKeyPull();
        event->accept();
        return;
    }
    QAbstractScrollArea::keyReleaseEvent(event);
}

void ReadingPanel::focusOutEvent(QFocusEvent* event)
{
    if (key_pull_.direction != 0) {
        CancelKeyPull();  // let go where the panel does not see it: back, not on
    }
    if (pressed_) {
        // The mouse let go where the panel does not see it (a dialog came
        // up while it was held), as mouseMoveEvent() takes it: no click,
        // a pull springs back; the keys at the end not waiting for the
        // mouse (code review, M27-11: until it moved over the pages).
        pressed_ = false;
        dragging_ = false;
        pressed_block_ = EndBlock::None;
        if (past_ != 0) {
            SpringBack(GetPullShown());
            UpdatePullView();
        }
        UpdateHover();
    }
    QAbstractScrollArea::focusOutEvent(event);
}

bool ReadingPanel::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::Leave) {
        mouse_position_.reset();
        UpdateHover();
    }
    return QAbstractScrollArea::viewportEvent(event);
}

bool ReadingPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Enter && qobject_cast<PageErrorView*>(watched) != nullptr) {
        mouse_position_.reset();
        UpdateHover();
    }
    return QAbstractScrollArea::eventFilter(watched, event);
}

void ReadingPanel::wheelEvent(QWheelEvent* event)
{
    event->accept();
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        // A step for each step of the wheel; a touchpad's small steps add up
        // to one. Away from the user (a positive delta) is wider.
        zoom_delta_ += event->angleDelta().y();
        const int steps = zoom_delta_ / QWheelEvent::DefaultDeltasPerStep;
        zoom_delta_ -= steps * QWheelEvent::DefaultDeltasPerStep;
        for (int i = 0; i < std::abs(steps); ++i) {
            if (steps > 0) {
                ZoomIn();
            } else {
                ZoomOut();
            }
        }
        return;
    }
    // Across (M14-01): a wheel, a touchpad across, or the wheel with Shift
    // when the pages are wider than the view (else down, as without it);
    // at once, by the steps of the wheel.
    QPoint angle = event->angleDelta();
    QPoint pixels = event->pixelDelta();
    if (event->modifiers().testFlag(Qt::ShiftModifier) && angle.x() == 0 && pixels.x() == 0 &&
        layout_.GetMaxScrollX() > 0) {
        angle = QPoint(angle.y(), 0);
        pixels = QPoint(pixels.y(), 0);
    }
    if (angle.x() != 0 || pixels.x() != 0) {
        constexpr double kDeltasPerStep = QWheelEvent::DefaultDeltasPerStep;
        const qint64 across =
            pixels.x() != 0 ? std::llround(pixels.x() * GetRatio())
                            : std::llround(static_cast<double>(angle.x()) *
                                           static_cast<double>(GetWheelStep()) / kDeltasPerStep);
        if (layout_.GetMaxScrollX() > 0) {
            scroll_x_ = layout_.ClampScrollX(scroll_x_ - across);
            UpdateView();
        }
        if (angle.y() == 0 && pixels.y() == 0) {
            return;
        }
    }
    // A touchpad that scrolls by itself (macOS, Wayland), its gesture's
    // events with a phase: its pixels, at once. A wheel's pixels (Wayland
    // gives them too, M19) go by its steps below, as on Windows. Either
    // stops at the ends (M27-02: not on past them).
    if (!pixels.isNull() && (event->phase() != Qt::NoScrollPhase || angle.y() == 0)) {
        if (pixels.y() != 0) {
            SetScroll(scroll_ - std::llround(pixels.y() * GetRatio()));
        }
        return;
    }
    // Towards the user (a negative delta) is down; a touchpad's small steps
    // scroll a part of a step, what is left of a pixel carried on to the
    // next: rounded each by itself, those under half a pixel scrolled
    // nothing (RD-08, M31.5).
    if (const int delta = angle.y(); delta != 0) {
        constexpr double kDeltasPerStep = QWheelEvent::DefaultDeltasPerStep;
        const double up =
            static_cast<double>(delta) * static_cast<double>(GetWheelStep()) / kDeltasPerStep +
            wheel_carry_;
        const qint64 moved = std::llround(up);
        wheel_carry_ = up - static_cast<double>(moved);
        ScrollBy(-moved);
    }
}

void ReadingPanel::paintEvent(QPaintEvent* event)
{
    QPainter painter(viewport());
    const PageColors colors = GetPageColors();
    painter.fillRect(event->rect(), colors.background);
    if (scroll_ != last_painted_scroll_) {
        // Drawn having moved: a frame of the scrolling, for the debug overlay
        // while it is shown (code review: not kept without end meanwhile).
        last_painted_scroll_ = scroll_;
        if (overlay_visible_) {
            frame_times_.append(frame_clock_.elapsed());
            DropOldFrames();
        }
    }
    painter.translate(GetViewRect().topLeft());
    // The pages in what is drawn again only: a frame of an animation is its
    // page's rectangle (code review: every page in view was drawn).
    const QRectF exposed = QRectF(event->rect()).translated(-GetViewRect().topLeft());
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        const QRectF rect = GetPageRect(page);
        if (rect.intersects(exposed)) {
            DrawPage(painter, page, rect, colors);
        }
    }
    if (!pages_.isEmpty()) {
        // The text of the block pulled fading out before the layer comes
        // over it (M27-10).
        const qreal width = GetViewRect().width();
        const double faded = PullMeter::GetFade(pull_shown_.progress);
        DrawEndBlock(painter, GetStartRect(), GetStartText(width), hovered_ == EndBlock::Start,
                     pull_shown_.direction < 0 ? 1.0 - faded : 1.0, colors);
        DrawEndBlock(painter, GetEndRect(), GetEndText(width), hovered_ == EndBlock::End,
                     pull_shown_.direction > 0 ? 1.0 - faded : 1.0, colors);
    }
    DrawPull(painter, colors);
}

void ReadingPanel::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    UpdateLayoutOptions();
    UpdateView();
}

bool ReadingPanel::event(QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        // Before a shortcut goes, from the focus up to here, not taken (the
        // shortcut goes on): whether the system repeats its key, a key held,
        // and which key, the one let go (keyReleaseEvent()), which the
        // actions do not tell (M27-06). For that key only: not once it is
        // done with (code review: an action triggered without a key after
        // it, a mouse button's, is no key held). A key towards an end only
        // (scrolling, or turning the pages: M27-15): not another key just
        // before such an action, handled in the same turn of the event loop
        // (code review, M27-11).
        const auto* key = static_cast<const QKeyEvent*>(event);
        const bool towards = IsKeyTowardsAnEnd(*key);
        key_repeated_ = towards && key->isAutoRepeat();
        override_key_ = towards ? key->key() : 0;
        override_scan_ = towards ? key->nativeScanCode() : 0;
        QMetaObject::invokeMethod(
            this,
            [this] {
                key_repeated_ = false;
                override_key_ = 0;
                override_scan_ = 0;
            },
            Qt::QueuedConnection);
    }
    if (event->type() == QEvent::WindowDeactivate && key_pull_.direction != 0) {
        // Its window left (Qt tells the children too, the focus in one or
        // not): its key let go where the panel does not see it. Back, at
        // once (code review, M27-11).
        CancelKeyPull();
    }
    if (event->type() == QEvent::DevicePixelRatioChange) {
        error_heights_.clear();
        UpdateLayoutOptions();  // as PreviewPanel does (code review)
        UpdateView();
    }
    return QAbstractScrollArea::event(event);
}

void ReadingPanel::changeEvent(QEvent* event)
{
    QAbstractScrollArea::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        error_heights_.clear();
        UpdateLayoutOptions();
        UpdateView();
    }
}

void ReadingPanel::scrollContentsBy(int /*dx*/, int /*dy*/)
{
    // No scroll bars: nothing scrolls the viewport but the panel.
}

void ReadingPanel::OnLocationChanged()
{
    StopScrolling();
    // The pages go, and the pull with them (the folder pulled to, M27), a
    // key's too (its key let go after this does nothing).
    past_ = 0;
    spring_start_ = -1;
    pull_timer_.stop();
    pull_shown_ = {};
    key_pull_ = {};
    CloseAnimation();  // its page still listed: its frames kept with it
    pages_.clear();
    loaded_.clear();
    asked_.clear();
    bands_.clear();
    UpdateErrorViews();
    reported_.clear();  // the errors of the location left are cleared too
    next_folder_.reset();
    previous_folder_.reset();
    jumped_ = -1;
    jumped_to_bottom_ = false;
    loader_.Cancel();
    scanner_.Stop();
    layout_.SetPages({});
    scroll_ = 0;
    SetMiddleAcross(0.5);
    current_path_ = VfsPath();
    if (current_ != -1) {
        current_ = -1;
        emit CurrentPageChanged();
    }
    UpdateHover();  // no blocks without pages
    viewport()->update();
}

void ReadingPanel::OnItemsReady()
{
    // Listed again with the same pages, as they were (a folder of the folder
    // tree moved into or out of the folder shown, docs/milestones/
    // M28.5-left-bar.md, M28.5-19, code review), none of them gone to or
    // waited for: the view as it is, its pages not read again nor its
    // animation started over. F5 reads them again itself (Reload()). The
    // folders beside may be others: looked up again, as below.
    const QList<VfsNode> images = navigator_.GetImages();
    const auto same = [](const VfsNode& a, const VfsNode& b) {
        return a.path == b.path && a.size == b.size && a.modified == b.modified;
    };
    if (!opening_folder_ && wanted_.host.isEmpty() && !pages_.isEmpty() &&
        std::equal(images.cbegin(), images.cend(), pages_.cbegin(), pages_.cend(), same)) {
        if (active_) {
            LookUpNextFolder();
        }
        return;
    }
    StopScrolling();
    // The pages may have moved (refreshed, a page deleted): opened again
    // once laid out (UpdateView()).
    CloseAnimation();
    // A folder gone to, listed: at its first page, or its last (M27-01).
    // While it is still being found, the folder listed is the one shown
    // (refreshed, or sorted again).
    const bool arrived = opening_folder_ && !navigator_.IsFindingFolder();
    bool at_last_page = false;
    if (arrived) {
        opening_folder_ = false;
        at_last_page = std::exchange(opening_at_last_page_, false);
    }
    // The page at the top of the view, to stay there in the new list.
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    const VfsPath anchor_path =
        anchor.page >= 0 && anchor.page < GetPageCount() ? pages_.at(anchor.page).path : VfsPath();
    // The page jumped to, while the view is there: its place may change.
    // The last page's bottom gone to (M27-13): there in the new list too.
    const int jumped = IsAtJump() ? jumped_ : -1;
    const bool at_last_page_bottom = jumped >= 0 && jumped_to_bottom_;
    const VfsPath jumped_path = jumped >= 0 ? pages_.at(jumped).path : VfsPath();
    pages_ = navigator_.GetImages();
    error_heights_.clear();  // the files may be others
    loaded_.clear();         // their places may have changed
    asked_.clear();
    bands_.clear();
    UpdateErrorViews();
    if (!active_) {
        UpdateLayout();
        return;
    }
    // The page asked for before the location was listed: there now. Not in
    // the listing (gone meanwhile): from where the view is, no longer waited
    // for (code review).
    const int last = static_cast<int>(pages_.size()) - 1;
    const int wanted = arrived ? (at_last_page ? std::max(last, 0) : 0) : IndexOf(wanted_);
    wanted_ = VfsPath();
    if (pages_.isEmpty()) {
        UpdateLayout();
        UpdateView();
        emit NoPages();
        return;
    }
    LookUpNextFolder();
    const int near = wanted >= 0 ? wanted : std::max(IndexOf(anchor_path), 0);
    scanner_.Scan(pages_, near, /*animated_too=*/false);
    UpdateLayout();
    if (wanted >= 0) {
        if (arrived && at_last_page) {
            GoToTheLastPageBottom();  // M27-13: its bottom, not its top
        } else {
            GoToPage(wanted);
        }
        if (arrived) {
            emit NoticeShown(navigator_.GetLocation().GetName());
        }
        return;
    }
    if (at_last_page_bottom) {
        // Listed again (F5) while at the last page's bottom: at the bottom of
        // the last page listed, still the current one (code review, M27-13:
        // the page at the middle of the view became the current one).
        GoToTheLastPageBottom();
        return;
    }
    if (const int index = IndexOf(anchor_path); index >= 0) {
        // Above its page, a part of what is there: of the block before the
        // first page, of the page's height in the gap above another. Listed
        // first now, or no longer: the page's top (code review, M27-02).
        const bool other_above = (anchor.page == 0) != (index == 0);
        scroll_ = layout_.GetScrollOf(
            {.page = index,
             .fraction = other_above ? std::max(anchor.fraction, 0.0) : anchor.fraction});
    }
    // While the view is at its top, the page jumped to stays the current
    // page where it is listed now; deleted, the page now in its place.
    jumped_ = -1;
    jumped_to_bottom_ = false;
    if (jumped >= 0) {
        const int index = IndexOf(jumped_path);
        const int page = index >= 0 ? index : jumped;
        if (page < GetPageCount() && layout_.ClampScroll(layout_.GetPageTop(page)) == scroll_) {
            jumped_ = page;
            jumped_scroll_ = scroll_;
        }
    }
    UpdateView();
}

void ReadingPanel::OnShapesRead()
{
    UpdateLayout();
    UpdateView();
}

void ReadingPanel::OnPageLoaded(int page, const LoadedPage& loaded)
{
    if (page < 0 || page >= GetPageCount() || pages_.at(page).path != loaded.path) {
        return;  // of another listing
    }
    // Asked for at another width (a step narrower and back at once), it may
    // arrive once the page as wide as the column is there: that one stays
    // (M23: drawn enlarged from this one until scrolled).
    if (const auto have = loaded_.constFind(page); have != loaded_.cend() &&
                                                   have->path == loaded.path && IsUsable(*have) &&
                                                   !IsUsable(loaded)) {
        return;
    }
    const QSize before = GetKnownSize(page);
    if (!loaded.error) {
        emit PageRead(loaded.path);  // a thumbnail that failed, made again (M29-13)
    }
    cache_->Insert(ImageCache::KeyFor(pages_.at(page)), loaded);
    UpdateAnimationRoom();  // a page kept arrived: the frames' room is less
    loaded_.insert(page, loaded);
    if (const auto asked = asked_.find(page); asked != asked_.end()) {
        asked->arrived = true;  // as asked for last: the loader drops the others
    }
    from_cache_.remove(page);  // read for the view
    if ((!loaded.size.isEmpty() && loaded.size != before) || loaded.error ||
        layout_.IsBlock(page)) {
        // Its size as decoded, or its error's block, or its size in place of
        // the block of an error that passed (M23: its size, as read from its
        // header, was known): the view stays where it is.
        UpdateLayout();
        UpdateView();
        return;
    }
    ScaleBandsAround();  // enlarged in bands: those near the view
    UpdateErrorViews();
    viewport()->update();
    CheckLoading();
    UpdateAnimation();
}

void ReadingPanel::OnBandScaled(int page, int band, QSize size, const QImage& image)
{
    const auto it = bands_.find(page);
    if (it == bands_.end() || it->size != size || image.isNull()) {
        return;  // shown at another size since, or drawn from the image
    }
    it->images.insert(band, image);
    viewport()->update();
}

void ReadingPanel::OnSiblingFound(int step, const SiblingResult& result)
{
    if (!active_ || at_last_page_ != AtLastPage::NextFolder) {
        return;
    }
    if (step > 0) {
        next_folder_ = result;
        navigator_.FindSibling(-1);  // then the one before (one search at a time)
    } else {
        previous_folder_ = result;
    }
    UpdateHover();  // its block goes on now, or not
    viewport()->update();
}

void ReadingPanel::FoldersChanged(const QStringList& folders)
{
    const std::optional<VfsPath> folder = navigator_.GetLocation().GetParent();
    if (!folder || !folder->inner.isEmpty()) {
        return;  // inside an archive, which is not changed
    }
    for (const QString& changed : folders) {
        if (IsSameLocation(VfsPath{changed, QString()}, *folder)) {
            LookUpNextFolder();
            UpdateHover();
            viewport()->update();
            return;
        }
    }
}

void ReadingPanel::OnFolderNotFound(int step)
{
    if (!opening_folder_) {
        return;  // the preview mode's search
    }
    opening_folder_ = false;
    // Gone meanwhile (RD-04, M31.5): the block says so, as found now.
    (step > 0 ? next_folder_ : previous_folder_) = navigator_.GetFolderNotFound();
    viewport()->update();
    CheckLoading();
    UpdateHover();  // the blocks go on again
    emit NoticeShown(SiblingNotFoundText(step, navigator_.GetFolderNotFound()));
}

void ReadingPanel::OnFolderSearchCanceled()
{
    if (!opening_folder_) {
        return;  // the preview mode's search, or ended already
    }
    opening_folder_ = false;
    CheckLoading();
    UpdateHover();
}

bool ReadingPanel::CanGoOn(int direction) const
{
    // docs/milestones/M27-display-and-switching.md, 設計重點 7 (M27-02): not
    // while going to a folder already, nor staying at the last page, nor
    // with no folder there (known, or not yet); before the first page, with
    // the next folder only.
    if (!active_ || pages_.isEmpty() || opening_folder_) {
        return false;
    }
    if (direction < 0) {
        return at_last_page_ == AtLastPage::NextFolder && previous_folder_ &&
               previous_folder_->folder;
    }
    switch (at_last_page_) {
        case AtLastPage::NextFolder:
            return next_folder_ && next_folder_->folder;
        case AtLastPage::FirstPage:
            return true;
        case AtLastPage::Stay:
            break;
    }
    return false;
}

void ReadingPanel::GoOn(int direction)
{
    if (!CanGoOn(direction)) {
        return;
    }
    if (direction < 0) {
        GoToFolder(-1, previous_folder_page_ == PreviousFolderPage::LastPage);
    } else if (at_last_page_ == AtLastPage::FirstPage) {
        GoToPage(0);
        emit NoticeShown(tr("Back to the first page"));
    } else {
        GoToFolder(1);
    }
}

bool ReadingPanel::IsAtTheEnd() const
{
    return IsAtAnEnd(1);
}

bool ReadingPanel::IsAtAnEnd(int direction) const
{
    const qint64 target = GetScrollTarget();
    return direction > 0 ? target >= layout_.GetMaxScroll() : target <= layout_.GetMinScroll();
}

void ReadingPanel::ScrollKey(int direction, qint64 step)
{
    KeyTowards(direction, [this, direction, step] { ScrollBy(direction * step); });
}

void ReadingPanel::KeyTowards(int direction, const std::function<void()>& move)
{
    // The key taken, whether repeated, and which (M27-11: held, not pressed
    // twice as in M27-06). The key pulling (or held there, not pulling
    // yet), pressed again: the pull goes on by itself, marked repeated or
    // not (Windows: a press after a modifier let go, Shift+Space becoming
    // Space; code review); pressed anew, it was let go first. Any other
    // press, back.
    const bool repeated = std::exchange(key_repeated_, false);
    const int key = std::exchange(override_key_, 0);
    const quint32 scan = std::exchange(override_scan_, 0);
    if (key_pull_.direction != 0) {
        if (key != 0 && IsTheKeyPulling(key, scan)) {
            return;
        }
        CancelKeyPull();
    }
    if (!active_ || pages_.isEmpty()) {
        move();
        return;
    }
    const bool moved = !IsAtAnEnd(direction);
    if (moved) {
        move();
        if (!IsAtAnEnd(direction)) {
            return;  // not there yet
        }
    }
    if (!CanGoOn(direction) || pressed_) {
        return;  // going nowhere (the block says why), or the pages held by the mouse
    }
    if (key == 0) {
        if (!moved) {
            TellHowToGoOn(direction);
        }
        return;
    }
    if (repeated && !moved) {
        // Held on after its pull was broken off (the mouse, another key,
        // the focus gone): nothing until let go and pressed again (code
        // review, M27-11; 實作時的決定 69: a press starts it, not a repeat).
        return;
    }
    // Pressed there, or moved there by a press or a key held all along:
    // held there kKeyHoldMs from when the view is there, it pulls (M27-16,
    // the owner); let go before, pressed there, how to go on said, moved
    // there, a move only (實作時的決定 56).
    StartKeyPull(direction, key, scan, moved);
}

bool ReadingPanel::IsTheKeyPulling(int key, quint32 scan) const
{
    return key_pull_.scan != 0 && scan != 0 ? scan == key_pull_.scan : key == key_pull_.key;
}

bool ReadingPanel::IsKeyTowardsAnEnd(const QKeyEvent& key) const
{
    // As the shortcuts take it: the keypad's arrows as the others. The
    // keys scrolling, and turning the pages (M27-15).
    const QKeySequence pressed = KeyboardShortcutManager::Normalized(QKeySequence(
        QKeyCombination(key.modifiers() & ~Qt::KeypadModifier, static_cast<Qt::Key>(key.key()))));
    for (const KeyAction action :
         {KeyAction::ScrollDown, KeyAction::ScrollUp, KeyAction::PageDown, KeyAction::PageUp,
          KeyAction::NextImage, KeyAction::PreviousImage}) {
        const QAction* towards = GetAction(action);
        if (towards == nullptr) {
            continue;
        }
        for (const QKeySequence& shortcut : towards->shortcuts()) {
            if (KeyboardShortcutManager::Normalized(shortcut) == pressed) {
                return true;
            }
        }
    }
    return false;
}

void ReadingPanel::TellHowToGoOn(int direction)
{
    // At an end, how to go on (M27-02, the owner: a notice at the bottom
    // right): the key scrolling there held (M27-11, the owner: 長按; pressed
    // twice in M27-06, the owner: that key only). Without one, the key of
    // going on, or its block; its block too going to the previous folder's
    // last page: its key goes to the first (M27-01; 實作時的決定 62, the
    // owner: B). None going nowhere (the block says why).
    if (!CanGoOn(direction)) {
        return;
    }
    const QString& held = direction > 0 ? go_on_keys_.scroll_down : go_on_keys_.scroll_up;
    QString notice;
    if (direction < 0) {
        if (!held.isEmpty()) {
            notice = tr("Hold %1 to go to the previous folder").arg(held);
        } else if (go_on_keys_.previous_folder.isEmpty() ||
                   previous_folder_page_ == PreviousFolderPage::LastPage) {
            notice = tr("Click the block at the start to go to the previous folder");
        } else {
            notice = tr("Press %1 to go to the previous folder").arg(go_on_keys_.previous_folder);
        }
    } else if (at_last_page_ == AtLastPage::FirstPage) {
        if (!held.isEmpty()) {
            notice = tr("Hold %1 to go back to the first page").arg(held);
        } else if (go_on_keys_.first_page.isEmpty()) {
            notice = tr("Click the block at the end to go back to the first page");
        } else {
            notice = tr("Press %1 to go back to the first page").arg(go_on_keys_.first_page);
        }
    } else if (!held.isEmpty()) {
        notice = tr("Hold %1 to go to the next folder").arg(held);
    } else if (go_on_keys_.next_folder.isEmpty()) {
        notice = tr("Click the block at the end to go to the next folder");
    } else {
        notice = tr("Press %1 to go to the next folder").arg(go_on_keys_.next_folder);
    }
    emit NoticeShown(notice);
}

void ReadingPanel::DragBy(qint64 step)
{
    // Where the drag would put the view (the pull too): on past an end that
    // goes on, the pages pulled, the view there; else within the column, at
    // an end stopping there (M27-02).
    const qint64 wanted = scroll_ + past_ + step;
    const qint64 max = layout_.GetMaxScroll();
    const qint64 min = layout_.GetMinScroll();
    qint64 past = 0;
    if (wanted > max && CanGoOn(1)) {
        past = wanted - max;
    } else if (wanted < min && CanGoOn(-1)) {
        past = wanted - min;
    }
    if (past_ != 0 && past == 0 && (wanted > max || wanted < min)) {
        // Still past an end that goes on no longer (F5 looking for the next
        // folder again, Alt+Down going there): back from where it was, as
        // let go (code review, M27-02).
        SpringBack(GetPullShown());
    }
    past_ = past;  // first: the view moves where it goes with it
    SetScroll(wanted - past);
    UpdatePullView();
}

void ReadingPanel::LetGoOfThePull()
{
    if (past_ == 0) {
        UpdateHover();
        return;
    }
    // Full: on at once, what the pull shows gone without springing back (M27,
    // 實作時的決定 36); else back from where it was, over a moment.
    const int direction = past_ > 0 ? 1 : -1;
    const bool full =
        PullMeter::IsFull(static_cast<double>(past_), static_cast<double>(GetViewHeight()));
    const PullShown shown = GetPullShown();
    past_ = 0;
    if (full && CanGoOn(direction)) {
        spring_start_ = -1;
        UpdatePullView();
        UpdateHover();
        GoOn(direction);
        return;
    }
    SpringBack(shown);
    UpdatePullView();
    UpdateHover();
}

void ReadingPanel::StartKeyPull(int direction, int key, quint32 scan, bool moved)
{
    key_pull_ = {.direction = direction, .key = key, .scan = scan, .moved = moved};
    if (!pull_timer_.isActive()) {
        pull_timer_.start();
    }
    UpdateKeyPull();
}

void ReadingPanel::UpdateKeyPull()
{
    const int direction = key_pull_.direction;
    if (!IsAtAnEnd(direction) || !CanGoOn(direction)) {
        CancelKeyPull();  // moved from the end (another key, the wheel), or going nowhere now
        return;
    }
    // Its key let go where the panel may not see it: its window left (the
    // focus in a child of the panel, as a page's error text, does not go
    // out of the panel), a menu up, the focus elsewhere, a mouse button
    // held (the bookmarks' drag takes the keys let go). Back, not on (code
    // review, M27-11: it stayed pulled, and a press after it went on).
    const QWidget* focus = QApplication::focusWidget();
    if (!isActiveWindow() || QApplication::activePopupWidget() != nullptr ||
        (focus != this && !isAncestorOf(focus)) ||
        QGuiApplication::mouseButtons() != Qt::NoButton) {
        CancelKeyPull();
        return;
    }
    if (key_pull_.start < 0) {
        if (IsGliding()) {
            return;  // on its way there (smooth scrolling): held from once there
        }
        // A pull of a key let go springing back: on from what is shown, at
        // once. Else held there kKeyHoldMs first, nothing shown (M27-16,
        // the owner: a press there no pull).
        const PullShown shown = GetPullShown();
        const bool springing =
            spring_of_a_key_ && shown.direction == direction && shown.progress > 0;
        if (springing) {
            key_pull_.start =
                Now() - std::llround(shown.progress * static_cast<double>(kKeyPullFullMs));
        } else {
            if (key_pull_.held_from < 0) {
                key_pull_.held_from = Now();
            }
            if (Now() - key_pull_.held_from < kKeyHoldMs) {
                return;
            }
            // As far as held past it (the timer's step late at most).
            key_pull_.start = key_pull_.held_from + kKeyHoldMs;
        }
        spring_start_ = -1;
    }
    const double done = std::clamp(
        static_cast<double>(Now() - key_pull_.start) / static_cast<double>(kKeyPullFullMs), 0.0,
        1.0);
    const double full = static_cast<double>(GetViewHeight()) * PullMeter::kFullRatio;
    past_ = direction * static_cast<qint64>(std::ceil(done * full));
    UpdatePullView();
}

void ReadingPanel::LetGoOfTheKeyPull()
{
    // As a drag let go (full, on; else back), as far as it was shown; and
    // before full, how to go on said: pressed at the end (let go before it
    // pulled, said only: M27-16), or once it pulled (moved there, let go
    // before, a move only).
    const KeyPull pull = std::exchange(key_pull_, {});
    const bool pulled = pull.start >= 0;
    const bool full = past_ != 0 && PullMeter::IsFull(static_cast<double>(past_),
                                                      static_cast<double>(GetViewHeight()));
    LetGoOfThePull();
    spring_of_a_key_ = pulled && !full;  // springing back: pressed again, on from there
    if (!full && (!pull.moved || pulled)) {
        TellHowToGoOn(pull.direction);
    }
}

void ReadingPanel::CancelKeyPull()
{
    // Back from what its pull shows. Held there, not pulling yet (M27-16):
    // what is shown (a spring back) goes on as it was (code review: it
    // started over).
    if (std::exchange(key_pull_, {}).start < 0) {
        return;
    }
    SpringBack(GetPullShown());
    UpdatePullView();
}

ReadingPanel::EndBlock ReadingPanel::GetBlockAt(const QPointF& pos) const
{
    if (pages_.isEmpty()) {
        return EndBlock::None;
    }
    const QPointF in_view = pos - QPointF(GetViewRect().topLeft());
    const QRectF shown = GetShownRect();
    if (!shown.contains(in_view)) {
        return EndBlock::None;  // where the bars float over the view
    }
    if (IsIn(GetStartRect(), in_view)) {
        return EndBlock::Start;
    }
    return IsIn(GetEndRect(), in_view) ? EndBlock::End : EndBlock::None;
}

void ReadingPanel::UpdateHover()
{
    // Lit while the mouse is over it and it goes on; not while dragged.
    EndBlock hovered = EndBlock::None;
    if (mouse_position_ && !dragging_) {
        const EndBlock block = GetBlockAt(*mouse_position_);
        if (block != EndBlock::None && CanGoOn(block == EndBlock::Start ? -1 : 1)) {
            hovered = block;
        }
    }
    if (hovered != hovered_) {
        hovered_ = hovered;
        viewport()->update();
    }
    UpdateCursor();
}

void ReadingPanel::GoToFolder(int step, bool at_last_page)
{
    if (!active_ || opening_folder_) {
        return;  // on the way to a folder already: no second search
    }
    const bool finding = step > 0 ? navigator_.GoToNextSibling() : navigator_.GoToPreviousSibling();
    if (finding) {
        opening_folder_ = true;  // at its first page once listed: OnItemsReady()
        opening_at_last_page_ = at_last_page;
        CheckLoading();  // waited for (the window's loading indicator)
        UpdateHover();   // nothing goes on meanwhile
    }
}

qint64 ReadingPanel::Now() const
{
    return clock_for_testing_ ? clock_for_testing_() : pull_clock_.elapsed();
}

ReadingPanel::PullShown ReadingPanel::GetPullShown() const
{
    if (past_ != 0) {
        return {.direction = past_ > 0 ? 1 : -1,
                .progress = PullMeter::GetProgress(static_cast<double>(past_),
                                                   static_cast<double>(GetViewHeight()))};
    }
    if (spring_start_ < 0) {
        return {};
    }
    // Fast at first, slower as it gets there.
    const double done = std::clamp(
        static_cast<double>(Now() - spring_start_) / static_cast<double>(kSpringBackAnimationMs),
        0.0, 1.0);
    const double left = std::pow(1.0 - done, 3);
    if (left <= 0) {
        return {};
    }
    return {.direction = spring_from_.direction, .progress = spring_from_.progress * left};
}

void ReadingPanel::SpringBack(const PullShown& from)
{
    past_ = 0;
    spring_of_a_key_ = false;  // LetGoOfTheKeyPull() says so after
    spring_from_ = from;
    spring_start_ = from.progress > 0 ? Now() : -1;
    if (spring_start_ >= 0 && !pull_timer_.isActive()) {
        pull_timer_.start();
    }
}

void ReadingPanel::OnPullTick()
{
    if (key_pull_.direction != 0) {
        UpdateKeyPull();  // a step of a key's pull
        if (key_pull_.direction != 0) {
            if (key_pull_.start < 0) {
                // Not pulling yet (on its way there, held there not long
                // enough): a spring back goes on meanwhile (M27-16).
                UpdatePullView();
            }
            return;  // the timer on for it
        }
        // Broken off: on as any spring back.
    }
    if (spring_start_ >= 0 && Now() - spring_start_ < kSpringBackAnimationMs) {
        UpdatePullView();  // a step of it
        return;
    }
    spring_start_ = -1;  // back
    pull_timer_.stop();
    UpdatePullView();
}

void ReadingPanel::UpdatePullView()
{
    const PullShown shown = GetPullShown();
    if (shown.direction == pull_shown_.direction && shown.progress == pull_shown_.progress) {
        return;  // a move that pulled nothing
    }
    pull_shown_ = shown;
    viewport()->update();
}

void ReadingPanel::LookUpNextFolder()
{
    next_folder_.reset();
    previous_folder_.reset();
    if (active_ && at_last_page_ == AtLastPage::NextFolder) {
        navigator_.FindSibling(1);
    }
}

void ReadingPanel::UpdateWidthActions()
{
    if (width_actions_ == nullptr) {
        return;
    }
    // The widths in the order of the actions (see SetShortcuts()), after the
    // original size's.
    QList<int> widths{0};
    widths.append(QList<int>(std::cbegin(kMenuWidthsWider), std::cend(kMenuWidthsWider)));
    widths.append(ReadingLayout::kFitWidthPercent);
    widths.append(QList<int>(std::cbegin(kMenuWidths), std::cend(kMenuWidths)));
    const QList<QAction*> actions = width_actions_->actions();
    QAction* checked = nullptr;
    for (qsizetype i = 0; i < widths.size() && i < actions.size(); ++i) {
        if (original_size_ ? widths.at(i) == 0 : width_percent_ == widths.at(i)) {
            checked = actions.at(i);
        }
    }
    if (checked != nullptr) {
        checked->setChecked(true);
    } else if (QAction* current = width_actions_->checkedAction()) {
        current->setChecked(false);  // a width between them
    }
}

void ReadingPanel::DropOldFrames() const
{
    const qint64 now = frame_clock_.elapsed();
    while (!frame_times_.isEmpty() && frame_times_.first() <= now - kFrameWindowMs) {
        frame_times_.removeFirst();
    }
}

void ReadingPanel::UpdateDebugOverlay()
{
    if (!overlay_visible_) {
        return;
    }
    overlay_->SetReadingInfo(GetDebugInfo());
    // In the top left corner, as far from its edges as the notices' text is
    // from theirs (as in the preview mode); over the error placeholders.
    const int margin = QFontMetrics(font()).height() / 2;
    overlay_->move(GetViewRect().topLeft() + QPoint(margin, margin));
    overlay_->raise();
}

void ReadingPanel::CheckLoading()
{
    const bool loading = IsLoading();
    if (loading == loading_) {
        return;
    }
    loading_ = loading;
    emit LoadingChanged();
    if (!loading) {
        emit PagesShown();
    }
}

void ReadingPanel::SetAnimationAutoplay(bool autoplay)
{
    player_->SetAutoplay(autoplay);
    UpdateAnimationActions();
}

void ReadingPanel::SetAnimationLoop(bool loop)
{
    player_->SetLoop(loop);
    UpdateAnimationActions();
}

void ReadingPanel::SetAnimationSpeed(double speed)
{
    player_->SetSpeed(speed);
    UpdateAnimationActions();
    emit AnimationChanged();  // the speed shown
}

void ReadingPanel::ToggleAnimation()
{
    step_awaited_ = false;  // playing: no frame is said
    if (IsAnimated()) {
        player_->TogglePlay();
    }
}

void ReadingPanel::NextAnimationFrame()
{
    StepAnimation(true);
}

void ReadingPanel::PreviousAnimationFrame()
{
    StepAnimation(false);
}

void ReadingPanel::StepAnimation(bool forward)
{
    if (!IsAnimated() || player_->GetFrameCount() <= 1) {
        return;
    }
    step_awaited_ = true;  // said once shown (it may be decoded first)
    if (forward) {
        player_->NextFrame();
    } else {
        player_->PreviousFrame();
    }
}

void ReadingPanel::ChangeAnimationSpeed(int steps)
{
    ChooseAnimationSpeed(StepAnimationSpeed(player_->GetSpeed(), steps));
}

void ReadingPanel::ChooseAnimationSpeed(double speed)
{
    SetAnimationSpeed(speed);
    emit NoticeShown(tr("Playback speed: %1").arg(AnimationSpeedText(player_->GetSpeed())));
    emit AnimationSettingsChanged();
}

int ReadingPanel::GetAnimationFrameOf(const VfsPath& path) const
{
    return IsAnimated() && player_->GetPath() == path ? player_->GetFrameIndex() : 0;
}

void ReadingPanel::UpdateAnimationActions()
{
    QAction* toggle = GetAction(KeyAction::ToggleAnimation);
    if (toggle == nullptr) {
        return;  // no keys yet (SetShortcuts())
    }
    const bool animated = IsAnimated();
    // The toolbar buttons' tooltips: their names with their keys, as in
    // "Pause (P)" (docs/milestones/M12-animation.md, 介面).
    const auto set_tool_tip = [](QAction* action, const QString& name) {
        const QString key = action->shortcut().toString(QKeySequence::NativeText);
        action->setToolTip(key.isEmpty() ? name
                                         : tr("%1 (%2)", "a button and its key").arg(name, key));
    };
    const bool playing = player_->IsPlaying();
    toggle->setText(playing ? tr("P&ause") : tr("Pl&ay"));
    toggle->setIcon(ThemedIcon(playing ? QStringLiteral("pause") : QStringLiteral("play")));
    set_tool_tip(toggle, playing ? tr("Pause") : tr("Play"));
    toggle->setEnabled(animated);
    GetAction(KeyAction::NextFrame)->setEnabled(animated);
    GetAction(KeyAction::PreviousFrame)->setEnabled(animated);
    // At the ends of the speeds: no faster, no slower.
    const double speed = player_->GetSpeed();
    GetAction(KeyAction::SpeedUpAnimation)->setEnabled(speed < kAnimationSpeeds.back());
    GetAction(KeyAction::SlowDownAnimation)->setEnabled(speed > kAnimationSpeeds.front());
    GetAction(KeyAction::ResetAnimationSpeed)->setEnabled(!qFuzzyCompare(speed, 1.0));
    QAction* autoplay = GetAction(KeyAction::ToggleAnimationAutoplay);
    QAction* loop = GetAction(KeyAction::ToggleAnimationLoop);
    autoplay->setChecked(player_->GetAutoplay());
    loop->setChecked(player_->GetLoop());
    set_tool_tip(autoplay, tr("Autoplay"));
    set_tool_tip(loop, tr("Loop"));
}

void ReadingPanel::SetAnimationFramesAtOnce(int count)
{
    player_->SetFramesAtOnce(count);
}

void ReadingPanel::SetAnimationStopWhenTooSlow(bool stop)
{
    player_->SetStopWhenTooSlow(stop);
}

int ReadingPanel::ChooseAnimationPage() const
{
    if (!active_ || pages_.isEmpty()) {
        return -1;
    }
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    if (first < 0) {
        return -1;
    }
    const auto animated = [this](int page) {
        const auto it = loaded_.constFind(page);
        return it != loaded_.cend() && !it->error && it->image && it->image->frame_count >= 2;
    };
    const int middle_page = layout_.GetCurrentPage(scroll_);
    if (middle_page >= first && middle_page <= last && animated(middle_page)) {
        return middle_page;
    }
    // Not changed by scrolling a little: the one playing, while in view.
    if (animation_page_ >= first && animation_page_ <= last && animated(animation_page_)) {
        return animation_page_;
    }
    const qint64 middle = scroll_ + GetViewHeight() / 2;
    int nearest = -1;
    qint64 nearest_distance = 0;
    for (int page = first; page <= last; ++page) {
        if (!animated(page)) {
            continue;
        }
        const qint64 top = layout_.GetPageTop(page);
        const qint64 bottom = top + layout_.GetPageHeight(page);
        const qint64 distance = middle < top ? top - middle : std::max<qint64>(middle - bottom, 0);
        if (nearest < 0 || distance < nearest_distance) {
            nearest = page;
            nearest_distance = distance;
        }
    }
    return nearest;
}

void ReadingPanel::UpdateAnimation()
{
    const int page = ChooseAnimationPage();
    if (page == animation_page_) {
        if (page >= 0 && !(player_->GetTarget() == GetFrameTarget(page))) {
            retarget_delay_.start();  // shown at another size: once it rests
        }
        return;
    }
    CloseAnimation();
    if (page < 0) {
        return;
    }
    const LoadedPage& loaded = *loaded_.constFind(page);
    player_->SetMemoryLimit(GetAnimationRoom());  // first: it decides how frames are kept
    animation_page_ = page;
    // Its frames kept, when made for its size here; those made for another
    // (the preview mode's) are left for it (code review).
    const ImageCache::Key key = ImageCache::KeyFor(pages_.at(page));
    const FrameTarget target = GetFrameTarget(page);
    std::optional<KeptFrames> kept = cache_->TakeFrames(key);
    if (kept && !(kept->target == target)) {
        cache_->SetFrames(key, std::move(*kept));
        kept.reset();
    }
    player_->Open(loaded.path, loaded.image->frame_count, loaded.size, target, std::move(kept),
                  loaded.image->file);
    if (sight_->IsOutOfSight() && player_->IsPlaying()) {
        // Opened out of sight (minimized): it plays once the window is back.
        paused_out_of_sight_ = true;
        player_->Pause();
    }
    UpdateAnimationActions();
    emit AnimationChanged();
}

void ReadingPanel::CloseAnimation()
{
    if (animation_page_ < 0) {
        return;
    }
    const int page = animation_page_;
    animation_page_ = -1;
    paused_out_of_sight_ = false;
    step_awaited_ = false;
    retarget_delay_.stop();
    std::optional<KeptFrames> kept = player_->Close();
    if (kept && page < GetPageCount()) {
        cache_->SetFrames(ImageCache::KeyFor(pages_.at(page)), std::move(*kept));
    }
    cache_->SetReserved(0);
    viewport()->update();  // its first frame again
    UpdateAnimationActions();
    emit AnimationChanged();
}

FrameTarget ReadingPanel::GetFrameTarget(int page) const
{
    FrameTarget target;
    const auto it = loaded_.constFind(page);
    if (it == loaded_.cend()) {
        return target;
    }
    const QSize size(layout_.GetPageWidth(page), static_cast<int>(layout_.GetPageHeight(page)));
    const bool shrinking = size.width() < it->size.width();
    // Enlarged beforehand only when all of the page is in view, as in the
    // preview mode: else each frame would be made as large as the whole page
    // (code review).
    const bool fits = size.width() <= qRound(GetViewRect().width() * GetRatio()) &&
                      size.height() <= GetViewHeight();
    const bool enlarging = size.width() > it->size.width() && fits &&
                           Resampler::EnlargesBeforehand(GetInterpolation());
    if ((shrinking || enlarging) && !size.isEmpty()) {
        target.size = size;
        target.interpolation = Resampler::Resolve(GetInterpolation(), shrinking);
        target.device_pixel_ratio = GetRatio();
    }
    return target;
}

qint64 ReadingPanel::GetAnimationRoom() const
{
    // The pages kept not loaded yet, as large as the animation's page in the
    // cache: their loading keeps what is drawn (as PreviewPanel does, M12-02).
    qint64 page = 0;
    if (animation_page_ >= 0) {
        if (const LoadedPage* cached =
                cache_->Peek(ImageCache::KeyFor(pages_.at(animation_page_)))) {
            page = ImageCache::EstimateOf(*cached);  // not with the animation's own file
        }
    }
    const qint64 room =
        cache_->GetMaxBytes() - cache_->GetKeptBytes() - cache_->GetKeptMissing() * page;
    // Memory low: decoded while it plays (M19).
    return cache_->IsLowMemory() ? 0 : std::max<qint64>(room, 0);
}

void ReadingPanel::UpdateAnimationRoom()
{
    if (IsAnimated()) {
        player_->SetMemoryLimit(GetAnimationRoom());
    }
}

void ReadingPanel::OnAnimationFrameChanged()
{
    if (animation_page_ >= 0) {
        const QRectF rect = GetPageRect(animation_page_).translated(GetViewRect().topLeft());
        viewport()->update(rect.toAlignedRect());
    }
    if (step_awaited_) {
        step_awaited_ = false;
        emit NoticeShown(
            tr("Frame: %1 / %2").arg(player_->GetFrameIndex() + 1).arg(player_->GetFrameCount()));
    }
    emit AnimationChanged();
}

void ReadingPanel::OnAnimationTooSlow(double needed_per_second, double decoded_per_second)
{
    // As in the preview mode (docs/milestones/M12-animation.md, 解碼跟不上時).
    const QString needed = QString::number(needed_per_second, 'f', 0);
    const QString decoded = QString::number(decoded_per_second, 'f', 0);
    const QAction* play = GetAction(KeyAction::ToggleAnimation);  // its key, if any
    const QString key =
        play != nullptr ? play->shortcut().toString(QKeySequence::NativeText) : QString();
    emit NoticeShown(key.isEmpty()
                         ? tr("Decoding cannot keep up with this animation (%1 frames a second "
                              "needed, about %2 decoded), so it does not play by itself.")
                               .arg(needed, decoded)
                         : tr("Decoding cannot keep up with this animation (%1 frames a second "
                              "needed, about %2 decoded), so it does not play by itself. Press "
                              "%3 to play it.")
                               .arg(needed, decoded, key));
}

void ReadingPanel::OnSightChanged()
{
    if (sight_->IsOutOfSight()) {
        if (player_->IsPlaying()) {
            paused_out_of_sight_ = true;
            player_->Pause();  // nothing decoded meanwhile either
        }
    } else if (paused_out_of_sight_) {
        paused_out_of_sight_ = false;
        player_->Play();
    }
}

void ReadingPanel::OnScrollTick()
{
    const double elapsed = static_cast<double>(scroll_clock_.nsecsElapsed()) / 1e6;
    scroll_clock_.start();
    const qint64 rest = target_ - scroll_;
    if (rest != 0) {
        qint64 step =
            std::llround(static_cast<double>(rest) * (1.0 - std::exp(-elapsed / kGlideMs)));
        if (step == 0) {
            step = rest > 0 ? 1 : -1;  // the last pixels, one at a time
        }
        scroll_ += step;
    }
    if (scroll_ == target_) {
        StopScrolling();
    }
    UpdateView();
    if (key_pull_.direction != 0 && key_pull_.start < 0 && !IsGliding()) {
        UpdateKeyPull();  // there: a key held there from now
    }
}

int ReadingPanel::IndexOf(const VfsPath& path) const
{
    if (path.host.isEmpty()) {
        return -1;
    }
    // On Windows, a path typed by the user may differ in case from the one
    // listed: the same file.
    for (int i = 0; i < GetPageCount(); ++i) {
        if (IsSameLocation(pages_.at(i).path, path)) {
            return i;
        }
    }
    return -1;
}

bool ReadingPanel::ScrollTo(qint64 target)
{
    target = layout_.ClampScroll(target);
    if (target == GetScrollTarget()) {
        return false;  // there, or going there
    }
    if (!smooth_scrolling_) {
        SetScroll(target);
        return true;
    }
    if (target != scroll_) {
        scrolling_down_ = target > scroll_;
    }
    const qint64 far = kGlideViews * GetViewHeight();
    scroll_ = std::clamp(scroll_, target - far, target + far);
    target_ = target;
    if (!scroll_timer_.isActive()) {
        scroll_clock_.start();
        scroll_timer_.start();
    }
    UpdateView();
    return true;
}

bool ReadingPanel::ScrollBy(qint64 distance)
{
    return ScrollTo(GetScrollTarget() + distance);
}

void ReadingPanel::JumpTo(int page, qint64 scroll)
{
    if (page < 0 || page >= GetPageCount()) {
        ScrollTo(scroll);  // no pages
        return;
    }
    jumped_ = page;
    jumped_to_bottom_ = false;
    jumped_scroll_ = layout_.ClampScroll(scroll);
    if (!ScrollTo(jumped_scroll_)) {
        UpdateView();  // there, or on its way, already: the current page now
    }
}

bool ReadingPanel::IsAtJump() const
{
    return jumped_ >= 0 && jumped_ < GetPageCount() && GetScrollTarget() == jumped_scroll_;
}

void ReadingPanel::StopScrolling()
{
    scroll_timer_.stop();
}

qint64 ReadingPanel::GetScrollStep() const
{
    return std::max<qint64>(std::llround(kMinScrollStep * GetRatio()), GetViewHeight() / 10);
}

qint64 ReadingPanel::GetScreenStep() const
{
    return std::max<qint64>(
        1, std::llround(static_cast<double>(GetViewHeight()) * (1.0 - kScreenOverlap)));
}

qint64 ReadingPanel::GetWheelStep() const
{
    // Windows set to scroll a screen at a time (WHEEL_PAGESCROLL) gives no
    // lines above 0.
    const int lines = QApplication::wheelScrollLines();
    const qint64 screen = GetScreenStep();
    if (lines <= 0) {
        return screen;
    }
    return std::min<qint64>(std::llround(lines * kWheelLinePixels * GetRatio()), screen);
}

void ReadingPanel::UpdateCursor()
{
    QWidget* view = viewport();
    // Something to drag: the pages longer than the view, or wider, or the
    // block before the first page above them (M27-02).
    if (!dragging_ && hovered_ == EndBlock::None &&
        layout_.GetMaxScroll() <= layout_.GetMinScroll() && layout_.GetMaxScrollX() <= 0) {
        if (view->testAttribute(Qt::WA_SetCursor)) {
            view->unsetCursor();  // nothing to drag
        }
        return;
    }
    Qt::CursorShape shape = Qt::OpenHandCursor;
    if (dragging_) {
        shape = Qt::ClosedHandCursor;
    } else if (hovered_ != EndBlock::None) {
        shape = Qt::PointingHandCursor;  // clicked, it goes on
    }
    if (!view->testAttribute(Qt::WA_SetCursor) || view->cursor().shape() != shape) {
        view->setCursor(shape);
    }
}

void ReadingPanel::UpdateErrorViews()
{
    QHash<int, PageErrorView*> views;
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        const LoadedPage* loaded = GetLoadedPage(page);
        if (loaded == nullptr || !loaded->error) {
            continue;
        }
        PageErrorView* view = error_views_.take(page);
        if (view == nullptr) {
            if (spare_error_views_.isEmpty()) {
                view = new PageErrorView(viewport());
                view->SetTextColor(GetErrorTextColor());
                view->installEventFilter(this);  // the mouse onto it
            } else {
                view = spare_error_views_.takeLast();
            }
            view->SetError(*loaded->error);
        } else if (view->GetError().path != loaded->path) {
            view->SetError(*loaded->error);
        }
        // Over the whole block (M14-02): the error moves with the page.
        view->setGeometry(GetPageRect(page).translated(GetViewRect().topLeft()).toAlignedRect());
        view->show();
        views.insert(page, view);
        if (!reported_.contains(loaded->path)) {
            reported_.insert(loaded->path);
            emit PageFailed(*loaded->error);
        }
    }
    for (PageErrorView* view : std::as_const(error_views_)) {
        view->hide();  // no longer in view
        spare_error_views_.append(view);
    }
    error_views_ = std::move(views);
}

qint64 ReadingPanel::GetScrollOf(const ReadingLayout::Anchor& anchor, qint64 scroll) const
{
    return anchor.page >= 0 && anchor.page < layout_.GetPageCount() ? layout_.GetScrollOf(anchor)
                                                                    : layout_.ClampScroll(scroll);
}

void ReadingPanel::UpdateLayoutOptions()
{
    const qreal ratio = GetRatio();
    const QRect place = GetViewRect();
    const QSize view(static_cast<int>(std::floor(place.width() * ratio + kTolerance)),
                     static_cast<int>(std::floor(place.height() * ratio + kTolerance)));
    ReadingLayout::Options options;
    options.width_percent = width_percent_;
    options.original_size = original_size_;
    options.shrink_only = shrink_only_;
    options.max_width = max_width_ > 0 ? std::max(1, qRound(max_width_ * ratio)) : 0;
    options.gap = qRound(gap_ * ratio);
    options.end_height = GetEndHeight();
    options.start_height = options.end_height;  // the block before the first page (M27-02)
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    const ReadingLayout::Anchor target = layout_.GetAnchor(target_);
    const double across = GetMiddleAcross();
    const bool at_jump = IsAtJump();
    layout_.SetViewSize(view);
    layout_.SetOptions(options);
    layout_.SetBlocks(GetErrorBlocks());  // the errors at the column's width
    scroll_ = GetScrollOf(anchor, scroll_);
    target_ = GetScrollOf(target, target_);
    SetMiddleAcross(across);
    KeepJump(at_jump);
}

void ReadingPanel::UpdateLayout()
{
    QList<QSize> sizes;
    sizes.reserve(GetPageCount());
    for (int i = 0; i < GetPageCount(); ++i) {
        sizes.append(GetKnownSize(i));
    }
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    const ReadingLayout::Anchor target = layout_.GetAnchor(target_);
    const double across = GetMiddleAcross();
    const bool at_jump = IsAtJump();
    layout_.SetPages(sizes);
    layout_.SetBlocks(GetErrorBlocks());
    scroll_ = GetScrollOf(anchor, scroll_);
    target_ = GetScrollOf(target, target_);
    SetMiddleAcross(across);  // the widest may be another (original size, only shrinking)
    KeepJump(at_jump);
}

void ReadingPanel::KeepJump(bool at_jump)
{
    // End, then the pages wider: the last page went below the view, and was
    // still the current page (M23).
    if (!at_jump) {
        jumped_to_bottom_ = false;
        return;
    }
    if (jumped_to_bottom_) {
        // The previous folder at its last page, its sizes being read (the
        // last page's first, M27-01): at its bottom still (M27-13).
        const qint64 bottom = GetLastPageBottomScroll();
        if (IsGliding()) {
            target_ = bottom;
        } else {
            scroll_ = bottom;
        }
        jumped_scroll_ = bottom;
        return;
    }
    const qint64 target = GetScrollTarget();
    const auto [first, last] = layout_.GetPagesBetween(target, target + GetViewHeight());
    if (first >= 0 && jumped_ >= first && jumped_ <= last) {
        jumped_scroll_ = target;
    } else {
        jumped_ = -1;
    }
}

void ReadingPanel::UpdateScrollBars()
{
    // In the column's physical pixels: from the block before the first page
    // to the end block (6-1 B: by pixel), the view's height of it in view.
    const qint64 least = layout_.GetMinScroll();
    vertical_bar_->SetRange(static_cast<double>(layout_.GetMaxScroll() - least),
                            static_cast<double>(GetViewHeight()));
    vertical_bar_->SetValue(static_cast<double>(scroll_ - least));
    horizontal_bar_->SetRange(static_cast<double>(layout_.GetMaxScrollX()),
                              GetViewRect().width() * GetRatio());
    horizontal_bar_->SetValue(static_cast<double>(scroll_x_));
}

void ReadingPanel::UpdateView()
{
    scroll_ = layout_.ClampScroll(scroll_);
    UpdateScrollBars();
    // Pulled on past an end, the view moved from it while the pages are held
    // (a key, the wheel): they spring back. A key's pull too, its key held.
    if (past_ != 0 &&
        (past_ > 0 ? scroll_ < layout_.GetMaxScroll() : scroll_ > layout_.GetMinScroll())) {
        key_pull_ = {};
        SpringBack(pull_shown_);
    }
    pull_shown_ = GetPullShown();
    LoadPagesAround();
    ScaleBandsAround();
    UpdateErrorViews();
    UpdateHover();  // moved under the mouse
    viewport()->update();
    // Left (Clear()): no current page until one is shown again, nor told,
    // laid out again meanwhile (RD-05, M31.5: the preview mode's
    // interpolation, the settings applied).
    if (active_) {
        int current = layout_.GetCurrentPage(scroll_);
        if (IsAtJump()) {
            current = jumped_;  // there, or on its way
        } else {
            jumped_ = -1;  // moved since
            jumped_to_bottom_ = false;
        }
        // Also another page listed in its place (M23: one deleted).
        const VfsPath current_path =
            current >= 0 && current < GetPageCount() ? pages_.at(current).path : VfsPath();
        if (current != current_ || current_path != current_path_) {
            current_ = current;
            current_path_ = current_path;
            emit CurrentPageChanged();
        }
    }
    emit ViewChanged();
    CheckLoading();
    UpdateAnimation();
}

void ReadingPanel::LoadPagesAround()
{
    if (!active_ || pages_.isEmpty()) {
        return;
    }
    // The pages in view with the view at scroll, from the top; below the last
    // page (its end), as if the page at the middle were.
    const qint64 view = GetViewHeight();
    const auto pages_in_view = [this, view](qint64 scroll) {
        auto pages = layout_.GetPagesBetween(scroll, scroll + view);
        if (pages.first < 0) {
            const int page = std::max(layout_.GetCurrentPage(scroll), 0);
            pages = {page, page};
        }
        return pages;
    };
    // Those in view where the view goes, then those on the way there (in
    // view meanwhile), nearest first.
    const auto [first, last] = pages_in_view(GetScrollTarget());
    const auto [now_first, now_last] = pages_in_view(scroll_);
    QList<int> order;
    for (int page = first; page <= last; ++page) {
        order.append(page);
    }
    for (int page = first - 1; page >= now_first; --page) {
        order.append(page);
    }
    for (int page = last + 1; page <= now_last; ++page) {
        order.append(page);
    }
    const qsizetype in_view = order.size();
    // Then those around them, nearest first: more on the side it scrolls to
    // (載入與記憶體), and that side first.
    const int top = std::min(first, now_first);
    const int bottom = std::max(last, now_last);
    const int behind = (preload_pages_ + 1) / 2;
    const auto add = [this, &order](int page) {
        if (page >= 0 && page < GetPageCount()) {
            order.append(page);
        }
    };
    for (int step = 1; step <= preload_pages_; ++step) {
        add(scrolling_down_ ? bottom + step : top - step);
        if (step <= behind) {
            add(scrolling_down_ ? top - step : bottom + step);
        }
    }
    // In the original size, as large as it is: a width of 0 (M14-01).
    const int width = original_size_ ? 0 : layout_.GetColumnWidth();
    const Interpolation interpolation = loader_.GetInterpolation();
    QList<ReadingLoader::PageRequest> requests;
    QList<ImageCache::Key> kept;
    QHash<int, LoadedPage> keep;
    QHash<int, Asked> asked;
    QSet<int> from_cache;
    for (qsizetype i = 0; i < order.size(); ++i) {
        const int page = order.at(i);
        const VfsNode& node = pages_.at(page);
        const ImageCache::Key key = ImageCache::KeyFor(node);
        kept.append(key);
        const auto loaded = loaded_.constFind(page);
        const bool have = loaded != loaded_.cend() && loaded->path == node.path;
        if (have && IsUsable(*loaded)) {
            keep.insert(page, *loaded);
            if (from_cache_.contains(page)) {
                from_cache.insert(page);
            }
            continue;
        }
        if (const LoadedPage* cached = cache_->Find(key); cached != nullptr && IsUsable(*cached)) {
            keep.insert(page, *cached);
            from_cache.insert(page);
            continue;
        }
        if (have) {
            keep.insert(page, *loaded);  // drawn as it is until it arrives again
        }
        // Asked for as now before: once arrived, as it is while it stays
        // near; else on its way, asked for again (where it is in the order).
        const auto before = asked_.constFind(page);
        if (before != asked_.cend() && before->width == width &&
            before->interpolation == interpolation) {
            asked.insert(page, *before);
            if (before->arrived && have) {
                continue;
            }
        } else {
            asked.insert(page, Asked{.width = width, .interpolation = interpolation});
        }
        requests.append(ReadingLoader::PageRequest{
            .page = page, .path = node.path, .width = width, .in_view = i < in_view});
    }
    loaded_ = std::move(keep);
    asked_ = std::move(asked);
    from_cache_ = std::move(from_cache);
    cache_->SetKept(kept);
    UpdateAnimationRoom();
    loader_.LoadPages(requests);
}

void ReadingPanel::ScaleBandsAround()
{
    if (!active_) {
        return;
    }
    // Within a view above and below where the view goes; on the way there,
    // those scaled already (in view meanwhile).
    const qint64 view = GetViewHeight();
    const qint64 destination = GetScrollTarget();
    const qint64 near_top = destination - view;
    const qint64 near_bottom = destination + 2 * view;
    const qint64 way_top = std::min(scroll_, destination);
    const qint64 way_bottom = std::max(scroll_, destination) + view;
    const Interpolation interpolation = loader_.GetInterpolation();
    QList<ReadingLoader::BandRequest> requests;
    QHash<int, Bands> keep;
    const auto [first, last] = layout_.GetPagesBetween(
        std::max<qint64>(std::min(near_top, way_top), 0), std::max(near_bottom, way_bottom));
    for (int page = first; first >= 0 && page <= last; ++page) {
        const LoadedPage* loaded = GetLoadedPage(page);
        if (loaded == nullptr || !loaded->scaled.isNull() || !loaded->image ||
            loaded->image->image.isNull()) {
            continue;
        }
        const QImage& image = loaded->image->image;
        const int width = layout_.GetPageWidth(page);  // its own in the original size
        if (ReadingLoader::ScalingFor(image.width(), width, interpolation) !=
            ReadingLoader::Scaling::Bands) {
            continue;
        }
        const QSize size(width, static_cast<int>(layout_.GetPageHeight(page)));
        Bands bands = bands_.value(page);
        if (bands.size != size || bands.interpolation != interpolation) {
            bands = Bands{.size = size, .interpolation = interpolation, .images = {}};
        }
        const qint64 page_top = layout_.GetPageTop(page);
        for (int band = 0; band < ReadingLoader::GetBandCount(size); ++band) {
            const QRect rect = ReadingLoader::GetBandRect(size, band);
            const qint64 band_top = page_top + rect.top();
            const qint64 band_bottom = band_top + rect.height();
            if (band_bottom <= near_top || band_top >= near_bottom) {
                if (band_bottom <= way_top || band_top >= way_bottom) {
                    bands.images.remove(band);  // beyond: let go
                }
                continue;
            }
            if (bands.images.contains(band)) {
                continue;
            }
            requests.append(ReadingLoader::BandRequest{
                .page = page,
                .band = band,
                .image = image,
                .size = size,
                .in_view = band_bottom > destination && band_top < destination + view});
        }
        keep.insert(page, std::move(bands));
    }
    bands_ = std::move(keep);
    // In view first, as the loader takes them.
    std::stable_partition(
        requests.begin(), requests.end(),
        [](const ReadingLoader::BandRequest& request) { return request.in_view; });
    loader_.ScaleBands(requests);
}

bool ReadingPanel::IsUsable(const LoadedPage& page) const
{
    if (page.error) {
        return ImageCache::IsLasting(*page.error);
    }
    if (original_size_) {
        // As large as it is (M14-01): decoded whole, not scaled.
        return !page.IsScaledWhole() && page.image && !page.image->image.isNull() &&
               page.image->image.width() == page.size.width();
    }
    const int width = layout_.GetColumnWidth();
    if (page.IsScaledWhole()) {
        // Not turned as the preview mode may have turned it (auto-rotate,
        // M27; code review: drawn squashed and sideways).
        return page.scaled_turns == 0 && page.scaled_size.width() == width &&
               page.interpolation ==
                   Resampler::Resolve(loader_.GetInterpolation(), /*shrinking=*/true);
    }
    if (!page.image || page.image->image.isNull()) {
        return false;
    }
    // As wide as the column (decoded smaller to it, or as large), or its full
    // size narrower: drawn from it. Decoded smaller to a narrower column
    // before, it would be blurred: loaded again.
    const int image_width = page.image->image.width();
    return image_width == width || (image_width < width && image_width == page.size.width());
}

QHash<int, qint64> ReadingPanel::GetErrorBlocks() const
{
    QHash<int, qint64> blocks;
    const qreal ratio = GetRatio();
    // As wide as a block is laid out (the column's; in the original size,
    // the width that fits).
    const int width = std::max(1, static_cast<int>(layout_.GetBlockWidth() / ratio));
    const int line = QFontMetrics(font()).height();
    for (int index = 0; index < GetPageCount(); ++index) {
        const auto loaded = loaded_.constFind(index);
        const LoadedPage* page = loaded != loaded_.cend()
                                     ? &*loaded
                                     : cache_->Peek(ImageCache::KeyFor(pages_.at(index)));
        if (page == nullptr || !page->error) {
            continue;
        }
        const auto key = std::make_pair(page->error->path, width);
        auto height = error_heights_.constFind(key);
        if (height == error_heights_.cend()) {
            measure_->SetError(*page->error);
            int measured = measure_->heightForWidth(width);
            if (measured < 0) {
                measured = measure_->sizeHint().height();
            }
            height = error_heights_.insert(key, measured);
        }
        blocks.insert(index, std::llround((*height + 2 * line) * ratio));
    }
    return blocks;
}

double ReadingPanel::GetMiddleAcross() const
{
    const qint64 most = layout_.GetMaxScrollX();
    const qint64 content = layout_.GetContentWidth();
    if (most <= 0 || content <= 0) {
        return 0.5;  // no wider than the view: in its middle
    }
    const qint64 view = content - most;
    return (static_cast<double>(scroll_x_) + static_cast<double>(view) / 2.0) /
           static_cast<double>(content);
}

void ReadingPanel::SetMiddleAcross(double fraction)
{
    const qint64 most = layout_.GetMaxScrollX();
    const qint64 content = layout_.GetContentWidth();
    const qint64 view = content - most;
    scroll_x_ = most > 0
                    ? layout_.ClampScrollX(std::llround(fraction * static_cast<double>(content) -
                                                        static_cast<double>(view) / 2.0))
                    : 0;
}

QSize ReadingPanel::GetKnownSize(int index) const
{
    if (const auto loaded = loaded_.constFind(index);
        loaded != loaded_.cend() && !loaded->size.isEmpty()) {
        return loaded->size;
    }
    if (const LoadedPage* cached = cache_->Peek(ImageCache::KeyFor(pages_.at(index)));
        cached != nullptr && !cached->size.isEmpty()) {
        return cached->size;
    }
    const QList<PageShape>& shapes = scanner_.GetShapes();
    return shapes.size() == pages_.size() ? shapes.at(index).size : QSize();
}

qreal ReadingPanel::GetRatio() const
{
    return viewport()->devicePixelRatioF();
}

qint64 ReadingPanel::GetViewHeight() const
{
    return static_cast<qint64>(std::floor(GetViewRect().height() * GetRatio() + kTolerance));
}

QRect ReadingPanel::GetViewRect() const
{
    if (!kept_place_) {
        return viewport()->rect();
    }
    return kept_place_->translated(-viewport()->mapTo(window(), QPoint(0, 0)));
}

QRectF ReadingPanel::GetShownRect() const
{
    const QRect view = GetViewRect();
    return QRectF(viewport()->rect().translated(-view.topLeft()))
        .intersected(QRectF(QPointF(0, 0), QSizeF(view.size())));
}

QRectF ReadingPanel::GetPageRect(int index) const
{
    const qreal ratio = GetRatio();
    return QRectF((layout_.GetContentLeft(scroll_x_) + layout_.GetPageLeft(index)) / ratio,
                  static_cast<qreal>(layout_.GetPageTop(index) - scroll_) / ratio,
                  layout_.GetPageWidth(index) / ratio,
                  static_cast<qreal>(layout_.GetPageHeight(index)) / ratio);
}

void ReadingPanel::DrawPage(QPainter& painter, int index, const QRectF& rect,
                            const PageColors& colors) const
{
    const auto it = loaded_.constFind(index);
    if (it == loaded_.cend()) {
        DrawBlock(painter, index, rect, colors);
        return;
    }
    const LoadedPage& page = *it;
    if (page.error) {
        // Its error placeholder over it says why.
        painter.fillRect(rect, colors.block);
        return;
    }
    if (index == animation_page_) {
        if (const PreparedFrame* frame = player_->GetShownFrame(); frame != nullptr) {
            DrawFrame(painter, *frame, rect);
            return;
        }
    }
    const qreal ratio = GetRatio();
    if (!page.scaled.isNull()) {
        if (page.scaled_size ==
            QSize(qRound(rect.width() * ratio), qRound(rect.height() * ratio))) {
            DrawUnscaled(painter, rect.topLeft(), page.scaled);  // 1:1
        } else {
            // Scaled for another width: stretched until it arrives again.
            painter.save();
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(rect, page.scaled);
            painter.restore();
        }
        return;
    }
    if (page.image && !page.image->image.isNull()) {
        DrawImage(painter, index, page.image->image, rect);
        return;
    }
    DrawBlock(painter, index, rect, colors);
}

void ReadingPanel::DrawFrame(QPainter& painter, const PreparedFrame& frame,
                             const QRectF& rect) const
{
    const qreal ratio = GetRatio();
    if (frame.image.size() == QSize(qRound(rect.width() * ratio), qRound(rect.height() * ratio))) {
        DrawUnscaled(painter, rect.topLeft(), frame.image);  // made for it: 1:1
        return;
    }
    // As decoded, or made for another width until the next frame: smoothly,
    // but by nearest neighbour as blocks of pixels.
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform,
                          GetInterpolation() != Interpolation::NearestNeighbor);
    painter.drawImage(rect, frame.image);
    painter.restore();
}

void ReadingPanel::DrawUnscaled(QPainter& painter, const QPointF& at, const QImage& image) const
{
    // As with the image's device pixel ratio set to the view's, without the
    // copy of the whole image that setting it makes when it differs (code
    // review: at 125 % and 150 %, on every paint).
    painter.drawImage(QRectF(at, QSizeF(image.size()) / GetRatio()), image);
}

void ReadingPanel::DrawImage(QPainter& painter, int index, const QImage& image,
                             const QRectF& rect) const
{
    const QRectF shown = rect.intersected(GetShownRect());
    if (shown.isEmpty()) {
        return;
    }
    const qreal ratio = GetRatio();
    const auto bands = bands_.constFind(index);
    const QSize size(qRound(rect.width() * ratio), qRound(rect.height() * ratio));
    if (bands == bands_.cend() || bands->size != size) {
        DrawPart(painter, image, rect, shown);  // enlarged as it is drawn
        return;
    }
    // The bands in view, 1:1; one not scaled yet enlarged as it is drawn.
    const int first =
        static_cast<int>((shown.top() - rect.top()) * ratio) / ReadingLoader::kBandHeight;
    const int last = static_cast<int>(std::ceil((shown.bottom() - rect.top()) * ratio) - 1) /
                     ReadingLoader::kBandHeight;
    for (int band = std::max(first, 0); band <= last; ++band) {
        const QRect part = ReadingLoader::GetBandRect(size, band);
        if (part.isEmpty()) {
            continue;
        }
        const QRectF place(rect.left(), rect.top() + part.top() / ratio, rect.width(),
                           part.height() / ratio);
        const auto scaled = bands->images.constFind(band);
        if (scaled != bands->images.cend()) {
            DrawUnscaled(painter, place.topLeft(), *scaled);
        } else {
            DrawPart(painter, image, rect, place.intersected(shown));
        }
    }
}

void ReadingPanel::DrawPart(QPainter& painter, const QImage& image, const QRectF& rect,
                            const QRectF& part) const
{
    if (part.isEmpty()) {
        return;
    }
    const qreal sx = image.width() / rect.width();
    const qreal sy = image.height() / rect.height();
    const QRectF source((part.left() - rect.left()) * sx, (part.top() - rect.top()) * sy,
                        part.width() * sx, part.height() * sy);
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform,
                          loader_.GetInterpolation() != Interpolation::NearestNeighbor);
    painter.drawImage(part, image, source);
    painter.restore();
}

int ReadingPanel::GetEndHeight() const
{
    return qRound(QFontMetricsF(font()).height() * kEndLines * GetRatio());
}

QRectF ReadingPanel::GetStartRect() const
{
    const qreal ratio = GetRatio();
    return QRectF(0, static_cast<qreal>(layout_.GetMinScroll() - scroll_) / ratio,
                  GetViewRect().width(), layout_.GetOptions().start_height / ratio);
}

QRectF ReadingPanel::GetEndRect() const
{
    const qreal ratio = GetRatio();
    return QRectF(0, static_cast<qreal>(layout_.GetEndTop() - scroll_) / ratio,
                  GetViewRect().width(), layout_.GetOptions().end_height / ratio);
}

void ReadingPanel::DrawEndBlock(QPainter& painter, const QRectF& rect, const QString& text,
                                bool lit, qreal opacity, const PageColors& colors) const
{
    if (!rect.intersects(GetShownRect())) {
        return;
    }
    painter.save();
    if (lit) {
        painter.fillRect(rect, colors.block);
    }
    if (opacity > 0) {
        painter.setOpacity(opacity);
        painter.setPen(colors.text);
        painter.drawText(rect, Qt::AlignCenter | Qt::TextWordWrap, text);
    }
    painter.restore();
}

bool ReadingPanel::PullsBackToTheTop(int direction) const
{
    return direction > 0 && at_last_page_ == AtLastPage::FirstPage;
}

ReadingPanel::PullLayout ReadingPanel::GetPullLayout(int direction) const
{
    const QFontMetricsF metrics(font());
    const qreal line = metrics.height();
    const QRectF view(QPointF(0, 0), QSizeF(GetViewRect().size()));
    const bool to_the_top = PullsBackToTheTop(direction);
    // The icon on the layer, room around it: as wide as the view at most,
    // both smaller in a narrower one (M27-10; code review, M27-09).
    qreal icon = line * kPullIconLines;
    qreal room = line * kPullRoomLines;
    const qreal aspect = to_the_top ? 1.0 : kPullBooksAspect;
    const auto layer = [&] {
        return to_the_top ? QSizeF(icon + 2 * room, icon + 2 * room)
                          : QSizeF(icon * aspect + 3 * room, icon + 2 * room);
    };
    const auto scale = [&](qreal by) {
        icon *= by;
        room *= by;
    };
    if (layer().width() > view.width()) {
        scale(view.width() / layer().width());
    }
    PullLayout pull;
    pull.gap = line / 2;
    // The text of letting go in a column a line in from each side of the
    // view, a line wide at least; with a word wider than that (a narrow
    // view, a large font, English), as wide as the word, the view at most
    // (wider, cut at its sides as the block's text; code review, M27-10).
    const QString text = GetReleaseText(direction);
    pull.text_width = std::max(view.width() - 2 * line, line);
    LineEnds ends = GetLineEnds(font(), text, pull.text_width);
    if (ends.widest > pull.text_width) {
        pull.text_width = std::max(pull.text_width, std::min(ends.widest, view.width()));
        ends = GetLineEnds(font(), text, pull.text_width);
    }
    pull.text_height = metrics
                           .boundingRect(QRectF(0, 0, pull.text_width, line),
                                         Qt::AlignHCenter | Qt::TextWordWrap, text)
                           .height();
    // Full, the layer and the text of letting go (after it, towards the
    // view's edge) in the middle of the block pulled, as far from the pages
    // as from the view's edge as seen: the text by its glyphs (the owner,
    // 2026-12-15), from its first and last baselines as drawn (a fallback
    // font's lines taller; code review). Over the pages, beyond the block,
    // when taller than it (the text on several lines); in the part of it in
    // view, at least a quarter of a line from the view's edges. With no room
    // for the text, the layer alone; with no room for that either, smaller
    // (a short view).
    const QRectF glyphs = metrics.tightBoundingRect(text);
    const qreal text_seen = direction > 0 ? pull.text_height - ends.descent + glyphs.bottom()
                                          : pull.text_height - ends.ascent - glyphs.top();
    const QRectF block = (direction > 0 ? GetEndRect() : GetStartRect()).intersected(view);
    // From the block's edge (the view's but in a folder shorter than it) to
    // the other side of the view.
    const qreal anchor = block.isEmpty() ? (direction > 0 ? view.bottom() : view.top())
                                         : (direction > 0 ? block.bottom() : block.top());
    const qreal room_in_view = direction > 0 ? anchor - view.top() : view.bottom() - anchor;
    const qreal least = line * kPullEdgeLines;
    qreal seen = layer().height() + pull.gap + text_seen;
    if (seen + 2 * least > room_in_view) {
        pull.text_height = 0;
        seen = layer().height();
        if (seen + 2 * least > room_in_view) {
            scale(std::max(room_in_view - 2 * least, 0.0) / seen);
            seen = layer().height();
        }
    }
    const qreal edge = std::min(std::max((block.height() - seen) / 2, least),
                                std::max(room_in_view - seen - least, 0.0));
    pull.icon = icon;
    pull.icon_width = icon * aspect;
    pull.layer = layer();
    pull.stop = (direction > 0 ? view.bottom() - anchor : anchor - view.top()) + edge + seen;
    return pull;
}

ReadingPanel::PullDrawn ReadingPanel::GetPullDrawn() const
{
    const int direction = pull_shown_.direction;
    if (direction == 0 || pull_shown_.progress <= 0 || pages_.isEmpty()) {
        return {};
    }
    const PullLayout pull = GetPullLayout(direction);
    if (pull.icon < 1) {
        return {};  // no room
    }
    // In from the view's edge (the bottom past the end, the top before the
    // start), quickly at first, slower on, where it stops when full.
    const QRectF view(QPointF(0, 0), QSizeF(GetViewRect().size()));
    const qreal in = PullMeter::GetEntry(pull_shown_.progress) * pull.stop;
    const qreal left = (view.width() - pull.layer.width()) / 2;
    PullDrawn drawn;
    drawn.layer = direction > 0
                      ? QRectF(QPointF(left, view.bottom() - in), pull.layer)
                      : QRectF(QPointF(left, view.top() + in - pull.layer.height()), pull.layer);
    drawn.icon = QRectF(drawn.layer.center().x() - pull.icon_width / 2,
                        drawn.layer.center().y() - pull.icon / 2, pull.icon_width, pull.icon);
    if (pull.text_height > 0 && !GetPullText().isEmpty()) {
        const qreal top = direction > 0 ? drawn.layer.bottom() + pull.gap
                                        : drawn.layer.top() - pull.gap - pull.text_height;
        drawn.text =
            QRectF((view.width() - pull.text_width) / 2, top, pull.text_width, pull.text_height);
    }
    return drawn;
}

void ReadingPanel::DrawPull(QPainter& painter, const PageColors& colors) const
{
    const PullDrawn drawn = GetPullDrawn();
    if (drawn.layer.isEmpty()) {
        return;
    }
    const int direction = pull_shown_.direction;
    painter.save();
    painter.setClipRect(QRectF(QPointF(0, 0), QSizeF(GetViewRect().size())), Qt::IntersectClip);
    const QColor layer = PullLayerColor(colors);
    DrawPullLayer(painter, drawn.layer, layer, colors.text);
    const QColor accent = palette().color(QPalette::Accent);
    if (PullsBackToTheTop(direction)) {
        DrawBackToTheTop(painter, drawn.layer, drawn.icon, pull_shown_.progress, colors.text,
                         accent, layer);
    } else {
        DrawBooks(painter, drawn.icon, pull_shown_.progress, direction > 0, colors.text, accent,
                  layer);
    }
    if (!drawn.text.isEmpty()) {
        painter.setPen(colors.text);
        painter.drawText(drawn.text, Qt::AlignHCenter | Qt::TextWordWrap, GetPullText());
    }
    painter.restore();
}

void ReadingPanel::DrawBlock(QPainter& painter, int index, const QRectF& rect,
                             const PageColors& colors) const
{
    painter.save();
    painter.fillRect(rect, colors.block);
    QColor ink = colors.text;
    ink.setAlphaF(0.5);
    painter.setPen(ink);
    QFont font = painter.font();
    if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * 1.5);
    } else if (font.pixelSize() > 0) {
        font.setPixelSize(font.pixelSize() * 3 / 2);
    }
    painter.setFont(font);
    // Within the part of the block in view, so that a tall page's number
    // shows wherever it is scrolled to.
    const QRectF shown = rect.intersected(GetShownRect());
    painter.drawText(shown, Qt::AlignCenter, QString::number(index + 1));
    painter.restore();
}

}  // namespace tsuzuku
