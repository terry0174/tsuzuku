#pragma once

#include <QString>

namespace tsuzuku {

// A program to open files with (file_operations.external_programs;
// docs/milestones/M30-startup-history.md, 設計重點 4): its name in the menus
// and the settings, and the path of its executable (or of a shortcut to it
// on Windows).
struct ExternalProgram {
    QString name;
    QString path;

    friend bool operator==(const ExternalProgram&, const ExternalProgram&) = default;
};

}  // namespace tsuzuku
