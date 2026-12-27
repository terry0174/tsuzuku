#include "ui/ElidedLabel.h"
#include "ui/PlainText.h"

#include <QEvent>
#include <QFontMetricsF>
#include <QMargins>

#include <cmath>

namespace tsuzuku {

namespace {

constexpr QChar kEllipsis(0x2026);

}  // namespace

ElidedLabel::ElidedLabel(QWidget* parent) : QLabel(parent)
{
    setTextFormat(Qt::PlainText);
    // No indent: a QLabel with a frame (the padding of a style sheet makes
    // one) indents its text by half an "x", which the room asked for and the
    // shortening do not count, and the last letter would be cut off.
    setIndent(0);
}

void ElidedLabel::SetFullText(const QString& text)
{
    if (text == full_text_) {
        return;
    }
    full_text_ = text;
    updateGeometry();
    Elide();
}

void ElidedLabel::SetToolTipText(const QString& text)
{
    tool_tip_text_ = text;
    Elide();
}

QSize ElidedLabel::sizeHint() const
{
    return SizeHintFor(full_text_);
}

QSize ElidedLabel::SizeHintFor(const QString& text) const
{
    // Rounded up: at this width the whole text fits, not a fraction short. As
    // high as a QLabel of one line.
    const QFontMetricsF metrics(font(), this);
    const QSize margins = GetMarginsSize();
    return {margins.width() + static_cast<int>(std::ceil(metrics.horizontalAdvance(text))),
            margins.height() + fontMetrics().height()};
}

QSize ElidedLabel::minimumSizeHint() const
{
    const QFontMetricsF metrics(font(), this);
    const QSize margins = GetMarginsSize();
    const double ellipsis = full_text_.isEmpty() ? 0.0 : metrics.horizontalAdvance(kEllipsis);
    return {margins.width() + static_cast<int>(std::ceil(ellipsis)),
            margins.height() + fontMetrics().height()};
}

void ElidedLabel::changeEvent(QEvent* event)
{
    QLabel::changeEvent(event);
    // Another font or style sheet padding: another size for the text.
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        updateGeometry();
        Elide();
    }
}

void ElidedLabel::resizeEvent(QResizeEvent* event)
{
    QLabel::resizeEvent(event);
    Elide();
}

void ElidedLabel::Elide()
{
    const QFontMetricsF metrics(font(), this);
    const double width = contentsRect().width() - 2 * margin();
    const QString shown = metrics.elidedText(full_text_, Qt::ElideMiddle, width);
    if (shown != text()) {
        QLabel::setText(shown);
    }
    if (!tool_tip_text_.isEmpty()) {
        setToolTip(PlainToolTip(tool_tip_text_));
    } else {
        setToolTip(shown == full_text_ ? QString() : PlainToolTip(full_text_));
    }
}

QSize ElidedLabel::GetMarginsSize() const
{
    const QMargins margins = contentsMargins();
    return {margins.left() + margins.right() + 2 * margin(),
            margins.top() + margins.bottom() + 2 * margin()};
}

}  // namespace tsuzuku
