#pragma once

namespace tsuzuku {

// What the search of the thumbnails finds (viewer.search; docs/milestones/
// M29-search-covers-sort.md, 設計重點 2.1): the search bar's toggles.
enum class SearchKind {
    All,                 // every kind of item: neither toggle lit
    Images,              // images only
    FoldersAndArchives,  // folders and archives only
};

struct SearchOptions {
    // The items of the subfolders too, down to viewer.search.levels.
    bool subfolders = false;
    SearchKind kind = SearchKind::All;

    friend bool operator==(const SearchOptions&, const SearchOptions&) = default;
};

}  // namespace tsuzuku
