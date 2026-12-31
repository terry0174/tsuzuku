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

// By what each does, the algorithm (the image processing term) in
// parentheses (docs/milestones/M32.5-interface-structure.md, 待確認問題 6,
// R2-U20, R2-U92); before, by the algorithm with how fast and how good
// (M11, 選項的標註). Auto shrinks with Qt's smooth scaling and enlarges with
// bicubic; nearest neighbour keeps each pixel a block, no smoothing.
QString InterpolationLabel(Interpolation interpolation)
{
    switch (interpolation) {
        case Interpolation::Auto:
            return QCoreApplication::translate("InterpolationText", "Auto (Recommended)");
        case Interpolation::NearestNeighbor:
            return QCoreApplication::translate("InterpolationText",
                                               "No Smoothing: Pixels Kept (Nearest Neighbor)");
        case Interpolation::Bilinear:
            return QCoreApplication::translate("InterpolationText", "Fast (Bilinear)");
        case Interpolation::Bicubic:
            return QCoreApplication::translate("InterpolationText", "High Quality (Bicubic)");
        case Interpolation::Lanczos:
            return QCoreApplication::translate("InterpolationText", "Highest Quality (Lanczos)");
    }
    return QString();
}

QString InterpolationMenuText(Interpolation interpolation)
{
    switch (interpolation) {
        case Interpolation::Auto:
            return QCoreApplication::translate("InterpolationText", "&Auto (Recommended)");
        case Interpolation::NearestNeighbor:
            return QCoreApplication::translate("InterpolationText",
                                               "&No Smoothing: Pixels Kept (Nearest Neighbor)");
        case Interpolation::Bilinear:
            return QCoreApplication::translate("InterpolationText", "&Fast (Bilinear)");
        case Interpolation::Bicubic:
            return QCoreApplication::translate("InterpolationText", "&High Quality (Bicubic)");
        case Interpolation::Lanczos:
            return QCoreApplication::translate("InterpolationText", "Highest &Quality (Lanczos)");
    }
    return QString();
}

}  // namespace tsuzuku
