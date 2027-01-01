#pragma once

#include <QLocale>
#include <QString>

namespace tsuzuku {

// A file's size as the system's file manager writes it (R3-U12,
// docs/milestones/M33-interface-languages.md): 1024 bytes a KB, in KB, MB,
// GB or TB with two decimals, under 1 KB in bytes; the numbers in the
// locale's format.
QString FileSizeText(qint64 bytes, const QLocale& locale = QLocale());

}  // namespace tsuzuku
