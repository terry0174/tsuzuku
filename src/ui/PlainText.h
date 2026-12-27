// Text shown as written where Qt could take it for rich text: names of files
// (inside archives anyone can make) and paths (docs/milestones/
// M31-bug-fixes.md).
#pragma once

#include <QString>

namespace tsuzuku {

// text as a tooltip shows it as written: unchanged, unless Qt would take it
// for rich text (Qt::mightBeRichText()); then escaped, its line breaks and
// spaces kept.
QString PlainToolTip(const QString& text);

}  // namespace tsuzuku
