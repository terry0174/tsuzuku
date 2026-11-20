#include "ui/InterpolationText.h"

#include <QCoreApplication>

#include <algorithm>

namespace tsuzuku {

Interpolation NextInterpolation(Interpolation interpolation)
{
    const auto it = std::find(kInterpolations.begin(), kInterpolations.end(), interpolation);
    if (it == kInterpolations.end() || it + 1 == kInterpolations.end()) {
        return kInterpolations.front();
    }
    return *(it + 1);
}

QString InterpolationName(Interpolation interpolation)
{
    switch (interpolation) {
        case Interpolation::Auto:
            return QCoreApplication::translate("InterpolationText", "Auto");
        case Interpolation::NearestNeighbor:
            return QCoreApplication::translate("InterpolationText", "Nearest Neighbor");
        case Interpolation::Bilinear:
            return QCoreApplication::translate("InterpolationText", "Bilinear");
        case Interpolation::Bicubic:
            return QCoreApplication::translate("InterpolationText", "Bicubic");
        case Interpolation::Lanczos:
            return QCoreApplication::translate("InterpolationText", "Lanczos");
    }
    return QString();
}

// The speed and quality (docs/milestones/M11-interpolation.md, 選項的標註):
// shrinking is Qt's smooth scaling for auto and bilinear, nearest neighbour
// takes no time, and bicubic and Lanczos weigh more pixels, Lanczos most.
QString InterpolationLabel(Interpolation interpolation)
{
    switch (interpolation) {
        case Interpolation::Auto:
            return QCoreApplication::translate("InterpolationText",
                                               "Auto (Fast Shrinking, High-Quality Enlarging)");
        case Interpolation::NearestNeighbor:
            return QCoreApplication::translate("InterpolationText",
                                               "Nearest Neighbor (Fastest, Low Quality)");
        case Interpolation::Bilinear:
            return QCoreApplication::translate("InterpolationText", "Bilinear (Fast)");
        case Interpolation::Bicubic:
            return QCoreApplication::translate("InterpolationText",
                                               "Bicubic (Slower, High Quality)");
        case Interpolation::Lanczos:
            return QCoreApplication::translate("InterpolationText",
                                               "Lanczos (Slowest, Highest Quality)");
    }
    return QString();
}

QString InterpolationMenuText(Interpolation interpolation)
{
    switch (interpolation) {
        case Interpolation::Auto:
            return QCoreApplication::translate("InterpolationText",
                                               "&Auto (Fast Shrinking, High-Quality Enlarging)");
        case Interpolation::NearestNeighbor:
            return QCoreApplication::translate("InterpolationText",
                                               "&Nearest Neighbor (Fastest, Low Quality)");
        case Interpolation::Bilinear:
            return QCoreApplication::translate("InterpolationText", "&Bilinear (Fast)");
        case Interpolation::Bicubic:
            return QCoreApplication::translate("InterpolationText",
                                               "Bi&cubic (Slower, High Quality)");
        case Interpolation::Lanczos:
            return QCoreApplication::translate("InterpolationText",
                                               "&Lanczos (Slowest, Highest Quality)");
    }
    return QString();
}

}  // namespace tsuzuku
