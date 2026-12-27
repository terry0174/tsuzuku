#include "vfs/FolderImagesCheck.h"

#include <QSet>

#include <algorithm>
#include <exception>
#include <utility>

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
    looking_changed_ = false;
    batch_timer_.stop();
}

void FolderImagesCheck::Recheck(const QStringList& hosts)
{
    const auto changed = [&hosts](const VfsPath& path) {
        const std::optional<VfsPath> parent = path.GetParent();
        return std::any_of(hosts.cbegin(), hosts.cend(), [&](const QString& host) {
            const VfsPath folder{host, QString()};
            return IsSameLocation(path, folder) || (parent && IsSameLocation(*parent, folder)) ||
                   (!path.inner.isEmpty() && IsAtOrIn(path, host));
        });
    };
    // Being looked into: what is found may be from before the change.
    if (looking_ && changed(*looking_)) {
        looking_changed_ = true;
    }
    bool any = false;
    for (auto it = known_.begin(); it != known_.end(); ++it) {
        if (changed(it.key()) && !it->stale) {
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
    looking_changed_ = looking_.has_value();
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
    looking_changed_ = false;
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
        // Changed meanwhile: as found, until looked into again (docs/
        // milestones/M31-bug-fixes.md).
        known_.insert(folder, Known{*holds, std::exchange(looking_changed_, false)});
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
