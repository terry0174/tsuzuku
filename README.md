# Tsuzuku

以 C++ 重製 MangaMeeyaCE 的跨平台漫畫閱讀器。名稱取自日文「つづく」，也就是漫畫每話結尾的「未完待續」。

> 目前可以開啟並瀏覽資料夾：縮圖模式先以系統圖示顯示，還不能看圖。規劃見 [docs/project_plan.md](docs/project_plan.md)，進度見 [docs/roadmap.md](docs/roadmap.md)。

## 建置

需要 CMake 3.22 以上與 Ninja、支援 C++20 的編譯器（Windows 為 MSVC，macOS 為 Xcode，Linux 為 GCC 或 Clang）、Qt 6.8 以上（建議 6.12）與 [vcpkg](https://github.com/microsoft/vcpkg)；圖片解碼與壓縮檔的函式庫由 vcpkg 自動編譯。三個平台的步驟見 [docs/BUILD.md](docs/BUILD.md)。支援 Windows 與 Linux；macOS 只確保可以建置、測試通過，不保證支援，也不發布。

Windows 上依說明建立 `CMakeUserPresets.json` 後，在專案的根目錄執行：

```powershell
scripts\build.cmd test    # 建置並執行單元測試
```

程式在 `build/dev/tsuzuku.exe`。

## 開發

程式由 AI（Claude Code）撰寫、負責人驗收，流程見 [docs/development_process.md](docs/development_process.md)；給 AI 的規則與指令在 [CLAUDE.md](CLAUDE.md)。

## 授權

Copyright (C) 2026 terry0174

Tsuzuku 是自由軟體：你可以依自由軟體基金會發布的 GNU 通用公共授權條款（GNU General Public License）第 3 版，或（依你的選擇）之後的任何版本，再散布或修改它。全文見 [LICENSE](LICENSE)。

安裝檔與可攜版內含的第三方軟體（Qt 與圖片、壓縮檔的函式庫）各有自己的授權，列在隨程式的 `THIRD-PARTY-NOTICES.txt`，由 [tools/make-notices](tools/make-notices) 在打包時產生。
