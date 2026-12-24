#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <utility>

namespace tsuzuku {

// The search of the thumbnail view (docs/milestones/M16.6-thumbnail-search.md,
// 比對): a name matches when it holds every word of the text typed, in any
// order. Case does not count, and full-width and half-width forms are the same
// ("第１巻" is "第1巻", "ＡＢＣ" is "abc", half-width katakana the full-width):
// both are compared in Unicode's compatibility form, case folded. White space,
// the ideographic space too, separates the words; no words match every name.
class NameFilter {
public:
    NameFilter() = default;
    explicit NameFilter(const QString& text);

    // text as it is compared (NFKC, case folded). A name normalized once can
    // be matched against many filters (MatchesNormalized()).
    static QString Normalize(const QString& text);

    // No words: every name matches.
    bool IsEmpty() const { return words_.isEmpty(); }
    // Whether name holds every word.
    bool Matches(const QString& name) const;
    // The same for a name already normalized by Normalize().
    bool MatchesNormalized(const QString& normalized_name) const;
    // The parts of name its words match, to show them (docs/milestones/
    // M29.5-tree-jump-redo.md, M29.5-03): (start, length) in name, in order,
    // those overlapping or touching as one; none without words. Compared as
    // Matches() does, a grapheme of name at a time (a letter with its marks,
    // a half-width katakana with its voiced mark): a part is whole
    // graphemes.
    QList<std::pair<int, int>> FindIn(const QString& name) const;

private:
    QStringList words_;  // normalized, not empty
};

}  // namespace tsuzuku
