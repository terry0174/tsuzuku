#include "ui/ImageInfoDialog.h"

#include <algorithm>

#include <QClipboard>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHideEvent>
#include <QLocale>
#include <QPushButton>
#include <QScrollBar>
#include <QShowEvent>
#include <QTextEdit>
#include <QTextOption>
#include <QVBoxLayout>

#include "image/AnimationPlayer.h"
#include "image/FormatSniffer.h"
#include "image/ImageLoader.h"
#include "image/Orientation.h"
#include "ui/Appearance.h"
#include "ui/ErrorText.h"
#include "ui/SizeText.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// How the image is stored, turned and mirrored to be upright.
QString OrientationText(Orientation orientation)
{
    switch (orientation) {
        case Orientation::Normal:
            return ImageInfoDialog::tr("Normal");
        case Orientation::FlipHorizontal:
            return ImageInfoDialog::tr("Flipped horizontally");
        case Orientation::Rotate180:
            return ImageInfoDialog::tr("Turned 180°");
        case Orientation::FlipVertical:
            return ImageInfoDialog::tr("Flipped vertically");
        case Orientation::Transpose:
            return ImageInfoDialog::tr("Flipped along the top-left to bottom-right diagonal");
        case Orientation::Rotate90:
            return ImageInfoDialog::tr("Turned 90° clockwise");
        case Orientation::Transverse:
            return ImageInfoDialog::tr("Flipped along the top-right to bottom-left diagonal");
        case Orientation::Rotate270:
            return ImageInfoDialog::tr("Turned 90° counterclockwise");
    }
    return QString();
}

// The colours of the file, where that comes from, and whether they were
// converted to sRGB.
QString ColoursText(const LoadedImage& image)
{
    QString text;
    switch (image.color_source) {
        case LoadedImage::ColorSource::None:
            return ImageInfoDialog::tr("Not given: taken as sRGB");
        case LoadedImage::ColorSource::Decoder:
            return ImageInfoDialog::tr("Converted to sRGB by the decoder");
        case LoadedImage::ColorSource::IccProfile:
            text = ImageInfoDialog::tr("%1 (ICC profile)").arg(image.color_space);
            break;
        case LoadedImage::ColorSource::Declared:
            text = ImageInfoDialog::tr("%1 (declared by the format)").arg(image.color_space);
            break;
    }
    return image.color_converted ? ImageInfoDialog::tr("%1, converted to sRGB").arg(text) : text;
}

// How many times an animation plays as the file says (docs/milestones/
// M12-animation.md); the preview mode loops it unless told not to.
QString PlaysText(int plays)
{
    if (plays == 0) {
        return ImageInfoDialog::tr("Forever");
    }
    return plays == 1 ? ImageInfoDialog::tr("Once") : ImageInfoDialog::tr("%1 times").arg(plays);
}

// How long an animation plays once at 1x, as the preview mode shows its
// frames: those of 10 ms or less for 0.1 s (AnimationPlayer::DisplayMs()).
// Without the frames' times, as the file says (loop_ms, LoadedImage).
QString LoopLengthText(const QList<int>& delays_ms, int loop_ms)
{
    qint64 ms = delays_ms.isEmpty() ? loop_ms : 0;
    bool short_frames = false;
    for (const int delay : delays_ms) {
        ms += AnimationPlayer::DisplayMs(delay, 1.0);
        short_frames = short_frames || delay <= 10;
    }
    const QString seconds = QString::number(static_cast<double>(ms) / 1000.0, 'f', 2);
    return short_frames
               ? ImageInfoDialog::tr("%1 seconds (frames of 10 ms or less are shown for 0.1 s)")
                     .arg(seconds)
               : ImageInfoDialog::tr("%1 seconds").arg(seconds);
}

}  // namespace

ImageInfoDialog::ImageInfoDialog(const ImageLoader& loader, TaskScheduler& scheduler,
                                 QWidget* parent)
    : QDialog(parent), loader_(loader, scheduler)
{
    // Opened by a key, it leaves the keys in the main window: the arrow keys
    // still turn the pages, and the key closes it again (R2-U160, M31.5).
    setAttribute(Qt::WA_ShowWithoutActivating);
    info_ = new QTextEdit(this);
    info_->setObjectName(QStringLiteral("info"));
    info_->setReadOnly(true);
    // Long paths break anywhere rather than widen the window.
    info_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);

    auto* buttons = new QDialogButtonBox(this);
    QPushButton* copy = buttons->addButton(tr("&Copy"), QDialogButtonBox::ActionRole);
    copy->setObjectName(QStringLiteral("copyButton"));
    QPushButton* close = buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    close->setObjectName(QStringLiteral("closeButton"));
    close->setDefault(true);
    connect(copy, &QPushButton::clicked, this, &ImageInfoDialog::OnCopy);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(&loader_, &PageLoader::OriginalLoaded, this, &ImageInfoDialog::OnLoaded);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(info_, 1);
    layout->addWidget(buttons);
    ShowRows();
    FitToFont();
}

void ImageInfoDialog::FitToFont()
{
    // 560 × 440 at the usual size (15 pixels a line), as before.
    resize(SizeInLines(*this, 37, 29));
}

std::optional<VfsPath> ImageInfoDialog::GetImagePath() const
{
    return image_ ? std::optional(image_->path) : std::nullopt;
}

void ImageInfoDialog::SetImage(const std::optional<VfsNode>& image, bool may_download)
{
    // The same file: its path, and its size and date where both nodes have
    // them (a page opened before its folder is listed has neither).
    const auto known = [](const VfsNode& node) {
        return node.size > 0 || node.modified.isValid();
    };
    // Left in the cloud, asked for now: read.
    const bool same = image && image_ && image->path == image_->path &&
                      (!known(*image) || !known(*image_) ||
                       (image->size == image_->size && image->modified == image_->modified)) &&
                      !(in_the_cloud_ && may_download);
    image_ = image;
    if (!same) {
        loaded_ = false;
        in_the_cloud_ = false;
        facts_.clear();
        warnings_.clear();
        if (image_) {
            // Drops the one asked for before. Not downloaded when not asked
            // for (docs/milestones/M31-bug-fixes.md).
            loader_.LoadOriginal(image_->path, std::nullopt, 0, !may_download);
        } else {
            loader_.CancelOriginal();
        }
    }
    ShowRows();
}

bool ImageInfoDialog::IsLoading() const
{
    return image_ && !loaded_;
}

QString ImageInfoDialog::GetText() const
{
    if (!image_) {
        return tr("The current item is not an image");
    }
    QStringList lines;
    for (const Row& row : rows_) {
        lines << (row.first.isEmpty() ? row.second : tr("%1: %2").arg(row.first, row.second));
    }
    if (!warnings_.isEmpty()) {
        lines << tr("Warnings:");
        for (const QString& warning : warnings_) {
            lines << QStringLiteral("  ") + warning;
        }
    }
    return lines.join(u'\n');
}

void ImageInfoDialog::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    emit ShownChanged(true);
}

void ImageInfoDialog::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    if (info_ == nullptr) {
        return;  // being made
    }
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) {
        // Written into the text with the colours and the font of then: again,
        // where it was read.
        QScrollBar* bar = info_->verticalScrollBar();
        const int at = bar->value();
        ShowRows();
        bar->setValue(at);
    }
    if (event->type() == QEvent::FontChange && !isVisible()) {
        FitToFont();  // shown, it keeps the size it has (the user's, perhaps)
    }
}

void ImageInfoDialog::hideEvent(QHideEvent* event)
{
    // Closed: what it shows goes. Hidden by the system (X11's window manager
    // minimizes it with the main window, docs/milestones/M24-core-fixes.md),
    // it stays, and an image loading still shows once loaded.
    if (!event->spontaneous()) {
        loader_.CancelOriginal();
        image_.reset();
        loaded_ = false;
        facts_.clear();
        warnings_.clear();
    }
    QDialog::hideEvent(event);
    emit ShownChanged(false);
}

void ImageInfoDialog::OnLoaded(const LoadedPage& page)
{
    if (!image_ || page.path != image_->path) {
        return;  // another image was given since
    }
    loaded_ = true;
    facts_.clear();
    warnings_.clear();
    if (page.only_in_the_cloud) {
        in_the_cloud_ = true;
        facts_ << Row{QString(), tr("Only in the cloud: downloaded when opened")};
        ShowRows();
        return;
    }
    if (page.image) {
        const LoadedImage& image = *page.image;
        const QString format = FormatName(image.format);
        const QString suffix = QFileInfo(image_->path.GetName()).suffix();
        facts_ << Row{tr("Format"), suffix.isEmpty() || MatchesExtension(image.format, suffix)
                                        ? format
                                        : tr("%1 (the extension is .%2)").arg(format, suffix)};
        facts_ << Row{tr("Size"),
                      tr("%1 × %2 pixels").arg(page.size.width()).arg(page.size.height())};
        if (image.frame_count > 1) {
            facts_ << Row{tr("Frames"), QString::number(image.frame_count)};
            facts_ << Row{tr("Plays"), PlaysText(image.plays)};
            if (!image.delays_ms.isEmpty() || image.loop_ms > 0) {
                facts_ << Row{tr("Length of one loop"),
                              LoopLengthText(image.delays_ms, image.loop_ms)};
            }
        }
        facts_ << Row{tr("Bit depth"), tr("%1 bits per channel").arg(image.bit_depth)};
        facts_ << Row{tr("Colors"), ColoursText(image)};
        facts_ << Row{tr("Orientation"), OrientationText(image.orientation)};
        facts_ << Row{tr("Decoder"), image.decoder};
        facts_ << Row{tr("Time"), tr("Read %1 ms, decode %2 ms")
                                      .arg(page.read_ms, 0, 'f', 1)
                                      .arg(page.decode_ms, 0, 'f', 1)};
        warnings_ = image.warnings;
    } else if (page.error) {
        // As the error placeholder of the preview mode says it.
        const LoadError& error = *page.error;
        facts_ << Row{tr("Error"), ReasonText(error)};
        facts_ << Row{tr("Stage"), StageText(error.stage)};
        if (const QString text = FormatAndDecoder(error); !text.isEmpty()) {
            facts_ << Row{tr("Format and decoder"), text};
        }
        if (const QString text = Detail(error); !text.isEmpty()) {
            facts_ << Row{tr("Message"), text};
        }
    }
    ShowRows();
    emit ImageShown();
}

void ImageInfoDialog::ShowRows()
{
    rows_.clear();
    if (!image_) {
        setWindowTitle(tr("Image Information"));
        info_->setPlainText(GetText());
        return;
    }
    setWindowTitle(tr("Image Information - %1").arg(image_->name));
    rows_ << Row{tr("Name"), image_->name};
    rows_ << Row{tr("Location"), image_->path.ToDisplayString()};
    const QLocale locale;
    if (image_->size > 0) {
        rows_ << Row{tr("File size"),
                     tr("%1 (%2 bytes)")
                         .arg(FileSizeText(image_->size, locale), locale.toString(image_->size))};
    }
    if (image_->modified.isValid()) {
        rows_ << Row{tr("Modified"),
                     locale.toString(image_->modified.toLocalTime(), QLocale::ShortFormat)};
    }
    if (loaded_) {
        rows_ << facts_;
    } else {
        rows_ << Row{QString(), tr("Loading…")};
    }

    // Two columns: the items in the secondary colour, their values. The
    // space between them grows with the font: 3 pixels at the usual size, at
    // 32 points not touching (R3-U05, M31.5).
    const QString label_colour = CurrentTheme().text_secondary.name();
    const QString label_style = QStringLiteral("color:%1; white-space:pre; padding-right:%2px")
                                    .arg(label_colour)
                                    .arg(std::max(3, fontMetrics().height() / 5));
    QString html = QStringLiteral("<table cellspacing=\"0\" cellpadding=\"3\">");
    const auto add = [&html, &label_style](const QString& label, const QString& value) {
        html += QStringLiteral("<tr><td valign=\"top\" style=\"%1\">%2</td><td>%3</td></tr>")
                    .arg(label_style, label.toHtmlEscaped(), value.toHtmlEscaped());
    };
    for (const Row& row : rows_) {
        add(row.first, row.second);
    }
    if (!warnings_.isEmpty()) {
        QStringList escaped;
        for (const QString& warning : warnings_) {
            escaped << warning.toHtmlEscaped();
        }
        html += QStringLiteral("<tr><td valign=\"top\" style=\"%1\">%2</td><td>%3</td></tr>")
                    .arg(label_style, tr("Warnings").toHtmlEscaped(),
                         escaped.join(QStringLiteral("<br>")));
    }
    html += QStringLiteral("</table>");
    info_->setHtml(html);
}

void ImageInfoDialog::OnCopy()
{
    QGuiApplication::clipboard()->setText(GetText());
}

}  // namespace tsuzuku
