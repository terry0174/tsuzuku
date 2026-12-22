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

// How the results of a search of the subfolders are grouped (viewer.search;
// docs/milestones/M29-search-covers-sort.md, 設計重點 2.5).
struct SearchGrouping {
    bool by_folder = true;    // a group for each folder, under its header
    bool descending = false;  // the groups in the reverse order

    friend bool operator==(const SearchGrouping&, const SearchGrouping&) = default;
};

}  // namespace tsuzuku
