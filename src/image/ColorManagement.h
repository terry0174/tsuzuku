#pragma once

#include <QByteArray>
#include <QColorSpace>
#include <QImage>
#include <QString>

namespace tsuzuku {

// A decoded image in sRGB (docs/milestones/M4-image-decoding.md, 色彩管理).
struct ColorConversion {
    QImage image;            // sRGB; Format_RGB32 or Format_ARGB32_Premultiplied
    QString description;     // the colour space of the file, e.g. "sRGB" or "Display P3"
    bool converted = false;  // whether the pixels were converted
    QString warning;         // set when a colour space was given but could not be used
};

// Converts image to sRGB from the colour space of the file: its ICC profile,
// or else the colour space its format declares (AVIF's CICP codes; invalid if
// none). Without either, the image is taken as sRGB. A Format_CMYK8888 image
// is converted with a CMYK profile, or else with the simple formula. A profile
// Qt cannot use leaves the pixels as they are, with a warning. Give the image
// away (std::move) when it is no longer needed: an image that needs no
// conversion is then returned without copying its pixels.
ColorConversion ConvertToSrgb(QImage image, const QByteArray& icc_profile,
                              const QColorSpace& declared);

// The colour space of a file, as ConvertToSrgb() takes it: its ICC profile
// parsed, or else what its format declares; invalid with neither.
struct SourceColorSpace {
    QColorSpace space;
    bool has_profile = false;  // a profile was given, usable or not
    QString warning;           // set when the profile cannot be used
};
SourceColorSpace ResolveColorSpace(const QByteArray& icc_profile, const QColorSpace& declared);
// As ConvertToSrgb() above, from the colour space resolved already: the
// frames of an animation share their file's, parsed once
// (docs/milestones/M17-rar-7z.md, M12-R5). Qt keeps what it builds to convert
// in the QColorSpace, for the next frame too.
ColorConversion ConvertToSrgb(QImage image, const SourceColorSpace& source);

}  // namespace tsuzuku
