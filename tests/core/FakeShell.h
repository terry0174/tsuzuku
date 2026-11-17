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
// remove_files, "moving to the trash" and deleting remove the files (tests
// keep them in temporary folders), so that a new listing no longer has them.
// on_remove runs for each item moved to the trash or deleted.
class FakeShell : public IFileSystemShell {
public:
    bool MoveToTrash(const QString& path, QString* error) override
    {
        if (!Remove(path, error)) {
            return false;
        }
        trashed << path;
        return true;
    }
    bool DeletePermanently(const QString& path, QString* error) override
    {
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
    std::function<void()> on_remove;
    QSet<QString> failing;
    QStringList trashed;
    QStringList deleted;
    QStringList opened;
    QList<std::pair<QString, QStringList>> shown;
    QList<std::pair<QString, QStringList>> started;

private:
    bool Remove(const QString& path, QString* error)
    {
        if (on_remove) {
            on_remove();
        }
        if (failing.contains(path)) {
            *error = QStringLiteral("in use");
            return false;
        }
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
