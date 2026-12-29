#include "ui/TreeFindBar.h"

#include <QEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMargins>
#include <QResizeEvent>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QToolButton>

#include <algorithm>

#include "ui/Icons.h"

namespace tsuzuku {

namespace {

// Around the parts: the title bar's sides, nothing above (under the
// title), a little room under them before the tree.
constexpr int kSide = 6;
constexpr int kBottom = 6;
constexpr int kSpacing = 1;
// Between the rows, on two (M31.5).
constexpr int kRowSpacing = 2;
// The count from the field's right edge: within its padding (the style
// sheet's QLineEdit); on two rows, from the buttons.
constexpr int kCountInside = 6;
// QLineEditPrivate::horizontalMargin (Qt 6.12): the text from the style's
// contents, at each side.
constexpr int kFieldTextMargin = 2;
// Any width of the field: its frame and padding do not depend on it.
constexpr int kAnyFieldWidth = 1000;

// The longest count the bar keeps room for (M31.5): longer ones are rare
// (a thousand folders matching) and widen it (MinimumWidthChanged()).
QString CountKept()
{
    return QStringLiteral("999/999");
}

// A count's width as label shows it: QLabel's size hint for plain text
// (Qt 6.12, QLabelPrivate::sizeForWidth(), no margin, indent or frame).
int LabelWidth(const QLabel& label, const QString& text)
{
    return label.fontMetrics().boundingRect(0, 0, 2000, 2000, Qt::AlignLeft, text).width();
}

// The style's contents of the field, as QLineEdit::initStyleOption() and
// paintEvent() (Qt 6.12) find them: its text, but the text margins and
// kFieldTextMargin at each side.
QRect FieldContents(const QLineEdit& field)
{
    QStyleOptionFrame option;
    option.initFrom(&field);
    option.rect = QRect(0, 0, kAnyFieldWidth, field.sizeHint().height());
    option.lineWidth =
        field.hasFrame() ? field.style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &option, &field)
                         : 0;
    option.midLineWidth = 0;
    option.state |= QStyle::State_Sunken;
    if (field.isReadOnly()) {
        option.state |= QStyle::State_ReadOnly;
    }
    option.features = QStyleOptionFrame::None;
    return field.style()->subElementRect(QStyle::SE_LineEditContents, &option, &field);
}

enum class BarKey { None, Next, Previous, Older, Newer, Close };

// The keys the bar takes from the field before the window's shortcuts.
BarKey BarKeyOf(const QKeyEvent& key)
{
    const Qt::KeyboardModifiers held = key.modifiers() & ~Qt::KeypadModifier;
    const bool shift = held == Qt::ShiftModifier;
    if (held != Qt::NoModifier && !shift) {
        return BarKey::None;
    }
    switch (key.key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_F3:
            return shift ? BarKey::Previous : BarKey::Next;
        case Qt::Key_Down:
            return shift ? BarKey::None : BarKey::Newer;  // the history (M29.5-07)
        case Qt::Key_Up:
            return shift ? BarKey::None : BarKey::Older;
        case Qt::Key_Escape:
            return shift ? BarKey::None : BarKey::Close;
        default:
            return BarKey::None;
    }
}

}  // namespace

TreeFindBar::TreeFindBar(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("treeFindBar"));
    field_ = new QLineEdit(this);
    field_->setObjectName(QStringLiteral("treeFindField"));
    field_->setToolTip(tr("Find a folder listed in the tree"));
    field_->installEventFilter(this);
    // The count in it, at its right (M29.5-03); a click there is the field's.
    count_ = new QLabel(field_);
    count_->setObjectName(QStringLiteral("treeFindCount"));
    count_->setAttribute(Qt::WA_TransparentForMouseEvents);
    count_->hide();
    // Or under it, on two rows (M31.5).
    count_under_ = new QLabel(this);
    count_under_->setObjectName(QStringLiteral("treeFindCountUnder"));
    count_under_->hide();
    // As typed: an input method's composition is not the text until chosen.
    connect(field_, &QLineEdit::textChanged, this, [this](const QString& text) {
        UpdateButtons();
        PlaceCount();
        emit TextChanged(text);
    });
    // Used as typing pauses (M29.5-07, as M29-06).
    keep_timer_.setSingleShot(true);
    keep_timer_.setInterval(kKeepTextMs);
    connect(&keep_timer_, &QTimer::timeout, this, [this] { UseText(false); });
    // Typed: the history from the newest again, as the thumbnails' (code
    // review).
    connect(field_, &QLineEdit::textEdited, this, [this] {
        history_index_ = -1;
        keep_timer_.start();
    });
    const auto add = [this](const char* name, const char* icon, const QString& tip) {
        auto* button = new QToolButton(this);
        button->setObjectName(QLatin1String(name));
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);  // the keys stay in the field
        button->setIcon(ThemedIcon(QLatin1String(icon)));
        button->setToolTip(tip);
        return button;
    };
    previous_ = add("treeFindPreviousButton", "find-previous", tr("Previous (Shift+Enter)"));
    next_ = add("treeFindNextButton", "find-next", tr("Next (Enter)"));
    close_ = add("treeFindCloseButton", "close", tr("Close (Esc)"));
    connect(previous_, &QToolButton::clicked, this, [this] {
        UseText(true);
        emit PreviousRequested();
    });
    connect(next_, &QToolButton::clicked, this, [this] {
        UseText(true);
        emit NextRequested();
    });
    connect(close_, &QToolButton::clicked, this, &TreeFindBar::CloseRequested);
    UpdateButtons();
    LayOut();
    hide();
}

QString TreeFindBar::GetText() const
{
    return field_->text();
}

void TreeFindBar::Open()
{
    // A find begins: open again (Ctrl+F while open), what was typed is
    // still used (code review).
    if (isHidden()) {
        ForgetUsedText();
    }
    show();
    field_->setFocus(Qt::ShortcutFocusReason);
    field_->selectAll();
}

void TreeFindBar::Close()
{
    ForgetUsedText();
    hide();
    const QSignalBlocker blocker(field_);
    field_->clear();
    counted_ = false;
    PlaceCount();
    SetNoMatch(false);
    UpdateButtons();
}

void TreeFindBar::SetCount(int current, int total)
{
    count_text_ = total <= 0    ? QStringLiteral("0/0")
                  : current > 0 ? QStringLiteral("%1/%2").arg(current).arg(total)
                                : QStringLiteral("-/%1").arg(total);
    counted_ = true;
    PlaceCount();
}

QString TreeFindBar::GetCountText() const
{
    return counted_ && !field_->text().trimmed().isEmpty() ? count_text_ : QString();
}

void TreeFindBar::PlaceCount()
{
    const QString shown = GetCountText();
    count_under_->setText(shown);
    count_under_->setVisible(!one_row_ && !shown.isEmpty());
    count_->setVisible(one_row_ && !shown.isEmpty());
    QMargins margins;
    if (one_row_ && !shown.isEmpty()) {
        count_->setText(shown);
        count_->adjustSize();
        margins.setRight(count_->width() + kCountInside);
        count_->move(field_->width() - count_->width() - kCountInside,
                     (field_->height() - count_->height()) / 2);
    }
    // Only when they change: setting them asks the bar to be laid out again
    // (event()), which places the count again.
    if (field_->textMargins() != margins) {
        field_->setTextMargins(margins);
    }
    // A count longer than kept, or back: the panel as wide as it needs.
    const int minimum = MinimumWidth();
    if (minimum != minimum_width_) {
        minimum_width_ = minimum;
        updateGeometry();
        emit MinimumWidthChanged();
    }
}

int TreeFindBar::GetOneRowWidth() const
{
    ensurePolished();  // the style sheet's padding
    const int text = field_->fontMetrics().horizontalAdvance(QString(kOneRowChars, QChar(0x4E00)));
    const int field = FieldChrome() + text + LabelWidth(*count_, CountKept()) + kCountInside;
    return kSide + field + 3 * kSpacing + ButtonsWidth() + kSide;
}

bool TreeFindBar::hasHeightForWidth() const
{
    return true;
}

int TreeFindBar::heightForWidth(int width) const
{
    return RowsHeight(width >= GetOneRowWidth());
}

QSize TreeFindBar::sizeHint() const
{
    return {GetOneRowWidth(), RowsHeight(true)};
}

QSize TreeFindBar::minimumSizeHint() const
{
    return {MinimumWidth(), RowsHeight(false)};
}

int TreeFindBar::MinimumWidth() const
{
    ensurePolished();
    const QString shown = GetCountText();
    const int count = std::max(LabelWidth(*count_under_, CountKept()),
                               shown.isEmpty() ? 0 : LabelWidth(*count_under_, shown));
    const int under = FieldTextLeft() + count + kCountInside + 2 * kSpacing + ButtonsWidth();
    return kSide + std::max(field_->minimumSizeHint().width(), under) + kSide;
}

int TreeFindBar::RowsHeight(bool one_row) const
{
    const int field = field_->sizeHint().height();
    if (one_row) {
        return std::max(field, ButtonsHeight()) + kBottom;
    }
    return field + kRowSpacing + std::max(ButtonsHeight(), count_under_->fontMetrics().height()) +
           kBottom;
}

int TreeFindBar::FieldTextLeft() const
{
    return FieldContents(*field_).left() + kFieldTextMargin;
}

int TreeFindBar::FieldChrome() const
{
    return kAnyFieldWidth - FieldContents(*field_).width() + 2 * kFieldTextMargin;
}

int TreeFindBar::ButtonsWidth() const
{
    return previous_->sizeHint().width() + next_->sizeHint().width() + close_->sizeHint().width();
}

int TreeFindBar::ButtonsHeight() const
{
    return std::max(
        {previous_->sizeHint().height(), next_->sizeHint().height(), close_->sizeHint().height()});
}

void TreeFindBar::LayOut()
{
    one_row_ = width() >= GetOneRowWidth();
    const int field_height = field_->sizeHint().height();
    const int buttons_height = ButtonsHeight();
    // The buttons from the right, centred in their row (as M29.5's
    // QHBoxLayout placed them); where the room left of them ends.
    const auto place_buttons = [this](int top, int row_height) {
        int right = width() - kSide;
        for (QToolButton* button : {close_, next_, previous_}) {
            const QSize size = button->sizeHint();
            right -= size.width();
            button->setGeometry(right, top + (row_height - size.height()) / 2, size.width(),
                                size.height());
            right -= kSpacing;
        }
        return right;
    };
    if (one_row_) {
        const int row_height = std::max(field_height, buttons_height);
        const int right = place_buttons(0, row_height);
        field_->setGeometry(kSide, (row_height - field_height) / 2, std::max(0, right - kSide),
                            field_height);
    } else {
        field_->setGeometry(kSide, 0, std::max(0, width() - 2 * kSide), field_height);
        const int top = field_height + kRowSpacing;
        const int row_height = std::max(buttons_height, count_under_->fontMetrics().height());
        place_buttons(top, row_height);
        // Where the field's text begins, up to the buttons.
        const int left = kSide + FieldTextLeft();
        count_under_->setGeometry(left, top, std::max(0, previous_->x() - kCountInside - left),
                                  row_height);
    }
    PlaceCount();
}

void TreeFindBar::SetHistory(const QStringList& entries)
{
    history_ = entries;
    history_index_ = -1;
}

void TreeFindBar::StepHistory(int steps)
{
    // An entry as the text shown is passed by (M29-19, as VS Code's find):
    // the text typed is often the newest, used as typing paused. Compared
    // without the spaces around, as kept.
    const QString shown = field_->text().trimmed();
    const QString typed = history_index_ == -1 ? field_->text() : typed_;
    int index = history_index_;
    do {
        index += steps;
        if (index < -1 || index >= int(history_.size())) {
            return;  // past the oldest; or the text typed already
        }
    } while ((index == -1 ? typed.trimmed() : history_.at(index)) == shown);
    if (history_index_ == -1) {
        typed_ = field_->text();
    }
    history_index_ = index;
    // Shown, not typed: not used for the pause, which would put it first.
    keep_timer_.stop();
    field_->setText(index == -1 ? typed_ : history_.at(index));  // TextChanged()
}

void TreeFindBar::UseText(bool always)
{
    keep_timer_.stop();
    const QString text = field_->text().trimmed();
    if (text.isEmpty() || (!always && text == used_)) {
        return;
    }
    QString replacing;
    if (text != used_) {
        // Typed on from the one used on the way, new then: in its place.
        if (used_new_ && !used_.isEmpty() && text.startsWith(used_)) {
            replacing = used_;
        }
        used_new_ = !history_.contains(text);
        used_ = text;
    }
    // With Enter, F3 or an arrow: it stays, not given way to the text typed
    // on from it.
    if (always) {
        used_new_ = false;
    }
    emit TextUsed(text, replacing);
}

void TreeFindBar::ForgetUsedText()
{
    keep_timer_.stop();
    used_.clear();
    used_new_ = false;
    history_index_ = -1;
}

void TreeFindBar::SetNoMatch(bool no_match)
{
    if (no_match == no_match_) {
        return;
    }
    no_match_ = no_match;
    // Framed by the style sheet's QLineEdit[noMatch="true"].
    field_->setProperty("noMatch", no_match);
    field_->style()->unpolish(field_);
    field_->style()->polish(field_);
    field_->update();
    UpdateButtons();
}

void TreeFindBar::SetIconSide(int side)
{
    for (QToolButton* button : {previous_, next_, close_}) {
        button->setIconSize(QSize(side, side));
    }
    updateGeometry();  // its height, one row from where
    LayOut();
}

void TreeFindBar::UpdateButtons()
{
    const bool can_go = !field_->text().trimmed().isEmpty() && !no_match_;
    previous_->setEnabled(can_go);
    next_->setEnabled(can_go);
}

bool TreeFindBar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == field_ && event->type() == QEvent::Resize) {
        PlaceCount();  // at its right still
    }
    // The field left (not for a menu or another window): its text used.
    if (watched == field_ && event->type() == QEvent::FocusOut && !isHidden()) {
        const Qt::FocusReason reason = static_cast<QFocusEvent*>(event)->reason();
        if (reason != Qt::PopupFocusReason && reason != Qt::ActiveWindowFocusReason) {
            UseText(false);
        }
    }
    if (watched == field_ &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        const BarKey key = BarKeyOf(*static_cast<QKeyEvent*>(event));
        if (key != BarKey::None) {
            if (event->type() == QEvent::ShortcutOverride) {
                event->accept();  // a key press follows: no shortcut
                return true;
            }
            switch (key) {
                case BarKey::Next:
                    UseText(true);
                    emit NextRequested();
                    break;
                case BarKey::Previous:
                    UseText(true);
                    emit PreviousRequested();
                    break;
                case BarKey::Older:
                    StepHistory(1);
                    break;
                case BarKey::Newer:
                    StepHistory(-1);
                    break;
                default:
                    emit CloseRequested();
                    break;
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

bool TreeFindBar::event(QEvent* event)
{
    // As a layout would (code review): a part's size changed apart from the
    // bar (the style sheet restyles the widgets in no order when the font
    // size changes), or the bar shown after its parts changed while it was
    // closed: its parts placed again, the panel told its height.
    if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) {
        updateGeometry();
        LayOut();
    }
    return QWidget::event(event);
}

void TreeFindBar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    LayOut();
}

void TreeFindBar::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    // Its parts larger or smaller: one row from another width.
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        updateGeometry();
        LayOut();
    }
}

}  // namespace tsuzuku
