#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <utility>

#include "core/FileOperations.h"

namespace tsuzuku {

// Records what the file operations ask of the system, and fails for the
// paths (or programs) in failing, without touching the system. With
// trash_folder (a temporary folder), "moving to the trash" moves the item
// there and tells where, and restoring moves it back; otherwise, with
// remove_files, "moving to the trash" and deleting remove the files (tests
// keep them in temporary folders), so that a new listing no longer has them.
// Moving to the trash and deleting may run on another thread (FileJob);
// on_trash runs there first, so that a test can hold the job.
class FakeShell : public IFileSystemShell {
public:
    bool MoveToTrash(const QString& path, QString* trash_path, QString* error) override
    {
        trash_path->clear();
        if (on_trash) {
            on_trash();
        }
        if (failing.contains(path)) {
            *error = QStringLiteral("in use");
            return false;
        }
        if (!trash_folder.isEmpty()) {
            // Numbered, as items of the same name can be in the trash.
            const QString in_trash = QDir(trash_folder)
                                         .filePath(QStringLiteral("%1-%2")
                                                       .arg(trashed.size() + 1)
                                                       .arg(QFileInfo(path).fileName()));
            if (!QDir().mkpath(trash_folder) || !QFile::rename(path, in_trash)) {
                *error = QStringLiteral("cannot move");
                return false;
            }
            *trash_path = in_trash;
        } else if (!Remove(path, error)) {
            return false;
        }
        trashed << path;
        return true;
    }
    bool RestoreFromTrash(const QString& trash_path, const QString& path, QString* error) override
    {
        if (failing.contains(path)) {
            *error = QStringLiteral("in use");
            return false;
        }
        if (QFileInfo::exists(path)) {
            *error = QStringLiteral("taken");
            return false;
        }
        if (restore_makes_folders) {
            QDir().mkpath(QFileInfo(path).absolutePath());
        }
        if (trash_path.isEmpty() || !QFile::rename(trash_path, path)) {
            *error = QStringLiteral("not in the trash");
            return false;
        }
        restored.append({trash_path, path});
        return true;
    }
    bool DeletePermanently(const QString& path, QString* error) override
    {
        if (failing.contains(path)) {
            *error = QStringLiteral("in use");
            return false;
        }
        if (!Remove(path, error)) {
            return false;
        }
        deleted << path;
        return true;
    }
    bool ShowInFileManager(const QString& folder, const QStringList& files) override
    {
        shown.append({folder, files});
        return true;
    }
    bool OpenWithAssociatedProgram(const QString& path) override
    {
        if (failing.contains(path)) {
            return false;
        }
        opened << path;
        return true;
    }
    bool StartProgram(const QString& program, const QStringList& arguments) override
    {
        if (failing.contains(program)) {
            return false;
        }
        started.append({program, arguments});
        return true;
    }

    bool remove_files = false;
    QString trash_folder;
    // Putting back makes the folders above it, as the system's shells do.
    bool restore_makes_folders = false;
    std::function<void()> on_trash;
    QSet<QString> failing;
    QStringList trashed;
    QStringList deleted;
    QList<std::pair<QString, QString>> restored;  // (trash path, path)
    QStringList opened;
    QList<std::pair<QString, QStringList>> shown;
    QList<std::pair<QString, QStringList>> started;

private:
    bool Remove(const QString& path, QString* error)
    {
        if (remove_files) {
            const bool removed =
                QFileInfo(path).isDir() ? QDir(path).removeRecursively() : QFile::remove(path);
            if (!removed) {
                *error = QStringLiteral("cannot remove");
                return false;
            }
        }
        return true;
    }
};

}  // namespace tsuzuku
