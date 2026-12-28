#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>

#include "vfs/VfsPath.h"

namespace tsuzuku {

enum class NodeKind { Folder, Archive, Image, Other };

// The kind of a file from its extension, ignoring case: fast enough to list
// large folders. The real format is checked from the file header when the file
// is opened. Never returns Folder.
NodeKind KindFromFileName(QStringView name);

// The extensions of the supported images and archives: lowercase, without the dot.
QStringList ImageExtensions();
QStringList ArchiveExtensions();

// The file is called name before its extension, in any case: an image
// called cover or folder, a folder's cover (docs/milestones/
// M29-search-covers-sort.md, 設計重點 3).
bool HasBaseName(QStringView file_name, QLatin1StringView name);

// An item in a folder or archive. A value type: it can be copied between threads.
struct VfsNode {
    VfsPath path;
    QString name;  // shown to the user
    NodeKind kind = NodeKind::Other;
    qint64 size = 0;     // in bytes; 0 for folders
    QDateTime modified;  // in UTC
    // In archives, a name that could not be decoded completely: its bytes as
    // stored, and the encoding it was decoded with (e.g. "Shift-JIS"). The
    // undecodable bytes are U+FFFD in name. Empty otherwise.
    QByteArray undecoded_name;
    QString name_encoding;
    // In archives, an entry whose name could not be read at all: listed by
    // its place in the archive, under a name that stands in (M31.5, ARC-06).
    bool name_unreadable = false;
    // Hidden on the file system (the attribute on Windows, a name starting
    // with "." elsewhere), listed as viewer.show_hidden_items shows them
    // (docs/milestones/M29-search-covers-sort.md, 設計重點 6). Never in an
    // archive.
    bool hidden = false;

    // Folders and archives: they can be entered.
    bool IsContainer() const { return kind == NodeKind::Folder || kind == NodeKind::Archive; }
};

// Whether items, those of a folder, hold an image of the folder's own: an
// image by its extension, not one called cover or folder, the folder's
// cover (HasBaseName()). The search leaves out the folders without images
// (docs/milestones/M29-search-covers-sort.md, M29-01).
bool HasOwnImages(const QList<VfsNode>& items);

// The sort order (viewer.sort). Folders and archives always come first.
enum class SortKey {
    Name,  // natural order: 1, 2, 10
    Modified,
    Size,
};

struct SortOptions {
    SortKey key = SortKey::Name;
    bool descending = false;
    // Numbers in names by value (viewer.sort.natural); off, character by
    // character (NaturalCollator; docs/milestones/M29-search-covers-sort.md,
    // 設計重點 5).
    bool natural = true;

    friend bool operator==(const SortOptions&, const SortOptions&) = default;
};

// Sorts items for display (docs/project_plan.md, 縮圖模式, 排序): folders and
// archives first, then the other files, each group by options.key; equal values
// are ordered by name in natural order (or not: options.natural). descending reverses the order
// inside each group: folders and archives stay first.
void SortNodes(QList<VfsNode>& nodes, const SortOptions& options);

}  // namespace tsuzuku
