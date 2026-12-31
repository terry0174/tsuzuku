#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QImage>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProxyStyle>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStyleFactory>
#include <QStyleOption>
#include <QTabBar>
#include <QTest>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

#include "core/ThemePreference.h"
#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/InterfaceStyle.h"
#include "ui/OverlayScrollBar.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// A font times larger than the system's.
QFont Larger(qreal times)
{
    QFont font = QApplication::font();
    font.setPointSizeF(font.pointSizeF() * times);
    return font;
}

// The bounds of what was painted (not transparent) on image.
QRect Painted(const QImage& image)
{
    QRect bounds;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) > 64) {
                bounds = bounds.united(QRect(x, y, 1, 1));
            }
        }
    }
    return bounds;
}

// element drawn by style for widget over a transparent square of side.
QImage Drawn(const QStyle& style, QStyle::PrimitiveElement element, const QWidget& widget, int side)
{
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QStyleOption option;
    option.initFrom(&widget);
    option.rect = image.rect();
    option.palette.setColor(QPalette::ButtonText, Qt::black);
    QPainter painter(&image);
    style.drawPrimitive(element, &option, &painter, &widget);
    painter.end();
    return image;
}

// A check box's box drawn by style, state, in palette, in a square of 20 at
// (10, 10) of an image of 40 filled with the window's colour.
QImage CheckBoxDrawn(const QStyle& style, const QPalette& palette, QStyle::State state)
{
    QImage image(40, 40, QImage::Format_ARGB32_Premultiplied);
    image.fill(palette.color(QPalette::Window));
    QStyleOptionButton option;
    option.palette = palette;
    option.rect = QRect(10, 10, 20, 20);
    option.state = QStyle::State_Enabled | state;
    QPainter painter(&image);
    style.drawPrimitive(QStyle::PE_IndicatorCheckBox, &option, &painter, nullptr);
    painter.end();
    return image;
}

}  // namespace

class TestInterfaceStyle : public QObject {
    Q_OBJECT

private slots:
    void init();
    void scale_eachFont_howMuchLargerThanTheSystems();
    void pixelMetric_largerFont_indicatorsAndHandlesGrow();
    void pixelMetric_systemFont_asFusion();
    void pixelMetric_largerFont_lineEditIconsAsTheToolBars();
    void pixelMetric_largerFont_smallIconsAsTheToolBars();
    void pixelMetric_largerFont_tabScrollButtonsGrow();
    void styleHint_dialogButtons_noIcons();
    void subControlRect_largerFont_arrowsWiderTheTextNarrower();
    void menuCheckMark_largerFont_drawnLarger();
    void arrows_largerFont_drawnLarger();
    void branch_largerFont_arrowsDrawnLarger();
    void applyTheme_largerFontSize_treesIndentedInProportion();
    void applyTheme_largerFontSize_menusMakeRoomForTheCheckMarks();
    void sizeFromContents_largerFont_comboBoxKeepsTheRoomForItsText();
    void sizeFromContents_largerFont_spinBoxKeepsTheRoomForItsText();
    void applyTheme_largerFontSize_toolButtonMenuArrowGrows();
    void spinBox_largerFontPressed_theButtonShowsIt();
    void applyTheme_eachFontSize_menuCheckMarkInTheMiddleOfItsRoom();
    void checkBox_eachTheme_frameStandsOut();
    void fields_eachTheme_filledAndFramedAsTheLineEdits();
    void fields_withTheKeys_framedInTheAccent();
    void checkBox_checkedOrPartly_aMarkInside();
    // docs/milestones/M30-startup-history.md, M30-05.
    void polish_scrollAreas_theirScrollBarsDrawnOver();
    void polish_scrollBarTurnedOff_leftSo();
    void polish_scrollAreaWithItsOwn_noneAdded();
    void polish_again_drawnOnce();
    void applyTheme_listPopupOpened_itsScrollBarDrawnOver();
    void applyTheme_dialogShown_itsListsScrollBarsDrawnOver();
    void focusFrame_itemViewInTheLightTheme_aFrameOfTheAccent();
    void focusFrame_treeChoosingRows_wholeRowFramedInTheLightTheme();
    void frame_viewFramedAsAField_aLineInTheFieldsBorderColour();

private:
    std::unique_ptr<QStyle> fusion_;
    std::unique_ptr<InterfaceStyle> style_;
};

void TestInterfaceStyle::init()
{
    fusion_.reset(QStyleFactory::create(QStringLiteral("Fusion")));
    style_ = std::make_unique<InterfaceStyle>();
}

void TestInterfaceStyle::scale_eachFont_howMuchLargerThanTheSystems()
{
    QWidget widget;
    QCOMPARE(InterfaceStyle::Scale(&widget), 1.0);
    QCOMPARE(InterfaceStyle::Scale(nullptr), 1.0);
    widget.setFont(Larger(0.5));
    QCOMPARE(InterfaceStyle::Scale(&widget), 1.0);  // never smaller
    widget.setFont(Larger(3));
    QVERIFY2(qAbs(InterfaceStyle::Scale(&widget) - 3) < 0.4,
             qPrintable(QString::number(InterfaceStyle::Scale(&widget))));
}

void TestInterfaceStyle::pixelMetric_largerFont_indicatorsAndHandlesGrow()
{
    // M16 (the owner, 待處理清單 M6-R4): Fusion draws them at a fixed size,
    // out of proportion with a large font.
    QCheckBox box;
    box.setFont(Larger(3));
    const qreal scale = InterfaceStyle::Scale(&box);
    for (const QStyle::PixelMetric metric :
         {QStyle::PM_IndicatorWidth, QStyle::PM_IndicatorHeight, QStyle::PM_ExclusiveIndicatorWidth,
          QStyle::PM_SliderLength, QStyle::PM_SliderControlThickness,
          QStyle::PM_MenuButtonIndicator}) {
        const int fusion = fusion_->pixelMetric(metric, nullptr, &box);
        QVERIFY2(qAbs(style_->pixelMetric(metric, nullptr, &box) - fusion * scale) <= 1,
                 qPrintable(QString::number(metric)));
    }
    // The scroll bars stay (M16, 待確認問題 3).
    QCOMPARE(style_->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, &box),
             fusion_->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, &box));
}

void TestInterfaceStyle::pixelMetric_systemFont_asFusion()
{
    QCheckBox box;
    for (const QStyle::PixelMetric metric :
         {QStyle::PM_IndicatorWidth, QStyle::PM_SliderLength, QStyle::PM_MenuButtonIndicator}) {
        QCOMPARE(style_->pixelMetric(metric, nullptr, &box),
                 fusion_->pixelMetric(metric, nullptr, &box));
    }
}

void TestInterfaceStyle::pixelMetric_largerFont_lineEditIconsAsTheToolBars()
{
    // The icons of a line edit (the bookmark star at the end of the
    // location, M18) as large as the toolbar's for its font: Fusion's 16
    // beside a large font (M18.5-01). As Fusion's with the system's font.
    QLineEdit edit;
    const int fusion = fusion_->pixelMetric(QStyle::PM_LineEditIconSize, nullptr, &edit);
    QCOMPARE(style_->pixelMetric(QStyle::PM_LineEditIconSize, nullptr, &edit), fusion);
    edit.setFont(Larger(3));
    const int side = style_->pixelMetric(QStyle::PM_LineEditIconSize, nullptr, &edit);
    QCOMPARE(side, std::max(fusion, ToolBarIconSide(edit.font())));
    QVERIFY2(side > fusion, qPrintable(QString::number(side)));
    // The room around them with them.
    QVERIFY(style_->pixelMetric(QStyle::PM_LineEditIconMargin, nullptr, &edit) >
            fusion_->pixelMetric(QStyle::PM_LineEditIconMargin, nullptr, &edit));
}

void TestInterfaceStyle::pixelMetric_largerFont_smallIconsAsTheToolBars()
{
    // The icons of lists and trees (the bookmark manager's) and lists of
    // choices: as the bookmark star (M18.5-01, the owner: all of them). As
    // Fusion's with the system's font. Not the menus': they show no icons
    // (as VS Code's, Appearance), and the room kept for them would only move
    // the text.
    QTreeView tree;
    const int fusion = fusion_->pixelMetric(QStyle::PM_SmallIconSize, nullptr, &tree);
    QCOMPARE(style_->pixelMetric(QStyle::PM_SmallIconSize, nullptr, &tree), fusion);
    tree.setFont(Larger(3));
    const int side = style_->pixelMetric(QStyle::PM_SmallIconSize, nullptr, &tree);
    QCOMPARE(side, std::max(fusion, ToolBarIconSide(tree.font())));
    QVERIFY2(side > fusion, qPrintable(QString::number(side)));
    QMenu menu;
    menu.setFont(Larger(3));
    QCOMPARE(style_->pixelMetric(QStyle::PM_SmallIconSize, nullptr, &menu),
             fusion_->pixelMetric(QStyle::PM_SmallIconSize, nullptr, &menu));
}

void TestInterfaceStyle::pixelMetric_largerFont_tabScrollButtonsGrow()
{
    // The arrows of a tab bar whose tabs do not fit (the settings' at the
    // largest fonts, M18.5-07): their buttons as wide in proportion, as
    // Fusion's with the system's font.
    QTabBar bar;
    const int fusion = fusion_->pixelMetric(QStyle::PM_TabBarScrollButtonWidth, nullptr, &bar);
    QCOMPARE(style_->pixelMetric(QStyle::PM_TabBarScrollButtonWidth, nullptr, &bar), fusion);
    bar.setFont(Larger(3));
    const qreal scale = InterfaceStyle::Scale(&bar);
    const int width = style_->pixelMetric(QStyle::PM_TabBarScrollButtonWidth, nullptr, &bar);
    QVERIFY2(qAbs(width - fusion * scale) <= 1, qPrintable(QString::number(width)));
}

void TestInterfaceStyle::styleHint_dialogButtons_noIcons()
{
    // The dialogs' buttons (Close, OK, Cancel) without icons, as on Windows:
    // Linux's themes give them icons (M19, the owner's Linux run). Here a
    // base style that gives them icons, as those themes do (the tests'
    // platform does not).
    class WithIcons : public QProxyStyle {
    public:
        WithIcons() : QProxyStyle(QStringLiteral("Fusion")) {}
        int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                      QStyleHintReturn* data) const override
        {
            return hint == SH_DialogButtonBox_ButtonsHaveIcons
                       ? 1
                       : QProxyStyle::styleHint(hint, option, widget, data);
        }
    };
    InterfaceStyle style;
    style.setBaseStyle(new WithIcons);  // the style's
    QCOMPARE(style.styleHint(QStyle::SH_DialogButtonBox_ButtonsHaveIcons), 0);
    QDialogButtonBox buttons;
    buttons.setStyle(&style);  // before its buttons: they are given icons when made
    buttons.setStandardButtons(QDialogButtonBox::Close | QDialogButtonBox::Ok);
    for (const QAbstractButton* button : buttons.buttons()) {
        QVERIFY2(button->icon().isNull(), qPrintable(button->text()));
    }
}

void TestInterfaceStyle::subControlRect_largerFont_arrowsWiderTheTextNarrower()
{
    QComboBox combo;
    combo.setFont(Larger(3));
    const qreal scale = InterfaceStyle::Scale(&combo);
    QStyleOptionComboBox list;
    list.initFrom(&combo);
    list.rect = QRect(0, 0, 400, 60);
    list.subControls = QStyle::SC_All;
    const auto rect = [&](const QStyle& style, const QStyleOptionComplex& option,
                          QStyle::ComplexControl control, QStyle::SubControl sub) {
        return style.subControlRect(control, &option, sub, &combo);
    };
    const QRect arrow = rect(*style_, list, QStyle::CC_ComboBox, QStyle::SC_ComboBoxArrow);
    const QRect fusion_arrow = rect(*fusion_, list, QStyle::CC_ComboBox, QStyle::SC_ComboBoxArrow);
    QVERIFY(qAbs(arrow.width() - fusion_arrow.width() * scale) <= 1);
    QCOMPARE(arrow.right(), fusion_arrow.right());
    const QRect text = rect(*style_, list, QStyle::CC_ComboBox, QStyle::SC_ComboBoxEditField);
    const QRect fusion_text =
        rect(*fusion_, list, QStyle::CC_ComboBox, QStyle::SC_ComboBoxEditField);
    QCOMPARE(fusion_text.right() - text.right(), arrow.width() - fusion_arrow.width());

    QStyleOptionSpinBox spin;
    spin.initFrom(&combo);
    spin.rect = QRect(0, 0, 400, 60);
    spin.subControls = QStyle::SC_All;
    spin.buttonSymbols = QAbstractSpinBox::UpDownArrows;
    const QRect up = rect(*style_, spin, QStyle::CC_SpinBox, QStyle::SC_SpinBoxUp);
    const QRect fusion_up = rect(*fusion_, spin, QStyle::CC_SpinBox, QStyle::SC_SpinBoxUp);
    QVERIFY(qAbs(up.width() - fusion_up.width() * scale) <= 1);
    QCOMPARE(rect(*style_, spin, QStyle::CC_SpinBox, QStyle::SC_SpinBoxDown).width(), up.width());
    QVERIFY(rect(*style_, spin, QStyle::CC_SpinBox, QStyle::SC_SpinBoxEditField).right() <
            up.left());
}

void TestInterfaceStyle::menuCheckMark_largerFont_drawnLarger()
{
    // The owner (M16): with the font larger, a menu's check mark stayed as
    // small (QCommonStyle draws it 7 pixels wide).
    QWidget menu;
    const int small = Painted(Drawn(*style_, QStyle::PE_IndicatorMenuCheckMark, menu, 60)).width();
    QVERIFY2(small <= 9, qPrintable(QString::number(small)));
    menu.setFont(Larger(3));
    const int large = Painted(Drawn(*style_, QStyle::PE_IndicatorMenuCheckMark, menu, 60)).width();
    QVERIFY2(large >= small * 2, qPrintable(QStringLiteral("%1, %2").arg(small).arg(large)));
}

void TestInterfaceStyle::arrows_largerFont_drawnLarger()
{
    QWidget button;
    button.setFont(Larger(3));
    const qreal scale = InterfaceStyle::Scale(&button);
    const QRect arrow = Painted(Drawn(*style_, QStyle::PE_IndicatorArrowDown, button, 80));
    QVERIFY2(qAbs(arrow.width() - 8 * scale) <= 2, qPrintable(QString::number(arrow.width())));
    QVERIFY(arrow.width() > arrow.height());  // pointing down
}

void TestInterfaceStyle::branch_largerFont_arrowsDrawnLarger()
{
    // M18.5-04 (the owner): the arrows of a tree's branches (the bookmark
    // manager's) stayed at Fusion's size beside a large font: Fusion draws
    // them with its own arrows, not with the proxy's.
    QTreeView tree;
    const auto drawn = [this, &tree](QStyle::State state) {
        QImage image(80, 80, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QStyleOption option;
        option.initFrom(&tree);
        option.rect = image.rect();
        option.state |= state;
        QPainter painter(&image);
        style_->drawPrimitive(QStyle::PE_IndicatorBranch, &option, &painter, &tree);
        painter.end();
        return Painted(image);
    };
    const QStyle::State open = QStyle::State_Children | QStyle::State_Open;
    const QRect small = drawn(open);
    QVERIFY2(!small.isEmpty() && small.width() <= 9, qPrintable(QString::number(small.width())));
    tree.setFont(Larger(3));
    const qreal scale = InterfaceStyle::Scale(&tree);
    const QRect large = drawn(open);
    QVERIFY2(qAbs(large.width() - 8 * scale) <= 2, qPrintable(QString::number(large.width())));
    QVERIFY(large.width() > large.height());  // pointing down
    const QRect closed = drawn(QStyle::State_Children);
    QVERIFY2(qAbs(closed.height() - 8 * scale) <= 2, qPrintable(QString::number(closed.height())));
    QVERIFY(closed.height() > closed.width());     // pointing to the side
    QVERIFY(drawn(QStyle::State_None).isEmpty());  // without children, none
}

void TestInterfaceStyle::applyTheme_largerFontSize_treesIndentedInProportion()
{
    // M18.5-04: with the arrows larger, the levels of a tree (the bookmark
    // manager's) apart in proportion, as Fusion's at the system's size. A
    // tree takes its indentation from the style when it is made, in the
    // system's font, and when the style changes; the style sheet gives the
    // interface's font after: when the tree is polished, alone or in a
    // dialog, and when the size changes with the tree shown.
    ApplyTheme(ThemePreference::Dark);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    const int fusion = fusion_->pixelMetric(QStyle::PM_TreeViewIndentation);
    const auto expected = [fusion](const QTreeView& tree) {
        return int(std::lround(fusion * InterfaceStyle::Scale(&tree)));
    };
    {
        QTreeView tree;
        tree.ensurePolished();
        QCOMPARE(tree.indentation(), fusion);
    }
    const int size = qRound(QApplication::font().pointSizeF()) * 3;
    ApplyFontSize(size);
    {
        QTreeView tree;
        tree.ensurePolished();
        QVERIFY(InterfaceStyle::Scale(&tree) > 2);
        QCOMPARE(tree.indentation(), expected(tree));
    }
    {
        QDialog dialog;
        auto* tree = new QTreeView(&dialog);
        dialog.ensurePolished();
        QVERIFY(InterfaceStyle::Scale(tree) > 2);
        QCOMPARE(tree->indentation(), expected(*tree));
    }
    QTreeView shown;
    shown.show();
    QVERIFY(QTest::qWaitForWindowExposed(&shown));
    QCOMPARE(shown.indentation(), expected(shown));
    ApplyFontSize(0);
    QTRY_COMPARE(shown.indentation(), fusion);
    ApplyFontSize(size);
    QTRY_COMPARE(shown.indentation(), expected(shown));
}

void TestInterfaceStyle::applyTheme_largerFontSize_menusMakeRoomForTheCheckMarks()
{
    // The program's style (Appearance; under the style sheet's) grows a check
    // box with the size of the interface, and a menu's items have more room
    // on the left for the larger check mark.
    ApplyTheme(ThemePreference::Dark);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    const int size = qRound(QApplication::font().pointSizeF()) * 3;
    QVERIFY(!qApp->styleSheet().contains(QLatin1String("QMenu::item { padding:")));
    ApplyFontSize(size);
    // The theme's 4, 20, 4 and 28 pixels, in proportion.
    const qreal scale = size / QApplication::font().pointSizeF();
    const QString padding = QStringLiteral("QMenu::item { padding: %1px %2px %1px %3px; }")
                                .arg(qRound(4 * scale))
                                .arg(qRound(20 * scale))
                                .arg(qRound(28 * scale));
    QVERIFY2(qApp->styleSheet().contains(padding), qPrintable(qApp->styleSheet().right(200)));
    QCheckBox box;
    box.ensurePolished();  // the style sheet's font
    QVERIFY(QApplication::style()->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, &box) >=
            2 * fusion_->pixelMetric(QStyle::PM_IndicatorWidth, nullptr, &box));
}

void TestInterfaceStyle::sizeFromContents_largerFont_comboBoxKeepsTheRoomForItsText()
{
    // M16 code review: the arrow wider and the text as much narrower, a box
    // as wide as its size hint cut off its value at 32 points. The box as much
    // wider: the text has the room Fusion gives it.
    QComboBox combo;
    combo.setEditable(true);
    combo.addItem(QStringLiteral("20000 pixels"));
    combo.setFont(Larger(3));
    const auto room = [&combo](QStyle* style) {
        combo.setStyle(style);
        QStyleOptionComboBox option;
        option.initFrom(&combo);
        option.editable = true;
        option.frame = true;
        option.subControls = QStyle::SC_All;
        option.rect = QRect(QPoint(), combo.sizeHint());
        return style
            ->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, &combo)
            .width();
    };
    const int fusion = room(fusion_.get());
    QCOMPARE(room(style_.get()), fusion);
}

void TestInterfaceStyle::sizeFromContents_largerFont_spinBoxKeepsTheRoomForItsText()
{
    // M27: a number box's buttons as the list's arrow (above): its value
    // ("1.00", the double page's threshold) was cut off from 16 points. The
    // box as much wider: the text has the room Fusion gives it.
    QDoubleSpinBox spin;
    spin.setRange(1.0, 2.0);
    spin.setDecimals(2);
    spin.setFont(Larger(3));
    const auto room = [&spin](QStyle* style) {
        spin.setStyle(style);
        QStyleOptionSpinBox option;
        option.initFrom(&spin);
        option.frame = true;
        option.subControls = QStyle::SC_All;
        option.buttonSymbols = QAbstractSpinBox::UpDownArrows;
        option.rect = QRect(QPoint(), spin.sizeHint());
        return style
            ->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxEditField, &spin)
            .width();
    };
    const int fusion = room(fusion_.get());
    QCOMPARE(room(style_.get()), fusion);
    // Without buttons, as Fusion has it.
    spin.setButtonSymbols(QAbstractSpinBox::NoButtons);
    spin.setStyle(fusion_.get());
    const int fusion_width = spin.sizeHint().width();
    spin.setStyle(style_.get());
    QCOMPARE(spin.sizeHint().width(), fusion_width);
}

void TestInterfaceStyle::applyTheme_largerFontSize_toolButtonMenuArrowGrows()
{
    // The arrow of a tool button with a menu (the toolbar's display mode):
    // the style sheet places it, at the system's size (M16 code review).
    ApplyTheme(ThemePreference::Dark);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    QMenu menu;
    const auto arrow = [&menu] {
        QToolButton button;
        button.setMenu(&menu);
        button.setPopupMode(QToolButton::InstantPopup);
        button.ensurePolished();
        button.resize(button.sizeHint());
        return Painted(button.grab().toImage());
    };
    const QRect small = arrow();
    QVERIFY(!small.isEmpty());
    ApplyFontSize(qRound(QApplication::font().pointSizeF()) * 3);
    const QRect large = arrow();
    QVERIFY2(large.width() >= small.width() * 2,
             qPrintable(QStringLiteral("%1, %2").arg(small.width()).arg(large.width())));
}

void TestInterfaceStyle::spinBox_largerFontPressed_theButtonShowsIt()
{
    // With a larger font, Fusion's buttons are not drawn (the larger arrows
    // are): pressed, the button shows it as well (M16 code review).
    QSpinBox spin;
    spin.setFont(Larger(3));
    QStyleOptionSpinBox option;
    option.initFrom(&spin);
    option.rect = QRect(0, 0, 300, 90);
    option.subControls = QStyle::SC_All;
    option.buttonSymbols = QAbstractSpinBox::UpDownArrows;
    option.stepEnabled = QAbstractSpinBox::StepUpEnabled | QAbstractSpinBox::StepDownEnabled;
    const auto drawn = [&](bool pressed) {
        QStyleOptionSpinBox state(option);
        if (pressed) {
            state.activeSubControls = QStyle::SC_SpinBoxUp;
            state.state |= QStyle::State_Sunken;
        }
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        style_->drawComplexControl(QStyle::CC_SpinBox, &state, &painter, &spin);
        painter.end();
        return image;
    };
    const QImage normal = drawn(false);
    const QImage pressed = drawn(true);
    const QRect up =
        style_->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxUp, &spin);
    const QRect down =
        style_->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxDown, &spin);
    QVERIFY(normal.copy(up) != pressed.copy(up));
    QCOMPARE(normal.copy(down), pressed.copy(down));  // the other as it was
}

void TestInterfaceStyle::applyTheme_eachFontSize_menuCheckMarkInTheMiddleOfItsRoom()
{
    // A menu item's check mark has the room left of its text: the theme's
    // padding and the check mark's box. The check mark in the middle of that
    // room, between the menu's edge and the text, at the system's size and
    // larger; it was at the left (M16-02, the owner).
    ApplyTheme(ThemePreference::Dark);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    const int system = qRound(QApplication::font().pointSizeF());
    for (const int size : {0, system * 3}) {
        ApplyFontSize(size);
        QMenu menu;
        QAction* action = menu.addAction(QStringLiteral("Fit"));
        action->setCheckable(true);
        action->setChecked(true);
        menu.ensurePolished();
        menu.adjustSize();
        const QImage image = menu.grab().toImage();
        // From the menu's edge (its border is 1 pixel): the check mark, a gap,
        // then the text.
        const QColor background = image.pixelColor(2, 2);
        const auto painted = [&image, &background](int x) {
            for (int y = 1; y < image.height() - 1; ++y) {
                if (std::abs(image.pixelColor(x, y).lightness() - background.lightness()) > 60) {
                    return true;
                }
            }
            return false;
        };
        int x = 1;
        while (x < image.width() - 1 && !painted(x)) {
            ++x;
        }
        const int mark_left = x;
        while (x < image.width() - 1 && painted(x)) {
            ++x;
        }
        const int mark_right = x - 1;
        while (x < image.width() - 1 && !painted(x)) {
            ++x;
        }
        const int text_left = x;
        QVERIFY2(text_left < image.width() - 1, qPrintable(QString::number(size)));
        QVERIFY2(std::abs((mark_left + mark_right) / 2.0 - (1 + text_left) / 2.0) <= 2.5,
                 qPrintable(QStringLiteral("size %1: %2-%3, the text from %4")
                                .arg(size)
                                .arg(mark_left)
                                .arg(mark_right)
                                .arg(text_left)));
    }
}

void TestInterfaceStyle::checkBox_eachTheme_frameStandsOut()
{
    // M19-06 (the owner, WSLg): in the dark theme the box of a check box was
    // all but gone. Fusion lightens its frame on a dark window only where the
    // platform says the scheme is dark: Windows does, a Linux without the
    // desktop's settings (WSL) does not, nor offscreen. Since M32.5 filled and
    // framed as the line edits (docs/milestones/M32.5-interface-structure.md,
    // M32.5-04): the page's colour inside and a frame darker than it, on the
    // settings' page, hardly showed.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        const ThemeColors& colors = CurrentTheme();
        const QPalette palette = MakePalette(colors);
        const QColor window = palette.color(QPalette::Window);
        const QImage image = CheckBoxDrawn(*style_, palette, QStyle::State_Off);
        const QColor frame = image.pixelColor(10, 20);  // the left side, halfway down
        const QColor inside = image.pixelColor(20, 20);
        const QString what =
            QStringLiteral("%1: frame %2, inside %3, window %4")
                .arg(colors.dark ? QStringLiteral("dark") : QStringLiteral("light"), frame.name(),
                     inside.name(), window.name());
        QVERIFY2(inside == colors.input_background, qPrintable(what));
        QVERIFY2(frame == colors.input_border, qPrintable(what));
        QVERIFY2(std::abs(frame.lightness() - window.lightness()) >= 15, qPrintable(what));
    }
}

void TestInterfaceStyle::fields_eachTheme_filledAndFramedAsTheLineEdits()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-04 (the owner): a
    // field typed into, a number box or an editable list, filled and framed
    // as the line edits are (the theme's input colours, VS Code's): Fusion's
    // were the page's colour inside, a frame darker than it, all but unseen
    // on the dark theme's settings page. Its list's popup as the others'.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        const ThemeColors& colors = CurrentTheme();
        const QString name = colors.dark ? QStringLiteral("dark") : QStringLiteral("light");
        QSpinBox spin;
        QComboBox list;
        list.setEditable(true);
        list.addItems({QStringLiteral("1"), QStringLiteral("2")});
        for (QWidget* field : std::initializer_list<QWidget*>{&spin, &list}) {
            field->resize(160, field->sizeHint().height());
            const QImage image = field->grab().toImage();
            const int middle = image.height() / 2;
            const QString what =
                QStringLiteral("%1 %2: frame %3, inside %4")
                    .arg(name, QString::fromLatin1(field->metaObject()->className()),
                         image.pixelColor(0, middle).name(), image.pixelColor(80, middle).name());
            QVERIFY2(image.pixelColor(0, middle) == colors.input_border, qPrintable(what));
            QVERIFY2(image.pixelColor(80, middle) == colors.input_background, qPrintable(what));
        }
        QCOMPARE(list.view()->palette().color(QPalette::Base), colors.content);
    }
    // The theme changed while the field shows (the settings' theme): the
    // other theme's colours.
    ApplyTheme(ThemePreference::Dark);
    QSpinBox spin;
    spin.resize(160, spin.sizeHint().height());
    QCOMPARE(spin.grab().toImage().pixelColor(80, spin.height() / 2), DarkTheme().input_background);
    ApplyTheme(ThemePreference::Light);
    QCOMPARE(spin.grab().toImage().pixelColor(80, spin.height() / 2),
             LightTheme().input_background);
}

void TestInterfaceStyle::fields_withTheKeys_framedInTheAccent()
{
    // M32.5-04 (the code review): a field typed into with the keys framed in
    // the accent, as a line edit is (the style sheet's QLineEdit:focus);
    // the fields' frame drawn over Fusion's hid its focus outline.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        const ThemeColors& colors = CurrentTheme();
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* spin = new QSpinBox(&window);
        auto* list = new QComboBox(&window);
        list->setEditable(true);
        list->addItems({QStringLiteral("1"), QStringLiteral("2")});
        layout->addWidget(spin);
        layout->addWidget(list);
        window.resize(200, 100);
        window.show();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        for (QWidget* field : std::initializer_list<QWidget*>{spin, list}) {
            field->setFocus(Qt::TabFocusReason);
            QTRY_VERIFY(field->hasFocus() || field->isAncestorOf(QApplication::focusWidget()));
            const QImage image = field->grab().toImage();
            const QString what =
                QStringLiteral("%1 %2: frame %3")
                    .arg(colors.dark ? QStringLiteral("dark") : QStringLiteral("light"),
                         QString::fromLatin1(field->metaObject()->className()),
                         image.pixelColor(0, image.height() / 2).name());
            QVERIFY2(image.pixelColor(0, image.height() / 2) == colors.accent, qPrintable(what));
        }
        // Without the keys, the fields' border again.
        auto* elsewhere = new QPushButton(&window);
        layout->addWidget(elsewhere);
        elsewhere->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(elsewhere->hasFocus());
        const QImage image = spin->grab().toImage();
        QCOMPARE(image.pixelColor(0, image.height() / 2), colors.input_border);
    }
}

void TestInterfaceStyle::checkBox_checkedOrPartly_aMarkInside()
{
    const QPalette palette = MakePalette(DarkTheme());
    // The lightest inside the frame.
    const auto lightest = [](const QImage& image) {
        int most = 0;
        for (int y = 13; y < 27; ++y) {
            for (int x = 13; x < 27; ++x) {
                most = std::max(most, image.pixelColor(x, y).lightness());
            }
        }
        return most;
    };
    const int off = lightest(CheckBoxDrawn(*style_, palette, QStyle::State_Off));
    const int on = lightest(CheckBoxDrawn(*style_, palette, QStyle::State_On));
    const int partly = lightest(CheckBoxDrawn(*style_, palette, QStyle::State_NoChange));
    const QString what = QStringLiteral("off %1, on %2, partly %3").arg(off).arg(on).arg(partly);
    QVERIFY2(on >= off + 80, qPrintable(what));
    QVERIFY2(partly >= off + 30, qPrintable(what));
}

void TestInterfaceStyle::polish_scrollAreas_theirScrollBarsDrawnOver()
{
    // M30-05: every scroll area's scroll bars drawn over what it shows, as
    // the thumbnails' (M29.5): Qt's off and followed.
    std::vector<std::unique_ptr<QAbstractScrollArea>> areas;
    areas.push_back(std::make_unique<QTreeView>());
    areas.push_back(std::make_unique<QListView>());
    areas.push_back(std::make_unique<QTextEdit>());
    areas.push_back(std::make_unique<QPlainTextEdit>());
    areas.push_back(std::make_unique<QScrollArea>());
    for (const std::unique_ptr<QAbstractScrollArea>& area : areas) {
        style_->polish(area.get());
        QCOMPARE(area->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
        QCOMPARE(area->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
        auto* down = area->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar"));
        auto* across =
            area->findChild<OverlayScrollBar*>(QStringLiteral("overlayHorizontalScrollBar"));
        QVERIFY(down != nullptr && across != nullptr);
        area->verticalScrollBar()->setRange(0, 500);
        QCOMPARE(down->GetMaximum(), 500.0);  // following Qt's
        area->horizontalScrollBar()->setRange(0, 70);
        QCOMPARE(across->GetMaximum(), 70.0);
    }
}

void TestInterfaceStyle::polish_scrollBarTurnedOff_leftSo()
{
    // Not to be scrolled that way: no bar for it.
    QListView list;
    list.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    style_->polish(&list);
    QVERIFY(list.findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar")) !=
            nullptr);
    QVERIFY(list.findChild<OverlayScrollBar*>(QStringLiteral("overlayHorizontalScrollBar")) ==
            nullptr);
}

void TestInterfaceStyle::polish_scrollAreaWithItsOwn_noneAdded()
{
    // The thumbnails, the folder tree, the modes: their own, as they are.
    QListView list;
    new OverlayScrollBar(Qt::Vertical, list.viewport(), &list);
    style_->polish(&list);
    QCOMPARE(list.findChildren<OverlayScrollBar*>().size(), 1);
    QCOMPARE(list.verticalScrollBarPolicy(), Qt::ScrollBarAsNeeded);
}

void TestInterfaceStyle::polish_again_drawnOnce()
{
    // Polished again with each style sheet (the theme, the font).
    QTreeView tree;
    style_->polish(&tree);
    style_->polish(&tree);
    QCOMPARE(tree.findChildren<OverlayScrollBar*>().size(), 2);
}

void TestInterfaceStyle::applyTheme_listPopupOpened_itsScrollBarDrawnOver()
{
    // A list's popup: Qt sets its policy as it is made and styled; drawn
    // over whatever Qt says, each time it opens (M30-05).
    ApplyTheme(ThemePreference::Dark);
    QComboBox list;
    for (int i = 0; i < 60; ++i) {
        list.addItem(QStringLiteral("item %1").arg(i));
    }
    list.show();
    QVERIFY(QTest::qWaitForWindowExposed(&list));
    for (int open = 0; open < 2; ++open) {
        list.showPopup();
        QTRY_VERIFY(list.view()->isVisible());
        QCOMPARE(list.view()->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
        QVERIFY(!list.view()->verticalScrollBar()->isVisible());
        QVERIFY(list.view()->findChild<OverlayScrollBar*>(
                    QStringLiteral("overlayVerticalScrollBar")) != nullptr);
        list.hidePopup();
        QTRY_VERIFY(!list.view()->isVisible());
    }
}

void TestInterfaceStyle::applyTheme_dialogShown_itsListsScrollBarsDrawnOver()
{
    // The program's style, under its style sheet: a dialog's list as it
    // shows (the settings', the bookmark manager's, M30-05).
    ApplyTheme(ThemePreference::Dark);
    QDialog dialog;
    auto* list = new QTreeWidget(&dialog);
    for (int i = 0; i < 100; ++i) {
        new QTreeWidgetItem(list, QStringList{QStringLiteral("item %1").arg(i)});
    }
    dialog.resize(300, 200);
    list->resize(300, 200);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QCOMPARE(list->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
    QVERIFY(!list->verticalScrollBar()->isVisible());
    auto* down = list->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar"));
    QVERIFY(down != nullptr);
    QTRY_VERIFY(down->isVisible());  // something to scroll
}

void TestInterfaceStyle::focusFrame_itemViewInTheLightTheme_aFrameOfTheAccent()
{
    // docs/milestones/M30-startup-history.md, M30-04: the current item of a
    // list or a tree where the keys are, in the light theme: a frame of the
    // accent, nothing inside. A tree's row tells it by the option.
    ApplyTheme(ThemePreference::Light);
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    const QColor accent = LightTheme().accent;
    const auto draw = [this](const QWidget* widget, const QObject* object) {
        QImage image(40, 20, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        QStyleOptionFocusRect option;
        option.rect = QRect(0, 0, 40, 20);
        option.state |= QStyle::State_KeyboardFocusChange | QStyle::State_HasFocus;
        option.styleObject = const_cast<QObject*>(object);
        style_->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &painter, widget);
        painter.end();
        return image;
    };
    QTreeView tree;
    for (const QImage& image : {draw(&tree, nullptr), draw(nullptr, &tree)}) {
        QCOMPARE(QColor(image.pixel(20, 0)), accent);
        QCOMPARE(QColor(image.pixel(0, 10)), accent);
        QCOMPARE(QColor(image.pixel(20, 19)), accent);
        QCOMPARE(QColor(image.pixel(20, 10)), QColor(Qt::white));
    }
    // Not a list's: as the style draws it.
    QPushButton button;
    QVERIFY(QColor(draw(&button, &button).pixel(20, 0)) != accent);
}

void TestInterfaceStyle::frame_viewFramedAsAField_aLineInTheFieldsBorderColour()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-02 (the owner's
    // R3): a view framed as a field (the settings' lists): a line a pixel
    // wide in the fields' border colour, nothing inside; Fusion's frame,
    // darker than the page, hardly showed on the dark theme's. Others as
    // Fusion draws them.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        const QColor border = CurrentTheme().input_border;
        const auto draw = [this](const QWidget* widget) {
            QImage image(40, 20, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter painter(&image);
            QStyleOptionFrame option;
            option.initFrom(widget);
            option.rect = QRect(0, 0, 40, 20);
            option.frameShape = QFrame::StyledPanel;
            option.lineWidth = 1;
            option.state |= QStyle::State_Sunken;
            style_->drawPrimitive(QStyle::PE_Frame, &option, &painter, widget);
            painter.end();
            return image;
        };
        QTreeView framed;
        InterfaceStyle::FrameAsAField(&framed);
        const QImage image = draw(&framed);
        QCOMPARE(QColor(image.pixel(20, 0)), border);
        QCOMPARE(QColor(image.pixel(0, 10)), border);
        QCOMPARE(QColor(image.pixel(39, 10)), border);
        QCOMPARE(QColor(image.pixel(20, 19)), border);
        QCOMPARE(QColor(image.pixel(20, 1)), QColor(Qt::white));
        QCOMPARE(QColor(image.pixel(20, 10)), QColor(Qt::white));
        QTreeView plain;
        QVERIFY(QColor(draw(&plain).pixel(20, 0)) != border);
    }
}

void TestInterfaceStyle::focusFrame_treeChoosingRows_wholeRowFramedInTheLightTheme()
{
    // docs/milestones/M30-startup-history.md, M30-10: a tree that chooses
    // whole rows (the bookmark manager's, the folder tree, the settings'
    // lists...), in the light theme: its row where the keys are framed
    // whole, as its selection is filled (Fusion framed only the current
    // item's text). In the dark theme as before. Not a tree that frames its
    // rows itself, nor one that chooses items.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    ApplyTheme(ThemePreference::Dark);
    QTreeWidget tree;
    tree.setColumnCount(2);
    tree.resize(300, 120);
    for (const QString& name : {QStringLiteral("一"), QStringLiteral("二")}) {
        new QTreeWidgetItem(&tree, {name, QStringLiteral("右")});
    }
    QTreeWidget own;
    InterfaceStyle::FrameRowsItself(&own);
    QTreeWidget items;
    items.setSelectionBehavior(QAbstractItemView::SelectItems);
    for (QTreeWidget* each : {&own, &items, &tree}) {
        each->show();
    }
    QVERIFY(!tree.allColumnsShowFocus());

    ApplyTheme(ThemePreference::Light);
    QVERIFY(tree.allColumnsShowFocus());
    QVERIFY(!own.allColumnsShowFocus());
    QVERIFY(!items.allColumnsShowFocus());
    QTreeWidget later;  // made in the light theme
    later.show();
    QVERIFY(later.allColumnsShowFocus());

    // The frame: from the row's left to its last column's right.
    tree.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&tree));
    tree.setFocus();
    QTRY_VERIFY(tree.hasFocus());
    tree.setCurrentItem(tree.topLevelItem(1));
    const QImage image = tree.viewport()->grab().toImage();
    const QRect row = tree.visualItemRect(tree.topLevelItem(1));
    const int right = tree.header()->length() - 1;
    const QColor accent = LightTheme().accent;
    QCOMPARE(QColor(image.pixel(0, row.center().y())), accent);
    QCOMPARE(QColor(image.pixel(right, row.center().y())), accent);
    QCOMPARE(QColor(image.pixel(right / 2, row.top())), accent);

    ApplyTheme(ThemePreference::Dark);
    QVERIFY(!tree.allColumnsShowFocus());
    QVERIFY(!later.allColumnsShowFocus());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestInterfaceStyle)
#include "test_InterfaceStyle.moc"
