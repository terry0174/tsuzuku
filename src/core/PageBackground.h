#pragma once

#include <optional>

#include <QColor>

namespace tsuzuku {

// The colour beside and under the pages of the preview and reading modes,
// and through their translucent parts (viewer.background; docs/milestones/
// M27-display-and-switching.md, 設計重點 2): the theme's (the default),
// black, white, gray, or a colour of the user's.
struct PageBackground {
    enum class Kind { Theme, Black, White, Gray, Custom };

    Kind kind = Kind::Theme;
    // Custom's colour; the others have none. Initialized here so that
    // PageBackground{.kind = ...} may leave it out: GCC warns of a member
    // without an initializer of its own (-Wmissing-field-initializers).
    QColor custom{};

    // The colour, opaque: black #000000, white #FFFFFF, gray #808080, or
    // custom's. None for the theme's (or a custom colour that is not valid):
    // the panels' palette has it.
    std::optional<QColor> GetColor() const;

    // A colour of its own only counts for Custom.
    friend bool operator==(const PageBackground& a, const PageBackground& b)
    {
        return a.kind == b.kind && (a.kind != Kind::Custom || a.custom == b.custom);
    }
};

}  // namespace tsuzuku
