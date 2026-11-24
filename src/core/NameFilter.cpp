#include "core/NameFilter.h"

#include <algorithm>

namespace tsuzuku {

NameFilter::NameFilter(const QString& text)
{
    // The compatibility form has made the ideographic space (U+3000) and the
    // other wide spaces ordinary ones.
    const QString normalized = Normalize(text);
    QString word;
    for (const QChar c : normalized) {
        if (!c.isSpace()) {
            word += c;
        } else if (!word.isEmpty()) {
            words_ << word;
            word.clear();
        }
    }
    if (!word.isEmpty()) {
        words_ << word;
    }
}

QString NameFilter::Normalize(const QString& text)
{
    return text.normalized(QString::NormalizationForm_KC).toCaseFolded();
}

bool NameFilter::Matches(const QString& name) const
{
    return IsEmpty() || MatchesNormalized(Normalize(name));
}

bool NameFilter::MatchesNormalized(const QString& normalized_name) const
{
    return std::all_of(words_.cbegin(), words_.cend(), [&normalized_name](const QString& word) {
        return normalized_name.contains(word);
    });
}

}  // namespace tsuzuku
