#include "ui/PreviewPanel.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QColor>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "core/AnimationSpeed.h"
#include "core/KeyboardShortcutManager.h"
#include "diagnostics/LogCategories.h"
#include "image/FormatSniffer.h"
#include "image/Resampler.h"
#include "image/ThumbnailService.h"
#include "ui/AnimationText.h"
#include "ui/BufferingIndicator.h"
#include "ui/ErrorText.h"
#include "ui/Icons.h"
#include "ui/InterpolationText.h"
#include "vfs/ContentNavigator.h"

namespace tsuzuku {

namespace {

// ↓ and ↑ scroll a tenth of the view, at least this many logical pixels.
constexpr double kMinScrollStep = 20.0;
// Space scrolls a screen but this part of it, which stays in view.
constexpr double kScreenOverlap = 0.1;
// The error placeholder's icon, in logical pixels.
constexpr int kErrorIconSize = 48;
// The pages around are preloaded again once the viewport or the display mode
// has not changed for this long: not at each step of resizing the window.
constexpr int kPreloadDelayMs = 200;
// The most pages preloaded on each side (cache.preload_pages).
constexpr int kMaxPreloadPages = 10;
// The page shown is scaled again once the window's size has not changed for
// this long (M7-R1).
constexpr int kRescaleDelayMs = 100;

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
           page.interpolation == Resampler::Resolve(interpolation, shrinking);
}

}  // namespace

PreviewPanel::PreviewPanel(ContentNavigator& navigator, const ImageLoader& loader,
                           TaskScheduler& scheduler, QWidget* parent)
    : QAbstractScrollArea(parent),
      navigator_(navigator),
      loader_(loader, scheduler),
      player_(loader, scheduler)
{
    setObjectName(QStringLiteral("previewPanel"));
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // paintEvent() fills it all: not filled once more before.
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);

    loading_delay_.setSingleShot(true);
    loading_delay_.setInterval(kLoadingNoticeDelayMs);
    connect(&loading_delay_, &QTimer::timeout, this, &PreviewPanel::OnLoadingDelayElapsed);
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
    connect(&navigator_, &ContentNavigator::LocationChanged, this,
            &PreviewPanel::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &PreviewPanel::OnItemsReady);
    connect(&navigator_, &ContentNavigator::FolderNotFound, this, &PreviewPanel::OnFolderNotFound);
    pages_ = navigator_.GetImages();
    CreateErrorView();
    overlay_ = new DebugOverlay(viewport());  // over the error placeholder
    overlay_->hide();
    indicator_ = new BufferingIndicator(viewport());
    connect(&player_, &AnimationPlayer::FrameChanged, this, &PreviewPanel::OnAnimationFrameChanged);
    connect(&player_, &AnimationPlayer::StateChanged, this, [this] {
        UpdateAnimationActions();
        UpdateDebugOverlay();
        emit AnimationChanged();
    });
    connect(&player_, &AnimationPlayer::IndicatorChanged, this,
            [this] { indicator_->SetShown(player_.IsIndicatorShown()); });
    // Not played by itself (docs/milestones/M12-animation.md, 解碼跟不上時).
    connect(&player_, &AnimationPlayer::TooSlowToPlay, this,
            [this](double needed_per_second, double decoded_per_second) {
                const QString needed = QString::number(needed_per_second, 'f', 0);
                const QString decoded = QString::number(decoded_per_second, 'f', 0);
                const QAction* play = GetAction(KeyAction::ToggleAnimation);  // its key, if any
                const QKeySequence key = play != nullptr ? play->shortcut() : QKeySequence();
                ShowNotice(key.isEmpty()
                               ? tr("Decoding cannot keep up with this animation (%1 frames a "
                                    "second needed, about %2 decoded), so it does not play by "
                                    "itself.")
                                     .arg(needed, decoded)
                               : tr("Decoding cannot keep up with this animation (%1 frames a "
                                    "second needed, about %2 decoded), so it does not play by "
                                    "itself. Press %3 to play it.")
                                     .arg(needed, decoded, key.toString(QKeySequence::NativeText)),
                           false);
            });
    // The frames playing count with the pages (docs/milestones/
    // M12-animation.md, 記憶體與快取).
    connect(&player_, &AnimationPlayer::BytesChanged, this, [this] {
        cache_.SetReserved(player_.GetBytes());
        UpdateDebugOverlay();
    });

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
        direction(ReadingDirection::LeftToRight, "actionLeftToRight", tr("&Left to Right"));
    UpdateDirectionActions();
}

void PreviewPanel::SetShortcuts(KeyboardShortcutManager& shortcuts)
{
    const auto make = [this, &shortcuts](KeyAction action, auto handler) {
        QAction* qaction = shortcuts.CreateAction(KeyContext::PreviewMode, action, this);
        addAction(qaction);
        connect(qaction, &QAction::triggered, this, handler);
        actions_[action] = qaction;
    };
    make(KeyAction::NextImage, &PreviewPanel::NextPage);
    make(KeyAction::PreviousImage, &PreviewPanel::PreviousPage);
    make(KeyAction::FirstImage, &PreviewPanel::FirstPage);
    make(KeyAction::LastImage, &PreviewPanel::LastPage);
    make(KeyAction::NextFolder, &PreviewPanel::NextFolder);
    make(KeyAction::PreviousFolder, &PreviewPanel::PreviousFolder);
    make(KeyAction::PageDown, &PreviewPanel::ScreenDown);
    make(KeyAction::PageUp, &PreviewPanel::ScreenUp);
    make(KeyAction::ScrollDown, &PreviewPanel::ScrollDown);
    make(KeyAction::ScrollUp, &PreviewPanel::ScrollUp);
    make(KeyAction::ZoomIn, &PreviewPanel::ZoomIn);
    make(KeyAction::ZoomOut, &PreviewPanel::ZoomOut);
    make(KeyAction::ZoomFit, [this] { SetDisplayMode(DisplayMode::FitWindow); });
    make(KeyAction::ZoomOriginal, [this] { SetDisplayMode(DisplayMode::OriginalSize); });
    make(KeyAction::SwitchDisplayMode, &PreviewPanel::CycleDisplayMode);
    make(KeyAction::SwitchInterpolation, &PreviewPanel::CycleInterpolation);
    make(KeyAction::RotateClockwise, [this] { Rotate(1); });
    make(KeyAction::RotateCounterclockwise, [this] { Rotate(-1); });
    make(KeyAction::GoToPage, &PreviewPanel::GoToPageRequested);
    make(KeyAction::ToggleControlBars, &PreviewPanel::ControlBarsToggleRequested);
    make(KeyAction::ToggleAnimation, &PreviewPanel::ToggleAnimation);
    make(KeyAction::NextFrame, &PreviewPanel::NextAnimationFrame);
    make(KeyAction::PreviousFrame, &PreviewPanel::PreviousAnimationFrame);
    make(KeyAction::SpeedUpAnimation, [this] { ChangeAnimationSpeed(1); });
    make(KeyAction::SlowDownAnimation, [this] { ChangeAnimationSpeed(-1); });
    make(KeyAction::ResetAnimationSpeed, [this] { ChooseAnimationSpeed(1.0); });
    // The play button's tooltip has the key.
    connect(&shortcuts, &KeyboardShortcutManager::ShortcutChanged, this,
            [this](KeyContext context, KeyAction action) {
                if (context == KeyContext::PreviewMode && action == KeyAction::ToggleAnimation) {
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
    GetAction(KeyAction::PreviousFolder)->setText(tr("Previous Fol&der"));
    GetAction(KeyAction::ZoomIn)->setText(tr("Zoom &In"));
    GetAction(KeyAction::ZoomOut)->setText(tr("Zoom &Out"));
    GetAction(KeyAction::RotateClockwise)->setText(tr("Rotate Ri&ght"));
    GetAction(KeyAction::RotateCounterclockwise)->setText(tr("Rotate L&eft"));
    GetAction(KeyAction::SwitchDisplayMode)->setText(tr("&Switch Display Mode"));
    GetAction(KeyAction::SwitchInterpolation)->setText(tr("&Switch Interpolation"));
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
    autoplay_action_ = new QAction(tr("&Autoplay"), this);
    autoplay_action_->setObjectName(QStringLiteral("actionAnimationAutoplay"));
    autoplay_action_->setCheckable(true);
    connect(autoplay_action_, &QAction::triggered, this, [this](bool checked) {
        SetAnimationAutoplay(checked);
        emit AnimationSettingsChanged();
    });
    loop_action_ = new QAction(tr("L&oop"), this);
    loop_action_->setObjectName(QStringLiteral("actionAnimationLoop"));
    loop_action_->setCheckable(true);
    connect(loop_action_, &QAction::triggered, this, [this](bool checked) {
        SetAnimationLoop(checked);
        emit AnimationSettingsChanged();
    });
    UpdateAnimationActions();
}

QList<QAction*> PreviewPanel::GetAnimationSpeedActions() const
{
    return animation_speeds_ != nullptr ? animation_speeds_->actions() : QList<QAction*>();
}

void PreviewPanel::SetAnimationAutoplay(bool autoplay)
{
    player_.SetAutoplay(autoplay);
    UpdateAnimationActions();
}

void PreviewPanel::SetAnimationLoop(bool loop)
{
    player_.SetLoop(loop);
    UpdateAnimationActions();
}

void PreviewPanel::SetAnimationSpeed(double speed)
{
    player_.SetSpeed(speed);
    UpdateAnimationActions();
    emit AnimationChanged();  // the speed in the status bar
}

void PreviewPanel::ToggleAnimation()
{
    stepped_ = false;  // playing: no frame is said
    player_.TogglePlay();
}

void PreviewPanel::NextAnimationFrame()
{
    if (player_.IsOpen() && player_.GetFrameCount() > 1) {
        stepped_ = true;  // said once shown (it may be decoded first)
        player_.NextFrame();
    }
}

void PreviewPanel::PreviousAnimationFrame()
{
    if (player_.IsOpen() && player_.GetFrameCount() > 1) {
        stepped_ = true;
        player_.PreviousFrame();
    }
}

void PreviewPanel::ChangeAnimationSpeed(int steps)
{
    ChooseAnimationSpeed(StepAnimationSpeed(player_.GetSpeed(), steps));
}

void PreviewPanel::ChooseAnimationSpeed(double speed)
{
    SetAnimationSpeed(speed);
    ShowNotice(tr("Playback speed: %1").arg(AnimationSpeedText(player_.GetSpeed())), false);
    emit AnimationSettingsChanged();
}

void PreviewPanel::OnAnimationFrameChanged()
{
    viewport()->update();
    UpdateDebugOverlay();
    if (stepped_) {
        stepped_ = false;
        ShowNotice(
            tr("Frame: %1 / %2").arg(player_.GetFrameIndex() + 1).arg(player_.GetFrameCount()),
            false);
    }
    emit AnimationChanged();
}

void PreviewPanel::UpdateAnimationActions()
{
    const bool animated = player_.IsOpen();
    if (QAction* toggle = GetAction(KeyAction::ToggleAnimation)) {
        // What it does now; the toolbar button's tooltip with the key, as in
        // "Pause (P)" (docs/milestones/M12-animation.md, 介面).
        const bool playing = player_.IsPlaying();
        toggle->setText(playing ? tr("&Pause") : tr("&Play"));
        toggle->setIcon(ThemedIcon(playing ? QStringLiteral("pause") : QStringLiteral("play")));
        const QString name = playing ? tr("Pause") : tr("Play");
        const QString key = toggle->shortcut().toString(QKeySequence::NativeText);
        toggle->setToolTip(key.isEmpty() ? name
                                         : tr("%1 (%2)", "a button and its key").arg(name, key));
        toggle->setEnabled(animated);
        GetAction(KeyAction::NextFrame)->setEnabled(animated);
        GetAction(KeyAction::PreviousFrame)->setEnabled(animated);
        // At the ends of the speeds: no faster, no slower.
        const double speed = player_.GetSpeed();
        GetAction(KeyAction::SpeedUpAnimation)->setEnabled(speed < kAnimationSpeeds.back());
        GetAction(KeyAction::SlowDownAnimation)->setEnabled(speed > kAnimationSpeeds.front());
        GetAction(KeyAction::ResetAnimationSpeed)->setEnabled(!qFuzzyCompare(speed, 1.0));
    }
    for (QAction* action : GetAnimationSpeedActions()) {
        action->setChecked(qFuzzyCompare(action->data().toDouble(), player_.GetSpeed()));
    }
    if (autoplay_action_ != nullptr) {
        autoplay_action_->setChecked(player_.GetAutoplay());
        loop_action_->setChecked(player_.GetLoop());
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

void PreviewPanel::SetReadingDirection(ReadingDirection direction)
{
    const bool changed = direction != GetReadingDirection();
    geometry_.SetReadingDirection(direction);
    UpdateDirectionActions();
    if (changed) {
        emit ReadingDirectionChanged();
    }
}

void PreviewPanel::NextPage()
{
    if (index_ < 0) {
        return;  // not listed yet
    }
    if (index_ + 1 < GetPageCount()) {
        ShowPage(pages_.at(index_ + 1).path);
        return;
    }
    switch (at_last_page_) {
        case AtLastPage::NextFolder:
            GoToFolder(1);
            break;
        case AtLastPage::FirstPage:
            FirstPage();  // nothing more when it is the only page
            ShowNotice(tr("Back to the first page"), false);
            break;
        case AtLastPage::Stay:
            ShowNotice(tr("This is the last page"), false);
            break;
    }
}

void PreviewPanel::PreviousPage()
{
    if (index_ < 0) {
        return;
    }
    if (index_ > 0) {
        ShowPage(pages_.at(index_ - 1).path);
    } else if (at_last_page_ == AtLastPage::NextFolder) {
        GoToFolder(-1);  // at its first page too (M7-03)
    } else {
        ShowNotice(tr("This is the first page"), false);
    }
}

void PreviewPanel::FirstPage()
{
    if (index_ > 0) {
        ShowPage(pages_.first().path);
    }
}

void PreviewPanel::LastPage()
{
    if (index_ >= 0 && index_ + 1 < GetPageCount()) {
        ShowPage(pages_.last().path);
    }
}

void PreviewPanel::GoToPage(int index)
{
    if (index >= 0 && index < GetPageCount() && index != index_) {
        ShowPage(pages_.at(index).path);
    }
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
            SetDisplayMode(DisplayMode::OriginalSize);
            break;
    }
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
    // 介面).
    ShowNotice(tr("Interpolation: %1").arg(InterpolationName(interpolation)), false);
    emit InterpolationChanged();
}

void PreviewPanel::ZoomIn()
{
    geometry_.ZoomIn(GetViewportCentre());
    OnGeometryChanged();
}

void PreviewPanel::ZoomOut()
{
    geometry_.ZoomOut(GetViewportCentre());
    OnGeometryChanged();
}

void PreviewPanel::Rotate(int quarter_turns)
{
    geometry_.Rotate(quarter_turns);
    OnGeometryChanged();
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
    // is found and listed.
    navigator_.CancelFolderSearch();
    opening_folder_ = false;
    index_ = IndexOf(path);
    path_ = index_ >= 0 ? pages_.at(index_).path : path;  // named as listed
    Load();
    emit PageChanged();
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
    loading_delay_.stop();
    preload_delay_.stop();
    rescale_delay_.stop();
    ClearNotice();
    navigator_.CancelFolderSearch();  // not to go there back in the thumbnails
    opening_folder_ = false;
    path_ = VfsPath();
    index_ = -1;
    shown_.fill(Shown());  // the whole images go
    preloaded_.clear();
    cache_.SetKept({});  // no page is shown
    geometry_.SetPage(QSize());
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
    cache_.SetMaxBytes(bytes);
    Preload();  // as many as fit now
    UpdateAnimationRoom();
}

void PreviewPanel::ClearCache()
{
    // Those being read too: the files may have changed.
    loader_.CancelPreloads();
    cache_.Clear();
    preloaded_.clear();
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

void PreviewPanel::keyPressEvent(QKeyEvent* event)
{
    // The fixed keys, not in the shortcuts (docs/milestones/M7-preview-mode.md,
    // 快速鍵); also on the keypad, with Num Lock off.
    if ((event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
        switch (event->key()) {
            case Qt::Key_Escape:
                emit LeaveRequested();
                event->accept();
                return;
            case Qt::Key_PageDown:
                NextPage();
                event->accept();
                return;
            case Qt::Key_PageUp:
                PreviousPage();
                event->accept();
                return;
            default:
                break;
        }
    }
    QAbstractScrollArea::keyPressEvent(event);
}

void PreviewPanel::mousePressEvent(QMouseEvent* event)
{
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
    if (event->button() == Qt::LeftButton && !click_to_turn_) {
        emit FullScreenRequested();
        event->accept();
        return;
    }
    // Clicking turns the pages: the second click turns again.
    mousePressEvent(event);
}

void PreviewPanel::mouseMoveEvent(QMouseEvent* event)
{
    if (pressed_ && !event->buttons().testFlag(Qt::LeftButton)) {
        // Let go where the page did not see it (a dialog came up while it
        // was held): the mouse only moves over it now.
        pressed_ = false;
        moved_far_ = false;
        dragging_ = false;
        UpdateCursor();
    }
    if (!pressed_) {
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
    if (click && click_to_turn_) {
        // The right half turns to the next page, the left half to the one
        // before, whatever the reading direction.
        const QRect view = GetViewRect();
        if (event->position().x() - view.left() < view.width() / 2.0) {
            PreviousPage();
        } else {
            NextPage();
        }
    }
}

void PreviewPanel::wheelEvent(QWheelEvent* event)
{
    // A step for each step of the wheel; a touchpad's small steps add up to
    // one. Towards the user (a negative delta) is down, to the next page.
    wheel_delta_ += event->angleDelta().y();
    const int steps = wheel_delta_ / QWheelEvent::DefaultDeltasPerStep;
    wheel_delta_ -= steps * QWheelEvent::DefaultDeltasPerStep;
    event->accept();
    if (steps == 0) {
        return;
    }
    const bool zoom = event->modifiers().testFlag(Qt::ControlModifier) != wheel_zooms_;
    if (zoom) {
        // Around the mouse.
        const QPointF at = event->position() - QPointF(GetViewRect().topLeft());
        for (int i = 0; i < std::abs(steps); ++i) {
            if (steps > 0) {
                geometry_.ZoomIn(at);
            } else {
                geometry_.ZoomOut(at);
            }
        }
        OnGeometryChanged();
        return;
    }
    // A page larger than the view scrolls first; at its end, the page turns.
    // Once it turned, the rest of the steps wait for the next page.
    const bool forward = steps < 0;
    const double horizontal_step = std::max(kMinScrollStep, GetViewRect().width() / 10.0);
    for (int i = 0; i < std::abs(steps); ++i) {
        if (!ScrollAlong(forward, GetScrollStep(), horizontal_step)) {
            if (forward) {
                NextPage();
            } else {
                PreviousPage();
            }
            break;
        }
    }
}

void PreviewPanel::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), palette().color(QPalette::Base));
    painter.translate(GetViewRect().topLeft());
    DrawPage(painter);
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
    reported_.clear();  // the errors of the location left are cleared too
    loader_.CancelPreloads();
    preloaded_.clear();
    emit PageChanged();
}

void PreviewPanel::OnItemsReady()
{
    const int before = index_;
    pages_ = navigator_.GetImages();
    // The pages kept of another location, or changed or gone, go; those
    // being preloaded may be of files changed: preloaded again.
    RetainCached();
    loader_.CancelPreloads();
    preloaded_.clear();
    if (opening_folder_ && !navigator_.IsFindingFolder()) {
        // A folder gone to by turning pages: its name, and its first page.
        // The page before stays until that one is ready. While the folder is
        // still being found, the folder listed is the one shown (refreshed,
        // or sorted again): its page stays, below.
        opening_folder_ = false;
        if (pages_.isEmpty()) {
            emit NoPages();  // its images went meanwhile
            return;
        }
        ShowNotice(navigator_.GetLocation().GetName(), false);
        LoadPage(pages_.first().path);  // timed from the turn that asked for the folder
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
    Preload();
    emit PageChanged();
}

void PreviewPanel::OnPageLoaded(const LoadedPage& page, int slot)
{
    loading_delay_.stop();
    if (notice_until_shown_) {
        ClearNotice();  // "Loading…"; a folder's name stays its time
    }
    // The page before may have been scaled again while this one loaded: that
    // is not for this one, even if of the same size. Its animation stops,
    // its frames kept with it.
    loader_.CancelScale(slot);
    CloseAnimation();
    // This page's frames, if kept when it was left (M12): taken before the
    // page is cached again, which would drop them.
    std::optional<KeptFrames> kept;
    const int index = IndexOf(page.path);
    if (index >= 0) {
        kept = cache_.TakeFrames(ImageCache::KeyFor(pages_.at(index)));
    }
    Shown& shown = shown_[slot];
    shown = Shown();
    shown.page = page;
    shown.scaled = page.scaled;
    shown.scaled_size = page.scaled_size;
    shown.scaled_part = page.scaled_part;
    shown.scaled_interpolation = page.interpolation;
    shown.page.scaled = QImage();  // kept once, in scaled
    // Of the screen, set once: drawn as it is, not copied for each paint.
    shown.scaled.setDevicePixelRatio(devicePixelRatio());
    // A page from the cache may have only its scaled image: its whole image
    // is read once it is needed (RequestOriginal()). That of the page before
    // is not needed any more.
    loader_.CancelOriginal(slot);
    // Not turned, as the display mode shows it (a manual zoom ends), from its
    // start; scaled again if the window changed while it was loading.
    geometry_.SetPage(shown.page.image ? shown.page.size : QSize());
    CachePage(page);
    OnGeometryChanged();
    OpenAnimation(std::move(kept));
    if (shown.page.error) {
        ShowError(*shown.page.error);
    } else {
        error_view_->hide();
    }
    if (turn_pending_ && shown.page.path == turn_path_) {
        turn_page_shown_ = true;  // the turn is over once it is drawn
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
    if (!IsUsable(page, GetLoadGeometry(), 0, interpolation_)) {
        return;
    }
    cache_.Insert(ImageCache::KeyFor(pages_.at(index)), page);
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

void PreviewPanel::OnLoadingDelayElapsed()
{
    // A notice shown for a while (the folder gone to) stays its time:
    // "Loading…" follows it (OnNoticeElapsed()).
    if ((loader_.IsLoading() || navigator_.IsFindingFolder()) && !notice_timer_.isActive()) {
        ShowNotice(tr("Loading…"), true);
    }
}

void PreviewPanel::OnNoticeElapsed()
{
    ClearNotice();
    // The page asked for meanwhile is still loading (or the folder being
    // found), past the moment "Loading…" waits for.
    if ((loader_.IsLoading() || navigator_.IsFindingFolder()) && !loading_delay_.isActive()) {
        ShowNotice(tr("Loading…"), true);
    }
}

void PreviewPanel::GoToFolder(int step)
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
    loading_delay_.start();  // "Loading…" when finding it takes long
}

void PreviewPanel::OnFolderNotFound(int step)
{
    if (!opening_folder_) {
        return;
    }
    opening_folder_ = false;
    loading_delay_.stop();
    turn_pending_ = false;  // no page comes
    ShowNotice(SiblingNotFoundText(step, navigator_.GetFolderNotFound()), false);
}

void PreviewPanel::StartTurn()
{
    turn_timer_.start();
    turn_pending_ = true;
    turn_page_shown_ = false;
    turn_path_ = VfsPath();  // the page loaded next
    turn_ms_.reset();
    page_source_ = DebugOverlay::Source::Read;
}

void PreviewPanel::FinishTurn()
{
    turn_pending_ = false;
    turn_ms_ = static_cast<double>(turn_timer_.nsecsElapsed()) / 1e6;
    qCDebug(lcUi).noquote() << QStringLiteral("Page shown in %1 ms (%2): %3")
                                   .arg(*turn_ms_, 0, 'f', 1)
                                   .arg(page_source_ == DebugOverlay::Source::Cache
                                            ? QStringLiteral("cache")
                                            : QStringLiteral("read"),
                                        shown_[0].page.path.ToDisplayString());
    if (overlay_visible_) {
        // After this paint: the overlay changes size.
        QMetaObject::invokeMethod(this, &PreviewPanel::UpdateDebugOverlay, Qt::QueuedConnection);
    }
}

void PreviewPanel::UpdateDebugOverlay()
{
    if (!overlay_visible_) {
        return;
    }
    DebugOverlay::Info info;
    const Shown& shown = shown_[0];
    const LoadedPage& page = shown.page;
    if (!page.path.host.isEmpty()) {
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
        info.scaled = IsScaledBeforehand(0);
        // With what (docs/milestones/M11-interpolation.md, 效能): not at 100%.
        const QSize size = geometry_.GetSlotScaledSize(0);
        if (page.image && size != PageGeometry::Rotated(page.size, geometry_.GetRotation())) {
            const Interpolation used =
                Resampler::Resolve(interpolation_, geometry_.GetSlotScale(0) < 1.0);
            info.interpolation = interpolation_ == Interpolation::Auto
                                     ? tr("Auto: %1").arg(InterpolationName(used))
                                     : InterpolationName(used);
        }
        if (info.scaled && !shown.scaled.isNull() &&
            shown.scaled_part != QRect(QPoint(0, 0), shown.scaled_size)) {
            info.scaled_part = shown.scaled_part.size();
        }
        info.turn_ms = turn_ms_;
        info.source = page_source_;
    }
    if (player_.IsOpen()) {
        DebugOverlay::Animation animation;
        animation.frame = player_.GetFrameIndex();
        animation.frame_count = player_.GetFrameCount();
        animation.keep_all = !player_.IsStreaming();
        animation.bytes = player_.GetBytes();
        animation.from_cache = player_.IsFromCache();
        animation.decoded = player_.GetDecodedCount();
        animation.decode_ms = player_.GetDecodeMs();
        animation.scale_ms = player_.GetScaleMs();
        animation.frames_at_once = player_.GetFramesDecodedAtOnce();
        animation.waits = player_.GetWaitCount();
        animation.waited_ms = player_.GetWaitedMs();
        info.animation = animation;
    }
    // The pages around: in the cache as they are shown now, failed, or to
    // come.
    info.preload_pages = preload_pages_;
    const PageGeometry geometry = GetLoadGeometry();
    for (const int index : std::as_const(preloaded_)) {
        const LoadedPage* cached = cache_.Peek(ImageCache::KeyFor(pages_.at(index)));
        DebugOverlay::PreloadState state = DebugOverlay::PreloadState::Loading;
        if (cached != nullptr && IsUsable(*cached, geometry, 0, interpolation_)) {
            state = cached->error ? DebugOverlay::PreloadState::Failed
                                  : DebugOverlay::PreloadState::Cached;
        }
        info.preload << DebugOverlay::PreloadSlot{index - index_, state};
    }
    info.page_cache =
        DebugOverlay::CacheUsage{cache_.GetBytes(), cache_.GetMaxBytes(), cache_.GetCount()};
    if (thumbnail_service_ != nullptr) {
        info.thumbnail_cache = DebugOverlay::CacheUsage{thumbnail_service_->GetCacheBytes(),
                                                        thumbnail_service_->GetMaxCacheBytes(), -1};
    }
    overlay_->SetInfo(info);
}

void PreviewPanel::ShowNotice(const QString& text, bool until_shown)
{
    // "Loading…" ends when another notice takes its place.
    if (notice_until_shown_ && notice_ != text) {
        emit NoticeEnded(notice_);
    }
    notice_ = text;
    notice_until_shown_ = until_shown;
    if (until_shown) {
        notice_timer_.stop();
    } else {
        notice_timer_.start();
    }
    emit NoticeShown(text, until_shown);
}

void PreviewPanel::ClearNotice()
{
    const bool ended = notice_until_shown_;
    const QString text = notice_;
    notice_timer_.stop();
    notice_.clear();
    notice_until_shown_ = false;
    if (ended) {
        emit NoticeEnded(text);
    }
}

void PreviewPanel::OnGeometryChanged(bool scale_now)
{
    if (scale_now) {
        rescale_delay_.stop();
        ScaleIfNeeded();
    }
    UpdateCursor();
    viewport()->update();
    emit ViewChanged();
}

void PreviewPanel::OnScrolled()
{
    ScaleIfNeeded();
    viewport()->update();
}

bool PreviewPanel::ScrollAlong(bool forward, double vertical_step, double horizontal_step)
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
    if (std::abs(target.x() - scroll.x()) < 0.5 && std::abs(target.y() - scroll.y()) < 0.5) {
        return false;  // at the end already
    }
    geometry_.SetScroll(target);
    OnScrolled();
    return true;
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

bool PreviewPanel::CanPan() const
{
    const QPointF max = geometry_.GetMaxScroll();
    return max.x() > 0 || max.y() > 0;
}

void PreviewPanel::UpdateCursor()
{
    if (dragging_) {
        viewport()->setCursor(Qt::ClosedHandCursor);
    } else if (CanPan()) {
        viewport()->setCursor(Qt::OpenHandCursor);
    } else {
        viewport()->unsetCursor();
    }
}

void PreviewPanel::Load()
{
    geometry_.SetViewport(GetViewRect().size(), devicePixelRatio());
    if (turn_pending_) {
        turn_path_ = path_;
    }
    // From the cache when it has the page as it is shown now: at once.
    // Otherwise read; a page being preloaded already is waited for.
    if (const LoadedPage* cached = FindCached(index_, true)) {
        page_source_ = DebugOverlay::Source::Cache;
        loader_.Deliver(*cached, GetLoadGeometry());
    } else {
        loader_.Load(path_, GetLoadGeometry());
    }
    shown_[0].requested_size = QSize();
    shown_[0].requested_part = QRect();
    loading_delay_.start();
    Preload();
}

PageGeometry PreviewPanel::GetLoadGeometry() const
{
    // Before the panel is shown (an image opened from the command line), its
    // size is not known yet: the page comes whole, and is scaled once it is
    // shown.
    PageGeometry geometry = geometry_;
    geometry.SetViewport(isVisible() ? GetViewRect().size() : QSize(), devicePixelRatio());
    return geometry;
}

const LoadedPage* PreviewPanel::FindCached(int index, bool use)
{
    if (index < 0 || index >= GetPageCount()) {
        return nullptr;
    }
    const ImageCache::Key key = ImageCache::KeyFor(pages_.at(index));
    const LoadedPage* page = use ? cache_.Find(key) : cache_.Peek(key);
    return page != nullptr && IsUsable(*page, GetLoadGeometry(), 0, interpolation_) ? page
                                                                                    : nullptr;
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
    }
    KeepOnlyWhatIsDrawn(kept);
    cache_.Insert(ImageCache::KeyFor(pages_.at(index)), std::move(kept));
}

void PreviewPanel::RetainCached()
{
    QSet<ImageCache::Key> keys;
    for (const VfsNode& page : std::as_const(pages_)) {
        keys.insert(ImageCache::KeyFor(page));
    }
    cache_.Retain(keys);
}

QList<int> PreviewPanel::GetPreloadOrder() const
{
    // docs/milestones/M8-cache-and-timing.md, 預載: reading on is the most
    // usual, then turning back a page.
    QList<int> order;
    if (index_ < 0) {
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
    QList<ImageCache::Key> kept;
    QList<VfsPath> wanted;
    // Not before the panel is shown: the size the pages are shown at is not
    // known yet.
    if (index_ >= 0 && isVisible()) {
        const ImageCache::Key shown = ImageCache::KeyFor(pages_.at(index_));
        kept << shown;
        // As many as fit in the cache with the page shown, the nearest first:
        // a book's pages are alike, so each takes about as much as it does.
        const QList<int> order = GetPreloadOrder();
        qint64 room = order.size();
        if (const LoadedPage* page = cache_.Peek(shown)) {
            const qint64 each = ImageCache::BytesOf(*page);
            room = std::min(room, std::max<qint64>(0, (cache_.GetMaxBytes() - each) / each));
        }
        const PageGeometry geometry = GetLoadGeometry();
        for (qsizetype i = 0; i < order.size() && i < room; ++i) {
            const VfsNode& page = pages_.at(order.at(i));
            const ImageCache::Key key = ImageCache::KeyFor(page);
            kept << key;
            preloaded_ << order.at(i);
            const LoadedPage* cached = cache_.Peek(key);
            if (cached == nullptr || !IsUsable(*cached, geometry, 0, interpolation_)) {
                wanted << page.path;
            }
        }
    }
    cache_.SetKept(kept);
    UpdateAnimationRoom();
    // Once the page shown is there (docs/milestones/M8-cache-and-timing.md,
    // 預載): while it is read, it has the processors to itself; the pages
    // being read already finish.
    loader_.Preload(loader_.IsLoading() ? QList<VfsPath>() : wanted, GetLoadGeometry());
    UpdateDebugOverlay();
}

bool PreviewPanel::HasWholeImage(int slot) const
{
    const LoadedPage& page = shown_[slot].page;
    return page.image && !page.image->image.isNull() && page.image->image.size() == page.size;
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
    error_view_->setGeometry(GetViewRect());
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
        // changing, not at each step; stretched meanwhile (M7-R1).
        rescale_delay_.start();
        OnGeometryChanged(false);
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
    // Shrunk from the image kept when it is about as large (upright): a pixel
    // short, from rounding the size it was decoded smaller at, is as large.
    // Enlarged from the whole image.
    const QImage& image = shown.page.image->image;
    const QSize upright = PageGeometry::Rotated(size, turns);
    const bool large_enough = shrinking ? !image.isNull() && image.width() + 1 >= upright.width() &&
                                              image.height() + 1 >= upright.height()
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
    for (int slot = 0; slot < geometry_.GetSlotCount(); ++slot) {
        DrawPage(painter, slot);
    }
}

void PreviewPanel::DrawPage(QPainter& painter, int slot) const
{
    const Shown& shown = shown_[slot];
    if (!shown.page.image) {
        return;  // nothing, or the error placeholder over the viewport
    }
    // The animation's frame in place of the page's image (its first frame)
    // once one is ready.
    if (const PreparedFrame* frame = player_.GetShownFrame(); frame != nullptr && slot == 0) {
        DrawFrame(painter, *frame, player_.GetShownTarget());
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
            // Scaled for the screen: drawn 1:1, on whole physical pixels.
            painter.drawImage(target.topLeft(), shown.scaled);
        } else if (for_now) {
            // The part in view of a page enlarged beyond the view, 1:1; from
            // the whole image where the view has moved beyond it, until the
            // next part arrives.
            if (!shown.scaled_part.contains(geometry_.GetSlotPartInView(slot))) {
                DrawWholeImage(painter, target, turns, slot);
            }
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
        painter.drawImage(QRectF(QPointF(-size.width() / 2, -size.height() / 2), size),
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
    painter.drawImage(QRectF(QPointF(-size.width() / 2, -size.height() / 2), size), image);
    painter.restore();
}

void PreviewPanel::DrawFrame(QPainter& painter, const PreparedFrame& frame,
                             const FrameTarget& target) const
{
    const QRectF page = geometry_.GetSlotRect(0);
    const int turns = geometry_.GetRotation();
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform,
                          interpolation_ != Interpolation::NearestNeighbor);
    if (target.size.isEmpty()) {
        DrawTurned(painter, page, turns, frame.image);  // as decoded, upright
    } else if (target.size == geometry_.GetSlotScaledSize(0) && target.quarter_turns == turns &&
               qFuzzyCompare(target.device_pixel_ratio, devicePixelRatio())) {
        painter.drawImage(page.topLeft(), frame.image);  // for the screen: 1:1
    } else {
        // For another size or turn, until the next frame is for this one.
        DrawTurned(painter, page, turns - target.quarter_turns, frame.image);
    }
    painter.restore();
}

FrameTarget PreviewPanel::GetFrameTarget() const
{
    FrameTarget target;
    const QSize size = geometry_.GetSlotScaledSize(0);
    const double scale = geometry_.GetSlotScale(0);
    const bool shrinking = scale < 1.0;
    // Enlarged beyond the view, a frame would have to be scaled again for
    // every part in view: drawn from the frame as decoded instead.
    const bool enlarging = scale > 1.0 && Resampler::EnlargesBeforehand(interpolation_) &&
                           geometry_.GetSlotPartInView(0) == QRect(QPoint(0, 0), size);
    if ((shrinking || enlarging) && !size.isEmpty()) {
        target.size = size;
        target.quarter_turns = geometry_.GetRotation();
        target.interpolation = Resampler::Resolve(interpolation_, shrinking);
        target.device_pixel_ratio = devicePixelRatio();
    }
    return target;
}

bool PreviewPanel::IsBufferingIndicatorShown() const
{
    return indicator_->isVisible();
}

void PreviewPanel::OpenAnimation(std::optional<KeptFrames> kept)
{
    const LoadedPage& page = shown_[0].page;
    if (!page.image || page.error || page.image->frame_count < 2) {
        return;
    }
    player_.SetMemoryLimit(GetAnimationRoom());  // first: it decides how frames are kept
    player_.Open(page.path, page.image->frame_count, page.size, GetFrameTarget(), std::move(kept));
    UpdateAnimationActions();
    UpdateDebugOverlay();
    emit AnimationChanged();
}

void PreviewPanel::CloseAnimation()
{
    if (!player_.IsOpen()) {
        return;
    }
    const VfsPath path = player_.GetPath();
    std::optional<KeptFrames> kept = player_.Close();
    cache_.SetReserved(0);
    const int index = IndexOf(path);
    if (kept && index >= 0) {
        cache_.SetFrames(ImageCache::KeyFor(pages_.at(index)), std::move(*kept));
    }
    paused_minimized_ = false;
    stepped_ = false;
    UpdateAnimationActions();
    UpdateDebugOverlay();
    emit AnimationChanged();
}

void PreviewPanel::UpdateAnimationTarget()
{
    if (player_.IsOpen()) {
        player_.SetTarget(GetFrameTarget());
    }
}

void PreviewPanel::UpdateAnimationRoom()
{
    if (player_.IsOpen()) {
        player_.SetMemoryLimit(GetAnimationRoom());
    }
}

qint64 PreviewPanel::GetAnimationRoom() const
{
    // The pages around not loaded yet, as large as the page shown in the
    // cache: their preloads keep what is drawn, as the cache keeps it (M12-02:
    // counted with its whole image too, they seemed several times larger,
    // and animations that fit were decoded while playing).
    qint64 page = 0;
    if (index_ >= 0) {
        if (const LoadedPage* cached = cache_.Peek(ImageCache::KeyFor(pages_.at(index_)))) {
            page = ImageCache::BytesOf(*cached);
        }
    }
    const qint64 room =
        cache_.GetMaxBytes() - cache_.GetKeptBytes() - cache_.GetKeptMissing() * page;
    return std::max<qint64>(room, 0);
}

void PreviewPanel::changeEvent(QEvent* event)
{
    QAbstractScrollArea::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && window() == this) {
        OnWindowStateChanged();
    }
}

bool PreviewPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == watched_window_ && event->type() == QEvent::WindowStateChange) {
        OnWindowStateChanged();
    }
    return QAbstractScrollArea::eventFilter(watched, event);
}

void PreviewPanel::showEvent(QShowEvent* event)
{
    QAbstractScrollArea::showEvent(event);
    // The window it is in, minimized: followed by its state changes.
    QWidget* const top = window();
    if (top != this && top != watched_window_) {
        if (watched_window_ != nullptr) {
            watched_window_->removeEventFilter(this);
        }
        watched_window_ = top;
        watched_window_->installEventFilter(this);
    }
}

void PreviewPanel::OnWindowStateChanged()
{
    if (window()->isMinimized()) {
        if (player_.IsPlaying()) {
            paused_minimized_ = true;
            player_.Pause();  // nothing decoded meanwhile either
        }
    } else if (paused_minimized_) {
        paused_minimized_ = false;
        player_.Play();
    }
}

void PreviewPanel::DrawWholeImage(QPainter& painter, const QRectF& target, int turns,
                                  int slot) const
{
    painter.save();
    painter.translate(target.center());
    painter.rotate(90.0 * turns);
    const QSizeF size = turns % 2 != 0 ? target.size().transposed() : target.size();
    painter.drawImage(QRectF(QPointF(-size.width() / 2, -size.height() / 2), size),
                      shown_[slot].page.image->image);
    painter.restore();
}

void PreviewPanel::CreateErrorView()
{
    // Over the viewport and see-through: its background and notices show,
    // and a click beside the text turns the page as anywhere else. The text
    // takes the clicks, to be selected.
    error_view_ = new QWidget(viewport());
    error_view_->setObjectName(QStringLiteral("errorView"));
    error_view_->hide();
    const auto text = [this](const char* name) {
        auto* label = new QLabel(error_view_);
        label->setObjectName(QLatin1String(name));
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setWordWrap(true);
        return label;
    };
    error_icon_ = new QLabel(error_view_);
    error_icon_->setAlignment(Qt::AlignCenter);
    QLabel* title = text("errorTitle");
    title->setText(tr("This image cannot be shown"));
    title->setAlignment(Qt::AlignCenter);
    // In the style sheet: the application's sets the fonts (ui.font_size).
    title->setStyleSheet(QStringLiteral("font-weight: bold;"));
    error_reason_ = text("errorReason");
    error_name_ = text("errorName");
    error_path_ = text("errorPath");
    error_format_ = text("errorFormat");
    error_detail_ = text("errorDetail");

    // The details in a column, in the middle below the title.
    auto* details = new QVBoxLayout;
    for (QLabel* label : {error_reason_, error_name_, error_path_, error_format_, error_detail_}) {
        details->addWidget(label);
    }
    auto* middle = new QHBoxLayout;
    middle->addStretch(1);
    middle->addLayout(details, 4);
    middle->addStretch(1);
    auto* layout = new QVBoxLayout(error_view_);
    layout->addStretch();
    layout->addWidget(error_icon_);
    layout->addWidget(title);
    layout->addSpacing(QFontMetrics(font()).height());
    layout->addLayout(middle);
    layout->addStretch();
}

void PreviewPanel::ShowError(const LoadError& error)
{
    // Drawn now, in the colours of the theme as it is.
    error_icon_->setPixmap(ThemedIcon(QStringLiteral("image-error"))
                               .pixmap(QSize(kErrorIconSize, kErrorIconSize), devicePixelRatio()));
    error_reason_->setText(ReasonText(error));
    error_name_->setText(error.path.GetName());
    error_path_->setText(error.path.ToDisplayString());
    const QString format = FormatAndDecoder(error);
    error_format_->setText(format);
    error_format_->setVisible(!format.isEmpty());
    const QString detail = Detail(error);
    error_detail_->setText(detail);
    error_detail_->setVisible(!detail.isEmpty());
    error_view_->setGeometry(GetViewRect());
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

}  // namespace tsuzuku
