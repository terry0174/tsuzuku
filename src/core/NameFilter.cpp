#include "core/NameFilter.h"

#include <QTextBoundaryFinder>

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

QList<std::pair<int, int>> NameFilter::FindIn(const QString& name) const
{
    if (IsEmpty() || name.isEmpty()) {
        return {};
    }
    // Normalized a grapheme at a time, each character of the form knowing
    // the grapheme of the name it came from.
    QString normalized;
    QList<qsizetype> starts;
    QList<qsizetype> ends;
    QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, name);
    qsizetype start = 0;
    while (start < name.size()) {
        qsizetype end = graphemes.toNextBoundary();
        if (end <= start) {
            end = name.size();
        }
        const QString form = Normalize(name.mid(start, end - start));
        for (qsizetype i = 0; i < form.size(); ++i) {
            starts.append(start);
            ends.append(end);
        }
        normalized += form;
        start = end;
    }
    QList<std::pair<int, int>> parts;
    for (const QString& word : words_) {
        for (qsizetype at = normalized.indexOf(word); at >= 0;
             at = normalized.indexOf(word, at + 1)) {
            const qsizetype first = starts.at(at);
            const qsizetype last = ends.at(at + word.size() - 1);
            parts.append({static_cast<int>(first), static_cast<int>(last - first)});
        }
    }
    std::sort(parts.begin(), parts.end());
    QList<std::pair<int, int>> joined;
    for (const auto& [first, length] : parts) {
        if (!joined.isEmpty() && first <= joined.last().first + joined.last().second) {
            joined.last().second =
                std::max(joined.last().second, first + length - joined.last().first);
        } else {
            joined.append({first, length});
        }
    }
    return joined;
}

}  // namespace tsuzuku
