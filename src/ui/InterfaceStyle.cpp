#include "ui/InterfaceStyle.h"

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QFontMetricsF>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QStyleOption>
#include <QTreeView>
#include <QWidget>

#include <algorithm>

#include <cmath>
#include <utility>
#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/OverlayScrollBar.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// Fusion's arrows at the system's size, in logical pixels, which grow: its
// qt_fusion_draw_arrow() draws them 8 wide in a box of 14 x 8.
constexpr qreal kArrowWidth = 8;
constexpr qreal kArrowHeight = 8.0 * 8 / 14;
// QCommonStyle's check mark of the menus, in logical pixels.
constexpr qreal kCheckMarkSize = 7;

// a over b, a by share (0 to 1).
QColor Mixed(const QColor& a, const QColor& b, qreal share)
{
    return QColor::fromRgbF(static_cast<float>(a.redF() * share + b.redF() * (1 - share)),
                            static_cast<float>(a.greenF() * share + b.greenF() * (1 - share)),
                            static_cast<float>(a.blueF() * share + b.blueF() * (1 - share)));
}

// A check box's box in option->rect, as Fusion draws it, but dark or light
// as the palette is (M19-06). Fusion lightens the frame on a dark window
// only where the platform says the scheme is dark: Windows does; a Linux
// without the desktop's settings (WSL) does not, and there the frame was
// all but gone on the dark theme's window (#181818 on #1F1F1F).
// A field's frame, as the line edits' (the style sheet): a line of colour a
// pixel wide, the corners rounded by 2 pixels, over Fusion's.
void DrawFieldFrame(QPainter* painter, const QRect& rect, const QColor& colour)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(colour, 1));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
    painter->restore();
}

void DrawCheckBox(QPainter* painter, const QStyleOption* option)
{
    const QPalette& palette = option->palette;
    const QStyle::State state = option->state;
    // Filled and framed as the line edits are (docs/milestones/
    // M32.5-interface-structure.md, M32.5-04): the page's colour inside and a
    // frame from it hardly showed on the dark theme's settings page.
    const ThemeColors& theme = CurrentTheme();
    const QColor base = theme.input_background;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(0.5, 0.5);
    const QRectF rect(option->rect.adjusted(0, 0, -1, -1));
    if (state & QStyle::State_Sunken) {
        painter->setBrush(Mixed(base, palette.color(QPalette::WindowText), 0.85));
    } else {
        QLinearGradient gradient(rect.topLeft(), rect.bottomLeft());
        gradient.setColorAt(0, base.darker(115));
        gradient.setColorAt(0.15, base);
        gradient.setColorAt(1, base);
        painter->setBrush(gradient);
    }
    QColor frame = theme.input_border;
    if ((state & QStyle::State_HasFocus) && (state & QStyle::State_KeyboardFocusChange)) {
        frame = palette.color(QPalette::Highlight).darker(125);
        if (frame.value() > 160) {
            frame.setHsl(frame.hue(), frame.saturation(), 160);
        }
    }
    painter->setPen(frame);
    painter->drawRect(rect);
    QColor mark = palette.color(QPalette::Text).darker(120);
    const qreal padding = 1 + rect.width() * 0.13;
    if (state & QStyle::State_NoChange) {
        QLinearGradient gradient(rect.topLeft(), rect.bottomLeft());
        mark.setAlpha(80);
        gradient.setColorAt(0, mark);
        mark.setAlpha(140);
        gradient.setColorAt(1, mark);
        mark.setAlpha(180);
        painter->setPen(mark);
        painter->setBrush(gradient);
        painter->drawRect(rect.adjusted(padding, padding, -padding, -padding));
    } else if (state & QStyle::State_On) {
        const qreal side = rect.height();
        painter->setPen(QPen(mark, std::clamp<qreal>(1.5, side * 0.13, side * 0.2)));
        painter->setBrush(Qt::NoBrush);
        painter->translate(-0.8, 0.5);
        QPainterPath tick;
        tick.moveTo(padding + side * 0.11, side * 0.47);
        tick.lineTo(side * 0.5, side - padding);
        tick.lineTo(side - padding, padding);
        painter->drawPath(tick.translated(rect.topLeft()));
    }
    painter->restore();
}

// The metrics drawn at a fixed size, which grow.
bool Grows(QStyle::PixelMetric metric)
{
    switch (metric) {
        case QStyle::PM_IndicatorWidth:
        case QStyle::PM_IndicatorHeight:
        case QStyle::PM_ExclusiveIndicatorWidth:
        case QStyle::PM_ExclusiveIndicatorHeight:
        case QStyle::PM_SliderLength:
        case QStyle::PM_SliderThickness:
        case QStyle::PM_SliderControlThickness:
        case QStyle::PM_MenuButtonIndicator:
        case QStyle::PM_TreeViewIndentation:      // with the branches' arrows (M18.5-04)
        case QStyle::PM_TabBarScrollButtonWidth:  // the settings' tabs (M18.5-07)
            return true;
        default:
            return false;
    }
}

// A filled triangle pointing as type, in the middle of rect, scale times
// Fusion's size (no larger than rect).
void DrawArrow(QPainter* painter, Qt::ArrowType type, const QRectF& rect, qreal scale,
               const QColor& colour)
{
    const bool across = type == Qt::UpArrow || type == Qt::DownArrow;
    qreal base = kArrowWidth * scale;    // across the way it points
    qreal depth = kArrowHeight * scale;  // the way it points
    const qreal room_base = across ? rect.width() : rect.height();
    const qreal room_depth = across ? rect.height() : rect.width();
    const qreal fit = std::min({1.0, room_base / base, room_depth / depth});
    base *= fit;
    depth *= fit;
    const QPointF centre = rect.center();
    QPolygonF triangle;
    switch (type) {
        case Qt::UpArrow:
            triangle << QPointF(centre.x() - base / 2, centre.y() + depth / 2)
                     << QPointF(centre.x() + base / 2, centre.y() + depth / 2)
                     << QPointF(centre.x(), centre.y() - depth / 2);
            break;
        case Qt::LeftArrow:
            triangle << QPointF(centre.x() + depth / 2, centre.y() - base / 2)
                     << QPointF(centre.x() + depth / 2, centre.y() + base / 2)
                     << QPointF(centre.x() - depth / 2, centre.y());
            break;
        case Qt::RightArrow:
            triangle << QPointF(centre.x() - depth / 2, centre.y() - base / 2)
                     << QPointF(centre.x() - depth / 2, centre.y() + base / 2)
                     << QPointF(centre.x() + depth / 2, centre.y());
            break;
        default:  // down
            triangle << QPointF(centre.x() - base / 2, centre.y() - depth / 2)
                     << QPointF(centre.x() + base / 2, centre.y() - depth / 2)
                     << QPointF(centre.x(), centre.y() + depth / 2);
            break;
    }
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(colour);
    painter->drawPolygon(triangle);
    painter->restore();
}

// The colour of the text of a control as option is: dimmed when disabled.
QColor ButtonText(const QStyleOption* option)
{
    return option->palette.color(
        (option->state & QStyle::State_Enabled) ? QPalette::Active : QPalette::Disabled,
        QPalette::ButtonText);
}

// widen the right part of a control (an arrow, a number box's buttons) to
// width, at its side as the layout's direction puts it.
QRect Widened(QRect rect, int width, Qt::LayoutDirection direction)
{
    if (direction == Qt::RightToLeft) {
        rect.setRight(rect.left() + width - 1);
    } else {
        rect.setLeft(rect.right() - width + 1);
    }
    return rect;
}

// The part beside it narrowed by extra, away from it.
QRect Narrowed(QRect rect, int extra, Qt::LayoutDirection direction)
{
    if (direction == Qt::RightToLeft) {
        rect.setLeft(rect.left() + extra);
    } else {
        rect.setRight(rect.right() - extra);
    }
    return rect;
}

// tree's indentation from the style for its font now (M18.5-04): QTreeView
// takes it again only when the style changes, and resetIndentation() only
// after setIndentation(), so set, then reset. No tree has one of its own.
void IndentForItsFont(QTreeView* tree)
{
    tree->setIndentation(tree->indentation());
    tree->resetIndentation();
}

// A tree that frames its rows itself (InterfaceStyle::FrameRowsItself()).
constexpr char kFramesItsRows[] = "tsuzukuFramesItsRows";
// A scroll area framed as a field (InterfaceStyle::FrameAsAField()).
constexpr char kFramedAsAField[] = "tsuzukuFramedAsAField";
// A tree whose row where the keys are the style frames whole (FrameWholeRows()).
constexpr char kRowsFramedWhole[] = "tsuzukuRowsFramedWhole";

// The row where the keys are of a tree that chooses whole rows (ours do), in
// the light theme: framed whole, as its selection is filled. Fusion fills a
// chosen row whole and frames only the current item's text, within it
// (docs/milestones/M30-startup-history.md, M30-10); Qt frames the row itself,
// after its items, when all its columns show the focus. In the dark theme as
// before (its frame is faint). Not a tree that frames its rows itself, nor one
// that framed them whole of its own.
void FrameWholeRows(QTreeView* tree)
{
    const bool whole = !CurrentTheme().dark && !tree->property(kFramesItsRows).toBool() &&
                       tree->selectionBehavior() == QAbstractItemView::SelectRows;
    if (whole && !tree->allColumnsShowFocus()) {
        tree->setAllColumnsShowFocus(true);
        tree->setProperty(kRowsFramedWhole, true);
    } else if (!whole && tree->property(kRowsFramedWhole).toBool()) {
        tree->setAllColumnsShowFocus(false);
        tree->setProperty(kRowsFramedWhole, QVariant());
    }
}

}  // namespace

InterfaceStyle::InterfaceStyle() : QProxyStyle(QStringLiteral("Fusion")) {}

void InterfaceStyle::FrameRowsItself(QTreeView* tree)
{
    tree->setProperty(kFramesItsRows, true);
    tree->setAllColumnsShowFocus(false);
}

void InterfaceStyle::FrameAsAField(QAbstractScrollArea* area)
{
    area->setProperty(kFramedAsAField, true);
    area->update();
}

int InterfaceStyle::styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                              QStyleHintReturn* data) const
{
    if (hint == SH_DialogButtonBox_ButtonsHaveIcons) {
        return 0;
    }
    return QProxyStyle::styleHint(hint, option, widget, data);
}

qreal InterfaceStyle::Scale(const QWidget* widget)
{
    if (widget == nullptr) {
        return 1.0;
    }
    // The system's: the application's font, which the style sheet leaves.
    const qreal system = QFontMetricsF(QApplication::font(widget)).height();
    const qreal own = QFontMetricsF(widget->font()).height();
    return system > 0 ? std::max(1.0, own / system) : 1.0;
}

void InterfaceStyle::polish(QWidget* widget)
{
    QProxyStyle::polish(widget);
    // The line edit of a field typed into (a number box, an editable list)
    // filled as the field (drawComplexControl(), M32.5-04); again with each
    // theme (its style sheet polishes every widget again).
    if (auto* edit = qobject_cast<QLineEdit*>(widget);
        edit != nullptr && (qobject_cast<QAbstractSpinBox*>(edit->parentWidget()) != nullptr ||
                            qobject_cast<QComboBox*>(edit->parentWidget()) != nullptr)) {
        QPalette palette = edit->palette();
        palette.setColor(QPalette::Base, CurrentTheme().input_background);
        edit->setPalette(palette);
    }
    if (auto* area = qobject_cast<QAbstractScrollArea*>(widget)) {
        DrawScrollBarsOver(area);
    }
    if (auto* tree = qobject_cast<QTreeView*>(widget)) {
        // Made in the system's font: the style sheet gives the interface's
        // as it polishes the tree, after this, or the tree has it from its
        // window already (M18.5-04).
        IndentForItsFont(tree);
        tree->installEventFilter(this);
        // Again with each theme: the style sheet that comes with it polishes
        // every widget again.
        FrameWholeRows(tree);
    }
}

namespace {

// Whether area is a QComboBox's list, in its popup.
bool IsListPopup(const QAbstractScrollArea* area)
{
    const QWidget* parent = area->parentWidget();
    return parent != nullptr && parent->inherits("QComboBoxPrivateContainer");
}

// The bar of area along orientation drawn over it, Qt's off; made once.
void DrawBarOver(QAbstractScrollArea* area, Qt::Orientation orientation)
{
    const bool down = orientation == Qt::Vertical;
    if (down) {
        area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    } else {
        area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    }
    const QString name = down ? QStringLiteral("overlayVerticalScrollBar")
                              : QStringLiteral("overlayHorizontalScrollBar");
    if (area->findChild<OverlayScrollBar*>(name, Qt::FindDirectChildrenOnly) == nullptr) {
        (new OverlayScrollBar(orientation, area->viewport(), area))
            ->Follow(down ? area->verticalScrollBar() : area->horizontalScrollBar());
    }
}

}  // namespace

void InterfaceStyle::DrawScrollBarsOver(QAbstractScrollArea* area)
{
    if (IsListPopup(area)) {
        DrawBarOver(area, Qt::Vertical);
        area->installEventFilter(this);  // each time it opens: eventFilter()
        return;
    }
    // Once: polished again with each style sheet (the theme, the font).
    static const char* const kDrawn = "tsuzukuScrollBarsDrawnOver";
    if (area->property(kDrawn).toBool()) {
        return;
    }
    area->setProperty(kDrawn, true);
    if (area->findChild<OverlayScrollBar*>(QString(), Qt::FindDirectChildrenOnly) != nullptr) {
        return;  // its own
    }
    if (area->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff) {
        DrawBarOver(area, Qt::Vertical);
    }
    if (area->horizontalScrollBarPolicy() != Qt::ScrollBarAlwaysOff) {
        DrawBarOver(area, Qt::Horizontal);
    }
}

void InterfaceStyle::unpolish(QWidget* widget)
{
    widget->removeEventFilter(this);  // a tree's
    QProxyStyle::unpolish(widget);
}

bool InterfaceStyle::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Show) {
        if (auto* area = qobject_cast<QAbstractScrollArea*>(watched);
            area != nullptr && IsListPopup(area)) {
            DrawBarOver(area, Qt::Vertical);  // as Qt may have set it again
        }
    }
    if (event->type() == QEvent::FontChange) {
        if (auto* tree = qobject_cast<QTreeView*>(watched)) {
            IndentForItsFont(tree);
        }
    }
    return QProxyStyle::eventFilter(watched, event);
}

int InterfaceStyle::pixelMetric(PixelMetric metric, const QStyleOption* option,
                                const QWidget* widget) const
{
    const int fusion = QProxyStyle::pixelMetric(metric, option, widget);
    if ((metric == PM_SmallIconSize || metric == PM_LineEditIconSize) && Scale(widget) > 1.0 &&
        qobject_cast<const QMenu*>(widget) == nullptr) {
        // Icons beside text as large as the toolbar's for the font, in its
        // steps: of lists and trees (the bookmark manager's), lists of
        // choices, and the bookmark star at the end of the location
        // (M18.5-01). Fusion's margin around a line edit's is a quarter of
        // it. Not the menus': they show no icons (Appearance), and a larger
        // room kept for them would only move their text.
        return std::max(fusion, ToolBarIconSide(widget->font()));
    }
    return Grows(metric) ? int(std::lround(fusion * Scale(widget))) : fusion;
}

QRect InterfaceStyle::subControlRect(ComplexControl control, const QStyleOptionComplex* option,
                                     SubControl sub, const QWidget* widget) const
{
    QRect fusion = QProxyStyle::subControlRect(control, option, sub, widget);
    if (control == CC_ComboBox && sub == SC_ComboBoxEditField) {
        if (const auto* combo = qstyleoption_cast<const QStyleOptionComboBox*>(option);
            combo != nullptr && combo->editable && fusion.height() > 2) {
            // The text of an editable list where a spin box's is, so that
            // they line up in a row (M21-R2): Fusion's frame is 3 pixels
            // there, 2 here.
            fusion.adjust(0, 1, 0, -1);
        }
    }
    const qreal scale = Scale(widget);
    if (scale <= 1.0) {
        return fusion;
    }
    // The arrow of a list, the buttons of a number box: wider, the part with
    // the text narrower by as much.
    SubControl right = SC_None;
    if (control == CC_ComboBox && (sub == SC_ComboBoxArrow || sub == SC_ComboBoxEditField)) {
        right = SC_ComboBoxArrow;
    } else if (control == CC_SpinBox &&
               (sub == SC_SpinBoxUp || sub == SC_SpinBoxDown || sub == SC_SpinBoxEditField)) {
        right = SC_SpinBoxUp;
    }
    if (right == SC_None) {
        return fusion;
    }
    const QRect fusion_right = QProxyStyle::subControlRect(control, option, right, widget);
    if (fusion_right.isEmpty()) {
        return fusion;  // a number box without buttons
    }
    const int width =
        std::min(int(std::lround(fusion_right.width() * scale)), option->rect.width() / 2);
    const int extra = width - fusion_right.width();
    if (extra <= 0) {
        return fusion;
    }
    // (The values of the subcontrols repeat: SC_ComboBoxEditField is
    // SC_SpinBoxDown.)
    if ((control == CC_ComboBox && sub == SC_ComboBoxEditField) ||
        (control == CC_SpinBox && sub == SC_SpinBoxEditField)) {
        return Narrowed(fusion, extra, option->direction);
    }
    return Widened(fusion, width, option->direction);
}

QSize InterfaceStyle::sizeFromContents(ContentsType type, const QStyleOption* option,
                                       const QSize& size, const QWidget* widget) const
{
    QSize fusion = QProxyStyle::sizeFromContents(type, option, size, widget);
    // A list's arrow wider (subControlRect()): the list as much wider, its
    // text with the room Fusion gives it (M16 code review: a value was cut).
    // A number box's buttons too (M27: "1.00", the double page's threshold,
    // was cut from 16 points).
    const qreal scale = Scale(widget);
    if (type == CT_ComboBox && scale > 1.0) {
        if (const auto* combo = qstyleoption_cast<const QStyleOptionComboBox*>(option)) {
            QStyleOptionComboBox sized(*combo);
            sized.rect = QRect(QPoint(), fusion);
            const int arrow =
                QProxyStyle::subControlRect(CC_ComboBox, &sized, SC_ComboBoxArrow, widget).width();
            fusion.rwidth() += std::max(0, int(std::lround(arrow * scale)) - arrow);
        }
    } else if (type == CT_SpinBox && scale > 1.0) {
        if (const auto* spin = qstyleoption_cast<const QStyleOptionSpinBox*>(option)) {
            QStyleOptionSpinBox sized(*spin);
            sized.rect = QRect(QPoint(), fusion);
            const int up =
                QProxyStyle::subControlRect(CC_SpinBox, &sized, SC_SpinBoxUp, widget).width();
            fusion.rwidth() += std::max(0, int(std::lround(up * scale)) - up);
        }
    }
    return fusion;
}

void InterfaceStyle::drawPrimitive(PrimitiveElement element, const QStyleOption* option,
                                   QPainter* painter, const QWidget* widget) const
{
    if (element == PE_IndicatorCheckBox) {
        DrawCheckBox(painter, option);  // at any size (the views' too, through it)
        return;
    }
    if (element == PE_Frame && widget != nullptr && widget->property(kFramedAsAField).toBool()) {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        painter->setPen(QPen(CurrentTheme().input_border, 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
        painter->restore();
        return;
    }
    // The current item of a list or a tree where the keys are, in the light
    // theme: a frame of the accent around it, its selection light gray
    // (docs/milestones/M30-startup-history.md, M30-04). A tree's row: told
    // by the option, without the widget.
    if (element == PE_FrameFocusRect && !CurrentTheme().dark &&
        qobject_cast<const QAbstractItemView*>(widget != nullptr
                                                   ? static_cast<const QObject*>(widget)
                                                   : option->styleObject) != nullptr) {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        painter->setPen(QPen(CurrentTheme().accent, 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
        painter->restore();
        return;
    }
    const qreal scale = Scale(widget);
    if (scale > 1.0) {
        switch (element) {
            case PE_IndicatorMenuCheckMark: {
                // As QCommonStyle's, scale times larger: a tick in the
                // colour of the item's text.
                const QColor colour = option->palette.color((option->state & State_Selected)
                                                                ? QPalette::HighlightedText
                                                                : QPalette::ButtonText);
                const qreal side = kCheckMarkSize * scale;
                const QPointF centre = QRectF(option->rect).center();
                QPainterPath tick;
                tick.moveTo(centre + QPointF(-side / 2, 0));
                tick.lineTo(centre + QPointF(-side / 6, side / 3));
                tick.lineTo(centre + QPointF(side / 2, -side / 3));
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                QPen pen(colour, std::max(1.5, side / 6));
                pen.setCapStyle(Qt::RoundCap);
                pen.setJoinStyle(Qt::RoundJoin);
                painter->setPen(pen);
                painter->setBrush(Qt::NoBrush);
                painter->drawPath(tick);
                painter->restore();
                return;
            }
            case PE_IndicatorArrowUp:
            case PE_IndicatorArrowDown:
            case PE_IndicatorArrowLeft:
            case PE_IndicatorArrowRight: {
                const Qt::ArrowType type = element == PE_IndicatorArrowUp     ? Qt::UpArrow
                                           : element == PE_IndicatorArrowDown ? Qt::DownArrow
                                           : element == PE_IndicatorArrowLeft ? Qt::LeftArrow
                                                                              : Qt::RightArrow;
                DrawArrow(painter, type, option->rect, scale, ButtonText(option));
                return;
            }
            case PE_IndicatorBranch: {
                // Fusion draws a branch's arrow with its own, not the proxy's
                // (M18.5-04): one in its colour, scale times larger.
                if (option->state & State_Children) {
                    QColor colour = option->palette.windowText().color();
                    colour.setAlpha(160);
                    const Qt::ArrowType type = (option->state & State_Open) ? Qt::DownArrow
                                               : option->direction == Qt::RightToLeft
                                                   ? Qt::LeftArrow
                                                   : Qt::RightArrow;
                    DrawArrow(painter, type, option->rect, scale, colour);
                }
                return;
            }
            default:
                break;
        }
    }
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}

void InterfaceStyle::drawComplexControl(ComplexControl control, const QStyleOptionComplex* option,
                                        QPainter* painter, const QWidget* widget) const
{
    // A field typed into, a number box or an editable list, filled and framed
    // as the line edits are (docs/milestones/M32.5-interface-structure.md,
    // M32.5-04): Fusion fills it with the palette's base, the page's colour,
    // and frames it darker than the page, all but unseen on the dark theme's
    // settings page. Its line edit filled as well (polish()); a list's popup
    // as the others'.
    const ThemeColors& theme = CurrentTheme();
    // With the keys, in the accent, as a line edit (the style sheet's
    // QLineEdit:focus): over Fusion's focus outline (the code review).
    const QColor& frame = (option->state & State_HasFocus) ? theme.accent : theme.input_border;
    if (const auto* spin = qstyleoption_cast<const QStyleOptionSpinBox*>(option);
        control == CC_SpinBox && spin != nullptr && spin->frame) {
        QStyleOptionSpinBox filled(*spin);
        filled.palette.setColor(QPalette::Base, theme.input_background);
        DrawControls(control, &filled, painter, widget);
        // Where Fusion frames a spin box: a pixel inside the box, above and
        // below (M22-01; the editable lists beside them are drawn in such a
        // rectangle, NumberCombo).
        DrawFieldFrame(painter, option->rect.adjusted(0, 1, 0, -1), frame);
        return;
    }
    if (const auto* list = qstyleoption_cast<const QStyleOptionComboBox*>(option);
        control == CC_ComboBox && list != nullptr && list->editable && list->frame) {
        QStyleOptionComboBox filled(*list);
        filled.palette.setColor(QPalette::Base, theme.input_background);
        DrawControls(control, &filled, painter, widget);
        DrawFieldFrame(painter, option->rect, frame);
        return;
    }
    DrawControls(control, option, painter, widget);
}

void InterfaceStyle::DrawControls(ComplexControl control, const QStyleOptionComplex* option,
                                  QPainter* painter, const QWidget* widget) const
{
    const qreal scale = Scale(widget);
    if (scale > 1.0 && control == CC_ComboBox) {
        if (const auto* combo = qstyleoption_cast<const QStyleOptionComboBox*>(option)) {
            // Fusion's without its arrow, then a larger one.
            QStyleOptionComboBox without(*combo);
            without.subControls &= ~SC_ComboBoxArrow;
            QProxyStyle::drawComplexControl(control, &without, painter, widget);
            if (combo->subControls & SC_ComboBoxArrow) {
                DrawArrow(painter, Qt::DownArrow,
                          subControlRect(control, option, SC_ComboBoxArrow, widget), scale,
                          ButtonText(option));
            }
            return;
        }
    }
    if (scale > 1.0 && control == CC_SpinBox) {
        if (const auto* spin = qstyleoption_cast<const QStyleOptionSpinBox*>(option);
            spin != nullptr && spin->buttonSymbols == QAbstractSpinBox::UpDownArrows) {
            // Fusion's frame without its buttons, then larger arrows in them,
            // apart by a line.
            QStyleOptionSpinBox without(*spin);
            without.buttonSymbols = QAbstractSpinBox::NoButtons;
            QProxyStyle::drawComplexControl(control, &without, painter, widget);
            const QRect up = subControlRect(control, option, SC_SpinBoxUp, widget);
            const QRect down = subControlRect(control, option, SC_SpinBoxDown, widget);
            painter->save();
            painter->setPen(option->palette.color(QPalette::Mid));
            const int x = option->direction == Qt::RightToLeft ? up.right() : up.left();
            painter->drawLine(x, up.top() + 2, x, down.bottom() - 2);
            // Pressed, a button shows it, as Fusion's (M16 code review).
            QColor shade = ButtonText(option);
            shade.setAlphaF(0.15f);
            for (const auto& [button, rect] :
                 {std::pair{SC_SpinBoxUp, up}, std::pair{SC_SpinBoxDown, down}}) {
                if ((spin->activeSubControls & button) && (spin->state & State_Sunken)) {
                    painter->fillRect(rect.adjusted(1, 1, -1, -1), shade);
                }
            }
            painter->restore();
            QStyleOption arrow(*option);
            const auto step = [&arrow, spin](QAbstractSpinBox::StepEnabledFlag flag) {
                if (!(spin->stepEnabled & flag)) {
                    arrow.state &= ~State_Enabled;
                }
            };
            arrow.state = option->state;
            step(QAbstractSpinBox::StepUpEnabled);
            DrawArrow(painter, Qt::UpArrow, up, scale, ButtonText(&arrow));
            arrow.state = option->state;
            step(QAbstractSpinBox::StepDownEnabled);
            DrawArrow(painter, Qt::DownArrow, down, scale, ButtonText(&arrow));
            return;
        }
    }
    QProxyStyle::drawComplexControl(control, option, painter, widget);
}

}  // namespace tsuzuku
