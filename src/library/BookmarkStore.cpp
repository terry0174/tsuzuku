#include "library/BookmarkStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include <algorithm>
#include <functional>
#include <utility>

#include "diagnostics/LogCategories.h"
#include "library/DataFile.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

const QString kType = QStringLiteral("type");
const QString kBookmark = QStringLiteral("bookmark");
const QString kFolder = QStringLiteral("folder");
const QString kName = QStringLiteral("name");
const QString kAdded = QStringLiteral("added");
const QString kLocation = QStringLiteral("location");
const QString kHost = QStringLiteral("host");
const QString kInner = QStringLiteral("inner");
const QString kPageName = QStringLiteral("page_name");
const QString kPageIndex = QStringLiteral("page_index");
const QString kMode = QStringLiteral("mode");
const QString kChildren = QStringLiteral("children");
const QString kBarKey = QStringLiteral("bar");
const QString kLastFolder = QStringLiteral("last_folder");  // the first delivery's, read only
const QString kRecentFoldersKey = QStringLiteral("recent_folders");
const QString kVersion = QStringLiteral("version");
constexpr char kByteOrderMark[] = "\xEF\xBB\xBF";

// How much ParseItems() reads (LB-05, M31.5): items_left items (an
// import's kMaxImportItems; -1, no limit, for the file of the bookmarks,
// which keeps all it has), the warnings of the first kMaxWarnings items
// skipped.
struct ParseBudget {
    qsizetype items_left = -1;
    bool too_many = false;  // more items than items_left: stopped there
    int skipped = 0;        // the items skipped, all of them
};

// The items of array (where: "2.1" for the first item in the second, for
// the warnings), those that are valid, in a folder depth deep (the bar 0);
// ids from next_id. folders: the ids of the folders kept, by where they are
// written (recent_folders count so).
QList<BookmarkStore::Item> ParseItems(const QJsonArray& array, const QString& where, int depth,
                                      BookmarkStore::Id& next_id, QStringList& warnings,
                                      QHash<QString, BookmarkStore::Id>& folders,
                                      ParseBudget& budget)
{
    QList<BookmarkStore::Item> items;
    for (qsizetype i = 0; i < array.size() && !budget.too_many; ++i) {
        const QString path = where.isEmpty() ? QString::number(i + 1)
                                             : QStringLiteral("%1.%2").arg(where).arg(i + 1);
        const auto skip = [&](const QString& why) {
            if (++budget.skipped <= BookmarkStore::kMaxWarnings) {
                warnings << QStringLiteral("bookmark item %1 is skipped: %2").arg(path, why);
            }
        };
        // One more read: past the limit, none (LB-05, M31.5).
        const auto take = [&budget] {
            if (budget.items_left == 0) {
                budget.too_many = true;
                return false;
            }
            if (budget.items_left > 0) {
                --budget.items_left;
            }
            return true;
        };
        if (!array[i].isObject()) {
            skip(QStringLiteral("not an object"));
            continue;
        }
        const QJsonObject object = array[i].toObject();
        const QString type = object.value(kType).toString();
        BookmarkStore::Item item;
        item.name = object.value(kName).toString();
        item.added = QDateTime::fromString(object.value(kAdded).toString(), Qt::ISODate);
        if (type == kFolder) {
            const QJsonValue children = object.value(kChildren);
            if (!(children.isUndefined() || children.isArray())) {
                skip(QStringLiteral("its items are not a list"));
                continue;
            }
            if (depth >= BookmarkStore::kMaxDepth) {
                skip(QStringLiteral("folders go %1 deep at most").arg(BookmarkStore::kMaxDepth));
                continue;
            }
            if (!take()) {
                break;
            }
            item.folder = true;
            item.id = next_id++;
            folders.insert(path, item.id);
            item.children =
                ParseItems(children.toArray(), path, depth + 1, next_id, warnings, folders, budget);
            items.append(item);
            continue;
        }
        if (type != kBookmark) {
            skip(QStringLiteral("unknown type \"%1\"").arg(type));
            continue;
        }
        const QJsonObject location = object.value(kLocation).toObject();
        const QJsonValue host = location.value(kHost);
        const QJsonValue inner = location.value(kInner);
        if (!host.isString() || host.toString().isEmpty() ||
            !(inner.isUndefined() || inner.isString())) {
            skip(QStringLiteral("no location"));
            continue;
        }
        // As a path typed is read: edited in the file, the folder above, the
        // title and the star were not right (LB-06, M31.5).
        item.location = VfsPath{CleanedPath(host.toString()), inner.toString()};
        if (object.contains(kPageName)) {
            const QJsonValue name = object.value(kPageName);
            // Not a whole number counts as missing (-1).
            const int index = object.value(kPageIndex).toInt(-1);
            if (!name.isString() || name.toString().isEmpty() || index < 0) {
                skip(QStringLiteral("no valid page"));
                continue;
            }
            item.page =
                BookmarkStore::Page{name.toString(), index,
                                    object.value(kMode).toString() == QLatin1String("reading")
                                        ? BookmarkStore::Mode::Reading
                                        : BookmarkStore::Mode::Preview};
        }
        if (!take()) {
            break;
        }
        item.id = next_id++;
        items.append(item);
    }
    return items;
}

// The items skipped past the warnings kept: one line more, how many.
void AddSkippedCount(const ParseBudget& budget, QStringList& warnings)
{
    if (budget.skipped > BookmarkStore::kMaxWarnings) {
        warnings << QStringLiteral("%1 more bookmark items are skipped")
                        .arg(budget.skipped - BookmarkStore::kMaxWarnings);
    }
}

QJsonArray ToJson(const QList<BookmarkStore::Item>& items)
{
    QJsonArray array;
    for (const BookmarkStore::Item& item : items) {
        QJsonObject object{{kType, item.folder ? kFolder : kBookmark}, {kName, item.name}};
        if (item.added.isValid()) {
            object.insert(kAdded, item.added.toUTC().toString(Qt::ISODate));
        }
        if (item.folder) {
            object.insert(kChildren, ToJson(item.children));
        } else {
            object.insert(kLocation,
                          QJsonObject{{kHost, item.location.host}, {kInner, item.location.inner}});
            if (item.page) {
                object.insert(kPageName, item.page->name);
                object.insert(kPageIndex, item.page->index);
                object.insert(kMode, item.page->mode == BookmarkStore::Mode::Reading
                                         ? QStringLiteral("reading")
                                         : QStringLiteral("preview"));
            }
        }
        array.append(object);
    }
    return array;
}

// The positions leading from folder to id, or none when id is not in it.
std::optional<QList<int>> PathTo(const BookmarkStore::Item& folder, BookmarkStore::Id id)
{
    for (qsizetype i = 0; i < folder.children.size(); ++i) {
        const BookmarkStore::Item& child = folder.children.at(i);
        if (child.id == id) {
            return QList<int>{int(i)};
        }
        if (child.folder) {
            if (std::optional<QList<int>> path = PathTo(child, id)) {
                path->prepend(int(i));
                return path;
            }
        }
    }
    return std::nullopt;
}

// Whether item is a bookmark of location and of the page named page_name,
// or of the folder or archive itself without one (FindBookmark()).
bool IsBookmarkOf(const BookmarkStore::Item& item, const VfsPath& location,
                  const std::optional<QString>& page_name)
{
    if (item.folder) {
        return false;
    }
    // Pages are named as listed: the same case.
    const bool same_page =
        page_name ? item.page && item.page->name == *page_name : !item.page.has_value();
    return same_page && IsSameLocation(item.location, location);
}

std::optional<QString> PageNameOf(const BookmarkStore::Item& bookmark)
{
    return bookmark.page ? std::optional<QString>(bookmark.page->name) : std::nullopt;
}

// Bookmarks to find again as IsBookmarkOf() does (M18-12: those bookmarked
// already, when importing), by a key the same for those it takes for the
// same: the host folded on Windows, as IsSameLocation() compares it there.
class BookmarkSet {
public:
    void Add(const BookmarkStore::Item& bookmark) { by_key_[KeyOf(bookmark)] << bookmark; }
    // Of folder, those in its folders too.
    void AddAll(const BookmarkStore::Item& folder)
    {
        for (const BookmarkStore::Item& item : folder.children) {
            if (item.folder) {
                AddAll(item);
            } else {
                Add(item);
            }
        }
    }
    bool Contains(const BookmarkStore::Item& bookmark) const
    {
        const auto same = by_key_.constFind(KeyOf(bookmark));
        if (same == by_key_.cend()) {
            return false;
        }
        return std::any_of(same->cbegin(), same->cend(), [&](const BookmarkStore::Item& other) {
            return IsBookmarkOf(other, bookmark.location, PageNameOf(bookmark));
        });
    }

private:
    static QString KeyOf(const BookmarkStore::Item& bookmark)
    {
#ifdef Q_OS_WIN
        const QString host = bookmark.location.host.toCaseFolded();
#else
        const QString host = bookmark.location.host;
#endif
        // A page's name after a mark: none apart from an empty name.
        return host + u'\n' + bookmark.location.inner + u'\n' +
               (bookmark.page ? u'\1' + bookmark.page->name : QString());
    }

    QHash<QString, QList<BookmarkStore::Item>> by_key_;
};

// items without the bookmarks in seen (those there already, and those kept
// before, added to it as they are kept), counted in left; then without the
// folders left with no bookmark (M18-12).
QList<BookmarkStore::Item> WithoutExisting(const QList<BookmarkStore::Item>& items,
                                           BookmarkSet& seen, int& left)
{
    QList<BookmarkStore::Item> kept;
    for (const BookmarkStore::Item& item : items) {
        if (item.folder) {
            BookmarkStore::Item folder = item;
            folder.children = WithoutExisting(item.children, seen, left);
            if (!folder.children.isEmpty()) {  // its folders kept have bookmarks
                kept << folder;
            }
            continue;
        }
        if (seen.Contains(item)) {
            ++left;
            continue;
        }
        seen.Add(item);
        kept << item;
    }
    return kept;
}

// The bookmarks and the folders among items, those in the folders too.
void Count(const QList<BookmarkStore::Item>& items, int& bookmarks, int& folders)
{
    for (const BookmarkStore::Item& item : items) {
        if (item.folder) {
            ++folders;
            Count(item.children, bookmarks, folders);
        } else {
            ++bookmarks;
        }
    }
}

// Writes root to path at once (QSaveFile: the old file stays until then).
bool WriteJson(const QString& path, const QJsonObject& root, QString* error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0 || !file.commit()) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

// Whether id is folder or one of the items under it.
bool IsWithin(const BookmarkStore::Item& folder, BookmarkStore::Id id)
{
    return folder.id == id || PathTo(folder, id).has_value();
}

}  // namespace

BookmarkStore::BookmarkStore(QString file_path, QObject* parent)
    : QObject(parent), file_path_(std::move(file_path))
{
    bar_.folder = true;
}

BookmarkStore::LoadResult BookmarkStore::Load()
{
    LoadResult result;
    bar_.children.clear();
    recent_folders_.clear();
    save_refused_ = false;
    kept_as_bak_ = false;

    const QFileInfo info(file_path_);
    if (!info.exists()) {
        return result;
    }
    const QString native_path = QDir::toNativeSeparators(file_path_);
    QFile file(file_path_);
    if (info.isDir() || !file.open(QIODevice::ReadOnly)) {
        result.warnings << QStringLiteral(
                               "cannot read the bookmarks %1 (%2); they start empty and are not "
                               "saved, so that the file is not replaced")
                               .arg(native_path, info.isDir() ? QStringLiteral("it is a folder")
                                                              : file.errorString());
        save_refused_ = true;
        return result;
    }

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse_error);
    file.close();
    const QJsonValue bar = document.object().value(kBarKey);
    if (parse_error.error != QJsonParseError::NoError || !bar.isArray()) {
        const QString reason = parse_error.error != QJsonParseError::NoError
                                   ? QStringLiteral("%1 at offset %2")
                                         .arg(parse_error.errorString())
                                         .arg(parse_error.offset)
                                   : QStringLiteral("no bookmarks bar");
        // Kept aside as settings.json is (Settings::Load()), for a look later.
        const QString stamp =
            QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QString backup = file_path_ + QStringLiteral(".bad-") + stamp;
        for (int n = 2; QFileInfo::exists(backup); ++n) {
            backup = file_path_ + QStringLiteral(".bad-") + stamp + QStringLiteral("-%1").arg(n);
        }
        if (QFile::rename(file_path_, backup)) {
            result.backup_file = backup;
            result.warnings << QStringLiteral(
                                   "the bookmarks %1 are not valid (%2); the file was renamed to "
                                   "%3 and the bookmarks start empty")
                                   .arg(native_path, reason, QDir::toNativeSeparators(backup));
        } else {
            result.warnings << QStringLiteral(
                                   "the bookmarks %1 are not valid (%2) and cannot be renamed; "
                                   "they start empty and are not saved, so that the file is not "
                                   "replaced")
                                   .arg(native_path, reason);
            save_refused_ = true;
        }
        return result;
    }

    if (IsOfALaterVersion(document.object())) {
        result.later_version = true;
        save_refused_ = true;
        result.warnings << QStringLiteral(
                               "the bookmarks %1 are of a later version (%2): they are read, "
                               "but not saved, so that the file is not replaced")
                               .arg(native_path,
                                    document.object().value(QStringLiteral("version")).toString());
    }
    QHash<QString, Id> folders;
    ParseBudget budget;  // all of them: the user's own
    bar_.children =
        ParseItems(bar.toArray(), QString(), 0, next_id_, result.warnings, folders, budget);
    AddSkippedCount(budget, result.warnings);
    // The folders chosen last, by their positions from the bar as written:
    // those skipped before them move them not. Not folders kept: left out
    // (GetRecentFolders()). The first delivery's files have one, last_folder.
    const QJsonObject root = document.object();
    const QJsonArray recent = root.contains(kRecentFoldersKey)
                                  ? root.value(kRecentFoldersKey).toArray()
                                  : QJsonArray{root.value(kLastFolder)};
    for (const QJsonValue value : recent) {
        if (!value.isArray()) {
            continue;
        }
        QStringList where;
        bool valid = true;
        for (const QJsonValue position : value.toArray()) {
            const int index = position.toInt(-1);
            valid = valid && index >= 0;
            where << QString::number(qint64(index) + 1);  // the largest int too
        }
        if (!valid) {
            continue;
        }
        if (where.isEmpty()) {
            recent_folders_ << kBar;
        } else if (const auto folder = folders.constFind(where.join(u'.'));
                   folder != folders.cend()) {
            recent_folders_ << *folder;
        }
    }
    return result;
}

const BookmarkStore::Item* BookmarkStore::Find(Id id) const
{
    return const_cast<BookmarkStore*>(this)->FindItem(id);
}

std::optional<BookmarkStore::Id> BookmarkStore::GetParent(Id id) const
{
    int position = 0;
    const Item* parent = const_cast<BookmarkStore*>(this)->FindParent(id, &position);
    return parent != nullptr ? std::optional<Id>(parent->id) : std::nullopt;
}

const BookmarkStore::Item* BookmarkStore::FindBookmark(
    const VfsPath& location, const std::optional<QString>& page_name) const
{
    const std::function<const Item*(const Item&)> search = [&](const Item& folder) -> const Item* {
        for (const Item& item : folder.children) {
            if (item.folder) {
                if (const Item* found = search(item)) {
                    return found;
                }
                continue;
            }
            if (IsBookmarkOf(item, location, page_name)) {
                return &item;
            }
        }
        return nullptr;
    };
    return search(bar_);
}

BookmarkStore::Id BookmarkStore::AddBookmark(const QString& name, const VfsPath& location,
                                             std::optional<Page> page, Id folder, int position)
{
    Item item;
    item.id = NextId();
    item.name = name;
    item.added = QDateTime::currentDateTimeUtc();
    item.location = location;
    item.page = std::move(page);
    Item* into = FindItem(folder);
    if (into == nullptr || !into->folder) {
        into = &bar_;
    }
    const qsizetype at =
        position < 0 ? into->children.size() : std::min<qsizetype>(position, into->children.size());
    into->children.insert(at, item);
    OnChanged();
    return item.id;
}

BookmarkStore::Id BookmarkStore::AddFolder(const QString& name, Id folder, int position)
{
    Item item;
    item.id = NextId();
    item.folder = true;
    item.name = name;
    item.added = QDateTime::currentDateTimeUtc();
    Item* into = FindItem(folder);
    if (into == nullptr || !into->folder) {
        into = &bar_;
    }
    const qsizetype at =
        position < 0 ? into->children.size() : std::min<qsizetype>(position, into->children.size());
    into->children.insert(at, item);
    OnChanged();
    return item.id;
}

bool BookmarkStore::Rename(Id id, const QString& name)
{
    Item* item = id == kBar ? nullptr : FindItem(id);
    if (item == nullptr) {
        return false;
    }
    if (item->name != name) {
        item->name = name;
        OnChanged();
    }
    return true;
}

bool BookmarkStore::Move(Id id, Id folder, int position)
{
    int from = 0;
    Item* parent = id == kBar ? nullptr : FindParent(id, &from);
    const Item* into = FindItem(folder);
    if (parent == nullptr || into == nullptr || !into->folder ||
        IsWithin(parent->children.at(from), folder)) {
        return false;
    }
    // Where it is already (dropped back on itself): nothing changes, nothing
    // is saved or told (M23: the bar was made again, the manager scrolled).
    if (parent->id == folder) {
        const qsizetype others = parent->children.size() - 1;
        const qsizetype at = position < 0 ? others : std::min<qsizetype>(position, others);
        if (at == from) {
            return true;
        }
    }
    Item item = parent->children.takeAt(from);
    // Found again: taking the item out may have moved the folder in the list.
    Item* target = FindItem(folder);
    const qsizetype at = position < 0 ? target->children.size()
                                      : std::min<qsizetype>(position, target->children.size());
    target->children.insert(at, std::move(item));
    OnChanged();
    return true;
}

bool BookmarkStore::MoveBefore(const QList<Id>& ids, Id folder, int row)
{
    bool moved = false;
    for (const Id id : ids) {
        // Among the items without it, as Move() counts.
        int position = row;
        int from = 0;
        const Item* parent = id == kBar ? nullptr : FindParent(id, &from);
        if (row >= 0 && parent != nullptr && parent->id == folder && from < row) {
            --position;
        }
        if (!Move(id, folder, position)) {
            continue;
        }
        moved = true;
        if (row >= 0) {
            row = position + 1;  // the next after it
        }
    }
    return moved;
}

bool BookmarkStore::Remove(Id id)
{
    int position = 0;
    Item* parent = id == kBar ? nullptr : FindParent(id, &position);
    if (parent == nullptr) {
        return false;
    }
    parent->children.removeAt(position);
    OnChanged();
    return true;
}

int BookmarkStore::RemoveBookmarks(const VfsPath& location, const std::optional<QString>& page_name)
{
    const std::function<int(Item&)> remove = [&](Item& folder) {
        int removed = 0;
        for (qsizetype i = folder.children.size() - 1; i >= 0; --i) {
            Item& item = folder.children[i];
            if (item.folder) {
                removed += remove(item);
            } else if (IsBookmarkOf(item, location, page_name)) {
                folder.children.removeAt(i);
                ++removed;
            }
        }
        return removed;
    };
    const int removed = remove(bar_);
    if (removed > 0) {
        OnChanged();
    }
    return removed;
}

QList<BookmarkStore::Id> BookmarkStore::GetRecentFolders() const
{
    QList<Id> folders;
    for (const Id id : recent_folders_) {
        const Item* folder = Find(id);
        if (folder != nullptr && folder->folder && !folders.contains(id)) {
            folders << id;
            if (folders.size() == kRecentFolders) {
                break;
            }
        }
    }
    return folders;
}

BookmarkStore::Id BookmarkStore::GetLastFolder() const
{
    const QList<Id> folders = GetRecentFolders();
    return folders.isEmpty() ? kBar : folders.constFirst();
}

void BookmarkStore::SetLastFolder(Id folder)
{
    const Item* item = Find(folder);
    QList<Id> folders = GetRecentFolders();
    if (item == nullptr || !item->folder ||
        (!folders.isEmpty() && folders.constFirst() == folder)) {
        return;
    }
    folders.removeAll(folder);
    folders.prepend(folder);
    recent_folders_ = folders.mid(0, kRecentFolders);
    OnChanged();
}

bool BookmarkStore::Save(QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };
    // Told once until it is written again (docs/milestones/M31-bug-fixes.md).
    const auto cannot_write = [this, &fail](const QString& message) {
        if (!failing_) {
            failing_ = true;
            emit SaveFailed(message);
        }
        return fail(message);
    };

    if (save_refused_) {
        return fail(QStringLiteral("the bookmarks %1 could not be read, so they are not replaced")
                        .arg(QDir::toNativeSeparators(file_path_)));
    }
    // The file as it was before this run wrote it, once (docs/milestones/
    // M31-bug-fixes.md); a file that could not be read as the run started
    // leaves the .bak of the run before as it is (M33.5-bug-fixes.md).
    if (!kept_as_bak_) {
        kept_as_bak_ = true;
        if (QFileInfo::exists(file_path_) && !KeepAsBak(file_path_)) {
            qCWarning(lcLibrary).noquote()
                << "Cannot keep a copy of" << QDir::toNativeSeparators(file_path_);
        }
    }
    const QString folder = QFileInfo(file_path_).absolutePath();
    if (!QDir().mkpath(folder)) {
        return cannot_write(
            QStringLiteral("cannot create the folder %1").arg(QDir::toNativeSeparators(folder)));
    }
    QJsonObject root{{kVersion, QStringLiteral("1.0")}, {kBarKey, ToJson(bar_.children)}};
    // By their positions from the bar; the bar's: none ([]).
    QJsonArray recent;
    for (const Id id : GetRecentFolders()) {
        QJsonArray positions;
        for (const int position : PathTo(bar_, id).value_or(QList<int>())) {
            positions.append(position);
        }
        recent.append(positions);
    }
    if (!recent.isEmpty()) {
        root.insert(kRecentFoldersKey, recent);
    }
    QString why;
    if (!WriteJson(file_path_, root, &why)) {
        return cannot_write(why);
    }
    failing_ = false;
    return true;
}

void BookmarkStore::RenamePaths(const QString& from, const QString& to)
{
    const VfsPath item{from, QString()};
    const std::optional<VfsPath> parent = item.GetParent();
    const QString old_name = item.GetName();
    const QString new_name = VfsPath{to, QString()}.GetName();
    // A page renamed in its book; moved elsewhere, it is no page of the book
    // any more, its name not the book's to follow (code review).
    const std::optional<VfsPath> to_parent = VfsPath{to, QString()}.GetParent();
    const bool renamed_here =
        parent && to_parent && IsSameLocation(*parent, *to_parent) && new_name != old_name;
    bool changed = false;
    const std::function<void(QList<Item>&)> follow = [&](QList<Item>& items) {
        for (Item& at : items) {
            if (at.folder) {
                follow(at.children);
                continue;
            }
            if (const VfsPath location = RenamedPath(at.location, from, to);
                location != at.location) {
                at.location = location;
                changed = true;
            } else if (at.page && renamed_here && at.location.inner.isEmpty() &&
                       IsSameLocation(at.location, *parent) &&
                       at.page->name.compare(old_name, kPathCase) == 0) {
                at.page->name = new_name;  // the page itself
                changed = true;
            }
        }
    };
    follow(bar_.children);
    if (changed) {
        OnChanged();
    }
}

bool BookmarkStore::Export(const QString& path, QString* error) const
{
    return WriteJson(
        path, QJsonObject{{kVersion, QStringLiteral("1.0")}, {kBarKey, ToJson(bar_.children)}},
        error);
}

std::optional<QJsonArray> BookmarkStore::ReadBookmarksFile(const QString& path, FileError* error,
                                                           QString* reason)
{
    const auto refuse = [error, reason](FileError why, const QString& message) {
        if (error != nullptr) {
            *error = why;
        }
        if (reason != nullptr) {
            *reason = message;
        }
        return std::nullopt;
    };
    QFile file(path);
    const QFileInfo info(path);
    if (info.isDir()) {
        return refuse(FileError::Folder, QStringLiteral("it is a folder"));
    }
    if (info.size() > kMaxFileSize) {
        return refuse(FileError::TooLarge,
                      QStringLiteral("%1 bytes, more than %2").arg(info.size()).arg(kMaxFileSize));
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return refuse(FileError::CannotRead, file.errorString());
    }
    QByteArray content = file.readAll();
    if (content.startsWith(kByteOrderMark)) {
        content.remove(0, qsizetype(sizeof(kByteOrderMark)) - 1);
    }
    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(content, &parse_error);
    if (parse_error.error != QJsonParseError::NoError) {
        return refuse(FileError::NotJson, QStringLiteral("%1 at offset %2")
                                              .arg(parse_error.errorString())
                                              .arg(parse_error.offset));
    }
    const QJsonValue bar = document.object().value(kBarKey);
    if (!bar.isArray()) {
        return refuse(FileError::NoBookmarks, QStringLiteral("no bookmarks bar"));
    }
    return bar.toArray();
}

BookmarkStore::ImportResult BookmarkStore::Preview(const QJsonArray& bar)
{
    ImportResult result;
    Id next_id = kBar + 1;  // ids of items not kept
    QHash<QString, Id> folders;
    ParseBudget budget{kMaxImportItems};
    Count(ParseItems(bar, QString(), 0, next_id, result.warnings, folders, budget),
          result.bookmarks, result.folders);
    AddSkippedCount(budget, result.warnings);
    result.skipped = budget.skipped;
    result.too_many = budget.too_many;
    return result;
}

BookmarkStore::ImportResult BookmarkStore::Import(const QJsonArray& bar, Id folder,
                                                  bool skip_existing)
{
    ImportResult result;
    Item* into = FindItem(folder);
    if (into == nullptr || !into->folder) {
        into = &bar_;
    }
    // As deep as the folder they go into.
    int depth = 0;
    for (std::optional<Id> at = into->id; at && *at != kBar; at = GetParent(*at)) {
        ++depth;
    }
    QHash<QString, Id> folders;  // for recent_folders, which are not taken
    ParseBudget budget{kMaxImportItems};
    QList<Item> items =
        ParseItems(bar, QString(), depth, next_id_, result.warnings, folders, budget);
    AddSkippedCount(budget, result.warnings);
    result.skipped = budget.skipped;
    result.too_many = budget.too_many;
    result.folder = into->id;
    if (budget.too_many) {
        return result;  // none
    }
    if (skip_existing) {
        BookmarkSet seen;
        seen.AddAll(bar_);
        items = WithoutExisting(items, seen, result.existing);
    }
    result.folder = into->id;
    if (items.isEmpty()) {
        return result;
    }
    for (const Item& item : items) {
        result.items << item.id;
    }
    Count(items, result.bookmarks, result.folders);
    into->children.append(items);
    OnChanged();
    return result;
}

BookmarkStore::Item* BookmarkStore::FindItem(Id id)
{
    if (id == kBar) {
        return &bar_;
    }
    const std::optional<QList<int>> path = PathTo(bar_, id);
    if (!path) {
        return nullptr;
    }
    Item* item = &bar_;
    for (const int position : *path) {
        item = &item->children[position];
    }
    return item;
}

BookmarkStore::Item* BookmarkStore::FindParent(Id id, int* position)
{
    const std::optional<QList<int>> path = id == kBar ? std::nullopt : PathTo(bar_, id);
    if (!path) {
        return nullptr;
    }
    Item* parent = &bar_;
    for (qsizetype i = 0; i + 1 < path->size(); ++i) {
        parent = &parent->children[path->at(i)];
    }
    *position = path->last();
    return parent;
}

void BookmarkStore::BeginChanges()
{
    ++changes_depth_;
}

void BookmarkStore::EndChanges()
{
    if (changes_depth_ > 0 && --changes_depth_ == 0 && std::exchange(changed_meanwhile_, false)) {
        OnChanged();
    }
}

void BookmarkStore::OnChanged()
{
    if (changes_depth_ > 0) {
        changed_meanwhile_ = true;  // once, at EndChanges()
        return;
    }
    if (save_enabled_ && !save_refused_) {
        QString error;
        if (!Save(&error)) {
            qCWarning(lcLibrary).noquote() << "Cannot write the bookmarks:" << error;
        }
    }
    emit Changed();
}

}  // namespace tsuzuku
