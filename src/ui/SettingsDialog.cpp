#include "ui/SettingsDialog.h"
#include "ui/PlainText.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMargins>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QRect>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpacerItem>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStyle>
#include <QStyleOption>
#include <QStylePainter>
#include <QTextLayout>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <tuple>
#include <utility>

#include "archive/FilenameDecoder.h"
#include "core/AnimationSpeed.h"
#include "core/DoublePageAnimation.h"
#include "core/KeyboardShortcutManager.h"
#include "core/MemoryEstimate.h"
#include "core/MouseInput.h"
#include "core/PageBackground.h"
#include "core/PerformancePreset.h"
#include "core/ReadingDirection.h"
#include "core/ReadingLayout.h"
#include "core/SettingSteps.h"
#include "core/Settings.h"
#include "core/UiLanguage.h"
#include "diagnostics/LogCategories.h"
#include "image/AnimationPlayer.h"
#include "ui/AnimationText.h"
#include "ui/Appearance.h"
#include "ui/CategoryList.h"
#include "ui/DirectionPicture.h"
#include "ui/InterfaceStyle.h"
#include "ui/InterpolationText.h"
#include "ui/MemoryUsageView.h"
#include "ui/OverlayScrollBar.h"
#include "ui/ShortcutsPage.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// The font sizes typed, in points, as the settings clamp them; the usual ones
// in the list (M16: 0 is the system's, the list's first item).
constexpr int kSmallestFontSize = 8;
constexpr int kLargestFontSize = 32;
constexpr std::initializer_list<int> kUsualFontSizes{8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32};
// The reading mode's usual most widths, in pixels (M16: 0 is no limit).
constexpr std::initializer_list<int> kUsualReadingMaxWidths{1000, 1200, 1400, 1600, 2000, 2400};
// The custom scale in percent, as Settings::SetPreviewCustomScale() clamps it:
// the range of the zoom steps (PageGeometry::kMinScale to kMaxScale, M14).
constexpr int kSmallestCustomScale = 10;
constexpr int kLargestCustomScale = 800;
// The reading mode's most pixels and gap, as the settings clamp them (M14).
constexpr int kSmallestReadingMaxWidth = 100;
constexpr int kLargestReadingMaxWidth = 20000;
constexpr int kLargestReadingPageGap = 100;
// The double page's threshold of wide pages, width ÷ height, as the settings
// clamp it (M27).
constexpr double kSmallestWidePageRatio = 1.0;
constexpr double kLargestWidePageRatio = 2.0;

// A number chosen among steps: a slider with the value next to it. Dragging
// shows the value only; it is applied when the slider is released, or at
// once with the keys. A value between the steps (from settings.json) is shown
// as it is, the slider at the nearest step, until the slider moves.
class StepSlider : public QWidget {
public:
    StepSlider(const QString& name, std::span<const int> steps, int value,
               std::function<QString(int)> text, std::function<void(int)> changed, QWidget* parent)
        : QWidget(parent),
          steps_(steps),
          text_(std::move(text)),
          changed_(std::move(changed)),
          value_(value)
    {
        slider_ = new QSlider(Qt::Horizontal, this);
        slider_->setObjectName(name + QStringLiteral("Slider"));
        slider_->setRange(0, static_cast<int>(steps.size()) - 1);
        slider_->setPageStep(1);
        slider_->setTickPosition(QSlider::TicksBelow);
        slider_->setTickInterval(1);
        slider_->setTracking(false);
        slider_->setValue(NearestStepIndex(steps, value));
        label_ = new QLabel(text_(value), this);
        label_->setObjectName(name + QStringLiteral("Value"));
        // As wide as the widest value, so that the slider does not jump.
        SetValueWidth(ValueWidth());
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(slider_, 1);
        layout->addWidget(label_);
        setFocusProxy(slider_);
        // Taking it as the slider does: the key of the row's label gives the
        // focus only to a control that takes it, not through a proxy.
        setFocusPolicy(slider_->focusPolicy());
        connect(slider_, &QSlider::sliderMoved, this,
                [this](int index) { label_->setText(text_(steps_[index])); });
        // Let go where it was, the value stays: so does its text (M23: a
        // value between the steps showed the step it was at). Moved, the
        // value follows (valueChanged(), after this).
        connect(slider_, &QSlider::sliderReleased, this,
                [this] { label_->setText(text_(value_)); });
        connect(slider_, &QSlider::valueChanged, this, [this](int index) {
            value_ = steps_[index];
            label_->setText(text_(value_));
            changed_(value_);
        });
    }

    // Shows value, a step, and applies it as moving the slider there does;
    // nothing when it is shown already. Also from a value between the steps
    // whose nearest step it is.
    void SetValue(int value)
    {
        if (value == value_) {
            return;
        }
        const int index = NearestStepIndex(steps_, value);
        if (slider_->value() != index) {
            slider_->setValue(index);  // valueChanged() applies it
            return;
        }
        value_ = value;
        label_->setText(text_(value_));
        changed_(value_);
    }

    // Shows value as SetValue() does, without applying it: the caller
    // applies it with others (a preset, docs/milestones/
    // M32-performance-settings.md).
    void ShowValue(int value)
    {
        value_ = value;
        const QSignalBlocker blocker(slider_);
        slider_->setValue(NearestStepIndex(steps_, value));
        label_->setText(text_(value_));
    }

    // The value's text again, which another setting decides too (the
    // frames at once, by the decoding threads).
    void UpdateText() { label_->setText(text_(value_)); }

    // The width the value takes at most, in the current font: the widest
    // step, or the value shown when it is between the steps. Measured as
    // QLabel measures its text for its size hint: where the font's widths
    // have fractions (Linux), that is a pixel more than the advance at times,
    // and the value would be wider than the others. In the slider's font,
    // the value's: the style sheet gives the interface's font to the value
    // after the slider, whose font change measures it (M15).
    int ValueWidth() const
    {
        const QFontMetrics metrics = fontMetrics();
        const auto width = [&metrics](const QString& text) {
            return metrics.boundingRect(QRect(0, 0, 2000, 2000), Qt::AlignLeft, text).width();
        };
        int widest = width(label_->text());
        for (const int step : steps_) {
            widest = std::max(widest, width(text_(step)));
        }
        return widest;
    }
    void SetValueWidth(int width) { label_->setMinimumWidth(width); }
    // What a new font does: by default, the value takes the width it needs;
    // the sliders of a page that line up all take the widest.
    void SetOnFontChange(std::function<void()> on_font_change)
    {
        on_font_change_ = std::move(on_font_change);
    }

protected:
    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() != QEvent::FontChange) {
            return;
        }
        if (on_font_change_) {
            on_font_change_();
        } else {
            SetValueWidth(ValueWidth());
        }
    }

private:
    std::span<const int> steps_;
    std::function<QString(int)> text_;
    std::function<void(int)> changed_;
    std::function<void()> on_font_change_;
    QSlider* slider_ = nullptr;
    QLabel* label_ = nullptr;
    int value_;  // shown, and in the settings
};

// Puts the text of a spin box or an editable list where a label beside it
// puts the same text, whatever its font (M22-01). QLineEdit centres the
// height of the text's bounding rectangle, then sets it on its font's
// baseline: text from a fallback font (Chinese on Linux, where the font has
// none) is taller, and so it sat 3 pixels higher than the labels; digits did
// not. A label (QPainter) centres the text's line, a fallback font's height
// included. At the top, with a margin above that puts the baseline where a
// label's is (taken back below, so that the box keeps its size), worked out
// again when the text changes.
class TextAsInALabel : public QObject {
public:
    explicit TextAsInALabel(QLineEdit* edit) : QObject(edit), edit_(edit)
    {
        edit->installEventFilter(this);
        connect(edit, &QLineEdit::textChanged, this, &TextAsInALabel::Update);
        Update();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        switch (event->type()) {
            case QEvent::Resize:
            case QEvent::FontChange:
            case QEvent::StyleChange:
            case QEvent::Polish:
                Update();
                break;
            default:
                break;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void Update()
    {
        // The rectangle QLineEdit puts its text in, without margins.
        QStyleOptionFrame panel;
        panel.initFrom(edit_);
        panel.rect = edit_->contentsRect();
        panel.lineWidth = edit_->hasFrame() ? edit_->style()->pixelMetric(
                                                  QStyle::PM_DefaultFrameWidth, &panel, edit_)
                                            : 0;
        panel.midLineWidth = 0;
        panel.state |= QStyle::State_Sunken;
        const QRect text =
            edit_->style()->subElementRect(QStyle::SE_LineEditContents, &panel, edit_);
        // The line of the text shown, as QPainter lays it out and centres it
        // in a label (qt_format_text()): the font's leading above it, rounded
        // up; drawn on the nearest whole pixel.
        const QString shown = edit_->displayText();
        QTextLayout layout(shown.isEmpty() ? QStringLiteral(" ") : shown, edit_->font(), edit_);
        layout.beginLayout();
        const QTextLine line = layout.createLine();
        layout.endLayout();
        const int leading = qCeil(QFontMetricsF(edit_->font(), edit_).leading());
        const qreal height = leading + line.ascent() + line.descent();
        const int baseline = qRound((text.height() - height) / 2 + leading + line.ascent());
        // At the top, QLineEdit puts the font's baseline a pixel and the
        // font's ascent below the top of the text's rectangle.
        const int top = baseline - 1 - edit_->fontMetrics().ascent();
        const QMargins margins(0, top, 0, -top);
        if (edit_->textMargins() != margins) {
            edit_->setTextMargins(margins);
        }
        const Qt::Alignment alignment =
            (edit_->alignment() & ~Qt::AlignVertical_Mask) | Qt::AlignTop;
        if (edit_->alignment() != alignment) {
            edit_->setAlignment(alignment);
        }
    }

    QLineEdit* edit_;
};

// A number typed or chosen (M16, the owner): an editable list, its first
// item the special value 0 (the system's size, no limit), then the usual
// values. A number typed in the range applies with Enter or on leaving the
// box; anything else goes back to the value shown. A click into it selects
// its whole text, to be typed over; up and down from a value typed go to the
// nearest of the list. The spin box before took no digit after its special
// text, and went back to it only step by step.
class NumberCombo : public QComboBox {
public:
    // text: how a value is shown ("12 pt"); minimum, maximum: what is typed.
    NumberCombo(const QString& special, std::initializer_list<int> usual, int minimum, int maximum,
                std::function<QString(int)> text, QWidget* parent)
        : QComboBox(parent), minimum_(minimum), maximum_(maximum), text_(std::move(text))
    {
        setEditable(true);
        setInsertPolicy(QComboBox::NoInsert);  // a value typed is not added
        setCompleter(nullptr);                 // "1" stays 1, not "10 pt"
        addItem(special, 0);
        for (const int value : usual) {
            addItem(text_(value), value);
        }
        // Wide enough for the largest typed too, not only those of the list.
        setMinimumContentsLength(int(text_(maximum).size()));
        Show(0);
        connect(lineEdit(), &QLineEdit::editingFinished, this,
                [this] { Commit(Parse(lineEdit()->text())); });
        // Chosen in the list, with the keys, or set: as any list of the
        // settings.
        connect(this, &QComboBox::currentIndexChanged, this, [this](int index) {
            if (index >= 0) {
                Commit(itemData(index).toInt());
            }
        });
        lineEdit()->installEventFilter(this);  // the release of a click into it
    }

    int GetValue() const { return value_; }
    // Shows value; applies it (on_changed) when it is another, as the user's.
    void SetValue(int value) { Commit(value); }
    // Shows the value again, dropping what was typed; false when it was
    // shown already (M23-02).
    bool Revert()
    {
        const QString typed = currentText();
        Show(value_);
        return currentText() != typed;
    }

    std::function<void(int)> on_changed;

    void showPopup() override
    {
        select_on_release_ = false;  // the click was on the arrow
        QComboBox::showPopup();
    }

    // As tall as a spin box of its font, which with its text placed as a
    // spin box's (InterfaceStyle) lines them up in a row (M21-R2): a list
    // is a pixel shorter or taller, its text a pixel higher.
    QSize sizeHint() const override { return WithSpinBoxHeight(QComboBox::sizeHint()); }
    QSize minimumSizeHint() const override
    {
        return WithSpinBoxHeight(QComboBox::minimumSizeHint());
    }

    // Its frame drawn as a spin box's is (Fusion): a pixel inside the box,
    // above and below. Filling the box, it was 2 pixels taller than the
    // spin box's beside it (M22-01).
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QStylePainter painter(this);
        painter.setPen(palette().color(QPalette::Text));
        QStyleOptionComboBox option;
        initStyleOption(&option);
        option.rect.adjust(0, 1, 0, -1);
        painter.drawComplexControl(QStyle::CC_ComboBox, option);  // no label: editable
    }

protected:
    void keyPressEvent(QKeyEvent* event) override
    {
        // Up, down and the page keys from a value typed (Step()); with Alt or
        // Ctrl, QComboBox's: Alt+Down opens the list (M16 code review).
        int direction = 0;
        if (!(event->modifiers() & (Qt::AltModifier | Qt::ControlModifier))) {
            switch (event->key()) {
                case Qt::Key_Up:
                case Qt::Key_PageUp:
                    direction = -1;
                    break;
                case Qt::Key_Down:
                case Qt::Key_PageDown:
                    direction = 1;
                    break;
                default:
                    break;
            }
        }
        if (!Step(direction)) {
            QComboBox::keyPressEvent(event);
        }
    }
    void wheelEvent(QWheelEvent* event) override
    {
        const int delta = event->angleDelta().y();
        if (Step(delta > 0 ? -1 : delta < 0 ? 1 : 0)) {
            event->accept();
            return;
        }
        QComboBox::wheelEvent(event);
    }
    // The box's, its text's focus proxy (QComboBox). Given by a press into
    // the text: its whole text selected once the button is let go, unless
    // dragged across it, which selects what it went over (M16 code review:
    // selected while the button was held, the drag went on from its start).
    void focusInEvent(QFocusEvent* event) override
    {
        QComboBox::focusInEvent(event);
        select_on_release_ = event->reason() == Qt::MouseFocusReason;
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        select_on_release_ = false;
        QComboBox::focusOutEvent(event);
    }
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == lineEdit() && event->type() == QEvent::MouseButtonRelease &&
            std::exchange(select_on_release_, false) && !lineEdit()->hasSelectedText()) {
            // After the text has had the release.
            QTimer::singleShot(0, lineEdit(), &QLineEdit::selectAll);
        }
        return QComboBox::eventFilter(watched, event);
    }
    void changeEvent(QEvent* event) override
    {
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
            spin_box_height_ = -1;
        }
        QComboBox::changeEvent(event);
    }

private:
    QSize WithSpinBoxHeight(QSize size) const
    {
        if (spin_box_height_ < 0) {
            // As a layout makes it: its minimum can be the taller, from the
            // font's leading.
            QSpinBox spin;
            spin.setFont(font());
            spin_box_height_ = std::max(spin.sizeHint().height(), spin.minimumSizeHint().height());
        }
        size.setHeight(spin_box_height_);
        return size;
    }

    // The value of text: the special one, or a whole number in the range, as
    // a value is shown (with its unit) or without the unit, with the
    // locale's group separators ("1,600"); else none. Not the digits it
    // starts with (M16 code review: "1,600" was 1, "12.5" 12).
    std::optional<int> Parse(const QString& text) const
    {
        QString number = text.trimmed();
        if (number.compare(itemText(0), Qt::CaseInsensitive) == 0) {
            return 0;
        }
        const QString sample = QStringLiteral("1234567");
        const QString shown = text_(sample.toInt());
        if (const qsizetype at = shown.indexOf(sample); at >= 0) {
            const QString before = shown.left(at).trimmed();
            const QString after = shown.mid(at + sample.size()).trimmed();
            if (!before.isEmpty() && number.startsWith(before, Qt::CaseInsensitive)) {
                number.remove(0, before.size());
            }
            if (!after.isEmpty() && number.endsWith(after, Qt::CaseInsensitive)) {
                number.chop(after.size());
            }
        }
        bool ok = false;
        const int value = locale().toInt(number.trimmed(), &ok);
        if (!ok) {
            return std::nullopt;
        }
        if (value == 0) {
            return minimum_ == 0 ? std::optional<int>(0) : std::nullopt;
        }
        return value >= minimum_ && value <= maximum_ ? std::optional<int>(value) : std::nullopt;
    }
    // value applied, when it is another; none: the value shown again.
    void Commit(std::optional<int> value)
    {
        if (!value || *value == value_) {
            Show(value_);
            return;
        }
        value_ = *value;
        Show(value_);
        if (on_changed) {
            on_changed(value_);
        }
    }
    void Show(int value)
    {
        const int index = findData(value);
        setCurrentIndex(index);
        if (index < 0) {
            setEditText(text_(value));
        }
    }
    // From a value typed, up or down (direction -1, 1) to the nearest of the
    // list; QComboBox would go to the first item. Up from below the list, the
    // first item (above it); down from above the list, nowhere (M16 code
    // review: down to its last). False: not one typed.
    bool Step(int direction)
    {
        if (direction == 0 || currentIndex() >= 0) {
            return false;
        }
        int target = direction < 0 ? 0 : -1;
        if (direction > 0) {
            for (int i = 1; i < count(); ++i) {
                if (itemData(i).toInt() > value_) {
                    target = i;
                    break;
                }
            }
        } else {
            for (int i = count() - 1; i >= 1; --i) {
                if (itemData(i).toInt() < value_) {
                    target = i;
                    break;
                }
            }
        }
        if (target >= 0) {
            Commit(itemData(target).toInt());
        }
        return true;
    }

    int minimum_;
    int maximum_;
    std::function<QString(int)> text_;
    int value_ = 0;
    bool select_on_release_ = false;    // the press into the text gave the focus
    mutable int spin_box_height_ = -1;  // WithSpinBoxHeight(); -1: not known yet
};

// A note under a setting: text that wraps, in the theme's secondary colour
// (the style sheet's settingNote; R3-U04, M31.5: the disabled colour before,
// too faint to read on the light theme). Greyed with its row when that is.
QLabel* Note(const QString& text, QWidget* parent)
{
    auto* note = new QLabel(text, parent);
    note->setWordWrap(true);
    note->setProperty("settingNote", true);
    // At the top of the room it has: more than its lines left it centred,
    // away from what it is about (待處理清單 M8-R3).
    note->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    return note;
}

// The wheel over a setting without the focus goes on to its page, which
// scrolls: scrolling the page would otherwise change each setting passing
// under the pointer.
class WheelNeedsFocus : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Wheel && !static_cast<QWidget*>(watched)->hasFocus()) {
            event->ignore();  // on to the parents
            return true;
        }
        return QObject::eventFilter(watched, event);
    }
};

constexpr int kGroupTitleRole = Qt::UserRole + 1;  // AddGroupTitle()'s items

// The name of a group of a list's items (R2-U143, M32.5): not chosen, the
// keys and the wheel pass over it (QComboBox skips the items not enabled),
// as over the line before; bold (GroupTitleFonts).
void AddGroupTitle(QComboBox* list, const QString& text)
{
    list->addItem(text);
    auto* model = qobject_cast<QStandardItemModel*>(list->model());
    if (QStandardItem* title = model != nullptr ? model->item(list->count() - 1) : nullptr) {
        title->setFlags(Qt::NoItemFlags);
        title->setData(true, kGroupTitleRole);
    }
}

// The group names of a list in its font, bold: the popup takes an item's
// font as it is (QComboMenuDelegate), not with the list's, so a font with
// only bold came out in the application's size. Again when the list's font
// changes (the interface's size, from the style sheet).
class GroupTitleFonts : public QObject {
public:
    explicit GroupTitleFonts(QComboBox* list) : QObject(list), list_(list)
    {
        list->installEventFilter(this);
        Apply();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == list_ && event->type() == QEvent::FontChange) {
            Apply();
        }
        return false;
    }

private:
    void Apply() const
    {
        auto* model = qobject_cast<QStandardItemModel*>(list_->model());
        QFont bold = list_->font();
        bold.setBold(true);
        for (int row = 0; model != nullptr && row < model->rowCount(); ++row) {
            if (QStandardItem* item = model->item(row);
                item != nullptr && item->data(kGroupTitleRole).toBool()) {
                item->setFont(bold);
            }
        }
    }

    QComboBox* list_;
};

// The scroll area of a page: its size hint is the whole page's, not bounded
// to a few lines as QScrollArea's is, so that the dialog is as tall as its
// tallest page when the screen has the room (M15).
class PageScrollArea : public QScrollArea {
public:
    explicit PageScrollArea(QWidget* parent) : QScrollArea(parent) {}

    QSize sizeHint() const override
    {
        const int frame = 2 * frameWidth();
        return (widget() != nullptr ? widget()->sizeHint() : QSize()) + QSize(frame, frame);
    }

    // At least as wide as its settings need, with the room beside them for
    // the scroll bar drawn over the page (Page(), M30-13): narrower, they
    // would be cut off, without a scroll bar across. The dialog narrower
    // than its tabs when the screen is (M18.5-07) is no narrower than that.
    QSize minimumSizeHint() const override
    {
        QSize size = QScrollArea::minimumSizeHint();
        if (widget() != nullptr) {
            size.setWidth(
                std::max(size.width(), widget()->minimumSizeHint().width() + 2 * frameWidth()));
        }
        return size;
    }
};

// How far the settings are in from their group's title (docs/milestones/
// M32.5-interface-structure.md, M32.5-02, the owner's R3): two thirds of a
// line.
int RowIndent(const QFontMetrics& metrics)
{
    return metrics.height() * 2 / 3;
}

// A page's form (Page()). Its rows in from the groups' titles by its own
// left margin, the titles moved back out over it (M32.5-02, M32.5-03): a
// field that does not fit beside its label goes under it (the largest
// fonts, the dialog no wider than the screen, M18.5-07) and starts where the
// labels' texts do, not at the titles. Its margin from its page's font
// (PageContent).
class PageForm : public QFormLayout {
public:
    PageForm()
    {
        setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        setRowWrapPolicy(QFormLayout::WrapLongRows);
    }

    void setGeometry(const QRect& rect) override
    {
        QFormLayout::setGeometry(rect);
        const int right = rect.right() - contentsMargins().right();
        for (int row = 0; row < rowCount(); ++row) {
            const QLayoutItem* item = itemAt(row, QFormLayout::SpanningRole);
            QWidget* heading = item != nullptr ? item->widget() : nullptr;
            if (heading != nullptr && heading->objectName() == QLatin1String("settingsSection")) {
                const QRect at = heading->geometry();
                heading->setGeometry(rect.left(), at.top(), right - rect.left() + 1, at.height());
            }
        }
    }
};

// The settings of a page, laid out from scratch when the scroll area makes
// them another size. QFormLayout keeps the rows' heights for two widths in
// one list, the width it has and its size hint's (Qt 6.12, qformlayout.cpp:
// recalcHFW()): asked for its size hint (the dialog's layout asks), it has
// the other width's; when only the height changed after, the rows were
// placed at those heights: the expected use of memory, taller with its
// warning, was cut off (M18.5).
class PageContent : public QWidget {
public:
    // form in from the titles as its font says (RowIndent()).
    void SetForm(PageForm* form)
    {
        form_ = form;
        Indent();
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QWidget::resizeEvent(event);
        // After the layout's own: it had the event first.
        layout()->invalidate();
        layout()->activate();
    }

    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange) {
            Indent();
        }
    }

private:
    void Indent()
    {
        if (form_ != nullptr) {
            form_->setContentsMargins(RowIndent(fontMetrics()), 0, 0, 0);
        }
    }

    PageForm* form_ = nullptr;
};

// A page of settings: its form scrolls when the dialog cannot be as tall as
// the page (the screen bounds it), with "Restore Defaults" below it, in view
// all the while (M15, 待處理清單 M12-R4).
QWidget* Page(QFormLayout** form, QWidget* parent)
{
    auto* page = new QWidget(parent);
    auto* content = new PageContent;
    content->setObjectName(QStringLiteral("settingsPageContent"));
    auto* content_layout = new QVBoxLayout(content);
    // Room on either side of the settings as wide as the scroll bar at its
    // widest: drawn over the page, it is never over a setting, and nothing
    // moves as it comes and goes; on both sides, the page balanced
    // (docs/milestones/M30-startup-history.md, M30-13).
    content_layout->setContentsMargins(OverlayScrollBar::kRoom, 0, OverlayScrollBar::kRoom, 0);
    auto* page_form = new PageForm;
    *form = page_form;
    content_layout->addLayout(page_form);
    content->SetForm(page_form);
    content_layout->addStretch(1);
    auto* scroll = new PageScrollArea(page);
    // Tab goes from the tabs to the first setting: the area, without a
    // frame, would take the focus without showing it. Tab still scrolls the
    // setting it goes to into view.
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(content);
    // The tab's background, as before (setWidget() fills the content's).
    scroll->viewport()->setAutoFillBackground(false);
    content->setAutoFillBackground(false);
    // A setting given the focus out of view, with its label's key or
    // Shift+Tab from "Restore Defaults", scrolls into view, as with Tab
    // within the page.
    QObject::connect(qApp, &QApplication::focusChanged, scroll,
                     [scroll](QWidget* /*old*/, QWidget* now) {
                         if (now != nullptr && scroll->widget()->isAncestorOf(now)) {
                             scroll->ensureWidgetVisible(now);
                         }
                     });
    auto* layout = new QVBoxLayout(page);
    layout->addWidget(scroll, 1);
    return page;
}

// Every layout in layout, and it, to work their sizes out again.
void InvalidateLayouts(QLayout* layout)
{
    for (int i = 0; i < layout->count(); ++i) {
        if (QLayout* inner = layout->itemAt(i)->layout()) {
            InvalidateLayouts(inner);
        }
    }
    layout->invalidate();
}

// A page's content from Page() as it will be shown, to be measured: its
// controls polished, with the interface's font (the style sheet gives it
// with the polish, which those of a page never shown have not had yet), and
// its layouts to work their sizes out again, which they kept from before.
void PolishContent(QWidget* content)
{
    const QList<QWidget*> widgets = content->findChildren<QWidget*>();
    for (QWidget* widget : widgets) {
        widget->ensurePolished();
    }
    for (QWidget* widget : widgets) {
        widget->updateGeometry();  // its size in its layout
        if (QLayout* layout = widget->layout()) {
            InvalidateLayouts(layout);
        }
    }
    InvalidateLayouts(content->layout());
}

// "Restore Defaults" at the bottom right of a page from Page() (M6-02).
QPushButton* AddRestoreButton(QWidget* page, const QString& name)
{
    auto* button = new QPushButton(SettingsDialog::tr("Restore Defa&ults"), page);
    button->setObjectName(name);
    button->setProperty("restoresItsPage", true);  // what Restore All presses (M16.5)
    auto* row = new QHBoxLayout;
    // At the settings' right, past the room for the scroll bar (Page()).
    row->setContentsMargins(OverlayScrollBar::kRoom, 0, OverlayScrollBar::kRoom, 0);
    row->addStretch(1);
    row->addWidget(button);
    static_cast<QVBoxLayout*>(page->layout())->addLayout(row);
    return button;
}

// The title of a group of settings (M15): bold, followed by a line across
// the form; some space above it, but for the first. The space in the
// interface's font, which the style sheet gives after the dialog is made.
// The line after a group's title: one colour, seen on the dark theme's page
// as on the light (docs/milestones/M32.5-interface-structure.md, M32.5-02,
// the owner's R3); a sunken line's dark half hardly showed there. A plain
// line of QFrame, in the theme's colour of the menus' border.
class SectionLine : public QFrame {
public:
    explicit SectionLine(QWidget* parent) : QFrame(parent)
    {
        setFrameShape(QFrame::HLine);
        setFrameShadow(QFrame::Plain);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        const QRect area = contentsRect();
        painter.fillRect(QRect(area.left(), area.top() + (area.height() - lineWidth()) / 2,
                               area.width(), lineWidth()),
                         CurrentTheme().menu_border);
    }
};

class SectionHeading : public QWidget {
public:
    SectionHeading(const QString& title, bool first) : first_(first)
    {
        setObjectName(QStringLiteral("settingsSection"));
        auto* layout = new QHBoxLayout(this);
        // Larger than the settings, as the owner's design (docs/milestones/
        // M32.5-interface-structure.md, M32.5-02, R3): a quarter, bold; at a
        // size of the user's, the style sheet gives it (Appearance).
        auto* label = new QLabel(title, this);
        label->setObjectName(QStringLiteral("settingsSectionTitle"));
        QFont larger = label->font();
        larger.setBold(true);
        if (larger.pointSizeF() > 0) {
            larger.setPointSizeF(larger.pointSizeF() * 1.25);
        } else {
            larger.setPixelSize(qRound(larger.pixelSize() * 1.25));
        }
        label->setFont(larger);
        auto* line = new SectionLine(this);
        layout->addWidget(label);
        layout->addWidget(line, 1);
        SetSpaceAbove();
    }

protected:
    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange) {
            SetSpaceAbove();
        }
    }

private:
    void SetSpaceAbove()
    {
        QFont bold = font();  // the title's, before the title has it
        bold.setBold(true);
        layout()->setContentsMargins(0, first_ ? 0 : QFontMetrics(bold).height() * 2 / 3, 0, 0);
    }

    bool first_;
};

// The presets (docs/milestones/M32-performance-settings.md, 實作時的決定
// 1): a button each, what it is for beside it, a row each. The buttons as
// wide as the widest, so that the texts make a column a line's height away
// (at 32 points, closer, the two read as one); again in a new font,
// which the style sheet gives after the dialog is made (the children have it
// before their parent's change). The rows as tall as they need at the width
// they have, as the stacks of the other settings (StackWidget).
class PresetChoices : public QWidget {
public:
    explicit PresetChoices(QWidget* parent) : QWidget(parent)
    {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
    }

    void Add(QRadioButton* button, QLabel* note)
    {
        auto* row = new QHBoxLayout;
        rows_ << row;
        row->addWidget(button, 0, Qt::AlignTop);
        // At the top: as tall as its lines (Note()), not as the row.
        row->addWidget(note, 1, Qt::AlignTop);
        static_cast<QVBoxLayout*>(layout())->addLayout(row);
        buttons_ << button;
        LineUp();
    }

protected:
    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange) {
            LineUp();
        }
    }

private:
    void LineUp()
    {
        int widest = 0;
        for (QRadioButton* button : std::as_const(buttons_)) {
            button->setMinimumWidth(0);
            widest = std::max(widest, button->sizeHint().width());
        }
        for (QRadioButton* button : std::as_const(buttons_)) {
            button->setMinimumWidth(widest);
        }
        for (QHBoxLayout* row : std::as_const(rows_)) {
            row->setSpacing(fontMetrics().height());
        }
    }

    QList<QRadioButton*> buttons_;
    QList<QHBoxLayout*> rows_;
};

// The title of a group of settings that fold under it (docs/milestones/
// M32-performance-settings.md, the Performance page's details): an arrow
// before the title, right while they are folded, down while open, pressed to
// fold or open them. The title's key presses it (a label's key presses the
// button it goes to), and so does a click on the title.
class FoldingHeading : public SectionHeading {
public:
    FoldingHeading(const QString& title, bool first) : SectionHeading(title, first)
    {
        button_ = new QToolButton(this);
        button_->setAutoRaise(true);
        button_->setArrowType(Qt::RightArrow);
        button_->setAccessibleName(QString(title).remove(u'&'));
        auto* label = findChild<QLabel*>(QStringLiteral("settingsSectionTitle"));
        label->setBuddy(button_);
        label->installEventFilter(this);
        static_cast<QBoxLayout*>(layout())->insertWidget(0, button_);
    }

    QToolButton* GetButton() const { return button_; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::MouseButtonRelease &&
            static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
            button_->click();
            return true;
        }
        return SectionHeading::eventFilter(watched, event);
    }

private:
    QToolButton* button_ = nullptr;
};

void AddSection(QFormLayout* form, const QString& title)
{
    form->addRow(new SectionHeading(title, form->rowCount() == 0));
}

// A setting's label (M15): as tall as the control its key goes to, the first
// of its row, so that its text is level with the control's. A row taller for
// a note or more check boxes gives a label up to 7/4 of its height
// (QFormLayout), and its text, in the middle of that, was lower.
class RowLabel : public QLabel {
public:
    RowLabel(const QString& text, QWidget* control) : QLabel(text), control_(control)
    {
        setBuddy(control);
        // Given no more than its size hint (QFormLayout: its maximum).
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override { return Level(QLabel::sizeHint()); }
    QSize minimumSizeHint() const override { return Level(QLabel::minimumSizeHint()); }

private:
    QSize Level(QSize size) const
    {
        size.setHeight(std::max(size.height(), control_->sizeHint().height()));
        return size;
    }

    QWidget* control_;
};

// The external programs' list (docs/milestones/M30-startup-history.md, 圖 3):
// as high as its header and five rows of its font, not the views' usual.
class ProgramList : public QTreeWidget {
public:
    using QTreeWidget::QTreeWidget;

    QSize sizeHint() const override
    {
        const int rows = 5 * (fontMetrics().height() + 4);
        return QSize(QTreeWidget::sizeHint().width(),
                     header()->sizeHint().height() + rows + 2 * frameWidth());
    }

    // The names' column as wide as the widest, and two characters apart
    // from the paths.
    void FitNames()
    {
        resizeColumnToContents(0);
        setColumnWidth(0, columnWidth(0) + 2 * fontMetrics().averageCharWidth());
    }

protected:
    // In the new font too (the style sheet's, given after the list is made).
    void changeEvent(QEvent* event) override
    {
        QTreeWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange) {
            FitNames();
        }
    }
};

// A setting's row (M15): its label on the left, whose mnemonic's key goes to
// buddy, and field on the right. A check box has a label as well, saying what
// it is for: it does not sit between the lists without one, looking like a
// part of the setting above it.
void AddRow(QFormLayout* form, const QString& text, QWidget* buddy, QWidget* field)
{
    form->addRow(new RowLabel(text, buddy), field);
}

// A control with what goes under it in its row (M15): the other check boxes
// of the row, what belongs to it (Indented()), and its note last, close to
// it, a quarter of a line apart in the interface's font (which the style
// sheet gives after the dialog is made).
class StackWidget : public QWidget {
public:
    StackWidget()
    {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        SetSpacing();
    }

protected:
    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange) {
            SetSpacing();
        }
    }

private:
    void SetSpacing() { layout()->setSpacing(std::max(fontMetrics().height() / 4, 2)); }
};

// A StackWidget of widgets. The key of the row's label goes to the first.
QWidget* Stack(std::initializer_list<QWidget*> widgets)
{
    auto* stack = new StackWidget;
    for (QWidget* widget : widgets) {
        stack->layout()->addWidget(widget);
    }
    stack->setFocusProxy(*widgets.begin());
    return stack;
}

// Indented as far as a check box's text (M15): what belongs to the setting
// above it, only of use with that setting on. Again in the interface's font,
// which the style sheet gives after the dialog is made: the check box grows
// with it (M16, InterfaceStyle; code review).
class IndentHolder : public QWidget {
public:
    explicit IndentHolder(QWidget* widget)
    {
        auto* layout = new QHBoxLayout(this);
        layout->addWidget(widget);
        setFocusProxy(widget);
        SetIndent();
    }

protected:
    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
            SetIndent();
        }
    }

private:
    void SetIndent()
    {
        const QStyle* style = this->style();
        layout()->setContentsMargins(
            style->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, this) +
                style->pixelMetric(QStyle::PM_CheckBoxLabelSpacing, nullptr, this),
            0, 0, 0);
    }
};

QWidget* Indented(QWidget* widget)
{
    return new IndentHolder(widget);
}

// A check box and what goes after it in its line (M27, 圖 9: the wide pages'
// threshold), two spaces of the interface's font after the check box's text.
// The layout's spacing is the same at every size: at 32 points it was no
// wider than the space between two words, and the line read as one sentence
// (M27 工作項目 12). Again in the interface's font, which the style sheet
// gives after the dialog is made.
class CheckBoxLine : public QWidget {
public:
    CheckBoxLine(QCheckBox* check, std::initializer_list<QWidget*> after, QWidget* parent)
        : QWidget(parent), gap_(new QSpacerItem(0, 0))
    {
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(check);
        layout->addSpacerItem(gap_);  // after the layout's spacing
        for (QWidget* widget : after) {
            layout->addWidget(widget);
        }
        layout->addStretch(1);
        SetGap();
    }

protected:
    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
            SetGap();
        }
    }

private:
    void SetGap()
    {
        const int two_spaces = fontMetrics().horizontalAdvance(QStringLiteral("  "));
        gap_->changeSize(std::max(two_spaces - layout()->spacing(), 0), 0, QSizePolicy::Fixed,
                         QSizePolicy::Minimum);
        layout()->invalidate();
    }

    QSpacerItem* gap_;  // the layout's
};

// The characters a list of the mouse's tab is as wide as at least (M26): as
// wide as its longest item where there is the room; where the screen bounds
// the dialog (the largest fonts), no wider than the other pages need, the
// actions' names being long in English, their ends cut off then.
constexpr int kMouseListCharacters = 10;

// The layout of Columns: its halves as wide. An odd pixel left over goes to
// neither (to the end of the row), where QBoxLayout would give it to the
// first (M26: on macOS the preview mode's lists were a pixel wider).
class HalvesLayout : public QHBoxLayout {
public:
    using QHBoxLayout::QHBoxLayout;

    void setGeometry(const QRect& rect) override
    {
        QRect even = rect;
        const int halves = rect.width() - spacing();  // the two together
        if (halves > 0 && halves % 2 != 0) {
            even.setWidth(rect.width() - 1);
        }
        QHBoxLayout::setGeometry(even);
    }
};

// Two settings side by side, each in half of the row (M26: the mouse's, the
// preview mode's and the reading mode's), so that the halves of the rows line
// up as columns: the rows of a form are as wide. As wide as twice the wider
// of them needs, the space between them two average characters of the
// interface's font (which the style sheet gives after the dialog is made). A
// setting a mode does not have leaves its half empty. The key of the row's
// label goes to the first.
class Columns : public QWidget {
public:
    Columns(QWidget* first, QWidget* second)
    {
        auto* layout = new HalvesLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        for (QWidget* cell : {first, second}) {
            if (cell == nullptr) {
                cell = new QWidget(this);
            }
            // Its half whatever it needs: the size is this one's.
            QSizePolicy policy = cell->sizePolicy();
            policy.setHorizontalPolicy(QSizePolicy::Ignored);
            cell->setSizePolicy(policy);
            layout->addWidget(cell, 1);
            cells_.append(cell);
        }
        setFocusProxy(cells_.first());  // after it is in the row (M14)
        SetSpacing();
    }

    QSize sizeHint() const override
    {
        QSize size = QWidget::sizeHint();  // the layout's: its height
        size.setWidth(Width(&QWidget::sizeHint));
        return size;
    }
    QSize minimumSizeHint() const override
    {
        QSize size = QWidget::minimumSizeHint();
        size.setWidth(Width(&QWidget::minimumSizeHint));
        return size;
    }

protected:
    void changeEvent(QEvent* event) override
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange) {
            SetSpacing();
        }
    }

private:
    int Width(QSize (QWidget::*hint)() const) const
    {
        int widest = 0;
        for (const QWidget* cell : cells_) {
            widest = std::max(widest, (cell->*hint)().width());
        }
        return 2 * widest + layout()->spacing();
    }
    void SetSpacing()
    {
        layout()->setSpacing(2 * fontMetrics().averageCharWidth());
        updateGeometry();
    }

    QList<QWidget*> cells_;
};

// The layout's top bar (docs/milestones/M28-layout.md, 設計重點 7): what it
// is, in the option's words, as 1.3.0's control bars had it.
QString TopBarText()
{
#ifdef Q_OS_MACOS
    return SettingsDialog::tr("Top bar (toolbar)");  // the menu bar is the screen's
#else
    return SettingsDialog::tr("Top bar (menu bar, toolbar)");
#endif
}

// Its widgets side by side where it is wide enough, else one under the other
// (M28: the layout's check boxes, which side by side would make the dialog
// wider than the screen in English at the largest fonts). In a row two
// average characters between them, as Columns has; in a column a stack's
// spacing. A layout, so that its widgets' sizes changing (the style sheet's
// font) reach the form before the page is shown.
class RowOrColumnLayout : public QLayout {
public:
    using QLayout::QLayout;
    ~RowOrColumnLayout() override { qDeleteAll(items_); }

    void addItem(QLayoutItem* item) override { items_.append(item); }
    int count() const override { return static_cast<int>(items_.size()); }
    QLayoutItem* itemAt(int index) const override { return items_.value(index); }
    QLayoutItem* takeAt(int index) override
    {
        return index >= 0 && index < items_.size() ? items_.takeAt(index) : nullptr;
    }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override
    {
        return width >= RowWidth() ? RowHeight() : ColumnHeight();
    }
    QSize sizeHint() const override { return {RowWidth(), RowHeight()}; }
    // As narrow as its widest widget, as low as a row: how high it is at a
    // width is heightForWidth()'s. A column's height here would hold the page
    // that much taller at any width (QScrollArea takes the larger).
    QSize minimumSize() const override { return {Widest(), RowHeight()}; }
    void setGeometry(const QRect& rect) override
    {
        QLayout::setGeometry(rect);
        const bool row = rect.width() >= RowWidth();
        QPoint at = rect.topLeft();
        for (QLayoutItem* item : std::as_const(items_)) {
            const QSize size = item->sizeHint();
            item->setGeometry(QRect(at, size));
            if (row) {
                at.rx() += size.width() + RowGap();
            } else {
                at.ry() += size.height() + ColumnGap();
            }
        }
    }

private:
    int RowGap() const { return 2 * parentWidget()->fontMetrics().averageCharWidth(); }
    int ColumnGap() const { return std::max(parentWidget()->fontMetrics().height() / 4, 2); }
    int RowWidth() const
    {
        int width = RowGap() * (count() - 1);
        for (const QLayoutItem* item : items_) {
            width += item->sizeHint().width();
        }
        return width;
    }
    int RowHeight() const
    {
        int height = 0;
        for (const QLayoutItem* item : items_) {
            height = std::max(height, item->sizeHint().height());
        }
        return height;
    }
    int ColumnHeight() const
    {
        int height = ColumnGap() * (count() - 1);
        for (const QLayoutItem* item : items_) {
            height += item->sizeHint().height();
        }
        return height;
    }
    int Widest() const
    {
        int width = 0;
        for (const QLayoutItem* item : items_) {
            width = std::max(width, item->sizeHint().width());
        }
        return width;
    }

    QList<QLayoutItem*> items_;
};

// A widget of widgets in a RowOrColumnLayout. The key of the row's label goes
// to the first.
QWidget* RowOrColumn(std::initializer_list<QWidget*> widgets)
{
    auto* holder = new QWidget;
    auto* layout = new RowOrColumnLayout(holder);
    layout->setContentsMargins(0, 0, 0, 0);
    for (QWidget* widget : widgets) {
        layout->addWidget(widget);
    }
    holder->setFocusProxy(*widgets.begin());
    return holder;
}

// The values of the sliders of a page as wide as the widest of them, so that
// the sliders line up; again when the font changes. The size of the interface
// comes with the style sheet when the controls are shown, one after another:
// each aligns them all, the last with every new font. What aligns them, for
// the dialog's font changes too.
std::function<void()> LineUp(const QList<StepSlider*>& sliders)
{
    const auto align = [sliders] {
        int widest = 0;
        for (const StepSlider* slider : sliders) {
            widest = std::max(widest, slider->ValueWidth());
        }
        for (StepSlider* slider : sliders) {
            slider->SetValueWidth(widest);
        }
    };
    for (StepSlider* slider : sliders) {
        slider->SetOnFontChange(align);
    }
    align();
    return align;
}

// The pages' background colour beside its list (M27, 圖 8): a button, as it
// opens the colour picker, the colour in it framed as the fields are, so
// that a colour as the button's stands apart from it; the theme's own colour
// for the theme's. As high as the list, which its row gives it.
class ColorSwatch : public QPushButton {
public:
    explicit ColorSwatch(QWidget* parent) : QPushButton(parent)
    {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    }

    void SetColor(const std::optional<QColor>& color)
    {
        color_ = color;
        update();
    }
    QColor GetShownColor() const { return color_.value_or(CurrentTheme().content); }

    QSize sizeHint() const override
    {
        const int line = fontMetrics().height();
        return {line * 5 / 2, line};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QPushButton::paintEvent(event);  // hovered, pressed, with the focus
        QPainter painter(this);
        const int margin = std::max(fontMetrics().height() / 4, 3);
        const QRect swatch = rect().adjusted(margin, margin, -margin, -margin);
        painter.fillRect(swatch, GetShownColor());
        painter.setPen(CurrentTheme().input_border);
        painter.drawRect(swatch.adjusted(0, 0, -1, -1));
    }

private:
    std::optional<QColor> color_;
};

}  // namespace

SettingsDialog::SettingsDialog(Settings& settings, const QString& running_language,
                               KeyboardShortcutManager* shortcuts, QWidget* parent)
    : QDialog(parent),
      settings_(settings),
      shortcuts_(shortcuts),
      running_language_(running_language)
{
    setWindowTitle(tr("Settings"));
    // The categories in a list at the left, their pages at the right
    // (docs/milestones/M32.5-interface-structure.md, 實作時的決定 1): ten tabs
    // were as wide as the dialog could be, their names whole (R2-U130). The
    // list as wide as its names; their letters as the tabs' (M15).
    categories_ = new CategoryList(this);
    categories_->setObjectName(QStringLiteral("settingsCategories"));
    pages_ = new QStackedWidget(this);
    pages_->setObjectName(QStringLiteral("settingsPages"));
    const auto add_page = [this](QWidget* page, const QString& name) {
        pages_->addWidget(page);
        categories_->AddCategory(name);
    };
    // General: Appearance before (M14-06). The modes' named as the modes
    // (M18.5-05, -06, the owner). Since M32.5 (實作時的決定 1, the owner's
    // mock-up): what both page modes share with the animations' after the
    // thumbnail mode's, the names in archives with the files'.
    add_page(CreateGeneralPage(), tr("&General"));
    add_page(CreateThumbnailsPage(), tr("&Thumbnail Mode"));
    add_page(CreateViewingPage(), tr("&Viewing"));
    add_page(CreatePreviewPage(), tr("&Preview Mode"));
    add_page(CreateReadingPage(), tr("&Reading Mode"));
    add_page(CreateFileOperationsPage(), tr("&Files and Archives"));
    if (shortcuts != nullptr) {
        // Scrolled as a whole when the dialog is shorter than it, as the
        // other pages (Page()): at the largest fonts on a short screen its
        // list was squeezed to a few lines (R2-U139, M31.5); the list scrolls
        // itself within. In the room the other pages keep for the scroll bar:
        // its edges where theirs are (M30-13).
        shortcuts_page_ = new QWidget(pages_);
        auto* content = new QWidget;
        auto* content_layout = new QVBoxLayout(content);
        content_layout->setContentsMargins(OverlayScrollBar::kRoom, 0, OverlayScrollBar::kRoom, 0);
        auto* page = new ShortcutsPage(*shortcuts, content);
        content_layout->addWidget(page);
        auto* scroll = new PageScrollArea(shortcuts_page_);
        scroll->setObjectName(QStringLiteral("shortcutsScroll"));
        scroll->setFocusPolicy(Qt::NoFocus);  // as Page()'s
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(content);
        scroll->viewport()->setAutoFillBackground(false);
        content->setAutoFillBackground(false);
        connect(qApp, &QApplication::focusChanged, scroll,
                [scroll](QWidget* /*old*/, QWidget* now) {
                    if (now != nullptr && scroll->widget()->isAncestorOf(now)) {
                        scroll->ensureWidgetVisible(now);
                    }
                });
        auto* page_layout = new QVBoxLayout(shortcuts_page_);  // Page()'s margins
        page_layout->addWidget(scroll);
        connect(page, &ShortcutsPage::ShortcutsChanged, this, [this, shortcuts] {
            settings_.SetKeyboardShortcuts(
                shortcuts->SaveToSettings(settings_.GetKeyboardShortcuts()));
            Changed("keyboard_shortcuts");
        });
        add_page(shortcuts_page_, tr("&Keyboard Shortcuts"));
    }
    // M26 (待確認問題 2): after the shortcuts'; its own lists of the actions.
    // M is its letter, Y the memory's since (實作時的決定 29).
    add_page(CreateMousePage(), tr("&Mouse"));
    // The settings few change below a line (實作時的決定 1).
    categories_->AddSeparator();
    // The memory's tab (M18.5-03) with the presets and the performance
    // settings of Advanced and Animation (M32): 效能 in Chinese, Performance
    // in English since M32.5, its N Animation's before (docs/milestones/
    // M32-performance-settings.md, 實作時的決定 4). The diagnostics,
    // Advanced's, on their own.
    add_page(CreatePerformancePage(), tr("Performa&nce"));
    add_page(CreateDiagnosticsPage(), tr("&Diagnostics"));
    connect(categories_, &CategoryList::CategoryChanged, pages_, &QStackedWidget::setCurrentIndex);
    // The notes that say keys follow them: changed on the shortcuts' tab,
    // reset, imported (M23).
    if (shortcuts_ != nullptr) {
        connect(shortcuts_, &KeyboardShortcutManager::ShortcutChanged, this, [this] {
            arrow_keys_note_->setText(GetArrowKeysNote());
            reading_width_note_->setText(GetReadingWidthNote());
            debug_overlay_note_->setText(GetDebugOverlayNote());
        });
    }

    // Changes apply at once: Close only. Restore All on the left, away from
    // it (M16.5, 圖 3); without a letter: Alt and the letters are the tabs'
    // and their settings' (M15), and it asks first anyway.
    // Restore All under the categories, on their sidebar (paintEvent()).
    buttons_ = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    restore_all_ = buttons_->addButton(tr("Restore All Defaults"), QDialogButtonBox::ResetRole);
    restore_all_->setObjectName(QStringLiteral("restoreAllDefaults"));
    connect(restore_all_, &QPushButton::clicked, this, &SettingsDialog::OnRestoreAll);
    auto* layout = new QVBoxLayout(this);
    auto* sides = new QHBoxLayout;
    sides->addWidget(categories_);
    sides->addWidget(pages_, 1);
    layout->addLayout(sides, 1);
    layout->addWidget(buttons_);
    FitSidebar();
    // The lists framed as the fields: seen on the page in both themes
    // (docs/milestones/M32.5-interface-structure.md, M32.5-02); their
    // headers as they were. Not the categories', on the sidebar.
    for (QAbstractItemView* view : findChildren<QAbstractItemView*>()) {
        if (view != categories_ && view->window() == this &&
            view->frameShape() != QFrame::NoFrame && qobject_cast<QHeaderView*>(view) == nullptr) {
            InterfaceStyle::FrameAsAField(view);
        }
    }
    // The texts of the spin boxes and the editable lists where the labels'
    // are (M22-01).
    for (QAbstractSpinBox* box : findChildren<QAbstractSpinBox*>()) {
        if (auto* edit = box->findChild<QLineEdit*>()) {
            new TextAsInALabel(edit);
        }
    }
    for (QComboBox* box : findChildren<QComboBox*>()) {
        if (box->isEditable()) {
            new TextAsInALabel(box->lineEdit());
        }
    }
    resize(sizeHint().expandedTo(QSize(fontMetrics().averageCharWidth() * 70, 0)));

    // Enter applies what was typed (the font size, the program). In a dialog
    // it also presses the default button, which would be the first one
    // ("Browse…"): none is. Esc and the button close it.
    for (QPushButton* button : findChildren<QPushButton*>()) {
        button->setAutoDefault(false);
        button->setDefault(false);
    }

    // The wheel scrolls the pages: the lists, numbers and sliders take it
    // only with the focus, clicked or with Tab, not from the wheel itself
    // (M15: the pages scroll).
    auto* wheel_needs_focus = new WheelNeedsFocus(this);
    for (const QWidget* content : findChildren<QWidget*>(QStringLiteral("settingsPageContent"))) {
        QList<QWidget*> controls;
        for (QComboBox* combo : content->findChildren<QComboBox*>()) {
            controls << combo;
        }
        for (QAbstractSpinBox* spin : content->findChildren<QAbstractSpinBox*>()) {
            controls << spin;
        }
        for (QSlider* slider : content->findChildren<QSlider*>()) {
            controls << slider;
        }
        for (QWidget* control : controls) {
            control->setFocusPolicy(Qt::StrongFocus);
            control->installEventFilter(wheel_needs_focus);
        }
    }
}

QWidget* SettingsDialog::CreateGeneralPage()
{
    // docs/milestones/M15-shortcuts-and-settings.md, 表 1: the interface and
    // opening; what both page modes share on the viewing page, the hidden
    // items on the thumbnail mode's since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 實作時的決定 1).
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);

    AddSection(form, tr("Interface"));
    auto* language = new QComboBox(page);
    language->setObjectName(QStringLiteral("languageCombo"));
    // The system's first, saying which it is; then each language with a
    // translation, in its own words (docs/milestones/
    // M33-interface-languages.md, 設計重點 1).
    const QStringList available = AvailableUiLanguages();
    language->addItem(
        tr("Same as the System (%1)")
            .arg(UiLanguageName(SystemUiLanguage(SystemPreferredLanguages(), available))),
        QStringLiteral("system"));
    for (const QString& code :
         {QStringLiteral("en"), QStringLiteral("zh-TW"), QStringLiteral("zh-CN")}) {
        if (available.contains(code)) {
            language->addItem(UiLanguageName(code), code);
        }
    }
    language->setCurrentIndex(std::max(language->findData(settings_.GetLanguage()), 0));
    language_note_ = Note(tr("Takes effect after Tsuzuku is restarted."), page);
    language_note_->setObjectName(QStringLiteral("languageNote"));
    // Only when the language in use would change: not from Traditional
    // Chinese to the system's Traditional Chinese.
    language_note_->setVisible(EffectiveUiLanguage(settings_.GetLanguage()) != running_language_);
    connect(language, &QComboBox::currentIndexChanged, this, [this, language] {
        const QString code = language->currentData().toString();
        settings_.SetLanguage(code);
        language_note_->setVisible(EffectiveUiLanguage(code) != running_language_);
        Changed("ui.language");
    });
    AddRow(form, tr("&Language:"), language, Stack({language, language_note_}));

    auto* theme = new QComboBox(page);
    theme->setObjectName(QStringLiteral("themeCombo"));
    theme->addItem(tr("Dark"), static_cast<int>(ThemePreference::Dark));
    theme->addItem(tr("Light"), static_cast<int>(ThemePreference::Light));
    theme->addItem(tr("Same as the System"), static_cast<int>(ThemePreference::System));
    theme->setCurrentIndex(theme->findData(static_cast<int>(settings_.GetTheme())));
    connect(theme, &QComboBox::currentIndexChanged, this, [this, theme] {
        settings_.SetTheme(static_cast<ThemePreference>(theme->currentData().toInt()));
        Changed("ui.theme");
    });
    AddRow(form, tr("T&heme:"), theme, theme);

    // Typed or chosen: point sizes have no natural steps (M16: an editable
    // list, the system's size its first item).
    const auto points = [](int size) {
        return tr("%1 pt").arg(size);
    };
    auto* font = new NumberCombo(tr("Same as the System"), kUsualFontSizes, kSmallestFontSize,
                                 kLargestFontSize, points, page);
    font->setObjectName(QStringLiteral("fontSizeCombo"));
    font->SetValue(settings_.GetFontSize());
    font->on_changed = [this](int size) {
        settings_.SetFontSize(size);
        Changed("ui.font_size");
    };
    // The window applies it when the settings close (M6-02).
    QLabel* font_note = Note(tr("Takes effect when the settings are closed."), page);
    font_note->setObjectName(QStringLiteral("fontSizeNote"));
    AddRow(form, tr("Font si&ze:"), font, Stack({font, font_note}));

    // The mode a folder opened shows its first image in (M14-07), and the
    // mode an image opened shows in (M14-08: the Reading tab's check box
    // before).
    AddSection(form, tr("Opening"));
    // What opens when Tsuzuku starts (docs/milestones/M30-startup-history.md,
    // 設計重點 1.1), first. No letter: those of its words are the page's or
    // the tabs'.
    auto* startup = new QComboBox(page);
    startup->setObjectName(QStringLiteral("startupCombo"));
    startup->addItem(tr("Welcome screen"), static_cast<int>(StartupOpen::Welcome));
    startup->addItem(tr("Last folder (thumbnail mode)"), static_cast<int>(StartupOpen::LastFolder));
    startup->addItem(tr("Last location and mode"), static_cast<int>(StartupOpen::LastLocation));
    startup->setCurrentIndex(startup->findData(static_cast<int>(settings_.GetStartupOpen())));
    connect(startup, &QComboBox::currentIndexChanged, this, [this, startup] {
        settings_.SetStartupOpen(static_cast<StartupOpen>(startup->currentData().toInt()));
        Changed("viewer.startup");
    });
    AddRow(form, tr("At startup:"), startup,
           Stack({startup, Note(tr("Opening a file or a folder with Tsuzuku (from the file "
                                   "explorer, for example) opens that one"),
                                page)}));
    auto* open_folder = new QComboBox(page);
    open_folder->setObjectName(QStringLiteral("openFolderModeCombo"));
    open_folder->addItem(tr("Thumbnail mode"), static_cast<int>(ViewMode::Thumbnail));
    open_folder->addItem(tr("Preview mode"), static_cast<int>(ViewMode::Preview));
    open_folder->addItem(tr("Reading mode"), static_cast<int>(ViewMode::Reading));
    open_folder->setCurrentIndex(
        open_folder->findData(static_cast<int>(settings_.GetOpenFolderMode())));
    connect(open_folder, &QComboBox::currentIndexChanged, this, [this, open_folder] {
        const auto mode = static_cast<ViewMode>(open_folder->currentData().toInt());
        settings_.SetOpenFolderMode(mode);
        Changed("viewer.open_folder_mode");
    });
    AddRow(form, tr("Open f&olders in:"), open_folder,
           Stack({open_folder, Note(tr("A folder or an archive with images shows its first image "
                                       "in this mode; one without images, the thumbnails"),
                                    page)}));
    auto* open_image = new QComboBox(page);
    open_image->setObjectName(QStringLiteral("openImageModeCombo"));
    open_image->addItem(tr("Preview mode"), static_cast<int>(ViewMode::Preview));
    open_image->addItem(tr("Reading mode"), static_cast<int>(ViewMode::Reading));
    open_image->setCurrentIndex(
        open_image->findData(static_cast<int>(settings_.GetOpenImageMode())));
    connect(open_image, &QComboBox::currentIndexChanged, this, [this, open_image] {
        const auto mode = static_cast<ViewMode>(open_image->currentData().toInt());
        settings_.SetOpenImageMode(mode);
        Changed("viewer.open_image_mode");
    });
    AddRow(form, tr("Open &images in:"), open_image, open_image);
    // How many books the reading history keeps (docs/milestones/
    // M30-startup-history.md, 設計重點 3.1): the window applies it when the
    // settings close, so that a lower count passed on the way drops nothing.
    auto* history_limit = new StepSlider(
        QStringLiteral("readingHistoryLimit"), kReadingHistoryLimitSteps,
        settings_.GetReadingHistoryLimit(),
        [](int entries) { return SettingsDialog::tr("%1 entries").arg(entries); },
        [this](int entries) {
            settings_.SetReadingHistoryLimit(entries);
            Changed("viewer.reading_history.max_entries");
        },
        page);
    // X: the other letters of its words are the page's or the tabs'.
    AddRow(form, tr("Reading history ma&ximum:"), history_limit,
           Stack({history_limit,
                  Note(tr("The History menu shows the 10 most recent. If you lower this, "
                          "older entries are removed when you close Settings"),
                       page)}));

    // Through the controls, which apply and log each change.
    connect(AddRestoreButton(page, QStringLiteral("appearanceDefaults")), &QPushButton::clicked,
            this, [theme, font, startup, open_folder, open_image, history_limit] {
                const Settings defaults{QString()};  // never loaded: every value is the default
                // Not the language (R2-U138, M31.5): its default, Traditional
                // Chinese, may not be one the user reads, and it asked to restart
                // in it.
                theme->setCurrentIndex(theme->findData(static_cast<int>(defaults.GetTheme())));
                font->SetValue(defaults.GetFontSize());
                startup->setCurrentIndex(
                    startup->findData(static_cast<int>(defaults.GetStartupOpen())));
                open_folder->setCurrentIndex(
                    open_folder->findData(static_cast<int>(defaults.GetOpenFolderMode())));
                open_image->setCurrentIndex(
                    open_image->findData(static_cast<int>(defaults.GetOpenImageMode())));
                history_limit->SetValue(defaults.GetReadingHistoryLimit());
            });
    return page;
}

QWidget* SettingsDialog::CreateThumbnailsPage()
{
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);

    AddSection(form, tr("Thumbnails"));
    auto* size = new StepSlider(
        QStringLiteral("thumbnailSize"), kThumbnailSizeSteps, settings_.GetThumbnailSize(),
        [](int pixels) { return tr("%1 pixels").arg(pixels); },
        [this](int pixels) {
            settings_.SetThumbnailSize(pixels);
            Changed("viewer.thumbnail_mode.thumbnail_size");
        },
        page);
    AddRow(form, tr("Thumbnail &size:"), size, size);

    auto* names = new QCheckBox(tr("Sho&w under the thumbnails"), page);
    names->setObjectName(QStringLiteral("showFilenamesCheck"));
    names->setChecked(settings_.GetShowFilenames());
    connect(names, &QCheckBox::toggled, this, [this](bool show) {
        settings_.SetShowFilenames(show);
        Changed("viewer.thumbnail_mode.show_filenames");
    });
    // Typed as the size of the interface, but applied at once (M6-02); of
    // the names, under them.
    auto* name_font = new NumberCombo(
        tr("Same as the Interface"), kUsualFontSizes, kSmallestFontSize, kLargestFontSize,
        [](int size) { return tr("%1 pt").arg(size); }, page);
    name_font->setObjectName(QStringLiteral("filenameFontSizeCombo"));
    name_font->SetValue(settings_.GetFilenameFontSize());
    name_font->on_changed = [this](int size) {
        settings_.SetFilenameFontSize(size);
        Changed("viewer.thumbnail_mode.filename_font_size");
    };
    auto* name_font_row = new QWidget(page);
    name_font_row->setObjectName(QStringLiteral("filenameFontSizeRow"));
    auto* name_font_layout = new QHBoxLayout(name_font_row);
    name_font_layout->setContentsMargins(0, 0, 0, 0);
    auto* name_font_label = new QLabel(tr("Font si&ze:"), name_font_row);
    name_font_label->setBuddy(name_font);
    name_font_layout->addWidget(name_font_label);
    name_font_layout->addWidget(name_font, 1);
    AddRow(form, tr("Names:"), names, Stack({names, Indented(name_font_row)}));
    // Of the names under the thumbnails: greyed without them (R2-U145, M31.5).
    name_font_row->setEnabled(names->isChecked());
    connect(names, &QCheckBox::toggled, name_font_row, &QWidget::setEnabled);

    // The hidden items (General's before) and the search (Advanced's), the
    // thumbnail mode's since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 實作時的決定 1). H for the hidden items:
    // W is the names'.
    AddSection(form, tr("Listing"));
    // docs/milestones/M29-search-covers-sort.md, 設計重點 6 (圖 6).
    auto* show_hidden = new QCheckBox(tr("Show &hidden files and folders"), page);
    show_hidden->setObjectName(QStringLiteral("showHiddenItemsCheck"));
    show_hidden->setChecked(settings_.GetShowHiddenItems());
    connect(show_hidden, &QCheckBox::toggled, this, [this](bool shown) {
        settings_.SetShowHiddenItems(shown);
        Changed("viewer.show_hidden_items");
    });
    AddRow(form, tr("Hidden items:"), show_hidden,
           Stack({show_hidden, Note(tr("Listed in the thumbnails, the folder tree and the pages, "
                                       "drawn faint; the system's files stay unlisted"),
                                    page)}));

    // docs/milestones/M29-search-covers-sort.md, 設計重點 2.3 (圖 7).
    AddSection(form, tr("Search"));
    auto* search_levels = new StepSlider(
        QStringLiteral("searchLevels"), kSearchLevelsSteps, settings_.GetSearchLevels(),
        [](int levels) {
            return levels == 1 ? SettingsDialog::tr("1 level")
                               : SettingsDialog::tr("%1 levels").arg(levels);
        },
        [this](int levels) {
            settings_.SetSearchLevels(levels);
            Changed("viewer.search.levels");
        },
        page);
    AddRow(form, tr("Search su&bfolders down:"), search_levels, search_levels);
    // The texts searched for (設計重點 2.6): kept until cleared here.
    clear_search_history_ = new QPushButton(tr("Cle&ar"), page);
    clear_search_history_->setObjectName(QStringLiteral("clearSearchHistoryButton"));
    clear_search_history_->setEnabled(false);  // SetSearchHistoryClear()
    connect(clear_search_history_, &QPushButton::clicked, this, [this] {
        if (clear_search_history_action_) {
            clear_search_history_action_();
        }
        clear_search_history_->setEnabled(false);
    });
    auto* history_row = new QWidget(page);
    history_row->setFocusProxy(clear_search_history_);
    auto* history_layout = new QHBoxLayout(history_row);
    history_layout->setContentsMargins(0, 0, 0, 0);
    history_layout->addWidget(clear_search_history_);
    history_layout->addStretch();
    AddRow(form, tr("Search history:"), clear_search_history_, history_row);

    // The values as wide as the widest, the sliders lined up (M15, R2-U145).
    align_values_ << LineUp({size, search_levels});

    connect(AddRestoreButton(page, QStringLiteral("thumbnailsDefaults")), &QPushButton::clicked,
            this, [size, names, name_font, show_hidden, search_levels] {
                const Settings defaults{QString()};  // never loaded: every value is the default
                size->SetValue(defaults.GetThumbnailSize());
                names->setChecked(defaults.GetShowFilenames());
                name_font->SetValue(defaults.GetFilenameFontSize());
                show_hidden->setChecked(defaults.GetShowHiddenItems());
                search_levels->SetValue(defaults.GetSearchLevels());
            });
    return page;
}

QWidget* SettingsDialog::CreatePreviewPage()
{
    // docs/milestones/M7-preview-mode.md, 圖 8; in groups (M15, 圖 1).
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);
    const auto check = [this, page](const char* name, const QString& text, bool on,
                                    void (Settings::*set)(bool), const char* key) {
        auto* box = new QCheckBox(text, page);
        box->setObjectName(QLatin1String(name));
        box->setChecked(on);
        connect(box, &QCheckBox::toggled, this, [this, set, key](bool checked) {
            (settings_.*set)(checked);
            Changed(key);
        });
        return box;
    };

    AddSection(form, tr("Display"));
    auto* display = new QComboBox(page);
    display->setObjectName(QStringLiteral("displayModeCombo"));
    display->addItem(tr("Original Size"), static_cast<int>(DisplayMode::OriginalSize));
    display->addItem(tr("Fit Width"), static_cast<int>(DisplayMode::FitWidth));
    display->addItem(tr("Fit Height"), static_cast<int>(DisplayMode::FitHeight));
    display->addItem(tr("Fit Window"), static_cast<int>(DisplayMode::FitWindow));
    display->addItem(tr("Custom Scale"), static_cast<int>(DisplayMode::CustomScale));
    display->setCurrentIndex(
        display->findData(static_cast<int>(settings_.GetPreviewDisplayMode())));
    // The custom scale beside it, typed (docs/milestones/M14-reading-mode.md,
    // 預覽模式的指定比例); only for that display mode.
    auto* custom_scale = new QSpinBox(page);
    custom_scale->setObjectName(QStringLiteral("customScaleSpin"));
    custom_scale->setRange(kSmallestCustomScale, kLargestCustomScale);
    custom_scale->setSuffix(QStringLiteral("%"));
    custom_scale->setKeyboardTracking(false);  // not while the digits are typed
    custom_scale->setValue(settings_.GetPreviewCustomScale());
    const auto enable_custom_scale = [display, custom_scale] {
        custom_scale->setEnabled(display->currentData().toInt() ==
                                 static_cast<int>(DisplayMode::CustomScale));
    };
    enable_custom_scale();
    connect(display, &QComboBox::currentIndexChanged, this, [this, display, enable_custom_scale] {
        settings_.SetPreviewDisplayMode(static_cast<DisplayMode>(display->currentData().toInt()));
        Changed("viewer.preview_mode.display_mode");
        enable_custom_scale();
    });
    connect(custom_scale, &QSpinBox::valueChanged, this, [this](int value) {
        settings_.SetPreviewCustomScale(value);
        Changed("viewer.preview_mode.custom_scale");
    });
    // No focus proxy (the label's key goes to the list): set before the
    // controls were in the row, it was in the focus chain after them, and
    // Tab went from the custom scale back to the list (M14).
    auto* display_row = new QWidget(page);
    display_row->setObjectName(QStringLiteral("displayModeRow"));
    auto* display_layout = new QHBoxLayout(display_row);
    display_layout->setContentsMargins(0, 0, 0, 0);
    display_layout->addWidget(display, 1);
    display_layout->addWidget(custom_scale);
    AddRow(form, tr("D&isplay mode:"), display, display_row);

    // The double page (docs/milestones/M13-double-page.md, 圖 6): D, and its
    // rules under it, which can be set in the single page too (M13: not
    // greyed out). Above the reading and the page turn directions
    // (M26.5-04).
    QCheckBox* double_page =
        check("doublePageCheck", tr("Show two pages &side by side"), settings_.GetDoublePage(),
              &Settings::SetDoublePage, "viewer.double_page.enabled");
    QCheckBox* first_page_single =
        check("firstPageSingleCheck", tr("Show the first page &alone (the cover)"),
              settings_.GetDoublePageFirstPageSingle(), &Settings::SetDoublePageFirstPageSingle,
              "viewer.double_page.first_page_single");
    QCheckBox* wide_page_single =
        check("widePageSingleCheck", tr("Show wide pages a&lone"),
              settings_.GetDoublePageWidePageSingle(), &Settings::SetDoublePageWidePageSingle,
              "viewer.double_page.wide_page_single");
    // The threshold of a wide page after it, in its line (M27, 設計重點 4,
    // 圖 9); only while wide pages are alone, kept while they are paired.
    auto* wide_page_ratio = new QDoubleSpinBox(page);
    wide_page_ratio->setObjectName(QStringLiteral("widePageRatioSpin"));
    wide_page_ratio->setRange(kSmallestWidePageRatio, kLargestWidePageRatio);
    wide_page_ratio->setDecimals(2);
    wide_page_ratio->setSingleStep(0.05);
    wide_page_ratio->setKeyboardTracking(false);  // not while the digits are typed
    wide_page_ratio->setValue(settings_.GetDoublePageWidePageRatio());
    connect(wide_page_ratio, &QDoubleSpinBox::valueChanged, this, [this](double ratio) {
        settings_.SetDoublePageWidePageRatio(ratio);
        Changed("viewer.double_page.wide_page_ratio");
    });
    // In few words: the page's widest line in English, with "greater than"
    // the dialog was all but as wide as a 1920-pixel screen at 32 points
    // (M27 工作項目 12).
    auto* wide_page_ratio_words = new QLabel(tr("Width ÷ height >"), page);
    wide_page_ratio_words->setObjectName(QStringLiteral("widePageRatioLabel"));
    wide_page_ratio_words->setBuddy(wide_page_ratio);
    const auto enable_wide_page_ratio = [wide_page_single, wide_page_ratio, wide_page_ratio_words] {
        wide_page_ratio->setEnabled(wide_page_single->isChecked());
        wide_page_ratio_words->setEnabled(wide_page_single->isChecked());
    };
    enable_wide_page_ratio();
    connect(wide_page_single, &QCheckBox::toggled, this, enable_wide_page_ratio);
    auto* wide_page_row =
        new CheckBoxLine(wide_page_single, {wide_page_ratio_words, wide_page_ratio}, page);
    wide_page_row->setObjectName(QStringLiteral("widePageRow"));
    AddRow(form, tr("Double page:"), double_page,
           Stack({double_page, Indented(first_page_single), Indented(wide_page_row),
                  Indented(Note(tr("These two are for the double page."), page))}));

    auto* direction = new QComboBox(page);
    direction->setObjectName(QStringLiteral("readingDirectionCombo"));
    direction->addItem(tr("Right to Left"), static_cast<int>(ReadingDirection::RightToLeft));
    direction->addItem(tr("Left to Right"), static_cast<int>(ReadingDirection::LeftToRight));
    direction->setCurrentIndex(
        direction->findData(static_cast<int>(settings_.GetReadingDirection())));
    connect(direction, &QComboBox::currentIndexChanged, this, [this, direction] {
        settings_.SetReadingDirection(
            static_cast<ReadingDirection>(direction->currentData().toInt()));
        Changed("viewer.reading_direction");
    });
    // Under each of the two, a picture of it as chosen (M26.5-03).
    auto* reading_picture = new DirectionPicture(DirectionPicture::Kind::Reading, page);
    reading_picture->setObjectName(QStringLiteral("readingDirectionPicture"));
    AddRow(form, tr("Reading dir&ection:"), direction,
           Stack({direction,
                  Note(tr("Where pages wider than the window start, and on which side each "
                          "spread's first page is"),
                       page),
                  reading_picture}));

    // Which way → and ← turn the pages (M26.5, 圖 2): which of Turn Page
    // Left to Right and Right to Left is the next page, whatever their keys
    // are; the note says the keys as they are now. The way the next page is
    // turned, as the owner named them (M26.5-01): the reading direction's
    // words in English, but not in Chinese (由右向左, not 由右至左).
    auto* arrows = new QComboBox(page);
    arrows->setObjectName(QStringLiteral("arrowKeysCombo"));
    arrows->addItem(tr("Left to Right", "the way the next page is turned"),
                    static_cast<int>(ArrowKeyTurn::RightNext));
    arrows->addItem(tr("Right to Left", "the way the next page is turned"),
                    static_cast<int>(ArrowKeyTurn::LeftNext));
    arrows->addItem(tr("Same as the Reading Direction"),
                    static_cast<int>(ArrowKeyTurn::ByReadingDirection));
    arrows->setCurrentIndex(arrows->findData(static_cast<int>(settings_.GetArrowKeyTurn())));
    connect(arrows, &QComboBox::currentIndexChanged, this, [this, arrows] {
        settings_.SetArrowKeyTurn(static_cast<ArrowKeyTurn>(arrows->currentData().toInt()));
        Changed("viewer.arrow_keys");
    });
    arrow_keys_note_ = Note(GetArrowKeysNote(), page);
    arrow_keys_note_->setObjectName(QStringLiteral("arrowKeysNote"));
    auto* turn_picture = new DirectionPicture(DirectionPicture::Kind::PageTurn, page);
    turn_picture->setObjectName(QStringLiteral("pageTurnPicture"));
    AddRow(form, tr("Page turn dire&ction:"), arrows,
           Stack({arrows, arrow_keys_note_, turn_picture}));
    // By the reading direction, the page turned as the preview mode turns it.
    const auto show_directions = [direction, arrows, reading_picture, turn_picture] {
        const auto reading = static_cast<ReadingDirection>(direction->currentData().toInt());
        reading_picture->SetLeftToRight(reading == ReadingDirection::LeftToRight);
        turn_picture->SetLeftToRight(
            IsRightNext(static_cast<ArrowKeyTurn>(arrows->currentData().toInt()), reading));
    };
    show_directions();
    connect(direction, &QComboBox::currentIndexChanged, this, show_directions);
    connect(arrows, &QComboBox::currentIndexChanged, this, show_directions);

    // Turning wide pages in a tall window (docs/milestones/M27-display-and-
    // switching.md, 設計重點 3, 圖 9): after the page turn direction (M27-14,
    // the owner; under the double page, whose pages shown alone it turns,
    // before).
    auto* auto_rotate = new QComboBox(page);
    auto_rotate->setObjectName(QStringLiteral("autoRotateCombo"));
    auto_rotate->addItem(tr("Don't Rotate"), static_cast<int>(AutoRotation::None));
    auto_rotate->addItem(tr("Rotate Right 90°"), static_cast<int>(AutoRotation::Clockwise));
    auto_rotate->addItem(tr("Rotate Left 90°"), static_cast<int>(AutoRotation::Counterclockwise));
    auto_rotate->setCurrentIndex(
        auto_rotate->findData(static_cast<int>(settings_.GetAutoRotation())));
    connect(auto_rotate, &QComboBox::currentIndexChanged, this, [this, auto_rotate] {
        settings_.SetAutoRotation(static_cast<AutoRotation>(auto_rotate->currentData().toInt()));
        Changed("viewer.preview_mode.auto_rotate");
    });
    AddRow(form, tr("Auto-rotate &wide pages:"), auto_rotate,
           Stack({auto_rotate,
                  Note(tr("In a portrait window, a landscape page shown alone is turned to "
                          "portrait"),
                       page)}));

    // The wheel and the click on the mouse's tab since M26; the control bars
    // on General's layout since M28.

    connect(
        AddRestoreButton(page, QStringLiteral("previewDefaults")), &QPushButton::clicked, this,
        [display, custom_scale, direction, arrows, double_page, first_page_single, wide_page_single,
         wide_page_ratio, auto_rotate] {
            const Settings defaults{QString()};  // never loaded: every value is the default
            display->setCurrentIndex(
                display->findData(static_cast<int>(defaults.GetPreviewDisplayMode())));
            custom_scale->setValue(defaults.GetPreviewCustomScale());
            direction->setCurrentIndex(
                direction->findData(static_cast<int>(defaults.GetReadingDirection())));
            arrows->setCurrentIndex(arrows->findData(static_cast<int>(defaults.GetArrowKeyTurn())));
            double_page->setChecked(defaults.GetDoublePage());
            first_page_single->setChecked(defaults.GetDoublePageFirstPageSingle());
            wide_page_single->setChecked(defaults.GetDoublePageWidePageSingle());
            wide_page_ratio->setValue(defaults.GetDoublePageWidePageRatio());
            auto_rotate->setCurrentIndex(
                auto_rotate->findData(static_cast<int>(defaults.GetAutoRotation())));
        });
    return page;
}

QWidget* SettingsDialog::CreateViewingPage()
{
    // What the preview and the reading modes share (General's), then the
    // animations' (a tab of their own since M12-06): one page since M32.5
    // (docs/milestones/M32.5-interface-structure.md, 實作時的決定 1, the
    // owner's mock-up). The letters taken twice then moved: the shrinking's
    // to H (V is the page's), the animations' to O, W and Y (U is Restore
    // Defaults').
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);

    // What the preview and the reading modes share (M15: on the Preview tab
    // before, General's until M32.5). The interpolation as the menu names
    // them (docs/milestones/M11-interpolation.md, 圖 2).
    AddSection(form, tr("Display",
                        "the first group of the viewing settings: the pages on the "
                        "screen"));
    // First, the layout's bars (docs/milestones/M28-layout.md, 設計重點 7,
    // 圖 1; M28-01): a check box for each, checked when it always shows, what
    // unchecked is under them; the left bar third (docs/milestones/
    // M28.5-left-bar.md, 設計重點 2.1, 圖 5). No letters: none of their words
    // is left on the page.
    const auto bar_box = [this, page](const char* name, const QString& text, LayoutBar bar,
                                      const char* key) {
        auto* box = new QCheckBox(text, page);
        box->setObjectName(QLatin1String(name));
        box->setChecked(settings_.GetBarMode(bar) == BarMode::Shown);
        connect(box, &QCheckBox::toggled, this, [this, bar, key](bool shown) {
            settings_.SetBarMode(bar, shown ? BarMode::Shown : BarMode::AutoHide);
            Changed(key);
        });
        return box;
    };
    QCheckBox* top_bar =
        bar_box("layoutTopBarCheck", TopBarText(), LayoutBar::Top, "ui.layout.top_bar");
    QCheckBox* bottom_bar =
        bar_box("layoutBottomBarCheck", tr("Bottom bar (page slider, status bar)"),
                LayoutBar::Bottom, "ui.layout.bottom_bar");
    QCheckBox* left_bar = bar_box("layoutLeftBarCheck", tr("Left bar (icon bar)"), LayoutBar::Left,
                                  "ui.layout.left_bar");
    QLabel* layout_note = Note(
        tr("Unchecked, a bar hides automatically: it shows when the mouse goes to its edge"), page);
    layout_note->setObjectName(QStringLiteral("layoutNote"));
    AddRow(form, tr("Layout:"), top_bar,
           Stack({RowOrColumn({top_bar, bottom_bar, left_bar}), layout_note}));
    auto* interpolation = new QComboBox(page);
    interpolation->setObjectName(QStringLiteral("interpolationCombo"));
    for (const Interpolation each : kInterpolations) {
        interpolation->addItem(InterpolationLabel(each), static_cast<int>(each));
    }
    interpolation->setCurrentIndex(
        interpolation->findData(static_cast<int>(settings_.GetPreviewInterpolation())));
    connect(interpolation, &QComboBox::currentIndexChanged, this, [this, interpolation] {
        const auto chosen = static_cast<Interpolation>(interpolation->currentData().toInt());
        settings_.SetPreviewInterpolation(chosen);
        Changed("viewer.preview_mode.interpolation");
    });
    AddRow(form, tr("Scaling &Quality:"), interpolation,
           Stack({interpolation,
                  Note(tr("Auto: smooth when shrinking (area averaging), high quality when "
                          "enlarging (bicubic)"),
                       page)}));

    // Only shrinking (docs/milestones/M27-display-and-switching.md, 設計重點
    // 1, 圖 8): the row says what, the box how. "Shrink Only" as the menus
    // name it would have no letter of its own here (實作時的決定 1).
    auto* shrink_only = new QCheckBox(tr("S&hrink only, never enlarge"), page);
    shrink_only->setObjectName(QStringLiteral("shrinkOnlyCheck"));
    shrink_only->setChecked(settings_.GetShrinkOnly());
    connect(shrink_only, &QCheckBox::toggled, this, [this](bool shrink) {
        settings_.SetShrinkOnly(shrink);
        Changed("viewer.shrink_only");
    });
    AddRow(
        form, tr("Image size:"), shrink_only,
        Stack({shrink_only,
               Note(tr("Fit window, width and height, and the reading mode's page width"), page)}));

    // The pages' background (設計重點 2, 圖 8): a colour of the list, or one
    // picked from "Custom…" or the swatch beside it, which shows the colour.
    // The row made first, before the list in the Tab order: made after it,
    // the row came after the swatch, and Tab from the swatch went to the
    // list again (the row's focus proxy).
    using Kind = PageBackground::Kind;
    auto* background_row = new QWidget(page);
    auto* background = new QComboBox(background_row);
    background->setObjectName(QStringLiteral("backgroundCombo"));
    background->addItem(tr("Same as the Theme"), static_cast<int>(Kind::Theme));
    background->addItem(tr("Black"), static_cast<int>(Kind::Black));
    background->addItem(tr("White"), static_cast<int>(Kind::White));
    background->addItem(tr("Gray"), static_cast<int>(Kind::Gray));
    background->addItem(tr("Custom…"), static_cast<int>(Kind::Custom));
    auto* swatch = new ColorSwatch(background_row);
    swatch->setObjectName(QStringLiteral("backgroundSwatch"));
    swatch->setToolTip(tr("Choose a color"));
    swatch->setAccessibleName(tr("Choose a color"));
    // The list (without applying it again) and the swatch as background is.
    const auto show_background = [background, swatch](const PageBackground& value) {
        const QSignalBlocker blocker(background);
        background->setCurrentIndex(background->findData(static_cast<int>(value.kind)));
        swatch->SetColor(value.GetColor());
    };
    show_background(settings_.GetPageBackground());
    const auto set_background = [this, show_background](const PageBackground& value) {
        show_background(value);
        if (value != settings_.GetPageBackground()) {
            settings_.SetPageBackground(value);
            Changed("viewer.background");
        }
    };
    // Custom… chosen again from the list, which then does not change, picks
    // another colour (ST-07, M31.5); moved onto with the keys or the wheel,
    // the list changes, then is activated: picked once, by the change.
    auto picked_by_change = std::make_shared<bool>(false);
    connect(background, &QComboBox::currentIndexChanged, this,
            [this, background, show_background, set_background, picked_by_change] {
                const auto kind = static_cast<Kind>(background->currentData().toInt());
                if (kind != Kind::Custom) {
                    set_background(PageBackground{.kind = kind});
                    return;
                }
                *picked_by_change = true;
                // Cancelled: the list back to the background as it is.
                if (const std::optional<QColor> color = PickBackgroundColor()) {
                    set_background(PageBackground{.kind = kind, .custom = *color});
                } else {
                    show_background(settings_.GetPageBackground());
                }
            });
    connect(swatch, &QPushButton::clicked, this, [this, set_background] {
        if (const std::optional<QColor> color = PickBackgroundColor()) {
            set_background(PageBackground{.kind = Kind::Custom, .custom = *color});
        }
    });
    connect(background, &QComboBox::activated, this,
            [this, background, set_background, picked_by_change](int index) {
                if (std::exchange(*picked_by_change, false) ||
                    static_cast<Kind>(background->itemData(index).toInt()) != Kind::Custom) {
                    return;
                }
                if (const std::optional<QColor> color = PickBackgroundColor()) {
                    set_background(PageBackground{.kind = Kind::Custom, .custom = *color});
                }
            });
    background_row->setFocusProxy(background);
    auto* background_layout = new QHBoxLayout(background_row);
    background_layout->setContentsMargins(0, 0, 0, 0);
    background_layout->addWidget(background, 1);
    background_layout->addWidget(swatch);
    AddRow(form, tr("&Background:"), background, background_row);

    // Past the first and the last pages, and going to a page: a group of
    // their own since M32.5.
    AddSection(form, tr("Turning Pages"));
    auto* at_last_page = new QComboBox(page);
    at_last_page->setObjectName(QStringLiteral("atLastPageCombo"));
    at_last_page->addItem(tr("Go to the Next Folder"), static_cast<int>(AtLastPage::NextFolder));
    at_last_page->addItem(tr("Back to the First Page"), static_cast<int>(AtLastPage::FirstPage));
    at_last_page->addItem(tr("Stay on the Last Page"), static_cast<int>(AtLastPage::Stay));
    at_last_page->setCurrentIndex(
        at_last_page->findData(static_cast<int>(settings_.GetAtLastPage())));
    connect(at_last_page, &QComboBox::currentIndexChanged, this, [this, at_last_page] {
        settings_.SetAtLastPage(static_cast<AtLastPage>(at_last_page->currentData().toInt()));
        Changed("viewer.preview_mode.at_last_page");
    });
    AddRow(form, tr("&After the last page:"), at_last_page, at_last_page);

    // Where turning back from the first page opens the previous folder
    // (docs/milestones/M27-display-and-switching.md, M27-01): only when the
    // last page goes on to the next folder (turning back from the first
    // page stays there otherwise), as the animations' when decoding cannot
    // keep up is only with autoplay. "Before the first page", beside "After
    // the last page", would have no letter of its own here.
    auto* previous_folder_page = new QComboBox(page);
    previous_folder_page->setObjectName(QStringLiteral("previousFolderPageCombo"));
    previous_folder_page->addItem(tr("Previous Folder's First Page"),
                                  static_cast<int>(PreviousFolderPage::FirstPage));
    previous_folder_page->addItem(tr("Previous Folder's Last Page"),
                                  static_cast<int>(PreviousFolderPage::LastPage));
    previous_folder_page->setCurrentIndex(
        previous_folder_page->findData(static_cast<int>(settings_.GetPreviousFolderPage())));
    connect(previous_folder_page, &QComboBox::currentIndexChanged, this,
            [this, previous_folder_page] {
                settings_.SetPreviousFolderPage(
                    static_cast<PreviousFolderPage>(previous_folder_page->currentData().toInt()));
                Changed("viewer.preview_mode.previous_folder_page");
            });
    const auto enable_previous_folder_page = [at_last_page, previous_folder_page] {
        previous_folder_page->setEnabled(at_last_page->currentData().toInt() ==
                                         static_cast<int>(AtLastPage::NextFolder));
    };
    enable_previous_folder_page();
    connect(at_last_page, &QComboBox::currentIndexChanged, this, enable_previous_folder_page);
    AddRow(form, tr("Paging ba&ck past the first page:"), previous_folder_page,
           previous_folder_page);

    // The page slider's thumbnails, when it is dragged and when the keys
    // operate it (docs/milestones/M9.5-keyboard.md).
    auto* thumbnails = new QCheckBox(tr("&Show thumbnails"), page);
    thumbnails->setObjectName(QStringLiteral("sliderThumbnailsCheck"));
    thumbnails->setChecked(settings_.GetSliderThumbnails());
    connect(thumbnails, &QCheckBox::toggled, this, [this](bool show) {
        settings_.SetSliderThumbnails(show);
        Changed("viewer.preview_mode.slider_thumbnails");
    });
    AddRow(form, tr("Going to a page:"), thumbnails, thumbnails);

    // docs/milestones/M12-animation.md, 圖 4: autoplay and looping first,
    // before what autoplay decides (M15).
    const auto check = [this, page](const char* name, const QString& text, bool on,
                                    void (Settings::*set)(bool), const char* key) {
        auto* box = new QCheckBox(text, page);
        box->setObjectName(QLatin1String(name));
        box->setChecked(on);
        connect(box, &QCheckBox::toggled, this, [this, set, key](bool checked) {
            (settings_.*set)(checked);
            Changed(key);
        });
        return box;
    };

    AddSection(form, tr("Animation"));
    QCheckBox* autoplay =
        check("animationAutoplayCheck", tr("Aut&oplay"), settings_.GetPreviewAnimationAutoplay(),
              &Settings::SetPreviewAnimationAutoplay, "viewer.preview_mode.animation_autoplay");
    QCheckBox* loop =
        check("animationLoopCheck", tr("&Loop"), settings_.GetPreviewAnimationLoop(),
              &Settings::SetPreviewAnimationLoop, "viewer.preview_mode.animation_loop");
    AddRow(form, tr("Playing:"), autoplay, Stack({autoplay, loop}));

    // 來不及處理影格時 (M12-08; 解碼跟不上時 before M33, R4-U76): what
    // autoplay does then; greyed out without it.
    auto* too_slow = new QComboBox(page);
    too_slow->setObjectName(QStringLiteral("animationTooSlowCombo"));
    too_slow->addItem(tr("Don't Autoplay (Show a Notice)"), true);
    too_slow->addItem(tr("Play as Usual"), false);
    too_slow->setCurrentIndex(too_slow->findData(settings_.GetPreviewAnimationStopWhenTooSlow()));
    connect(too_slow, &QComboBox::currentIndexChanged, this, [this, too_slow] {
        const bool stop = too_slow->currentData().toBool();
        settings_.SetPreviewAnimationStopWhenTooSlow(stop);
        Changed("viewer.preview_mode.animation_too_slow");
    });
    too_slow->setEnabled(autoplay->isChecked());
    connect(autoplay, &QCheckBox::toggled, too_slow, &QWidget::setEnabled);
    // No longer than the label before it: the labels' column, and with it the
    // dialog, no wider in English.
    AddRow(form, tr("&When frames cannot keep up:"), too_slow,
           Stack({too_slow,
                  Note(tr("Animations whose frames do not all fit, when preparing them takes "
                          "longer than playing them."),
                       page)}));

    auto* speed = new QComboBox(page);
    speed->setObjectName(QStringLiteral("animationSpeedCombo"));
    for (const double each : kAnimationSpeeds) {
        speed->addItem(AnimationSpeedText(each), each);
    }
    speed->setCurrentIndex(speed->findData(settings_.GetPreviewAnimationSpeed()));
    connect(speed, &QComboBox::currentIndexChanged, this, [this, speed] {
        const double chosen = speed->currentData().toDouble();
        settings_.SetPreviewAnimationSpeed(chosen);
        Changed("viewer.preview_mode.animation_speed");
    });
    AddRow(form, tr("Pla&yback speed:"), speed, speed);

    // The double page's two side by side (docs/milestones/M13-double-page.md,
    // 圖 6).
    AddSection(form, tr("Animation in Double Page"));
    auto* double_page = new QComboBox(page);
    double_page->setObjectName(QStringLiteral("animationDoublePageCombo"));
    double_page->addItem(tr("Play Both"), static_cast<int>(DoublePageAnimation::PlayBoth));
    double_page->addItem(tr("Play in Reading Order"),
                         static_cast<int>(DoublePageAnimation::InOrder));
    double_page->addItem(tr("Show One at a Time"), static_cast<int>(DoublePageAnimation::Single));
    double_page->setCurrentIndex(
        double_page->findData(static_cast<int>(settings_.GetPreviewAnimationDoublePage())));
    connect(double_page, &QComboBox::currentIndexChanged, this, [this, double_page] {
        settings_.SetPreviewAnimationDoublePage(
            static_cast<DoublePageAnimation>(double_page->currentData().toInt()));
        Changed("viewer.preview_mode.animation_double_page");
    });
    AddRow(form, tr("&In the double page:"), double_page,
           Stack({double_page,
                  Note(tr("When both pages of a spread are animations. In reading order: each "
                          "plays a round in turn, starting with the first page."),
                       page)}));

    connect(
        AddRestoreButton(page, QStringLiteral("viewingDefaults")), &QPushButton::clicked, this,
        [top_bar, bottom_bar, left_bar, interpolation, shrink_only, set_background, at_last_page,
         previous_folder_page, thumbnails, autoplay, loop, speed, too_slow, double_page] {
            const Settings defaults{QString()};  // never loaded: every value is the default
            top_bar->setChecked(defaults.GetBarMode(LayoutBar::Top) == BarMode::Shown);
            bottom_bar->setChecked(defaults.GetBarMode(LayoutBar::Bottom) == BarMode::Shown);
            left_bar->setChecked(defaults.GetBarMode(LayoutBar::Left) == BarMode::Shown);
            interpolation->setCurrentIndex(
                interpolation->findData(static_cast<int>(defaults.GetPreviewInterpolation())));
            shrink_only->setChecked(defaults.GetShrinkOnly());
            set_background(defaults.GetPageBackground());
            at_last_page->setCurrentIndex(
                at_last_page->findData(static_cast<int>(defaults.GetAtLastPage())));
            previous_folder_page->setCurrentIndex(
                previous_folder_page->findData(static_cast<int>(defaults.GetPreviousFolderPage())));
            thumbnails->setChecked(defaults.GetSliderThumbnails());
            autoplay->setChecked(defaults.GetPreviewAnimationAutoplay());
            loop->setChecked(defaults.GetPreviewAnimationLoop());
            speed->setCurrentIndex(speed->findData(defaults.GetPreviewAnimationSpeed()));
            too_slow->setCurrentIndex(
                too_slow->findData(defaults.GetPreviewAnimationStopWhenTooSlow()));
            double_page->setCurrentIndex(
                double_page->findData(static_cast<int>(defaults.GetPreviewAnimationDoublePage())));
        });
    return page;
}

QWidget* SettingsDialog::CreateReadingPage()
{
    // docs/milestones/M14-reading-mode.md, 圖 3; in groups (M15). The
    // interpolation is shared with the preview mode, on the General tab.
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);
    const auto check = [this, page](const char* name, const QString& text, bool on,
                                    void (Settings::*set)(bool), const char* key) {
        auto* box = new QCheckBox(text, page);
        box->setObjectName(QLatin1String(name));
        box->setChecked(on);
        connect(box, &QCheckBox::toggled, this, [this, set, key](bool checked) {
            (settings_.*set)(checked);
            Changed(key);
        });
        return box;
    };
    const auto spin = [page](const char* name, int least, int most, int value) {
        auto* box = new QSpinBox(page);
        box->setObjectName(QLatin1String(name));
        box->setRange(least, most);
        box->setKeyboardTracking(false);  // not while the digits are typed
        box->setValue(value);
        return box;
    };

    // The page width (M14-01): the percent of the width that fits, or the
    // original size; the percent, and the most pixels (0: no limit; below the
    // least, the least), only for the percent.
    AddSection(form, tr("Page Width"));
    auto* mode = new QComboBox(page);
    mode->setObjectName(QStringLiteral("readingWidthModeCombo"));
    mode->addItem(tr("Percent of the window width"), false);
    mode->addItem(tr("Original size"), true);
    mode->setCurrentIndex(settings_.GetReadingOriginalSize() ? 1 : 0);
    AddRow(form, tr("Typ&e:"), mode, mode);  // Y the memory's tab's (M26)
    QSpinBox* percent = spin("readingWidthPercentSpin", ReadingLayout::kMinWidthPercent,
                             ReadingLayout::kMaxWidthPercent, settings_.GetReadingWidthPercent());
    percent->setSuffix(QStringLiteral("%"));
    connect(percent, &QSpinBox::valueChanged, this, [this](int value) {
        settings_.SetReadingWidthPercent(value);
        Changed("viewer.reading_mode.max_width_percent");
    });
    // Typed or chosen, no limit the first of the list (M16).
    auto* most = new NumberCombo(
        tr("No limit"), kUsualReadingMaxWidths, 0, kLargestReadingMaxWidth,
        [](int pixels) { return tr("%1 pixels").arg(pixels); }, page);
    most->setObjectName(QStringLiteral("readingMaxWidthCombo"));
    most->SetValue(settings_.GetReadingMaxWidth());
    most->on_changed = [this, most](int pixels) {
        settings_.SetReadingMaxWidth(pixels);
        if (settings_.GetReadingMaxWidth() != pixels) {
            most->SetValue(settings_.GetReadingMaxWidth());  // shown as it is written
            return;
        }
        Changed("viewer.reading_mode.max_width_px");
    };
    // The two boxes where the language's words put them.
    auto* width_row = new QWidget(page);
    width_row->setObjectName(QStringLiteral("readingWidthRow"));
    width_row->setFocusProxy(percent);
    auto* width_layout = new QHBoxLayout(width_row);
    width_layout->setContentsMargins(0, 0, 0, 0);
    const QString pattern = tr("%1 of the window width, at most %2");
    static const QRegularExpression places(QStringLiteral("%[12]"));
    const auto add_text = [width_row, width_layout](const QString& text) {
        if (!text.trimmed().isEmpty()) {
            width_layout->addWidget(new QLabel(text.trimmed(), width_row));
        }
    };
    bool percent_placed = false;
    bool most_placed = false;
    qsizetype from = 0;
    for (QRegularExpressionMatchIterator it = places.globalMatch(pattern); it.hasNext();) {
        const QRegularExpressionMatch match = it.next();
        add_text(pattern.mid(from, match.capturedStart() - from));
        const bool is_percent = match.captured() == QLatin1String("%1");
        if (is_percent && !percent_placed) {
            width_layout->addWidget(percent);
            percent_placed = true;
        } else if (!is_percent && !most_placed) {
            width_layout->addWidget(most);
            most_placed = true;
        }
        from = match.capturedEnd();
    }
    add_text(pattern.mid(from));
    if (!percent_placed) {
        width_layout->addWidget(percent);  // a translation without its place
    }
    if (!most_placed) {
        width_layout->addWidget(most);
    }
    width_layout->addStretch(1);
    // The range of the limit (M16-01, the owner): far more than its list,
    // and below the least it is the least.
    reading_width_note_ = Note(GetReadingWidthNote(), page);
    reading_width_note_->setObjectName(QStringLiteral("readingWidthNote"));
    AddRow(form, tr("&Width:"), percent, Stack({width_row, reading_width_note_}));
    width_row->setEnabled(!settings_.GetReadingOriginalSize());
    connect(mode, &QComboBox::currentIndexChanged, this, [this, mode, width_row] {
        const bool original = mode->currentData().toBool();
        settings_.SetReadingOriginalSize(original);
        width_row->setEnabled(!original);
        Changed("viewer.reading_mode.width_mode");
    });

    // Spacing: Layout is the viewing page's (R4-U80, M33).
    AddSection(form, tr("Spacing and Scrolling"));
    QSpinBox* gap =
        spin("readingPageGapSpin", 0, kLargestReadingPageGap, settings_.GetReadingPageGap());
    gap->setSuffix(tr(" pixels"));
    connect(gap, &QSpinBox::valueChanged, this, [this](int value) {
        settings_.SetReadingPageGap(value);
        Changed("viewer.reading_mode.page_gap");
    });
    auto* gap_row = new QWidget(page);
    gap_row->setObjectName(QStringLiteral("readingGapRow"));
    gap_row->setFocusProxy(gap);
    auto* gap_layout = new QHBoxLayout(gap_row);
    gap_layout->setContentsMargins(0, 0, 0, 0);
    gap_layout->addWidget(gap);
    gap_layout->addStretch(1);
    AddRow(form, tr("G&ap between pages:"), gap, gap_row);
    QCheckBox* smooth =
        check("readingSmoothScrollingCheck", tr("&Smooth scrolling"),
              settings_.GetReadingSmoothScrolling(), &Settings::SetReadingSmoothScrolling,
              "viewer.reading_mode.smooth_scrolling");
    AddRow(form, tr("Scrolling:"), smooth, smooth);
    // Its control bars on General's layout since M28 (its own before, M14).

    connect(AddRestoreButton(page, QStringLiteral("readingDefaults")), &QPushButton::clicked, this,
            [mode, percent, most, gap, smooth] {
                const Settings defaults{QString()};  // never loaded: every value is the default
                mode->setCurrentIndex(defaults.GetReadingOriginalSize() ? 1 : 0);
                percent->setValue(defaults.GetReadingWidthPercent());
                most->SetValue(defaults.GetReadingMaxWidth());
                gap->setValue(defaults.GetReadingPageGap());
                smooth->setChecked(defaults.GetReadingSmoothScrolling());
            });
    return page;
}

QWidget* SettingsDialog::CreateFileOperationsPage()
{
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);

    // A choice with a label as the other settings: a box without a label was
    // easy to miss (M6-04). Here since M9.5, first, with the confirmation of
    // moving to the trash under it, which only that method has.
    AddSection(form, tr("Deleting"));
    auto* delete_method = new QComboBox(page);
    delete_method->setObjectName(QStringLiteral("deleteMethodCombo"));
#ifdef Q_OS_WIN
    delete_method->addItem(tr("Move to the Recycle Bin"), true);
#else
    delete_method->addItem(tr("Move to the Trash"), true);
#endif
    delete_method->addItem(tr("Delete Permanently"), false);
    delete_method->setCurrentIndex(delete_method->findData(settings_.GetUseTrash()));
    connect(delete_method, &QComboBox::currentIndexChanged, this, [this, delete_method] {
        const bool use = delete_method->currentData().toBool();
        settings_.SetUseTrash(use);
        confirm_trash_->setEnabled(use);  // deleting for good always asks
        Changed("file_operations.use_trash");
    });
#ifdef Q_OS_WIN
    confirm_trash_ = new QCheckBox(tr("&Ask before moving items to the Recycle Bin"), page);
#else
    confirm_trash_ = new QCheckBox(tr("&Ask before moving items to the Trash"), page);
#endif
    confirm_trash_->setObjectName(QStringLiteral("confirmTrashCheck"));
    confirm_trash_->setChecked(settings_.GetConfirmMoveToTrash());
    confirm_trash_->setEnabled(settings_.GetUseTrash());
    confirm_trash_->setToolTip(tr("Deleting permanently always asks."));
    connect(confirm_trash_, &QCheckBox::toggled, this, [this](bool confirm) {
        settings_.SetConfirmMoveToTrash(confirm);
        Changed("file_operations.confirm_move_to_trash");
    });
    AddRow(
        form, tr("Delete meth&od:"), delete_method,
        Stack({delete_method, Indented(confirm_trash_),
               Note(tr("Deleting permanently cannot be undone; Tsuzuku asks every time."), page)}));

    // The programs to open files with (docs/milestones/M30-startup-history.md,
    // 設計重點 4.1, 圖 3): each a name and a path, the first the one of Open
    // with External Program; the names edited where they are (F2, a double
    // click). The buttons beside the list, without letters: those of their
    // words are the page's or the categories'. Named for what it lists since
    // M32.5 (Opening before).
    AddSection(form, tr("External Programs"));
    external_programs_ = new ProgramList(page);
    external_programs_->setObjectName(QStringLiteral("externalProgramsList"));
    external_programs_->setHeaderLabels({tr("Name"), tr("Program")});
    external_programs_->setRootIsDecorated(false);
    external_programs_->setUniformRowHeights(true);
    external_programs_->setSelectionMode(QAbstractItemView::SingleSelection);
    external_programs_->setEditTriggers(QAbstractItemView::NoEditTriggers);  // the name only
    external_programs_->setTextElideMode(Qt::ElideMiddle);                   // the paths
    external_programs_->header()->setStretchLastSection(true);
    connect(external_programs_, &QTreeWidget::currentItemChanged, this,
            &SettingsDialog::UpdateProgramButtons);
    connect(external_programs_, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item) { external_programs_->editItem(item, 0); });
    auto* rename = new QShortcut(QKeySequence(Qt::Key_F2), external_programs_, nullptr, nullptr,
                                 Qt::WidgetShortcut);
    connect(rename, &QShortcut::activated, this, [this] {
        if (QTreeWidgetItem* item = external_programs_->currentItem()) {
            external_programs_->editItem(item, 0);
        }
    });
    // A name edited: as typed, without the spaces around it, or the file's
    // without one. The item kept (it is the one telling of its change).
    connect(external_programs_, &QTreeWidget::itemChanged, this,
            [this](QTreeWidgetItem* item, int column) {
                if (column != 0) {
                    return;
                }
                const QString typed = item->text(0).trimmed();
                const QString name =
                    typed.isEmpty()
                        ? QFileInfo(item->data(1, Qt::UserRole).toString()).completeBaseName()
                        : typed;
                if (name != item->text(0)) {
                    const QSignalBlocker blocker(external_programs_);
                    item->setText(0, name);
                }
                ApplyPrograms();
            });
    auto* add = new QPushButton(tr("Add…"), page);
    add->setObjectName(QStringLiteral("addProgramButton"));
    connect(add, &QPushButton::clicked, this, &SettingsDialog::AddProgram);
    remove_program_ = new QPushButton(tr("Remove"), page);
    remove_program_->setObjectName(QStringLiteral("removeProgramButton"));
    connect(remove_program_, &QPushButton::clicked, this, [this] {
        const int row = external_programs_->indexOfTopLevelItem(external_programs_->currentItem());
        if (row >= 0) {
            delete external_programs_->takeTopLevelItem(row);
            ApplyPrograms();
            ShowPrograms(std::min(row, external_programs_->topLevelItemCount() - 1));
        }
    });
    move_program_up_ = new QPushButton(tr("Move Up"), page);
    move_program_up_->setObjectName(QStringLiteral("moveProgramUpButton"));
    connect(move_program_up_, &QPushButton::clicked, this, [this] { MoveProgram(-1); });
    move_program_down_ = new QPushButton(tr("Move Down"), page);
    move_program_down_->setObjectName(QStringLiteral("moveProgramDownButton"));
    connect(move_program_down_, &QPushButton::clicked, this, [this] { MoveProgram(1); });
    auto* buttons = new QVBoxLayout;
    buttons->setContentsMargins(0, 0, 0, 0);
    for (QPushButton* button : {add, remove_program_, move_program_up_, move_program_down_}) {
        buttons->addWidget(button);
    }
    buttons->addStretch();
    auto* programs_row = new QWidget(page);
    programs_row->setFocusProxy(external_programs_);
    auto* programs_layout = new QHBoxLayout(programs_row);
    programs_layout->setContentsMargins(0, 0, 0, 0);
    programs_layout->addWidget(external_programs_, 1);
    programs_layout->addLayout(buttons);
    QWidget* programs_field = Stack(
        {programs_row, Note(tr("The first opens the files with Open with External Program; without "
                               "any, the program the system associates with them does."),
                            page)});
    // Level with the list and its buttons, as high as the list is with them
    // beside it; its key to the list. Its text beside the list's top, its
    // header, not in the middle of its height.
    auto* programs_label = new RowLabel(tr("&External programs:"), programs_row);
    programs_label->setBuddy(external_programs_);
    programs_label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    programs_label->setContentsMargins(0, external_programs_->frameWidth() + 2, 0, 0);
    form->addRow(programs_label, programs_field);
    ShowPrograms(0);

    // Advanced's before M32.5 (docs/milestones/M32.5-interface-structure.md,
    // 實作時的決定 1). H for the detection: O is the delete method's.
    // Names in archives that are not UTF-8 (docs/milestones/M9-zip-cbz.md,
    // 檔名的編碼): detected first, the encoding chosen when that cannot tell.
    AddSection(form, tr("Archives"));
    auto* detect = new QCheckBox(tr("Detect eac&h archive's encoding"), page);
    detect->setObjectName(QStringLiteral("detectEncodingCheck"));
    detect->setChecked(settings_.GetDetectFilenameEncoding());
    connect(detect, &QCheckBox::toggled, this, [this](bool on) {
        settings_.SetDetectFilenameEncoding(on);
        Changed("archive.detect_filename_encoding");
    });
    AddRow(form, tr("Names in archives:"), detect, detect);
    auto* encoding = new QComboBox(page);
    encoding->setObjectName(QStringLiteral("filenameEncodingCombo"));
    encoding->addItem(tr("Japanese (Shift-JIS)"), int(FilenameDecoder::Encoding::ShiftJis));
    encoding->addItem(tr("Traditional Chinese (Big5)"), int(FilenameDecoder::Encoding::Big5));
    encoding->addItem(tr("Simplified Chinese (GBK)"), int(FilenameDecoder::Encoding::Gbk));
    encoding->addItem(tr("Korean (EUC-KR)"), int(FilenameDecoder::Encoding::EucKr));
    encoding->setCurrentIndex(
        std::max(encoding->findData(int(settings_.GetFallbackFilenameEncoding())), 0));
    connect(encoding, &QComboBox::currentIndexChanged, this, [this, encoding] {
        const auto chosen = FilenameDecoder::Encoding(encoding->currentData().toInt());
        settings_.SetFallbackFilenameEncoding(chosen);
        Changed("archive.fallback_filename_encoding");
    });
    // Changing them opens the archive being read again, in the thumbnail mode
    // (MainWindow): said here (R2-U142, M31.5).
    QLabel* reopens = Note(tr("Changed while an archive is open, it is opened again, in the "
                              "thumbnail mode."),
                           page);
    reopens->setObjectName(QStringLiteral("archiveNamesNote"));
    AddRow(form, tr("Fallback en&coding:"), encoding,
           Stack({encoding,
                  Note(tr("For names that are not Unicode: tried first when detection "
                          "cannot tell, always used without it."),
                       page),
                  reopens}));

    connect(AddRestoreButton(page, QStringLiteral("fileOperationsDefaults")), &QPushButton::clicked,
            this, [this, delete_method, detect, encoding] {
                const Settings defaults{QString()};  // never loaded: every value is the default
                delete_method->setCurrentIndex(delete_method->findData(defaults.GetUseTrash()));
                // The names in archives too (M15: left out since M9).
                detect->setChecked(defaults.GetDetectFilenameEncoding());
                encoding->setCurrentIndex(
                    std::max(encoding->findData(int(defaults.GetFallbackFilenameEncoding())), 0));
                confirm_trash_->setChecked(defaults.GetConfirmMoveToTrash());
                if (settings_.GetExternalPrograms() != defaults.GetExternalPrograms()) {
                    settings_.SetExternalPrograms(defaults.GetExternalPrograms());
                    Changed("file_operations.external_programs");
                    ShowPrograms(0);
                }
            });
    return page;
}

void SettingsDialog::ShowPrograms(int current)
{
    const QSignalBlocker blocker(external_programs_);  // not itemChanged()
    external_programs_->clear();
    for (const ExternalProgram& program : settings_.GetExternalPrograms()) {
        auto* item = new QTreeWidgetItem(external_programs_,
                                         {program.name, QDir::toNativeSeparators(program.path)});
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setToolTip(1, PlainToolTip(QDir::toNativeSeparators(program.path)));
        item->setData(1, Qt::UserRole, program.path);
    }
    static_cast<ProgramList*>(external_programs_)->FitNames();
    if (QTreeWidgetItem* item = external_programs_->topLevelItem(current)) {
        external_programs_->setCurrentItem(item);
    }
    UpdateProgramButtons();
}

void SettingsDialog::ApplyPrograms()
{
    QList<ExternalProgram> programs;
    for (int row = 0; row < external_programs_->topLevelItemCount(); ++row) {
        const QTreeWidgetItem* item = external_programs_->topLevelItem(row);
        const QString path = item->data(1, Qt::UserRole).toString();
        QString name = item->text(0).trimmed();
        if (name.isEmpty()) {
            name = QFileInfo(path).completeBaseName();  // as the settings name it
        }
        programs << ExternalProgram{name, path};
    }
    if (programs != settings_.GetExternalPrograms()) {
        settings_.SetExternalPrograms(programs);
        Changed("file_operations.external_programs");
    }
}

void SettingsDialog::AddProgram()
{
    const QList<ExternalProgram> programs = settings_.GetExternalPrograms();
    // Where the last one is, as its path says (not made absolute from the
    // program's own folder).
    const QString folder =
        programs.isEmpty() ? QString() : QFileInfo(programs.constLast().path).path();
    std::optional<QString> path;
    if (program_chooser_) {
        path = program_chooser_(folder);
    } else {
#ifdef Q_OS_WIN
        // Shortcuts too: the program they point to is started (FileOperations).
        const QString filter = tr("Programs (*.exe *.lnk);;All files (*)");
#else
        const QString filter;
#endif
        const QString chosen =
            QFileDialog::getOpenFileName(this, tr("Choose a Program"), folder, filter);
        if (!chosen.isEmpty()) {
            path = chosen;
        }
    }
    external_programs_->setFocus();  // after the dialog, the keys on the list
    if (!path || path->trimmed().isEmpty()) {
        return;
    }
    QList<ExternalProgram> added = programs;
    added << ExternalProgram{QFileInfo(*path).completeBaseName(),
                             QDir::fromNativeSeparators(*path)};
    settings_.SetExternalPrograms(added);
    Changed("file_operations.external_programs");
    ShowPrograms(static_cast<int>(added.size()) - 1);
}

void SettingsDialog::MoveProgram(int step)
{
    const int row = external_programs_->indexOfTopLevelItem(external_programs_->currentItem());
    const int to = row + step;
    if (row < 0 || to < 0 || to >= external_programs_->topLevelItemCount()) {
        return;
    }
    QList<ExternalProgram> programs = settings_.GetExternalPrograms();
    programs.move(row, to);
    settings_.SetExternalPrograms(programs);
    Changed("file_operations.external_programs");
    ShowPrograms(to);
}

void SettingsDialog::UpdateProgramButtons()
{
    const int row = external_programs_->indexOfTopLevelItem(external_programs_->currentItem());
    const int count = external_programs_->topLevelItemCount();
    remove_program_->setEnabled(row >= 0);
    move_program_up_->setEnabled(row > 0);
    move_program_down_->setEnabled(row >= 0 && row + 1 < count);
}

QWidget* SettingsDialog::CreateMousePage()
{
    // docs/milestones/M26-shortcuts-and-mouse.md, 圖 2, 表 2: the preview
    // mode's settings and the reading mode's side by side, under their
    // titles; the reading mode's half empty in the rows it does not have.
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);
    const auto title = [page](const char* name, KeyContext mode) {
        auto* label = new QLabel(ShortcutsPage::ContextText(mode), page);
        label->setObjectName(QLatin1String(name));
        QFont bold = label->font();
        bold.setBold(true);
        label->setFont(bold);
        return label;
    };
    form->setWidget(form->rowCount(), QFormLayout::FieldRole,
                    new Columns(title("mousePreviewTitle", KeyContext::PreviewMode),
                                title("mouseReadingTitle", KeyContext::ReadingMode)));
    const auto new_list = [page](const char* name) {
        auto* list = new QComboBox(page);
        list->setObjectName(QLatin1String(name));
        list->setMinimumContentsLength(kMouseListCharacters);
        return list;
    };

    // How a click turns pages (設計重點 4.1): its halves by the reading
    // direction (M26-05).
    QComboBox* click = new_list("clickLayoutCombo");
    click->addItem(tr("Same as the Reading Direction"),
                   static_cast<int>(ClickLayout::ByReadingDirection));
    click->addItem(tr("Click Anywhere for the Next Page"),
                   static_cast<int>(ClickLayout::AnywhereNext));
    click->addItem(tr("Don't Turn Pages"), static_cast<int>(ClickLayout::None));
    click->setCurrentIndex(click->findData(static_cast<int>(settings_.GetPreviewClickLayout())));
    AddRow(form, tr("&Click:"), click, new Columns(click, nullptr));

    // What an input of a mode does (設計重點 3.1): none, or the right
    // button's context menu; an action of the mode; a global one, of the
    // file operations, the bookmarks or the animation (M26.5, 設計重點 2.3).
    // In the groups and the order of the shortcuts' tab, the group's name
    // before each (a line until M32.5, R2-U143); all of them, as with Show
    // All pressed.
    const auto actions = [this, &new_list](const char* name, KeyContext mode, MouseInput input,
                                           const char* key) {
        QComboBox* list = new_list(name);
        list->addItem(input == MouseInput::RightClick ? tr("Context Menu") : tr("None"), -1);
        for (const KeyContext context : KeyboardShortcutManager::ContextsIn(mode)) {
            for (const ShortcutsPage::Group group : ShortcutsPage::GroupsIn(context)) {
                AddGroupTitle(list, ShortcutsPage::GroupText(group));
                for (const KeyAction action : ShortcutsPage::GroupActions(group)) {
                    list->addItem(ShortcutsPage::ActionText(context, action),
                                  static_cast<int>(action));
                }
            }
        }
        new GroupTitleFonts(list);  // the group names bold, in the list's font
        const std::optional<KeyAction> action = settings_.GetMouseAction(mode, input);
        list->setCurrentIndex(list->findData(action.has_value() ? static_cast<int>(*action) : -1));
        connect(list, &QComboBox::currentIndexChanged, this, [this, list, mode, input, key] {
            const int data = list->currentData().toInt();
            settings_.SetMouseAction(
                mode, input, data < 0 ? std::nullopt : std::optional(static_cast<KeyAction>(data)));
            Changed(key);
        });
        return list;
    };
    // While a click turns pages, a quick second click turns another: no
    // double click in the preview mode then (設計重點 3.2), its note always
    // shown. The row's key to the reading mode's list, which takes the focus.
    QComboBox* preview_double = actions("previewDoubleClickCombo", KeyContext::PreviewMode,
                                        MouseInput::DoubleClick, "mouse.preview_double_click");
    QComboBox* reading_double = actions("readingDoubleClickCombo", KeyContext::ReadingMode,
                                        MouseInput::DoubleClick, "mouse.reading_double_click");
    QLabel* double_note = Note(tr("When clicks turn pages, clicking twice turns two pages."), page);
    double_note->setObjectName(QStringLiteral("doubleClickNote"));
    QWidget* double_row = Stack({new Columns(preview_double, reading_double), double_note});
    AddRow(form, tr("Doub&le-click:"), preview_double, double_row);
    auto* double_label = qobject_cast<QLabel*>(form->labelForField(double_row));
    const auto enable_double_click = [click, preview_double, reading_double, double_label] {
        const bool turns = click->currentData().toInt() != static_cast<int>(ClickLayout::None);
        preview_double->setEnabled(!turns);
        double_label->setBuddy(turns ? reading_double : preview_double);
    };
    enable_double_click();
    connect(click, &QComboBox::currentIndexChanged, this, [this, click, enable_double_click] {
        const auto layout = static_cast<ClickLayout>(click->currentData().toInt());
        settings_.SetPreviewClickLayout(layout);
        // None switches 1.0's off and keeps the layout (實作時的決定 20).
        if (layout == ClickLayout::None) {
            Changed("mouse.preview_click_to_turn");
        } else {
            Changed({"mouse.preview_click_to_turn", "mouse.preview_click_layout"});
        }
        enable_double_click();
    });

    QComboBox* preview_middle = actions("previewMiddleClickCombo", KeyContext::PreviewMode,
                                        MouseInput::MiddleClick, "mouse.preview_middle_click");
    QComboBox* reading_middle = actions("readingMiddleClickCombo", KeyContext::ReadingMode,
                                        MouseInput::MiddleClick, "mouse.reading_middle_click");
    AddRow(form, tr("M&iddle button:"), preview_middle,
           new Columns(preview_middle, reading_middle));
    QComboBox* preview_right = actions("previewRightClickCombo", KeyContext::PreviewMode,
                                       MouseInput::RightClick, "mouse.preview_right_click");
    QComboBox* reading_right = actions("readingRightClickCombo", KeyContext::ReadingMode,
                                       MouseInput::RightClick, "mouse.reading_right_click");
    AddRow(form, tr("Rig&ht button:"), preview_right,
           Stack({new Columns(preview_right, reading_right),
                  Note(tr("With an action chosen, Shift+right-click opens the context menu."),
                       page)}));
    QComboBox* preview_back = actions("previewBackButtonCombo", KeyContext::PreviewMode,
                                      MouseInput::BackButton, "mouse.preview_back_button");
    QComboBox* reading_back = actions("readingBackButtonCombo", KeyContext::ReadingMode,
                                      MouseInput::BackButton, "mouse.reading_back_button");
    AddRow(form, tr("&Back button:"), preview_back, new Columns(preview_back, reading_back));
    QComboBox* preview_forward = actions("previewForwardButtonCombo", KeyContext::PreviewMode,
                                         MouseInput::ForwardButton, "mouse.preview_forward_button");
    QComboBox* reading_forward = actions("readingForwardButtonCombo", KeyContext::ReadingMode,
                                         MouseInput::ForwardButton, "mouse.reading_forward_button");
    // The thumbnail mode's side buttons go back and forward, as before: said
    // right under the side buttons, as the notes are (圖 2 had it at the
    // bottom of the page).
    QLabel* thumbnail_note =
        Note(tr("In the thumbnail mode, the side buttons go back and forward."), page);
    thumbnail_note->setObjectName(QStringLiteral("thumbnailSideButtonsNote"));
    AddRow(form, tr("F&orward button:"), preview_forward,
           Stack({new Columns(preview_forward, reading_forward), thumbnail_note}));

    // The preview mode's wheel (M7; on its tab until M26), the reading mode's
    // scrolls.
    QComboBox* wheel = new_list("wheelCombo");
    wheel->addItem(tr("Turn the Page"), false);
    wheel->addItem(tr("Zoom"), true);
    wheel->setCurrentIndex(wheel->findData(settings_.GetPreviewWheelZooms()));
    connect(wheel, &QComboBox::currentIndexChanged, this, [this, wheel] {
        settings_.SetPreviewWheelZooms(wheel->currentData().toBool());
        Changed("mouse.preview_wheel");
    });
    AddRow(form, tr("&Wheel:"), wheel,
           Stack({new Columns(wheel, nullptr),
                  Note(tr("With Ctrl held, the wheel does the other."), page)}));
    // Tilting the wheel or swiping a touchpad sideways does nothing, as in
    // 1.0: no row for it (M26-08; it turned the pages during M26).

    const QList<std::tuple<QComboBox*, KeyContext, MouseInput>> lists{
        {preview_double, KeyContext::PreviewMode, MouseInput::DoubleClick},
        {reading_double, KeyContext::ReadingMode, MouseInput::DoubleClick},
        {preview_middle, KeyContext::PreviewMode, MouseInput::MiddleClick},
        {reading_middle, KeyContext::ReadingMode, MouseInput::MiddleClick},
        {preview_right, KeyContext::PreviewMode, MouseInput::RightClick},
        {reading_right, KeyContext::ReadingMode, MouseInput::RightClick},
        {preview_back, KeyContext::PreviewMode, MouseInput::BackButton},
        {reading_back, KeyContext::ReadingMode, MouseInput::BackButton},
        {preview_forward, KeyContext::PreviewMode, MouseInput::ForwardButton},
        {reading_forward, KeyContext::ReadingMode, MouseInput::ForwardButton},
    };
    connect(AddRestoreButton(page, QStringLiteral("mouseDefaults")), &QPushButton::clicked, this,
            [click, lists, wheel] {
                const Settings defaults{QString()};  // never loaded: every value is the default
                click->setCurrentIndex(
                    click->findData(static_cast<int>(defaults.GetPreviewClickLayout())));
                for (const auto& [list, mode, input] : lists) {
                    const std::optional<KeyAction> action = defaults.GetMouseAction(mode, input);
                    list->setCurrentIndex(
                        list->findData(action.has_value() ? static_cast<int>(*action) : -1));
                }
                wheel->setCurrentIndex(wheel->findData(defaults.GetPreviewWheelZooms()));
            });
    return page;
}

QWidget* SettingsDialog::CreatePerformancePage()
{
    // docs/milestones/M32-performance-settings.md, 實作時的決定 1 (the owner
    // chose the mock-up B): the presets first, what they make the program
    // take under them (docs/milestones/M18.5-memory.md, 設定畫面), the
    // settings they set in the details, folded unless the values are no
    // preset's, and last the image size limit, which no preset sets. The
    // memory's tab before (M18.5-03), with the threads on Advanced and the
    // frames at once on Animation.
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);
    performance_form_ = form;
    const auto megabytes = [](int value) {
        return tr("%1 MB").arg(value);
    };
    const auto number = [](int value) {
        return QString::number(value);
    };

    AddSection(form, tr("Performance"));  // the presets (M32-02)
    auto* presets = new PresetChoices(page);
    auto* group = new QButtonGroup(presets);
    const struct {
        PerformancePreset preset;
        QString name;
        QString text;
        QString note;
    } choices[] = {
        {PerformancePreset::SaveMemory, QStringLiteral("presetSaveMemoryRadio"), tr("Save Memory"),
         tr("For a computer with little memory, or with other large programs open.")},
        {PerformancePreset::Standard, QStringLiteral("presetStandardRadio"), tr("Standard"),
         tr("Right for most computers (the default).")},
        {PerformancePreset::HighPerformance, QStringLiteral("presetHighPerformanceRadio"),
         tr("High Performance"),
         tr("For a computer with plenty of memory: more pages and thumbnails kept, turning "
            "back and forth faster.")},
        {PerformancePreset::Custom, QStringLiteral("presetCustomRadio"), tr("Custom"),
         tr("As set in the details below.")},
    };
    for (const auto& choice : choices) {
        auto* button = new QRadioButton(choice.text, presets);
        button->setObjectName(choice.name);
        group->addButton(button, static_cast<int>(choice.preset));
        presets->Add(button, Note(choice.note, presets));
    }
    // The row's letter goes to the preset checked without pressing it (a
    // label's letter presses the button it goes to): to the box around them,
    // which passes the focus on, taking it as the buttons do (the key of a
    // label gives the focus only to a control that takes it).
    connect(group, &QButtonGroup::idToggled, presets, [group, presets](int id, bool checked) {
        if (checked) {
            presets->setFocusProxy(group->button(id));
        }
    });
    presets->setFocusPolicy(group->buttons().constFirst()->focusPolicy());
    group->button(static_cast<int>(PresetOf(settings_)))->setChecked(true);
    auto* preset_label = new RowLabel(tr("Pre&set:"), group->buttons().constFirst());
    preset_label->setBuddy(presets);
    // A row of its own: the presets right after their label, not at the
    // labels' column, which the details' long labels widen (M32-03: with the
    // column as wide as the widest label, M32-01, a wide gap was left); and
    // as wide as the column changes, it does not move.
    auto* preset_row = new QWidget(page);
    preset_row->setObjectName(QStringLiteral("performancePresetRow"));
    auto* preset_layout = new QHBoxLayout(preset_row);
    preset_layout->setContentsMargins(0, 0, 0, 0);
    preset_layout->setSpacing(form->horizontalSpacing());
    preset_layout->addWidget(preset_label, 0, Qt::AlignTop);
    preset_layout->addWidget(presets, 1);
    form->addRow(preset_row);

    auto* usage = new MemoryUsageView(page);
    usage->SetEstimate(MemoryEstimate::Of(settings_));
    form->addRow(usage);
    const auto update_usage = [this, usage] {
        usage->SetEstimate(MemoryEstimate::Of(settings_));
    };
    // The preset of the values as they are, Custom for none (the owner
    // 2026-12-04: a value changed shows Custom).
    const auto show_preset = [this, group] {
        group->button(static_cast<int>(PresetOf(settings_)))->setChecked(true);
    };
    // A setting of the details changed: applied, then what the program takes
    // and the preset shown again.
    const auto changed = [this, update_usage, show_preset](const char* key) {
        Changed(key);
        update_usage();
        show_preset();
    };

    auto* thumbnails = new StepSlider(
        QStringLiteral("thumbnailMemory"), kThumbnailMemoryLimitMbSteps,
        settings_.GetThumbnailMemoryLimitMb(), megabytes,
        [this, changed](int value) {
            settings_.SetThumbnailMemoryLimitMb(value);
            changed("cache.thumbnail_memory_limit_mb");
        },
        page);
    auto* pages = new StepSlider(
        QStringLiteral("pageMemory"), kPageMemoryLimitMbSteps, settings_.GetPageMemoryLimitMb(),
        megabytes,
        [this, changed](int value) {
            settings_.SetPageMemoryLimitMb(value);
            changed("cache.memory_limit_mb");
        },
        page);
    // M18.5: a setting, 256 MB before.
    auto* archives = new StepSlider(
        QStringLiteral("archiveMemory"), kArchiveMemoryLimitMbSteps,
        settings_.GetArchiveMemoryLimitMb(), megabytes,
        [this, changed](int value) {
            settings_.SetArchiveMemoryLimitMb(value);
            changed("cache.archive_memory_limit_mb");
        },
        page);
    auto* decode_memory = new StepSlider(
        QStringLiteral("decodeMemory"), kDecodeMemoryLimitMbSteps,
        settings_.GetDecodeMemoryLimitMb(), megabytes,
        [this, changed](int value) {
            settings_.SetDecodeMemoryLimitMb(value);
            changed("performance.decode_memory_limit_mb");
        },
        page);
    auto* preload = new StepSlider(
        QStringLiteral("preloadPages"), kPreloadPagesSteps, settings_.GetPreloadPages(), number,
        [this, changed](int value) {
            settings_.SetPreloadPages(value);
            changed("cache.preload_pages");
        },
        page);
    auto* read = new StepSlider(
        QStringLiteral("readThreads"), kReadThreadCountSteps, settings_.GetReadThreadCount(),
        number,
        [this, changed](int value) {
            settings_.SetReadThreadCount(value);
            changed("performance.read_thread_count");
        },
        page);
    // 同時解碼 (docs/milestones/M12-animation.md): automatic, by this
    // computer's processors and the decoding threads (M32: it said the
    // processors' count alone, more than there were threads at times).
    auto* frames = new StepSlider(
        QStringLiteral("framesAtOnce"), kAnimationFramesAtOnceSteps,
        settings_.GetPreviewAnimationFramesAtOnce(),
        [this](int count) {
            const int processors = std::max(QThread::idealThreadCount(), 1);
            const int threads =
                settings_.GetThreadCount() > 0 ? settings_.GetThreadCount() : processors;
            return count > 0 ? QString::number(count)
                             : tr("Automatic (%1)")
                                   .arg(AnimationPlayer::FramesAtOnceFor(0, processors, threads));
        },
        [this, changed](int value) {
            settings_.SetPreviewAnimationFramesAtOnce(value);
            changed("viewer.preview_mode.animation_frames_at_once");
        },
        page);
    auto* decode = new StepSlider(
        QStringLiteral("decodeThreads"), kThreadCountSteps, settings_.GetThreadCount(),
        [](int count) {
            return count > 0 ? QString::number(count)
                             : tr("Automatic (%1)").arg(std::max(QThread::idealThreadCount(), 1));
        },
        [this, changed, frames](int value) {
            settings_.SetThreadCount(value);
            frames->UpdateText();
            changed("performance.thread_count");
        },
        page);

    auto* heading = new FoldingHeading(tr("Detai&ls"), false);
    details_button_ = heading->GetButton();
    details_button_->setObjectName(QStringLiteral("performanceDetailsButton"));
    form->addRow(heading);
    connect(details_button_, &QToolButton::clicked, this,
            [this] { SetDetailsOpen(details_button_->arrowType() != Qt::DownArrow); });
    const auto add_detail = [this, form](const QString& text, StepSlider* slider, QWidget* field) {
        AddRow(form, text, slider, field);
        details_ << field;
    };
    add_detail(tr("T&humbnail memory:"), thumbnails,
               Stack({thumbnails,
                      Note(tr("Thumbnails in the thumbnail mode and on the page slider."), page)}));
    add_detail(tr("Page mem&ory:"), pages,
               Stack({pages, Note(tr("Pages and animation frames kept in the preview and the "
                                     "reading modes."),
                                  page)}));
    // Y since M32.5: V is the viewing page's (Memory's Y before).
    add_detail(tr("Solid archive memor&y:"), archives,
               Stack({archives, Note(tr("Pages solid 7z and RAR archives decompressed on the "
                                        "way: turning back needs no decompressing again."),
                                     page)}));
    add_detail(tr("Memory for images &being prepared:"), decode_memory,
               Stack({decode_memory, Note(tr("The images prepared at once, together; a larger "
                                             "image is prepared alone."),
                                          page)}));
    add_detail(tr("Pages read ah&ead:"), preload,
               Stack({preload, Note(tr("On each side of the page shown; 0 for none."), page)}));
    add_detail(tr("Files read at on&ce:"), read,
               Stack({read, Note(tr("Files are read in order; on a hard disk, 1 or 2 is faster."),
                                 page)}));
    add_detail(tr("&Images prepared at once:"), decode, decode);
    add_detail(tr("&Animation frames prepared at once:"), frames,
               Stack({frames, Note(tr("For WebP animations of whole frames, at most as many as the "
                                      "images prepared at once; the others prepare one frame at a "
                                      "time. The frames are kept with the pages (Page memory)."),
                                   page)}));

    // Every image (thumbnails, pages, copies): with the memory since M18.5
    // (待確認問題 14), it decides how much a large image takes. No preset's.
    AddSection(form, tr("Images"));
    auto* pixels = new StepSlider(
        QStringLiteral("maxMegapixels"), kMaxImageMegapixelsSteps,
        settings_.GetMaxImageMegapixels(),
        [](int megapixels) { return tr("%1 megapixels").arg(megapixels); },
        [this, update_usage](int megapixels) {
            settings_.SetMaxImageMegapixels(megapixels);
            Changed("performance.max_image_megapixels");
            update_usage();
        },
        page);
    AddRow(form, tr("Image si&ze limit:"), pixels,
           Stack({pixels, Note(tr("Larger images are not opened; also how much memory a large "
                                  "image may take."),
                               page)}));

    align_values_ << LineUp(
        {thumbnails, pages, archives, decode_memory, preload, read, decode, frames, pixels});
    // The labels' column as wide as the widest label of the page, the folded
    // ones too: the image size limit stays where it is as the details fold
    // and open (M32-01; it was the widest shown), as the presets, in a row of
    // their own (M32-03). Again in a new font.
    const auto align_labels = [form] {
        QList<QLabel*> labels;
        int widest = 0;
        for (int row = 0; row < form->rowCount(); ++row) {
            if (QLayoutItem* item = form->itemAt(row, QFormLayout::LabelRole)) {
                if (auto* label = qobject_cast<QLabel*>(item->widget())) {
                    labels << label;
                    widest = std::max(widest, label->sizeHint().width());
                }
            }
        }
        for (QLabel* label : std::as_const(labels)) {
            label->setMinimumWidth(widest);
        }
    };
    align_labels();
    align_values_ << align_labels;

    // A preset chosen: its values shown and applied together (the pages'
    // cache emptied once, not for each); Custom opens the details, its
    // values theirs.
    connect(
        group, &QButtonGroup::idClicked, this,
        [this, update_usage, thumbnails, pages, archives, decode_memory, preload, read, decode,
         frames](int id) {
            const std::optional<PerformanceValues> values =
                ValuesOf(static_cast<PerformancePreset>(id));
            if (!values) {
                SetDetailsOpen(true);
                return;
            }
            const PerformanceValues before = ValuesOf(settings_);
            SetValues(settings_, *values);
            QList<const char*> keys;
            const auto show = [&keys](StepSlider* slider, int was, int now, const char* key) {
                if (now != was) {
                    slider->ShowValue(now);
                    keys << key;
                }
            };
            show(thumbnails, before.thumbnail_memory_mb, values->thumbnail_memory_mb,
                 "cache.thumbnail_memory_limit_mb");
            show(pages, before.page_memory_mb, values->page_memory_mb, "cache.memory_limit_mb");
            show(archives, before.archive_memory_mb, values->archive_memory_mb,
                 "cache.archive_memory_limit_mb");
            show(decode_memory, before.decode_memory_mb, values->decode_memory_mb,
                 "performance.decode_memory_limit_mb");
            show(preload, before.preload_pages, values->preload_pages, "cache.preload_pages");
            show(read, before.read_threads, values->read_threads, "performance.read_thread_count");
            show(decode, before.decode_threads, values->decode_threads, "performance.thread_count");
            show(frames, before.animation_frames_at_once, values->animation_frames_at_once,
                 "viewer.preview_mode.animation_frames_at_once");
            frames->UpdateText();  // by the decoding threads too
            if (!keys.isEmpty()) {
                Changed(keys);
                update_usage();
            }
        });

    // Standard, the defaults, and the image size limit's.
    connect(AddRestoreButton(page, QStringLiteral("performanceDefaults")), &QPushButton::clicked,
            this, [group, pixels] {
                const Settings defaults{QString()};  // never loaded: every value is the default
                group->button(static_cast<int>(PerformancePreset::Standard))->click();
                pixels->SetValue(defaults.GetMaxImageMegapixels());
            });
    SetDetailsOpen(false);  // until fitted (showEvent())
    return page;
}

void SettingsDialog::SetDetailsOpen(bool open)
{
    details_button_->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    for (QWidget* field : std::as_const(details_)) {
        int row = -1;
        QFormLayout::ItemRole role{};
        performance_form_->getWidgetPosition(field, &row, &role);
        if (row >= 0) {
            performance_form_->setRowVisible(row, open);
        }
    }
}

QWidget* SettingsDialog::CreateDiagnosticsPage()
{
    // Advanced's diagnostics (M15), on a page of their own since M32.5: the
    // names in archives with the files', the search with the thumbnail
    // mode's (docs/milestones/M32.5-interface-structure.md, 實作時的決定 1).
    QFormLayout* form = nullptr;
    QWidget* page = Page(&form, this);
    const auto number = [](int value) {
        return QString::number(value);
    };

    AddSection(form, tr("Diagnostics"));
    auto* level = new QComboBox(page);
    level->setObjectName(QStringLiteral("logLevelCombo"));
    level->addItem(tr("Debug"), static_cast<int>(LogLevel::Debug));
    level->addItem(tr("Information"), static_cast<int>(LogLevel::Info));
    level->addItem(tr("Warnings"), static_cast<int>(LogLevel::Warning));
    level->setCurrentIndex(level->findData(static_cast<int>(settings_.GetLogLevel())));
    connect(level, &QComboBox::currentIndexChanged, this, [this, level] {
        settings_.SetLogLevel(static_cast<LogLevel>(level->currentData().toInt()));
        Changed("diagnostics.log_level");
    });
    AddRow(form, tr("Log &level:"), level, level);
    auto* logs = new StepSlider(
        QStringLiteral("maxLogFiles"), kMaxLogFilesSteps, settings_.GetMaxLogFiles(), number,
        [this](int count) {
            settings_.SetMaxLogFiles(count);
            Changed("diagnostics.max_log_files");
        },
        page);
    AddRow(form, tr("Log file&s kept:"), logs,
           Stack({logs, Note(tr("Takes effect after Tsuzuku is restarted."), page)}));

    // A minidump when the program crashes (docs/milestones/
    // M10-progress-diagnostics.md, 當機傾印): written on Windows only.
    QCheckBox* dumps = nullptr;
#ifdef Q_OS_WIN
    dumps = new QCheckBox(tr("&Write diagnostic data (a crash dump)"), page);  // R2-U25, M32
    dumps->setObjectName(QStringLiteral("crashDumpCheck"));
    dumps->setChecked(settings_.GetWriteCrashDump());
    connect(dumps, &QCheckBox::toggled, this, [this](bool write) {
        settings_.SetWriteCrashDump(write);
        Changed("diagnostics.write_crash_dump");
    });
    AddRow(form, tr("When Tsuzuku crashes:"), dumps,
           Stack({dumps, Note(tr("In the log folder, with the log: what was going on when it "
                                 "crashed, to find out why."),
                              page)}));
#endif

    // The debug overlay (M8), also shown and hidden with its key.
    auto* overlay = new QCheckBox(tr("Show performance &information"), page);  // R2-U24, M32
    overlay->setObjectName(QStringLiteral("debugOverlayCheck"));
    overlay->setChecked(settings_.GetShowDebugOverlay());
    connect(overlay, &QCheckBox::toggled, this, [this](bool show) {
        settings_.SetShowDebugOverlay(show);
        Changed("diagnostics.show_debug_overlay");
    });
    debug_overlay_note_ = Note(GetDebugOverlayNote(), page);
    debug_overlay_note_->setObjectName(QStringLiteral("debugOverlayNote"));
    AddRow(form, tr("Debugging:"), overlay, Stack({overlay, debug_overlay_note_}));

    connect(AddRestoreButton(page, QStringLiteral("diagnosticsDefaults")), &QPushButton::clicked,
            this, [level, logs, dumps, overlay] {
                const Settings defaults{QString()};  // never loaded: every value is the default
                level->setCurrentIndex(level->findData(static_cast<int>(defaults.GetLogLevel())));
                logs->SetValue(defaults.GetMaxLogFiles());
                if (dumps != nullptr) {
                    dumps->setChecked(defaults.GetWriteCrashDump());
                }
                overlay->setChecked(defaults.GetShowDebugOverlay());
            });
    return page;
}

void SettingsDialog::ShowShortcutsPage()
{
    if (shortcuts_page_ != nullptr) {
        categories_->SetCurrentCategory(pages_->indexOf(shortcuts_page_));
    }
}

void SettingsDialog::showEvent(QShowEvent* event)
{
    if (!event->spontaneous() && !fitted_) {
        fitted_ = true;
        FitTheScreensWidth();  // first: the pages are measured at the width
        FitTheTallestPage();
        // The dialog as tall as with the details folded: open, the page
        // scrolls (docs/milestones/M32-performance-settings.md, 實作時的決定 1).
        if (PresetOf(settings_) == PerformancePreset::Custom) {
            SetDetailsOpen(true);
        }
    }
    QDialog::showEvent(event);  // placed on the screen as it is now
}

QSize SettingsDialog::FrameSize() const
{
    // The main window's, or a title bar.
    QSize frame(0, style()->pixelMetric(QStyle::PM_TitleBarHeight, nullptr, this));
    if (const QWidget* window = parentWidget() != nullptr ? parentWidget()->window() : nullptr;
        window != nullptr && window->isVisible()) {
        frame = frame.expandedTo(window->frameGeometry().size() - window->size());
    }
    return frame;
}

QScreen* SettingsDialog::FittingScreen() const
{
    // Windows can make the dialog on another screen (where its window was),
    // and it worked its size out there before it was shown over its window:
    // on a taller screen it went down past the window's, Close out of view.
    if (const QWidget* window = parentWidget() != nullptr ? parentWidget()->window() : nullptr) {
        return window->screen();
    }
    return screen();
}

void SettingsDialog::FitTheScreensWidth()
{
    // Within the screen at the largest fonts (M18.5-07: the tabs then went
    // behind arrows), but no narrower than the list and the pages need: the
    // pages' settings wrap, the list's names stay whole.
    const int most = FittingScreen()->availableGeometry().width() - FrameSize().width();
    if (width() > most) {
        resize(std::max(most, minimumSizeHint().width()), height());
    }
}

void SettingsDialog::FitTheTallestPage()
{
    // Shown, the pages have the width they will have and the fonts of the
    // theme (its style sheet comes with the showing): the notes wrap as they
    // will be seen. Only the page in view is laid out; the others are as
    // wide and as tall.
    const QWidget* current = pages_->currentWidget();
    int extra = std::numeric_limits<int>::min();
    for (int i = 0; i < pages_->count(); ++i) {
        const QWidget* page = pages_->widget(i);
        const auto* scroll = page->findChild<QScrollArea*>(QString(), Qt::FindDirectChildrenOnly);
        if (scroll == nullptr || page == shortcuts_page_) {
            continue;  // the shortcuts: their list scrolls itself
        }
        const QMargins margins = page->layout()->contentsMargins();
        const int width = current->width() - margins.left() - margins.right();
        int below = 0;  // "Restore Defaults"
        for (int item = 1; item < page->layout()->count(); ++item) {
            below += page->layout()->spacing() + page->layout()->itemAt(item)->sizeHint().height();
        }
        const int room = current->height() - margins.top() - margins.bottom() - below;
        QWidget* content = scroll->widget();
        PolishContent(content);
        // At the page's whole width: its scroll bar is drawn over it, in the
        // room beside the settings (Page(); M30-05, M30-13).
        const int needed = content->hasHeightForWidth() ? content->heightForWidth(width)
                                                        : content->sizeHint().height();
        extra = std::max(extra, needed - room);
    }
    if (extra == std::numeric_limits<int>::min()) {
        return;
    }
    // Within the screen, its frame too.
    const int most = FittingScreen()->availableGeometry().height() - FrameSize().height();
    resize(width(), std::max(std::min(height() + extra, most), minimumSizeHint().height()));
}

void SettingsDialog::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    // After the controls: Qt changes the font of the children first.
    if (event->type() == QEvent::FontChange) {
        for (const auto& align : align_values_) {
            align();
        }
        FitSidebar();
    }
}

void SettingsDialog::paintEvent(QPaintEvent* event)
{
    QDialog::paintEvent(event);
    // The categories on a sidebar from the top to the bottom, Restore All at
    // its bottom, a line at its edge; Close's row on a band of the bars'
    // colour with a line above it, a little above the row; the page on the
    // dialog's colour between them (docs/milestones/
    // M32.5-interface-structure.md, M32.5-02, the owner's R3).
    const ThemeColors& colors = CurrentTheme();
    QPainter painter(this);
    const int edge = pages_->geometry().left() - 1;
    painter.fillRect(QRect(0, 0, edge, height()), colors.sidebar);
    painter.setPen(colors.input_border);
    painter.drawLine(edge, 0, edge, height());
    const int band = buttons_->geometry().top() - 8;
    painter.fillRect(QRect(edge + 1, band, width() - edge - 1, height() - band), colors.chrome);
    painter.setPen(colors.border);
    painter.drawLine(edge + 1, band, width(), band);
}

void SettingsDialog::FitSidebar()
{
    // Restore All within the sidebar, whatever the language makes of it: the
    // list at least as wide. Not a minimum of the widget's: the layout would
    // narrow the list below its names to it.
    categories_->SetWidthAtLeast(restore_all_->sizeHint().width());
}

void SettingsDialog::Changed(const char* key)
{
    Changed(std::initializer_list<const char*>{key});
}

void SettingsDialog::Changed(std::initializer_list<const char*> keys)
{
    Changed(QList<const char*>(keys));
}

void SettingsDialog::Changed(const QList<const char*>& keys)
{
    for (const char* key : keys) {
        qCInfo(lcUi).noquote() << "Setting changed:" << key << "="
                               << settings_.GetText(QLatin1String(key));
    }
    emit SettingsChanged();
}

void SettingsDialog::OnRestoreAll()
{
    if (!(restore_all_question_ ? restore_all_question_() : AskRestoreAll())) {
        return;
    }
    // Through each page's own button: their controls apply and log each change.
    for (QPushButton* button : findChildren<QPushButton*>()) {
        if (button->property("restoresItsPage").toBool()) {
            button->click();
        }
    }
    // Not through Reset All, which asks again (R2-U137, M31.5).
    if (auto* page = findChild<ShortcutsPage*>()) {
        page->ResetAll();
    }
}

std::optional<QColor> SettingsDialog::PickBackgroundColor()
{
    // From the colour the pages have now, the theme's too.
    const QColor now = settings_.GetPageBackground().GetColor().value_or(CurrentTheme().content);
    if (color_picker_) {
        return color_picker_(now);
    }
    const QColor color = QColorDialog::getColor(now, this, tr("Background Color"));
    if (!color.isValid()) {
        return std::nullopt;  // cancelled
    }
    return color;
}

bool SettingsDialog::AskRestoreAll()
{
    QMessageBox box(QMessageBox::Question, windowTitle(),
                    tr("Restore every setting to its default? The keyboard shortcuts are "
                       "restored too."),
                    QMessageBox::NoButton, this);
    QPushButton* restore = box.addButton(tr("Restore"), QMessageBox::AcceptRole);
    box.setDefaultButton(box.addButton(QMessageBox::Cancel));  // not by Enter
    box.exec();
    return box.clickedButton() == restore;
}

void SettingsDialog::SetSearchHistoryClear(bool has_entries, std::function<void()> clear)
{
    clear_search_history_action_ = std::move(clear);
    clear_search_history_->setEnabled(has_entries && clear_search_history_action_);
}

void SettingsDialog::done(int result)
{
    // The field being typed in shows its setting again: hiding the dialog
    // takes the focus from it (Qt 6.12: QWidgetPrivate::
    // deactivateWidgetCleanup() as the active window hides, on every
    // platform), and what was typed would apply. A press on Close took the
    // focus already, and applied it.
    if (QWidget* field = focusWidget()) {
        DropTyped(field);
    }
    QDialog::done(result);
}

void SettingsDialog::keyPressEvent(QKeyEvent* event)
{
    // The field let Esc through (QDialog's: closes). With something typed in
    // it, the field is left as well, with its setting shown again; as Esc in
    // the shortcuts' search clears it before it closes.
    if (event->matches(QKeySequence::Cancel)) {
        if (QWidget* field = focusWidget(); field != nullptr && DropTyped(field)) {
            field->clearFocus();
            event->accept();
            return;
        }
    }
    // The next and the previous category, as QTabWidget's keys for its tabs.
    const Qt::KeyboardModifiers modifiers =
        event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
    const bool next = (event->key() == Qt::Key_Tab && modifiers == Qt::ControlModifier) ||
                      (event->key() == Qt::Key_PageDown && modifiers == Qt::ControlModifier);
    const bool previous = (event->key() == Qt::Key_Backtab &&
                           modifiers == (Qt::ControlModifier | Qt::ShiftModifier)) ||
                          (event->key() == Qt::Key_PageUp && modifiers == Qt::ControlModifier);
    if (next || previous) {
        if (next) {
            categories_->Next();
        } else {
            categories_->Previous();
        }
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

bool SettingsDialog::DropTyped(QWidget* field)
{
    if (auto* number = dynamic_cast<NumberCombo*>(field)) {
        return number->Revert();
    }
    if (auto* spin = qobject_cast<QSpinBox*>(field)) {
        const QString typed = spin->text();
        spin->setValue(spin->value());  // its text again, nothing pending
        return spin->text() != typed;
    }
    if (auto* spin = qobject_cast<QDoubleSpinBox*>(field)) {  // M27
        const QString typed = spin->text();
        spin->setValue(spin->value());
        return spin->text() != typed;
    }
    return false;
}

QKeySequence SettingsDialog::GetShortcut(KeyContext context, KeyAction action) const
{
    return shortcuts_ != nullptr
               ? shortcuts_->GetShortcut(context, action)
               : KeyboardShortcutManager::GetDefaultShortcuts(context, action).value(0);
}

QString SettingsDialog::GetArrowKeysNote() const
{
    // The first key of each action the setting is for (圖 2, 2): none in the
    // place of one without, no keys when neither has one.
    const QString right =
        ShortcutsPage::ActionText(KeyContext::PreviewMode, KeyAction::TurnPageRight);
    const QString left =
        ShortcutsPage::ActionText(KeyContext::PreviewMode, KeyAction::TurnPageLeft);
    QStringList keys;
    bool any = false;
    for (const KeyAction action : {KeyAction::TurnPageRight, KeyAction::TurnPageLeft}) {
        const QKeySequence key = GetShortcut(KeyContext::PreviewMode, action);
        any = any || !key.isEmpty();
        keys << (key.isEmpty() ? tr("none", "no key, in a note")
                               : key.toString(QKeySequence::NativeText));
    }
    if (!any) {
        return tr("Applies to “%1” and “%2”").arg(right, left);
    }
    return tr("Applies to “%1” and “%2” (%3)")
        .arg(right, left, keys.join(tr(", ", "between the keys in a note")));
}

QString SettingsDialog::GetReadingWidthNote() const
{
    // The reading mode's keys that change them: those that have one, from
    // the group each is in there (zooming is global, M26.5).
    QStringList keys;
    for (const KeyAction action :
         {KeyAction::SwitchDisplayMode, KeyAction::ZoomIn, KeyAction::ZoomOut}) {
        const QKeySequence key =
            GetShortcut(KeyboardShortcutManager::ContextOf(KeyContext::ReadingMode, action)
                            .value_or(KeyContext::ReadingMode),
                        action);
        if (!key.isEmpty()) {
            keys << key.toString(QKeySequence::NativeText);
        }
    }
    if (keys.isEmpty()) {
        return tr("100% is the window width, or the limit when the window is wider (%1 to %2 "
                  "pixels). The toolbar changes these.")
            .arg(kSmallestReadingMaxWidth)
            .arg(kLargestReadingMaxWidth);
    }
    return tr("100% is the window width, or the limit when the window is wider (%1 to %2 "
              "pixels). The toolbar and %3 change these.")
        .arg(kSmallestReadingMaxWidth)
        .arg(kLargestReadingMaxWidth)
        .arg(keys.join(tr(", ", "between the keys in a note")));
}

QString SettingsDialog::GetDebugOverlayNote() const
{
    const QKeySequence key = GetShortcut(KeyContext::Global, KeyAction::ToggleDebugOverlay);
    // Shown in the reading mode too (M14; it said the preview mode only).
    // No key by default since M32 (R2-U90).
    return key.isEmpty() ? tr("What each page takes, in the preview and reading modes.")
                         : tr("%1: what each page takes, in the preview and reading modes.")
                               .arg(key.toString(QKeySequence::NativeText));
}

}  // namespace tsuzuku
