#pragma once

#include <QColor>
#include <QImage>

#include <array>

namespace tsuzuku::test_images {

// The test pattern (docs/milestones/M4-image-decoding.md, 測試圖片集): 64 x 48
// pixels in four quadrants of different colours. The eight orientations move
// the four colours to eight different arrangements (and swap width and height
// for half of them), so a wrong orientation always shows; the colours are
// saturated, so a missing colour conversion shows too. They stay away from 0
// and 255, where lossy formats clip.
enum class PatternKind {
    Rgb,     // four colours
    Rgba,    // the same colours, with alpha 255, 192, 128 and 64
    Gray,    // four levels of grey
    Cutout,  // the same colours, the bottom right fully transparent (one transparent colour: GIF)
};

constexpr int kPatternWidth = 64;
constexpr int kPatternHeight = 48;

// The quadrant colours: top left, top right, bottom left, bottom right.
std::array<QColor, 4> QuadrantColors(PatternKind kind);

// The pattern as an sRGB image: Format_RGB32 or Format_ARGB32 (Rgba, Cutout),
// tagged as sRGB; or Format_Grayscale8, without a colour space.
QImage MakePattern(PatternKind kind);

// A square of size in one colour (with its alpha), with a transparent square
// of hole in its middle (none when 0): a frame of the animations (M12).
// Format_ARGB32.
QImage MakeSquare(int size, const QColor& color, int hole = 0);

}  // namespace tsuzuku::test_images
