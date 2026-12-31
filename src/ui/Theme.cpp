#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tsuzuku {

namespace {

// #RRGGBB or #RRGGBBAA, as VS Code writes them.
QColor Hex(QRgb rgb, int alpha = 0xFF)
{
    QColor color(rgb);
    color.setAlpha(alpha);
    return color;
}

// Text clear enough on its background: WCAG AA for normal text.
constexpr double kClearContrast = 4.5;
// How far the reading mode's blocks are from the pages' background, in each
// channel: as far as the themes' chrome is from their content.
constexpr int kBlockStep = 7;

// Relative luminance of an opaque sRGB colour (WCAG 2.x).
double Luminance(const QColor& color)
{
    const auto linear = [](double channel) {
        return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
           0.0722 * linear(color.blueF());
}

}  // namespace

double ContrastRatio(const QColor& a, const QColor& b)
{
    const double la = Luminance(a);
    const double lb = Luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

const ThemeColors& DarkTheme()
{
    static const ThemeColors colors = [] {
        ThemeColors c;
        c.dark = true;
        c.chrome = Hex(0x181818);
        c.border = Hex(0x2B2B2B);
        c.content = Hex(0x1F1F1F);
        c.sidebar = Hex(0x292929);
        c.text = Hex(0xCCCCCC);
        c.text_secondary = Hex(0x9D9D9D);
        c.text_disabled = Hex(0xCCCCCC, 0x80);
        c.accent = Hex(0x0078D4);
        c.link = Hex(0x4DAAFC);
        c.hover = Hex(0x5A5D5E, 0x50);
        c.pressed = Hex(0x636769, 0x50);  // the hover colour lightened by 10%
        c.input_background = Hex(0x313131);
        c.input_border = Hex(0x3C3C3C);
        c.input_error_border = Hex(0xF14C4C);
        c.text_selection = Hex(0x264F78);
        c.find_match = Hex(0xEA5C00, 0x55);
        c.list_hover = Hex(0x2A2D2E);
        c.list_selection = Hex(0x04395E);
        c.list_selection_text = Hex(0xFFFFFF);
        c.list_inactive_selection = Hex(0x37373D);
        c.list_inactive_selection_text = c.text;
        c.thumbnail_border = Hex(0x454545);  // as the menu and tooltip borders
        c.menu_background = Hex(0x1F1F1F);
        c.menu_border = Hex(0x454545);
        c.menu_separator = Hex(0x454545);
        c.menu_selection = Hex(0x0078D4);
        c.menu_selection_text = Hex(0xFFFFFF);
        c.scrollbar = Hex(0x797979, 0x66);
        c.scrollbar_hover = Hex(0x646464, 0xB3);
        c.scrollbar_pressed = Hex(0xBFBFBF, 0x66);
        c.tooltip_background = Hex(0x202020);
        c.tooltip_border = Hex(0x454545);
        c.button = Hex(0x0078D4);
        c.button_hover = Hex(0x026EC1);
        c.button_text = Hex(0xFFFFFF);
        c.button_border = Hex(0xFFFFFF, 0x1A);
        // Filled as the fields are, lighter where the mouse is (docs/milestones/
        // M32.5-interface-structure.md, M32.5-04): VS Code's are transparent,
        // framed in 10% white, which on the settings dialog's darker band all
        // but hid Close.
        c.button_secondary = c.input_background;
        c.button_secondary_hover = c.input_border;
        c.button_secondary_text = Hex(0xCCCCCC);
        c.primary_button = c.button;
        c.primary_button_hover = c.button_hover;
        c.primary_button_text = c.button_text;
        c.primary_button_border = c.button_border;
        c.menu_hover = c.menu_selection;
        c.menu_hover_text = c.menu_selection_text;
        c.finished_mark = Hex(0x2EA043);
        return c;
    }();
    return colors;
}

const ThemeColors& LightTheme()
{
    static const ThemeColors colors = [] {
        ThemeColors c;
        c.dark = false;
        c.chrome = Hex(0xF8F8F8);
        c.border = Hex(0xE5E5E5);
        c.content = Hex(0xFFFFFF);
        c.sidebar = Hex(0xF3F3F3);
        c.text = Hex(0x3B3B3B);
        // Light Modern uses the normal text colour; this is its inactive tab
        // text, so that secondary text stands apart.
        c.text_secondary = Hex(0x616161);
        c.text_disabled = Hex(0x616161, 0x80);
        c.accent = Hex(0x005FB8);
        c.link = Hex(0x005FB8);
        c.hover = Hex(0xB8B8B8, 0x50);
        c.pressed = Hex(0xA6A6A6, 0x50);  // the hover colour darkened by 10%
        c.input_background = Hex(0xFFFFFF);
        c.input_border = Hex(0xCECECE);
        c.input_error_border = Hex(0xE51400);
        c.text_selection = Hex(0xADD6FF);
        c.find_match = Hex(0xEA5C00, 0x55);
        c.list_hover = Hex(0xF2F2F2);
        c.list_selection = Hex(0xE8E8E8);
        c.list_selection_text = Hex(0x000000);
        c.list_inactive_selection = Hex(0xE4E6F1);
        c.list_inactive_selection_text = c.text;
        c.thumbnail_border = Hex(0xE5E5E5);  // as the borders between the areas
        c.menu_background = Hex(0xFFFFFF);
        c.menu_border = Hex(0xCECECE);
        c.menu_separator = Hex(0xD8D8D8);  // 20% of the text colour over white
        c.menu_selection = Hex(0x005FB8);
        c.menu_selection_text = Hex(0xFFFFFF);
        c.scrollbar = Hex(0x646464, 0x66);
        c.scrollbar_hover = Hex(0x646464, 0xB3);
        c.scrollbar_pressed = Hex(0x000000, 0x99);
        c.tooltip_background = Hex(0xF8F8F8);
        c.tooltip_border = Hex(0xC8C8C8);
        c.button = Hex(0x005FB8);
        c.button_hover = Hex(0x0258A8);
        c.button_text = Hex(0xFFFFFF);
        c.button_border = Hex(0x000000, 0x1A);
        c.button_secondary = Hex(0xE5E5E5);
        c.button_secondary_hover = Hex(0xCCCCCC);
        c.button_secondary_text = Hex(0x3B3B3B);
        // The mock-ups chosen (M30-04, 甲 + 乙).
        c.primary_button = Hex(0xDCEAF8);
        c.primary_button_hover = Hex(0xCBE0F5);
        c.primary_button_text = Hex(0x004C99);
        c.primary_button_border = Hex(0x9DC3EA);
        c.menu_hover = c.list_selection;
        c.menu_hover_text = c.text;
        c.finished_mark = Hex(0x1F883D);
        return c;
    }();
    return colors;
}

bool IsDarkTheme(ThemePreference preference, Qt::ColorScheme system_scheme)
{
    switch (preference) {
        case ThemePreference::Dark:
            return true;
        case ThemePreference::Light:
            return false;
        case ThemePreference::System:
            break;
    }
    return system_scheme != Qt::ColorScheme::Light;
}

QColor BlendOver(const QColor& color, const QColor& background)
{
    const double alpha = color.alphaF();
    const auto mix = [alpha](int top, int bottom) {
        return static_cast<int>(std::lround(top * alpha + bottom * (1.0 - alpha)));
    };
    return QColor(mix(color.red(), background.red()), mix(color.green(), background.green()),
                  mix(color.blue(), background.blue()));
}

QPalette MakePalette(const ThemeColors& colors)
{
    QPalette palette;
    const auto set = [&palette](QPalette::ColorRole role, const QColor& color) {
        palette.setColor(QPalette::All, role, color);
    };
    set(QPalette::Window, colors.content);
    set(QPalette::WindowText, colors.text);
    set(QPalette::Base, colors.content);
    set(QPalette::AlternateBase, colors.chrome);
    set(QPalette::Text, colors.text);
    set(QPalette::PlaceholderText, colors.text_secondary);
    set(QPalette::Button, colors.input_background);
    set(QPalette::ButtonText, colors.text);
    set(QPalette::BrightText, colors.dark ? Qt::white : Qt::black);
    set(QPalette::Highlight, colors.accent);
    set(QPalette::HighlightedText, colors.menu_selection_text);
    set(QPalette::Accent, colors.accent);
    set(QPalette::Link, colors.link);
    set(QPalette::LinkVisited, colors.link);
    set(QPalette::ToolTipBase, colors.tooltip_background);
    set(QPalette::ToolTipText, colors.text);
    // The shades the style draws frames and separators with.
    set(QPalette::Light, colors.input_border);
    set(QPalette::Midlight, colors.border);
    set(QPalette::Mid, colors.border);
    set(QPalette::Dark, colors.chrome);
    set(QPalette::Shadow, colors.dark ? Qt::black : colors.input_border);

    const QColor disabled = BlendOver(colors.text_disabled, colors.content);
    for (const QPalette::ColorRole role :
         {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::PlaceholderText}) {
        palette.setColor(QPalette::Disabled, role, disabled);
    }
    return palette;
}

PageColors ColorsOfPages(const std::optional<QColor>& background, const QPalette& palette)
{
    const QColor white(0xFF, 0xFF, 0xFF);
    const QColor black(0x00, 0x00, 0x00);
    // The blank page (docs/milestones/M30-startup-history.md, M30-16): seen
    // as a page, as the pages beside it rather than subdued (M30-19): white on
    // a dark background, black on a light one.
    const auto blank_on = [&white, &black](const QColor& color) {
        return ContrastRatio(white, color) >= ContrastRatio(black, color) ? white : black;
    };
    if (!background) {
        const QColor base = palette.color(QPalette::Base);
        return {base, palette.color(QPalette::Text), palette.color(QPalette::AlternateBase),
                blank_on(base)};
    }
    const QColor& color = *background;
    const bool dark = ContrastRatio(white, color) >= ContrastRatio(black, color);
    const QColor& theirs = dark ? DarkTheme().text : LightTheme().text;
    const QColor text =
        ContrastRatio(theirs, color) >= kClearContrast ? theirs : (dark ? white : black);
    const int step = dark ? kBlockStep : -kBlockStep;
    const auto beside = [step](int channel) {
        return std::clamp(channel + step, 0, 0xFF);
    };
    return {color, text, QColor(beside(color.red()), beside(color.green()), beside(color.blue())),
            blank_on(color)};
}

QString MakeStyleSheet(const ThemeColors& colors)
{
    // Colours and spacing only: no fonts (ui.font_size applies) and no fixed
    // heights (the bars grow with the font). The radii are VS Code's.
    QString sheet = QStringLiteral(R"(
QMenuBar {
    background: {chrome};
    color: {text};
    padding: 2px 4px;
}
QMenuBar::item {
    background: transparent;
    padding: 3px 8px;
    border-radius: 4px;
}
QMenuBar::item:selected {
    background: {hover};
}
QMenuBar::item:pressed {
    background: {pressed};
}

QMenu {
    background: {menu_background};
    color: {text};
    border: 1px solid {menu_border};
    padding: 4px 0px;
}
/* How to add a bookmark, on the empty bookmarks bar (M18). */
QLabel#bookmarkHint {
    color: {text_secondary};
}
/* The bubble of a bookmark (M18): a popup over the view, as a menu. */
QFrame#bookmarkBubble {
    background: {menu_background};
    border: 1px solid {menu_border};
}
/* MenuSection (M27) puts its titles where these leave the text. */
QMenu::item {
    background: transparent;
    padding: 4px 20px 4px 28px;
}
QMenu::indicator {
    width: 14px;
    height: 14px;
    left: 14px;
}
QMenu::item:selected {
    background: {menu_hover};
    color: {menu_hover_text};
}
QMenu::item:disabled {
    color: {menu_disabled};
}
QMenu::separator {
    height: 1px;
    background: {menu_separator};
    margin: 4px 0px;
}
/* A combo box's list, as a menu (M18-04: the bubble's folders): Fusion's
   separator is all but unseen in the dark theme. */
QComboBox::separator {
    height: 1px;
    background: {menu_separator};
    margin: 4px 0px;
}

QToolBar {
    background: {chrome};
    border: none;
    border-bottom: 1px solid {border};
    padding: 3px 6px;
    spacing: 2px;
}
QToolBar::separator {
    background: {border};
    width: 1px;
    margin: 6px 6px;
}
QToolButton {
    background: transparent;
    border: none;
    border-radius: 5px;
    padding: 4px;
}
QToolButton:hover {
    background: {hover};
}
QToolButton:pressed, QToolButton:checked {
    background: {pressed};
}
QToolButton:disabled {
    background: transparent;
}
QToolButton[popupMode="2"] {
    padding-right: 16px;
}
QToolButton[popupMode="2"]::menu-indicator {
    subcontrol-origin: padding;
    subcontrol-position: center right;
    right: 4px;
}

QLineEdit, QPlainTextEdit, QTextEdit {
    background: {input_background};
    color: {text};
    border: 1px solid {input_border};
    border-radius: 2px;
    selection-background-color: {text_selection};
    selection-color: {text};
}
QLineEdit {
    padding: 3px 6px;
}
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus {
    border-color: {accent};
}
/* A field finding nothing (the folder tree's find bar, docs/milestones/
   M29.5-tree-jump-redo.md, 設計重點 2.5), focused or not. */
QLineEdit[noMatch="true"], QLineEdit[noMatch="true"]:focus {
    border-color: {input_error_border};
}
/* How many folders the tree's find bar matches, in its field (M29.5-03),
   under it on two rows (M31.5). */
QLabel#treeFindCount, QLabel#treeFindCountUnder {
    color: {text_secondary};
    background: transparent;
}

QStatusBar {
    background: {chrome};
    color: {text};
    border-top: 1px solid {border};
}
QStatusBar::item {
    border: none;
}
QStatusBar QLabel {
    padding: 0px 4px;
}
QStatusBar QToolButton {
    padding: 0px;
    border-radius: 0px;
}
QWidget#pageSliderBar {
    background: {chrome};
    border-top: 1px solid {border};
}
/* The left bar's icon bar (docs/milestones/M28.5-left-bar.md, 設計重點
   1.4): the toolbar's colour, a divider between it and the content. */
QWidget#iconBar {
    background: {chrome};
    border: none;
    border-right: 1px solid {border};
}
/* Its panels (設計重點 3.6): likewise, beside the content or over it. */
QWidget#leftPanel {
    background: {chrome};
    border: none;
    border-right: 1px solid {border};
}
/* The folder tree in its panel: the panel's colour. */
QTreeView#folderTree {
    background: {chrome};
    border: none;
}

QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 0px;
}
QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 0px;
}
QScrollBar::handle {
    background: {scrollbar};
}
QScrollBar::handle:vertical {
    min-height: 24px;
}
QScrollBar::handle:horizontal {
    min-width: 24px;
}
QScrollBar::handle:hover {
    background: {scrollbar_hover};
}
QScrollBar::handle:pressed {
    background: {scrollbar_pressed};
}
QScrollBar::add-line, QScrollBar::sub-line {
    width: 0px;
    height: 0px;
    border: none;
    background: none;
}
QScrollBar::add-page, QScrollBar::sub-page {
    background: none;
}
QAbstractScrollArea::corner {
    background: transparent;
}

QToolTip {
    background: {tooltip_background};
    color: {text};
    border: 1px solid {tooltip_border};
    padding: 3px 6px;
}

QPushButton {
    background: {button_secondary};
    color: {button_secondary_text};
    border: 1px solid {button_border};
    border-radius: 2px;
    padding: 4px 14px;
}
QPushButton:hover {
    background: {button_secondary_hover};
}
QPushButton:default {
    background: {primary_button};
    color: {primary_button_text};
    border-color: {primary_button_border};
}
QPushButton:default:hover {
    background: {primary_button_hover};
}
/* A button that stays pressed (M26.5: the shortcuts' Show All), as a toggle
   button of Windows. */
QPushButton:checked {
    background: {primary_button};
    color: {primary_button_text};
    border-color: {primary_button_border};
}
QPushButton:checked:hover {
    background: {primary_button_hover};
}
QPushButton:focus {
    border-color: {accent};
}
QPushButton:disabled {
    color: {disabled};
}
/* The welcome screen (M30): what is said beside, in the secondary colour;
   the links as links (after the buttons' rules: not their background on
   hover), framed with the focus; the line under its title. */
QLabel[welcomeNote="true"] {
    color: {text_secondary};
}
/* The notes of the settings and the memory page's captions (R3-U04,
   M31.5): the secondary colour, readable on the page; greyed with their
   row when it is disabled. */
QLabel[settingNote="true"] {
    color: {text_secondary};
}
QLabel[settingNote="true"]:disabled {
    color: {disabled};
}
QPushButton[welcomeLink="true"] {
    background: transparent;
    color: {link};
    border: 1px solid transparent;
    padding: 1px 3px;
}
QPushButton[welcomeLink="true"]:hover {
    background: transparent;
    text-decoration: underline;
}
QPushButton[welcomeLink="true"]:focus {
    border-color: {accent};
}
QFrame#welcomeLine {
    color: {border};
}

QLabel#detailLabel {
    color: {text_secondary};
}
)");
    // The light theme: the lists' and the folder tree's selection light gray
    // with dark text, as the thumbnails' (its frame where the keys are:
    // InterfaceStyle; M30-04). The sliders the accent, as in the dark theme
    // (M30-12).
    if (!colors.dark) {
        sheet += QStringLiteral(R"(
QAbstractItemView {
    selection-background-color: {list_inactive_selection};
    selection-color: {list_inactive_selection_text};
}
QAbstractItemView:active {
    selection-background-color: {list_selection};
    selection-color: {list_selection_text};
}
)");
    }
    const std::pair<const char*, QColor> values[] = {
        {"chrome", colors.chrome},
        {"border", colors.border},
        {"text", colors.text},
        {"text_secondary", colors.text_secondary},
        {"disabled", BlendOver(colors.text_disabled, colors.content)},
        {"menu_disabled", BlendOver(colors.text_disabled, colors.menu_background)},
        {"accent", colors.accent},
        {"link", colors.link},
        {"hover", colors.hover},
        {"pressed", colors.pressed},
        {"input_background", colors.input_background},
        {"input_border", colors.input_border},
        {"input_error_border", colors.input_error_border},
        {"text_selection", colors.text_selection},
        {"menu_background", colors.menu_background},
        {"menu_border", colors.menu_border},
        {"menu_separator", colors.menu_separator},
        {"menu_selection", colors.menu_selection},
        {"menu_selection_text", colors.menu_selection_text},
        {"scrollbar", colors.scrollbar},
        {"scrollbar_hover", colors.scrollbar_hover},
        {"scrollbar_pressed", colors.scrollbar_pressed},
        {"tooltip_background", colors.tooltip_background},
        {"tooltip_border", colors.tooltip_border},
        {"button", colors.button},
        {"button_hover", colors.button_hover},
        {"button_text", colors.button_text},
        {"button_border", colors.button_border},
        {"button_secondary", colors.button_secondary},
        {"button_secondary_hover", colors.button_secondary_hover},
        {"button_secondary_text", colors.button_secondary_text},
        {"primary_button", colors.primary_button},
        {"primary_button_hover", colors.primary_button_hover},
        {"primary_button_text", colors.primary_button_text},
        {"primary_button_border", colors.primary_button_border},
        {"menu_hover", colors.menu_hover},
        {"menu_hover_text", colors.menu_hover_text},
        {"list_selection", colors.list_selection},
        {"list_selection_text", colors.list_selection_text},
        {"list_inactive_selection", colors.list_inactive_selection},
        {"list_inactive_selection_text", colors.list_inactive_selection_text},
    };
    for (const auto& [name, color] : values) {
        // #RRGGBB, or #AARRGGBB for the translucent ones.
        const QString value = color.name(color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb);
        sheet.replace(QStringLiteral("{%1}").arg(QLatin1String(name)), value);
    }
    return sheet;
}

}  // namespace tsuzuku
