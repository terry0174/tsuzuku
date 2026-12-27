#include "library/SearchHistory.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include "diagnostics/LogCategories.h"
#include "library/DataFile.h"

namespace tsuzuku {

SearchHistory::SearchHistory(QString file_path, QObject* parent)
    : QObject(parent), file_path_(std::move(file_path))
{
    save_timer_.setSingleShot(true);
    save_timer_.setInterval(kSaveDelayMs);
    connect(&save_timer_, &QTimer::timeout, this, &SearchHistory::SaveNow);
}

SearchHistory::~SearchHistory()
{
    if (dirty_) {
        SaveNow();
    }
}

SearchHistory::LoadResult SearchHistory::Load()
{
    LoadResult result;
    entries_.clear();
    dirty_ = false;
    save_refused_ = false;
    save_timer_.stop();

    const QFileInfo info(file_path_);
    if (!info.exists()) {
        return result;
    }
    const QString native_path = QDir::toNativeSeparators(file_path_);
    QFile file(file_path_);
    if (info.isDir() || !file.open(QIODevice::ReadOnly)) {
        result.warnings << QStringLiteral(
                               "cannot read the search history %1 (%2); it starts empty and is "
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
        // Kept aside as the reading history is, for a look later.
        const QString stamp =
            QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QString backup = file_path_ + QStringLiteral(".bad-") + stamp;
        for (int n = 2; QFileInfo::exists(backup); ++n) {
            backup = file_path_ + QStringLiteral(".bad-") + stamp + QStringLiteral("-%1").arg(n);
        }
        if (QFile::rename(file_path_, backup)) {
            result.backup_file = backup;
            result.warnings << QStringLiteral(
                                   "the search history %1 is not valid (%2); it was renamed to "
                                   "%3 and the history starts empty")
                                   .arg(native_path, reason, QDir::toNativeSeparators(backup));
        } else {
            result.warnings << QStringLiteral(
                                   "the search history %1 is not valid (%2) and cannot be "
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
                               "the search history %1 is of a later version (%2): it is read, "
                               "but not saved, so that the file is not replaced")
                               .arg(native_path,
                                    document.object().value(QStringLiteral("version")).toString());
    }
    const QJsonArray array = entries.toArray();
    for (qsizetype i = 0; i < array.size(); ++i) {
        const QString text = array[i].toString().trimmed();
        QString why;
        if (!array[i].isString() || text.isEmpty()) {
            why = QStringLiteral("not a text");
        } else if (entries_.contains(text)) {
            why = QStringLiteral("listed before");
        }
        if (!why.isEmpty()) {
            result.warnings << QStringLiteral("entry %1 of the search history is skipped: %2")
                                   .arg(i + 1)
                                   .arg(why);
            continue;
        }
        if (entries_.size() < kMaxEntries) {
            entries_.append(text);
        }
    }
    return result;
}

void SearchHistory::Add(const QString& text, const QString& replacing)
{
    const QString entry = text.trimmed();
    const QString replaced = replacing.trimmed();
    const bool replaces = !replaced.isEmpty() && replaced != entry && entries_.contains(replaced);
    if (entry.isEmpty() || (!replaces && !entries_.isEmpty() && entries_.first() == entry)) {
        return;
    }
    if (replaces) {
        entries_.removeAll(replaced);
    }
    entries_.removeAll(entry);
    entries_.prepend(entry);
    if (entries_.size() > kMaxEntries) {
        entries_.resize(kMaxEntries);
    }
    OnChanged();
}

void SearchHistory::Clear()
{
    if (entries_.isEmpty()) {
        return;
    }
    entries_.clear();
    OnChanged();
    SaveNow();
}

bool SearchHistory::Save(QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    save_timer_.stop();
    if (!dirty_) {
        return true;
    }
    if (save_refused_) {
        return fail(QStringLiteral("the search history %1 could not be read, so it is not replaced")
                        .arg(QDir::toNativeSeparators(file_path_)));
    }
    const QString folder = QFileInfo(file_path_).absolutePath();
    if (!QDir().mkpath(folder)) {
        return fail(
            QStringLiteral("cannot create the folder %1").arg(QDir::toNativeSeparators(folder)));
    }
    const QJsonObject root{{QStringLiteral("version"), QStringLiteral("1.0")},
                           {QStringLiteral("entries"), QJsonArray::fromStringList(entries_)}};
    QSaveFile file(file_path_);
    if (!file.open(QIODevice::WriteOnly)) {
        return fail(file.errorString());
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        return fail(file.errorString());
    }
    dirty_ = false;
    emit Saved();
    return true;
}

void SearchHistory::SaveNow()
{
    QString error;
    // Refused: Load() said why already.
    if (!Save(&error) && !save_refused_) {
        qCWarning(lcLibrary).noquote() << "Cannot write the search history:" << error;
    }
}

void SearchHistory::SetSaveEnabled(bool enabled)
{
    save_enabled_ = enabled;
    if (!enabled) {
        save_timer_.stop();
        dirty_ = false;
    }
}

void SearchHistory::OnChanged()
{
    if (save_enabled_) {
        dirty_ = true;
        if (!save_refused_ && !save_timer_.isActive()) {
            save_timer_.start();
        }
    }
    emit Changed();
}

}  // namespace tsuzuku
