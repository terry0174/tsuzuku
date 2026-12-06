#pragma once

#include <QString>

#include "diagnostics/LoadError.h"
#include "vfs/Vfs.h"
#include "vfs/VfsError.h"

namespace tsuzuku {

// What the user reads about a failed load (docs/milestones/M5-thumbnails.md,
// 錯誤與提示): the thumbnails' tooltips now, the error placeholder (M7) and
// the error list (M10) later.

// Why it failed, in the language of the interface: chosen from the reason, and
// for the read stage from what the file system said, e.g. "Access denied".
QString ReasonText(const LoadError& error);

// The format found in the header and the decoder, e.g.
// "JPEG · libjpeg-turbo 3.2.1"; empty when neither is known.
QString FormatAndDecoder(const LoadError& error);

// The library's message, or the system's when the file could not be read, in
// English as in the log; empty when there is none, or when it says no more
// than ReasonText() (the format of an encrypted RAR or 7z, a solid RAR 4).
QString Detail(const LoadError& error);
// The same for a folder or archive that cannot be listed: empty when it says
// no more than ListingErrorText() (the format of an archive encrypted or not
// supported, a solid RAR 4).
QString ListingDetail(const VfsError& error);

// Whether it failed on what this version does not support rather than on an
// error (docs/milestones/M17-rar-7z.md, M17-02): an encrypted page or
// archive, an archive format or compression method it cannot read, a solid
// RAR 4, an image format without a decoder (HEIC). They are drawn with an
// icon of their own ("unsupported"), not the error icon.
bool IsUnsupported(const LoadError& error);
bool IsUnsupported(const VfsError& error);

// Whether it failed on a limit rather than on an error (docs/milestones/
// M25-fixes-and-release.md, M25-02): an image of more pixels than the
// settings allow; a file or an archive's entry larger than is read, an
// archive with more entries or longer names than are read, or one needing a
// dictionary larger than the memory allowed (VfsError::Kind::TooLarge).
// Expected, they are drawn with an icon of their own ("too-large"), not the
// error icon.
bool IsTooLarge(const LoadError& error);
bool IsTooLarge(const VfsError& error);

// The icon of a failure, a name for ThemedIcon() (M25-02, the owner): the
// error icon ("image-error") only for what was not expected (a damaged
// file, one that is not an image or cannot be read, memory running out);
// for what is expected, an icon of its own: "unsupported" (IsUnsupported()),
// "too-large" (IsTooLarge()), and "image", the icon of an image being
// loaded, for what a file operation holds off for a moment
// (VfsError::Kind::Busy).
QString FailureIconName(const LoadError& error);
QString FailureIconName(const VfsError& error);

// The stage it failed in, e.g. "Decoding".
QString StageText(LoadError::Stage stage);

// Why a folder or archive cannot be listed, e.g. "Access denied": the
// thumbnail view's message, and why the folders beside cannot be gone to.
QString ListingErrorText(const VfsError& error);

// Why going to the next (step 1) or previous folder found none
// (docs/milestones/M10-progress-diagnostics.md, M9.5-R2): the end, a root,
// the folder above cannot be listed, or it does not list the folder any more.
QString SiblingNotFoundText(int step, const SiblingResult& result);

}  // namespace tsuzuku
