# qtwayland-adwaita

Linux 版在 Wayland 上由程式自己畫的視窗外框（GNOME 的樣式）。Qt 的 adwaita 外框外掛的複本，深淺改為照程式的外觀（[M22](../../docs/milestones/M22-critical-fixes.md)，待處理清單 M21-R3）。

| 項目 | 內容 |
|------|------|
| 來源 | <https://github.com/qt/qtwayland> 的 `src/plugins/decorations/adwaita` |
| 版本 | Qt 6.12.1（tag `v6.12.1`） |
| commit | `966a42a19fcde2ff0cee3e0cd692237eef9bfb3d` |
| 授權 | `LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`（各檔案開頭）；Tsuzuku 以 LGPL-3.0 使用，與 Qt 的其他部分相同（`LGPL-3.0-only.txt`，qtwayland 的 `LICENSES/`；它補充的 GNU GPL 第 3 版是 repo 根目錄的 `LICENSE`） |
| 加入 | 2026-12-02，M22（負責人選的方案 A） |

## 為什麼要複本

Qt 的這個外掛只依桌面的設定服務（xdg-desktop-portal 的 `org.freedesktop.appearance` 的 `color-scheme`）決定深淺，不看程式的外觀；沒有這個服務時（例如 WSLg）一律淺色。Tsuzuku 預設深色，外框就與視窗內容不一致。

## 檔案與修改

- `qwaylandadwaitadecoration.cpp`、`qwaylandadwaitadecoration_p.h`、`main.cpp`：上游的檔案，修改的地方都有 `Tsuzuku:` 的註解：
  - 類別改名（`QWaylandAdwaitaDecoration` → `QWaylandTsuzukuDecoration`，外掛也是），記錄的分類改為 `tsuzuku.decoration`：與 Qt 自己的外掛（使用者仍可用 `QT_WAYLAND_DECORATION=adwaita` 選它）分得開
  - 外掛的鍵是 `tsuzuku`（`tsuzuku.json`，取代上游的 `adwaita.json`）。`ChooseQtPlatform()`（`src/core/QtPlatform.cpp`）在使用者沒有設定時把 `QT_WAYLAND_DECORATION` 設成它
  - 深淺：不讀設定服務的 `color-scheme`，改照程式的調色盤（`tsuzuku::IsDarkPalette()`：視窗文字比視窗亮就是深色，與 Qt 在 Windows 上決定標題列的方式相同）。調色盤改變時（`QEvent::ApplicationPaletteChange`，Qt 送給每個視窗）跟著改。深淺兩組顏色照舊是 GNOME 的
  - 按鈕的配置與標題的字型照舊向設定服務讀；沒有設定服務、或它沒有按鈕的配置時（例如 weston），配置成最小化、最大化、關閉（上游此時一個按鈕都沒有，M31.5）；沒有 D-Bus 的工作階段匯流排時立刻配置（查詢不會有回覆）。`updateTitlebarLayout()` 改為傳回配置是否有效
- `tsuzuku.json`：外掛的鍵
- `CMakeLists.txt`：外掛 `TsuzukuWaylandDecoration`（`libtsuzuku.so`）。只在 Linux、以 Qt 6.12 以上建置（`src/CMakeLists.txt`；較舊的 Qt 改用 Qt 的 adwaita，設定時警告），需要 Qt 的 DBus、Svg、WaylandClient 的私有標頭與 libwayland-client 的開發檔（`libwayland-dev`）。建置在程式旁邊的 `wayland-decoration-client`，AppImage 中在 `usr/plugins/wayland-decoration-client`（`cmake/Install.cmake`）：Qt 只在 Wayland 上載入它。不連結進程式：否則程式在 X11 上也需要 libwayland-client，AppImage 不帶它（M22 的程式碼審查）
- `LGPL-3.0-only.txt`：授權的全文，上游的檔案

用到 Qt 的私有 API（`QtWaylandClient/private`、`QtGui/private`）：Qt 的版本改變時要跟著更新。

## 更新（Qt 升級時）

1. 下載新版 Qt 的 tag 中 `src/plugins/decorations/adwaita` 的 `qwaylandadwaitadecoration.cpp`、`qwaylandadwaitadecoration_p.h`、`main.cpp`，與 `LICENSES/LGPL-3.0-only.txt`
2. 重新套用上面的修改（以 `Tsuzuku:` 註解的地方為準），比較上游在兩個版本之間的改變
3. 更新本檔的版本、commit 與日期，以及 `third_party/notices-linux.json` 的版本
4. 在 WSL 建置並執行全部測試；以 weston 看外框的深淺（M22 的工作紀錄）
