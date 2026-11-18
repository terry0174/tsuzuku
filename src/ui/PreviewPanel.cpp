#include "ui/PreviewPanel.h"

#include <QColor>
#include <QEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QPainter>
#include <QResizeEvent>

#include <algorithm>

#include "vfs/ContentNavigator.h"

namespace tsuzuku {

PreviewPanel::PreviewPanel(ContentNavigator& navigator, const ImageLoader& loader,
                           TaskScheduler& scheduler, QWidget* parent)
    : QAbstractScrollArea(parent), navigator_(navigator), loader_(loader, scheduler)
{
    setObjectName(QStringLiteral("previewPanel"));
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    loading_delay_.setSingleShot(true);
    loading_delay_.setInterval(kLoadingNoticeDelayMs);
    connect(&loading_delay_, &QTimer::timeout, this, &PreviewPanel::OnLoadingDelayElapsed);
    connect(&loader_, &PageLoader::PageLoaded, this, &PreviewPanel::OnPageLoaded);
    connect(&loader_, &PageLoader::PageScaled, this, &PreviewPanel::OnPageScaled);
    connect(&navigator_, &ContentNavigator::LocationChanged, this,
            &PreviewPanel::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &PreviewPanel::OnItemsReady);
    pages_ = navigator_.GetImages();
}

void PreviewPanel::ShowPage(const VfsPath& path)
{
    path_ = path;
    index_ = IndexOf(path);
    Load();
    emit PageChanged();
}

void PreviewPanel::Reload()
{
    if (!path_.host.isEmpty()) {
        Load();
    }
}

void PreviewPanel::Clear()
{
    loader_.Cancel();
    loading_delay_.stop();
    notice_.clear();
    path_ = VfsPath();
    index_ = -1;
    page_ = LoadedPage();
    scaled_ = QImage();
    requested_size_ = QSize();
    geometry_.SetPage(QSize());
    viewport()->update();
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
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        emit LeaveRequested();
        event->accept();
        return;
    }
    QAbstractScrollArea::keyPressEvent(event);
}

void PreviewPanel::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), palette().color(QPalette::Base));
    DrawPage(painter);
    DrawNotice(painter);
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
    emit PageChanged();
}

void PreviewPanel::OnItemsReady()
{
    const int before = index_;
    pages_ = navigator_.GetImages();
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
    emit PageChanged();
}

void PreviewPanel::OnPageLoaded(const LoadedPage& page)
{
    loading_delay_.stop();
    notice_.clear();
    page_ = page;
    scaled_ = page_.scaled;
    page_.scaled = QImage();  // kept once, in scaled_
    scaled_turns_ = 0;
    requested_size_ = QSize();
    geometry_.SetPage(page_.image ? page_.image->image.size() : QSize());
    ScaleIfNeeded();  // the window changed while the page was loading
    viewport()->update();
    emit PageShown();
}

void PreviewPanel::OnPageScaled(const QImage& image, int quarter_turns, QSize size)
{
    if (!page_.image || quarter_turns != geometry_.GetRotation() ||
        size != geometry_.GetScaledSize()) {
        return;  // for a size before: a newer one was asked for
    }
    // Null when memory ran out: the page is drawn from the whole image.
    scaled_ = image;
    scaled_turns_ = quarter_turns;
    viewport()->update();
}

void PreviewPanel::OnLoadingDelayElapsed()
{
    if (loader_.IsLoading()) {
        notice_ = tr("Loading…");
        viewport()->update();
    }
}

void PreviewPanel::Load()
{
    // The loader scales the page for the viewport as it is now.
    geometry_.SetViewport(viewport()->size(), devicePixelRatio());
    loader_.Load(path_, geometry_);
    requested_size_ = QSize();
    loading_delay_.start();
}

void PreviewPanel::UpdateViewport()
{
    geometry_.SetViewport(viewport()->size(), devicePixelRatio());
    ScaleIfNeeded();
    viewport()->update();
}

void PreviewPanel::ScaleIfNeeded()
{
    if (!page_.image || geometry_.GetScale() >= 1.0) {
        return;  // drawn from the whole image
    }
    const QSize size = geometry_.GetScaledSize();
    const int turns = geometry_.GetRotation();
    const bool drawn = !scaled_.isNull() && scaled_.size() == size && scaled_turns_ == turns;
    const bool asked = requested_size_ == size && requested_turns_ == turns;
    if (drawn || asked) {
        return;
    }
    requested_size_ = size;
    requested_turns_ = turns;
    loader_.Scale(page_.image->image, turns, size);
}

int PreviewPanel::IndexOf(const VfsPath& path) const
{
    for (int i = 0; i < GetPageCount(); ++i) {
        if (pages_.at(i).path == path) {
            return i;
        }
    }
    return -1;
}

void PreviewPanel::DrawPage(QPainter& painter) const
{
    if (!page_.image) {
        if (page_.error) {
            // Until the error placeholder (docs/milestones/M7-preview-mode.md, 圖 5).
            painter.setPen(palette().color(QPalette::WindowText));
            painter.drawText(viewport()->rect(), Qt::AlignCenter, tr("This image cannot be shown"));
        }
        return;
    }
    const QRectF target = geometry_.GetPageRect();
    const int turns = geometry_.GetRotation();
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (!scaled_.isNull() && scaled_turns_ == turns) {
        if (scaled_.size() == geometry_.GetScaledSize()) {
            // Scaled for the screen: drawn 1:1, on whole physical pixels.
            QImage image = scaled_;
            image.setDevicePixelRatio(devicePixelRatio());
            painter.drawImage(target.topLeft(), image);
        } else {
            // Scaled for a size before, stretched until the new one arrives.
            painter.drawImage(target, scaled_);
        }
    } else {
        // At 100% or more, or turned since it was scaled: from the whole
        // image, of which only the part in view is drawn.
        painter.translate(target.center());
        painter.rotate(90.0 * turns);
        const QSizeF size = turns % 2 != 0 ? target.size().transposed() : target.size();
        painter.drawImage(QRectF(QPointF(-size.width() / 2, -size.height() / 2), size),
                          page_.image->image);
    }
    painter.restore();
}

void PreviewPanel::DrawNotice(QPainter& painter) const
{
    if (notice_.isEmpty()) {
        return;
    }
    // Light text on a translucent dark box below the middle, readable over
    // any page (docs/milestones/M7-preview-mode.md, 圖 4).
    const QFontMetrics metrics(font());
    const int padding = metrics.height() / 2;
    QRect box(0, 0, metrics.horizontalAdvance(notice_) + 4 * padding,
              metrics.height() + 2 * padding);
    box.moveCenter(QPoint(viewport()->width() / 2, viewport()->height() * 3 / 4));
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 160));
    painter.drawRoundedRect(box, padding, padding);
    painter.setPen(Qt::white);
    painter.drawText(box, Qt::AlignCenter, notice_);
    painter.restore();
}

}  // namespace tsuzuku
