#include "ui/Theme.h"

#include <cmath>

namespace tsuzuku {

namespace {

// #RRGGBB or #RRGGBBAA, as VS Code writes them.
QColor Hex(QRgb rgb, int alpha = 0xFF)
{
    QColor color(rgb);
    color.setAlpha(alpha);
    return color;
}

}  // namespace

const ThemeColors& DarkTheme()
{
    static const ThemeColors colors = [] {
        ThemeColors c;
        c.dark = true;
        c.chrome = Hex(0x181818);
        c.border = Hex(0x2B2B2B);
        c.content = Hex(0x1F1F1F);
        c.text = Hex(0xCCCCCC);
        c.text_secondary = Hex(0x9D9D9D);
        c.text_disabled = Hex(0xCCCCCC, 0x80);
        c.accent = Hex(0x0078D4);
        c.link = Hex(0x4DAAFC);
        c.hover = Hex(0x5A5D5E, 0x50);
        c.pressed = Hex(0x636769, 0x50);  // the hover colour lightened by 10%
        c.input_background = Hex(0x313131);
        c.input_border = Hex(0x3C3C3C);
        c.text_selection = Hex(0x264F78);
        c.list_hover = Hex(0x2A2D2E);
        c.list_selection = Hex(0x04395E);
        c.list_selection_text = Hex(0xFFFFFF);
        c.list_inactive_selection = Hex(0x37373D);
        c.list_inactive_selection_text = c.text;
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
        c.button_secondary = Hex(0x000000, 0x00);
        c.button_secondary_hover = Hex(0x2B2B2B);
        c.button_secondary_text = Hex(0xCCCCCC);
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
        c.text_selection = Hex(0xADD6FF);
        c.list_hover = Hex(0xF2F2F2);
        c.list_selection = Hex(0xE8E8E8);
        c.list_selection_text = Hex(0x000000);
        c.list_inactive_selection = Hex(0xE4E6F1);
        c.list_inactive_selection_text = c.text;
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

}  // namespace tsuzuku
