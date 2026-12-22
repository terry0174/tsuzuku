#pragma once

namespace tsuzuku {

// What the search of the thumbnails finds (viewer.search; docs/milestones/
// M29-search-covers-sort.md, 設計重點 2.1, M29-01): the search bar's
// conditions.
enum class SearchKind {
    All,                 // every kind of item
    Images,              // images only
    FoldersAndArchives,  // folders and archives only
};

struct SearchOptions {
    // The items of the subfolders too, down to viewer.search.levels.
    bool subfolders = false;
    SearchKind kind = SearchKind::All;
    // The folders without images of their own left out (HasOwnImages();
    // M29-01): those with subfolders, archives, other files or covers only.
    // Not for the images only, which finds no folders.
    bool exclude_folders_without_images = false;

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
