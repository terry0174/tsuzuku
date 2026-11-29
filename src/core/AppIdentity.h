#pragma once

namespace tsuzuku {

// The program's application ID (docs/milestones/M20-packaging-release.md,
// Linux): the name of its .desktop file and icon on Linux (resources/linux),
// and the app_id of its windows on Wayland, by which the desktop finds that
// file for the icon and name in its taskbar (M19-R2). After the repository's
// address; never changed.
inline constexpr char kAppId[] = "io.github.terry0174.Tsuzuku";

// The program's names; call before the QApplication is made: the
// application name (which decides the standard data locations), the version,
// and the desktop file name (kAppId, Wayland's app_id).
void SetAppIdentity();

}  // namespace tsuzuku
