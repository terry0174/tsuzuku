#include "ui/MemoryUsageView.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

using Part = MemoryEstimate::Part;

constexpr qint64 kMiB = qint64(1) << 20;
constexpr qint64 kGiB = qint64(1) << 30;
// The large numbers, as large as this times the text.
constexpr qreal kNumberScale = 1.8;
// Between two parts of the bar, in the box's colour.
constexpr qreal kGap = 2.0;
// The stripes of a hatched part: at 45 degrees, this far apart and this wide.
constexpr qreal kStripeSpacing = 5.0;
constexpr qreal kStripeWidth = 2.2;

QColor Rgb(QRgb rgb)
{
    return QColor::fromRgb(rgb);
}

struct PartColors {
    QColor dark;
    QColor dark_tint;
    QColor light;
    QColor light_tint;
};

// The design's (docs/milestones/images/M18.5-memory-settings.svg): the first
// six categorical colours in a fixed order, neighbours checked for colour
// blindness; grey for the program, which is no setting. The hatched parts
// keep their colour in the stripes, over a tint: made only lighter, the
// neighbours were too alike.
PartColors ColorsOf(Part part)
{
    switch (part) {
        case Part::Program:
            return {Rgb(0x9A9A9A), {}, Rgb(0x8A8A8A), {}};
        case Part::ThumbnailCache:
            return {Rgb(0x338CED), {}, Rgb(0x257DE0), {}};
        case Part::PageCache:
            return {Rgb(0xE76624), {}, Rgb(0xF47230), {}};
        case Part::ArchiveCache:
            return {Rgb(0x00A888), Rgb(0x275A50), Rgb(0x00B894), Rgb(0xAEE5DA)};
        case Part::Decoding:
            return {Rgb(0xD28E05), Rgb(0x665229), Rgb(0xF2A600), Rgb(0xF6DFAE)};
        case Part::Decompression:
            return {Rgb(0xE24D8B), Rgb(0x6B3E51), Rgb(0xEE7FAC), Rgb(0xF5D4E1)};
        case Part::LargeImages:
            return {Rgb(0x0AAC23), Rgb(0x2A5B32), Rgb(0x008A17), Rgb(0xAED7B4)};
    }
    return {};
}

QLabel* Dimmed(QLabel* label)
{
    label->setProperty("settingNote", true);  // the secondary colour, as the notes
    return label;
}

// A number of the statistics: in the interface's font, as every widget of
// the settings (the style sheet gives it), drawn kNumberScale as large.
class BigNumber : public QLabel {
public:
    using QLabel::QLabel;

    QSize sizeHint() const override
    {
        const QFontMetrics metrics(Scaled());
        return {metrics.horizontalAdvance(text()) + 1, metrics.height()};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        painter.setFont(Scaled());
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(rect(), Qt::AlignLeft | Qt::AlignBottom, text());
    }

private:
    QFont Scaled() const
    {
        QFont scaled = font();
        if (scaled.pointSizeF() > 0) {
            scaled.setPointSizeF(scaled.pointSizeF() * kNumberScale);
        } else {
            scaled.setPixelSize(qRound(scaled.pixelSize() * kNumberScale));
        }
        return scaled;
    }
};

// The legend's items in rows, as many as fit in the width (圖 1: wrapped
// when they do not fit), as tall as that makes them.
class FlowLayout : public QLayout {
public:
    FlowLayout(int horizontal, int vertical) : horizontal_(horizontal), vertical_(vertical) {}
    void SetSpacing(int horizontal, int vertical)
    {
        horizontal_ = horizontal;
        vertical_ = vertical;
        invalidate();
    }
    ~FlowLayout() override
    {
        while (QLayoutItem* item = FlowLayout::takeAt(0)) {
            delete item;
        }
    }

    void addItem(QLayoutItem* item) override { items_.append(item); }
    int count() const override { return int(items_.size()); }
    QLayoutItem* itemAt(int index) const override { return items_.value(index); }
    QLayoutItem* takeAt(int index) override
    {
        return index >= 0 && index < items_.size() ? items_.takeAt(index) : nullptr;
    }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return Arrange(QRect(0, 0, width, 0), false); }
    void setGeometry(const QRect& rect) override
    {
        QLayout::setGeometry(rect);
        Arrange(rect, true);
    }
    // The widest item: narrower, the items are one a row.
    QSize minimumSize() const override
    {
        QSize size;
        for (const QLayoutItem* item : items_) {
            size = size.expandedTo(item->minimumSize());
        }
        const QMargins margins = contentsMargins();
        return size + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
    }
    QSize sizeHint() const override { return minimumSize(); }

private:
    // Places the items in rows within rect (when apply); how tall they are.
    int Arrange(const QRect& rect, bool apply) const
    {
        const QRect area = rect.marginsRemoved(contentsMargins());
        int x = area.x();
        int y = area.y();
        int line = 0;  // the row's height
        for (QLayoutItem* item : items_) {
            const QSize size = item->sizeHint();
            if (x > area.x() && x + size.width() > area.x() + area.width()) {
                x = area.x();
                y += line + vertical_;
                line = 0;
            }
            if (apply) {
                item->setGeometry(QRect(QPoint(x, y), size));
            }
            x += size.width() + horizontal_;
            line = std::max(line, size.height());
        }
        return y + line - rect.y() + contentsMargins().bottom();
    }

    QList<QLayoutItem*> items_;
    int horizontal_;
    int vertical_;
};

}  // namespace

// The parts in a row, each as long as it is large at most.
class MemoryUsageView::Bar : public QWidget {
public:
    explicit Bar(MemoryUsageView* view) : QWidget(view), view_(view)
    {
        setObjectName(QStringLiteral("memoryBar"));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override { return {fontMetrics().averageCharWidth() * 40, Height()}; }
    QSize minimumSizeHint() const override
    {
        return {fontMetrics().averageCharWidth() * 10, Height()};
    }

    // Where each item of the estimate is: empty for a part of nothing.
    QList<QRectF> Rects() const
    {
        const MemoryEstimate& estimate = view_->estimate_;
        QList<QRectF> rects;
        int parts = 0;
        for (const MemoryEstimate::Item& item : estimate.items) {
            parts += item.most > 0 ? 1 : 0;
        }
        const qreal room = width() - kGap * std::max(parts - 1, 0);
        qreal x = 0;
        for (const MemoryEstimate::Item& item : estimate.items) {
            if (item.most <= 0 || estimate.most <= 0) {
                rects.append(QRectF());
                continue;
            }
            const qreal length = room * qreal(item.most) / qreal(estimate.most);
            rects.append(QRectF(x, 0, length, height()));
            x += length + kGap;
        }
        return rects;
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        const bool dark = CurrentTheme().dark;
        const QList<QRectF> rects = Rects();
        for (qsizetype i = 0; i < rects.size(); ++i) {
            if (!rects[i].isEmpty()) {
                PaintPart(painter, rects[i], view_->estimate_.items[i], dark);
            }
        }
    }

    bool event(QEvent* event) override
    {
        if (event->type() != QEvent::ToolTip) {
            return QWidget::event(event);
        }
        const auto* help = static_cast<QHelpEvent*>(event);
        const QList<QRectF> rects = Rects();
        for (qsizetype i = 0; i < rects.size(); ++i) {
            if (rects[i].contains(help->pos())) {
                const MemoryEstimate::Item& item = view_->estimate_.items[i];
                // As rich text, which Qt wraps (plain text it does not: a
                // long line at the largest fonts; R2-U145, M31.5), escaped.
                QToolTip::showText(help->globalPos(),
                                   QStringLiteral("<p>%1 %2<br>%3</p>")
                                       .arg(PartName(item.part).toHtmlEscaped(),
                                            SizeText(item.most).toHtmlEscaped(),
                                            PartDescription(item.part).toHtmlEscaped()),
                                   this, rects[i].toAlignedRect());
                return true;
            }
        }
        QToolTip::hideText();
        event->ignore();
        return true;
    }

private:
    int Height() const { return fontMetrics().height(); }

    MemoryUsageView* view_;
};

// A part's colour in the legend.
class MemoryUsageView::Swatch : public QWidget {
public:
    Swatch(MemoryUsageView* view, qsizetype index) : QWidget(view), view_(view), index_(index)
    {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        const int side = qRound(fontMetrics().height() * 0.7);
        return {side, side};
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        if (index_ >= view_->estimate_.items.size()) {
            return;
        }
        QPainter painter(this);
        PaintPart(painter, QRectF(rect()), view_->estimate_.items[index_], CurrentTheme().dark);
    }

private:
    MemoryUsageView* view_;
    qsizetype index_;
};

MemoryUsageView::MemoryUsageView(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("memoryUsage"));
    computer_ = MemoryEstimate::GetComputerMemory();
    auto* layout = new QVBoxLayout(this);  // its margins: ApplyFontSizes()

    auto* title = new QLabel(tr("Expected use"), this);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    layout->addWidget(title);

    // Usually, at most, the computer's: a caption over a large number.
    auto* numbers = new QHBoxLayout;
    const char* const names[] = {"memoryUsual", "memoryMost", "memoryComputer"};
    const QString captions[] = {tr("Usually"), tr("At most"), tr("This computer")};
    for (int i = 0; i < 3; ++i) {
        auto* column = new QVBoxLayout;
        column->addWidget(Dimmed(new QLabel(captions[i], this)));
        auto* line = new QHBoxLayout;
        auto* number = new BigNumber(this);
        number->setObjectName(QLatin1String(names[i]) + QStringLiteral("Number"));
        auto* unit = Dimmed(new QLabel(this));
        unit->setObjectName(QLatin1String(names[i]) + QStringLiteral("Unit"));
        line->addWidget(number, 0, Qt::AlignBottom);
        line->addWidget(unit, 0, Qt::AlignBottom);
        line->addStretch();
        column->addLayout(line);
        numbers->addLayout(column, 1);
        numbers_ << number;
        units_ << unit;
    }
    layout->addLayout(numbers);

    bar_ = new Bar(this);
    layout->addWidget(bar_);

    // The legend, in the bar's order, as many a row as fit.
    auto* legend = new FlowLayout(0, 0);  // its spacing: ApplyFontSizes()
    legend_layout_ = legend;
    for (int i = 0; i < 7; ++i) {
        auto* item = new QWidget(this);
        auto* item_layout = new QHBoxLayout(item);
        item_layout->setContentsMargins(0, 0, 0, 0);
        auto* swatch = new Swatch(this, i);
        auto* label = new QLabel(this);
        item_layout->addWidget(swatch);
        item_layout->addWidget(label);
        legend->addWidget(item);
        swatches_ << swatch;
        legend_ << label;
    }
    layout->addLayout(legend);

    // In plainer words (R2-U23, docs/milestones/M32-performance-settings.md).
    auto* note = Dimmed(new QLabel(tr("The hatched parts are taken only for a while, mostly "
                                      "when reading archives or large images: At most counts "
                                      "them, Usually does not."),
                                   this));
    note->setWordWrap(true);
    note->setAlignment(Qt::AlignLeft | Qt::AlignTop);  // as the settings' notes
    layout->addWidget(note);

    // Only when at most is more than the computer has.
    warning_ = new QWidget(this);
    warning_->setObjectName(QStringLiteral("memoryWarning"));
    auto* warning_layout = new QHBoxLayout(warning_);
    warning_layout->setContentsMargins(0, 0, 0, 0);
    warning_icon_ = new QLabel(warning_);  // its picture: ApplyFontSizes()
    warning_layout->addWidget(warning_icon_, 0, Qt::AlignTop);
    warning_text_ = new QLabel(warning_);
    warning_text_->setObjectName(QStringLiteral("memoryWarningText"));
    warning_text_->setWordWrap(true);
    warning_layout->addWidget(warning_text_, 1);
    layout->addWidget(warning_);
    warning_->hide();
    ApplyFontSizes();
}

void MemoryUsageView::ApplyFontSizes()
{
    const int line = fontMetrics().height();
    const int margin = line * 2 / 3;
    layout()->setContentsMargins(margin, margin, margin, margin);
    static_cast<FlowLayout*>(legend_layout_)->SetSpacing(line, line / 4);
    warning_icon_->setPixmap(
        style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(line, line));
}

void MemoryUsageView::SetEstimate(const MemoryEstimate& estimate)
{
    estimate_ = estimate;
    Update();
}

void MemoryUsageView::SetComputerMemory(qint64 bytes)
{
    computer_ = bytes;
    Update();
}

std::pair<QString, QString> MemoryUsageView::SplitSize(qint64 bytes)
{
    if (bytes < kGiB) {
        return {QString::number(qRound64(double(bytes) / double(kMiB))), tr("MB")};
    }
    const double gigabytes = double(bytes) / double(kGiB);
    return {QString::number(gigabytes, 'f', gigabytes < 10 ? 1 : 0), tr("GB")};
}

QString MemoryUsageView::SizeText(qint64 bytes)
{
    const auto [number, unit] = SplitSize(bytes);
    return QStringLiteral("%1 %2").arg(number, unit);
}

QString MemoryUsageView::ComputerText(qint64 bytes)
{
    return QStringLiteral("%1 %2").arg(qRound64(double(bytes) / double(kGiB))).arg(tr("GB"));
}

QString MemoryUsageView::PartName(MemoryEstimate::Part part)
{
    switch (part) {
        case Part::Program:
            return tr("Program");
        case Part::ThumbnailCache:
            return tr("Thumbnail cache");
        case Part::PageCache:
            return tr("Page cache");
        case Part::ArchiveCache:
            return tr("Solid archive cache");
        case Part::Decoding:
            return tr("Preparing images");
        case Part::Decompression:
            return tr("Decompression");
        case Part::LargeImages:
            return tr("Large images");
    }
    return QString();
}

QString MemoryUsageView::PartDescription(MemoryEstimate::Part part)
{
    switch (part) {
        case Part::Program:
            return tr(
                "Tsuzuku itself: its windows, the lists of files, what is drawn. Not a "
                "setting.");
        case Part::ThumbnailCache:
            return tr("Thumbnails kept in memory: Thumbnail memory.");
        case Part::PageCache:
            return tr(
                "Pages and animation frames kept in memory: Page memory. The page shown "
                "may go past it.");
        case Part::ArchiveCache:
            return tr(
                "What solid 7z and RAR archives decompressed on the way, only while they "
                "are read: Solid archive memory.");
        case Part::Decoding:
            return tr(
                "The images being prepared at once and the files waiting for them: Memory for "
                "images being prepared.");
        case Part::Decompression:
            return tr(
                "Reading a RAR or 7z archive: up to 256 MB, for the largest dictionaries. "
                "Not a setting.");
        case Part::LargeImages:
            return tr(
                "One image as large as the image size limit allows: what it takes beyond the "
                "memory for images being prepared and Page memory.");
    }
    return QString();
}

QColor MemoryUsageView::PartColor(MemoryEstimate::Part part, bool dark)
{
    const PartColors colors = ColorsOf(part);
    return dark ? colors.dark : colors.light;
}

QColor MemoryUsageView::HatchTint(MemoryEstimate::Part part, bool dark)
{
    const PartColors colors = ColorsOf(part);
    return dark ? colors.dark_tint : colors.light_tint;
}

void MemoryUsageView::PaintPart(QPainter& painter, const QRectF& rect,
                                const MemoryEstimate::Item& item, bool dark)
{
    if (!item.occasional) {
        painter.fillRect(rect, PartColor(item.part, dark));
        return;
    }
    painter.fillRect(rect, HatchTint(item.part, dark));
    painter.save();
    painter.setClipRect(rect);
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(PartColor(item.part, dark), kStripeWidth);
    pen.setCapStyle(Qt::FlatCap);
    painter.setPen(pen);
    // Rising to the right, kStripeSpacing apart across them.
    const qreal step = kStripeSpacing * std::sqrt(2.0);
    for (qreal x = rect.left() - rect.height(); x < rect.right() + step; x += step) {
        painter.drawLine(QPointF(x, rect.bottom()), QPointF(x + rect.height(), rect.top()));
    }
    painter.restore();
}

void MemoryUsageView::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) {
        update();  // the theme's colours
    }
    if (event->type() == QEvent::FontChange) {
        ApplyFontSizes();
    }
}

void MemoryUsageView::paintEvent(QPaintEvent* /*event*/)
{
    // A box, as the design's (圖 1).
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const ThemeColors& theme = CurrentTheme();
    painter.setPen(theme.input_border);
    painter.setBrush(theme.input_background);
    const qreal radius = fontMetrics().height() / 4.0;
    // Within its margins (the settings' rows in from their titles, M32.5-02).
    painter.drawRoundedRect(QRectF(contentsRect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
}

void MemoryUsageView::Update()
{
    const qint64 sizes[] = {estimate_.usual, estimate_.most};
    for (int i = 0; i < 2; ++i) {
        const auto [number, unit] = SplitSize(sizes[i]);
        numbers_[i]->setText(number);
        units_[i]->setText(unit);
    }
    numbers_[2]->setText(computer_ > 0 ? QString::number(qRound64(double(computer_) / double(kGiB)))
                                       : QStringLiteral("?"));
    units_[2]->setText(tr("GB"));
    for (qsizetype i = 0; i < legend_.size(); ++i) {
        const bool known = i < estimate_.items.size();
        legend_[i]->setText(known ? QStringLiteral("%1 %2").arg(PartName(estimate_.items[i].part),
                                                                SizeText(estimate_.items[i].most))
                                  : QString());
        swatches_[i]->update();
    }
    const bool over = computer_ > 0 && estimate_.most > computer_;
    if (over) {
        warning_text_->setText(tr("At most is more than this computer's memory (%1): with the "
                                  "caches full or reading large images, the computer may slow "
                                  "down, and images may not show for lack of memory. Smaller "
                                  "caches avoid it.")
                                   .arg(ComputerText(computer_)));
    }
    warning_->setVisible(over);
    bar_->update();
    updateGeometry();  // taller or shorter: the warning, the legend's rows
}

}  // namespace tsuzuku
