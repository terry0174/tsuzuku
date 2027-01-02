#include "library/ReadingHistory.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include <algorithm>
#include <optional>

#include "diagnostics/LogCategories.h"
#include "library/DataFile.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

// One entry of the file, or why it is not valid.
std::optional<ReadingHistory::Entry> ParseEntry(const QJsonValue& value, QString* why)
{
    if (!value.isObject()) {
        *why = QStringLiteral("not an object");
        return std::nullopt;
    }
    const QJsonObject object = value.toObject();
    const QJsonObject location = object.value(QStringLiteral("location")).toObject();
    const QJsonValue host = location.value(QStringLiteral("host"));
    const QJsonValue inner = location.value(QStringLiteral("inner"));
    if (!host.isString() || host.toString().isEmpty() ||
        !(inner.isUndefined() || inner.isString())) {
        *why = QStringLiteral("no location");
        return std::nullopt;
    }
    const QJsonValue name = object.value(QStringLiteral("page_name"));
    // Not whole numbers count as missing (-1).
    const int index = object.value(QStringLiteral("page_index")).toInt(-1);
    const int count = object.value(QStringLiteral("total_pages")).toInt(-1);
    if (!name.isString() || index < 0 || count < 1) {
        *why = QStringLiteral("no page");
        return std::nullopt;
    }
    ReadingHistory::Entry entry;
    // As a path typed is read, as the bookmarks' (LB-06, M31.5).
    entry.location = VfsPath{CleanedPath(host.toString()), inner.toString()};
    entry.page_name = name.toString();
    entry.page_index = std::min(index, count - 1);
    entry.page_count = count;
    // Written before M14, or not known: the preview mode.
    entry.mode = object.value(QStringLiteral("mode")).toString() == QLatin1String("reading")
                     ? ReadingHistory::Mode::Reading
                     : ReadingHistory::Mode::Preview;
    entry.updated =
        QDateTime::fromString(object.value(QStringLiteral("updated")).toString(), Qt::ISODate);
    // Written before 1.6.0 (M30-15), or not read to the end: no such field.
    entry.finished = object.value(QStringLiteral("finished")).toBool(false);
    return entry;
}

QJsonObject ToJson(const ReadingHistory::Entry& entry)
{
    QJsonObject object{
        {QStringLiteral("location"), QJsonObject{{QStringLiteral("host"), entry.location.host},
                                                 {QStringLiteral("inner"), entry.location.inner}}},
        {QStringLiteral("page_name"), entry.page_name},
        {QStringLiteral("page_index"), entry.page_index},
        {QStringLiteral("total_pages"), entry.page_count},
        {QStringLiteral("mode"), entry.mode == ReadingHistory::Mode::Reading
                                     ? QStringLiteral("reading")
                                     : QStringLiteral("preview")},
        {QStringLiteral("updated"), entry.updated.toUTC().toString(Qt::ISODate)},
    };
    // Only when read to the end: the others as before (M30-15).
    if (entry.finished) {
        object.insert(QStringLiteral("finished"), true);
    }
    return object;
}

}  // namespace

ReadingHistory::ReadingHistory(QString file_path, QObject* parent)
    : QObject(parent), file_path_(std::move(file_path))
{
    save_timer_.setSingleShot(true);
    save_timer_.setInterval(kSaveDelayMs);
    connect(&save_timer_, &QTimer::timeout, this, &ReadingHistory::SaveNow);
}

ReadingHistory::~ReadingHistory()
{
    if (dirty_) {
        SaveNow();
    }
}

ReadingHistory::LoadResult ReadingHistory::Load()
{
    LoadResult result;
    entries_.clear();
    dirty_ = false;
    save_refused_ = false;
    kept_as_bak_ = false;
    loaded_count_ = 0;
    save_timer_.stop();

    const QFileInfo info(file_path_);
    if (!info.exists()) {
        return result;
    }
    const QString native_path = QDir::toNativeSeparators(file_path_);
    QFile file(file_path_);
    if (info.isDir() || !file.open(QIODevice::ReadOnly)) {
        result.warnings << QStringLiteral(
                               "cannot read the reading history %1 (%2); it starts empty and is "
                               "not saved, so that the file is not replaced")
                               .arg(native_path, info.isDir() ? QStringLiteral("it is a folder")
                                                              : file.errorString());
        save_refused_ = true;
        return result;
    }

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse_error);
    file.close();
    const QJsonValue entries = document.object().value(QStringLiteral("entries"));
    if (parse_error.error != QJsonParseError::NoError || !entries.isArray()) {
        const QString reason = parse_error.error != QJsonParseError::NoError
                                   ? QStringLiteral("%1 at offset %2")
                                         .arg(parse_error.errorString())
                                         .arg(parse_error.offset)
                                   : QStringLiteral("no list of entries");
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
                                   "the reading history %1 is not valid (%2); it was renamed to "
                                   "%3 and the history starts empty")
                                   .arg(native_path, reason, QDir::toNativeSeparators(backup));
        } else {
            result.warnings << QStringLiteral(
                                   "the reading history %1 is not valid (%2) and cannot be "
                                   "renamed; it starts empty and is not saved, so that the file "
                                   "is not replaced")
                                   .arg(native_path, reason);
            save_refused_ = true;
        }
        return result;
    }

    if (IsOfALaterVersion(document.object())) {
        result.later_version = true;
        save_refused_ = true;
        result.warnings << QStringLiteral(
                               "the reading history %1 is of a later version (%2): it is read, "
                               "but not saved, so that the file is not replaced")
                               .arg(native_path,
                                    document.object().value(QStringLiteral("version")).toString());
    }
    const QJsonArray array = entries.toArray();
    for (qsizetype i = 0; i < array.size(); ++i) {
        QString why;
        std::optional<Entry> entry = ParseEntry(array[i], &why);
        if (entry && Find(entry->location) != nullptr) {
            why = QStringLiteral("listed before");
            entry.reset();
        }
        if (!entry) {
            result.warnings << QStringLiteral("entry %1 of the reading history is skipped: %2")
                                   .arg(i + 1)
                                   .arg(why);
            continue;
        }
        // As many as the largest limit, whatever this one (docs/milestones/
        // M31-bug-fixes.md): kept until the limit changes.
        if (entries_.size() < kLargestMaxEntries) {
            entries_.append(*entry);
        }
    }
    loaded_count_ = static_cast<int>(entries_.size());
    return result;
}

const ReadingHistory::Entry* ReadingHistory::Find(const VfsPath& location) const
{
    for (const Entry& entry : entries_) {
        if (IsSameLocation(entry.location, location)) {
            return &entry;
        }
    }
    return nullptr;
}

void ReadingHistory::Update(const VfsPath& location, const QString& page_name, int page_index,
                            int page_count, Mode mode, bool finished)
{
    if (location.host.isEmpty() || page_count < 1) {
        return;
    }
    page_index = std::clamp(page_index, 0, page_count - 1);
    if (!entries_.isEmpty()) {
        // Shown again (the window resized, the page reloaded): as written.
        const Entry& first = entries_.first();
        if (first.location == location && first.page_name == page_name &&
            first.page_index == page_index && first.page_count == page_count &&
            first.mode == mode && first.finished == finished) {
            return;
        }
    }
    entries_.removeIf(
        [&location](const Entry& entry) { return IsSameLocation(entry.location, location); });
    entries_.prepend(Entry{location, page_name, page_index, page_count,
                           QDateTime::currentDateTimeUtc(), mode, finished});
    const int kept = std::max(max_entries_, loaded_count_);
    if (entries_.size() > kept) {
        entries_.resize(kept);
    }
    OnChanged();
}

void ReadingHistory::SetMaxEntries(int count)
{
    // The same again (the settings applied as they were): those loaded past
    // it stay (docs/milestones/M31-bug-fixes.md).
    if (std::max(count, 1) == max_entries_) {
        return;
    }
    max_entries_ = std::max(count, 1);
    loaded_count_ = 0;
    if (entries_.size() > max_entries_) {
        entries_.resize(max_entries_);
        OnChanged();
    }
}

void ReadingHistory::Clear()
{
    if (entries_.isEmpty()) {
        return;
    }
    entries_.clear();
    loaded_count_ = 0;  // the limit again (code review)
    OnChanged();
    SaveNow();
}

void ReadingHistory::Remove(const QList<VfsPath>& locations)
{
    const qsizetype removed = entries_.removeIf([&locations](const Entry& entry) {
        return std::any_of(locations.begin(), locations.end(), [&entry](const VfsPath& location) {
            return IsSameLocation(entry.location, location);
        });
    });
    if (removed == 0) {
        return;
    }
    // Those loaded past the limit kept, not filled up again (code review).
    loaded_count_ = std::min(loaded_count_, static_cast<int>(entries_.size()));
    OnChanged();
    SaveNow();
}

bool ReadingHistory::Save(QString* error)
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

    save_timer_.stop();
    if (!dirty_) {
        return true;
    }
    if (save_refused_) {
        return fail(QStringLiteral("the reading history %1 could not be read, so it is not "
                                   "replaced")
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
    QJsonArray entries;
    for (const Entry& entry : entries_) {
        entries.append(ToJson(entry));
    }
    const QJsonObject root{{QStringLiteral("version"), QStringLiteral("1.0")},
                           {QStringLiteral("entries"), entries}};
    QSaveFile file(file_path_);
    if (!file.open(QIODevice::WriteOnly)) {
        return cannot_write(file.errorString());
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        return cannot_write(file.errorString());
    }
    dirty_ = false;
    failing_ = false;
    emit Saved();
    return true;
}

void ReadingHistory::RenamePaths(const QString& from, const QString& to)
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
    for (Entry& entry : entries_) {
        if (const VfsPath location = RenamedPath(entry.location, from, to);
            location != entry.location) {
            entry.location = location;
            changed = true;
        } else if (renamed_here && entry.location.inner.isEmpty() &&
                   IsSameLocation(entry.location, *parent) &&
                   entry.page_name.compare(old_name, kPathCase) == 0) {
            entry.page_name = new_name;  // the page itself
            changed = true;
        }
    }
    if (!changed) {
        return;
    }
    // Two at one location now: the newer, the first, kept.
    QList<Entry> kept;
    kept.reserve(entries_.size());
    for (const Entry& entry : std::as_const(entries_)) {
        const bool again = std::any_of(kept.cbegin(), kept.cend(), [&entry](const Entry& at) {
            return IsSameLocation(at.location, entry.location);
        });
        if (!again) {
            kept << entry;
        }
    }
    entries_ = std::move(kept);
    OnChanged();
}

void ReadingHistory::SetSaveEnabled(bool enabled)
{
    save_enabled_ = enabled;
    if (!enabled) {
        save_timer_.stop();
        dirty_ = false;
    }
}

void ReadingHistory::OnChanged()
{
    if (save_enabled_) {
        dirty_ = true;
        // Written a while after the first change: pages turned in a row are
        // written once, and a page is never more than the delay behind. Not
        // while the file is refused: Save() says so when asked.
        if (!save_refused_ && !save_timer_.isActive()) {
            save_timer_.start();
        }
    }
    emit Changed();
}

void ReadingHistory::SaveNow()
{
    QString error;
    // Refused: Load() said why already.
    if (!Save(&error) && !save_refused_) {
        qCWarning(lcLibrary).noquote() << "Cannot write the reading history:" << error;
    }
}

}  // namespace tsuzuku
