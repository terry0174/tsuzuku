#include "vfs/FolderImagesCheck.h"

#include <QSet>

#include <algorithm>
#include <exception>

#include "diagnostics/LogCategories.h"

namespace tsuzuku {

FolderImagesCheck::FolderImagesCheck(Vfs& vfs, QObject* parent) : QObject(parent), vfs_(vfs)
{
    pool_.setMaxThreadCount(1);
    batch_timer_.setSingleShot(true);
    connect(&batch_timer_, &QTimer::timeout, this, [this] {
        since_checked_.start();
        emit Checked();
    });
}

FolderImagesCheck::~FolderImagesCheck()
{
    *stopped_ = true;
    pool_.clear();
    pool_.waitForDone();
}

std::optional<bool> FolderImagesCheck::Get(const VfsPath& folder) const
{
    const auto found = known_.constFind(folder);
    return found != known_.cend() ? std::optional(found->holds) : std::nullopt;
}

bool FolderImagesCheck::IsStale(const VfsPath& folder) const
{
    const auto found = known_.constFind(folder);
    return found != known_.cend() && found->stale;
}

void FolderImagesCheck::Request(const QList<VfsPath>& folders)
{
    queue_.clear();
    QSet<VfsPath> queued;
    for (const VfsPath& folder : folders) {
        const auto found = known_.constFind(folder);
        if ((found == known_.cend() || found->stale) && folder != looking_ &&
            !queued.contains(folder)) {
            queue_.append(folder);
            queued.insert(folder);
        }
    }
    LookIntoNext();
}

void FolderImagesCheck::Clear()
{
    *stopped_ = true;
    stopped_ = std::make_shared<std::atomic<bool>>(false);
    known_.clear();
    queue_.clear();
    looking_.reset();
    batch_timer_.stop();
}

void FolderImagesCheck::Recheck(const QStringList& hosts)
{
    bool any = false;
    for (auto it = known_.begin(); it != known_.end(); ++it) {
        const VfsPath& path = it.key();
        const std::optional<VfsPath> parent = path.GetParent();
        const bool changed = std::any_of(hosts.cbegin(), hosts.cend(), [&](const QString& host) {
            const VfsPath folder{host, QString()};
            return IsSameLocation(path, folder) || (parent && IsSameLocation(*parent, folder)) ||
                   (!path.inner.isEmpty() && IsAtOrIn(path, host));
        });
        if (changed && !it->stale) {
            it->stale = true;
            any = true;
        }
    }
    if (any) {
        emit Checked();  // to be asked for again
    }
}

void FolderImagesCheck::RecheckAll()
{
    bool any = false;
    for (Known& known : known_) {
        any = any || !known.stale;
        known.stale = true;
    }
    if (any) {
        emit Checked();
    }
}

void FolderImagesCheck::WaitForBackground()
{
    pool_.waitForDone();
}

void FolderImagesCheck::LookIntoNext()
{
    if (looking_ || queue_.isEmpty()) {
        return;
    }
    looking_ = queue_.takeFirst();
    if (!since_checked_.isValid()) {
        since_checked_.start();
    }
    pool_.start([this, vfs = &vfs_, folder = *looking_, stopped = stopped_] {
        std::optional<bool> holds;
        try {
            holds = vfs->HoldsImages(folder, [&stopped] { return stopped->load(); });
        } catch (const std::exception& exception) {
            qCInfo(lcVfs).noquote()
                << "No images looked for:" << folder.ToDisplayString() << exception.what();
            holds = false;
        } catch (...) {
            qCInfo(lcVfs).noquote() << "No images looked for:" << folder.ToDisplayString();
            holds = false;
        }
        QMetaObject::invokeMethod(
            this, [this, stopped, folder, holds] { OnLookedInto(stopped, folder, holds); },
            Qt::QueuedConnection);
    });
}

void FolderImagesCheck::OnLookedInto(const std::shared_ptr<std::atomic<bool>>& stopped,
                                     const VfsPath& folder, std::optional<bool> holds)
{
    if (stopped != stopped_) {
        return;  // cleared since
    }
    looking_.reset();
    if (holds) {
        known_.insert(folder, Known{*holds, false});
    }
    LookIntoNext();
    // Once none is left, at once: the search shows it has ended.
    if (!IsLooking() || since_checked_.elapsed() >= batch_ms_) {
        batch_timer_.stop();
        since_checked_.start();
        emit Checked();
    } else if (!batch_timer_.isActive()) {
        batch_timer_.start(int(batch_ms_ - since_checked_.elapsed()));
    }
}

}  // namespace tsuzuku
