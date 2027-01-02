#include "ui/FileActions.h"

#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QWidget>

#include <algorithm>
#include <memory>
#include <utility>

#include "core/KeyboardShortcutManager.h"
#include "core/Settings.h"
#include "image/AnimationDecoder.h"
#include "image/ImageLoader.h"
#include "image/PageLoader.h"
#include "ui/ErrorText.h"
#include "ui/FileProgressDialog.h"
#include "ui/PlainText.h"
#include "ui/SizeText.h"
#include "ui/ThumbnailPanel.h"
#include "utils/Paths.h"
#include "utils/TaskScheduler.h"
#include "vfs/ContentNavigator.h"
#include "vfs/VfsNode.h"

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
    return FileActions::tr("&Move to Recycle Bin");
#else
    return FileActions::tr("&Move to Trash");
#endif
}

// What is done to each item moved to the trash, for the progress.
QString MovingToTrashText()
{
#ifdef Q_OS_WIN
    return FileActions::tr("Moving %1 to the Recycle Bin");
#else
    return FileActions::tr("Moving %1 to the Trash");
#endif
}

QString ShowInFileManagerText()
{
#if defined(Q_OS_WIN)
    return FileActions::tr("Show in &Explorer");
#elif defined(Q_OS_MACOS)
    return FileActions::tr("Show in Find&er");
#else
    return FileActions::tr("Show in File Manag&er");
#endif
}

// The undo action names what it undoes (docs/milestones/
// M6.5-file-management.md, 圖 1).
QString UndoText(const UndoEntry* entry)
{
    if (entry == nullptr) {
        return FileActions::tr("&Undo");
    }
    switch (entry->kind) {
        case UndoEntry::Kind::Rename:
            return FileActions::tr("&Undo Rename");
        case UndoEntry::Kind::Trash:
            return FileActions::tr("&Undo Delete");
        case UndoEntry::Kind::Copy:
            return FileActions::tr("&Undo Copy");
        case UndoEntry::Kind::Move:
            return FileActions::tr("&Undo Move");
        case UndoEntry::Kind::NewFolder:
            return FileActions::tr("&Undo New Folder");
    }
    return FileActions::tr("&Undo");
}

// The Redo item of the Edit menu: what it does again (docs/milestones/
// M29.5-tree-jump-redo.md, 圖 3).
QString RedoText(const RedoEntry* entry)
{
    if (entry == nullptr) {
        return FileActions::tr("Re&do");
    }
    switch (entry->kind) {
        case UndoEntry::Kind::Rename:
            return FileActions::tr("Re&do Rename");
        case UndoEntry::Kind::Trash:
            return FileActions::tr("Re&do Delete");
        case UndoEntry::Kind::Copy:
            return FileActions::tr("Re&do Copy");
        case UndoEntry::Kind::Move:
            return FileActions::tr("Re&do Move");
        case UndoEntry::Kind::NewFolder:
            return FileActions::tr("Re&do New Folder");
    }
    return FileActions::tr("Re&do");
}

// What redoing did, for the hint after it, as UndoneText(): the items done
// again, one by its name, several by how many. Empty when none was.
QString RedoneText(const RedoEntry& entry, const RedoResult& result)
{
    const auto name = [](const QString& path) {
        return QFileInfo(path).fileName();
    };
    if (entry.kind == UndoEntry::Kind::Trash) {
        const QList<TrashedItem>& gone = result.undo.trashed;
        if (gone.isEmpty()) {
            return {};
        }
        return gone.size() == 1 ? FileActions::tr("Delete redone: \"%1\" is in %2")
                                      .arg(name(gone.first().path), TrashName())
                                : FileActions::tr("Delete redone: %1 items are in %2")
                                      .arg(QString::number(gone.size()), TrashName());
    }
    const QList<TransferredItem>& done = result.undo.items;
    if (done.isEmpty()) {
        return {};
    }
    const TransferredItem& first = done.first();
    const QString count = QString::number(done.size());
    switch (entry.kind) {
        case UndoEntry::Kind::Rename:
            return FileActions::tr("Rename redone: \"%1\" is \"%2\" again")
                .arg(name(first.source), name(first.target));
        case UndoEntry::Kind::Copy:
            return done.size() == 1
                       ? FileActions::tr("Copy redone: \"%1\" is back").arg(name(first.target))
                       : FileActions::tr("Copy redone: %1 copies are back").arg(count);
        case UndoEntry::Kind::Move:
            return done.size() == 1
                       ? FileActions::tr("Move redone: \"%1\" is moved again")
                             .arg(name(first.target))
                       : FileActions::tr("Move redone: %1 items are moved again").arg(count);
        case UndoEntry::Kind::NewFolder:
            return FileActions::tr("New folder redone: \"%1\" is back").arg(name(first.target));
        case UndoEntry::Kind::Trash:
            break;
    }
    return {};
}

// What undoing entry did, for the hint after it (docs/milestones/
// M28.5-left-bar.md, M28.5-20), so that Ctrl+Z pressed by mistake is seen:
// its items not left to undo, one by its name, several by how many. Empty
// when none was undone.
QString UndoneText(const UndoEntry& entry, const UndoEntry& left)
{
    const auto name = [](const QString& path) {
        return QFileInfo(path).fileName();
    };
    if (entry.kind == UndoEntry::Kind::Trash) {
        QStringList back;
        for (const TrashedItem& item : entry.trashed) {
            const bool still = std::any_of(
                left.trashed.cbegin(), left.trashed.cend(),
                [&item](const TrashedItem& left_item) { return left_item.path == item.path; });
            if (!still) {
                back << name(item.path);
            }
        }
        if (back.isEmpty()) {
            return {};
        }
        return back.size() == 1 ? FileActions::tr("Delete undone: \"%1\" is back").arg(back.first())
                                : FileActions::tr("Delete undone: %1 items are back")
                                      .arg(QString::number(back.size()));
    }
    QList<TransferredItem> done;
    for (const TransferredItem& item : entry.items) {
        const bool still =
            std::any_of(left.items.cbegin(), left.items.cend(), [&item](const TransferredItem& at) {
                return at.source == item.source && at.target == item.target;
            });
        if (!still) {
            done << item;
        }
    }
    if (done.isEmpty()) {
        return {};
    }
    const TransferredItem& first = done.first();
    const QString count = QString::number(done.size());
    switch (entry.kind) {
        case UndoEntry::Kind::Rename:
            return FileActions::tr("Rename undone: \"%1\" is \"%2\" again")
                .arg(name(first.target), name(first.source));
        case UndoEntry::Kind::Copy:
            return done.size() == 1 ? FileActions::tr("Copy undone: \"%1\" is in %2")
                                          .arg(name(first.target), TrashName())
                                    : FileActions::tr("Copy undone: %1 copies are in %2")
                                          .arg(count, TrashName());
        case UndoEntry::Kind::Move:
            return done.size() == 1
                       ? FileActions::tr("Move undone: \"%1\" is back where it was")
                             .arg(name(first.source))
                       : FileActions::tr("Move undone: %1 items are back where they were")
                             .arg(count);
        case UndoEntry::Kind::NewFolder:
            return FileActions::tr("New folder undone: \"%1\" is in %2")
                .arg(name(first.target), TrashName());
        case UndoEntry::Kind::Trash:
            break;
    }
    return {};
}

// Whether path is in folder (not in a folder inside it).
bool IsIn(const QString& path, const QString& folder)
{
    return QDir::cleanPath(QFileInfo(path).absolutePath())
               .compare(QDir::cleanPath(folder), kPathCase) == 0;
}

// Those of paths in folder (IsIn()).
QStringList ItemsIn(const QStringList& paths, const QString& folder)
{
    QStringList in;
    for (const QString& path : paths) {
        if (IsIn(path, folder)) {
            in << path;
        }
    }
    return in;
}

// The folders that paths are in, each once (FileActions::FoldersChanged()).
QStringList FoldersOf(const QStringList& paths)
{
    QStringList folders;
    for (const QString& path : paths) {
        if (const std::optional<VfsPath> folder = VfsPath{path, QString()}.GetParent()) {
            folders << folder->host;
        }
    }
    folders.removeDuplicates();
    return folders;
}

// The folders that result changed: into, and where the items moved were.
QStringList FoldersChangedBy(const TransferResult& result, const QString& into)
{
    QStringList moved;
    if (result.mode == TransferMode::Move) {
        for (const TransferredItem& item : result.done) {
            moved << item.source;
        }
    }
    QStringList folders = FoldersOf(moved);
    folders.prepend(into);
    folders.removeDuplicates();
    return folders;
}

}  // namespace

QString FileActions::FailuresText(const QList<FileOperationFailure>& failures)
{
    QStringList lines;
    for (qsizetype i = 0; i < failures.size() && i < kListedFailures; ++i) {
        lines << FileActions::tr("%1: %2").arg(QFileInfo(failures[i].path).fileName(),
                                               failures[i].reason);
    }
    if (failures.size() > kListedFailures) {
        lines << FileActions::tr("… and %1 more").arg(failures.size() - kListedFailures);
    }
    const bool denied = std::any_of(
        failures.cbegin(), failures.cend(),
        [](const FileOperationFailure& failure) { return IsAccessDenied(failure.reason); });
    if (denied && !AccessHint().isEmpty()) {
        lines << QString() << AccessHint();
    }
    return lines.join(u'\n');
}

QString FileActions::WithAccessHint(const QString& reason, bool new_item)
{
    const QString hint = new_item ? ProtectionHint() : AccessHint();
    return IsAccessDenied(reason) && !hint.isEmpty() ? reason + u'\n' + hint : reason;
}

QString FileActions::ProtectionHint()
{
#ifdef Q_OS_WIN
    return tr(
        "Perhaps ransomware protection (of Windows Security, or of an antivirus) blocked "
        "Tsuzuku: allow Tsuzuku there.");
#else
    return QString();
#endif
}

QString FileActions::AccessHint()
{
#ifdef Q_OS_WIN
    return tr(
        "Perhaps it, or a file in it, is open in a program; or ransomware protection (of "
        "Windows Security, or of an antivirus) blocked Tsuzuku: allow Tsuzuku there.");
#else
    return QString();
#endif
}

namespace {

// The files of the items. Never items inside archives (path.inner), whose
// file is the whole archive: the actions are off for them (M6-R2).
QStringList HostsOf(const QList<VfsNode>& items)
{
    QStringList paths;
    paths.reserve(items.size());
    for (const VfsNode& item : items) {
        paths << item.path.host;
    }
    return paths;
}

// Whether location is an archive or a folder in one (M6-R2): what is there
// can only be copied to the clipboard as an image, or shown in the file
// manager as the archive itself.
bool IsInArchive(const VfsPath& location)
{
    if (!location.inner.isEmpty()) {
        return true;
    }
    return KindFromFileName(location.GetName()) == NodeKind::Archive &&
           QFileInfo(location.host).isFile();
}

bool AnyInArchive(const QList<VfsNode>& items)
{
    return std::any_of(items.cbegin(), items.cend(),
                       [](const VfsNode& item) { return !item.path.inner.isEmpty(); });
}

// The frame of the animation in data, from 0, whole and as the player shows
// it (docs/milestones/M12-animation.md: the frame shown is copied); nothing,
// with error filled, when it cannot be decoded.
std::optional<QImage> DecodeFrame(const ImageLoader& loader, const VfsPath& path,
                                  const QByteArray& data, int frame, LoadError* error)
{
    DecodeError decode_error;
    const std::unique_ptr<AnimationDecoder> decoder = AnimationDecoder::Open(
        data, loader.GetMaxPixels(), PageLoader::GetDecoderThreads(), &decode_error);
    std::optional<AnimationFrame> decoded;
    for (int i = 0; decoder && i <= frame; ++i) {
        decoded = decoder->Next(&decode_error);  // composed on the ones before
        if (!decoded) {
            break;
        }
    }
    if (!decoded) {
        error->path = path;
        error->stage = LoadError::Stage::Decode;
        error->reason = decode_error.reason;
        error->message = decode_error.message;
        return std::nullopt;
    }
    return std::move(decoded->image);
}

// What running plan moves away or replaces: held off (FileActions::HoldOff()).
QStringList ChangedBy(const TransferPlan& plan)
{
    QStringList paths;
    for (const TransferItem& item : plan.items) {
        if (plan.mode == TransferMode::Move) {
            paths << item.source;
        }
        if (item.replace) {
            paths << item.target;  // to the trash first
        }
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
    box.setTextFormat(Qt::PlainText);  // names as written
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
    box.setInformativeText(FileActions::FailuresText(failures));
    box.setTextFormat(Qt::PlainText);  // names as written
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
    box.setTextFormat(Qt::PlainText);  // names as written
    box.exec();
}

std::optional<ConflictChoice> DialogFileActionsUi::AskConflict(const TransferItem& item, int others,
                                                               bool* for_all)
{
    return AskSameName(item, others, for_all, FileActions::tr("Pasted:"));
}

std::optional<ConflictChoice> DialogFileActionsUi::AskMoveConflict(const TransferItem& item,
                                                                   int others, bool* for_all)
{
    return AskSameName(item, others, for_all, FileActions::tr("Moved in:"));
}

std::optional<ConflictChoice> DialogFileActionsUi::AskSameName(const TransferItem& item, int others,
                                                               bool* for_all,
                                                               const QString& incoming)
{
    const QFileInfo there(item.target);
    const QFileInfo pasted(item.source);
    const QLocale locale;
    // A row each, in columns that do not wrap: the size, then the time.
    const auto row = [&locale](const QString& which, const QFileInfo& info) {
        const QString size =
            info.isDir() ? FileActions::tr("Folder") : FileSizeText(info.size(), locale);
        const QString modified =
            FileActions::tr("modified %1")
                .arg(locale.toString(info.lastModified(), QLocale::ShortFormat));
        return QStringLiteral(
                   "<tr><td style=\"padding-right: 12px\">%1</td>"
                   "<td align=\"right\" style=\"padding-right: 12px\">%2</td>"
                   "<td>%3</td></tr>")
            .arg(which.toHtmlEscaped(), size.toHtmlEscaped(), modified.toHtmlEscaped());
    };
    QMessageBox box(QMessageBox::Question, FileActions::tr("Same Name"), QString(),
                    QMessageBox::NoButton, parent_);
    box.setTextFormat(Qt::RichText);
    box.setText(
        FileActions::tr("This folder already has \"%1\".").arg(there.fileName()).toHtmlEscaped());
    box.setInformativeText(
        QStringLiteral("<table style=\"white-space: nowrap\">%1%2</table>")
            .arg(row(FileActions::tr("In this folder:"), there), row(incoming, pasted)));
    QPushButton* replace = box.addButton(FileActions::tr("&Replace"), QMessageBox::AcceptRole);
    QPushButton* skip = box.addButton(FileActions::tr("&Skip"), QMessageBox::AcceptRole);
    QPushButton* keep_both = box.addButton(FileActions::tr("&Keep Both"), QMessageBox::AcceptRole);
    QPushButton* cancel = box.addButton(QMessageBox::Cancel);
    // Enter keeps both: nothing is lost by mistake.
    box.setDefaultButton(keep_both);
    box.setEscapeButton(cancel);
    QCheckBox* all = nullptr;
    if (others > 0) {
        all = new QCheckBox(FileActions::tr("Apply to all the other items of the same name"), &box);
        box.setCheckBox(all);
    }
    box.exec();
    const QAbstractButton* clicked = box.clickedButton();
    if (clicked != replace && clicked != skip && clicked != keep_both) {
        return std::nullopt;
    }
    *for_all = all != nullptr && all->isChecked();
    if (clicked == replace) {
        return ConflictChoice::Replace;
    }
    return clicked == skip ? ConflictChoice::Skip : ConflictChoice::KeepBoth;
}

void DialogFileActionsUi::ShowProgress(FileJob& job, const QString& title, const QString& doing)
{
    // A child of the window, gone with the job.
    new FileProgressDialog(job, title, doing, parent_);
}

void DialogFileActionsUi::ShowCannotUndo(const QString& reason)
{
    QMessageBox box(QMessageBox::Warning, FileActions::tr("Cannot Undo"), reason, QMessageBox::Ok,
                    parent_);
    box.setInformativeText(FileActions::tr("It has been removed from the undo history."));
    box.setTextFormat(Qt::PlainText);  // names as written
    box.exec();
}

bool DialogFileActionsUi::ShowUndoFailures(const QList<FileOperationFailure>& failures,
                                           bool nothing_undone)
{
    const QString text =
        failures.size() == 1
            ? FileActions::tr("This item could not be put back:")
            : FileActions::tr("These %1 items could not be put back:").arg(failures.size());
    QMessageBox box(QMessageBox::Warning, FileActions::tr("Cannot Undo"), text, QMessageBox::Ok,
                    parent_);
    QString informative = FileActions::FailuresText(failures);
    QPushButton* take_off = nullptr;
    if (nothing_undone) {
        // OK keeps it, as before (docs/milestones/M31-bug-fixes.md).
        informative += QStringLiteral("\n\n") +
                       FileActions::tr(
                           "Nothing could be undone. If this can never be undone (for "
                           "example, %1 cannot be used there), remove it from the list "
                           "so that the actions done before it can be undone. What it "
                           "made stays where it is: delete it yourself if you do not "
                           "need it.")
                           .arg(TrashName());
        take_off =
            box.addButton(FileActions::tr("&Remove from Undo List"), QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Ok);
        box.setEscapeButton(QMessageBox::Ok);  // Esc keeps it too
    }
    box.setInformativeText(informative);
    box.setTextFormat(Qt::PlainText);  // names as written
    box.exec();
    return take_off != nullptr && box.clickedButton() == take_off;
}

void DialogFileActionsUi::ShowCannotRedo(const QString& reason)
{
    QMessageBox box(QMessageBox::Warning, FileActions::tr("Cannot Redo"), reason, QMessageBox::Ok,
                    parent_);
    box.setInformativeText(FileActions::tr("It has been removed from the redo history."));
    box.setTextFormat(Qt::PlainText);  // names as written
    box.exec();
}

bool DialogFileActionsUi::ShowRedoFailures(const QList<FileOperationFailure>& failures,
                                           bool nothing_redone)
{
    const QString text =
        failures.size() == 1
            ? FileActions::tr("This item could not be redone:")
            : FileActions::tr("These %1 items could not be redone:").arg(failures.size());
    QMessageBox box(QMessageBox::Warning, FileActions::tr("Cannot Redo"), text, QMessageBox::Ok,
                    parent_);
    QString informative = FileActions::FailuresText(failures);
    QPushButton* take_off = nullptr;
    if (nothing_redone) {
        informative += QStringLiteral("\n\n") +
                       FileActions::tr(
                           "Nothing could be redone. If this can never be redone, remove "
                           "it from the list so that the actions undone before it can be "
                           "redone.");
        take_off =
            box.addButton(FileActions::tr("&Remove from Redo List"), QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Ok);
        box.setEscapeButton(QMessageBox::Ok);  // Esc keeps it too
    }
    box.setInformativeText(informative);
    box.setTextFormat(Qt::PlainText);  // names as written
    box.exec();
    return take_off != nullptr && box.clickedButton() == take_off;
}

void DialogFileActionsUi::ShowCannotPaste(const QString& reason)
{
    QMessageBox box(QMessageBox::Warning, FileActions::tr("Cannot Paste"), reason, QMessageBox::Ok,
                    parent_);
    box.setTextFormat(Qt::PlainText);  // names as written
    box.exec();
}

void DialogFileActionsUi::ShowCannotMove(const QString& reason)
{
    QMessageBox box(QMessageBox::Warning, FileActions::tr("Cannot Move"), reason, QMessageBox::Ok,
                    parent_);
    box.setTextFormat(Qt::PlainText);  // names as written
    box.exec();
}

void DialogFileActionsUi::ShowPasteFailures(const QList<FileOperationFailure>& failures, bool move)
{
    QString text;
    if (move) {
        text = failures.size() == 1
                   ? FileActions::tr("This item could not be moved:")
                   : FileActions::tr("These %1 items could not be moved:").arg(failures.size());
    } else {
        text = failures.size() == 1
                   ? FileActions::tr("This item could not be copied:")
                   : FileActions::tr("These %1 items could not be copied:").arg(failures.size());
    }
    QMessageBox box(QMessageBox::Warning,
                    move ? FileActions::tr("Cannot Move") : FileActions::tr("Cannot Copy"), text,
                    QMessageBox::Ok, parent_);
    box.setInformativeText(FileActions::FailuresText(failures));
    box.setTextFormat(Qt::PlainText);  // names as written
    box.exec();
}

FileActions::FileActions(ThumbnailPanel& panel, ContentNavigator& navigator, Settings& settings,
                         IFileSystemShell& shell, IFileClipboard& clipboard, IFileActionsUi& ui,
                         const ImageLoader& loader, TaskScheduler& scheduler,
                         KeyboardShortcutManager& shortcuts, QWidget* window)
    : panel_(panel),
      navigator_(navigator),
      settings_(settings),
      shell_(shell),
      operations_(shell),
      undo_(shell),
      clipboard_(clipboard),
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
        ->setText(tr("Open with External &Program"));
    // Under it in the menus (docs/milestones/M30-startup-history.md, 設計重點
    // 4.2): the programs as they are when it opens.
    open_with_menu_ = new QMenu(tr("Open Wit&h"), window);
    open_with_menu_->setObjectName(QStringLiteral("menuOpenWith"));
    open_with_menu_->menuAction()->setObjectName(QStringLiteral("actionOpenWith"));
    connect(open_with_menu_, &QMenu::aboutToShow, this, [this] {
        open_with_menu_->clear();
        const QList<ExternalProgram> programs = settings_.GetExternalPrograms();
        for (const ExternalProgram& program : programs) {
            QString name = program.name;
            QAction* action = open_with_menu_->addAction(name.replace(u'&', QStringLiteral("&&")));
            action->setToolTip(PlainToolTip(QDir::toNativeSeparators(program.path)));
            connect(action, &QAction::triggered, this,
                    [this, path = program.path] { OpenWith(path); });
        }
        if (!programs.isEmpty()) {
            open_with_menu_->addSeparator();
        }
        connect(open_with_menu_->addAction(tr("&System Default Program")), &QAction::triggered,
                this, [this] { OpenWith(QString()); });
    });
    open_with_menu_->setToolTipsVisible(true);  // the program's path
    make(KeyAction::ShowInExplorer, &FileActions::ShowInFileManager)
        ->setText(ShowInFileManagerText());
    // Said as the other copying is said (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3, R2-U114).
    make(KeyAction::CopyImage, &FileActions::CopyImage)->setText(tr("Cop&y Image"));
    make(KeyAction::Cut, &FileActions::CutSelected)->setText(tr("Cu&t"));
    make(KeyAction::Copy, &FileActions::CopySelected)->setText(tr("&Copy"));
    make(KeyAction::Paste, &FileActions::Paste)->setText(tr("&Paste"));
    make(KeyAction::Undo, &FileActions::Undo);
    make(KeyAction::Redo, &FileActions::Redo);
    make(KeyAction::MoveToTrash, &FileActions::DeleteSelected);
    make(KeyAction::Rename, &FileActions::RenameSelected)->setText(tr("Re&name"));
    make(KeyAction::NewFolder, &FileActions::NewFolder)->setText(tr("Ne&w Folder"));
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
    clipboard_.SetOnChanged([this] { OnClipboardChanged(); });
    OnClipboardChanged();
}

FileActions::~FileActions()
{
    clipboard_.SetOnChanged({});
    delete job_;  // cancels it and waits: it uses the shell
}

QAction* FileActions::GetAction(KeyAction action) const
{
    const auto it = actions_.find(action);
    return it != actions_.end() ? it->second : nullptr;
}

QList<KeyAction> FileActions::GetActionKinds() const
{
    QList<KeyAction> kinds;
    for (const auto& [kind, action] : actions_) {
        kinds << kind;
    }
    return kinds;
}

void FileActions::OnSettingsChanged()
{
    actions_[KeyAction::MoveToTrash]->setText(settings_.GetUseTrash() ? MoveToTrashText()
                                                                      : tr("&Delete"));
}

void FileActions::SetPreviewMode(bool preview)
{
    preview_ = preview;
    preview_page_.reset();
    preview_frame_ = 0;
    UpdateActions();
}

void FileActions::SetPreviewPage(const std::optional<VfsNode>& page)
{
    if (!page || !preview_page_ || page->path != preview_page_->path) {
        preview_frame_ = 0;  // the frame was another page's
    }
    preview_page_ = page;
    UpdateActions();
}

QList<VfsNode> FileActions::GetTargets() const
{
    if (preview_) {
        return preview_page_ ? QList<VfsNode>{*preview_page_} : QList<VfsNode>();
    }
    return panel_.GetSelectedNodes();
}

const VfsNode* FileActions::GetImageTarget() const
{
    if (preview_) {
        return preview_page_ && preview_page_->kind == NodeKind::Image ? &*preview_page_ : nullptr;
    }
    const VfsNode* current = panel_.GetCurrentNode();
    const bool image = current != nullptr && current->kind == NodeKind::Image;
    return image && panel_.IsCurrentNodeSelected() ? current : nullptr;
}

void FileActions::UpdateActions()
{
    // One file operation at a time: the others wait until it is done.
    const bool free = !IsBusy();
    const UndoEntry* last = undo_.GetLast();
    actions_[KeyAction::Undo]->setText(UndoText(last));
    const RedoEntry* last_undone = undo_.GetLastRedo();
    actions_[KeyAction::Redo]->setText(RedoText(last_undone));
    if (preview_) {
        // Four, on the page; undoing as in the thumbnail mode, but not what
        // would change the pages (Undo(), M28.5-18; a deletion only before
        // it).
        const bool page = preview_page_.has_value();
        const bool in_archive = page && !preview_page_->path.inner.isEmpty();
        for (const KeyAction kind : {KeyAction::OpenExternally, KeyAction::Cut, KeyAction::Copy,
                                     KeyAction::Paste, KeyAction::Rename, KeyAction::NewFolder}) {
            actions_[kind]->setEnabled(false);
        }
        open_with_menu_->menuAction()->setEnabled(false);
        actions_[KeyAction::ShowInExplorer]->setEnabled(page);
        actions_[KeyAction::CopyImage]->setEnabled(GetImageTarget() != nullptr);
        actions_[KeyAction::MoveToTrash]->setEnabled(page && free && !in_archive);
        actions_[KeyAction::Undo]->setEnabled(free && last != nullptr);
        actions_[KeyAction::Redo]->setEnabled(free && last_undone != nullptr);
        return;
    }
    // In an archive, only showing it and copying images (M6-R2).
    const bool selected = panel_.HasSelection() && !IsLocationInArchive();
    const bool listed = !navigator_.GetLocation().host.isEmpty() && !navigator_.GetError();
    actions_[KeyAction::OpenExternally]->setEnabled(selected);
    open_with_menu_->menuAction()->setEnabled(selected);
    actions_[KeyAction::ShowInExplorer]->setEnabled(listed);
    actions_[KeyAction::CopyImage]->setEnabled(GetImageTarget() != nullptr);
    actions_[KeyAction::Cut]->setEnabled(selected && free);
    actions_[KeyAction::Copy]->setEnabled(selected && free);
    actions_[KeyAction::Paste]->setEnabled(free && CanPasteHere() &&
                                           !clipboard_files_.paths.isEmpty());
    actions_[KeyAction::MoveToTrash]->setEnabled(selected && free);
    actions_[KeyAction::Rename]->setEnabled(selected && free &&
                                            panel_.GetSelectionSummary().count == 1);
    actions_[KeyAction::NewFolder]->setEnabled(free && CanPasteHere());
    actions_[KeyAction::Undo]->setEnabled(free && undo_.CanUndo());
    actions_[KeyAction::Redo]->setEnabled(free && undo_.CanRedo());
}

void FileActions::CutSelected()
{
    PutOnClipboard(true);
}

void FileActions::CopySelected()
{
    PutOnClipboard(false);
}

void FileActions::PutOnClipboard(bool cut)
{
    const QList<VfsNode> items = panel_.GetSelectedNodes();
    if (preview_ || items.isEmpty() || IsBusy() || AnyInArchive(items)) {
        return;
    }
    clipboard_.SetFiles(HostsOf(items), cut);
    // The system tells of the change a moment later: shown now.
    OnClipboardChanged();
    if (cut) {
        emit StatusMessage(items.size() == 1 ? tr("Cut \"%1\"").arg(items.first().name)
                                             : tr("Cut %1 items").arg(items.size()));
    } else {
        emit StatusMessage(items.size() == 1 ? tr("Copied \"%1\"").arg(items.first().name)
                                             : tr("Copied %1 items").arg(items.size()));
    }
}

void FileActions::OnClipboardChanged()
{
    clipboard_files_ = clipboard_.GetFiles();
    panel_.SetCutPaths(clipboard_files_.cut ? clipboard_files_.paths : QStringList());
    UpdateActions();
}

bool FileActions::CanPasteHere() const
{
    // In the file system: not in an archive (M6-R2). Not in the results of a
    // search of the subfolders: which of their folders is not known
    // (docs/milestones/M29-search-covers-sort.md, 設計重點 2.9).
    const VfsPath location = navigator_.GetLocation();
    return !location.host.isEmpty() && !IsLocationInArchive() && !navigator_.GetError() &&
           !panel_.IsShowingSubfolderResults();
}

bool FileActions::IsLocationInArchive() const
{
    const VfsPath location = navigator_.GetLocation();
    if (!location_in_archive_ || location_in_archive_->first != location) {
        location_in_archive_ = std::pair(location, IsInArchive(location));
    }
    return location_in_archive_->second;
}

void FileActions::Paste()
{
    if (preview_ || IsBusy() || !CanPasteHere()) {
        return;
    }
    const ClipboardFiles files = clipboard_.GetFiles();
    if (files.paths.isEmpty()) {
        return;
    }
    const QString folder = navigator_.GetLocation().host;
    TransferPlan plan = FileTransfer::Plan(files.paths, folder,
                                           files.cut ? TransferMode::Move : TransferMode::Copy);
    if (plan.problem == TransferProblem::IntoItself) {
        ui_.ShowCannotPaste(tr("\"%1\" cannot be pasted into itself, or into a folder inside it.")
                                .arg(QFileInfo(plan.problem_path).fileName()));
        return;
    }
    if (plan.problem == TransferProblem::RootOfAVolume) {
        ui_.ShowCannotPaste(tr("%1 is a whole drive or share, and cannot be pasted.")
                                .arg(QDir::toNativeSeparators(plan.problem_path)));
        return;
    }
    if (plan.problem == TransferProblem::NameChangedByWindows) {
        ui_.ShowCannotPaste(tr("\"%1\": %2")
                                .arg(QFileInfo(plan.problem_path).fileName(),
                                     NameChangedByWindowsText(plan.problem_path)));
        return;
    }
    if (!ResolveConflicts(plan, false) || plan.items.isEmpty()) {
        return;  // canceled; or skipped all, or cut and pasted where they are
    }
    auto result = std::make_shared<TransferResult>();
    IFileSystemShell& shell = shell_;
    hold_ = HoldOff(ChangedBy(plan));
    StartJob([plan, result,
              &shell](IJobControl& control) { *result = FileTransfer(shell).Run(plan, control); },
             files.cut ? tr("Moving") : tr("Copying"),
             files.cut ? tr("Moving %1") : tr("Copying %1"),
             [this, result, files, folder] { OnPasteFinished(*result, files, folder); });
}

void FileActions::Undo()
{
    const UndoEntry* last = undo_.GetLast();
    if (last == nullptr || IsBusy()) {
        return;
    }
    // Not the location or a folder holding it (M28.5-18), nor the pages of
    // the modes of pages, which stay as they are while shown (M7): why, and
    // it stays next, to be undone from elsewhere.
    if (ChangesLocation(*last)) {
        emit StatusMessage(
            tr("Cannot undo: it would change the current location or one of its parent folders"));
        return;
    }
    if (preview_ && ChangesPages(*last)) {
        emit StatusMessage(
            tr("Cannot undo here: it would change the pages being viewed. Undo it "
               "in the thumbnail mode"));
        return;
    }
    // Checked first: an item gone, or a place taken, undoes nothing.
    const QString problem = UndoHistory::Check(*last);
    const UndoEntry entry = undo_.TakeLast();
    if (!problem.isEmpty()) {
        UpdateActions();  // the one before is next
        ui_.ShowCannotUndo(problem);
        return;
    }
    const QString folder = navigator_.GetLocation().host;
    auto result = std::make_shared<UndoResult>();
    const UndoHistory& history = undo_;
    // Renamed back, moved back or to the trash: the items where they are
    // now. Those restored from the trash are not on disk yet.
    if (entry.kind != UndoEntry::Kind::Trash) {
        QStringList now;
        for (const TransferredItem& item : entry.items) {
            now << item.target;
        }
        hold_ = HoldOff(now);
    }
    StartJob(
        [entry, result, &history](IJobControl& control) { *result = history.Undo(entry, control); },
        tr("Undo"), tr("Undoing %1"),
        [this, result, folder, entry] { OnUndoFinished(*result, folder, entry); });
}

void FileActions::Redo()
{
    const RedoEntry* last = undo_.GetLastRedo();
    if (last == nullptr || IsBusy()) {
        return;
    }
    // As Undo(): not the location or a folder holding it, nor the pages of
    // the modes of pages; why, and it stays next.
    if (ChangesLocation(*last)) {
        emit StatusMessage(
            tr("Cannot redo: it would change the current location or one of its parent folders"));
        return;
    }
    if (preview_ && ChangesPages(*last)) {
        emit StatusMessage(
            tr("Cannot redo here: it would change the pages being viewed. Redo it "
               "in the thumbnail mode"));
        return;
    }
    // Checked first: an item gone, or a place taken, does nothing again.
    const QString problem = UndoHistory::CheckRedo(*last);
    const RedoEntry entry = undo_.TakeLastRedo();
    if (!problem.isEmpty()) {
        UpdateActions();  // the one before is next
        ui_.ShowCannotRedo(problem);
        return;
    }
    const QString folder = navigator_.GetLocation().host;
    auto result = std::make_shared<RedoResult>();
    const UndoHistory& history = undo_;
    // Renamed, moved or deleted again: the items where they are now. Those
    // put back from the trash are not on disk yet.
    QStringList now = entry.put_back;
    if (entry.kind == UndoEntry::Kind::Rename || entry.kind == UndoEntry::Kind::Move) {
        for (const TransferredItem& item : entry.items) {
            now << item.source;
        }
    }
    hold_ = HoldOff(now);
    StartJob(
        [entry, result, &history](IJobControl& control) { *result = history.Redo(entry, control); },
        tr("Redo"), tr("Redoing %1"),
        [this, result, folder, entry] { OnRedoFinished(*result, folder, entry); });
}

bool FileActions::ChangesLocation(const RedoEntry& entry) const
{
    // Renamed, moved or deleted again where they are now; the copies and the
    // folder made are put back where nothing is.
    const VfsPath location = navigator_.GetLocation();
    const auto holds = [&location](const QString& path) {
        return IsAtOrIn(location, path);
    };
    if (std::any_of(entry.put_back.cbegin(), entry.put_back.cend(), holds)) {
        return true;
    }
    if (entry.kind != UndoEntry::Kind::Rename && entry.kind != UndoEntry::Kind::Move) {
        return false;
    }
    return std::any_of(entry.items.cbegin(), entry.items.cend(),
                       [&holds](const TransferredItem& item) { return holds(item.source); });
}

bool FileActions::ChangesPages(const RedoEntry& entry) const
{
    const QString folder = navigator_.GetLocation().host;
    const auto page = [&folder](const QString& path) {
        return IsIn(path, folder) &&
               KindFromFileName(QFileInfo(path).fileName()) == NodeKind::Image;
    };
    if (std::any_of(entry.put_back.cbegin(), entry.put_back.cend(), page)) {
        return true;
    }
    // Renamed or moved from where they are and to where they go; the copies
    // and the folder made put back where they go (the originals stay).
    const bool from = entry.kind == UndoEntry::Kind::Rename || entry.kind == UndoEntry::Kind::Move;
    return std::any_of(entry.items.cbegin(), entry.items.cend(),
                       [&page, from](const TransferredItem& item) {
                           return page(item.target) || (from && page(item.source));
                       });
}

void FileActions::OnRedoFinished(const RedoResult& result, const QString& folder,
                                 const RedoEntry& entry)
{
    // Done again: undone by Ctrl+Z again. What could not be stays next;
    // unless nothing was, and the user takes it off (below).
    undo_.Add(result.undo);
    const bool nothing_redone =
        !result.canceled && result.redone.isEmpty() && result.gone.isEmpty();
    // Named again: what was in it too. Moved again: where they went.
    if (entry.kind == UndoEntry::Kind::Rename) {
        for (const TransferredItem& item : result.undo.items) {
            emit PathMoved(item.source, item.target);
        }
    } else {
        if (entry.kind == UndoEntry::Kind::Move && !result.undo.items.isEmpty()) {
            emit ItemsMoved(result.undo.items);
        }
        // Deleted, moved or put back again: the folders they are in now and
        // were in.
        QStringList paths = entry.put_back;
        for (const TransferredItem& item : entry.items) {
            if (entry.kind == UndoEntry::Kind::Move) {
                paths << item.source;
            }
            paths << item.target;
        }
        if (const QStringList folders = FoldersOf(paths); !folders.isEmpty()) {
            emit FoldersChanged(folders);
        }
    }
    // What was done again, before the box of what failed (as undoing).
    if (const QString done = RedoneText(entry, result); !done.isEmpty()) {
        emit StatusMessage(done);
    }
    // Nothing done again: it can be taken off the list, so that what was
    // undone before it can be done again (docs/milestones/M31-bug-fixes.md).
    const bool take_off =
        !result.failed.isEmpty() && ui_.ShowRedoFailures(result.failed, nothing_redone);
    if (!take_off) {
        undo_.AddRedo(result.left);
    }
    if (result.canceled) {
        emit StatusMessage(tr("Redoing was canceled"));
    }
    const VfsPath location = navigator_.GetLocation();
    if (location.host != folder || !location.inner.isEmpty()) {
        return;  // another folder is shown since
    }
    // The items done again in this folder, selected. None: moved again into
    // a folder shown, it is selected, its cover made again, as when dragged
    // there; otherwise the item after those gone from here, as after
    // deleting (docs/milestones/M31-bug-fixes.md).
    QStringList here;
    for (const QString& path : result.redone) {
        if (IsIn(path, folder)) {
            here << path;
        }
    }
    if (here.isEmpty() && entry.kind == UndoEntry::Kind::Move) {
        for (const VfsNode& node : panel_.GetShownNodes()) {
            const bool holds =
                node.kind == NodeKind::Folder &&
                std::any_of(result.redone.cbegin(), result.redone.cend(),
                            [&node](const QString& path) { return IsIn(path, node.path.host); });
            if (holds) {
                panel_.RefreshThumbnails(QList<VfsNode>{node});
                RefreshSelecting({node.path.host});
                return;
            }
        }
    }
    RefreshSelecting(here, ItemsIn(result.gone, folder));
}

bool FileActions::ChangesLocation(const UndoEntry& entry) const
{
    if (entry.kind == UndoEntry::Kind::Trash) {
        return false;  // put back where nothing is now
    }
    const VfsPath location = navigator_.GetLocation();
    return std::any_of(
        entry.items.cbegin(), entry.items.cend(),
        [&location](const TransferredItem& item) { return IsAtOrIn(location, item.target); });
}

bool FileActions::ChangesPages(const UndoEntry& entry) const
{
    if (entry.kind == UndoEntry::Kind::Trash) {
        return false;
    }
    const QString folder = navigator_.GetLocation().host;
    const auto page = [&folder](const QString& path) {
        return IsIn(path, folder) &&
               KindFromFileName(QFileInfo(path).fileName()) == NodeKind::Image;
    };
    const bool back = entry.kind == UndoEntry::Kind::Rename || entry.kind == UndoEntry::Kind::Move;
    for (const TransferredItem& item : entry.items) {
        if (page(item.target) || (back && page(item.source))) {
            return true;
        }
    }
    return std::any_of(entry.trashed.cbegin(), entry.trashed.cend(),
                       [&page](const TrashedItem& item) { return page(item.path); });
}

void FileActions::OnUndoFinished(const UndoResult& result, const QString& folder,
                                 const UndoEntry& entry)
{
    // What could not be undone yet stays next: Ctrl+Z again, once it can be;
    // unless nothing was, and the user takes it off (below). What was undone
    // can be done again (M29.5).
    undo_.AddRedo(result.redo);
    const bool nothing_undone =
        !result.canceled && result.restored.isEmpty() && result.gone.isEmpty();
    // Named as before again: what was in it too (the location, M28.5).
    if (entry.kind == UndoEntry::Kind::Rename) {
        for (const TransferredItem& item : entry.items) {
            if (result.restored.contains(item.source)) {
                emit PathMoved(item.target, item.source);
            }
        }
    } else {
        // Moved back: from where they went (the redo's targets) to where they
        // were.
        if (entry.kind == UndoEntry::Kind::Move && !result.redo.items.isEmpty()) {
            QList<TransferredItem> back;
            for (const TransferredItem& item : result.redo.items) {
                back.append({item.target, item.source});
            }
            emit ItemsMoved(back);
        }
        // Put back, moved back, or gone (copies, a folder made): the folders
        // they are in now and were in (docs/milestones/M28.5-left-bar.md,
        // 設計重點 5.5).
        QStringList paths;
        for (const TransferredItem& item : entry.items) {
            if (entry.kind == UndoEntry::Kind::Move) {
                paths << item.source;
            }
            paths << item.target;
        }
        for (const TrashedItem& item : entry.trashed) {
            paths << item.path;
        }
        if (const QStringList folders = FoldersOf(paths); !folders.isEmpty()) {
            emit FoldersChanged(folders);
        }
    }
    // What was undone (M28.5-20), before the box of what failed.
    if (const QString done = UndoneText(entry, result.left); !done.isEmpty()) {
        emit StatusMessage(done);
    }
    // Nothing undone (no Recycle Bin there, say): it can be taken off the
    // list, so that what was done before it can be undone (docs/milestones/
    // M31-bug-fixes.md).
    const bool take_off =
        !result.failed.isEmpty() && ui_.ShowUndoFailures(result.failed, nothing_undone);
    if (!take_off) {
        undo_.Add(result.left);
    }
    if (result.canceled) {
        emit StatusMessage(tr("Undoing was canceled"));
    }
    const VfsPath location = navigator_.GetLocation();
    if (location.host != folder || !location.inner.isEmpty()) {
        return;  // another folder is shown since
    }
    // The items back in this folder; the others went back elsewhere. None:
    // the item after those gone from here (the copies, the folder made), as
    // after deleting (docs/milestones/M31-bug-fixes.md).
    QStringList here;
    for (const QString& path : result.restored) {
        if (IsIn(path, folder)) {
            here << path;
        }
    }
    RefreshSelecting(here, ItemsIn(result.gone, folder));
    if (!preview_) {
        return;
    }
    // The first image put back is shown; not a folder or another file deleted
    // in the thumbnail mode.
    for (const QString& path : here) {
        const QFileInfo info(path);
        if (info.isFile() && KindFromFileName(info.fileName()) == NodeKind::Image) {
            emit ImageRestored(VfsPath{path, QString()});
            break;
        }
    }
}

std::shared_ptr<ArchiveBackend::Hold> FileActions::HoldOff(const QStringList& paths) const
{
    return archives_ != nullptr && !paths.isEmpty() ? archives_->HoldOff(paths) : nullptr;
}

void FileActions::EndHold()
{
    if (hold_) {
        hold_.reset();
        emit HoldEnded();
    }
}

void FileActions::StartJob(FileJob::Work work, const QString& title, const QString& doing,
                           std::function<void()> finished)
{
    // First, until the archives held off are closed: a cover may be read in
    // them (docs/milestones/M25-fixes-and-release.md, M24-R5). Not kept by
    // the work: the hold ends with the job (EndHold()).
    if (hold_) {
        work = [hold = std::weak_ptr(hold_), work = std::move(work)](IJobControl& control) {
            if (const std::shared_ptr<ArchiveBackend::Hold> held = hold.lock()) {
                held->WaitUntilClosed(kWaitForReads);
            }
            work(control);
        };
    }
    job_ = new FileJob(std::move(work), this);
    job_->Start();
    UpdateActions();  // the other file operations wait
    emit BusyChanged(true);
    // The progress first: when the job is done, it goes before the results
    // are shown (Finished() reaches the connections in the order they were
    // made; the job ends through the event loop, after this).
    ui_.ShowProgress(*job_, title, doing);
    connect(job_, &FileJob::Finished, this, [this, finished = std::move(finished)] {
        job_->deleteLater();  // once its signal has returned
        job_ = nullptr;
        // Over before what came of it shows: a box of failures waits for its
        // OK (code review: the loading indicator turned behind it).
        emit BusyChanged(false);
        finished();
        // After finished(), which lists the folder again: the covers held off
        // are asked for with its items, not the items gone (code review).
        EndHold();
        UpdateActions();
    });
}

void FileActions::MoveInto(const QList<VfsPath>& items, const VfsPath& folder)
{
    if (IsBusy() || items.isEmpty() || !folder.inner.isEmpty()) {
        return;
    }
    // Never the location or a folder holding it (M28.5-18, M28.5-19): the
    // location may have gone into one while it was dragged (code review).
    if (HoldsLocation(items)) {
        emit StatusMessage(
            tr("Cannot move: this is the current location or one of its parent folders"));
        return;
    }
    QStringList sources;
    for (const VfsPath& item : items) {
        if (!item.inner.isEmpty()) {
            return;  // in an archive: they cannot be moved
        }
        sources << item.host;
    }
    TransferPlan plan = FileTransfer::Plan(sources, folder.host, TransferMode::Move);
    if (plan.problem == TransferProblem::IntoItself) {
        ui_.ShowCannotMove(tr("\"%1\" cannot be moved into itself, or into a folder inside it.")
                               .arg(QFileInfo(plan.problem_path).fileName()));
        return;
    }
    if (plan.problem == TransferProblem::RootOfAVolume) {
        ui_.ShowCannotMove(tr("%1 is a whole drive or share, and cannot be moved.")
                               .arg(QDir::toNativeSeparators(plan.problem_path)));
        return;
    }
    if (plan.problem == TransferProblem::NameChangedByWindows) {
        ui_.ShowCannotMove(tr("\"%1\": %2")
                               .arg(QFileInfo(plan.problem_path).fileName(),
                                    NameChangedByWindowsText(plan.problem_path)));
        return;
    }
    if (!ResolveConflicts(plan, true) || plan.items.isEmpty()) {
        return;  // canceled, or skipped all
    }
    auto result = std::make_shared<TransferResult>();
    IFileSystemShell& shell = shell_;
    const VfsPath shown = navigator_.GetLocation();
    hold_ = HoldOff(ChangedBy(plan));
    StartJob([plan, result,
              &shell](IJobControl& control) { *result = FileTransfer(shell).Run(plan, control); },
             tr("Moving"), tr("Moving %1"),
             [this, result, folder, shown] { OnMoveFinished(*result, folder, shown); });
}

bool FileActions::ResolveConflicts(TransferPlan& plan, bool moved)
{
    std::optional<ConflictChoice> for_all;
    return FileTransfer::ResolveConflicts(
        plan, [this, moved, &for_all](const TransferItem& item, int others) {
            if (for_all) {
                return for_all;
            }
            bool apply_to_all = false;
            const std::optional<ConflictChoice> choice =
                moved ? ui_.AskMoveConflict(item, others, &apply_to_all)
                      : ui_.AskConflict(item, others, &apply_to_all);
            if (choice && apply_to_all) {
                for_all = choice;
            }
            return choice;
        });
}

void FileActions::OnMoveFinished(const TransferResult& result, const VfsPath& folder,
                                 const VfsPath& shown)
{
    if (!result.done.isEmpty()) {
        emit ItemsMoved(result.done);
    }
    undo_.AddTransfer(result);
    if (!result.done.isEmpty()) {
        emit FoldersChanged(FoldersChangedBy(result, folder.host));
    }
    // Cut, then moved: they cannot be pasted any more (as after pasting
    // them); what else is cut stays.
    const ClipboardFiles clipboard = clipboard_.GetFiles();
    if (clipboard.cut && !result.done.isEmpty()) {
        QSet<QString> moved;
        for (const TransferredItem& item : result.done) {
            moved.insert(item.source);
        }
        QStringList left;
        for (const QString& path : clipboard.paths) {
            if (!moved.contains(path)) {
                left << path;
            }
        }
        if (left.size() != clipboard.paths.size()) {
            if (left.isEmpty()) {
                clipboard_.Clear();
            } else {
                clipboard_.SetFiles(left, true);
            }
            OnClipboardChanged();
        }
    }
    if (!result.failed.isEmpty()) {
        ui_.ShowPasteFailures(result.failed, true);
    }
    if (result.canceled) {
        emit StatusMessage(tr("Moving was canceled"));
    }
    if (navigator_.GetLocation() != shown) {
        return;  // another folder is shown since
    }
    // Its cover may be another now (images moved in): made again; it is
    // selected.
    for (const VfsNode& node : panel_.GetShownNodes()) {
        if (IsSameLocation(node.path, folder)) {
            panel_.RefreshThumbnails(QList<VfsNode>{node});
            RefreshSelecting({folder.host});
            return;
        }
    }
    // Into the folder shown (the folder tree's items, M28.5-19): listed
    // again, them selected.
    if (IsSameLocation(folder, shown)) {
        QStringList here;
        for (const TransferredItem& item : result.done) {
            here << item.target;
        }
        RefreshSelecting(here);
        return;
    }
    // Into a folder not shown (the folder tree's, docs/milestones/
    // M28.5-left-bar.md, 設計重點 9.4): gone from here, as when deleted;
    // the item after them selected. None was here (the folder tree's items,
    // from elsewhere): nothing here changed.
    QStringList moved;
    for (const TransferredItem& item : result.done) {
        if (IsIn(item.source, shown.host)) {
            moved << item.source;
        }
    }
    if (moved.isEmpty() && !result.done.isEmpty()) {
        return;
    }
    std::optional<VfsPath> select = ItemAfter(moved);
    if (moved.isEmpty()) {
        const VfsNode* current = panel_.GetCurrentNode();
        select = current != nullptr ? std::optional(current->path) : std::nullopt;
    }
    navigator_.Refresh(select);
}

void FileActions::OnPasteFinished(const TransferResult& result,
                                  const ClipboardFiles& from_clipboard, const QString& folder)
{
    undo_.AddTransfer(result);
    if (result.mode == TransferMode::Move && !result.done.isEmpty()) {
        emit ItemsMoved(result.done);
    }
    if (!result.done.isEmpty()) {
        emit FoldersChanged(FoldersChangedBy(result, folder));
    }
    if (from_clipboard.cut && !result.done.isEmpty()) {
        // As in Explorer: moved, they cannot be pasted a second time. Only
        // they: what was copied while they moved stays.
        const ClipboardFiles now = clipboard_.GetFiles();
        if (now.cut && now.paths == from_clipboard.paths) {
            clipboard_.Clear();
            OnClipboardChanged();
        }
    }
    if (!result.failed.isEmpty()) {
        ui_.ShowPasteFailures(result.failed, result.mode == TransferMode::Move);
    }
    if (result.canceled) {
        emit StatusMessage(tr("Pasting was canceled"));
    }
    const VfsPath location = navigator_.GetLocation();
    if (location.host != folder || !location.inner.isEmpty()) {
        return;  // another folder is shown since
    }
    QStringList pasted;
    for (const TransferredItem& item : result.done) {
        pasted << item.target;
    }
    RefreshSelecting(pasted);
}

bool FileActions::HoldsLocation(const QList<VfsPath>& items) const
{
    const VfsPath location = navigator_.GetLocation();
    return std::any_of(items.cbegin(), items.cend(), [&location](const VfsPath& item) {
        return item.inner.isEmpty() && IsAtOrIn(location, item.host);
    });
}

void FileActions::RefreshSelecting(const QStringList& paths, const QStringList& gone)
{
    if (paths.isEmpty()) {
        std::optional<VfsPath> select = ItemAfter(gone);
        if (!select) {
            const VfsNode* current = panel_.GetCurrentNode();
            select = current != nullptr ? std::optional(current->path) : std::nullopt;
        }
        navigator_.Refresh(select);
        return;
    }
    navigator_.Refresh(VfsPath{paths.first(), QString()});
    // Once the view has the new items: all of them.
    connect(
        &navigator_, &ContentNavigator::ItemsReady, this,
        [this, paths] { panel_.SelectItems(paths); }, Qt::SingleShotConnection);
}

void FileActions::OpenExternally()
{
    const QList<ExternalProgram> programs = settings_.GetExternalPrograms();
    OpenWith(programs.isEmpty() ? QString() : programs.constFirst().path);
}

void FileActions::OpenWith(const QString& program)
{
    const QList<VfsNode> items = panel_.GetSelectedNodes();
    if (preview_ || items.isEmpty() || AnyInArchive(items)) {
        return;
    }
    const std::optional<FileOperations::ExternalProgram> parsed =
        FileOperations::ParseExternalProgram(program);
    if (!program.isEmpty() && parsed && !FileOperations::CanBeExternalProgram(program)) {
        emit StatusMessage(
            tr("A batch file (.bat, .cmd) cannot be the external program: choose "
               "the program itself in the settings."));
        return;
    }
    if (items.size() > kOpenWithoutAsking && !ui_.ConfirmOpenMany(static_cast<int>(items.size()))) {
        return;
    }
    const QStringList failed = operations_.OpenExternally(HostsOf(items), program);
    if (!program.isEmpty() && !failed.isEmpty() && failed.size() == items.size()) {
        // The program, not the files (M31.5, ST-08): moved, its path
        // mistyped; a setting that cannot be read (docs/milestones/
        // M33.5-bug-fixes.md) as it is.
        const QString name = parsed ? QFileInfo(parsed->program).fileName() : program.trimmed();
        emit StatusMessage(tr("Cannot start the external program \"%1\"").arg(name));
        return;
    }
    if (failed.size() == 1) {
        emit StatusMessage(tr("Cannot open \"%1\"").arg(QFileInfo(failed.first()).fileName()));
    } else if (failed.size() > 1) {
        emit StatusMessage(tr("Cannot open %1 items").arg(failed.size()));
    }
}

void FileActions::ShowInFileManager()
{
    const VfsPath location = navigator_.GetLocation();
    if (location.host.isEmpty()) {
        return;
    }
    if (preview_ && !preview_page_) {
        return;  // its page is not known yet
    }
    // The current item, else the first: the results of a search of the
    // subfolders are of other folders (docs/milestones/M31-bug-fixes.md).
    const QList<VfsNode> targets = GetTargets();
    const VfsNode* current = preview_ ? nullptr : panel_.GetCurrentNode();
    std::optional<VfsPath> item;
    for (const VfsNode& target : targets) {
        if (!item || (current != nullptr && target.path == current->path)) {
            item = target.path;
        }
    }
    QString folder = location.host;
    QStringList files;
    if (item ? !item->inner.isEmpty() : IsLocationInArchive()) {
        // The archive itself, in its folder (M6-R2): the item's, which may be
        // in a subfolder.
        const QString archive = item ? item->host : location.host;
        const std::optional<VfsPath> parent = VfsPath{archive, QString()}.GetParent();
        if (!parent) {
            return;
        }
        folder = parent->host;
        files = QStringList{archive};
    } else if (item) {
        // Its folder, those selected there.
        if (const std::optional<VfsPath> parent = VfsPath{item->host, QString()}.GetParent()) {
            folder = parent->host;
        }
        for (const VfsNode& target : targets) {
            if (target.path.inner.isEmpty() && IsIn(target.path.host, folder)) {
                files << target.path.host;
            }
        }
    }
    if (!operations_.ShowInFileManager(folder, files)) {
        emit StatusMessage(tr("Cannot show the folder in the file manager"));
    }
}

void FileActions::CopyImage()
{
    const VfsNode* node = GetImageTarget();
    if (node == nullptr) {
        return;
    }
    const VfsPath path = node->path;
    const QString name = node->name;
    const int frame = preview_ ? preview_frame_ : 0;
    const int generation = ++copy_generation_;
    emit ProgressMessage(tr("Copying \"%1\"…").arg(name));
    // Read on a reading thread, then decoded on a decoding one (as the
    // thumbnails are), ahead of the thumbnails.
    const ImageLoader& loader = loader_;
    TaskScheduler& scheduler = scheduler_;
    scheduler_.Submit(
        TaskScheduler::Lane::Read, TaskScheduler::Priority::Current,
        [this, &loader, &scheduler, path, name, frame, generation](const TaskToken& /*token*/) {
            LoadError error;
            std::optional<QByteArray> data;
            try {
                data = loader.Read(path, &error);
            } catch (const std::exception& exception) {
                // Told as a failure (M22-R1), as the pages' reads.
                error = ImageLoader::Unexpected(path, LoadError::Stage::Read, &exception);
            } catch (...) {
                error = ImageLoader::Unexpected(path, LoadError::Stage::Read, nullptr);
            }
            if (!data) {
                PostCopy(generation, name, std::nullopt, error);
                return;
            }
            // The whole image, or a frame on the whole canvas: within the
            // decoding memory budget (docs/milestones/M18.5-memory.md).
            const TaskScheduler::Memory memory{loader.EstimateMemory(*data, LoadOptions{}),
                                               data->size()};
            scheduler.Submit(
                TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
                [this, &loader, path, name, frame, generation,
                 bytes = std::move(*data)](const TaskToken& /*token*/) {
                    LoadError decode_error;
                    std::optional<QImage> image;
                    try {
                        if (frame > 0) {
                            image = DecodeFrame(loader, path, bytes, frame, &decode_error);
                        } else if (std::optional<LoadedImage> loaded =
                                       loader.Decode(path, bytes, &decode_error)) {
                            image = std::move(loaded->image);
                        }
                    } catch (const std::exception& exception) {
                        image.reset();
                        decode_error =
                            ImageLoader::Unexpected(path, LoadError::Stage::Decode, &exception);
                    } catch (...) {
                        image.reset();
                        decode_error =
                            ImageLoader::Unexpected(path, LoadError::Stage::Decode, nullptr);
                    }
                    PostCopy(generation, name, std::move(image), decode_error);
                },
                nullptr, memory);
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
    if (!preview_ && !IsBusy()) {
        panel_.EditSelectedName();
    }
}

void FileActions::NewFolder()
{
    if (preview_ || IsBusy() || !CanPasteHere()) {
        return;
    }
    const CreateFolderResult made =
        operations_.CreateFolder(navigator_.GetLocation().host, tr("New folder"));
    if (made.path.isEmpty()) {
        emit StatusMessage(
            tr("Cannot create a folder: %1").arg(WithAccessHint(made.reason, /*new_item=*/true)));
        return;
    }
    undo_.AddNewFolder(made.path);
    UpdateActions();
    // As the file managers do: selected, its name being edited.
    navigator_.Refresh(VfsPath{made.path, QString()});
    // Once listed, unless left before (M23: another folder's items were
    // listed, and the name of the item selected there was edited).
    connect(
        &navigator_, &ContentNavigator::ItemsReady, this,
        [this, path = made.path, location = navigator_.GetLocation()] {
            if (navigator_.GetLocation() != location) {
                return;
            }
            panel_.SelectItems({path});
            const VfsNode* current = panel_.GetCurrentNode();
            if (current != nullptr && current->path == VfsPath{path, QString()}) {
                panel_.EditSelectedName();
            }
        },
        Qt::SingleShotConnection);
}

std::optional<VfsPath> FileActions::NewFolderIn(const VfsPath& folder)
{
    if (IsBusy() || !folder.inner.isEmpty() || folder.host.isEmpty()) {
        return std::nullopt;
    }
    const CreateFolderResult made = operations_.CreateFolder(folder.host, tr("New folder"));
    if (made.path.isEmpty()) {
        emit StatusMessage(
            tr("Cannot create a folder: %1").arg(WithAccessHint(made.reason, /*new_item=*/true)));
        return std::nullopt;
    }
    undo_.AddNewFolder(made.path);
    UpdateActions();
    if (IsSameLocation(folder, navigator_.GetLocation())) {
        navigator_.Refresh(VfsPath{made.path, QString()});  // the thumbnails have it too
    }
    return VfsPath{made.path, QString()};
}

void FileActions::ShowItemInFileManager(const VfsPath& item)
{
    const std::optional<VfsPath> parent = VfsPath{item.host, QString()}.GetParent();
    const bool shown = parent ? operations_.ShowInFileManager(parent->host, {item.host})
                              : operations_.ShowInFileManager(item.host, {});
    if (!shown) {
        emit StatusMessage(tr("Cannot show the folder in the file manager"));
    }
}

void FileActions::Rename(const VfsPath& path, const QString& old_name, const QString& name)
{
    // The editor may have opened before another operation started.
    if (IsBusy()) {
        ui_.ShowRenameFailure(old_name,
                              tr("Another file operation is running. Try again once it is done."));
        return;
    }
    if (!path.inner.isEmpty()) {
        return;  // in an archive: cannot be renamed (M6-R2)
    }
    // While the archives in it are held off: a cover being read in it when
    // the rename starts makes it fail on Windows, and it is tried again once
    // they are closed (docs/milestones/M25-fixes-and-release.md, M24-R5).
    std::shared_ptr<ArchiveBackend::Hold> hold = HoldOff({path.host});
    // Once done below: the folder is being listed again (code review).
    const auto end_hold = qScopeGuard([this, &hold] {
        if (hold) {
            hold.reset();
            emit HoldEnded();
        }
    });
    RenameResult result = operations_.Rename(path.host, name);
    if (result.problem == RenameProblem::Failed && hold &&
        hold->WaitUntilClosed(kWaitForReadsWhileRenaming)) {
        result = operations_.Rename(path.host, name);
    }
    switch (result.problem) {
        case RenameProblem::None:
            if (result.new_path != path.host) {
                undo_.AddRename(path.host, result.new_path);
                // Undo enabled for it: in the modes of pages (the folder
                // tree's) nothing listed again tells it (M28.5-18).
                UpdateActions();
                emit PathMoved(path.host, result.new_path);
                // In the folder shown: listed again, it selected.
                const std::optional<VfsPath> parent =
                    VfsPath{result.new_path, QString()}.GetParent();
                if (parent && IsSameLocation(*parent, navigator_.GetLocation())) {
                    navigator_.Refresh(VfsPath{result.new_path, QString()});
                }
            }
            return;
        case RenameProblem::EmptyName:
            ui_.ShowRenameFailure(old_name, tr("A name cannot be empty."));
            return;
        case RenameProblem::InvalidName:
#ifdef Q_OS_WIN
            ui_.ShowRenameFailure(old_name,
                                  tr("A name cannot contain \\ / : * ? \" < > |, end with a dot, "
                                     "or be a reserved device name such as CON or NUL."));
#else
            ui_.ShowRenameFailure(old_name, tr("A name cannot contain /, or be . or .."));
#endif
            return;
        case RenameProblem::NameTaken:
            ui_.ShowRenameFailure(
                old_name, tr("There is already an item named \"%1\" here.").arg(name.trimmed()));
            return;
        case RenameProblem::Failed:
            ui_.ShowRenameFailure(old_name, WithAccessHint(result.reason));
            return;
    }
}

void FileActions::DeleteSelected()
{
    Delete(GetTargets());
}

void FileActions::DeleteItem(const VfsNode& item)
{
    Delete({item});
}

void FileActions::Delete(const QList<VfsNode>& given)
{
    // Never an item in an archive: its file is the whole archive (M6-R2).
    if (given.isEmpty() || IsBusy() || AnyInArchive(given)) {
        return;
    }
    // An item in a folder also deleted goes with it, asked about as part of
    // it (docs/milestones/M31-bug-fixes.md): the results of a search of the
    // subfolders.
    const QStringList outermost = FileTransfer::OutermostPaths(HostsOf(given));
    QSet<QString> left(outermost.cbegin(), outermost.cend());
    QList<VfsNode> items;
    for (const VfsNode& item : given) {
        if (left.remove(item.path.host)) {
            items << item;
        }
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
    // Never the location or a folder holding it (M28.5-18): the location may
    // have gone into one while it was asked (code review).
    QList<VfsPath> targets;
    for (const VfsNode& item : items) {
        targets << item.path;
    }
    if (HoldsLocation(targets)) {
        emit StatusMessage(
            tr("Cannot delete: this is the current location or one of its parent folders"));
        return;
    }
    // In the background: a large folder takes a while to delete for good,
    // and the trash takes a while per item (M6-R1).
    const QStringList paths = HostsOf(items);
    const QString folder = navigator_.GetLocation().host;
    auto result = std::make_shared<DeleteResult>();
    IFileSystemShell& shell = shell_;
    hold_ = HoldOff(paths);
    StartJob(
        [paths, use_trash, result, &shell](IJobControl& control) {
            *result = FileOperations(shell).Delete(paths, use_trash, &control);
        },
        use_trash ? tr("Move to %1").arg(TrashName()) : tr("Delete"),
        use_trash ? MovingToTrashText() : tr("Deleting %1"),
        [this, result, use_trash, folder] { OnDeleteFinished(*result, use_trash, folder); });
}

void FileActions::OnDeleteFinished(const DeleteResult& result, bool use_trash,
                                   const QString& folder)
{
    undo_.AddDeletion(result);  // not when deleted for good
    if (!result.failed.isEmpty()) {
        ui_.ShowDeleteFailures(result.failed, !use_trash);
    }
    if (!result.deleted.isEmpty()) {
        emit FoldersChanged(FoldersOf(result.deleted));
    }
    if (result.canceled) {
        emit StatusMessage(tr("Deleting was canceled"));
    }
    if (navigator_.GetLocation().host != folder) {
        return;  // another folder is shown since
    }
    // None of them here (the folder tree's, from elsewhere): nothing here is
    // listed again, its selection and scrolling kept; a folder shown that
    // held one gets its cover made again, as when moving (docs/milestones/
    // M31-bug-fixes.md).
    if (!result.deleted.isEmpty() && ItemsIn(result.deleted, folder).isEmpty()) {
        QList<VfsNode> held;
        for (const VfsNode& node : panel_.GetShownNodes()) {
            const auto in = [&node](const QString& path) {
                return IsAtOrIn(VfsPath{path, QString()}, node.path.host);
            };
            if (node.kind == NodeKind::Folder &&
                std::any_of(result.deleted.cbegin(), result.deleted.cend(), in)) {
                held << node;
            }
        }
        if (!held.isEmpty()) {
            panel_.RefreshThumbnails(held);
        }
        return;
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
    // In the thumbnails, of those the search shows: one it hides would end
    // the search (docs/milestones/M16.6-thumbnail-search.md, code review).
    // The page shown next is of the folder's.
    const QList<VfsNode> items = preview_ ? navigator_.GetItems() : panel_.GetShownNodes();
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
