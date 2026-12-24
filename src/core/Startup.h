#pragma once

#include <QString>

#include "core/ViewMode.h"

namespace tsuzuku {

// What the program opens when it starts without paths given (viewer.startup;
// docs/milestones/M30-startup-history.md, 設計重點 1): the welcome screen; the
// last location in the thumbnails (the default, as before M30); or the last
// location as it was shown: in its mode at its page, or in the thumbnails
// with the item chosen then chosen again. Paths given (opening with Tsuzuku
// from the file manager, the command line) come first.
enum class StartupOpen { Welcome, LastFolder, LastLocation };

// How the last location was shown as the program closed (viewer.
// last_location's mode, page_name, page_index and selected, 設計重點 1.2):
// the mode; in the preview and the reading modes the page, by its name, by
// its index (from 0) when renamed since; in the thumbnails, the name of the
// item chosen (empty for none).
struct LastView {
    ViewMode mode = ViewMode::Thumbnail;
    QString page_name;
    int page_index = 0;
    QString selected;

    friend bool operator==(const LastView&, const LastView&) = default;
};

}  // namespace tsuzuku
