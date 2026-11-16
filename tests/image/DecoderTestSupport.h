#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

#include <optional>

#include "ImageCompare.h"
#include "TestImages.h"
#include "image/ColorManagement.h"
#include "image/ImageDecoder.h"
#include "image/Orientation.h"

namespace tsuzuku {

// What ImageLoader does after decoding: colours to sRGB, then upright.
inline QImage Finish(const DecodedImage& decoded)
{
    const QImage srgb =
        decoded.srgb
            ? decoded.image
            : ConvertToSrgb(decoded.image, decoded.icc_profile, decoded.declared_color_space).image;
    return ApplyOrientation(srgb, decoded.orientation);
}

// The LoadError reasons by their names in manifest.json.
inline std::optional<LoadError::Reason> ReasonFromName(const QString& name)
{
    if (name == QLatin1String("corrupt")) {
        return LoadError::Reason::Corrupt;
    }
    if (name == QLatin1String("too_large")) {
        return LoadError::Reason::TooLarge;
    }
    if (name == QLatin1String("unsupported_format")) {
        return LoadError::Reason::UnsupportedFormat;
    }
    if (name == QLatin1String("unknown_format")) {
        return LoadError::Reason::UnknownFormat;
    }
    if (name == QLatin1String("read_failed")) {
        return LoadError::Reason::ReadFailed;
    }
    return std::nullopt;
}

// The tolerances of manifest.json's comparisons. "lossy": the quadrant
// colours of an image saved at quality 90 stay within a few levels; colour
// conversion and chroma subsampling add a little.
constexpr int kExactTolerance = 2;
constexpr int kLossyQuadrantTolerance = 12;
constexpr double kLossyMeanTolerance = 6.0;

// Whether a failure is the one the manifest expects.
inline bool FailureMatches(const TestImage& test, LoadError::Reason reason,
                           const QString& error_message, QString* message)
{
    if (test.error.isEmpty()) {
        *message = QStringLiteral("failed: %1").arg(error_message);
        return false;
    }
    if (ReasonFromName(test.error) != reason) {
        *message = QStringLiteral("failed with the wrong reason: %1").arg(error_message);
        return false;
    }
    return true;
}

// Whether a final image (upright, sRGB) and its warnings are what the
// manifest expects.
inline bool ResultMatches(const TestImage& test, const QImage& result,
                          const QStringList& warning_list, QString* message)
{
    if (!test.error.isEmpty()) {
        *message = QStringLiteral("decoded, but the manifest expects %1").arg(test.error);
        return false;
    }
    const QString warnings = warning_list.join(QLatin1Char(' '));
    if (!test.warning.isEmpty() && !warnings.contains(test.warning, Qt::CaseInsensitive)) {
        *message = QStringLiteral("no warning about \"%1\" in \"%2\"").arg(test.warning, warnings);
        return false;
    }
    const QImage reference = LoadReference(test.reference);
    const ImageDifference difference = CompareImages(result, reference);
    if (!difference.same_size) {
        *message = QStringLiteral("size %1x%2, expected %3x%4")
                       .arg(result.width())
                       .arg(result.height())
                       .arg(reference.width())
                       .arg(reference.height());
        return false;
    }
    if (test.compare == QLatin1String("exact") && difference.max > kExactTolerance) {
        *message = QStringLiteral("differs by up to %1").arg(difference.max);
        return false;
    }
    if (test.compare == QLatin1String("lossy")) {
        if (!QuadrantsMatch(result, reference, kLossyQuadrantTolerance, message)) {
            return false;
        }
        if (difference.mean > kLossyMeanTolerance) {
            *message = QStringLiteral("mean difference %1").arg(difference.mean);
            return false;
        }
    }
    return true;
}

// Whether a decoder's result (or failure) is what the manifest expects.
inline bool MatchesManifest(const TestImage& test, const std::optional<DecodedImage>& decoded,
                            const DecodeError& error, QString* message)
{
    return decoded ? ResultMatches(test, Finish(*decoded), decoded->warnings, message)
                   : FailureMatches(test, error.reason, error.message, message);
}

}  // namespace tsuzuku
