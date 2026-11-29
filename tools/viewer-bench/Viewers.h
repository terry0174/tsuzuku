#pragma once

// The three viewers: copying them into the work folder with the settings
// they are measured with, and how to start them and which keys they take.

#include <QString>
#include <QStringList>

#include <optional>

#include "Desktop.h"
#include "ViewerBench.h"

namespace tsuzuku::viewer_bench {

// A viewer as measured: its copy in the work folder.
struct ViewerSetup {
    Viewer viewer = Viewer::Tsuzuku;
    QString name;     // as reported: its kind's, with the version when two are of a kind
    QString source;   // the folder given
    QString folder;   // the copy
    QString program;  // the copy's executable
    QString version;  // from its resources; empty when it has none
};

// Copies the viewer from source into the work folder, replacing an earlier
// copy, so that measuring changes nothing of the viewer's own folder or
// settings:
// - Tsuzuku: tsuzuku.exe, its DLLs, plugins and translations, portable
//   (portable.ini) with the default settings, so that a Tsuzuku already open
//   does not get the files, nor its history the test data;
// - MangaMeeyaCE: the folder with its settings (MangaMeeyaCE.ini), but one
//   page at a time, as the others (its automatic two pages show two of the
//   test data's upright pages at once);
// - Honeyview Portable: App\Honeyview with the settings of Data\Honeyview,
//   started without the portable launcher, which asks to run as an
//   administrator (a program cannot send keys to such a window);
// - Honeyview installed: its folder, portable, with its settings from the
//   registry beside it, so that measuring changes nothing of them;
// - both Honeyviews one page at a time, fitted in the window, as the others
//   (its Smart Double page shows two of the test data's pages at once).
// The copy is the work folder's folder of that name. Nothing, with error,
// when it cannot.
std::optional<ViewerSetup> PrepareCopy(Viewer viewer, const QString& source, const QString& work,
                                       const QString& name, QString* error);

// The program in the viewer's folder (before copying); empty when none.
QString SourceProgram(Viewer viewer, const QString& source);

// The programs that must not be running already while measuring: a viewer
// that keeps one window would show the files in the one already open.
QStringList ProgramNames(Viewer viewer);

// The arguments that open a path: the first image of the folder (all three
// then show the folder's other images too) or the ZIP.
QStringList OpenArguments(Viewer viewer, const QString& path);

// Whether the viewer can be started in its thumbnail mode: Tsuzuku only.
// Honeyview has none; MangaMeeyaCE's /viewmode 1 showed no thumbnails, given
// the folder or its first image, and the owner chose to leave it out.
bool HasThumbnailMode(Viewer viewer);
// The arguments that start in the thumbnail mode on a folder.
QStringList ThumbnailArguments(Viewer viewer, const QString& folder);
// Whether folders open in the thumbnail mode, or as usual (Tsuzuku's
// settings; the others take arguments).
bool SetThumbnailStart(const ViewerSetup& setup, bool thumbnails, QString* error);

// The keys that turn full screen on: F11, Alt+Enter; MangaMeeyaCE starts
// full screen as set, else Alt+Enter too.
Keys FullScreenKeys(Viewer viewer);

// The next page, the first and the last: the same for all three.
Keys NextPageKeys();
Keys FirstPageKeys();
Keys LastPageKeys();

}  // namespace tsuzuku::viewer_bench
