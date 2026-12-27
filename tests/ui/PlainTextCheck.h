// Whether a tooltip or a label shows a name as written, not as rich text
// (docs/milestones/M31-bug-fixes.md).
#pragma once

#include <QString>
#include <QTextDocument>

namespace tsuzuku {

// The text shown, as a tooltip shows it: as rich text when Qt takes it so.
inline QString AsShown(const QString& shown)
{
    if (!Qt::mightBeRichText(shown)) {
        return shown;
    }
    QTextDocument document;
    document.setHtml(shown);
    return document.toPlainText();
}

inline bool ShowsAsWritten(const QString& shown, const QString& text)
{
    return AsShown(shown) == text;
}

}  // namespace tsuzuku
