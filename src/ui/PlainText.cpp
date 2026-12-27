#include "ui/PlainText.h"

#include <QTextDocument>  // Qt::mightBeRichText()

namespace tsuzuku {

QString PlainToolTip(const QString& text)
{
    if (!Qt::mightBeRichText(text)) {
        return text;
    }
    return QStringLiteral("<p style=\"white-space:pre-wrap\">") + text.toHtmlEscaped() +
           QStringLiteral("</p>");
}

}  // namespace tsuzuku
