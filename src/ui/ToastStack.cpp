#include "ui/ToastStack.h"

#include <QCoreApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QGraphicsOpacityEffect>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QTextLayout>
#include <QTimer>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <functional>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

constexpr int kMargin = 12;  // from the edges of the content
constexpr int kSpacing = 6;  // between two
constexpr int kPaddingX = 12;
constexpr int kPaddingY = 8;
constexpr qreal kRadius = 6;
// The left edge, thicker than the others (M16), at least this thick: two
// fifths of a line with a larger font (M16-04, the owner: twice as thick as
// at first). The text this far from it.
constexpr int kLeftEdgeWidth = 8;
constexpr int kLeftEdgeGap = 8;
constexpr int kFadeMs = 200;
// The width of the text of each, in average characters of the font: about
// half the room of a window, for a name to be read (the owner's choice: one
// width for all, M9.5-03). Not narrower than a few words in a small window.
constexpr int kTextChars = 48;
constexpr int kMinTextChars = 12;

}  // namespace

// One hint: its text on the theme's colours of a tooltip, in lines when it is
// long. A timed one fades out when its time is up; a click removes any.
class Toast : public QWidget {
public:
    Toast(const QString& text, QWidget* parent) : QWidget(parent), text_(text)
    {
        setObjectName(QStringLiteral("toast"));
        setAccessibleName(text);
        setCursor(Qt::PointingHandCursor);  // a click removes it
        opacity_ = new QGraphicsOpacityEffect(this);
        opacity_->setOpacity(1.0);
        setGraphicsEffect(opacity_);
        fade_ = new QPropertyAnimation(opacity_, "opacity", this);
        fade_->setDuration(kFadeMs);
        fade_->setStartValue(1.0);
        fade_->setEndValue(0.0);
        connect(fade_, &QPropertyAnimation::finished, this, [this] { Done(); });
        timer_.setSingleShot(true);
        // As long as asked on every platform: a coarse timer (the default)
        // may end 5 % early or late on macOS and Linux.
        timer_.setTimerType(Qt::PreciseTimer);
        connect(&timer_, &QTimer::timeout, this, [this] { fade_->start(); });
    }

    const QString& GetText() const { return text_; }
    ToastStack::Lifetime GetLifetime() const { return lifetime_; }
    int GetRemainingMs() const { return timer_.isActive() ? timer_.remainingTime() : -1; }

    // Shown at full strength from now: a timed one for timed_ms.
    void Start(ToastStack::Lifetime lifetime, int timed_ms)
    {
        lifetime_ = lifetime;
        fade_->stop();
        opacity_->setOpacity(1.0);
        if (lifetime == ToastStack::Lifetime::Timed) {
            timer_.start(timed_ms);
        } else {
            timer_.stop();
        }
    }

    // Dropped from the stack: it neither fades nor tells any more.
    void Stop()
    {
        stopped_ = true;
        timer_.stop();
        fade_->stop();
    }

    // Of the one width (narrower when max_width, the content's room, is),
    // the text from the left; as high as its lines.
    void Fit(int max_width)
    {
        ensurePolished();  // the font of the style sheet
        const int average = QFontMetrics(font()).averageCharWidth();
        const int padding = TextLeft() + kPaddingX;  // beside the text
        const int width = std::clamp(max_width, average * kMinTextChars + padding,
                                     average * kTextChars + padding);
        QTextLayout layout;
        const qreal height = LayOut(layout, width - padding);
        setFixedSize(width, int(std::ceil(height)) + 2 * kPaddingY);
    }

    std::function<void()> on_done;  // faded out, or clicked

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        const ThemeColors& colors = CurrentTheme();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(colors.tooltip_border, 1));
        painter.setBrush(colors.tooltip_background);
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
        // The left edge thicker, in the colour of the others: the text reads
        // from there, also short in the one width (M16, the owner; M16-03:
        // the accent colour before).
        QPainterPath outline;
        outline.addRoundedRect(QRectF(rect()), kRadius, kRadius);
        painter.save();
        painter.setClipPath(outline);
        painter.fillRect(QRect(0, 0, LeftEdge(), height()), colors.tooltip_border);
        painter.restore();
        QTextLayout layout;
        LayOut(layout, std::max(1, width() - TextLeft() - kPaddingX));
        painter.setPen(colors.text);
        layout.draw(&painter, QPointF(TextLeft(), kPaddingY));
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        pressed_ = true;
        event->accept();
    }

    // To what is under it: the page scrolls on under a hint (R2-U109,
    // M31.5). Qt hands the wheel on to the parents only, and the page under
    // it is not one.
    void wheelEvent(QWheelEvent* event) override
    {
        const QPointF global = event->globalPosition();
        setAttribute(Qt::WA_TransparentForMouseEvents);
        QWidget* under = window()->childAt(window()->mapFromGlobal(global).toPoint());
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
        for (QWidget* widget = under; widget != nullptr;
             widget = widget->isWindow() ? nullptr : widget->parentWidget()) {
            QWheelEvent wheel(widget->mapFromGlobal(global), global, event->pixelDelta(),
                              event->angleDelta(), event->buttons(), event->modifiers(),
                              event->phase(), event->inverted(), event->source(),
                              event->pointingDevice());
            wheel.setTimestamp(event->timestamp());
            QCoreApplication::sendEvent(widget, &wheel);
            if (wheel.isAccepted()) {
                event->accept();
                return;
            }
        }
        event->ignore();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        event->accept();
        const bool click = pressed_ && rect().contains(event->position().toPoint());
        pressed_ = false;
        if (click) {
            Done();
        }
    }

private:
    // The thickness of the left edge, and where the text starts after it.
    int LeftEdge() const { return std::max(kLeftEdgeWidth, QFontMetrics(font()).height() * 2 / 5); }
    int TextLeft() const { return LeftEdge() + kLeftEdgeGap; }

    // The text in lines of width from the top left; their height.
    qreal LayOut(QTextLayout& layout, qreal width) const
    {
        layout.setText(text_);
        layout.setFont(font());
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);  // names without spaces
        layout.setTextOption(option);
        layout.beginLayout();
        qreal height = 0;
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(width);
            line.setPosition(QPointF(0, height));
            height += line.height();
        }
        layout.endLayout();
        return height;
    }

    void Done()
    {
        if (!stopped_ && on_done) {
            on_done();
        }
    }

    QString text_;
    ToastStack::Lifetime lifetime_ = ToastStack::Lifetime::Timed;
    QTimer timer_;
    QGraphicsOpacityEffect* opacity_ = nullptr;
    QPropertyAnimation* fade_ = nullptr;
    bool pressed_ = false;
    bool stopped_ = false;
};

ToastStack::ToastStack(QWidget* anchor, QObject* parent) : QObject(parent), anchor_(anchor)
{
    anchor->installEventFilter(this);
}

ToastStack::~ToastStack()
{
    // Deleted with their parent when it goes first (each leaves the list as
    // it is destroyed); otherwise here.
    const QList<Toast*> toasts = toasts_;
    toasts_.clear();
    qDeleteAll(toasts);
}

void ToastStack::Show(const QString& text, Lifetime lifetime)
{
    if (anchor_ == nullptr || anchor_->parentWidget() == nullptr || text.isEmpty()) {
        return;
    }
    if (Toast* shown = Find(text)) {
        // Not twice: in its place, its time over, the longer lifetime.
        shown->Start(std::max(shown->GetLifetime(), lifetime), timed_ms_);
        return;
    }
    auto* toast = new Toast(text, anchor_->parentWidget());
    toast->on_done = [stack = QPointer<ToastStack>(this), toast] {
        if (stack != nullptr) {
            stack->Drop(toast);
        }
    };
    connect(toast, &QObject::destroyed, this, [this, toast] { toasts_.removeOne(toast); });
    toasts_.append(toast);
    while (toasts_.size() > kMaxCount) {
        // The oldest timed one; one that stays only if all of them do.
        const auto timed = std::find_if(toasts_.cbegin(), toasts_.cend(), [](const Toast* shown) {
            return shown->GetLifetime() == Lifetime::Timed;
        });
        Drop(timed != toasts_.cend() ? *timed : toasts_.first());
    }
    Layout();
    toast->show();
    toast->raise();
    toast->Start(lifetime, timed_ms_);
}

void ToastStack::SetLeftRoom(int pixels)
{
    left_room_ = pixels;
    Layout();
}

void ToastStack::Remove(const QString& text)
{
    if (Toast* toast = Find(text)) {
        Drop(toast);
    }
}

void ToastStack::ClearHints()
{
    const QList<Toast*> toasts = toasts_;
    for (Toast* toast : toasts) {
        if (toast->GetLifetime() == Lifetime::Timed) {
            Drop(toast);
        }
    }
}

void ToastStack::Raise()
{
    for (Toast* toast : toasts_) {
        toast->raise();
    }
}

QStringList ToastStack::GetTexts() const
{
    QStringList texts;
    for (const Toast* toast : toasts_) {
        texts << toast->GetText();
    }
    return texts;
}

QList<QWidget*> ToastStack::GetToasts() const
{
    QList<QWidget*> toasts;
    for (Toast* toast : toasts_) {
        toasts << toast;
    }
    return toasts;
}

int ToastStack::GetRemainingMs(const QString& text) const
{
    const Toast* toast = Find(text);
    return toast != nullptr ? toast->GetRemainingMs() : -1;
}

bool ToastStack::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == anchor_ && (event->type() == QEvent::Resize || event->type() == QEvent::Move)) {
        Layout();
    }
    return QObject::eventFilter(watched, event);
}

Toast* ToastStack::Find(const QString& text) const
{
    for (Toast* toast : toasts_) {
        if (toast->GetText() == text) {
            return toast;
        }
    }
    return nullptr;
}

void ToastStack::Drop(Toast* toast)
{
    if (!toasts_.removeOne(toast)) {
        return;  // dropped already
    }
    toast->Stop();
    toast->hide();
    toast->deleteLater();
    Layout();
}

void ToastStack::Layout()
{
    if (anchor_ == nullptr) {
        return;
    }
    // From the bottom-right corner up, the newest first.
    const QRect area = anchor_->geometry();
    const int right = area.x() + area.width() - kMargin;
    int bottom = area.y() + area.height() - kMargin;
    for (auto it = toasts_.crbegin(); it != toasts_.crend(); ++it) {
        Toast* toast = *it;
        toast->Fit(area.width() - 2 * kMargin - left_room_);
        toast->move(right - toast->width(), bottom - toast->height());
        bottom -= toast->height() + kSpacing;
    }
}

}  // namespace tsuzuku
