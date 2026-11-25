#include "image/ColorManagement.h"

#include <utility>

namespace tsuzuku {

namespace {

// A name for the user: the profile's own description, or the primaries.
QString Describe(const QColorSpace& space)
{
    if (!space.description().isEmpty()) {
        return space.description();
    }
    switch (space.primaries()) {
        case QColorSpace::Primaries::SRgb:
            return QStringLiteral("sRGB primaries");
        case QColorSpace::Primaries::AdobeRgb:
            return QStringLiteral("Adobe RGB");
        case QColorSpace::Primaries::DciP3D65:
            return QStringLiteral("Display P3");
        case QColorSpace::Primaries::ProPhotoRgb:
            return QStringLiteral("ProPhoto RGB");
        case QColorSpace::Primaries::Bt2020:
            return QStringLiteral("BT.2020");
        case QColorSpace::Primaries::Custom:
            break;
    }
    return QStringLiteral("ICC profile");
}

// The 8-bit format the rest of the program uses. The images are passed on
// (moved), so that tagging them later does not copy their pixels.
QImage ToDisplayFormat(QImage image)
{
    if (image.format() == QImage::Format_RGB32 ||
        image.format() == QImage::Format_ARGB32_Premultiplied) {
        return image;
    }
    return image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied
                                                         : QImage::Format_RGB32);
}

ColorConversion Unconverted(QImage image, const QString& description, const QString& warning)
{
    ColorConversion result{ToDisplayFormat(std::move(image)), description, false, warning};
    result.image.setColorSpace(QColorSpace::SRgb);
    return result;
}

}  // namespace

ColorConversion ConvertToSrgb(QImage image, const QByteArray& icc_profile,
                              const QColorSpace& declared)
{
    return ConvertToSrgb(std::move(image), ResolveColorSpace(icc_profile, declared));
}

SourceColorSpace ResolveColorSpace(const QByteArray& icc_profile, const QColorSpace& declared)
{
    SourceColorSpace source;
    source.has_profile = !icc_profile.isEmpty();
    if (source.has_profile) {
        source.space = QColorSpace::fromIccProfile(icc_profile);
        if (!source.space.isValid()) {
            source.warning =
                QStringLiteral("the ICC profile cannot be used; colours not converted");
        }
    }
    if (!source.space.isValid() && declared.isValid()) {
        source.space = declared;
    }
    return source;
}

ColorConversion ConvertToSrgb(QImage image, const SourceColorSpace& resolved)
{
    const QColorSpace& source = resolved.space;
    const QString& warning = resolved.warning;
    const bool cmyk = image.format() == QImage::Format_CMYK8888;
    if (!source.isValid()) {
        // CMYK without a profile: Qt's conversion uses the simple formula.
        return Unconverted(std::move(image),
                           resolved.has_profile ? QStringLiteral("unsupported ICC profile")
                                                : QStringLiteral("sRGB"),
                           warning);
    }
    const QString description = Describe(source);
    if (source == QColorSpace(QColorSpace::SRgb) && !cmyk) {
        return Unconverted(std::move(image), QStringLiteral("sRGB"), warning);
    }

    // The image is tagged with its colour space in place; if the conversion
    // fails, Unconverted() tags it as sRGB again.
    QImage converted;
    switch (source.colorModel()) {
        case QColorSpace::ColorModel::Cmyk:
            if (cmyk) {
                image.setColorSpace(source);
                converted = image.convertedToColorSpace(QColorSpace::SRgb, QImage::Format_RGB32);
            }
            break;
        case QColorSpace::ColorModel::Gray: {
            // Decoders give grey images as RGB; a grey profile needs grey
            // pixels, which have no alpha: it goes around the conversion.
            const bool alpha = image.hasAlphaChannel();
            const QImage straight = alpha ? image.convertToFormat(QImage::Format_ARGB32) : image;
            QImage gray = straight.convertToFormat(QImage::Format_Grayscale8);
            gray.setColorSpace(source);
            converted = gray.convertedToColorSpace(QColorSpace::SRgb, QImage::Format_RGB32);
            if (alpha && !converted.isNull()) {
                converted.setAlphaChannel(straight.convertToFormat(QImage::Format_Alpha8));
            }
            break;
        }
        case QColorSpace::ColorModel::Rgb:
            if (!cmyk) {
                image = ToDisplayFormat(std::move(image));
                image.setColorSpace(source);
                converted = image.convertedToColorSpace(QColorSpace::SRgb);
            }
            break;
        case QColorSpace::ColorModel::Undefined:
            break;
    }
    if (converted.isNull()) {
        return Unconverted(std::move(image), description,
                           QStringLiteral("the colour space %1 does not fit the image; colours "
                                          "not converted")
                               .arg(description));
    }
    return ColorConversion{ToDisplayFormat(std::move(converted)), description, true, warning};
}

}  // namespace tsuzuku
