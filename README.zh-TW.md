# Tsuzuku

[English](README.md)

Windows 與 Linux 上看漫畫與圖片的程式，以 MangaMeeyaCE 為藍本重新製作。名稱取自日文「つづく」，也就是漫畫每話結尾的「未完待續」。

![資料夾中各卷的縮圖](docs/images/thumbnails-zh-TW.png)

![由右往左的雙頁](docs/images/preview-zh-TW.png)

## 功能

- **縮圖模式**：資料夾與壓縮檔的封面、讀到第幾頁、搜尋，以及常用的檔案操作
- **預覽模式**：單頁或雙頁、由右往左或由左往右、符合視窗或縮放，頁面滑桿顯示附近的頁；看完最後一頁接著下一卷
- **閱讀模式**：所有頁由上而下連續顯示，適合條漫
- **圖片**：JPEG、PNG、GIF、WebP、AVIF、JPEG XL、TIFF、BMP，動畫會播放
- **壓縮檔**：ZIP（CBZ）、RAR（CBR，含 RAR5）、7z（CB7）、TAR（CBT），其中的日文、中文、韓文檔名
- **快又省**：在背景解碼、預先載入，記憶體的用量在可以設定的上限內
- **說明出了什麼錯**：哪個檔案、什麼原因，顯示在畫面上並寫入記錄檔；Windows 上當機時留下傾印檔
- **不連網路**：不連線到網際網路、不蒐集任何資料；設定、歷史與記錄檔都只在你的電腦上
- 書籤、閱讀歷史、可以自訂的快速鍵與滑鼠按鍵、深色與淺色、英文、正體中文與簡體中文的介面（第一次執行照系統的語言）
- Windows 的可攜版

## 下載

從 [Releases](https://github.com/terry0174/tsuzuku/releases) 下載：

- **Windows** 10（1809 以上）與 11，64 位元：安裝檔（`…-windows-x64-setup.exe`）或可攜版（`…-windows-x64-portable.zip`）
- **Linux**：AppImage（`…-x86_64.AppImage`），glibc 2.35 以上的發行版（Ubuntu 22.04、Debian 12 以上）

不支援 macOS：只在 CI 中建置與測試，不發布。

每個檔案都可以確認來自這個 repo 的發布流程，見[確認下載的檔案](docs/USER_GUIDE.zh-TW.md#確認下載的檔案)。

安裝與使用的方式見[使用手冊](docs/USER_GUIDE.zh-TW.md)。

## 建置

需要 CMake 3.22 以上與 Ninja、支援 C++20 的編譯器（Windows 為 MSVC，Linux 為 GCC 或 Clang，macOS 為 Xcode）、Qt 6.8 以上（建議 6.12）與 [vcpkg](https://github.com/microsoft/vcpkg)；圖片與壓縮檔的函式庫由 vcpkg 自動編譯。各平台的步驟見 [docs/BUILD.md](docs/BUILD.md)。Windows 上依說明建立 `CMakeUserPresets.json` 後：

```powershell
scripts\build.cmd test    # 建置並執行單元測試
```

程式在 `build/dev/tsuzuku.exe`。

## 開發

程式由 AI（Claude Code）撰寫，負責人逐一驗收每個節點；規劃、流程與進度在 [docs](docs)：[project_plan.md](docs/project_plan.md)、[development_process.md](docs/development_process.md)、[roadmap.md](docs/roadmap.md)；給 AI 的規則與指令在 [CLAUDE.md](CLAUDE.md)。歡迎回報問題與提出建議，見[貢獻指南](CONTRIBUTING.zh-TW.md)。各版本的變更見 [CHANGELOG.md](CHANGELOG.md)。

## 授權

Copyright (C) 2026 terry0174

Tsuzuku 是自由軟體：你可以依自由軟體基金會發布的 GNU 通用公共授權條款（GNU General Public License）第 3 版，或（依你的選擇）之後的任何版本，再散布或修改它。全文見 [LICENSE](LICENSE)。

安裝檔與可攜版內含的第三方軟體（Qt 與圖片、壓縮檔的函式庫）各有自己的授權，列在隨程式的 `THIRD-PARTY-NOTICES.txt`，由 [tools/make-notices](tools/make-notices) 在打包時產生。
