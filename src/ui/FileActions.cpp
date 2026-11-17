#include "ui/FileActions.h"

#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QWidget>

#include <utility>

#include "core/KeyboardShortcutManager.h"
#include "core/Settings.h"
#include "image/ImageLoader.h"
#include "ui/ErrorText.h"
#include "ui/ThumbnailPanel.h"
#include "utils/TaskScheduler.h"
#include "vfs/ContentNavigator.h"

namespace tsuzuku {

namespace {

// At most this many failed items are listed by name.
constexpr int kListedFailures = 10;

// The trash in a sentence, as each system calls it.
QString TrashName()
{
#ifdef Q_OS_WIN
    return FileActions::tr("the Recycle Bin");
#else
    return FileActions::tr("the Trash");
#endif
}

QString MoveToTrashText()
{
#ifdef Q_OS_WIN
    return FileActions::tr("Move to &Recycle Bin");
#else
    return FileActions::tr("Move to &Trash");
#endif
}

QString ShowInFileManagerText()
{
#if defined(Q_OS_WIN)
    return FileActions::tr("Show in &Explorer");
#elif defined(Q_OS_MACOS)
    return FileActions::tr("Show in &Finder");
#else
    return FileActions::tr("Show in &File Manager");
#endif
}

// The files of the items. There are no items inside archives (path.inner)
// yet: M9, which opens archives, keeps them from being deleted or opened by
// themselves (docs/roadmap.md, pending list).
QStringList HostsOf(const QList<VfsNode>& items)
{
    QStringList paths;
    paths.reserve(items.size());
    for (const VfsNode& item : items) {
        paths << item.path.host;
    }
    return paths;
}

}  // namespace

bool DialogFileActionsUi::ConfirmDelete(const QList<VfsNode>& items, bool for_good,
                                        bool* dont_ask_again)
{
    bool folders = false;
    for (const VfsNode& item : items) {
        folders = folders || item.kind == NodeKind::Folder;
    }
    QMessageBox box(parent_);
    QString text;
    if (for_good) {
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(FileActions::tr("Delete"));
        text = items.size() == 1
                   ? FileActions::tr("Permanently delete \"%1\"?").arg(items.first().name)
                   : FileActions::tr("Permanently delete these %1 items?").arg(items.size());
        if (folders) {
            text += u'\n' + FileActions::tr("The files in the folders are deleted too.");
        }
        box.setInformativeText(FileActions::tr("This cannot be undone."));
    } else {
        box.setIcon(QMessageBox::Question);
        box.setWindowTitle(FileActions::tr("Move to %1").arg(TrashName()));
        text =
            items.size() == 1
                ? FileActions::tr("Move \"%1\" to %2?").arg(items.first().name, TrashName())
                : FileActions::tr("Move these %1 items to %2?").arg(items.size()).arg(TrashName());
        if (folders) {
            text += u'\n' + FileActions::tr("The files in the folders are moved too.");
        }
        box.setInformativeText(FileActions::tr("They can be restored from %1.").arg(TrashName()));
    }
    box.setText(text);
    QPushButton* yes = box.addButton(for_good ? FileActions::tr("Delete Permanently")
                                              : FileActions::tr("Move to %1").arg(TrashName()),
                                     QMessageBox::AcceptRole);
    QPushButton* no = box.addButton(QMessageBox::Cancel);
    // Enter does not delete for good by mistake.
    box.setDefaultButton(for_good ? no : yes);
    QCheckBox* dont_ask = nullptr;
    if (!for_good) {
        dont_ask = new QCheckBox(FileActions::tr("Do not ask again"), &box);
        box.setCheckBox(dont_ask);
    }
    box.exec();
    if (box.clickedButton() != yes) {
        return false;
    }
    *dont_ask_again = dont_ask != nullptr && dont_ask->isChecked();
    return true;
}

void DialogFileActionsUi::ShowDeleteFailures(const QList<FileOperationFailure>& failures,
                                             bool for_good)
{
    QStringList lines;
    for (qsizetype i = 0; i < failures.size() && i < kListedFailures; ++i) {
        lines << FileActions::tr("%1: %2").arg(QFileInfo(failures[i].path).fileName(),
                                               failures[i].reason);
    }
    if (failures.size() > kListedFailures) {
        lines << FileActions::tr("… and %1 more").arg(failures.size() - kListedFailures);
    }
    QString text;
    if (for_good) {
        text = failures.size() == 1
                   ? FileActions::tr("This item could not be deleted:")
                   : FileActions::tr("These %1 items could not be deleted:").arg(failures.size());
    } else {
        text = failures.size() == 1
                   ? FileActions::tr("This item could not be moved to %1:").arg(TrashName())
                   : FileActions::tr("These %1 items could not be moved to %2:")
                         .arg(failures.size())
                         .arg(TrashName());
    }
    QMessageBox box(QMessageBox::Warning,
                    for_good ? FileActions::tr("Cannot Delete")
                             : FileActions::tr("Cannot Move to %1").arg(TrashName()),
                    text, QMessageBox::Ok, parent_);
    box.setInformativeText(lines.join(u'\n'));
    box.exec();
}

bool DialogFileActionsUi::ConfirmOpenMany(int count)
{
    return QMessageBox::question(parent_, FileActions::tr("Open with External Program"),
                                 FileActions::tr("Open these %1 items?").arg(count)) ==
           QMessageBox::Yes;
}

void DialogFileActionsUi::SetClipboardImage(const QImage& image)
{
    QGuiApplication::clipboard()->setImage(image);
}

void DialogFileActionsUi::ShowRenameFailure(const QString& name, const QString& reason)
{
    QMessageBox box(QMessageBox::Warning, FileActions::tr("Rename"),
                    FileActions::tr("\"%1\" keeps its name.").arg(name), QMessageBox::Ok, parent_);
    box.setInformativeText(reason);
    box.exec();
}

FileActions::FileActions(ThumbnailPanel& panel, ContentNavigator& navigator, Settings& settings,
                         IFileSystemShell& shell, IFileActionsUi& ui, const ImageLoader& loader,
                         TaskScheduler& scheduler, KeyboardShortcutManager& shortcuts,
                         QWidget* window)
    : panel_(panel),
      navigator_(navigator),
      settings_(settings),
      operations_(shell),
      ui_(ui),
      loader_(loader),
      scheduler_(scheduler)
{
    const auto make = [this, &shortcuts, window](KeyAction action, void (FileActions::*handler)()) {
        QAction* qaction = shortcuts.CreateAction(KeyContext::Global, action, window);
        window->addAction(qaction);  // the shortcut works even while the menu bar is hidden
        connect(qaction, &QAction::triggered, this, handler);
        actions_[action] = qaction;
        return qaction;
    };
    make(KeyAction::OpenExternally, &FileActions::OpenExternally)
        ->setText(tr("Open with E&xternal Program"));
    make(KeyAction::ShowInExplorer, &FileActions::ShowInFileManager)
        ->setText(ShowInFileManagerText());
    make(KeyAction::CopyImage, &FileActions::CopyImage)->setText(tr("&Copy to Clipboard"));
    make(KeyAction::MoveToTrash, &FileActions::DeleteSelected);
    make(KeyAction::Rename, &FileActions::RenameSelected)->setText(tr("Re&name"));
    OnSettingsChanged();
    // After the editor has closed: the view is closing it when the name comes.
    connect(&panel_, &ThumbnailPanel::RenameRequested, this,
            [this](const VfsNode& node, const QString& name) {
                QMetaObject::invokeMethod(
                    this,
                    [this, path = node.path, old_name = node.name, name] {
                        Rename(path, old_name, name);
                    },
                    Qt::QueuedConnection);
            });

    connect(&panel_, &ThumbnailPanel::SelectionChanged, this, &FileActions::UpdateActions);
    connect(&navigator_, &ContentNavigator::LocationChanged, this, &FileActions::UpdateActions);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &FileActions::UpdateActions);
    UpdateActions();
}

QAction* FileActions::GetAction(KeyAction action) const
{
    const auto it = actions_.find(action);
    return it != actions_.end() ? it->second : nullptr;
}

void FileActions::OnSettingsChanged()
{
    actions_[KeyAction::MoveToTrash]->setText(settings_.GetUseTrash() ? MoveToTrashText()
                                                                      : tr("&Delete"));
}

void FileActions::UpdateActions()
{
    const bool selected = panel_.HasSelection();
    const VfsNode* current = panel_.GetCurrentNode();
    const bool listed = !navigator_.GetLocation().host.isEmpty() && !navigator_.GetError();
    actions_[KeyAction::OpenExternally]->setEnabled(selected);
    actions_[KeyAction::ShowInExplorer]->setEnabled(listed);
    actions_[KeyAction::CopyImage]->setEnabled(
        current != nullptr && current->kind == NodeKind::Image && panel_.IsCurrentNodeSelected());
    actions_[KeyAction::MoveToTrash]->setEnabled(selected);
    actions_[KeyAction::Rename]->setEnabled(selected && panel_.GetSelectionSummary().count == 1);
}

void FileActions::OpenExternally()
{
    const QList<VfsNode> items = panel_.GetSelectedNodes();
    if (items.isEmpty()) {
        return;
    }
    if (items.size() > kOpenWithoutAsking && !ui_.ConfirmOpenMany(static_cast<int>(items.size()))) {
        return;
    }
    const QStringList failed =
        operations_.OpenExternally(HostsOf(items), settings_.GetExternalProgram());
    if (failed.size() == 1) {
        emit StatusMessage(tr("Cannot open \"%1\"").arg(QFileInfo(failed.first()).fileName()));
    } else if (failed.size() > 1) {
        emit StatusMessage(tr("Cannot open %1 items").arg(failed.size()));
    }
}

void FileActions::ShowInFileManager()
{
    const QString folder = navigator_.GetLocation().host;
    if (folder.isEmpty()) {
        return;
    }
    if (!operations_.ShowInFileManager(folder, HostsOf(panel_.GetSelectedNodes()))) {
        emit StatusMessage(tr("Cannot show the folder in the file manager"));
    }
}

void FileActions::CopyImage()
{
    const VfsNode* node = panel_.GetCurrentNode();
    if (node == nullptr || node->kind != NodeKind::Image || !panel_.IsCurrentNodeSelected()) {
        return;
    }
    const VfsPath path = node->path;
    const QString name = node->name;
    const int generation = ++copy_generation_;
    emit StatusMessage(tr("Copying \"%1\"…").arg(name));
    // Read on a reading thread, then decoded on a decoding one (as the
    // thumbnails are), ahead of the thumbnails.
    const ImageLoader& loader = loader_;
    TaskScheduler& scheduler = scheduler_;
    scheduler_.Submit(
        TaskScheduler::Lane::Read, TaskScheduler::Priority::Current,
        [this, &loader, &scheduler, path, name, generation](const TaskToken& /*token*/) {
            LoadError error;
            std::optional<QByteArray> data = loader.Read(path, &error);
            if (!data) {
                PostCopy(generation, name, std::nullopt, error);
                return;
            }
            scheduler.Submit(
                TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
                [this, &loader, path, name, generation,
                 bytes = std::move(*data)](const TaskToken& /*token*/) {
                    LoadError decode_error;
                    std::optional<LoadedImage> loaded = loader.Decode(path, bytes, &decode_error);
                    PostCopy(generation, name,
                             loaded ? std::optional(std::move(loaded->image)) : std::nullopt,
                             decode_error);
                });
        });
}

void FileActions::PostCopy(int generation, const QString& name, std::optional<QImage> image,
                           const LoadError& error)
{
    QMetaObject::invokeMethod(
        this,
        [this, generation, name, image = std::move(image), error] {
            OnCopyDone(generation, name, image, error);
        },
        Qt::QueuedConnection);
}

void FileActions::OnCopyDone(int generation, const QString& name,
                             const std::optional<QImage>& image, const LoadError& error)
{
    if (generation != copy_generation_) {
        return;  // another image is being copied since
    }
    if (!image) {
        emit StatusMessage(tr("Cannot copy \"%1\": %2").arg(name, ReasonText(error)));
        return;
    }
    ui_.SetClipboardImage(*image);
    emit StatusMessage(tr("Copied \"%1\"").arg(name));
}

void FileActions::RenameSelected()
{
    panel_.EditSelectedName();
}

void FileActions::Rename(const VfsPath& path, const QString& old_name, const QString& name)
{
    const RenameResult result = operations_.Rename(path.host, name);
    switch (result.problem) {
        case RenameProblem::None:
            if (result.new_path != path.host) {
                navigator_.Refresh(VfsPath{result.new_path, QString()});  // selected
            }
            return;
        case RenameProblem::EmptyName:
            ui_.ShowRenameFailure(old_name, tr("A name cannot be empty."));
            return;
        case RenameProblem::InvalidName:
#ifdef Q_OS_WIN
            ui_.ShowRenameFailure(
                old_name, tr("A name cannot contain \\ / : * ? \" < > |, end with a dot, "
                             "or be a name Windows keeps for devices, such as CON or NUL."));
#else
            ui_.ShowRenameFailure(old_name, tr("A name cannot contain /, or be . or .."));
#endif
            return;
        case RenameProblem::NameTaken:
            ui_.ShowRenameFailure(
                old_name, tr("There is already an item named \"%1\" here.").arg(name.trimmed()));
            return;
        case RenameProblem::Failed:
            ui_.ShowRenameFailure(old_name, result.reason);
            return;
    }
}

void FileActions::DeleteSelected()
{
    const QList<VfsNode> items = panel_.GetSelectedNodes();
    if (items.isEmpty()) {
        return;
    }
    const bool use_trash = settings_.GetUseTrash();
    // Deleting for good always asks; moving to the trash as the settings say.
    if (!use_trash || settings_.GetConfirmMoveToTrash()) {
        bool dont_ask_again = false;
        if (!ui_.ConfirmDelete(items, !use_trash, &dont_ask_again)) {
            return;
        }
        if (use_trash && dont_ask_again) {
            settings_.SetConfirmMoveToTrash(false);
            emit SettingsChanged();
        }
    }
    // On this thread: a large folder takes a while to delete for good, and
    // the trash takes a while per item (roadmap, pending: in the background).
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    const DeleteResult result = operations_.Delete(HostsOf(items), use_trash);
    QGuiApplication::restoreOverrideCursor();
    if (!result.failed.isEmpty()) {
        ui_.ShowDeleteFailures(result.failed, !use_trash);
    }
    std::optional<VfsPath> select = ItemAfter(result.deleted);
    if (result.deleted.isEmpty()) {
        const VfsNode* current = panel_.GetCurrentNode();
        select = current != nullptr ? std::optional(current->path) : std::nullopt;
    }
    navigator_.Refresh(select);
}

std::optional<VfsPath> FileActions::ItemAfter(const QStringList& deleted) const
{
    const QList<VfsNode> items = navigator_.GetItems();
    const QSet<QString> gone(deleted.begin(), deleted.end());
    qsizetype first = -1;
    qsizetype last = -1;
    for (qsizetype i = 0; i < items.size(); ++i) {
        if (gone.contains(items[i].path.host)) {
            first = first < 0 ? i : first;
            last = i;
        }
    }
    if (last < 0) {
        return std::nullopt;
    }
    for (qsizetype i = last + 1; i < items.size(); ++i) {
        if (!gone.contains(items[i].path.host)) {
            return items[i].path;
        }
    }
    for (qsizetype i = first - 1; i >= 0; --i) {
        if (!gone.contains(items[i].path.host)) {
            return items[i].path;
        }
    }
    return std::nullopt;
}

}  // namespace tsuzuku
