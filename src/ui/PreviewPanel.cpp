#include "ui/PreviewPanel.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QColor>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/AnimationSpeed.h"
#include "core/KeyboardShortcutManager.h"
#include "diagnostics/LogCategories.h"
#include "diagnostics/StartupTimeline.h"
#include "image/FormatSniffer.h"
#include "image/ImageDecoder.h"
#include "image/Resampler.h"
#include "image/ThumbnailService.h"
#include "ui/AnimationText.h"
#include "ui/ErrorText.h"
#include "ui/Icons.h"
#include "ui/InterpolationText.h"
#include "ui/OverlayScrollBar.h"
#include "ui/PageErrorView.h"
#include "ui/WindowSight.h"
#include "vfs/ContentNavigator.h"

namespace tsuzuku {

namespace {

// ↓ and ↑ scroll a tenth of the view, at least this many logical pixels.
constexpr double kMinScrollStep = 20.0;
// Space scrolls a screen but this part of it, which stays in view.
constexpr double kScreenOverlap = 0.1;
// The pages around are preloaded again once the viewport or the display mode
// has not changed for this long: not at each step of resizing the window.
constexpr int kPreloadDelayMs = 200;
// The most pages preloaded on each side (cache.preload_pages).
constexpr int kMaxPreloadPages = 10;
// The page shown is scaled again once the window's size has not changed for
// this long (M7-R1).
constexpr int kRescaleDelayMs = 100;
// The wheel quiet for this long: a swipe of a touchpad ended (M23). 0.25 s
// before M26-02: the next swipe often started sooner after the inertia of one
// ended; within a swipe, the events come at most 47 ms apart (Windows, a
// precision touchpad).
constexpr quint64 kWheelPauseMs = 100;

// The size of a page not known yet beside another (M13): upright, as A4.
constexpr QSize kAssumedPageSize(1000, 1414);

// What the pairing knows of a page loaded (with its image): its size as
// decoded, and whether it is an animation by its frames (one of one frame is
// not, whatever its header says).
PageShape ShapeOf(const LoadedPage& page)
{
    return PageShape{page.size, page.image->frame_count > 1};
}

// Whether page, kept in the cache, is as geometry shows it in slot with
// interpolation: scaled whole to the size it is shown at with it (shrunk, or
// enlarged beforehand), or whole (drawn from it, or scaled from it). A
// failure is as it is.
bool IsUsable(const LoadedPage& page, const PageGeometry& geometry, int slot,
              Interpolation interpolation)
{
    if (!page.image || !page.image->image.isNull()) {
        return true;
    }
    const PageGeometry shown = PageLoader::ShownAs(geometry, slot, page.size);
    slot = PageLoader::SlotIn(shown, slot);
    const double scale = shown.GetSlotScale(slot);
    const bool shrinking = scale < 1.0;
    const bool beforehand =
        shrinking || (scale > 1.0 && Resampler::EnlargesBeforehand(interpolation));
    return beforehand && page.IsScaledWhole() &&
           page.scaled_size == shown.GetSlotScaledSize(slot) &&
           page.scaled_turns == shown.GetRotation() &&
           page.interpolation == Resampler::Resolve(interpolation, shrinking);
}

// Draws image into target (in logical pixels, turned or mirrored as the
// painter is), smoothly as the painter says, but by nearest neighbour where
// it is drawn at its own size: exactly as it is then. Mirrored (M27),
// bilinear blended a 256th of the pixel beside into each
// (test_PreviewPanel, flip_keys_mirrorThePageAsSeenAndBack()).
void DrawImageIn(QPainter& painter, const QRectF& target, const QImage& image)
{
    constexpr double kTolerance = 1e-6;
    const qreal ratio = painter.device()->devicePixelRatio();
    const bool own_size = std::abs(target.width() * ratio - image.width()) < kTolerance &&
                          std::abs(target.height() * ratio - image.height()) < kTolerance;
    const bool smooth = painter.testRenderHint(QPainter::SmoothPixmapTransform);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, smooth && !own_size);
    painter.drawImage(target, image);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
}

// The side of the box of the clicks' cursors (M30-20), and where a click
// is in it: the middle of the arrow.
constexpr int kClickCursorSide = 32;
constexpr int kClickCursorHotX = 16;
constexpr int kClickCursorHotY = 14;

// The cursor of a click (docs/milestones/M30-startup-history.md, M30-20),
// pointing right in its box (left: mirrored) at ratio: a hollow arrow, white
// with a black edge, as the mock-ups chosen (乙); another folder, a closed
// book at its tail, a little up (甲-A, 1; the reading mode's book, M27-09);
// back to the first page, a bar at its head (丙).
QPixmap DrawClickCursor(PreviewPanel::ClickCursor kind, bool left, qreal ratio)
{
    const int side = static_cast<int>(std::ceil(kClickCursorSide * ratio));
    QPixmap pixmap(side, side);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    if (left) {
        painter.translate(kClickCursorSide, 0);
        painter.scale(-1, 1);
    }
    const QColor white(Qt::white);
    const QColor black(Qt::black);
    const bool first_page = kind == PreviewPanel::ClickCursor::FirstPage;
    // The head shorter beside the bar.
    const qreal head = first_page ? 14 : 17;
    const qreal tip = first_page ? 25 : 29;
    QPainterPath arrow;
    arrow.moveTo(3, 10);
    arrow.lineTo(head, 10);
    arrow.lineTo(head, 3);
    arrow.lineTo(tip, 14);
    arrow.lineTo(head, 25);
    arrow.lineTo(head, 18);
    arrow.lineTo(3, 18);
    arrow.closeSubpath();
    painter.setPen(QPen(black, 1.6));
    painter.setBrush(white);
    painter.drawPath(arrow);
    if (kind == PreviewPanel::ClickCursor::Folder) {
        const QRectF book(2, 14, 10, 14);
        painter.setPen(QPen(black, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(white);
        painter.drawRoundedRect(book, 1.5, 1.5);
        painter.setPen(QPen(black, 1.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const qreal spine = book.left() + book.width() * 0.26;
        painter.drawLine(QPointF(spine, book.top()), QPointF(spine, book.bottom()));
        const qreal title = book.top() + book.height() * 0.32;
        painter.drawLine(QPointF(book.left() + book.width() * 0.46, title),
                         QPointF(book.right() - book.width() * 0.2, title));
    } else if (first_page) {
        painter.setPen(QPen(black, 1.4));
        painter.setBrush(white);
        painter.drawRect(QRectF(26.5, 3, 3.5, 22));
    }
    painter.end();
    return pixmap;
}

}  // namespace

PreviewPanel::PreviewPanel(ContentNavigator& navigator, const ImageLoader& loader,
                           TaskScheduler& scheduler, QWidget* parent)
    : QAbstractScrollArea(parent),
      navigator_(navigator),
      loader_(loader, scheduler),
      cache_(std::make_shared<ImageCache>()),
      scanner_(loader, scheduler)
{
    connect(&scanner_, &PageSizeScanner::ShapesRead, this, &PreviewPanel::OnShapesRead);
    sight_ = new WindowSight(this);
    connect(sight_, &WindowSight::Changed, this, &PreviewPanel::OnSightChanged);
    setObjectName(QStringLiteral("previewPanel"));
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // paintEvent() fills it all: not filled once more before.
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    // The scroll bars drawn over the page (docs/milestones/
    // M29.5-tree-jump-redo.md, 設計重點 6): a page larger than the view, either
    // way; dragged or pressed, it scrolls there.
    vertical_bar_ = new OverlayScrollBar(Qt::Vertical, viewport(), this);
    horizontal_bar_ = new OverlayScrollBar(Qt::Horizontal, viewport(), this);
    connect(vertical_bar_, &OverlayScrollBar::ValueRequested, this, [this](double value) {
        geometry_.SetScroll(QPointF(geometry_.GetScroll().x(), value));
        OnScrolled();
    });
    connect(horizontal_bar_, &OverlayScrollBar::ValueRequested, this, [this](double value) {
        geometry_.SetScroll(QPointF(value, geometry_.GetScroll().y()));
        OnScrolled();
    });

    notice_timer_.setSingleShot(true);
    notice_timer_.setInterval(kNoticeMs);
    connect(&notice_timer_, &QTimer::timeout, this, &PreviewPanel::OnNoticeElapsed);
    preload_delay_.setSingleShot(true);
    preload_delay_.setInterval(kPreloadDelayMs);
    connect(&preload_delay_, &QTimer::timeout, this, &PreviewPanel::Preload);
    rescale_delay_.setSingleShot(true);
    rescale_delay_.setInterval(kRescaleDelayMs);
    connect(&rescale_delay_, &QTimer::timeout, this, &PreviewPanel::ScaleIfNeeded);
    interpolation_delay_.setSingleShot(true);
    interpolation_delay_.setInterval(kInterpolationPreloadDelayMs);
    connect(&interpolation_delay_, &QTimer::timeout, this, &PreviewPanel::Preload);
    connect(&loader_, &PageLoader::PageLoaded, this, &PreviewPanel::OnPageLoaded);
    connect(&loader_, &PageLoader::PagePreloaded, this, &PreviewPanel::OnPagePreloaded);
    connect(&loader_, &PageLoader::OriginalLoaded, this, &PreviewPanel::OnOriginalLoaded);
    connect(&loader_, &PageLoader::PageScaled, this, &PreviewPanel::OnPageScaled);
    connect(&loader_, &PageLoader::LoadingChanged, this, &PreviewPanel::LoadingChanged);
    connect(&navigator_, &ContentNavigator::LocationChanged, this,
            &PreviewPanel::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &PreviewPanel::OnItemsReady);
    connect(&navigator_, &ContentNavigator::FolderNotFound, this, &PreviewPanel::OnFolderNotFound);
    connect(&navigator_, &ContentNavigator::FolderSearchCanceled, this,
            &PreviewPanel::OnFolderSearchCanceled);
    // The folders beside, for the cursor at the ends of a book (M30-20).
    connect(&navigator_, &ContentNavigator::SiblingFound, this, &PreviewPanel::OnSiblingFound);
    connect(&navigator_, &ContentNavigator::ResultsBrowsingChanged, this, [this] {
        ForgetFoldersBeside();  // the results', or the folders' again
        LookUpFolderBeside();
        UpdateCursor();
    });
    // What a click does where the mouse is, as it moves (M30-20).
    viewport()->setMouseTracking(true);
    pages_ = navigator_.GetImages();
    UpdatePairing();
    error_view_ = new PageErrorView(viewport());
    error_view_->hide();
    overlay_ = new DebugOverlay(viewport());  // over the error placeholder
    overlay_->hide();
    for (auto& player : players_) {
        player = std::make_unique<AnimationPlayer>(loader, scheduler);
        connect(player.get(), &AnimationPlayer::FrameChanged, this,
                &PreviewPanel::OnAnimationFrameChanged);
        const int slot = static_cast<int>(&player - players_.data());
        connect(player.get(), &AnimationPlayer::StateChanged, this,
                [this, slot] { OnAnimationStateChanged(slot); });
        connect(player.get(), &AnimationPlayer::IndicatorChanged, this,
                &PreviewPanel::AnimationWaitingChanged);
        // Not played by itself (docs/milestones/M12-animation.md, 解碼跟不上時).
        connect(player.get(), &AnimationPlayer::TooSlowToPlay, this,
                [this, slot](double needed_per_second, double decoded_per_second) {
                    OnAnimationTooSlow(slot, needed_per_second, decoded_per_second);
                });
        // Damaged (docs/milestones/M24-core-fixes.md, M24-01): told each time
        // it is found, and listed with the errors once.
        connect(player.get(), &AnimationPlayer::Damaged, this,
                [this, slot](const LoadError& error, int frames_played) {
                    ShowNotice(AnimationDamageText(error, frames_played));
                    emit PageFailed(error);
                    OnAnimationDamaged(slot);
                });
        // The frames playing count with the pages (docs/milestones/
        // M12-animation.md, 記憶體與快取).
        connect(player.get(), &AnimationPlayer::BytesChanged, this, [this] {
            cache_->SetReserved(GetAnimationBytes());
            UpdateDebugOverlay();
        });
    }

    directions_ = new QActionGroup(this);
    const auto direction = [this](ReadingDirection reading_direction, const char* name,
                                  const QString& text) {
        auto* action = new QAction(text, directions_);
        action->setObjectName(QLatin1String(name));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this,
                [this, reading_direction] { SetReadingDirection(reading_direction); });
        return action;
    };
    right_to_left_ =
        direction(ReadingDirection::RightToLeft, "actionRightToLeft", tr("&Right to Left"));
    left_to_right_ =
        direction(ReadingDirection::LeftToRight, "actionLeftToRight", tr("Left to Ri&ght"));
    UpdateDirectionActions();
    // Chosen in the display mode's menu (docs/milestones/M27-display-and-
    // switching.md, 圖 4), as the reading direction: the settings themselves.
    rotations_ = new QActionGroup(this);
    const auto rotation = [this](AutoRotation auto_rotation, const char* name,
                                 const QString& text) {
        auto* action = new QAction(text, rotations_);
        action->setObjectName(QLatin1String(name));
        action->setCheckable(true);
        action->setData(static_cast<int>(auto_rotation));
        connect(action, &QAction::triggered, this,
                [this, auto_rotation] { SetAutoRotation(auto_rotation); });
    };
    rotation(AutoRotation::None, "actionAutoRotateNone", tr("Don't Rotat&e"));
    rotation(AutoRotation::Clockwise, "actionAutoRotateClockwise", tr("Rotate R&ight 90°"));
    rotation(AutoRotation::Counterclockwise, "actionAutoRotateCounterclockwise",
             tr("Rotate Le&ft 90°"));
    UpdateAutoRotationActions();
    shrink_only_action_ = new QAction(tr("Shrink Only, Ne&ver Enlarge"), this);
    shrink_only_action_->setObjectName(QStringLiteral("actionShrinkOnly"));
    shrink_only_action_->setCheckable(true);
    shrink_only_action_->setChecked(IsShrinkOnly());
    connect(shrink_only_action_, &QAction::triggered, this, &PreviewPanel::SetShrinkOnly);
}

void PreviewPanel::SetShortcuts(KeyboardShortcutManager& shortcuts)
{
    const auto make = [this, &shortcuts](KeyAction action, auto handler) {
        QAction* qaction = shortcuts.CreateAction(KeyContext::PreviewMode, action, this);
        addAction(qaction);
        connect(qaction, &QAction::triggered, this, handler);
        actions_[action] = qaction;
        return qaction;
    };
    // Esc, PageDown and PageUp were fixed keys before M26 (docs/milestones/
    // M7-preview-mode.md, 快速鍵). Zooming in and out and the folders with the
    // global keys, the animation with its group's (M26.5).
    make(KeyAction::LeaveMode, &PreviewPanel::LeaveRequested);
    make(KeyAction::NextImage, &PreviewPanel::NextPage);
    make(KeyAction::PreviousImage, &PreviewPanel::PreviousPage);
    // → and ← (M26.5): in no menu, which have the next and the previous page.
    make(KeyAction::TurnPageRight, [this] { TurnPageTowards(true); });
    make(KeyAction::TurnPageLeft, [this] { TurnPageTowards(false); });
    make(KeyAction::FirstImage, &PreviewPanel::FirstPage);
    make(KeyAction::LastImage, &PreviewPanel::LastPage);
    make(KeyAction::NextFolder, &PreviewPanel::NextFolder);
    make(KeyAction::PreviousFolder, &PreviewPanel::PreviousFolder);
    make(KeyAction::PageDown, &PreviewPanel::ScreenDown);
    make(KeyAction::PageUp, &PreviewPanel::ScreenUp);
    make(KeyAction::ScrollDown, &PreviewPanel::ScrollDown);
    make(KeyAction::ScrollUp, &PreviewPanel::ScrollUp);
    // Their keys hide the cursor (M30-21): a shortcut comes to the action as
    // QEvent::Shortcut, a menu's click does not.
    for (const KeyAction action :
         {KeyAction::NextImage, KeyAction::PreviousImage, KeyAction::TurnPageRight,
          KeyAction::TurnPageLeft, KeyAction::FirstImage, KeyAction::LastImage,
          KeyAction::NextFolder, KeyAction::PreviousFolder, KeyAction::PageDown, KeyAction::PageUp,
          KeyAction::ScrollDown, KeyAction::ScrollUp}) {
        QAction* qaction = actions_.at(action);
        qaction->installEventFilter(this);
        cursor_hiding_actions_.insert(qaction);
    }
    make(KeyAction::ZoomIn, &PreviewPanel::ZoomIn);
    make(KeyAction::ZoomOut, &PreviewPanel::ZoomOut);
    make(KeyAction::ZoomFit, [this] { SetDisplayMode(DisplayMode::FitWindow); });
    make(KeyAction::ZoomOriginal, [this] { SetDisplayMode(DisplayMode::OriginalSize); });
    make(KeyAction::SwitchDisplayMode, &PreviewPanel::CycleDisplayMode);
    make(KeyAction::InputZoom, &PreviewPanel::ZoomInputRequested);  // M14
    make(KeyAction::ToggleDoublePage, [this] { SetDoublePage(!double_page_); });
    make(KeyAction::ShiftPagePairing, [this] { ToggleShift(BlankSide::Before); });
    make(KeyAction::ShiftPagePairingAfter, [this] { ToggleShift(BlankSide::After); });
    make(KeyAction::ToggleFirstPageSingle, [this] {
        PairingOptions options = pairing_options_;
        options.first_page_single = !options.first_page_single;
        ChoosePairingOptions(options);
    });
    make(KeyAction::ToggleWidePageSingle, [this] {
        PairingOptions options = pairing_options_;
        options.wide_page_single = !options.wide_page_single;
        ChoosePairingOptions(options);
    });
    make(KeyAction::SwitchInterpolation, &PreviewPanel::CycleInterpolation);
    make(KeyAction::RotateClockwise, [this] { Rotate(1); });
    make(KeyAction::RotateCounterclockwise, [this] { Rotate(-1); });
    make(KeyAction::FlipHorizontally, [this] { Flip(Qt::Horizontal); });
    make(KeyAction::FlipVertically, [this] { Flip(Qt::Vertical); });
    make(KeyAction::GoToPage, &PreviewPanel::GoToPageRequested);
    // Named for the View menu (docs/milestones/M32.5-interface-structure.md,
    // 工作項目 3, R2-U118), as the reading mode's.
    make(KeyAction::ToggleControlBars, &PreviewPanel::ControlBarsToggleRequested)
        ->setText(tr("Show or Hide the &Control Bars"));
    make(KeyAction::ToggleAnimation, &PreviewPanel::ToggleAnimation);
    make(KeyAction::NextFrame, &PreviewPanel::NextAnimationFrame);
    make(KeyAction::PreviousFrame, &PreviewPanel::PreviousAnimationFrame);
    make(KeyAction::SpeedUpAnimation, [this] { ChangeAnimationSpeed(1); });
    make(KeyAction::SlowDownAnimation, [this] { ChangeAnimationSpeed(-1); });
    make(KeyAction::ResetAnimationSpeed, [this] { ChooseAnimationSpeed(1.0); });
    // The play button's tooltip has the key (the animation's group, M26.5).
    connect(
        &shortcuts, &KeyboardShortcutManager::ShortcutChanged, this,
        [this](KeyContext context, KeyAction action) {
            if (context == KeyContext::Animation && (action == KeyAction::ToggleAnimation ||
                                                     action == KeyAction::ToggleAnimationAutoplay ||
                                                     action == KeyAction::ToggleAnimationLoop)) {
                UpdateAnimationActions();
            }
        });

    // Named for the menus.
    GetAction(KeyAction::NextImage)->setText(tr("&Next Page"));
    GetAction(KeyAction::PreviousImage)->setText(tr("&Previous Page"));
    GetAction(KeyAction::FirstImage)->setText(tr("Fi&rst Page"));
    GetAction(KeyAction::LastImage)->setText(tr("&Last Page"));
    GetAction(KeyAction::GoToPage)->setText(tr("&Go to Page"));
    GetAction(KeyAction::NextFolder)->setText(tr("Next F&older"));
    GetAction(KeyAction::PreviousFolder)->setText(tr("Pre&vious Folder"));
    GetAction(KeyAction::ZoomIn)->setText(tr("Zoom &In"));
    GetAction(KeyAction::ZoomOut)->setText(tr("&Zoom Out"));
    GetAction(KeyAction::RotateClockwise)->setText(tr("Rotate Ri&ght"));
    GetAction(KeyAction::RotateCounterclockwise)->setText(tr("Rot&ate Left"));
    GetAction(KeyAction::FlipHorizontally)->setText(tr("Flip &Horizontally"));
    GetAction(KeyAction::FlipHorizontally)->setCheckable(true);
    GetAction(KeyAction::FlipVertically)->setText(tr("Flip &Vertically"));
    GetAction(KeyAction::FlipVertically)->setCheckable(true);
    UpdateFlipActions();
    GetAction(KeyAction::SwitchDisplayMode)->setText(tr("&Switch Display Mode"));
    GetAction(KeyAction::InputZoom)->setText(tr("&Type In the Scale…"));
    GetAction(KeyAction::ToggleDoublePage)->setText(tr("&Double Page"));
    GetAction(KeyAction::ToggleDoublePage)->setCheckable(true);
    GetAction(KeyAction::ShiftPagePairing)->setText(tr("Shift Pages: Blank Page &Before"));
    GetAction(KeyAction::ShiftPagePairingAfter)->setText(tr("Shift Pages: Blank Page &After"));
    GetAction(KeyAction::ToggleFirstPageSingle)->setText(tr("&Cover Alone"));
    GetAction(KeyAction::ToggleFirstPageSingle)->setCheckable(true);
    GetAction(KeyAction::ToggleWidePageSingle)->setText(tr("Wide Pages A&lone"));
    GetAction(KeyAction::ToggleWidePageSingle)->setCheckable(true);
    UpdateDoublePageActions();
    GetAction(KeyAction::SwitchInterpolation)->setText(tr("&Switch Scaling Quality"));
    GetAction(KeyAction::NextFrame)->setText(tr("&Next Frame"));
    GetAction(KeyAction::PreviousFrame)->setText(tr("P&revious Frame"));
    GetAction(KeyAction::SpeedUpAnimation)->setText(tr("&Faster"));
    GetAction(KeyAction::SlowDownAnimation)->setText(tr("S&lower"));
    GetAction(KeyAction::ResetAnimationSpeed)->setText(tr("Rese&t Speed"));
    display_modes_ = new QActionGroup(this);
    const auto mode = [this](DisplayMode display_mode, QAction* action, const QString& text) {
        action->setText(text);
        action->setCheckable(true);
        display_modes_->addAction(action);
        display_mode_actions_[display_mode] = action;
    };
    const auto without_key = [this](DisplayMode display_mode, const char* name) {
        auto* action = new QAction(this);
        action->setObjectName(QLatin1String(name));
        connect(action, &QAction::triggered, this,
                [this, display_mode] { SetDisplayMode(display_mode); });
        return action;
    };
    mode(DisplayMode::OriginalSize, GetAction(KeyAction::ZoomOriginal), tr("&Original Size"));
    mode(DisplayMode::FitWidth, without_key(DisplayMode::FitWidth, "actionFitWidth"),
         tr("Fit &Width"));
    mode(DisplayMode::FitHeight, without_key(DisplayMode::FitHeight, "actionFitHeight"),
         tr("Fit &Height"));
    mode(DisplayMode::FitWindow, GetAction(KeyAction::ZoomFit), tr("Fit Wi&ndow"));
    // Fixes the scale shown (M14); named with it by UpdateDisplayModeActions().
    custom_scale_action_ = new QAction(this);
    custom_scale_action_->setObjectName(QStringLiteral("actionCustomScale"));
    connect(custom_scale_action_, &QAction::triggered, this, &PreviewPanel::FixScale);
    mode(DisplayMode::CustomScale, custom_scale_action_, QString());
    UpdateDisplayModeActions();

    // docs/milestones/M11-interpolation.md, 圖 1: named with how fast and how
    // good each is; none has a key of its own (I goes through them).
    interpolations_ = new QActionGroup(this);
    for (const Interpolation interpolation : kInterpolations) {
        auto* action = new QAction(InterpolationMenuText(interpolation), interpolations_);
        action->setObjectName(QStringLiteral("actionInterpolation%1").arg(int(interpolation)));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this,
                [this, interpolation] { ChooseInterpolation(interpolation); });
        interpolation_actions_[interpolation] = action;
    }
    UpdateInterpolationActions();

    // docs/milestones/M12-animation.md, 圖 3.
    animation_speeds_ = new QActionGroup(this);
    for (std::size_t i = 0; i < kAnimationSpeeds.size(); ++i) {
        const double speed = kAnimationSpeeds[i];
        auto* action = new QAction(AnimationSpeedText(speed), animation_speeds_);
        action->setObjectName(QStringLiteral("actionAnimationSpeed%1").arg(i));
        action->setCheckable(true);
        action->setData(speed);
        connect(action, &QAction::triggered, this, [this, speed] { ChooseAnimationSpeed(speed); });
    }
    // With keys of their own, none unless set (M13-03); named as before, with
    // the icons of their toolbar buttons (menus have none). Chosen, a notice
    // says what they are now, as for C and W: the keys work on pages without
    // the buttons too.
    autoplay_action_ = make(KeyAction::ToggleAnimationAutoplay, [this](bool checked) {
        SetAnimationAutoplay(checked);
        ShowNotice(checked ? tr("Autoplay: on") : tr("Autoplay: off"));
        emit AnimationSettingsChanged();
    });
    autoplay_action_->setObjectName(QStringLiteral("actionAnimationAutoplay"));
    autoplay_action_->setText(tr("A&utoplay"));
    autoplay_action_->setIcon(ThemedIcon(QStringLiteral("autoplay")));
    loop_action_ = make(KeyAction::ToggleAnimationLoop, [this](bool checked) {
        SetAnimationLoop(checked);
        ShowNotice(checked ? tr("Loop: on") : tr("Loop: off"));
        emit AnimationSettingsChanged();
    });
    loop_action_->setObjectName(QStringLiteral("actionAnimationLoop"));
    loop_action_->setText(tr("L&oop"));
    loop_action_->setIcon(ThemedIcon(QStringLiteral("loop")));
    for (QAction* action : {autoplay_action_, loop_action_}) {
        action->setCheckable(true);
    }
    UpdateAnimationActions();
}

QList<QAction*> PreviewPanel::GetAnimationSpeedActions() const
{
    return animation_speeds_ != nullptr ? animation_speeds_->actions() : QList<QAction*>();
}

int PreviewPanel::GetFirstAnimationSlot() const
{
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        if (players_[slot]->IsOpen()) {
            return slot;
        }
    }
    return 0;
}

QList<const AnimationPlayer*> PreviewPanel::GetAnimations() const
{
    QList<const AnimationPlayer*> open;
    for (const auto& player : players_) {
        if (player->IsOpen()) {
            open.append(player.get());
        }
    }
    return open;
}

bool PreviewPanel::IsAnimated() const
{
    return std::any_of(players_.cbegin(), players_.cend(),
                       [](const auto& player) { return player->IsOpen(); });
}

bool PreviewPanel::IsAnimationPlaying() const
{
    return std::any_of(players_.cbegin(), players_.cend(),
                       [](const auto& player) { return player->IsPlaying(); });
}

void PreviewPanel::SetAnimationAutoplay(bool autoplay)
{
    animation_autoplay_ = autoplay;
    for (const auto& player : players_) {
        player->SetAutoplay(autoplay);
    }
    UpdateAnimationActions();
}

void PreviewPanel::SetAnimationLoop(bool loop)
{
    animation_loop_ = loop;
    // Taking turns, each plays a round; the turns go on as it says.
    for (const auto& player : players_) {
        player->SetLoop(turn_slot_ < 0 && loop);
    }
    UpdateAnimationActions();
}

void PreviewPanel::SetAnimationSpeed(double speed)
{
    for (const auto& player : players_) {
        player->SetSpeed(speed);
    }
    animation_speed_ = players_[0]->GetSpeed();  // as the player takes it
    UpdateAnimationActions();
    emit AnimationChanged();  // the speed in the status bar
}

void PreviewPanel::SetAnimationFramesAtOnce(int count)
{
    for (const auto& player : players_) {
        player->SetFramesAtOnce(count);
    }
}

void PreviewPanel::SetAnimationStopWhenTooSlow(bool stop)
{
    for (const auto& player : players_) {
        player->SetStopWhenTooSlow(stop);
    }
}

void PreviewPanel::SetAnimationDoublePage(DoublePageAnimation mode)
{
    if (mode == animation_double_page_) {
        return;
    }
    animation_double_page_ = mode;
    if (GetAnimations().size() == 2) {
        RestartAnimations();  // the two shown play as it says now
    }
}

void PreviewPanel::RestartAnimations()
{
    CloseAnimation();  // their frames kept with their pages
    std::array<std::optional<KeptFrames>, PageLoader::kSlots> kept;
    for (int slot = 0; slot < geometry_.GetSlotCount() && slot < PageLoader::kSlots; ++slot) {
        const int index = IndexOf(shown_[slot].page.path);
        if (shown_[slot].page.image && index >= 0) {
            kept[slot] = cache_->TakeFrames(ImageCache::KeyFor(pages_.at(index)));
        }
    }
    OpenAnimation(std::move(kept));
}

void PreviewPanel::OnAnimationStateChanged(int slot)
{
    UpdateAnimationActions();
    UpdateDebugOverlay();
    emit AnimationChanged();
    if (slot != turn_slot_) {
        return;
    }
    const int other = 1 - slot;
    if (!players_[slot]->CanPlay()) {
        // Its turn and nothing to play (fewer than two frames, or its file
        // could not be opened): no more turns, the other plays as one alone
        // does (docs/milestones/M24-core-fixes.md).
        turn_slot_ = -1;
        AnimationPlayer& alone = *players_[other];
        alone.SetLoop(animation_loop_);
        if (turns_by_itself_) {
            alone.PlayJudged();
        } else {
            alone.Play();
        }
        return;
    }
    if (players_[slot]->GetState() != AnimationPlayer::State::Ended) {
        return;
    }
    // Its round ended, its last frame stays: the other's turn. Both played
    // once without looping: they stop, the lower page's turn when played
    // again.
    turn_slot_ = other;
    if (other == 0 && !animation_loop_) {
        return;
    }
    AnimationPlayer& next = *players_[other];
    if (other == 1 && !second_turned_) {
        second_turned_ = true;
        if (turns_by_itself_) {
            next.PlayJudged();
            return;
        }
    }
    next.Play();
}

void PreviewPanel::OnAnimationDamaged(int slot)
{
    // Found playing, it pauses: the turns end with its state then
    // (OnAnimationStateChanged()), the other playing on.
    if (slot != turn_slot_ || players_[slot]->CanPlay() || players_[slot]->IsPlaying()) {
        return;
    }
    // No more turns: the other as it is, P and the steps for it as for one
    // alone (docs/milestones/M24-core-fixes.md).
    turn_slot_ = -1;
    players_[1 - slot]->SetLoop(animation_loop_);
}

int PreviewPanel::GetAnimationFrameOf(const VfsPath& path) const
{
    for (const auto& player : players_) {
        if (player->IsOpen() && player->GetPath() == path) {
            return player->GetFrameIndex();
        }
    }
    return 0;
}

void PreviewPanel::ToggleAnimation()
{
    say_frame_ = false;  // playing: no frame is said
    // Taking turns: the one whose turn it is, from where it is.
    if (turn_slot_ >= 0) {
        turns_by_itself_ = false;
        players_[turn_slot_]->TogglePlay();
        return;
    }
    // The double page's two together (雙頁時的動畫): paused while one plays.
    const bool pause = IsAnimationPlaying();
    for (const auto& player : players_) {
        if (pause) {
            player->Pause();
        } else {
            player->Play();
        }
    }
}

void PreviewPanel::NextAnimationFrame()
{
    StepAnimations(true);
}

void PreviewPanel::PreviousAnimationFrame()
{
    StepAnimations(false);
}

void PreviewPanel::StepAnimations(bool forward)
{
    QList<AnimationPlayer*> stepped;
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        AnimationPlayer* player = players_[slot].get();
        if (player->IsOpen() && player->GetFrameCount() > 1 &&
            (turn_slot_ < 0 || slot == turn_slot_)) {
            stepped.append(player);
        }
    }
    if (turn_slot_ >= 0) {
        turns_by_itself_ = false;
    }
    say_frame_ = false;  // not before they are all stepped
    for (AnimationPlayer* player : std::as_const(stepped)) {
        if (forward) {
            player->NextFrame();
        } else {
            player->PreviousFrame();
        }
    }
    // Said once all are shown: now, or as the last is (decoded first).
    say_frame_ = !stepped.isEmpty();
    SayFrameOnceStepped();
}

void PreviewPanel::OnAnimationTooSlow(int slot, double needed_per_second, double decoded_per_second)
{
    too_slow_[slot] = true;
    const QString needed = QString::number(needed_per_second, 'f', 0);
    const QString decoded = QString::number(decoded_per_second, 'f', 0);
    const QAction* play = GetAction(KeyAction::ToggleAnimation);  // its key, if any
    const QString key =
        play != nullptr ? play->shortcut().toString(QKeySequence::NativeText) : QString();
    const QList<const AnimationPlayer*> players = GetAnimations();
    if (players.size() < 2) {
        ShowNotice(key.isEmpty()
                       ? tr("Decoding cannot keep up with this animation (%1 frames a second "
                            "needed, about %2 decoded), so it does not play by itself.")
                             .arg(needed, decoded)
                       : tr("Decoding cannot keep up with this animation (%1 frames a second "
                            "needed, about %2 decoded), so it does not play by itself. Press %3 "
                            "to play it.")
                             .arg(needed, decoded, key));
        return;
    }
    // The double page's two (雙頁時的動畫): which page's; both said at once,
    // in place of what was said for the first.
    const QString first = QString::number(IndexOf(players.at(0)->GetPath()) + 1);
    const QString second = QString::number(IndexOf(players.at(1)->GetPath()) + 1);
    if (too_slow_[0] && too_slow_[1]) {
        ShowNotice(key.isEmpty() ? tr("Decoding cannot keep up with the animations of pages %1 "
                                      "and %2, so they do not play by themselves.")
                                       .arg(first, second)
                                 : tr("Decoding cannot keep up with the animations of pages %1 "
                                      "and %2, so they do not play by themselves. Press %3 to "
                                      "play them.")
                                       .arg(first, second, key));
        return;
    }
    // The key plays it only while the other does not play: else it pauses.
    const QString page = slot == 0 ? first : second;
    ShowNotice(key.isEmpty() || players_[1 - slot]->IsPlaying()
                   ? tr("Decoding cannot keep up with the animation of page %1 (%2 frames a "
                        "second needed, about %3 decoded), so it does not play by itself.")
                         .arg(page, needed, decoded)
                   : tr("Decoding cannot keep up with the animation of page %1 (%2 frames a "
                        "second needed, about %3 decoded), so it does not play by itself. "
                        "Press %4 to play it.")
                         .arg(page, needed, decoded, key));
}

void PreviewPanel::ChangeAnimationSpeed(int steps)
{
    ChooseAnimationSpeed(StepAnimationSpeed(animation_speed_, steps));
}

void PreviewPanel::ChooseAnimationSpeed(double speed)
{
    SetAnimationSpeed(speed);
    ShowNotice(tr("Playback speed: %1").arg(AnimationSpeedText(animation_speed_)));
    emit AnimationSettingsChanged();
}

void PreviewPanel::OnAnimationFrameChanged()
{
    viewport()->update();
    UpdateDebugOverlay();
    if (say_frame_) {
        SayFrameOnceStepped();
    }
    emit AnimationChanged();
}

void PreviewPanel::SayFrameOnceStepped()
{
    const QList<const AnimationPlayer*> players = GetAnimations();
    if (std::any_of(players.cbegin(), players.cend(),
                    [](const AnimationPlayer* player) { return player->IsStepping(); })) {
        return;  // on the way
    }
    say_frame_ = false;
    if (players.size() == 2) {
        ShowNotice(tr("Frames: %1 / %2  %3 / %4")
                       .arg(players.at(0)->GetFrameIndex() + 1)
                       .arg(players.at(0)->GetFrameCount())
                       .arg(players.at(1)->GetFrameIndex() + 1)
                       .arg(players.at(1)->GetFrameCount()));
    } else {
        const AnimationPlayer& player = GetAnimation();
        ShowNotice(
            tr("Frame: %1 / %2").arg(player.GetFrameIndex() + 1).arg(player.GetFrameCount()));
    }
}

void PreviewPanel::UpdateAnimationActions()
{
    const bool animated = IsAnimated();
    // The toolbar buttons' tooltips: their names with their keys, as in
    // "Pause (P)" (docs/milestones/M12-animation.md, 介面).
    const auto set_tool_tip = [](QAction* action, const QString& name) {
        const QString key = action->shortcut().toString(QKeySequence::NativeText);
        action->setToolTip(key.isEmpty() ? name
                                         : tr("%1 (%2)", "a button and its key").arg(name, key));
    };
    if (QAction* toggle = GetAction(KeyAction::ToggleAnimation)) {
        // What it does now.
        const bool playing = IsAnimationPlaying();
        toggle->setText(playing ? tr("P&ause") : tr("Pl&ay"));
        toggle->setIcon(ThemedIcon(playing ? QStringLiteral("pause") : QStringLiteral("play")));
        set_tool_tip(toggle, playing ? tr("Pause") : tr("Play"));
        toggle->setEnabled(animated);
        GetAction(KeyAction::NextFrame)->setEnabled(animated);
        GetAction(KeyAction::PreviousFrame)->setEnabled(animated);
        // At the ends of the speeds: no faster, no slower.
        const double speed = animation_speed_;
        GetAction(KeyAction::SpeedUpAnimation)->setEnabled(speed < kAnimationSpeeds.back());
        GetAction(KeyAction::SlowDownAnimation)->setEnabled(speed > kAnimationSpeeds.front());
        GetAction(KeyAction::ResetAnimationSpeed)->setEnabled(!qFuzzyCompare(speed, 1.0));
    }
    for (QAction* action : GetAnimationSpeedActions()) {
        action->setChecked(qFuzzyCompare(action->data().toDouble(), animation_speed_));
    }
    if (autoplay_action_ != nullptr) {
        autoplay_action_->setChecked(animation_autoplay_);
        loop_action_->setChecked(animation_loop_);
        set_tool_tip(autoplay_action_, tr("Autoplay"));  // M13-03
        set_tool_tip(loop_action_, tr("Loop"));
    }
}

QAction* PreviewPanel::GetAction(KeyAction action) const
{
    const auto it = actions_.find(action);
    return it != actions_.end() ? it->second : nullptr;
}

QList<QAction*> PreviewPanel::GetDisplayModeActions() const
{
    return display_modes_ != nullptr ? display_modes_->actions() : QList<QAction*>();
}

QList<QAction*> PreviewPanel::GetInterpolationActions() const
{
    return interpolations_ != nullptr ? interpolations_->actions() : QList<QAction*>();
}

QList<QAction*> PreviewPanel::GetReadingDirectionActions() const
{
    return directions_->actions();
}

QList<QAction*> PreviewPanel::GetAutoRotationActions() const
{
    return rotations_->actions();
}

void PreviewPanel::SetReadingDirection(ReadingDirection direction)
{
    const bool changed = direction != GetReadingDirection();
    geometry_.SetReadingDirection(direction);
    UpdateDirectionActions();
    if (changed) {
        // The pages swap sides: drawn so, the error of one over it (M23).
        OnGeometryChanged();
        emit ReadingDirectionChanged();
    }
}

void PreviewPanel::NextPage()
{
    if (index_ < 0) {
        return;  // not listed yet
    }
    if (double_page_) {
        const int spread = GetSpreadIndex();
        if (spread >= 0 && spread + 1 < spreads_.size()) {
            ShowPage(pages_.at(spreads_.at(spread + 1).first_page).path);
            return;
        }
    } else if (index_ + 1 < GetPageCount()) {
        ShowPage(pages_.at(index_ + 1).path);
        return;
    }
    switch (at_last_page_) {
        case AtLastPage::NextFolder:
            GoToFolder(1);
            break;
        case AtLastPage::FirstPage:
            FirstPage();  // nothing more when it is the only page
            ShowNotice(tr("Back to the first page"));
            break;
        case AtLastPage::Stay:
            ShowNotice(tr("This is the last page"));
            break;
    }
}

void PreviewPanel::PreviousPage()
{
    if (index_ < 0) {
        return;
    }
    const int spread = GetSpreadIndex();
    if (double_page_ ? spread > 0 : index_ > 0) {
        ShowPage(pages_.at(double_page_ ? spreads_.at(spread - 1).first_page : index_ - 1).path);
    } else if (at_last_page_ == AtLastPage::NextFolder) {
        // At its first page too (M7-03), or at its last (M27-01).
        GoToFolder(-1, previous_folder_page_ == PreviousFolderPage::LastPage);
    } else {
        ShowNotice(tr("This is the first page"));
    }
}

void PreviewPanel::TurnPageTowards(bool right)
{
    if (right == IsRightNext(arrow_key_turn_, GetReadingDirection())) {
        NextPage();
    } else {
        PreviousPage();
    }
}

void PreviewPanel::FirstPage()
{
    if (double_page_ ? GetSpreadIndex() > 0 : index_ > 0) {
        ShowPage(pages_.first().path);
    }
}

void PreviewPanel::LastPage()
{
    if (index_ < 0) {
        return;
    }
    if (double_page_) {
        if (GetSpreadIndex() + 1 < spreads_.size()) {
            ShowPage(pages_.at(spreads_.last().first_page).path);
        }
    } else if (index_ + 1 < GetPageCount()) {
        ShowPage(pages_.last().path);
    }
}

void PreviewPanel::GoToPage(int index)
{
    if (index < 0 || index >= GetPageCount() || index == index_) {
        return;
    }
    // In the double page, a page of the spread shown is shown already.
    if (double_page_ && index_ >= 0 && GetSpreadOf(index) == GetSpreadOf(index_)) {
        return;
    }
    ShowPage(pages_.at(index).path);
}

void PreviewPanel::SetDoublePage(bool double_page)
{
    if (double_page == double_page_) {
        return;
    }
    double_page_ = double_page;
    UpdatePairing();
    UpdateScanner();
    if (!path_.host.isEmpty()) {
        Load();
    }
    UpdateDoublePageActions();
    emit DoublePageChanged();
}

void PreviewPanel::SetPairingOptions(const PairingOptions& options)
{
    const bool animations = options.animation_single != pairing_options_.animation_single;
    pairing_options_ = options;
    if (animations) {
        UpdateScanner();  // whether each page is an animation is read, or not: paired
    }
    UpdatePairing();
    UpdateDoublePageActions();  // checked as they are now
    // The spread now holding the page gone to, unless it is the one shown, or
    // being loaded (code review: paired already above, it was not loaded).
    // In the single page they change nothing shown (M23: the spread kept as
    // shown is the page's place then, which sorting again changes).
    const Spread wanted = pending_.active ? pending_.spread : shown_spread_;
    if (double_page_ && index_ >= 0 && GetSpreadOf(index_) != wanted) {
        Load();
    }
}

void PreviewPanel::ChoosePairingOptions(const PairingOptions& options)
{
    const bool cover = options.first_page_single != pairing_options_.first_page_single;
    const bool wide = options.wide_page_single != pairing_options_.wide_page_single;
    SetPairingOptions(options);
    if (cover) {
        ShowNotice(options.first_page_single ? tr("Cover alone: on") : tr("Cover alone: off"));
    }
    if (wide) {
        ShowNotice(options.wide_page_single ? tr("Wide pages alone: on")
                                            : tr("Wide pages alone: off"));
    }
    emit PairingOptionsChosen();
}

bool PreviewPanel::TogglesCoverBlank(BlankSide side) const
{
    return side == BlankSide::Before && double_page_ && index_ >= 0 &&
           pairing_options_.first_page_single && GetSpreadOf(index_).first_page == 0 &&
           PairPages(shifted_names_, cover_blank_removed_) != spreads_;
}

bool PreviewPanel::CanShift(BlankSide side) const
{
    if (!double_page_ || index_ < 0) {
        return false;
    }
    if (TogglesCoverBlank(side)) {
        return true;
    }
    const int page = GetSpreadOf(index_).first_page;
    if (const auto mark = shifted_names_.constFind(pages_.at(page).name);
        mark != shifted_names_.cend() && *mark == side) {
        return true;  // taken back
    }
    // Before a page alone by the rules, the blank page would be alone, or
    // the other half of the page before it.
    if (side == BlankSide::Before &&
        PagePairing::IsAlone(page, GetKnownShape(page), pairing_options_)) {
        return false;
    }
    // Left out, the blank page would do nothing: after a page alone with no
    // page after it to pair with, or beside a blank page there already
    // (code review: it would show once that one is taken back).
    return PairPages(GetMarksToggled(side), !cover_blank_removed_) != spreads_;
}

void PreviewPanel::ToggleShift(BlankSide side)
{
    if (!CanShift(side)) {
        return;
    }
    const bool cover = TogglesCoverBlank(side);
    // Marks of another book are gone (it was left meanwhile).
    const VfsPath location = navigator_.GetLocation();
    if (!IsSameLocation(location, shifted_location_)) {
        shifted_names_.clear();
        cover_blank_removed_ = false;
        shifted_location_ = location;
    }
    const int page = GetSpreadOf(index_).first_page;
    bool removed = false;
    if (cover) {
        // The cover's blank page (M30-16).
        cover_blank_removed_ = !cover_blank_removed_;
        removed = cover_blank_removed_;
    } else {
        const auto mark = shifted_names_.constFind(pages_.at(page).name);
        removed = mark != shifted_names_.cend() && *mark == side;
        shifted_names_ = GetMarksToggled(side);
    }
    UpdatePairing();
    StartTurn();
    Load();  // the spread now holding the page gone to
    const bool before = side == BlankSide::Before;
    const QString text =
        removed ? (before ? tr("No blank page before page %1 any more")
                          : tr("No blank page after page %1 any more"))
                : (before ? tr("A blank page before page %1") : tr("A blank page after page %1"));
    ShowNotice(text.arg(page + 1));
}

int PreviewPanel::GetSpreadIndex() const
{
    return index_ < 0 ? -1 : PagePairing::FindSpread(spreads_, index_);
}

QList<int> PreviewPanel::GetSpreadPages() const
{
    // Only pages of the list (M22): the main window reads them from it.
    QList<int> pages;
    if (index_ >= 0 && index_ < GetPageCount()) {
        const Spread spread = GetSpreadOf(index_);
        for (int page = spread.first_page; page <= spread.GetLastPage() && page < GetPageCount();
             ++page) {
            pages.append(page);
        }
    }
    return pages;
}

int PreviewPanel::GetPageAt(const QPoint& pos) const
{
    const int slot = geometry_.GetSlotAt(QPointF(pos - GetViewRect().topLeft()));
    if (slot < 0 || shown_[slot].page.path.host.isEmpty()) {
        return -1;  // beside the pages, or the blank page
    }
    return IndexOf(shown_[slot].page.path);
}

void PreviewPanel::UpdateDoublePageActions()
{
    if (QAction* action = GetAction(KeyAction::ToggleDoublePage)) {
        action->setChecked(double_page_);
    }
    if (QAction* action = GetAction(KeyAction::ShiftPagePairing)) {
        action->setEnabled(CanShift(BlankSide::Before));
    }
    if (QAction* action = GetAction(KeyAction::ShiftPagePairingAfter)) {
        action->setEnabled(CanShift(BlankSide::After));
    }
    // Checked as the rules are; also in the single page, for the double.
    if (QAction* action = GetAction(KeyAction::ToggleFirstPageSingle)) {
        action->setChecked(pairing_options_.first_page_single);
    }
    if (QAction* action = GetAction(KeyAction::ToggleWidePageSingle)) {
        action->setChecked(pairing_options_.wide_page_single);
    }
}

Spread PreviewPanel::GetSpreadOf(int index) const
{
    const int spread = PagePairing::FindSpread(spreads_, index);
    return spread >= 0 ? spreads_.at(spread) : Spread{.first_page = index, .page_count = 1};
}

bool PreviewPanel::ShowsSpread(const Spread& spread) const
{
    if (spread != shown_spread_) {
        return false;
    }
    for (int slot = 0; slot < spread.GetSlotCount(); ++slot) {
        const int page = spread.GetPageAt(slot);
        const VfsPath& shown = shown_[slot].page.path;
        if (page < 0 ? !shown.host.isEmpty() : IndexOf(shown) != page) {
            return false;  // another page there (the blank page: none)
        }
    }
    return true;
}

PageShape PreviewPanel::GetKnownShape(int index) const
{
    // Loaded: its size as decoded; else as its header says, once read.
    if (const LoadedPage* page = cache_->Peek(ImageCache::KeyFor(pages_.at(index)));
        page != nullptr && page->image) {
        return ShapeOf(*page);
    }
    const QList<PageShape>& shapes = scanner_.GetShapes();
    return shapes.size() == pages_.size() ? shapes.at(index) : PageShape();
}

bool PreviewPanel::UpdatePairing()
{
    QList<Spread> spreads = PairPages(shifted_names_, !cover_blank_removed_);
    if (spreads == spreads_) {
        return false;
    }
    spreads_ = std::move(spreads);
    UpdateDoublePageActions();
    emit SpreadsChanged();
    return true;
}

QList<Spread> PreviewPanel::PairPages(const QHash<QString, BlankSide>& marks,
                                      bool cover_blank) const
{
    QList<Spread> spreads;
    if (double_page_) {
        QList<PageShape> shapes;
        QSet<int> before;
        QSet<int> after;
        shapes.reserve(GetPageCount());
        for (int i = 0; i < GetPageCount(); ++i) {
            shapes.append(GetKnownShape(i));
            if (const auto mark = marks.constFind(pages_.at(i).name); mark != marks.cend()) {
                (*mark == BlankSide::Before ? before : after).insert(i);
            }
        }
        PairingOptions options = pairing_options_;
        options.blank_before_cover = cover_blank;  // M30-16
        spreads = PagePairing::Pair(shapes, options, before, after);
    } else {
        spreads.reserve(GetPageCount());
        for (int i = 0; i < GetPageCount(); ++i) {
            spreads.append(Spread{.first_page = i, .page_count = 1});
        }
    }
    return spreads;
}

QHash<QString, PreviewPanel::BlankSide> PreviewPanel::GetMarksToggled(BlankSide side) const
{
    QHash<QString, BlankSide> marks = shifted_names_;
    const QString& name = pages_.at(GetSpreadOf(index_).first_page).name;
    if (const auto mark = marks.constFind(name); mark != marks.cend() && *mark == side) {
        marks.remove(name);
    } else {
        marks.insert(name, side);  // in place of the other side's
    }
    return marks;
}

void PreviewPanel::UpdateScanner(std::optional<int> near)
{
    if (double_page_ && !pages_.isEmpty()) {
        scanner_.Scan(pages_, near.value_or(std::max(index_, 0)),
                      pairing_options_.animation_single);
        UpdatePairing();  // with what is known already
    } else {
        scanner_.Stop();
    }
}

void PreviewPanel::OnShapesRead()
{
    UpdateDebugOverlay();  // how many sizes are known
    if (!UpdatePairing()) {
        return;
    }
    const Spread wanted = pending_.active ? pending_.spread : shown_spread_;
    if (index_ >= 0 && GetSpreadOf(index_) != wanted) {
        Load();  // the page gone to stays, in the spread now holding it
        return;
    }
    Preload();
}

void PreviewPanel::NextFolder()
{
    if (index_ >= 0) {
        GoToFolder(1);
    }
}

void PreviewPanel::PreviousFolder()
{
    if (index_ >= 0) {
        GoToFolder(-1);
    }
}

void PreviewPanel::SetDisplayMode(DisplayMode mode)
{
    const bool changed = mode != GetDisplayMode();
    geometry_.SetDisplayMode(mode);
    UpdateDisplayModeActions();
    OnGeometryChanged();
    if (changed) {
        preload_delay_.start();  // the pages around, as they are shown now
        emit DisplayModeChanged();
    }
}

void PreviewPanel::SetShrinkOnly(bool shrink_only)
{
    shrink_only_action_->setChecked(shrink_only);
    if (shrink_only == IsShrinkOnly()) {
        return;
    }
    geometry_.SetShrinkOnly(shrink_only);
    OnGeometryChanged();
    preload_delay_.start();  // the pages around, as they are shown now
    emit ShrinkOnlyChanged();
}

void PreviewPanel::SetAutoRotation(AutoRotation rotation)
{
    if (rotation == GetAutoRotation()) {
        return;
    }
    geometry_.SetAutoRotation(rotation);
    UpdateAutoRotationActions();
    OnGeometryChanged();
    preload_delay_.start();  // the pages around, as they are shown now
    emit AutoRotationChanged();
}

void PreviewPanel::SetPageBackground(const PageBackground& background)
{
    if (background == background_) {
        return;
    }
    background_ = background;
    error_view_->SetTextColor(background_.GetColor() ? GetPageColors().text : QColor());
    viewport()->update();
}

PageColors PreviewPanel::GetPageColors() const
{
    return ColorsOfPages(background_.GetColor(), palette());
}

void PreviewPanel::CycleDisplayMode()
{
    switch (GetDisplayMode()) {
        case DisplayMode::OriginalSize:
            SetDisplayMode(DisplayMode::FitWidth);
            break;
        case DisplayMode::FitWidth:
            SetDisplayMode(DisplayMode::FitHeight);
            break;
        case DisplayMode::FitHeight:
            SetDisplayMode(DisplayMode::FitWindow);
            break;
        case DisplayMode::FitWindow:
            SetDisplayMode(DisplayMode::CustomScale);
            break;
        case DisplayMode::CustomScale:
            SetDisplayMode(DisplayMode::OriginalSize);
            break;
    }
}

void PreviewPanel::SetCustomScale(int percent)
{
    const double before = geometry_.GetCustomScale();
    geometry_.SetCustomScale(percent / 100.0, GetViewportCentre());
    UpdateDisplayModeActions();
    if (GetDisplayMode() == DisplayMode::CustomScale) {
        OnGeometryChanged();
        if (geometry_.GetCustomScale() != before) {
            preload_delay_.start();  // the pages around at it (PV-05, M31.5)
        }
    }
}

int PreviewPanel::GetCustomScale() const
{
    return static_cast<int>(std::lround(geometry_.GetCustomScale() * 100));
}

void PreviewPanel::FixScale()
{
    const bool changed = GetDisplayMode() != DisplayMode::CustomScale;
    geometry_.FixScale();
    UpdateDisplayModeActions();
    OnGeometryChanged();
    if (changed) {
        preload_delay_.start();  // the pages around, at the scale fixed
        emit DisplayModeChanged();
    }
    emit CustomScaleChanged();
}

void PreviewPanel::ChooseCustomScale(int percent)
{
    SetCustomScale(percent);
    SetDisplayMode(DisplayMode::CustomScale);  // a zoom by hand ends
    emit CustomScaleChanged();
}

void PreviewPanel::SetInterpolation(Interpolation interpolation)
{
    if (interpolation == interpolation_) {
        return;
    }
    interpolation_ = interpolation;
    loader_.SetInterpolation(interpolation);
    UpdateInterpolationActions();
    // The page shown at once; drawn as it was until it is scaled again, but
    // enlarged as it is drawn (nearest neighbour, bilinear) at once.
    ScaleIfNeeded();
    viewport()->update();
    if (index_ >= 0) {
        interpolation_delay_.start();
    }
    UpdateDebugOverlay();
}

void PreviewPanel::CycleInterpolation()
{
    ChooseInterpolation(NextInterpolation(interpolation_));
}

void PreviewPanel::ChooseInterpolation(Interpolation interpolation)
{
    SetInterpolation(interpolation);
    // Which it is, when comparing them (docs/milestones/M11-interpolation.md,
    // 介面): as the menu and the settings name it (M32.5, 待確認問題 6).
    ShowNotice(tr("Scaling quality: %1").arg(InterpolationLabel(interpolation)));
    emit InterpolationChanged();
}

void PreviewPanel::ZoomIn()
{
    ZoomStep(true, GetViewportCentre());
}

void PreviewPanel::ZoomOut()
{
    ZoomStep(false, GetViewportCentre());
}

void PreviewPanel::ZoomStep(bool in, QPointF anchor)
{
    // The custom scale steps itself, kept for the next pages (M14).
    if (GetDisplayMode() == DisplayMode::CustomScale && !geometry_.IsZoomedManually()) {
        const double scale = geometry_.GetCustomScale();
        const double step =
            in ? PageGeometry::NextZoomStep(scale) : PageGeometry::PreviousZoomStep(scale);
        if (step != scale) {
            geometry_.SetCustomScale(step, anchor);
            OnGeometryChanged();
            preload_delay_.start();  // the pages around at it (PV-05, M31.5)
            emit CustomScaleChanged();
        }
        return;
    }
    if (in) {
        geometry_.ZoomIn(anchor);
    } else {
        geometry_.ZoomOut(anchor);
    }
    OnGeometryChanged();
}

void PreviewPanel::Rotate(int quarter_turns)
{
    geometry_.Rotate(quarter_turns);
    OnGeometryChanged();
}

void PreviewPanel::Flip(Qt::Orientation orientation)
{
    geometry_.Flip(orientation);
    OnGeometryChanged();  // checked again also without a page: not mirrored
}

void PreviewPanel::ScrollDown()
{
    geometry_.SetScroll(geometry_.GetScroll() + QPointF(0, GetScrollStep()));
    OnScrolled();
}

void PreviewPanel::ScrollUp()
{
    geometry_.SetScroll(geometry_.GetScroll() - QPointF(0, GetScrollStep()));
    OnScrolled();
}

void PreviewPanel::ScreenDown()
{
    const QSize view = GetViewRect().size();
    if (!ScrollAlong(true, view.height() * (1.0 - kScreenOverlap),
                     view.width() * (1.0 - kScreenOverlap))) {
        NextPage();
    }
}

void PreviewPanel::ScreenUp()
{
    const QSize view = GetViewRect().size();
    if (!ScrollAlong(false, view.height() * (1.0 - kScreenOverlap),
                     view.width() * (1.0 - kScreenOverlap))) {
        PreviousPage();
    }
}

void PreviewPanel::ShowPage(const VfsPath& path)
{
    StartTurn();
    LoadPage(path);
}

void PreviewPanel::LoadPage(const VfsPath& path)
{
    // This page, not the first of a folder gone to by turning pages, once it
    // is found and listed. Not waited for first: the turn to this page stays
    // (OnFolderSearchCanceled()).
    opening_folder_ = false;
    navigator_.CancelFolderSearch();
    index_ = IndexOf(path);
    path_ = index_ >= 0 ? pages_.at(index_).path : path;  // named as listed
    Load();
    emit PageChanged();
}

void PreviewPanel::RenamePaths(const QString& from, const QString& to)
{
    const VfsPath before = path_;
    path_ = RenamedPath(path_, from, to);
    for (VfsNode& page : pages_) {
        page.path = RenamedPath(page.path, from, to);
    }
    turn_path_ = RenamedPath(turn_path_, from, to);
    shifted_location_ = RenamedPath(shifted_location_, from, to);
    for (Shown& shown : shown_) {
        shown.page.path = RenamedPath(shown.page.path, from, to);
        shown.original_path = RenamedPath(shown.original_path, from, to);
    }
    // Its pages renamed as they show: what is being read or kept is of the
    // paths before, all read again by the new ones, as F5 does (code review).
    if (path_ != before && isVisible()) {
        Reload();
    }
}

void PreviewPanel::Reload()
{
    reported_.clear();  // the error list was cleared too
    // Everything is read again: also a page being preloaded that the page
    // shown waits for, which may be of the file before it changed.
    loader_.Cancel();
    ClearCache();
    if (!path_.host.isEmpty()) {
        Load();
    }
}

void PreviewPanel::Clear()
{
    // The pages kept stay: back in the preview mode at the same location,
    // they are not read again (docs/milestones/M8-cache-and-timing.md, 快取的釋放).
    // So do the frames of the animation shown, with its page (M12).
    CloseAnimation();
    loader_.Cancel();
    preload_delay_.stop();
    rescale_delay_.stop();
    ClearNotice();
    opening_folder_ = false;
    navigator_.CancelFolderSearch();  // not to go there back in the thumbnails
    path_ = VfsPath();
    index_ = -1;
    shown_.fill(Shown());  // the whole images go
    pending_ = Pending();
    shown_spread_ = Spread{-1, 0};
    scanner_.Stop();  // read on once back (Load())
    preloaded_.clear();
    cache_->SetKept({});  // no page is shown
    UpdateShownBytes();
    geometry_.SetPage(QSize());
    UpdateFlipActions();
    error_view_->hide();
    turn_pending_ = false;
    turn_page_shown_ = false;
    turn_path_ = VfsPath();
    turn_ms_.reset();
    UpdateDebugOverlay();
    viewport()->update();
}

void PreviewPanel::SetPreloadPages(int pages)
{
    preload_pages_ = std::clamp(pages, 0, kMaxPreloadPages);
    Preload();
}

void PreviewPanel::SetCacheMaxBytes(qint64 bytes)
{
    cache_->SetMaxBytes(bytes);
    Preload();  // as many as fit now
    UpdateAnimationRoom();
}

void PreviewPanel::SetCacheLowMemory(bool low)
{
    cache_->SetLowMemory(low);
    UpdateAnimationRoom();
}

void PreviewPanel::ClearCache()
{
    // Those being read too: the files may have changed.
    loader_.CancelPreloads();
    cache_->Clear();
    preloaded_.clear();
    UpdateShownBytes();  // what the pages shown shared with the cache: theirs alone now
    UpdateDebugOverlay();
}

void PreviewPanel::SetDebugOverlayVisible(bool visible)
{
    overlay_visible_ = visible;
    UpdateDebugOverlay();
    overlay_->setVisible(visible);
}

void PreviewPanel::SetThumbnailService(ThumbnailService* service)
{
    if (thumbnail_service_ != nullptr) {
        disconnect(thumbnail_service_, nullptr, this, nullptr);
    }
    thumbnail_service_ = service;
    if (service != nullptr) {
        // What its cache takes changes as the thumbnails are made.
        connect(service, &ThumbnailService::ThumbnailChanged, this,
                &PreviewPanel::UpdateDebugOverlay);
    }
    UpdateDebugOverlay();
}

void PreviewPanel::contextMenuEvent(QContextMenuEvent* event)
{
    // The right button doing an action (M26): the menu with Shift only.
    if (event->reason() == QContextMenuEvent::Mouse && !right_button_opens_menu_ &&
        !event->modifiers().testFlag(Qt::ShiftModifier)) {
        event->accept();
        return;
    }
    // From the keyboard (the menu key, Shift+F10): in the middle of the page.
    emit ContextMenuRequested(event->reason() == QContextMenuEvent::Keyboard
                                  ? viewport()->mapToGlobal(viewport()->rect().center())
                                  : event->globalPos());
    event->accept();
}

void PreviewPanel::KeepPagePlace(bool keep)
{
    if (keep == kept_place_.has_value()) {
        return;
    }
    if (keep) {
        kept_place_ = QRect(viewport()->mapTo(window(), QPoint(0, 0)), viewport()->size());
    } else {
        kept_place_.reset();
    }
    UpdateViewport();
}

bool PreviewPanel::event(QEvent* event)
{
    if (event->type() == QEvent::DevicePixelRatioChange) {
        UpdateViewport();  // moved to a screen of another scale
    }
    return QAbstractScrollArea::event(event);
}

void PreviewPanel::mousePressEvent(QMouseEvent* event)
{
    ShowCursorAfterKeys();  // any button (M30-21)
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
    pressed_ = true;
    moved_far_ = false;
    dragging_ = false;
    press_position_ = event->globalPosition();
    press_scroll_ = geometry_.GetScroll();
    event->accept();
}

void PreviewPanel::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && click_layout_ == ClickLayout::None) {
        emit MouseActionRequested(MouseInput::DoubleClick);
        event->accept();
        return;
    }
    // Clicking turns the pages: the second click turns again. The second
    // press of another button is a press too.
    mousePressEvent(event);
}

void PreviewPanel::mouseMoveEvent(QMouseEvent* event)
{
    // Moved (an event may come with the mouse standing): shown again (M30-21).
    if (hidden_by_keys_at_ && event->globalPosition().toPoint() != hidden_by_keys_at_->toPoint()) {
        hidden_by_keys_at_.reset();
    }
    mouse_at_ = event->globalPosition();
    if (pressed_ && !event->buttons().testFlag(Qt::LeftButton)) {
        // Let go where the page did not see it (a dialog came up while it
        // was held): the mouse only moves over it now.
        pressed_ = false;
        moved_far_ = false;
        dragging_ = false;
        UpdateCursor();
    }
    if (!pressed_) {
        UpdateCursor();  // what a click does there (M30-20)
        QAbstractScrollArea::mouseMoveEvent(event);
        return;
    }
    // Moved as far as the system says, it is no click; over a page larger
    // than the view, a drag (docs/milestones/M7-preview-mode.md, 滑鼠). On
    // the screen: control bars floating over the page meanwhile move the
    // panel, not the page.
    const QPointF moved = event->globalPosition() - press_position_;
    if (!moved_far_ && moved.manhattanLength() >= QApplication::startDragDistance()) {
        moved_far_ = true;
        dragging_ = CanPan();
        UpdateCursor();
    }
    if (dragging_) {
        geometry_.SetScroll(press_scroll_ - moved);
        OnScrolled();
    }
    event->accept();
}

void PreviewPanel::mouseReleaseEvent(QMouseEvent* event)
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
    const bool click = !moved_far_;
    pressed_ = false;
    moved_far_ = false;
    dragging_ = false;
    UpdateCursor();
    event->accept();
    if (!click || click_layout_ == ClickLayout::None) {
        return;
    }
    // The halves by the reading direction (M26-05; whatever it was before,
    // M7-02): the next page on the side the reading goes towards.
    bool next = true;
    if (click_layout_ == ClickLayout::ByReadingDirection) {
        const bool right_half = event->position().x() - GetViewRect().left() >= GetClickBorder();
        next = right_half == (GetReadingDirection() == ReadingDirection::LeftToRight);
    }
    if (next) {
        NextPage();
    } else {
        PreviousPage();
    }
}

void PreviewPanel::wheelEvent(QWheelEvent* event)
{
    event->accept();
    ShowCursorAfterKeys();  // M30-21
    // Across (docs/milestones/M29.5-tree-jump-redo.md, M29.5-04): the wheel
    // tilted, a touchpad swiped sideways, or the wheel with Shift scroll a
    // page wider than the view sideways, to its edge; they never turn the
    // page (as the reading mode, M14-01). On a page as wide as the view,
    // nothing across, as in 1.0 (M26-08), and Shift does nothing. With Ctrl,
    // nothing across either.
    QPoint angle = event->angleDelta();
    const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
    const QPointF max = geometry_.GetMaxScroll();
    const bool wider = max.x() > 0;
    if (!ctrl && wider && event->modifiers().testFlag(Qt::ShiftModifier) && angle.x() == 0) {
        angle = QPoint(angle.y(), 0);
    }
    // A pause ends a swipe (M23): what was left of a step goes.
    const quint64 time = event->timestamp();
    if (!wheel_time_ || time < *wheel_time_ || time - *wheel_time_ >= kWheelPauseMs) {
        wheel_delta_ = 0;
        zoom_wheel_delta_ = 0;
        wheel_whole_ = true;
        wheel_axis_.reset();
    }
    wheel_time_ = time;
    // Each step of the wheel comes whole; a touchpad gives now and then an
    // amount of whole steps too, and an event the other way as the finger is
    // lifted (M26-02): only a swipe of whole steps alone is the wheel's.
    wheel_whole_ = wheel_whole_ && angle.x() % QWheelEvent::DefaultDeltasPerStep == 0 &&
                   angle.y() % QWheelEvent::DefaultDeltasPerStep == 0;
    // A touchpad on a page only wider than the view, where down and up
    // scroll along it as across does: one way a swipe, the way it started
    // (the more of its first event), so that its drift does not scroll the
    // page against it (code review, M29.5-04).
    if (!ctrl && !wheel_whole_ && wider && max.y() <= 0) {
        if (!wheel_axis_) {
            wheel_axis_ =
                std::abs(angle.x()) >= std::abs(angle.y()) ? Qt::Horizontal : Qt::Vertical;
        }
        if (*wheel_axis_ == Qt::Horizontal) {
            angle.setY(0);
        } else {
            angle.setX(0);
        }
    }
    if (angle.x() != 0 && !ctrl && wider) {
        ScrollAcross(angle.x());
    }
    const int delta = angle.y();
    if (delta == 0) {
        return;  // across only
    }
    const bool zoom = event->modifiers().testFlag(Qt::ControlModifier) != wheel_zooms_;
    // A touchpad down a page larger than the view: by as much as swiped, as
    // across, not a tenth of the view at a time once its small steps made
    // one (R3-U55, M31.5); at its end, nothing (M29.5-05). Along a page only
    // wider, as the wheel goes along it.
    if (!zoom && !wheel_whole_ && (max.x() > 0 || max.y() > 0)) {
        wheel_delta_ = 0;
        zoom_wheel_delta_ = 0;
        constexpr double kDeltasPerStep = QWheelEvent::DefaultDeltasPerStep;
        const double part = std::abs(delta) / kDeltasPerStep;
        ScrollAlong(delta < 0, part * GetScrollStep(),
                    part * std::max(kMinScrollStep, GetViewRect().width() / 10.0), 0.0);
        return;
    }
    // A step for each step of the wheel; a touchpad's small steps add up to
    // one, for zooming and for turning apart: what was left of the other
    // goes when one is used (M23). Towards the user (a negative delta) is
    // down, to the next page.
    int& sum = zoom ? zoom_wheel_delta_ : wheel_delta_;
    (zoom ? wheel_delta_ : zoom_wheel_delta_) = 0;
    if (sum != 0 && (sum < 0) != (delta < 0)) {
        sum = 0;  // the other way: from the start of a step
    }
    sum += delta;
    const int steps = sum / QWheelEvent::DefaultDeltasPerStep;
    sum -= steps * QWheelEvent::DefaultDeltasPerStep;
    if (steps == 0) {
        return;
    }
    if (zoom) {
        // Around the mouse.
        const QPointF at = event->position() - QPointF(GetViewRect().topLeft());
        for (int i = 0; i < std::abs(steps); ++i) {
            ZoomStep(steps > 0, at);
        }
        return;
    }
    // A page larger than the view scrolls first; at its end, the page turns.
    // Once it turned, the rest of the steps go: never several pages at once
    // (M7). A step of the wheel turns a page each. A swipe of a touchpad,
    // many small steps, only scrolls, to the end of the page, and turns none
    // (docs/milestones/M29.5-tree-jump-redo.md, M29.5-05: from M23 it turned
    // one a swipe, which went otherwise with other touchpads and computers).
    const bool forward = steps < 0;
    const double horizontal_step = std::max(kMinScrollStep, GetViewRect().width() / 10.0);
    for (int i = 0; i < std::abs(steps); ++i) {
        if (ScrollAlong(forward, GetScrollStep(), horizontal_step)) {
            continue;
        }
        sum = 0;
        if (wheel_whole_) {
            if (forward) {
                NextPage();
            } else {
                PreviousPage();
            }
        }
        break;
    }
}

void PreviewPanel::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), GetPageColors().background);
    painter.translate(GetViewRect().topLeft());
    DrawPage(painter);
    if (!view_painted_) {
        // The first paint of the view, with or without a page yet.
        view_painted_ = true;
        StartupTimeline::MarkOnce(QStringLiteral("page view painted"));
    }
    if (turn_pending_ && turn_page_shown_) {
        FinishTurn();
    }
}

void PreviewPanel::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    UpdateViewport();
}

void PreviewPanel::OnLocationChanged()
{
    pages_.clear();
    index_ = -1;
    ForgetFoldersBeside();  // of the location left (M30-20)
    reported_.clear();      // the errors of the location left are cleared too
    loader_.CancelPreloads();
    preloaded_.clear();
    scanner_.Stop();
    UpdatePairing();
    // Shift+D's marks last while their book is read (M13), as the cover's
    // blank page taken away (M30-16).
    if (!IsSameLocation(navigator_.GetLocation(), shifted_location_)) {
        shifted_names_.clear();
        cover_blank_removed_ = false;
        shifted_location_ = VfsPath();
    }
    emit PageChanged();
}

void PreviewPanel::OnItemsReady()
{
    const int before = index_;
    const QList<VfsNode> listed_before = pages_;
    pages_ = navigator_.GetImages();
    // The page shown, in the new list at once: the pairing below tells of it
    // and its signals are answered at once (M22: the index of a page gone was
    // past the end of a shorter list). A folder gone to has not got it.
    index_ = path_.host.isEmpty() ? -1 : IndexOf(path_);
    // Their sizes, while a page is shown, not in the thumbnail mode (code
    // review): around the page where it is listed now, or the first page of
    // a folder gone to.
    const int last = static_cast<int>(pages_.size()) - 1;
    if (opening_folder_ || !path_.host.isEmpty()) {
        UpdateScanner(opening_folder_ ? (opening_at_last_page_ ? std::max(last, 0) : 0)
                                      : std::max(IndexOf(path_), 0));
    } else {
        scanner_.Forget();
    }
    UpdatePairing();
    // Listed again (refreshed, sorted again, hidden folders shown or not):
    // the folders beside may be others, looked up again as the reading mode
    // does (code review, M30-20).
    ForgetFoldersBeside();
    LookUpFolderBeside();
    UpdateCursor();
    // The pages kept of another location, or changed or gone, go; those
    // being preloaded may be of files changed: preloaded again.
    RetainCached();
    loader_.CancelPreloads();
    preloaded_.clear();
    if (opening_folder_ && !navigator_.IsFindingFolder()) {
        // A folder gone to by turning pages: its name, and its first page,
        // or its last (M27-01: the spread holding it in the double page,
        // however its pages pair once their sizes are read). The page before
        // stays until that one is ready. While the folder is still being
        // found, the folder listed is the one shown (refreshed, or sorted
        // again): its page stays, below.
        opening_folder_ = false;
        const bool at_last_page = std::exchange(opening_at_last_page_, false);
        if (pages_.isEmpty()) {
            emit NoPages();  // its images went meanwhile
            return;
        }
        ShowNotice(navigator_.GetLocation().GetName());
        // Timed from the turn that asked for the folder.
        LoadPage(at_last_page ? pages_.last().path : pages_.first().path);
        return;
    }
    if (path_.host.isEmpty()) {
        return;
    }
    index_ = IndexOf(path_);
    if (index_ < 0) {
        if (pages_.isEmpty()) {
            emit NoPages();
            return;
        }
        // The image is gone (deleted or renamed elsewhere): the page now in
        // its place.
        const int place = std::clamp(before, 0, GetPageCount() - 1);
        ShowPage(pages_.at(place).path);
        return;
    }
    path_ = pages_.at(index_).path;  // named as listed
    // A page shown saved over by another of its name meanwhile (its size or
    // its date changed; M34 watches for it): read again (IMP, M31.5).
    const auto saved_over = [this, &listed_before](int page) {
        if (page < 0 || page >= GetPageCount()) {
            return false;
        }
        const VfsNode& now = pages_.at(page);
        const auto was =
            std::find_if(listed_before.cbegin(), listed_before.cend(),
                         [&now](const VfsNode& node) { return node.path == now.path; });
        return was != listed_before.cend() &&
               (was->size != now.size || was->modified != now.modified);
    };
    const QList<int> shown = GetSpreadPages();
    const bool replaced = std::any_of(shown.cbegin(), shown.cend(), saved_over);
    // Listed again, the pages may pair otherwise: the spread now holding the
    // page shown (M13), also when its other page is another (M23).
    if (replaced || (double_page_ && !pending_.active && !ShowsSpread(GetSpreadOf(index_)))) {
        Load();
    } else {
        Preload();
    }
    emit PageChanged();
}

void PreviewPanel::OnPageLoaded(const LoadedPage& page, int slot)
{
    const int count = pending_.spread.GetSlotCount();
    if (!pending_.active || slot >= count || page.path != pending_.paths[slot]) {
        return;  // not asked for any more
    }
    pending_.pages[slot] = page;
    for (int other = 0; other < count; ++other) {
        if (!pending_.paths[other].host.isEmpty() && !pending_.pages[other]) {
            return;  // the other page of the spread is to come
        }
    }
    ShowPending();
}

void PreviewPanel::ShowPending()
{
    // The pages before may have been scaled again while these loaded: that
    // is not for these, even if of the same size. Their animation stops, its
    // frames kept with its page.
    loader_.CancelScale();
    CloseAnimation();
    const Spread spread = pending_.spread;
    const int count = spread.GetSlotCount();
    // The frames of the animations, if kept when they were left (M12):
    // taken before the pages are cached again, which would drop them.
    std::array<std::optional<KeptFrames>, PageLoader::kSlots> kept;
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        if (pending_.pages[slot]) {
            const int index = IndexOf(pending_.pages[slot]->path);
            if (index >= 0) {
                kept[slot] = cache_->TakeFrames(ImageCache::KeyFor(pages_.at(index)));
            }
        }
    }
    QList<QSize> sizes;
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        Shown& shown = shown_[slot];
        shown = Shown();
        if (slot >= count) {
            continue;
        }
        if (!pending_.pages[slot]) {
            sizes.append(QSize());  // the blank page
            continue;
        }
        const LoadedPage& page = *pending_.pages[slot];
        shown.page = page;
        shown.scaled = page.scaled;
        shown.scaled_turns = page.scaled_turns;  // turned as loaded (M27)
        shown.scaled_size = page.scaled_size;
        shown.scaled_part = page.scaled_part;
        shown.scaled_interpolation = page.interpolation;
        shown.page.scaled = QImage();  // kept once, in scaled
        // Of the screen, set once: drawn as it is, not copied for each paint.
        shown.scaled.setDevicePixelRatio(devicePixelRatio());
        sizes.append(page.image ? page.size : QSize());
    }
    // A page from the cache may have only its scaled image: its whole image
    // is read once it is needed (RequestOriginal()). Those of the pages
    // before are not needed any more.
    loader_.CancelOriginal();
    // Turned only as the auto-rotation says (M27), as the display mode shows
    // them (a manual zoom ends), from their start; scaled again if the
    // window changed while they loaded.
    if (count < 2) {
        geometry_.SetPage(sizes.value(0));
    } else {
        // A page that failed takes the place of a page beside the other, its
        // error over it.
        for (int slot = 0; slot < count; ++slot) {
            if (pending_.pages[slot] && sizes[slot].isEmpty()) {
                const QSize other = sizes[1 - slot];
                sizes[slot] = other.isEmpty() ? kAssumedPageSize : other;
            }
        }
        geometry_.SetPages(sizes);
    }
    for (int slot = 0; slot < count; ++slot) {
        if (pending_.pages[slot]) {
            CachePage(*pending_.pages[slot]);
        }
    }
    UpdateShownBytes();
    shown_spread_ = spread;
    UpdateDoublePageActions();  // Shift+D: as the spread shown allows
    pending_ = Pending();
    OnGeometryChanged();
    OpenAnimation(std::move(kept));
    // The pages that failed, reported; the first one's error shows.
    bool failed = false;
    for (int slot = count - 1; slot >= 0; --slot) {
        if (shown_[slot].page.error) {
            ShowError(*shown_[slot].page.error);
            failed = true;
        } else {
            emit PageRead(shown_[slot].page.path);
        }
    }
    if (!failed) {
        error_view_->hide();
    }
    if (turn_pending_) {
        turn_page_shown_ = true;  // the turn is over once it is drawn
    }
    // The page asked for before its folder was listed, listed meanwhile:
    // shown alone, as the spread holding it when that is the page alone.
    if (shown_spread_.first_page < 0 && index_ >= 0) {
        const Spread listed = GetSpreadOf(index_);
        if (listed.GetSlotCount() == 1 && listed.first_page == index_) {
            shown_spread_ = listed;
        }
    }
    // Their sizes are known now: in the double page, paired again, and the
    // spread now holding the page gone to loaded when it is another (paired
    // otherwise, or listed while the page loaded: a page of it gone, M23).
    if (double_page_ && index_ >= 0) {
        UpdatePairing();
        if (!ShowsSpread(GetSpreadOf(index_))) {
            emit PageShown();
            Load();
            return;
        }
    }
    Preload();  // as many as fit, now that the size of a page is known
    emit PageShown();
}

void PreviewPanel::OnPagePreloaded(const LoadedPage& page)
{
    const int index = IndexOf(page.path);
    if (index < 0) {
        return;  // of a location left since
    }
    // Preloaded as the pages were shown before (another size, another
    // interpolation) and still being read then: of no use, and it would take
    // the place of the page as it is shown (code review).
    if (!IsUsableAsShown(page, index)) {
        return;
    }
    cache_->Insert(ImageCache::KeyFor(pages_.at(index)), page);
    if (page.image) {
        scanner_.Learn(pages_.at(index), ShapeOf(page));  // as CachePage()
    }
    UpdateAnimationRoom();  // what it takes, in place of the estimate (M12-02)
    UpdateDebugOverlay();
}

void PreviewPanel::OnOriginalLoaded(const LoadedPage& page, int slot)
{
    // For the page shown, still without it.
    Shown& shown = shown_[slot];
    if (page.path != shown.page.path || !shown.page.image || HasWholeImage(slot)) {
        return;
    }
    if (!page.image || page.size != shown.page.size) {
        // Failed or changed since: the scaled image stays, stretched, and the
        // whole image is not asked for again while the page is shown.
        shown.original_failed = true;
        qCWarning(lcUi).noquote() << "The whole image could not be read again:"
                                  << shown.page.path.ToDisplayString();
        return;
    }
    shown.page.image->image = page.image->image;
    UpdateShownBytes();
    ScaleIfNeeded();
    viewport()->update();
}

void PreviewPanel::OnPageScaled(const QImage& image, int quarter_turns, QSize size, double ms,
                                const QRect& part, int slot)
{
    // Only the scaling asked for last arrives: none is asked for any more,
    // even if it is not used, and at its size again the page is scaled again.
    Shown& shown = shown_[slot];
    shown.requested_size = QSize();
    shown.requested_part = QRect();
    if (!shown.page.image || quarter_turns != geometry_.GetRotation() ||
        size != geometry_.GetSlotScaledSize(slot)) {
        return;  // shown at another size since (100% or more)
    }
    // Null when memory ran out: the page is drawn from the whole image, and
    // the same scaling is not asked for again.
    if (image.isNull()) {
        shown.failed_size = size;
        shown.failed_turns = quarter_turns;
        shown.failed_interpolation = shown.requested_interpolation;
    }
    shown.scaled = image;
    shown.scaled.setDevicePixelRatio(devicePixelRatio());
    UpdateShownBytes();
    shown.scaled_turns = quarter_turns;
    shown.scaled_size = size;
    shown.scaled_part = part;
    shown.scaled_interpolation = shown.requested_interpolation;
    shown.page.scale_ms = ms;  // the scaling shown (the debug overlay)
    UpdateDebugOverlay();
    viewport()->update();
    if (!image.isNull()) {
        ScaleIfNeeded();  // the view moved beyond the part meanwhile
    }
}

void PreviewPanel::OnNoticeElapsed()
{
    ClearNotice();
}

void PreviewPanel::GoToFolder(int step, bool at_last_page)
{
    if (opening_folder_) {
        return;  // on the way to a folder already: no second search
    }
    const bool finding = step > 0 ? navigator_.GoToNextSibling() : navigator_.GoToPreviousSibling();
    if (!finding) {
        return;
    }
    StartTurn();
    opening_folder_ = true;  // shown once found and listed: OnItemsReady()
    opening_at_last_page_ = at_last_page;
}

void PreviewPanel::FoldersChanged(const QStringList& folders)
{
    const std::optional<VfsPath> folder = navigator_.GetLocation().GetParent();
    if (!folder || !folder->inner.isEmpty()) {
        return;  // inside an archive, which is not changed
    }
    for (const QString& changed : folders) {
        if (IsSameLocation(VfsPath{changed, QString()}, *folder)) {
            ForgetFoldersBeside();
            LookUpFolderBeside();
            UpdateCursor();
            return;
        }
    }
}

void PreviewPanel::OnFolderNotFound(int step)
{
    if (!opening_folder_) {
        return;
    }
    opening_folder_ = false;
    // Gone meanwhile (RD-04, M31.5): the cursor as found now.
    folder_beside_[step > 0 ? 1 : 0] = false;
    UpdateCursor();
    turn_pending_ = false;  // no page comes
    ShowNotice(SiblingNotFoundText(step, navigator_.GetFolderNotFound()));
}

void PreviewPanel::OnFolderSearchCanceled()
{
    if (!opening_folder_) {
        return;  // not this panel's search, or ended already
    }
    opening_folder_ = false;
    turn_pending_ = false;  // no page comes
}

void PreviewPanel::StartTurn()
{
    turn_timer_.start();
    turn_pending_ = true;
    turn_page_shown_ = false;
    turn_path_ = VfsPath();  // the page loaded next
    turn_ms_.reset();
    page_source_ = DebugOverlay::Source::Read;
    slot_sources_.fill(DebugOverlay::Source::Read);
}

void PreviewPanel::FinishTurn()
{
    turn_pending_ = false;
    turn_ms_ = static_cast<double>(turn_timer_.nsecsElapsed()) / 1e6;
    StartupTimeline::MarkOnce(QStringLiteral("first page shown"));
    // The pages shown: the double page's blank page has none (code review).
    QStringList pages;
    for (const Shown& shown : shown_) {
        if (!shown.page.path.host.isEmpty()) {
            pages << shown.page.path.ToDisplayString();
        }
    }
    qCDebug(lcUi).noquote() << QStringLiteral("Page shown in %1 ms (%2): %3")
                                   .arg(*turn_ms_, 0, 'f', 1)
                                   .arg(page_source_ == DebugOverlay::Source::Cache
                                            ? QStringLiteral("cache")
                                            : QStringLiteral("read"),
                                        pages.join(QStringLiteral(", ")));
    if (overlay_visible_) {
        // After this paint: the overlay changes size.
        QMetaObject::invokeMethod(this, &PreviewPanel::UpdateDebugOverlay, Qt::QueuedConnection);
    }
}

DebugOverlay::Page PreviewPanel::GetOverlayPage(int slot) const
{
    DebugOverlay::Page info;
    const Shown& shown = shown_[slot];
    const LoadedPage& page = shown.page;
    info.name = page.path.GetName();
    if (page.image) {
        info.image_size = page.size;
        info.format = FormatName(page.image->format);
        info.decoder = page.image->decoder;
        if (page.image->decoded_size.isValid() && page.image->decoded_size != page.size) {
            info.decoded_size = page.image->decoded_size;
        }
    } else if (page.error) {
        info.error = ReasonText(*page.error);
    }
    info.read_ms = page.read_ms;
    info.decode_ms = page.decode_ms;
    info.scale_ms = page.scale_ms;
    info.scaled = IsScaledBeforehand(slot);
    // With what (docs/milestones/M11-interpolation.md, 效能): not at 100%.
    const QSize size = geometry_.GetSlotScaledSize(slot);
    if (page.image && size != PageGeometry::Rotated(page.size, geometry_.GetRotation())) {
        const Interpolation used =
            Resampler::Resolve(interpolation_, geometry_.GetSlotScale(slot) < 1.0);
        info.interpolation = interpolation_ == Interpolation::Auto
                                 ? tr("Auto: %1").arg(InterpolationName(used))
                                 : InterpolationName(used);
    }
    if (info.scaled && !shown.scaled.isNull() &&
        shown.scaled_part != QRect(QPoint(0, 0), shown.scaled_size)) {
        info.scaled_part = shown.scaled_part.size();
    }
    if (const AnimationPlayer& player = *players_[slot]; player.IsOpen()) {
        DebugOverlay::Animation animation;
        animation.frame = player.GetFrameIndex();
        animation.frame_count = player.GetFrameCount();
        animation.keep_all = !player.IsStreaming();
        animation.bytes = player.GetBytes();
        animation.from_cache = player.IsFromCache();
        animation.decoded = player.GetDecodedCount();
        animation.decode_ms = player.GetDecodeMs();
        animation.scale_ms = player.GetScaleMs();
        animation.frames_at_once = player.GetFramesDecodedAtOnce();
        animation.waits = player.GetWaitCount();
        animation.waited_ms = player.GetWaitedMs();
        info.animation = animation;
    }
    return info;
}

void PreviewPanel::UpdateDebugOverlay()
{
    if (!overlay_visible_) {
        return;
    }
    DebugOverlay::Info info;
    // The pages shown, in their order: the double page's blank page has no
    // lines (docs/milestones/M13-double-page.md).
    QList<int> slots_shown;
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        if (!shown_[slot].page.path.host.isEmpty()) {
            slots_shown.append(slot);
        }
    }
    if (!slots_shown.isEmpty()) {
        static_cast<DebugOverlay::Page&>(info) = GetOverlayPage(slots_shown.first());
        info.turn_ms = turn_ms_;
        info.source = slot_sources_[slots_shown.first()];
        if (slots_shown.size() == 2) {
            info.second = GetOverlayPage(slots_shown.last());
            info.second_source = slot_sources_[slots_shown.last()];
        }
    }
    if (double_page_) {
        info.sizes_read = DebugOverlay::SizesRead{scanner_.GetReadCount(), GetPageCount()};
    }
    // The pages around: in the cache as they are shown now, failed, or to
    // come; from the spread shown, before its first page and after its last.
    info.preload_pages = preload_pages_;
    const Spread spread = GetSpreadOf(index_);
    for (const int index : std::as_const(preloaded_)) {
        const LoadedPage* cached = cache_->Peek(ImageCache::KeyFor(pages_.at(index)));
        DebugOverlay::PreloadState state = DebugOverlay::PreloadState::Loading;
        if (cached != nullptr && IsUsableAsShown(*cached, index)) {
            state = cached->error ? DebugOverlay::PreloadState::Failed
                                  : DebugOverlay::PreloadState::Cached;
        }
        const int offset =
            index < spread.first_page ? index - spread.first_page : index - spread.GetLastPage();
        info.preload << DebugOverlay::PreloadSlot{offset, state};
    }
    info.page_cache =
        DebugOverlay::CacheUsage{cache_->GetBytes(), cache_->GetMaxBytes(), cache_->GetCount()};
    if (thumbnail_service_ != nullptr) {
        info.thumbnail_cache = DebugOverlay::CacheUsage{thumbnail_service_->GetCacheBytes(),
                                                        thumbnail_service_->GetMaxCacheBytes(), -1};
    }
    overlay_->SetInfo(info);
}

void PreviewPanel::ShowNotice(const QString& text)
{
    notice_ = text;
    notice_timer_.start();
    emit NoticeShown(text);
}

void PreviewPanel::ClearNotice()
{
    notice_timer_.stop();
    notice_.clear();
}

void PreviewPanel::OnGeometryChanged(bool scale_now)
{
    if (scale_now) {
        rescale_delay_.stop();
        ScaleIfNeeded();
    }
    UpdateDisplayModeActions();  // "Custom Scale" with the scale shown now
    UpdateFlipActions();         // turned, mirrored the other way as seen
    LookUpFolderBeside();        // at an end of the book (M30-20)
    UpdateCursor();
    UpdateScrollBars();
    if (error_view_->isVisible()) {
        UpdateErrorView();  // over the page that failed, as it moves
    }
    viewport()->update();
    emit ViewChanged();
}

void PreviewPanel::UpdateErrorView()
{
    // Over the view; beside another page, over its own place.
    QRect place = GetViewRect();
    int failed = -1;
    int failures = 0;
    for (int slot = 0; slot < geometry_.GetSlotCount(); ++slot) {
        if (shown_[slot].page.error) {
            failed = slot;
            ++failures;
        }
    }
    if (failures == 1 && geometry_.GetSlotCount() == 2) {
        // Its side of the view, from the edge to the spine (M16, the owner):
        // its own place is as large as the other page's, a few pixels beside
        // a strip of a webtoon. Turned a quarter, the two pages are one above
        // the other: its half above or below (M16 code review).
        const QPointF origin = GetViewRect().topLeft();
        const QRectF failed_rect = geometry_.GetSlotRect(failed).translated(origin);
        const QRectF other_rect = geometry_.GetSlotRect(1 - failed).translated(origin);
        QRect side = place;
        if (failed_rect.right() <= other_rect.left() || other_rect.right() <= failed_rect.left()) {
            const bool left = failed_rect.center().x() < other_rect.center().x();
            const int spine = qRound(left ? (failed_rect.right() + other_rect.left()) / 2
                                          : (other_rect.right() + failed_rect.left()) / 2);
            if (left) {
                side.setRight(spine - 1);
            } else {
                side.setLeft(spine);
            }
        } else if (failed_rect.bottom() <= other_rect.top() ||
                   other_rect.bottom() <= failed_rect.top()) {
            const bool above = failed_rect.center().y() < other_rect.center().y();
            const int spine = qRound(above ? (failed_rect.bottom() + other_rect.top()) / 2
                                           : (other_rect.bottom() + failed_rect.top()) / 2);
            if (above) {
                side.setBottom(spine - 1);
            } else {
                side.setTop(spine);
            }
        } else {
            side = QRect();
        }
        // In view (zoomed in, the spine may be out of it: on the other page's
        // side, the whole view is its page). Its side out of view: over its
        // own place, as before.
        side = side.intersected(place);
        place = side.isEmpty() ? failed_rect.toAlignedRect().intersected(place) : side;
    }
    error_view_->setGeometry(place);
}

void PreviewPanel::OnScrolled()
{
    ScaleIfNeeded();
    UpdateScrollBars();
    viewport()->update();
}

void PreviewPanel::UpdateScrollBars()
{
    // In the geometry's logical pixels: from 0 to as far as it scrolls, the
    // view's length of it in view.
    const QPointF max = geometry_.GetMaxScroll();
    const QSize view = geometry_.GetViewport();
    const QPointF scroll = geometry_.GetScroll();
    vertical_bar_->SetRange(max.y(), view.height());
    vertical_bar_->SetValue(scroll.y());
    horizontal_bar_->SetRange(max.x(), view.width());
    horizontal_bar_->SetValue(scroll.x());
}

bool PreviewPanel::ScrollAlong(bool forward, double vertical_step, double horizontal_step,
                               double least)
{
    const QPointF max = geometry_.GetMaxScroll();
    const QPointF scroll = geometry_.GetScroll();
    QPointF target = scroll;
    if (max.y() > 0) {
        // Down (up) a tall page. A page also wider than the view (at a large
        // zoom) is not gone along sideways: at its bottom the page turns.
        target.setY(
            std::clamp(scroll.y() + (forward ? vertical_step : -vertical_step), 0.0, max.y()));
    } else if (max.x() > 0) {
        // Along a wide page, in the reading direction: leftwards when the
        // pages go right to left.
        const bool leftwards = (GetReadingDirection() == ReadingDirection::RightToLeft) == forward;
        target.setX(std::clamp(scroll.x() + (leftwards ? -horizontal_step : horizontal_step), 0.0,
                               max.x()));
    }
    if (std::abs(target.x() - scroll.x()) <= least && std::abs(target.y() - scroll.y()) <= least) {
        return false;  // at the end already
    }
    geometry_.SetScroll(target);
    OnScrolled();
    return true;
}

void PreviewPanel::ScrollAcross(int angle)
{
    const double step = std::max(kMinScrollStep, GetViewRect().width() / 10.0);
    const QPointF scroll = geometry_.GetScroll();
    constexpr double kDeltasPerStep = QWheelEvent::DefaultDeltasPerStep;
    const double x =
        std::clamp(scroll.x() - angle * step / kDeltasPerStep, 0.0, geometry_.GetMaxScroll().x());
    if (x == scroll.x()) {
        return;  // at its edge
    }
    geometry_.SetScroll(QPointF(x, scroll.y()));
    OnScrolled();
}

double PreviewPanel::GetScrollStep() const
{
    return std::max(kMinScrollStep, GetViewRect().height() / 10.0);
}

QRect PreviewPanel::GetViewRect() const
{
    if (!kept_place_) {
        return viewport()->rect();
    }
    return kept_place_->translated(-viewport()->mapTo(window(), QPoint(0, 0)));
}

QPointF PreviewPanel::GetViewportCentre() const
{
    const QSize view = GetViewRect().size();
    return QPointF(view.width() / 2.0, view.height() / 2.0);
}

double PreviewPanel::GetClickBorder() const
{
    const double middle = GetViewportCentre().x();
    if (geometry_.GetSlotCount() != 2) {
        return middle;  // a page alone
    }
    // Side by side; turned a quarter, one above the other. The blank page
    // has its place as a page.
    const QRectF first = geometry_.GetSlotRect(0);
    const QRectF second = geometry_.GetSlotRect(1);
    const bool first_on_the_left = first.right() <= second.left();
    if (!first_on_the_left && second.right() > first.left()) {
        return middle;
    }
    const double spine = first_on_the_left ? (first.right() + second.left()) / 2
                                           : (second.right() + first.left()) / 2;
    // Zoomed in, it may be out of view.
    return spine > 0 && spine < GetViewRect().width() ? spine : middle;
}

bool PreviewPanel::CanPan() const
{
    const QPointF max = geometry_.GetMaxScroll();
    return max.x() > 0 || max.y() > 0;
}

void PreviewPanel::UpdateCursor()
{
    if (hidden_by_keys_at_) {
        click_cursor_ = {};
        if (viewport()->cursor().shape() != Qt::BlankCursor) {
            viewport()->setCursor(Qt::BlankCursor);
        }
        return;
    }
    if (dragging_) {
        click_cursor_ = {};
        viewport()->setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (CanPan()) {
        click_cursor_ = {};
        viewport()->setCursor(Qt::OpenHandCursor);
        return;
    }
    // Where the mouse is now, the view moved under it or not (code review).
    const ShownClickCursor shown =
        mouse_at_ ? ClickCursorAt(viewport()->mapFromGlobal(*mouse_at_)) : ShownClickCursor{};
    if (shown.kind == ClickCursor::None) {
        click_cursor_ = {};
        viewport()->unsetCursor();
        return;
    }
    // Drawn again on a screen of another scale (the window moved there), not
    // the one drawn for the screen before shown scaled (code review).
    const QCursor cursor = viewport()->cursor();
    if (shown != click_cursor_ || cursor.shape() != Qt::BitmapCursor ||
        !qFuzzyCompare(cursor.pixmap().devicePixelRatio(), viewport()->devicePixelRatioF())) {
        viewport()->setCursor(CursorOf(shown));
    }
    click_cursor_ = shown;
}

void PreviewPanel::HideCursorForKeys()
{
    if (!mouse_at_) {
        return;  // the mouse elsewhere: nothing shown here
    }
    hidden_by_keys_at_ = mouse_at_;
    UpdateCursor();
}

void PreviewPanel::ShowCursorAfterKeys()
{
    if (hidden_by_keys_at_) {
        hidden_by_keys_at_.reset();
        UpdateCursor();
    }
}

bool PreviewPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Shortcut && cursor_hiding_actions_.contains(watched)) {
        HideCursorForKeys();
    }
    return QAbstractScrollArea::eventFilter(watched, event);
}

PreviewPanel::ShownClickCursor PreviewPanel::ClickCursorAt(QPointF pos) const
{
    if (click_layout_ == ClickLayout::None || going_to_page_ || index_ < 0) {
        return {};
    }
    // The halves by the reading direction, as a click (mouseReleaseEvent()):
    // the arrow towards the half the mouse is in; anywhere, towards the next
    // page.
    const bool left_to_right = GetReadingDirection() == ReadingDirection::LeftToRight;
    bool next = true;
    bool left = !left_to_right;
    if (click_layout_ == ClickLayout::ByReadingDirection) {
        const bool right_half = pos.x() - GetViewRect().left() >= GetClickBorder();
        next = right_half == left_to_right;
        left = !right_half;
    }
    // At the ends: another folder, once one is known there; back to the
    // first page; staying, a page turned (nowhere).
    ClickCursor kind = ClickCursor::Turn;
    if (next && IsAtLastSpread()) {
        if (at_last_page_ == AtLastPage::FirstPage) {
            kind = ClickCursor::FirstPage;
        } else if (at_last_page_ == AtLastPage::NextFolder && folder_beside_[1].value_or(false)) {
            kind = ClickCursor::Folder;
        }
    } else if (!next && IsAtFirstSpread() && at_last_page_ == AtLastPage::NextFolder &&
               folder_beside_[0].value_or(false)) {
        kind = ClickCursor::Folder;
    }
    return {kind, left};
}

const QCursor& PreviewPanel::CursorOf(const ShownClickCursor& shown)
{
    const qreal ratio = viewport()->devicePixelRatioF();
    const int key = static_cast<int>(std::lround(ratio * 100)) * 8 +
                    static_cast<int>(shown.kind) * 2 + (shown.left ? 1 : 0);
    auto found = click_cursors_.find(key);
    if (found == click_cursors_.end()) {
        found = click_cursors_.insert(
            key, QCursor(DrawClickCursor(shown.kind, shown.left, ratio),
                         shown.left ? kClickCursorSide - kClickCursorHotX : kClickCursorHotX,
                         kClickCursorHotY));
    }
    return *found;
}

bool PreviewPanel::IsAtFirstSpread() const
{
    return double_page_ ? GetSpreadIndex() <= 0 : index_ <= 0;
}

bool PreviewPanel::IsAtLastSpread() const
{
    return double_page_ ? GetSpreadIndex() + 1 >= spreads_.size() : index_ + 1 >= GetPageCount();
}

void PreviewPanel::LookUpFolderBeside()
{
    if (at_last_page_ != AtLastPage::NextFolder || index_ < 0 || !isVisible() ||
        sibling_asked_ != 0) {
        return;
    }
    if (IsAtLastSpread() && !folder_beside_[1]) {
        sibling_asked_ = 1;
        navigator_.FindSibling(1);
    } else if (IsAtFirstSpread() && !folder_beside_[0]) {
        sibling_asked_ = -1;
        navigator_.FindSibling(-1);
    }
}

void PreviewPanel::OnSiblingFound(int step, const SiblingResult& result)
{
    if (sibling_asked_ == 0) {
        return;  // the reading mode's (its blocks), or asked before another location
    }
    if (step != sibling_asked_) {
        // The reading mode's, asked after this panel's (the mode changed
        // meanwhile): only the last asked is told (ContentNavigator::
        // FindSibling()), this panel's asked again, here or once shown.
        sibling_asked_ = 0;
        LookUpFolderBeside();
        return;
    }
    sibling_asked_ = 0;
    folder_beside_[step > 0 ? 1 : 0] = result.folder.has_value();
    LookUpFolderBeside();  // the other end too, a book of one spread
    UpdateCursor();
}

void PreviewPanel::ForgetFoldersBeside()
{
    folder_beside_ = {};
    sibling_asked_ = 0;
}

void PreviewPanel::SetAtLastPage(AtLastPage at_last_page)
{
    at_last_page_ = at_last_page;
    LookUpFolderBeside();
    UpdateCursor();
}

void PreviewPanel::SetClickLayout(ClickLayout layout)
{
    click_layout_ = layout;
    UpdateCursor();
}

void PreviewPanel::SetGoingToPage(bool going)
{
    going_to_page_ = going;
    UpdateCursor();
}

void PreviewPanel::showEvent(QShowEvent* event)
{
    QAbstractScrollArea::showEvent(event);
    LookUpFolderBeside();  // shown again (the preview mode entered) at an end
}

bool PreviewPanel::viewportEvent(QEvent* event)
{
    if (event->type() == QEvent::Enter) {
        mouse_at_ = static_cast<QEnterEvent*>(event)->globalPosition();
        // Moved in (M30-21). Enter comes too where the mouse stands, as a
        // widget over the page goes from under it (a toast, a floating bar):
        // hidden still (code review).
        if (hidden_by_keys_at_ && mouse_at_->toPoint() != hidden_by_keys_at_->toPoint()) {
            hidden_by_keys_at_.reset();
        }
        UpdateCursor();
    } else if (event->type() == QEvent::Leave) {
        mouse_at_.reset();  // hidden by the keys or not as it was, back there
        click_cursor_ = {};
    }
    return QAbstractScrollArea::viewportEvent(event);
}

void PreviewPanel::Load()
{
    geometry_.SetViewport(GetViewRect().size(), devicePixelRatio());
    if (turn_pending_) {
        turn_path_ = path_;
    }
    // Back in the book (the preview left meanwhile, or another listed then):
    // what is not known yet. Not again once all are (code review).
    if (double_page_ && !scanner_.IsScanning() &&
        (scanner_.GetShapes().size() != pages_.size() ||
         scanner_.GetReadCount() < GetPageCount())) {
        UpdateScanner();
    }
    // The spread holding the page gone to; the page asked for alone while
    // it is not listed yet.
    pending_ = Pending();
    pending_.active = true;
    pending_.spread = index_ >= 0 ? GetSpreadOf(index_) : Spread{.first_page = -1, .page_count = 1};
    const PageGeometry geometry =
        index_ >= 0 ? GetLoadGeometry(pending_.spread) : GetLoadGeometry();
    bool from_cache = index_ >= 0;
    for (int slot = 0; slot < pending_.spread.GetSlotCount(); ++slot) {
        shown_[slot].requested_size = QSize();
        shown_[slot].requested_part = QRect();
        const int page = index_ >= 0 ? pending_.spread.GetPageAt(slot) : -1;
        if (index_ >= 0 && page < 0) {
            continue;  // the blank page
        }
        pending_.paths[slot] = page >= 0 ? pages_.at(page).path : path_;
        // From the cache when it has the page as it is shown now: at once.
        // Otherwise read; a page being preloaded already is waited for. Said
        // for this load, with a turn or without (code review).
        slot_sources_[slot] = DebugOverlay::Source::Read;
        if (const LoadedPage* cached = FindCached(page, slot, geometry, true)) {
            loader_.Deliver(*cached, geometry, slot);
            slot_sources_[slot] = DebugOverlay::Source::Cache;
        } else {
            loader_.Load(pending_.paths[slot], geometry, slot);
            from_cache = false;
        }
    }
    // Where the spread has no page (the blank page, a page alone), what was
    // loading for the spread before is not waited for (code review).
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        if (pending_.paths[slot].host.isEmpty()) {
            loader_.CancelLoad(slot);
        }
    }
    if (from_cache) {
        page_source_ = DebugOverlay::Source::Cache;
    }
    Preload();
}

bool PreviewPanel::IsWindowSizePending(Qt::WindowStates state, QSize window_size, QSize normal_size)
{
    return (state & (Qt::WindowMaximized | Qt::WindowFullScreen)) != 0 &&
           window_size == normal_size;
}

PageGeometry PreviewPanel::GetLoadGeometry() const
{
    // Before the panel is shown (an image opened from the command line), its
    // size is not known yet: the page comes whole, and is scaled once it is
    // shown. So while its window, shown maximized at the start, is not that
    // large yet (M19.5).
    const QWidget* top = window();
    const bool pending =
        IsWindowSizePending(top->windowState(), top->size(), top->normalGeometry().size());
    PageGeometry geometry = geometry_;
    geometry.SetPages({});  // the loader sets the page's
    geometry.SetViewport(isVisible() && !pending ? GetViewRect().size() : QSize(),
                         devicePixelRatio());
    return geometry;
}

PageGeometry PreviewPanel::GetLoadGeometry(const Spread& spread) const
{
    PageGeometry geometry = GetLoadGeometry();
    if (spread.GetSlotCount() < 2) {
        return geometry;  // alone, as a page is
    }
    QList<QSize> sizes;
    for (int slot = 0; slot < spread.GetSlotCount(); ++slot) {
        const int page = spread.GetPageAt(slot);
        sizes.append(page < 0 ? QSize() : GetKnownShape(page).size);
    }
    // Not known yet: as large as the other page, as the page shown, or
    // upright.
    QSize shown = geometry_.GetSlotImageSize(0);
    if (shown.isEmpty()) {
        shown = geometry_.GetSlotImageSize(1);
    }
    for (int slot = 0; slot < sizes.size(); ++slot) {
        if (spread.GetPageAt(slot) >= 0 && sizes[slot].isEmpty()) {
            const QSize other = sizes[1 - slot];
            sizes[slot] = !other.isEmpty() ? other : !shown.isEmpty() ? shown : kAssumedPageSize;
        }
    }
    geometry.SetPages(sizes);
    return geometry;
}

const LoadedPage* PreviewPanel::FindCached(int index, int slot, const PageGeometry& geometry,
                                           bool use)
{
    if (index < 0 || index >= GetPageCount()) {
        return nullptr;
    }
    const ImageCache::Key key = ImageCache::KeyFor(pages_.at(index));
    const LoadedPage* page = use ? cache_->Find(key) : cache_->Peek(key);
    return page != nullptr && IsUsable(*page, geometry, slot, interpolation_) ? page : nullptr;
}

bool PreviewPanel::IsUsableAsShown(const LoadedPage& page, int index) const
{
    const Spread spread = GetSpreadOf(index);
    return IsUsable(page, GetLoadGeometry(spread), SlotOf(spread, index), interpolation_);
}

int PreviewPanel::SlotOf(const Spread& spread, int index)
{
    for (int slot = 0; slot < spread.GetSlotCount(); ++slot) {
        if (spread.GetPageAt(slot) == index) {
            return slot;
        }
    }
    return 0;
}

void PreviewPanel::CachePage(const LoadedPage& page)
{
    const int index = IndexOf(page.path);
    if (index < 0 || page.path != pages_.at(index).path) {
        return;  // not listed yet: which file it is is not known
    }
    // As it is drawn: scaled whole, its whole image goes (方案 B), but stays
    // in shown_ while the page is shown. The part in view of a page enlarged
    // beyond the view goes instead: the view will be elsewhere next time.
    LoadedPage kept = page;
    if (!kept.IsScaledWhole()) {
        kept.scaled = QImage();
        kept.scaled_size = QSize();
        kept.scaled_part = QRect();
        kept.scaled_turns = 0;
    }
    KeepOnlyWhatIsDrawn(kept);
    cache_->Insert(ImageCache::KeyFor(pages_.at(index)), std::move(kept));
    if (page.image) {
        // Paired as it was loaded, also once it leaves the cache (docs/
        // milestones/M24-core-fixes.md, 3.6).
        scanner_.Learn(pages_.at(index), ShapeOf(page));
    }
}

void PreviewPanel::RetainCached()
{
    QSet<ImageCache::Key> keys;
    for (const VfsNode& page : std::as_const(pages_)) {
        keys.insert(ImageCache::KeyFor(page));
    }
    // How long letting the pages go takes, on this thread, before the next
    // location's first page (M18.5-R3, measured in M19.5).
    QElapsedTimer timer;
    timer.start();
    const int count = cache_->GetCount();
    const qint64 bytes = cache_->GetBytes();
    cache_->Retain(keys);
    if (const int released = count - cache_->GetCount(); released > 0) {
        qCDebug(lcCache).noquote()
            << QStringLiteral("Released %1 pages (%2 MiB) of the page cache in %3 ms")
                   .arg(released)
                   .arg(static_cast<double>(bytes - cache_->GetBytes()) / (1024.0 * 1024.0), 0, 'f',
                        0)
                   .arg(static_cast<double>(timer.nsecsElapsed()) / 1e6, 0, 'f', 1);
    }
}

QList<int> PreviewPanel::GetPreloadOrder() const
{
    // docs/milestones/M8-cache-and-timing.md, 預載: reading on is the most
    // usual, then turning back a page.
    QList<int> order;
    if (index_ < 0) {
        return order;
    }
    if (double_page_) {
        // By spreads (M13): the next, the one before, then the next ones and
        // those before, as many pages as asked for on each side, rounded up
        // to whole spreads.
        const int shown = GetSpreadIndex();
        const auto add_spread = [this, &order](int spread) {
            int pages = 0;
            for (int slot = 0; slot < spreads_.at(spread).GetSlotCount(); ++slot) {
                const int page = spreads_.at(spread).GetPageAt(slot);
                if (page >= 0) {
                    order << page;
                    ++pages;
                }
            }
            return pages;
        };
        int ahead = 0;
        int behind = 0;
        if (preload_pages_ > 0 && shown >= 0) {
            if (shown + 1 < spreads_.size()) {
                ahead += add_spread(shown + 1);
            }
            if (shown > 0) {
                behind += add_spread(shown - 1);
            }
            for (int spread = shown + 2; spread < spreads_.size() && ahead < preload_pages_;
                 ++spread) {
                ahead += add_spread(spread);
            }
            for (int spread = shown - 2; spread >= 0 && behind < preload_pages_; --spread) {
                behind += add_spread(spread);
            }
        }
        return order;
    }
    const auto add = [this, &order](int index) {
        if (index >= 0 && index < GetPageCount()) {
            order << index;
        }
    };
    if (preload_pages_ > 0) {
        add(index_ + 1);
        add(index_ - 1);
    }
    for (int distance = 2; distance <= preload_pages_; ++distance) {
        add(index_ + distance);
    }
    for (int distance = 2; distance <= preload_pages_; ++distance) {
        add(index_ - distance);
    }
    return order;
}

void PreviewPanel::Preload()
{
    preload_delay_.stop();
    preloaded_.clear();
    QList<ImageCache::Key> shown_keys;
    QList<ImageCache::Key> preloaded_keys;
    QList<PageLoader::PreloadPage> wanted;
    // Not before the panel is shown: the size the pages are shown at is not
    // known yet.
    if (index_ >= 0 && isVisible()) {
        // The pages shown: those of the spread holding the page gone to.
        const Spread spread = GetSpreadOf(index_);
        for (int slot = 0; slot < spread.GetSlotCount(); ++slot) {
            if (const int page = spread.GetPageAt(slot); page >= 0) {
                shown_keys << ImageCache::KeyFor(pages_.at(page));
            }
        }
        const ImageCache::Key shown = ImageCache::KeyFor(pages_.at(index_));
        // As many as fit in the cache with the page shown, the nearest first:
        // a book's pages are alike, so each takes about as much as it does.
        const QList<int> order = GetPreloadOrder();
        qint64 room = order.size();
        if (const LoadedPage* page = cache_->Peek(shown)) {
            // Not with an animation's file, which is the page shown's own
            // (M17's review: a large one cut the preloading).
            qint64 each = ImageCache::EstimateOf(*page);
            const qint64 own = ImageCache::BytesOf(*page) - each;
            // As it is drawn now, as the pages around will be: kept scaled
            // down, at 100% it is drawn from its whole image (M18.5).
            const int slot = SlotOf(shown_spread_, index_);
            if (shown_[slot].page.path == pages_.at(index_).path) {
                each = std::max(each, GetDrawnBytes(slot));
            }
            // Beside what the pages shown hold besides (their whole images).
            room = std::min(
                room, std::max<qint64>(0, (cache_->GetMaxBytes() - own - cache_->GetShownBytes() -
                                           each * shown_keys.size()) /
                                              each));
        }
        for (qsizetype i = 0; i < order.size() && i < room; ++i) {
            const int index = order.at(i);
            const VfsNode& page = pages_.at(index);
            const ImageCache::Key key = ImageCache::KeyFor(page);
            preloaded_keys << key;
            preloaded_ << index;
            const LoadedPage* cached = cache_->Peek(key);
            if (cached == nullptr || !IsUsableAsShown(*cached, index)) {
                // As it will be shown: in its slot of the spread holding it.
                const Spread holding = GetSpreadOf(index);
                wanted << PageLoader::PreloadPage{page.path, GetLoadGeometry(holding),
                                                  SlotOf(holding, index)};
            }
        }
    }
    // Without a page shown (Clear() let its pages go), the pages kept are
    // another's: the reading mode's, which shares the cache, while a setting
    // of both modes reaches the preview too (code review: shrinking only
    // from the page width menu let them go).
    if (index_ >= 0 && isVisible()) {
        cache_->SetKept(shown_keys, preloaded_keys);
    }
    UpdateAnimationRoom();
    // Once the page shown is there (docs/milestones/M8-cache-and-timing.md,
    // 預載): while it is read, it has the processors to itself; the pages
    // being read already finish.
    loader_.Preload(loader_.IsLoading() ? QList<PageLoader::PreloadPage>() : wanted);
    UpdateDebugOverlay();
}

bool PreviewPanel::HasWholeImage(int slot) const
{
    const LoadedPage& page = shown_[slot].page;
    return page.image && !page.image->image.isNull() && page.image->image.size() == page.size;
}

qint64 PreviewPanel::GetDrawnBytes(int slot) const
{
    return ImageBytes(geometry_.GetSlotScale(slot) < 1.0 ? geometry_.GetSlotScaledSize(slot)
                                                         : shown_[slot].page.size);
}

void PreviewPanel::UpdateShownBytes()
{
    // An image shared with what the cache keeps for the page is counted
    // there already.
    const auto outside = [](const QImage& image, const QImage* kept) -> qint64 {
        if (image.isNull() || (kept != nullptr && kept->cacheKey() == image.cacheKey())) {
            return 0;
        }
        return image.sizeInBytes();
    };
    qint64 bytes = 0;
    for (const Shown& shown : shown_) {
        const int index = IndexOf(shown.page.path);
        const LoadedPage* kept =
            index >= 0 ? cache_->Peek(ImageCache::KeyFor(pages_.at(index))) : nullptr;
        if (shown.page.image) {
            bytes += outside(shown.page.image->image,
                             kept != nullptr && kept->image ? &kept->image->image : nullptr);
        }
        bytes += outside(shown.scaled, kept != nullptr ? &kept->scaled : nullptr);
    }
    cache_->SetShownBytes(bytes);
}

void PreviewPanel::RequestOriginal(int slot)
{
    Shown& shown = shown_[slot];
    if (shown.original_path == shown.page.path &&
        (loader_.IsLoadingOriginal(slot) || shown.original_failed)) {
        return;  // asked for already, or it failed
    }
    shown.original_path = shown.page.path;
    shown.original_failed = false;
    // Shown shrunk (another interpolation, another size), decoded smaller as
    // a page loaded is, when it is much smaller (M8, 縮小解碼; code review).
    std::optional<QSize> shown_within;
    if (geometry_.GetSlotScale(slot) < 1.0) {
        shown_within =
            PageGeometry::Rotated(geometry_.GetSlotScaledSize(slot), geometry_.GetRotation());
    }
    loader_.LoadOriginal(shown.page.path, shown_within, slot);
}

void PreviewPanel::UpdateViewport()
{
    const QSize before = geometry_.GetViewport();
    const qreal ratio_before = geometry_.GetDevicePixelRatio();
    geometry_.SetViewport(GetViewRect().size(), devicePixelRatio());
    UpdateErrorView();
    // In the top left corner, as far from its edges as the notices' text is
    // from theirs.
    const int margin = QFontMetrics(font()).height() / 2;
    overlay_->move(GetViewRect().topLeft() + QPoint(margin, margin));
    const bool resized = geometry_.GetViewport() != before ||
                         !qFuzzyCompare(geometry_.GetDevicePixelRatio(), ratio_before);
    const bool any_image = std::any_of(shown_.cbegin(), shown_.cend(),
                                       [](const Shown& shown) { return shown.page.image; });
    if (resized && any_image) {
        // Dragging the window's edge: scaled again once the size stops
        // changing, not at each step; stretched meanwhile (M7-R1). The first
        // change after a steady size is scaled at once: the window maximized
        // or made full screen, or shown at the start, where waiting made the
        // first page 0.1 s later (M19.5).
        const bool steady = !rescale_delay_.isActive();
        qCDebug(lcUi).noquote() << QStringLiteral("View resized to %1x%2: %3")
                                       .arg(geometry_.GetViewport().width())
                                       .arg(geometry_.GetViewport().height())
                                       .arg(steady ? QStringLiteral("scaled at once")
                                                   : QStringLiteral("scaled once it stops"));
        OnGeometryChanged(steady);
        rescale_delay_.start();  // the changes within it wait until it ends
    } else {
        OnGeometryChanged();
    }
    if (index_ >= 0) {
        preload_delay_.start();  // the pages around, at the new size
    }
}

bool PreviewPanel::IsScaledBeforehand(int slot) const
{
    const double scale = geometry_.GetSlotScale(slot);
    return scale < 1.0 ||
           (scale > 1.0 && Resampler::EnlargesBeforehand(interpolation_) &&
            geometry_.GetSlotScaledSize(slot) !=
                PageGeometry::Rotated(shown_[slot].page.size, geometry_.GetRotation()));
}

void PreviewPanel::ScaleIfNeeded()
{
    UpdateAnimationTarget();
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        ScaleSlotIfNeeded(slot);
    }
}

void PreviewPanel::ScaleSlotIfNeeded(int slot)
{
    Shown& shown = shown_[slot];
    if (!shown.page.image || slot >= geometry_.GetSlotCount()) {
        return;  // nothing, or failed
    }
    // A page from the cache, scaled, has no whole image, and one shown much
    // smaller than it is was decoded smaller: the whole image is read when
    // the page is drawn from it, or needs more pixels (方案 B, 縮小解碼).
    if (!IsScaledBeforehand(slot)) {
        if (!HasWholeImage(slot)) {
            RequestOriginal(slot);  // drawn from it once it is there
        }
        return;
    }
    const QSize size = geometry_.GetSlotScaledSize(slot);
    const int turns = geometry_.GetRotation();
    const bool shrinking = geometry_.GetSlotScale(slot) < 1.0;
    const Interpolation resolved = Resampler::Resolve(interpolation_, shrinking);
    const QRect whole(QPoint(0, 0), size);
    // What has to be scaled: the whole page, or, enlarged beyond the view,
    // the part in view.
    const QRect needed = shrinking ? whole : geometry_.GetSlotPartInView(slot);
    if (needed.isEmpty()) {
        return;  // nothing in view (code review)
    }
    const bool drawn = !shown.scaled.isNull() && shown.scaled_size == size &&
                       shown.scaled_turns == turns && shown.scaled_interpolation == resolved &&
                       shown.scaled_part.contains(needed) &&
                       qFuzzyCompare(shown.scaled.devicePixelRatio(), devicePixelRatio());
    if (drawn) {
        // A scaling asked for since is of no use: another interpolation or
        // part chosen back before it arrived (code review).
        if (shown.requested_size.isValid()) {
            loader_.CancelScale(slot);
            shown.requested_size = QSize();
            shown.requested_part = QRect();
        }
        return;
    }
    // A part asked for arrives first: OnPageScaled() follows the view on.
    const bool asked = shown.requested_size == size && shown.requested_turns == turns &&
                       shown.requested_interpolation == resolved &&
                       (needed != whole || shown.requested_part == whole);
    const bool failed = shown.failed_size == size && shown.failed_turns == turns &&
                        shown.failed_interpolation == resolved;
    if (asked || failed) {
        return;
    }
    const QRect part =
        shrinking ? whole : geometry_.GetSlotPartInView(slot, PageLoader::kPartMargin);
    // Shrunk from the image kept when it is about as large (upright) as
    // decoding it smaller gives: fitted in the size shown, its sides
    // floored, a pixel short of it from rounding, or two of a page much wider
    // than high (M23: read again and again). Enlarged from the whole image.
    const QImage& image = shown.page.image->image;
    const QSize decoded = FitWithin(shown.page.size, PageGeometry::Rotated(size, turns));
    const bool large_enough = shrinking ? !image.isNull() && image.width() + 1 >= decoded.width() &&
                                              image.height() + 1 >= decoded.height()
                                        : HasWholeImage(slot);
    if (!large_enough) {
        RequestOriginal(slot);  // scaled once it is there
        return;
    }
    shown.requested_size = size;
    shown.requested_turns = turns;
    shown.requested_part = part;
    shown.requested_interpolation = resolved;
    loader_.Scale(image, turns, size, devicePixelRatio(), part == whole ? QRect() : part, resolved,
                  slot);
}

int PreviewPanel::IndexOf(const VfsPath& path) const
{
    // On Windows, a path typed by the user may differ in case from the one
    // listed: the same file.
    for (int i = 0; i < GetPageCount(); ++i) {
        if (IsSameLocation(pages_.at(i).path, path)) {
            return i;
        }
    }
    return -1;
}

void PreviewPanel::DrawPage(QPainter& painter) const
{
    // Mirrored as seen (M27): each page within its place, the places
    // mirrored already (PageGeometry::GetSlotRect()). The image is scaled
    // and turned as before; only drawn mirrored.
    const bool horizontally = geometry_.IsFlipped(Qt::Horizontal);
    const bool vertically = geometry_.IsFlipped(Qt::Vertical);
    for (int slot = 0; slot < geometry_.GetSlotCount(); ++slot) {
        painter.save();
        if (horizontally || vertically) {
            const QPointF centre = geometry_.GetSlotRect(slot).center();
            painter.translate(centre);
            painter.scale(horizontally ? -1.0 : 1.0, vertically ? -1.0 : 1.0);
            painter.translate(-centre);
        }
        DrawPage(painter, slot);
        painter.restore();
    }
}

void PreviewPanel::DrawPage(QPainter& painter, int slot) const
{
    if (geometry_.IsSlotBlank(slot)) {
        // The double page's blank page, seen as a page (docs/milestones/
        // M30-startup-history.md, M30-16).
        painter.fillRect(geometry_.GetSlotRect(slot), GetPageColors().blank);
        return;
    }
    const Shown& shown = shown_[slot];
    if (!shown.page.image) {
        return;  // nothing, or the error placeholder over the viewport
    }
    // The animation's frame in place of the page's image (its first frame)
    // once one is ready.
    const AnimationPlayer& player = *players_[slot];
    if (const PreparedFrame* frame = player.GetShownFrame(); frame != nullptr) {
        DrawFrame(painter, *frame, player.GetShownTarget(), slot);
        return;
    }
    const QRectF target = geometry_.GetSlotRect(slot);
    const int turns = geometry_.GetRotation();
    painter.save();
    // Drawn from the whole image, or stretched until the image scaled for
    // the size arrives: smoothly (bilinear), but by nearest neighbour as
    // blocks of pixels.
    painter.setRenderHint(QPainter::SmoothPixmapTransform,
                          interpolation_ != Interpolation::NearestNeighbor);
    // The scaled image is kept at 100%, or enlarged as drawn, for that size
    // again, but not drawn: stretched, it would be blurred.
    const bool whole_scaled = shown.scaled_part == QRect(QPoint(0, 0), shown.scaled_size);
    if (IsScaledBeforehand(slot) && !shown.scaled.isNull() && shown.scaled_turns == turns) {
        const bool for_now = shown.scaled_size == geometry_.GetSlotScaledSize(slot) &&
                             qFuzzyCompare(shown.scaled.devicePixelRatio(), devicePixelRatio());
        if (for_now && whole_scaled) {
            // Scaled for the screen: drawn 1:1, on whole physical pixels;
            // mirrored too (DrawImageIn()).
            painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
            painter.drawImage(target.topLeft(), shown.scaled);
        } else if (for_now) {
            // The part in view of a page enlarged beyond the view, 1:1; from
            // the whole image where the view has moved beyond it, until the
            // next part arrives.
            if (!shown.scaled_part.contains(geometry_.GetSlotPartInView(slot))) {
                DrawWholeImage(painter, target, turns, slot);
            }
            painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
            painter.drawImage(
                target.topLeft() + QPointF(shown.scaled_part.topLeft()) / devicePixelRatio(),
                shown.scaled);
        } else if (whole_scaled && !(geometry_.GetSlotScale(slot) > 1.0 && HasWholeImage(slot))) {
            // Scaled for a size (or a screen) before, stretched until the new
            // one arrives. Enlarged, it is drawn from its whole image instead,
            // as bilinear enlarges it, not from a smaller image (code review).
            painter.drawImage(target, shown.scaled);
        } else {
            DrawWholeImage(painter, target, turns, slot);  // a part has its whole image
        }
    } else if (!shown.page.image->image.isNull()) {
        // At 100%, enlarged as drawn, or turned since it was scaled.
        DrawWholeImage(painter, target, turns, slot);
    } else if (!shown.scaled.isNull()) {
        // A page from the cache, zoomed or turned, while its whole image is
        // read: the scaled image, turned and stretched.
        const int more = turns - shown.scaled_turns;
        painter.translate(target.center());
        painter.rotate(90.0 * more);
        const QSizeF size = more % 2 != 0 ? target.size().transposed() : target.size();
        DrawImageIn(painter, QRectF(QPointF(-size.width() / 2, -size.height() / 2), size),
                    shown.scaled);
    }
    painter.restore();
}

void PreviewPanel::DrawTurned(QPainter& painter, const QRectF& target, int turns,
                              const QImage& image)
{
    painter.save();
    painter.translate(target.center());
    painter.rotate(90.0 * turns);
    const QSizeF size = turns % 2 != 0 ? target.size().transposed() : target.size();
    DrawImageIn(painter, QRectF(QPointF(-size.width() / 2, -size.height() / 2), size), image);
    painter.restore();
}

void PreviewPanel::DrawFrame(QPainter& painter, const PreparedFrame& frame,
                             const FrameTarget& target, int slot) const
{
    const QRectF page = geometry_.GetSlotRect(slot);
    const int turns = geometry_.GetRotation();
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform,
                          interpolation_ != Interpolation::NearestNeighbor);
    if (target.size.isEmpty()) {
        DrawTurned(painter, page, turns, frame.image);  // as decoded, upright
    } else if (target.size == geometry_.GetSlotScaledSize(slot) && target.quarter_turns == turns &&
               qFuzzyCompare(target.device_pixel_ratio, devicePixelRatio())) {
        // For the screen: 1:1, mirrored too (DrawImageIn()).
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter.drawImage(page.topLeft(), frame.image);
    } else {
        // For another size or turn, until the next frame is for this one.
        DrawTurned(painter, page, turns - target.quarter_turns, frame.image);
    }
    painter.restore();
}

FrameTarget PreviewPanel::GetFrameTarget(int slot) const
{
    FrameTarget target;
    const QSize size = geometry_.GetSlotScaledSize(slot);
    const double scale = geometry_.GetSlotScale(slot);
    const bool shrinking = scale < 1.0;
    // Enlarged beyond the view, a frame would have to be scaled again for
    // every part in view: drawn from the frame as decoded instead.
    const bool enlarging = scale > 1.0 && Resampler::EnlargesBeforehand(interpolation_) &&
                           geometry_.GetSlotPartInView(slot) == QRect(QPoint(0, 0), size);
    if ((shrinking || enlarging) && !size.isEmpty()) {
        target.size = size;
        target.quarter_turns = geometry_.GetRotation();
        target.interpolation = Resampler::Resolve(interpolation_, shrinking);
        target.device_pixel_ratio = devicePixelRatio();
    }
    return target;
}

bool PreviewPanel::IsAnimationWaiting() const
{
    return std::any_of(players_.cbegin(), players_.cend(),
                       [](const auto& each) { return each->IsIndicatorShown(); });
}

void PreviewPanel::OpenAnimation(std::array<std::optional<KeptFrames>, PageLoader::kSlots> kept)
{
    QList<int> animated;  // the slots of the pages that are animations
    for (int slot = 0; slot < geometry_.GetSlotCount() && slot < PageLoader::kSlots; ++slot) {
        const LoadedPage& page = shown_[slot].page;
        if (page.image && !page.error && page.image->frame_count >= 2) {
            animated.append(slot);
        }
    }
    if (animated.isEmpty()) {
        return;
    }
    // Two taking turns (雙頁時的動畫): a round each, the lower page's first,
    // the other on its first frame until then.
    const bool in_turn =
        animated.size() == 2 && animation_double_page_ == DoublePageAnimation::InOrder;
    // The lower page's first: it has the room first, the other what it
    // leaves (記憶體).
    qint64 room = GetAnimationRoom();
    for (const int slot : std::as_const(animated)) {
        const LoadedPage& page = shown_[slot].page;
        AnimationPlayer& player = *players_[slot];
        if (in_turn) {
            player.SetLoop(false);
            player.SetAutoplay(slot == animated.first() && animation_autoplay_);
        }
        player.SetMemoryLimit(room);  // first: it decides how frames are kept
        player.Open(page.path, page.image->frame_count, page.size, GetFrameTarget(slot),
                    std::move(kept[slot]), page.image->file);
        player.SetAutoplay(animation_autoplay_);
        room = std::max<qint64>(room - player.GetPlannedBytes(), 0);
        if (sight_->IsOutOfSight() && player.IsPlaying()) {
            // Opened out of sight (minimized): it plays once the window is
            // back, as the reading mode's (M19 code review).
            paused_out_of_sight_[slot] = true;
            player.Pause();
        }
    }
    turn_slot_ = in_turn ? animated.first() : -1;
    turns_by_itself_ = in_turn && animation_autoplay_;
    second_turned_ = false;
    if (in_turn) {
        // One known to have nothing to play (its frames from the cache, after
        // it was played): no state of its own will tell it, so no turns, the
        // other plays as one alone does (M24-02).
        for (const int slot : std::as_const(animated)) {
            if (players_[slot]->CanPlay()) {
                continue;
            }
            turn_slot_ = -1;
            AnimationPlayer& alone =
                *players_[slot == animated.first() ? animated.last() : animated.first()];
            alone.SetLoop(animation_loop_);
            if (animation_autoplay_ && !alone.IsPlaying()) {
                alone.PlayJudged();
            }
            break;
        }
    }
    UpdateAnimationActions();
    UpdateDebugOverlay();
    emit AnimationChanged();
}

void PreviewPanel::CloseAnimation()
{
    if (!IsAnimated()) {
        return;
    }
    turn_slot_ = -1;  // first: their closing is no end of a turn
    for (const auto& player : players_) {
        if (!player->IsOpen()) {
            continue;
        }
        const VfsPath path = player->GetPath();
        std::optional<KeptFrames> kept = player->Close();
        const int index = IndexOf(path);
        if (kept && index >= 0) {
            cache_->SetFrames(ImageCache::KeyFor(pages_.at(index)), std::move(*kept));
        }
    }
    cache_->SetReserved(0);
    for (const auto& player : players_) {
        player->SetLoop(animation_loop_);  // a round each no more
    }
    paused_out_of_sight_ = {};
    too_slow_ = {};
    say_frame_ = false;
    UpdateAnimationActions();
    UpdateDebugOverlay();
    emit AnimationChanged();
}

void PreviewPanel::UpdateAnimationTarget()
{
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        if (players_[slot]->IsOpen()) {
            players_[slot]->SetTarget(GetFrameTarget(slot));
        }
    }
}

void PreviewPanel::UpdateAnimationRoom()
{
    qint64 room = GetAnimationRoom();
    for (const auto& player : players_) {
        if (player->IsOpen()) {
            player->SetMemoryLimit(room);
            room = std::max<qint64>(room - player->GetPlannedBytes(), 0);
        }
    }
}

qint64 PreviewPanel::GetAnimationBytes() const
{
    qint64 bytes = 0;
    for (const auto& player : players_) {
        bytes += player->GetBytes();
    }
    return bytes;
}

qint64 PreviewPanel::GetAnimationRoom() const
{
    if (cache_->IsLowMemory()) {
        return 0;  // decoded while it plays (M19)
    }
    // The pages around not loaded yet, as large as the page shown in the
    // cache: their preloads keep what is drawn, as the cache keeps it (M12-02:
    // counted with its whole image too, they seemed several times larger,
    // and animations that fit were decoded while playing).
    qint64 page = 0;
    if (index_ >= 0) {
        if (const LoadedPage* cached = cache_->Peek(ImageCache::KeyFor(pages_.at(index_)))) {
            page = ImageCache::EstimateOf(*cached);  // not with the animation's own file
        }
    }
    const qint64 room = cache_->GetMaxBytes() - cache_->GetKeptBytes() -
                        cache_->GetKeptMissing() * page - cache_->GetShownBytes();
    return std::max<qint64>(room, 0);
}

void PreviewPanel::OnSightChanged()
{
    const bool out_of_sight = sight_->IsOutOfSight();
    for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
        AnimationPlayer& player = *players_[slot];
        if (out_of_sight) {
            if (player.IsPlaying()) {
                paused_out_of_sight_[slot] = true;
                player.Pause();  // nothing decoded meanwhile either
            }
        } else if (paused_out_of_sight_[slot]) {
            paused_out_of_sight_[slot] = false;
            player.Play();
        }
    }
}

void PreviewPanel::DrawWholeImage(QPainter& painter, const QRectF& target, int turns,
                                  int slot) const
{
    painter.save();
    painter.translate(target.center());
    painter.rotate(90.0 * turns);
    const QSizeF size = turns % 2 != 0 ? target.size().transposed() : target.size();
    DrawImageIn(painter, QRectF(QPointF(-size.width() / 2, -size.height() / 2), size),
                shown_[slot].page.image->image);
    painter.restore();
}

void PreviewPanel::ShowError(const LoadError& error)
{
    error_view_->SetError(error);
    UpdateErrorView();
    error_view_->show();
    if (!reported_.contains(error.path)) {
        reported_.insert(error.path);
        emit PageFailed(error);
    }
}

void PreviewPanel::UpdateDisplayModeActions()
{
    const auto it = display_mode_actions_.find(GetDisplayMode());
    if (it != display_mode_actions_.end()) {
        it->second->setChecked(true);
    }
    if (custom_scale_action_ != nullptr) {
        // The scale it fixes: the one shown (docs/milestones/
        // M14-reading-mode.md, 圖 5).
        const int percent =
            geometry_.HasPage() ? qRound(geometry_.GetScale() * 100) : GetCustomScale();
        custom_scale_action_->setText(tr("C&ustom Scale (%1%)").arg(percent));
    }
}

void PreviewPanel::UpdateFlipActions()
{
    // As seen: a page mirrored left to right and turned a quarter is
    // mirrored up and down (PageGeometry::Rotate()).
    if (QAction* horizontally = GetAction(KeyAction::FlipHorizontally)) {
        horizontally->setChecked(geometry_.IsFlipped(Qt::Horizontal));
    }
    if (QAction* vertically = GetAction(KeyAction::FlipVertically)) {
        vertically->setChecked(geometry_.IsFlipped(Qt::Vertical));
    }
}

void PreviewPanel::UpdateInterpolationActions()
{
    const auto it = interpolation_actions_.find(interpolation_);
    if (it != interpolation_actions_.end()) {
        it->second->setChecked(true);
    }
}

void PreviewPanel::UpdateDirectionActions()
{
    const bool right_to_left = GetReadingDirection() == ReadingDirection::RightToLeft;
    right_to_left_->setChecked(right_to_left);
    left_to_right_->setChecked(!right_to_left);
}

void PreviewPanel::UpdateAutoRotationActions()
{
    for (QAction* action : rotations_->actions()) {
        action->setChecked(action->data().toInt() == static_cast<int>(GetAutoRotation()));
    }
}

}  // namespace tsuzuku
