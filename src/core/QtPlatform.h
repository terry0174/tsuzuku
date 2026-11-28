#pragma once

namespace tsuzuku {

// The Qt platform the program starts with; call before the QApplication is
// made. On Linux X11 first (XWayland on a Wayland desktop), then Wayland,
// unless the user set QT_QPA_PLATFORM: the drags of the thumbnails and the
// bookmarks move a window of their own and grab the mouse, which Wayland does
// not let a program do (docs/milestones/M19-linux-cross-platform.md, 待確認
// 問題 4). Elsewhere Qt's own.
void ChooseQtPlatform();

}  // namespace tsuzuku
