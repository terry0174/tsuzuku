#pragma once

#include <optional>

#include <QColor>
#include <QPalette>
#include <QString>

#include "core/ThemePreference.h"

namespace tsuzuku {

// The colours of one theme. Each is named after the VS Code colour it comes
// from (the Dark Modern and Light Modern themes and the defaults they inherit;
// docs/milestones/M3.5-appearance.md, 色票). Translucent colours keep their
// alpha, as in VS Code: they are drawn over the background.
struct ThemeColors {
    bool dark = true;

    QColor chrome;          // titleBar.activeBackground: menu bar, toolbar, status bar
    QColor border;          // titleBar.border: lines between the areas
    QColor content;         // editor.background: thumbnails, messages, dialogs
    QColor text;            // foreground, icon.foreground
    QColor text_secondary;  // descriptionForeground
    QColor text_disabled;   // disabledForeground (translucent)
    QColor accent;          // focusBorder
    QColor link;            // textLink.foreground
    // The settings' categories (docs/milestones/M32.5-interface-structure.md,
    // M32.5-02, the owner's design): a sidebar a little apart from content,
    // lighter in the dark theme, darker in the light.
    QColor sidebar;

    QColor hover;    // toolbar.hoverBackground (translucent): toolbar buttons, menu bar
    QColor pressed;  // toolbar.activeBackground (translucent)

    QColor input_background;    // input.background
    QColor input_border;        // input.border
    QColor input_error_border;  // errorForeground: a field finding nothing (M29.5)
    QColor text_selection;      // editor.selectionBackground: selected text in fields
    // editor.findMatchHighlightBackground (translucent): the parts of the
    // names the folder tree's find matches (M29.5-03)
    QColor find_match;

    QColor list_hover;                    // list.hoverBackground
    QColor list_selection;                // list.activeSelectionBackground
    QColor list_selection_text;           // list.activeSelectionForeground
    QColor list_inactive_selection;       // list.inactiveSelectionBackground
    QColor list_inactive_selection_text;  // (the foreground)
    // Not from VS Code: the 1-pixel frame around thumbnails, so that white
    // pages stand apart from a white background.
    QColor thumbnail_border;

    QColor menu_background;      // menu.background
    QColor menu_border;          // menu.border
    QColor menu_separator;       // menu.separatorBackground
    QColor menu_selection;       // menu.selectionBackground
    QColor menu_selection_text;  // menu.selectionForeground

    QColor scrollbar;          // scrollbarSlider.background (translucent)
    QColor scrollbar_hover;    // scrollbarSlider.hoverBackground (translucent)
    QColor scrollbar_pressed;  // scrollbarSlider.activeBackground (translucent)

    QColor tooltip_background;  // editorHoverWidget.background
    QColor tooltip_border;      // editorHoverWidget.border

    QColor button;                  // button.background
    QColor button_hover;            // button.hoverBackground
    QColor button_text;             // button.foreground
    QColor button_border;           // button.border (translucent)
    QColor button_secondary;        // button.secondaryBackground (may be transparent)
    QColor button_secondary_hover;  // button.secondaryHoverBackground
    QColor button_secondary_text;   // button.secondaryForeground

    // Not from VS Code (docs/milestones/M30-startup-history.md, M30-04): in
    // the light theme the deep blue softened where it covers much. The
    // primary button (a dialog's default, the welcome screen's Open Folder)
    // and a button that stays pressed: light blue, its text dark blue; in
    // the dark theme the button's.
    QColor primary_button;
    QColor primary_button_hover;
    QColor primary_button_text;
    QColor primary_button_border;
    // A menu's item under the mouse: light gray, the text's colour; in the
    // dark theme the menu selection's.
    QColor menu_hover;
    QColor menu_hover_text;
    // The thumbnails' mark of a book read to the end, under its white check
    // (docs/milestones/M30-startup-history.md, M30-18): green.
    QColor finished_mark;
};

// Dark Modern and Light Modern.
const ThemeColors& DarkTheme();
const ThemeColors& LightTheme();

// Whether the interface is dark: System follows the operating system, and is
// dark when the system does not say (some Linux desktops).
bool IsDarkTheme(ThemePreference preference, Qt::ColorScheme system_scheme);

// The opaque colour a translucent colour gives when drawn over background.
QColor BlendOver(const QColor& color, const QColor& background);

// The palette for what the style draws from the palette: dialogs, messages,
// text selection, focus frames. The highlight is the accent colour; the
// thumbnail cells use the list colours themselves.
QPalette MakePalette(const ThemeColors& colors);

// The colours of the preview and reading modes' pages (viewer.background,
// docs/milestones/M27-display-and-switching.md, 設計重點 2).
struct PageColors {
    QColor background;  // beside and under the pages, through their translucent parts
    QColor text;        // on it: why a page failed, the reading mode's end
    QColor block;       // the reading mode's pages being loaded or that failed
    // The double page's blank page (M30-16): white on a dark background,
    // black on a light one (M30-19).
    QColor blank;
};

// The pages' colours on background; the theme's (palette's Base, Text and
// AlternateBase) without one. On a colour, the text of the theme as dark
// or light as the colour is not (the one white or black is clearer on), or
// white or black where that is not clear enough (WCAG AA, 4.5:1); the
// blocks as far from the colour as the themes' chrome is from their
// content, lighter on a dark colour and darker on a light one.
PageColors ColorsOfPages(const std::optional<QColor>& background, const QPalette& palette);

// The WCAG 2.x contrast ratio between two opaque colours: 1 (none) to 21,
// the same either way round.
double ContrastRatio(const QColor& a, const QColor& b);

// The application style sheet: the VS Code look of the menus, toolbar,
// fields, status bar, scroll bars, tooltips and buttons. Colours and spacing
// only, so that ui.font_size still applies.
QString MakeStyleSheet(const ThemeColors& colors);

}  // namespace tsuzuku
