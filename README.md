# Tsuzuku

以 C++ 重製 MangaMeeyaCE 的跨平台漫畫閱讀器。名稱取自日文「つづく」，也就是漫畫每話結尾的「未完待續」。

> 目前完成程式的骨架（主視窗、設定、記錄檔），還不能看圖。規劃見 [docs/project_plan.md](docs/project_plan.md)，進度見 [docs/roadmap.md](docs/roadmap.md)。

## 建置

需要：

- CMake 3.22 以上與 Ninja
- 支援 C++20 的編譯器：Windows 為 MSVC（Visual Studio 2022 以上，或 Build Tools for Visual Studio），macOS 為 Xcode 15 以上，Linux 為 GCC 11 或 Clang 14 以上
- Qt 6.8 以上（建議 6.12 LTS），以官方線上安裝程式或 aqtinstall 安裝
- [vcpkg](https://github.com/microsoft/vcpkg)：以 git clone 取得，並把環境變數 `VCPKG_ROOT` 設為它的路徑

圖片解碼函式庫（libjpeg-turbo、libpng、libwebp、libavif、libjxl）與壓縮檔函式庫（libzip、libarchive）由 vcpkg 依 [vcpkg.json](vcpkg.json) 自動編譯。GIF、BMP、TIFF 由 Qt 解碼，其中 TIFF 需要 Qt Image Formats 模組。

### Windows

1. 安裝 MSVC 編譯器，以下兩者擇一：
   - **Build Tools for Visual Studio**（2022 以上）：只有編譯工具，沒有 Visual Studio 的編輯介面，搭配 VS Code 開發
   - **Visual Studio 2022 以上**：完整的開發環境

   安裝時勾選「使用 C++ 的桌面開發」，並確認包含「適用於 Windows 的 C++ CMake 工具」（內含 CMake 與 Ninja）。要以 clang-format 整理程式碼時，另外勾選「適用於 Windows 的 C++ Clang 編譯器」（C++ Clang Compiler for Windows）。
2. 安裝 Qt 的 MSVC 版本，並勾選 Qt Image Formats 模組。
3. 取得 vcpkg 並設定 `VCPKG_ROOT`（設定後要重新開啟 VS Code 或終端機）：

   ```powershell
   git clone https://github.com/microsoft/vcpkg C:\dev\vcpkg
   C:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics
   [Environment]::SetEnvironmentVariable('VCPKG_ROOT', 'C:\dev\vcpkg', 'User')
   ```

4. 在專案根目錄建立 `CMakeUserPresets.json`，把 `CMAKE_PREFIX_PATH` 改成實際的 Qt 安裝路徑。這個檔案只放個人設定，不進版控。`dev` 為 Debug 建置；`dev-release`（RelWithDebInfo）用於測量效能：

   ```json
   {
     "version": 3,
     "configurePresets": [
       {
         "name": "dev",
         "inherits": "windows-debug",
         "cacheVariables": { "CMAKE_PREFIX_PATH": "C:/Qt/6.12.0/msvc2022_64" }
       },
       {
         "name": "dev-release",
         "inherits": "windows-release",
         "cacheVariables": { "CMAKE_PREFIX_PATH": "C:/Qt/6.12.0/msvc2022_64" }
       }
     ],
     "buildPresets": [
       { "name": "dev", "configurePreset": "dev" },
       { "name": "dev-release", "configurePreset": "dev-release" }
     ],
     "testPresets": [
       { "name": "dev", "inherits": "test-defaults", "configurePreset": "dev" },
       { "name": "dev-release", "inherits": "test-defaults", "configurePreset": "dev-release" }
     ]
   }
   ```

5. 建置與測試，以下方式擇一：
   - **VS Code**：安裝 CMake Tools 與 C/C++ 擴充套件，選擇 `dev` 設定後建置；單元測試在「測試」面板執行。CMake Tools 會自動找到 Build Tools 或 Visual Studio，並設定好編譯環境
   - **Visual Studio**：開啟專案資料夾，選擇 `dev` 設定後建置
   - **命令列**：`scripts\build.cmd` 會自動載入 Visual Studio 的建置環境，在 PowerShell、cmd、Git Bash 中都能使用：

     ```powershell
     scripts\build.cmd build          # 建置
     scripts\build.cmd test           # 建置並執行單元測試
     scripts\build.cmd format         # 以 clang-format 整理程式碼
     ```

     第二個參數可以指定 preset，例如 `scripts\build.cmd test dev-release`。在「Developer PowerShell for VS」中，也可以直接使用 `cmake --preset dev`、`cmake --build --preset dev` 與 `ctest --preset dev`。

第一次設定時，vcpkg 會從原始碼編譯所有相依套件，需要一段時間；之後會直接使用快取。建置完成後執行 `build/dev/tsuzuku.exe`。在 VS Code 中可以直接除錯：CMake Tools 的偵錯指令會使用 C/C++ 擴充套件提供的 MSVC 偵錯器。

### macOS、Linux

步驟相同，另外要安裝 Ninja；`CMakeUserPresets.json` 改為繼承 `macos-debug` 或 `linux-debug`。所有設定見 [CMakePresets.json](CMakePresets.json)。

## 開發

程式由 AI（Claude Code）撰寫、負責人驗收，流程見 [docs/development_process.md](docs/development_process.md)；給 AI 的規則與指令在 [CLAUDE.md](CLAUDE.md)。
