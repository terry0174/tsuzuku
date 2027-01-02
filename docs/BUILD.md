# 建置說明

Tsuzuku 以 CMake 建置，相依套件由 vcpkg 編譯，Qt 另外安裝。本文說明 Windows、macOS、Linux 的建置步驟；CI（[.github/workflows/ci.yml](../.github/workflows/ci.yml)）也是依照這些步驟建置與測試。

## 支援的平台與需要的工具

| 平台 | 處理器 | 編譯器 |
|------|--------|--------|
| Windows 10（1809 以上）、Windows 11 | x64 | MSVC：Visual Studio 2022 以上，或 Build Tools for Visual Studio |
| macOS 13 以上（不保證支援） | Apple Silicon（arm64） | Xcode 15 以上 |
| Linux（Ubuntu 22.04 以上；CI 使用 24.04） | x64 | GCC 12 以上，或 Clang 18 以上（CI 建置過的最低版本） |

macOS 不保證支援：只確保可以建置、CI 的單元測試通過，不做實機測試，也不發布（2026-11-27 負責人）。

專案自己的程式碼有任何警告時建置失敗（CI 與開發時都是如此）。以比 CI 新的編譯器建置，遇到新增的警告而無法建置時，設定時加上 `-DTSUZUKU_WARNINGS_AS_ERRORS=OFF`：警告照常顯示，但不讓建置失敗（M20）。

三個平台都需要：

- CMake 3.22 以上與 Ninja
- Qt 6.12，含 Qt Image Formats 模組（TIFF 要用到）與 Qt SVG 模組（介面的圖示）
- [vcpkg](https://github.com/microsoft/vcpkg)：以 git clone 取得，並把環境變數 `VCPKG_ROOT` 設為它的路徑

雙三次與 Lanczos 的縮放使用 stb_image_resize2，放在 [third_party/stb_image_resize2](../third_party/stb_image_resize2)，隨專案一起編譯，不需要另外安裝（來源與更新的步驟見其中的 README）。圖片解碼函式庫（libjpeg-turbo、libpng、libwebp、libavif、libjxl）與壓縮檔函式庫（libzip、libarchive）由 vcpkg 依 [vcpkg.json](../vcpkg.json) 自動編譯，版本由其中的 `builtin-baseline` 固定；[vcpkg-ports](../vcpkg-ports) 中的 overlay 例外（libzip 更新到 1.12.1 並限制 LZMA 的視窗，libarchive 更新到 3.8.12 並加上 patch 限制 7z、xz 的字典與 7z 的檔頭、BCJ2 的子串流、檢查 RAR 不壓縮的項目的 CRC，liblzma 5.8.5 與 dav1d 1.6.0 是 vcpkg 的 port 換成版本基準還沒有的新版，libavif 加上 patch：影格的時間從上一次查到的位置接著找、限制項目的數量與 grid 每一格的大小）。第一次設定時要從原始碼編譯所有相依套件，視電腦效能需要 5–20 分鐘；之後使用 vcpkg 的快取。

Qt 以 [Qt 的線上安裝程式](https://www.qt.io/download-qt-installer)安裝（需要 Qt 帳號），選擇對應平台的 Qt 6.12，並勾選「Qt Image Formats」；Qt SVG 包含在預設的安裝中。CI 改用 [aqtinstall](https://github.com/miurahr/aqtinstall) 安裝，不需要帳號；Windows 版的 Qt 6.11 以後要用 3.3.0 之後的版本，見 ci.yml 中的說明。

## Windows

1. **安裝 MSVC**，以下兩者擇一：
   - **Build Tools for Visual Studio**（2022 以上）：只有編譯工具，沒有 Visual Studio 的編輯介面，搭配 VS Code 開發
   - **Visual Studio 2022 以上**：完整的開發環境

   安裝時勾選「使用 C++ 的桌面開發」，並確認包含「適用於 Windows 的 C++ CMake 工具」（內含 CMake 與 Ninja）。要以 clang-format 整理程式碼時，另外勾選「適用於 Windows 的 C++ Clang 編譯器」（C++ Clang Compiler for Windows）。
2. **安裝 Qt**：選擇「MSVC 2022 64-bit」，預設安裝在 `C:\Qt\6.12.1\msvc2022_64`。
3. **取得 vcpkg** 並設定 `VCPKG_ROOT`（設定後要重新開啟 VS Code 或終端機）：

   ```powershell
   git clone https://github.com/microsoft/vcpkg C:\dev\vcpkg
   C:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics
   [Environment]::SetEnvironmentVariable('VCPKG_ROOT', 'C:\dev\vcpkg', 'User')
   ```

4. **建立 `CMakeUserPresets.json`**：見[個人的 preset](#個人的-preset)。
5. **建置與測試**，以下方式擇一：
   - **VS Code**：安裝 CMake Tools 與 C/C++ 擴充套件，選擇 `dev` 設定後建置；單元測試在「測試」面板執行。CMake Tools 會自動找到 Build Tools 或 Visual Studio，並設定好編譯環境。除錯時，CMake Tools 的偵錯指令會使用 C/C++ 擴充套件提供的 MSVC 偵錯器
   - **Visual Studio**：開啟專案資料夾，選擇 `dev` 設定後建置
   - **命令列**：`scripts\build.cmd` 會自動載入 Visual Studio 的建置環境，在 PowerShell、cmd、Git Bash 中都能使用。要在專案的根目錄執行：

     ```powershell
     scripts\build.cmd build          # 建置
     scripts\build.cmd test           # 建置並執行單元測試
     scripts\build.cmd format         # 以 clang-format 整理程式碼
     scripts\build.cmd format-check   # 只檢查格式，不修改
     ```

     第二個參數可以指定 preset，例如 `scripts\build.cmd test dev-release`；之後的參數會交給 `ctest`（`test`）或 `cmake --build`（`build`），例如 `scripts\build.cmd test dev -R Settings` 只執行名稱含有 Settings 的測試。從 Git Bash 執行時寫成 `cmd //c "scripts\build.cmd test"`。在「Developer PowerShell for VS」中，也可以直接使用 `cmake --preset dev`、`cmake --build --preset dev` 與 `ctest --preset dev`。

程式在 `build\dev\tsuzuku.exe`。

`tsuzuku.exe` 開著時，Windows 不讓建置覆寫它，連結時會失敗（LNK1168）：先關閉程式再建置。不能關閉時，可以讓 Ninja 繼續建置其他目標，再執行已經建置好的測試（測試不使用 `tsuzuku.exe`）：

```powershell
scripts\build.cmd build dev -- -k 0   # -k 0：一個目標失敗時繼續建置其他的；結尾仍會回報 tsuzuku.exe 失敗
ctest --preset dev
```

`ctest` 在「Developer PowerShell for VS」中可以直接使用；在其他命令列中，以完整路徑執行 Visual Studio 附的 ctest：`<Visual Studio 的安裝位置>\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe`。

程式開著時再次執行 `tsuzuku.exe`，路徑會交給開著的程式，不會開新視窗（只開一個視窗；資料位置不同的程式，例如可攜版，各自一個）。`--screenshot`、`--help`、`--version` 不會交給開著的程式。

## macOS

不保證支援，只確保可以建置、測試通過（見「支援的平台與需要的工具」）。

1. **安裝 Xcode**（App Store），或只安裝命令列工具：`xcode-select --install`
2. **安裝 CMake 與 Ninja**，例如以 [Homebrew](https://brew.sh)：`brew install cmake ninja`
3. **安裝 Qt**：選擇「macOS」，預設安裝在 `~/Qt/6.12.1/macos`。
4. **取得 vcpkg** 並設定 `VCPKG_ROOT`：

   ```sh
   git clone https://github.com/microsoft/vcpkg ~/dev/vcpkg
   ~/dev/vcpkg/bootstrap-vcpkg.sh -disableMetrics
   echo 'export VCPKG_ROOT="$HOME/dev/vcpkg"' >> ~/.zshrc   # 之後重新開啟終端機
   ```

5. **建立 `CMakeUserPresets.json`**：見[個人的 preset](#個人的-preset)。
6. **建置與測試**：

   ```sh
   cmake --preset dev            # 設定（第一次會編譯相依套件）
   cmake --build --preset dev    # 建置
   ctest --preset dev            # 執行單元測試
   ```

程式在 `build/dev/src/tsuzuku.app`（執行檔只有 Windows 集中在建置資料夾的最上層），以 `open build/dev/src/tsuzuku.app` 執行。

## Linux

以 Ubuntu 24.04 為例：

1. **安裝編譯器與工具**：

   ```sh
   sudo apt install build-essential cmake ninja-build git curl zip unzip pkg-config nasm python3 \
     libgl1-mesa-dev libegl1-mesa-dev libxkbcommon-dev libfontconfig1-dev libwayland-dev libxcb-cursor0
   ```

   第一行是編譯工具：curl、zip、unzip 給 vcpkg 用，nasm 用來編譯 libjpeg-turbo 與 dav1d 的組合語言最佳化，python3 用來執行 dav1d 的建置工具 Meson。第二行是 Qt 需要的系統函式庫，其中 `libwayland-dev` 給程式自帶的 Wayland 視窗外框（[third_party/qtwayland-adwaita](../third_party/qtwayland-adwaita)，以 Qt 6.12 的私有標頭建置；程式需要 Qt 6.12 以上，較舊的 Qt 設定時就失敗）用，`libxcb-cursor0` 只有在 X11 下執行程式時才需要。
2. **安裝 Qt**：選擇「Desktop」（gcc_64），預設安裝在 `~/Qt/6.12.1/gcc_64`。
3. **取得 vcpkg** 並設定 `VCPKG_ROOT`：

   ```sh
   git clone https://github.com/microsoft/vcpkg ~/dev/vcpkg
   ~/dev/vcpkg/bootstrap-vcpkg.sh -disableMetrics
   echo 'export VCPKG_ROOT="$HOME/dev/vcpkg"' >> ~/.bashrc   # 之後重新開啟終端機
   ```

4. **建立 `CMakeUserPresets.json`**：見[個人的 preset](#個人的-preset)。
5. **建置與測試**：與 macOS 相同（`cmake --preset dev`、`cmake --build --preset dev`、`ctest --preset dev`）。

程式在 `build/dev/src/tsuzuku`，工具在 `build/dev/tools/` 下各自的資料夾（例如 `build/dev/tools/memory-check/tsuzuku-memory-check`；Windows 的都在 `build/dev/` 下）。

程式照 Qt 的選擇：有 Wayland 時優先用 Wayland（WSLg 也是），否則 X11；要用 X11 時設 `QT_QPA_PLATFORM=xcb`。Wayland 上的外框是 GNOME 的樣式（M19）。在 WSL 中以 Xvfb 截圖時要用 X11：`env -u WAYLAND_DISPLAY QT_QPA_PLATFORM=xcb xvfb-run -a ...`，否則程式連上 WSLg 的 Wayland，視窗出現在 Windows 的桌面上。

### 在 Windows 的 WSL 中

沒有 Linux 的電腦時，可以在 Windows 的 WSL2 中以 Ubuntu 24.04 建置與測試，以 WSLg 把程式的視窗顯示在 Windows 的桌面（M19；需要從 Microsoft Store 安裝的 WSL）。[scripts/wsl-setup.sh](../scripts/wsl-setup.sh) 照上面的步驟準備環境：建立使用者、安裝工具與中日文字型、以 aqtinstall 安裝 Qt（與 CI 相同）、取得 vcpkg（`vcpkg.json` 的 builtin-baseline），把這個 repo clone 到 Linux 的檔案系統（`~/tsuzuku`；在 `/mnt/c` 上建置很慢），並寫好 `CMakeUserPresets.json`（vcpkg 以只有 Release 的 triplet，同 CI）。重跑時只補缺的部分。在 repo 的資料夾以 PowerShell 執行：

```powershell
wsl --install Ubuntu-24.04 --no-launch --web-download
wsl -d Ubuntu-24.04 -u root -- bash scripts/wsl-setup.sh
wsl --manage Ubuntu-24.04 --set-default-user tsuzuku
```

建置與測試（第一次設定時 vcpkg 編譯相依套件，約 15 分鐘；環境全部約 5 GB）：

```powershell
wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- cmake --preset dev
wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- cmake --build --preset dev
wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- ctest --preset dev
```

- Windows 這邊 commit 之後同步：`wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- git pull --ff-only`（`origin` 是 Windows 的 repo）
- 執行：`wsl -d Ubuntu-24.04 -- ~/tsuzuku/build/dev/src/tsuzuku`
- `wsl` 的 `--` 之後的指令會再經過 Linux 的 shell：`$` 會被展開，含變數的指令寫成腳本檔再執行

## 個人的 preset

各平台的建置設定（產生器、建置資料夾、vcpkg、triplet）定義在 [CMakePresets.json](../CMakePresets.json)。Qt 的安裝路徑因人而異，放在專案根目錄的 `CMakeUserPresets.json`；這個檔案只放個人設定，不進版控。

`dev` 為 Debug 建置，平時開發用；`dev-release`（RelWithDebInfo）用於測量效能。以 Windows 為例：

```json
{
  "version": 3,
  "configurePresets": [
    {
      "name": "dev",
      "inherits": "windows-debug",
      "cacheVariables": { "CMAKE_PREFIX_PATH": "C:/Qt/6.12.1/msvc2022_64" }
    },
    {
      "name": "dev-release",
      "inherits": "windows-release",
      "cacheVariables": { "CMAKE_PREFIX_PATH": "C:/Qt/6.12.1/msvc2022_64" }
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

其他平台改 `inherits` 與 `CMAKE_PREFIX_PATH`：

| 平台 | `inherits` | `CMAKE_PREFIX_PATH`（Qt 的預設安裝路徑） |
|------|-----------|------------------------------------------|
| Windows | `windows-debug`、`windows-release` | `C:/Qt/6.12.1/msvc2022_64` |
| macOS | `macos-debug`、`macos-release` | `$env{HOME}/Qt/6.12.1/macos` |
| Linux | `linux-debug`、`linux-release` | `$env{HOME}/Qt/6.12.1/gcc_64` |

Windows 的 preset 用 vcpkg 的 `x64-windows`；[vcpkg-triplets/x64-windows.cmake](../vcpkg-triplets/x64-windows.cmake) 是同名的 overlay，內容同 vcpkg 的，再加上 Control Flow Guard 與 CET 相容，同發布用的 `x64-windows-release`（M32）：本機試的程式與發布的一樣。triplet 改了之後，第一次設定時相依套件全部重新建置（約 20 分鐘），之後由 vcpkg 的快取取用。

`test-defaults` 讓失敗的測試印出完整的輸出。測試以 Qt 的 offscreen 模式執行，不會開出視窗（設定在 [tests/CMakeLists.txt](../tests/CMakeLists.txt)）。

## 更新相依套件

更新 vcpkg 的版本基準（[vcpkg.json](../vcpkg.json) 的 `builtin-baseline`；CI 的 `VCPKG_COMMIT` 要相同）或 [vcpkg-ports](../vcpkg-ports) 中的 overlay 之後（M18.4）：

1. 本機的 vcpkg 更新到含新版本基準的 commit：port 會用到 vcpkg 本身的 scripts。`scripts\vcpkg-tool-metadata.txt` 的工具版本改變時，再執行一次 bootstrap

   ```powershell
   git -C $env:VCPKG_ROOT pull
   ```

2. 更新前就設定過的建置資料夾，刪除其中的 `CMakeCache.txt` 再建置：相依套件改了函式庫的檔名時（例如 zlib 1.4 在 Windows 上改為 `libz.lib`），CMake 的快取還記著舊的路徑，連結時找不到。vcpkg 的套件不會因此重新編譯

   ```powershell
   Remove-Item build\dev\CMakeCache.txt
   scripts\build.cmd build
   ```

3. 只改了 overlay 時，先執行 `scripts\build.cmd configure`：建置時只有 `vcpkg.json` 改變才會重新設定、執行 vcpkg。更新有 overlay 的函式庫時，overlay 中的 patch 要在新版上重新套用並確認；libavif 的 `image-timing-cursor.patch` 改的是時間表在記憶體中的查詢（M24），`limit-items.patch`、`limit-extents.patch` 改的是項目的建立，`limit-tile-size.patch` 改的是每一格解碼的大小與每一格交給 dav1d 的尺寸上限（M31），上游改了那幾段時要重新檢查。另外，程式取 TAR 的名稱依賴 libarchive 保存名稱的方式（pax 的名稱以寬字元保存、ustar 的以位元組保存，M24 的 `TarUnicodeName()`），更新 libarchive 後確認 `test_LibarchiveReader` 的名稱測試仍通過
4. 以解碼檢查工具比對更新前後的解碼結果：測試的參考圖有容許誤差，通過不代表結果相同。更新前、後各對測試圖片集（`tests\images`）與測試資料夾（壓縮檔、動畫）執行一次 `tsuzuku-decode-check -r --frames --png <資料夾> --csv <檔案>`，比較兩次的 PNG（以 Qt 寫出，不受相依套件影響，結果相同時逐位元組相同）與 CSV（排除耗時的欄位與解碼器名稱中的版本）。比對的範圍與方式見 [M18.4-dependency-update.md](milestones/M18.4-dependency-update.md)

更新 Qt 之後（CI 的 `QT_VERSION`、本機與 WSL 的 Qt）：Linux 版自帶的 Wayland 視窗外框 [third_party/qtwayland-adwaita](../third_party/qtwayland-adwaita) 是 Qt 的外掛的複本，用到 Qt 的私有 API，照它的 README 換成新版 Qt 的原始碼並重新套用修改（M22）

## 工具

工具與程式一起建置（CMake 選項 `TSUZUKU_BUILD_TOOLS`，預設開啟），放在與程式相同的資料夾。

### 解碼檢查工具

以與程式相同的方式解碼一個資料夾中的所有圖片，列出結果，用來檢查自己的收藏或比對其他看圖軟體。也可以給一個壓縮檔（ZIP、CBZ），檢查其中所有資料夾的圖片。只讀取，不會改動任何檔案。

```powershell
build\dev\tsuzuku-decode-check.exe D:\漫畫 --recursive
build\dev\tsuzuku-decode-check.exe D:\漫畫 -r --png "$env:TEMP\decoded" --csv "$env:TEMP\report.csv"
build\dev-release\tsuzuku-decode-check.exe D:\漫畫\某一本 --thumbnail 200
build\dev-release\tsuzuku-decode-check.exe D:\漫畫\某一本 --page 1920x1080
build\dev-release\tsuzuku-decode-check.exe D:\漫畫\某一本 --page 1920x1080 --interpolation lanczos --png "$env:TEMP\lanczos"
build\dev-release\tsuzuku-decode-check.exe "$env:TEMP\tsuzuku-test\animation" --frames --page 1920x1080 --png "$env:TEMP\frames" --csv "$env:TEMP\frames.csv"
```

| 選項 | 作用 |
|------|------|
| `--recursive`、`-r` | 包含子資料夾，以及資料夾中的壓縮檔 |
| `--png <資料夾>` | 把轉正、轉成 sRGB 的結果存成 PNG，保留原本的資料夾結構；檔名是原檔名加上 `.png` |
| `--csv <檔案>` | 完整的報表（UTF-8，Excel 可以直接開啟） |
| `--max-megapixels <數值>` | 像素上限，單位是百萬像素（預設 100） |
| `--threads <數值>` | 同時解碼的數量（預設每個處理器一個） |
| `--thumbnail <像素>` | 以縮圖模式的方式解碼：縮小到放得進這個大小的正方形（JPEG、WebP 在解碼時直接縮小），耗時包含縮放；`--png` 存出的是縮圖。用來量測產生縮圖的速度 |
| `--page <寬>x<高>` | 以預覽模式顯示一頁的方式解碼：符合這個大小的視窗（螢幕的像素，例如 `1920x1080`），頁面小於原圖的一半時 JPEG、WebP 在解碼時直接縮小，耗時包含縮放；`--png` 存出的是畫面上的頁面，CSV 多了頁面的寬高。不能與 `--thumbnail` 一起用。用來量測翻頁時解碼一頁的速度 |
| `--interpolation <名稱>` | 與 `--page` 一起用：頁面的內插演算法，`auto`（預設）、`nearest`、`bilinear`、`bicubic`、`lanczos`，與 settings.json 相同。最近鄰、雙線性放大時，程式在繪製時縮放，工具則為了存出 PNG 以同樣的演算法縮放整頁，耗時是這次縮放的時間。摘要的最後一行註明演算法。換不同的演算法各執行一次，比較存出的 PNG 與耗時（M11） |
| `--frames` | 依預覽模式播放的方式解出動畫的每一格（一次一格、依序）；加上 `--page` 時，依預覽模式的規則先縮放（縮小，或以自動、雙三次、Lanczos 放大）。動畫那一列後面加上影格數、總時間、平均與最長的一格、影格佔的記憶體，摘要加上動畫與影格的統計，CSV 最後多了四欄；`--png` 另外把每一格存成 `原檔名.001.png` 起的檔案。不能與 `--thumbnail` 一起用。用來檢查動畫的每一格，以及量測播放時解碼一格的速度（M12） |

每個檔案一列：結果（OK、WARNING、ERROR）、依檔頭判斷的格式、尺寸（圖片本身的，加上 `--thumbnail` 時也是）、方向、色彩、解碼耗時、檔名，以及警告或錯誤的原因；最後列出統計。結束代碼：全部解碼成功為 0，有檔案失敗為 1，輸入或輸出無法使用為 2。只檢查副檔名屬於支援格式的檔案。壓縮檔內的圖片把壓縮檔當成資料夾，例如 `第01卷.zip\第1話\001.jpg`（`--png` 也存在這個位置）；無法開啟的壓縮檔自己一列，說明原因。量測速度時用 Release 建置（`build\dev-release`），Debug 建置的解碼慢數倍。

### 記憶體的量測工具

以程式本身的視窗跑一段操作（情境），每 20 毫秒記錄記憶體，與記憶體的預算比較（[M18.5-memory.md](milestones/M18.5-memory.md)）。視窗只在記憶體中繪製，不會出現在桌面；設定是預設值，放在暫存資料夾（可攜版），不會讀寫使用者的設定與資料。量的是「程式」：認可大小（程式向系統要的記憶體，Windows 的 private bytes）減去三個可以設定的快取（頁面、縮圖、solid 壓縮檔；頁面快取包含切換資料夾時正在背景釋放的頁）。預算是平常（整段操作的中位數）128 MB 以內、峰值 256 MB 以內：剛開啟資料夾的一瞬間這類短暫的高峰算峰值，不算平常。量測時用 Release 建置。

```powershell
build\dev-release\tsuzuku-memory-check.exe session "$env:TEMP\tsuzuku-test"
build\dev-release\tsuzuku-memory-check.exe soak "$env:TEMP\tsuzuku-test"
build\dev-release\tsuzuku-memory-check.exe thumbs "$env:TEMP\tsuzuku-test\memory\large-png"
build\dev-release\tsuzuku-memory-check.exe original "$env:TEMP\tsuzuku-test\memory\large-png\01.png" --timeline "$env:TEMP\large.csv"
build\dev-release\tsuzuku-memory-check.exe thumbs "$env:TEMP\tsuzuku-test\10000-images" --thumbnail-mb 4096 --limit-mb 512 --keep
```

| 情境 | 操作 |
|------|------|
| `idle` | 開著視窗，沒有開啟任何位置 |
| `thumbs <資料夾> [秒]` | 縮圖模式，捲到最後，再等幾秒（預設 12） |
| `preview <路徑> [頁數]` | 預覽模式，一頁一頁翻（預設 40） |
| `jump <路徑>` | 預覽模式：翻 5 頁、跳到最後一頁、再回第一頁 |
| `double <路徑> [頁數]` | 預覽模式的雙頁，一頁一頁翻（預設 20） |
| `reading <路徑> [頁數]` | 閱讀模式，往下讀（預設 40） |
| `original <圖片>` | 預覽模式，先符合視窗，再以 100% 顯示 |
| `animation <檔案> [毫秒]` | 預覽模式播放動畫（預設 8000） |
| `browse <路徑> [頁數]` | 預覽模式，快速連續翻頁（預設 400） |
| `session <測試資料夾>` | 一段典型的操作：縮圖、預覽翻頁、閱讀模式、回到縮圖、ZIP、solid 7z、動畫、閒置（測試資料夾見下一節） |
| `soak <測試資料夾> [輪數]` | 長時間操作：`session` 的步驟縮短（每段 10 頁、動畫 2 秒），反覆幾輪（預設 20，每輪約 18 秒）；每一輪從 `history` 的縮圖開始，回到它、休息 3 秒時記下程式用的量。第一輪是暖身（字型、圖示、Qt 自己的快取在這時候建立），之後每一輪結束時的量不應一直增加 |

| 選項 | 作用 |
|------|------|
| `--timeline <檔案>` | 每一筆記錄寫成 CSV：毫秒、哪一段、認可大小、工作集、三個快取、程式（MiB）；程式當掉時也留著 |
| `--limit-mb <數值>` | 讓程式最多只能要這麼多記憶體（Windows 的 Job Object），模擬記憶體不足；Linux 上沒有作用，見下面的 cgroup |
| `--page-mb <數值>`、`--thumbnail-mb <數值>` | 頁面快取、縮圖快取的上限 |
| `--decode-mb <數值>` | 解碼的記憶體（同時解碼的圖片合計的預算，預設 128） |
| `--threads <數值>` | 解碼的執行緒數（0：每個處理器一個） |
| `--window <寬>x<高>` | 視窗的大小（預設 1920x1040） |
| `--keep` | 保留資料夾（設定、記錄檔、當機的傾印檔），開始時印出位置 |

每到一個檢查點印一列：程式與認可大小的現在值與峰值、工作集、三個快取。最後是每一段與整段的摘要：秒數、程式的中位數、90 百分位與峰值、超過 128 與 256 MB 的秒數、認可大小的峰值、結束時的快取，以及以整段判斷的預算。`soak` 另外列出每一輪結束時程式用的量、第二輪到最後一輪的增加，以及判斷：每兩輪之間增加的斜率取中位數（Theil–Sen，單獨一輪偏高或偏低不影響），每一輪超過 0.5 MiB 時為「一直增加」（keeps growing）。結束代碼：符合預算（`soak` 也沒有一直增加）為 0，超過為 1，參數錯誤為 2，情境無法完成（路徑不存在、等待逾時）為 3；程式在 `--limit-mb` 之下當掉時是 Windows 的例外代碼，記錄檔與傾印檔在 `--keep` 印出的資料夾。Linux 量的是使用中的私人記憶體（`/proc/self/status` 的 RssAnon 加 VmSwap：Linux 不預先認可）；macOS 不支援；`--limit-mb` 只有 Windows。

Linux 上以 cgroup 限制記憶體，不准用 swap（超過時系統結束程式，M19）。在 WSL 中從 repo 的資料夾執行：

```bash
sudo systemd-run --quiet --scope -p MemoryMax=300M -p MemorySwapMax=0 \
    sudo -u "$USER" env QT_QPA_PLATFORM=offscreen \
    build/dev-release/tools/memory-check/tsuzuku-memory-check session <測試資料夾>
```

### 效能對照的工具

在這台電腦的畫面上，以相同的測試資料比較 Tsuzuku、MangaMeeyaCE 與 Honeyview 顯示頁面的速度（[M19.5-quality.md](milestones/M19.5-quality.md)）：依序啟動每個程式、按下它的鍵，以 Windows 的桌面複製（Desktop Duplication）取得畫面的每一次更新與時間，判斷每一頁何時畫完，同時記錄程式的記憶體。畫面只在記憶體中比對，不存檔。只有 Windows。量測時程式的視窗會出現在桌面、按鍵自動送出，期間不能操作滑鼠與鍵盤：一操作就停止，已量到的仍寫出。

```powershell
build\dev-release\tsuzuku-viewer-bench.exe --data "$env:TEMP\tsuzuku-test" --mangameeya "<MangaMeeyaCE 的資料夾>" --honeyview "<Honeyview Portable 的資料夾>"
build\dev-release\tsuzuku-viewer-bench.exe --data "$env:TEMP\tsuzuku-test" --honeyview "<Honeyview Portable 的資料夾>" --honeyview "C:\Program Files\Honeyview" --quick
```

- **以複本執行**（`build\scratch\viewer-bench`），程式原本的資料夾與設定不會改變。Tsuzuku 是工具旁邊的（同一次建置），可攜版、預設設定，開著的 Tsuzuku 不受影響；MangaMeeyaCE 用它的設定，只改為單頁；Honeyview 的可攜版用 `Data\Honeyview` 的設定，直接執行 `App\Honeyview` 中的程式（可攜版的啟動程式要求系統管理員的權限，一般權限的程式不能送按鍵給它）；安裝版複製程式的資料夾，設定從登錄檔（`HKCU\Software\Honeyview`）寫成複本旁邊的 `setting.ini`，以可攜模式執行，不改動登錄檔；兩者都改為單頁、符合視窗（Honeyview 的 Smart Double page 一次顯示兩頁）。`--honeyview` 可以給兩次，比較兩個版本，報告中以版本區分（例如 Honeyview 5.32、Honeyview 5.53）。MangaMeeyaCE、Honeyview 要先關閉
- **測試資料**：`make-test-folders.ps1` 的 `1000-images`（從 `0001.jpg` 開啟，三個程式都會一起讀入同資料夾的其他圖片）與 `archive-pages.zip`
- **項目**：開啟（啟動到第一頁畫完，5 次；先跑一次，讓檔案進入系統的快取，不算）、翻頁（→，100 頁；按下後至少 0.5 秒才按下一次）、按住（從第一頁依 Windows 的鍵盤重複速度按住 → 3 秒，3 次：前進了幾頁、畫面換了幾頁、放開後多久停下）、最後一頁（從第一頁按 End，5 次）、縮圖（以縮圖模式開啟資料夾：只有 Tsuzuku；Honeyview 沒有縮圖模式，MangaMeeyaCE 以命令列開啟時不顯示縮圖）。翻頁、按住、最後一頁在全螢幕量（F11；Alt+Enter），開啟與縮圖照各自啟動時的狀態（第一次之後是最大化或全螢幕）
- **畫完**：畫面切成 40 像素的格子，比對每一格。按鍵之後畫面不再改變（容許 2% 的格子變化，例如頁碼、游標）達 0.5 秒時結束（開啟與縮圖是 1.5 秒），畫完的時間是畫面開始保持不變的那一次更新。翻頁要換成另一頁才算：以約畫面高度九分之一的區塊比較亮度，3 個以上的區塊差超過 10（同一頁換一種濾鏡重畫不算）。按住時以同樣的方式數畫面換了幾頁。翻頁時記下每一頁畫完的畫面，之後以它判斷畫面是第幾頁：按住前進了幾頁、Home 是否回到第一頁。視窗標題有頁碼的（Honeyview）已經在第一頁時不按 Home（試跑時 Honeyview 在資料夾的第一頁按 Home，跳到了最後一頁）。判斷是第幾頁時容許 8% 的格子不同（頁上的訊息），測試資料的頁與頁之間至少 14% 不同。沒有完成的，附註寫出最後一次變化的時間、最後一秒變化的範圍、結束時與按鍵前的差異與視窗的標題
- **結果**在 `build\scratch\viewer-bench\results\<日期時間>`：`summary.txt`（環境、各項的中位數與 90 百分位、記憶體、附註）與 `results.json`（每一次的數字）

| 選項 | 作用 |
|------|------|
| `--data <資料夾>` | 測試資料夾（必要） |
| `--tsuzuku <資料夾>` | `tsuzuku.exe` 所在的資料夾（預設：工具所在的資料夾） |
| `--mangameeya <資料夾>` | `MangaMeeyaCE.exe` 所在的資料夾；沒有時不量 |
| `--honeyview <資料夾>` | Honeyview 的資料夾：可攜版（有 `App\Honeyview`）或安裝版；可以給兩次；沒有時不量 |
| `--work <資料夾>` | 複本與結果的位置（預設：工具所在資料夾的 `..\scratch\viewer-bench`） |
| `--tests <項目,...>` | 要量的項目：`open`、`turn`、`hold`、`last`、`thumbs`（預設全部） |
| `--turns <數值>` | 翻頁的頁數（預設 100） |
| `--repeat <數值>` | 開啟、最後一頁與縮圖的次數（預設 5） |
| `--holds <數值>`、`--hold-s <數值>` | 按住的次數（預設 3）與秒數（預設 3：重複最快時約 76 次，在翻過的 100 頁內，才知道前進到第幾頁） |
| `--start-s <數值>` | 開始前等待的秒數（預設 10） |
| `--quick` | 試跑用：20 頁、2 次、按住 1 次 1 秒 |
| `--prepare-only` | 只建立複本，列出會執行的命令，不啟動程式 |
| `--verbose-log` | Tsuzuku 寫除錯的記錄（`--verbose`）：啟動的每一步、每一頁的時間，在複本的 `data\logs`；找出較慢的項目時間花在哪裡 |

結束代碼：完成為 0，有項目沒有完成為 1，參數錯誤為 2，無法執行（找不到測試資料或程式、無法擷取畫面）為 3，因為操作了滑鼠或鍵盤而停止為 4。

### 驗收用的測試資料

[scripts/make-test-folders.ps1](../scripts/make-test-folders.ps1) 在 `$env:TEMP\tsuzuku-test` 建立各節點驗收用的資料夾（M3 的排序、Unicode 檔名、無法存取、一萬個檔案；M5 的 1,000 張漫畫頁、一萬張的硬連結與資料夾封面的各種情況；M9 的壓縮檔；M10 的閱讀歷史與錯誤清單；M11 的內插演算法測試圖；M12 的動畫），內容見腳本開頭的說明。產生約 7 分鐘、2 GB；M12 的動畫由建置出的測試圖片產生工具寫出，要先建置（`scripts\build.cmd build`）；`-Remove` 刪除，`-PagesOnly -Path <資料夾>` 只產生 1,000 張頁面（例如在 HDD 上量測）。`-Memory` 另外產生記憶體量測的極端情境（`memory`：12 張 6000×9000 的 PNG、800×80000 的長條圖，以及預設壓縮與字典 256 MB 的 solid 7z 各 8 個；7z 要安裝 7-Zip）。

```powershell
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Memory
powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Remove
```

### 分析當機的傾印檔

程式在 Windows 上當機時，在記錄檔的資料夾（「說明 → 開啟記錄檔資料夾」）留下 `tsuzuku-<日期>-<時間>.dmp`，記錄檔的最後一行說明原因與位置（見 [M10](milestones/M10-progress-diagnostics.md) 的「當機傾印」）。分析時要有**同一次建置**的 PDB：自己的建置是 `build\dev\tsuzuku.pdb`；發布的版本是 GitHub Release 中同一個版本的 `Tsuzuku-<版本>-windows-x64-symbols.zip`（程式與 vcpkg 的 DLL 的 PDB，M20），解壓縮到一個資料夾，把它加進符號路徑：

- **WinDbg**（Microsoft Store 的「WinDbg」，免費）：「File → Open dump file」開啟傾印檔，再輸入

  ```
  .sympath+ C:\…\tsuzuku\build\dev
  .reload
  !analyze -v
  ```

  `!analyze -v` 顯示當機的執行緒與呼叫堆疊（有 PDB 時含原始檔與行號）；`~*k` 列出每個執行緒的堆疊
- **Visual Studio**：「檔案 → 開啟 → 檔案」開啟傾印檔，在摘要頁設定符號路徑（加上 PDB 所在的資料夾），再選「以僅限原生的方式偵錯」
- 測試用的當機：`build\dev\tsuzuku.exe --crash access`（或 `stack`、`abort`、`exception`），視窗出現約 1 秒後當機
- **Linux**：程式不寫傾印，當機由系統記錄（例如 systemd-coredump：`coredumpctl gdb`）。AppImage 中的程式不含除錯資訊，發布的版本另有 `Tsuzuku-<版本>-x86_64-symbols.tar.xz`，其中的 `tsuzuku.debug` 以 gdb 的 `symbol-file tsuzuku.debug` 載入（程式記著它的名稱與 build ID）

### 測試圖片集的產生工具

`tsuzuku-make-test-images` 重新產生 [tests/images](../tests/images)，用法見那裡的 README.md。另外兩種用法寫出 M12 的動畫，不改動測試圖片集：

```powershell
build\dev\tsuzuku-make-test-images.exe --animations "$env:TEMP\animation"
build\dev-release\tsuzuku-make-test-images.exe --measure-animations "$env:TEMP\measure"
```

`--animations` 寫出驗收用的動畫（`make-test-folders.ps1` 建立 `animation` 時呼叫，內容見 [M12](milestones/M12-animation.md) 的驗收清單）；`--measure-animations` 寫出量測用的 500 × 500、60 格的 GIF 與 1280 × 720、120 格的 WebP。號碼以筆畫畫出，不用字型，每次產生的檔案相同。Debug 建置寫出驗收用的動畫約 2 分鐘，Release 約 7 秒。

### README 的截圖

README 的截圖（[docs/images](images)，M20）由 [scripts/make-screenshots.sh](../scripts/make-screenshots.sh) 在 Linux 或 WSL 中產生：`tsuzuku-make-test-images --demo` 畫出 15 卷示範用的漫畫（不存在的漫畫，只用圖形，每次相同），放在 `~/Manga` 與 `~/漫畫`（位址列顯示這個路徑；已經存在時腳本拒絕執行，結束時刪除），以虛擬的 X 伺服器截取英文與中文的縮圖模式與預覽模式。設定、閱讀歷史與快取寫在暫存資料夾，不動到自己的。介面改變時重新產生並 commit：

```bash
cmake --build --preset dev-release --target tsuzuku tsuzuku-make-test-images
bash scripts/make-screenshots.sh build/dev-release
```

位址列顯示家目錄的路徑，使用者名稱會出現在截圖中：以 `wsl-setup.sh` 建立的使用者是 `tsuzuku`，不含個人的名稱。

### 程式的圖示

視窗的圖示是 [resources/icons/tsuzuku.svg](../resources/icons/tsuzuku.svg)；Windows 執行檔的圖示 [resources/windows/tsuzuku.ico](../resources/windows/tsuzuku.ico) 由它產生（16、20、24、32、40、48、64 像素的點陣圖與 256 像素的 PNG，M20），版本資訊在 [resources/windows/tsuzuku.rc.in](../resources/windows/tsuzuku.rc.in)。改了 SVG 之後重新產生並 commit，`test_MakeIcons` 會檢查兩者一致：

```powershell
build\dev\tsuzuku-make-icons.exe resources\icons\tsuzuku.svg resources\windows\tsuzuku.ico
```

### 第三方授權說明

安裝檔與可攜版內含的 `THIRD-PARTY-NOTICES.txt`（M20）由 `tsuzuku-make-notices` 產生，打包的腳本會執行它：Qt 與它內含的第三方程式碼取自 Qt 安裝的 SBOM（`<Qt>/sbom`），vcpkg 的套件取自各套件的 `copyright` 檔，另外加上 [third_party/notices.json](../third_party/notices.json) 列的；Qt 的第三方程式碼用到的授權全文在 [resources/licenses](../resources/licenses)。單獨產生：

```powershell
build\dev\tsuzuku-make-notices.exe --output "$env:TEMP\THIRD-PARTY-NOTICES.txt" --vcpkg build\dev\vcpkg_installed\x64-windows --qt-sbom C:\Qt\6.12.1\msvc2022_64\sbom --qt-version 6.12.1 --licenses resources\licenses --components third_party\notices.json
```

更新 Qt 或相依套件之後，`test_MakeNotices` 以這次建置的 Qt 與 vcpkg 產生一次，缺少授權的全文時失敗（補法見 resources/licenses 的 README）。這個測試與打包都需要 Qt 安裝中的 SBOM（`<Qt>/sbom`）：Qt 的線上安裝程式與 aqtinstall 裝的都有，發行版套件庫的 Qt 沒有，以它建置時這個測試失敗（M20 交付前的程式碼審查；照專案的規則不略過測試）。

## 模糊測試

以 libFuzzer 與 AddressSanitizer 測試圖片的格式判斷、EXIF 與檔案結構的解析、各格式的解碼器，以及壓縮檔的讀取（[fuzz/](../fuzz)），以測試圖片集與測試用的壓縮檔（`tests/archives`）作為起始的語料。CMake 選項 `TSUZUKU_BUILD_FUZZERS` 會以 AddressSanitizer 與 libFuzzer 的涵蓋率編譯整個程式（第三方函式庫除外），因此另外使用一個建置資料夾：

| 平台 | preset | 編譯器 |
|------|--------|--------|
| Windows | `windows-fuzz` | MSVC（`/fsanitize=fuzzer`）；RelWithDebInfo，AddressSanitizer 不能與 Debug 的執行期檢查並用 |
| Linux | `linux-fuzz` | Clang（Ubuntu 另外安裝 `clang` 與 `libclang-rt-18-dev`） |

Windows 在 `CMakeUserPresets.json` 加上：

```json
{
  "name": "dev-fuzz",
  "inherits": "windows-fuzz",
  "cacheVariables": { "CMAKE_PREFIX_PATH": "C:/Qt/6.12.1/msvc2022_64" }
}
```

（`buildPresets` 也加上 `{ "name": "dev-fuzz", "configurePreset": "dev-fuzz" }`），再建置並執行，例如：

```powershell
scripts\build.cmd build dev-fuzz
New-Item -ItemType Directory -Force "$env:TEMP\fuzz\jpeg"
build\dev-fuzz\fuzz_jpeg.exe -max_total_time=300 -timeout=10 "$env:TEMP\fuzz\jpeg" tests\images\jpeg tests\images\broken
```

第一個資料夾存放 libFuzzer 找到的新輸入，之後的資料夾是起始的語料。目標有 `fuzz_parsers`（格式判斷、EXIF、GIF／BMP／TIFF 的結構）、各解碼器的 `fuzz_jpeg`、`fuzz_png`、`fuzz_webp`、`fuzz_avif`、`fuzz_jpegxl`、`fuzz_gif`、`fuzz_bmp`、`fuzz_tiff`，與壓縮檔的 `fuzz_zip`（ZIP）、`fuzz_libarchive`（RAR、7z、TAR）。發現當機或記憶體錯誤時，libFuzzer 停下並把該輸入存成 `crash-…` 檔案；以 `fuzz_jpeg.exe crash-…` 可以重現。發現的問題先寫成能重現的單元測試再修正。

CI 的模糊測試工作在 Linux 上以 Clang 建置，每個目標執行 `fuzz_seconds` 秒（執行 CI 時可以指定，預設 120）。

## 測試覆蓋率

以 Linux 的 GCC 量測試執行到 `src/` 的多少行與函式（M19.5）：以 `--coverage` 建置（Debug，preset `linux-coverage`）、執行全部測試，再以 gcovr 統計。只算 `src/` 的程式，不算測試、工具、模糊測試與建置時自動產生的程式（moc）；Windows 專用的程式（約 800 行）不在統計中。行覆蓋率低於 80% 或有測試失敗時，腳本以失敗結束。

在 WSL 中（[scripts/wsl-setup.sh](../scripts/wsl-setup.sh) 裝好 gcovr，寫好 `dev-coverage` 的 preset）：

```powershell
wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- bash scripts/coverage.sh
Start-Process "\\wsl.localhost\Ubuntu-24.04\home\tsuzuku\tsuzuku\build\dev-coverage\coverage\index.html"
```

終端機印出每個檔案的行覆蓋率與整體的摘要；HTML 的報告可以點進每個檔案，看哪些行沒有執行到。其他 Linux 電腦在 `CMakeUserPresets.json` 加上繼承 `linux-coverage` 的 preset（設定同 `dev`），執行 `bash scripts/coverage.sh <preset 的名稱>`。CI 的覆蓋率工作以 `ci-linux-coverage` 執行同一個腳本，報告上傳成 artifact（`coverage-report`，保留 14 天）。

## 記憶體錯誤與洩漏

以 Linux 的 Clang 18 加上 AddressSanitizer、LeakSanitizer 與 UndefinedBehaviorSanitizer 建置（Debug，preset `linux-asan`），執行全部測試（M19.5）：越界、釋放後使用這類記憶體錯誤與未定義行為（例如呼叫解構中的物件）一發生就停下並印出位置，測試失敗；每個測試執行檔結束時沒有釋放的記憶體也算失敗。只有整段都在其他函式庫（Qt、fontconfig 等）中的洩漏列在 [tests/lsan-suppressions.txt](../tests/lsan-suppressions.txt) 排除，我們的程式造成的一律修正。不用 GCC：GCC 13 檢查物件型別（vptr）時，在巢狀的 lambda 中產生錯的程式。

在 WSL 中（[scripts/wsl-setup.sh](../scripts/wsl-setup.sh) 裝好 Clang，寫好 `dev-asan` 的 preset）：

```powershell
wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- bash scripts/asan.sh
```

程式本身也可以在 ASan 下跑記憶體的量測工具的情境（先 `bash scripts/asan.sh` 建置）：

```powershell
wsl -d Ubuntu-24.04 --cd "$env:TEMP\tsuzuku-test" -- env QT_QPA_PLATFORM=offscreen UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 /home/tsuzuku/tsuzuku/build/dev-asan/tools/memory-check/tsuzuku-memory-check session .
```

量到的記憶體包含 ASan 自己的，超過預算（結束代碼 1）不算問題，只看有沒有錯誤與洩漏：有錯誤時立刻停下並印出位置；結束時有洩漏時印出 LeakSanitizer 的報告，結束代碼為 23。

CI 的 ASan 工作以 `ci-linux-asan` 執行同一個腳本。

## 程式碼格式

格式由 [.clang-format](../.clang-format) 決定，以 clang-format 22.1.3 整理（Visual Studio 2026 Build Tools 內附的版本，CI 也使用同一版；修正版之間的排版也可能不同）：

- Windows：`scripts\build.cmd format`
- macOS、Linux：安裝同一版的 clang-format（例如 `pipx install 'clang-format==22.1.3'`）後，在專案的根目錄執行：

  ```sh
  find src tests tools fuzz \( -name '*.cpp' -o -name '*.h' \) -exec clang-format -i {} +
  ```

## 打包

正式發布的檔案由 CI 的發布流程建置（M20，見「CI」的「發布流程」）；在本機做出相同的檔案，可以先檢查。

發布的建置（RelWithDebInfo）另外的旗標在 [cmake/ReleaseBuild.cmake](../cmake/ReleaseBuild.cmake)（M32；Debug 與模糊測試的建置不加）：MSVC 以 `/Ob2` 編譯（`/Zi` 照舊，PDB 有行號），連結 `/INCREMENTAL:NO /OPT:REF /OPT:ICF`（`/OPT:ICF` 合併相同的函式，傾印檔的呼叫堆疊偶爾顯示合併後留下的那一個的名稱）；緩解措施是 Windows 的 Control Flow Guard（`/guard:cf`）與 CET 相容（`/CETCOMPAT`），Linux 的 `-fstack-protector-strong`、`_FORTIFY_SOURCE=3`、`-fstack-clash-protection`、`-fcf-protection`、`-z relro -z now` 與 PIE。打包時檢查，少了就失敗。

### Windows

```powershell
scripts\build.cmd package dev-release
```

先建置 preset（Release；CI 用 `ci-windows`），再由 [scripts/package-windows.ps1](../scripts/package-windows.ps1) 在 `build\<preset>\package\<時間>`（每次一個資料夾；之前的嘗試刪除，有檔案被其他程式開著時先留著，下次再刪）：

1. `cmake --install` 到 `Tsuzuku` 資料夾（[cmake/Install.cmake](../cmake/Install.cmake)）：程式、vcpkg 的 DLL（不含建置用的 pkgconf）、VC++ 執行階段（放在程式旁，不必另外安裝）、windeployqt 加上 Qt（Qt 的翻譯只有正體中文；不含 TLS 與網路資訊、觸控、軟體算繪的 OpenGL 與著色器編譯器）、`LICENSE.txt`
2. 產生 `THIRD-PARTY-NOTICES.txt`（見「第三方授權說明」）
3. 檢查：必要的檔案都在，排除的與除錯檔（`.pdb`）都不在；每個程式與 DLL 都有 ASLR（含高熵）、DEP、Control Flow Guard 與 CET 相容（[scripts/check-mitigations.ps1](../scripts/check-mitigations.ps1)，自己讀 PE 的標頭：發布流程沒有 `dumpbin`；也可以對任何資料夾執行：`powershell -File scripts\check-mitigations.ps1 <資料夾>`）；程式的 PDB 有行號（其中有原始碼的路徑）
4. 在可攜模式下以 `--screenshot` 開啟 `tests\images\jpeg`，PATH 只有 Windows 的系統資料夾：打包的程式能執行，資料寫在程式旁（`smoke-test`）
5. 可攜版：同一份檔案加上 [resources/windows/portable.ini](../resources/windows/portable.ini)，壓縮成 `Tsuzuku-<版本>-windows-x64-portable.zip`（ZIP 中是 `Tsuzuku` 資料夾）
6. 安裝檔：以 Inno Setup 7 編譯 [resources/windows/installer.iss](../resources/windows/installer.iss)，成為 `Tsuzuku-<版本>-windows-x64-setup.exe`。需要先安裝 Inno Setup 7（`winget install --id JRSoftware.InnoSetup.7 --source winget --scope user`，只為目前的使用者安裝，不需要系統管理員）

M20 時資料夾約 50 MB，可攜版約 20 MB，安裝檔約 16 MB；M32 時約 47 MB、19 MB、15 MB（程式 3.7 MB）。

安裝檔的試裝只在 CI 進行（[scripts/test-windows-installer.ps1](../scripts/test-windows-installer.ps1)：無人值守地安裝、檢查檔案與登錄、開啟測試圖片、解除安裝並確認清乾淨），不在開發的電腦上：它會改動使用者的檔案類型、開始功能表與已安裝的程式清單。安裝檔支援的副檔名與程式讀得了的，由 `test_WindowsInstaller` 對照。

### Linux（AppImage）

在 WSL（或 Linux）中，從 Release 的建置：

```bash
bash scripts/package-linux.sh build/dev-release
```

[scripts/package-linux.sh](../scripts/package-linux.sh) 在 `build/<preset>/package/<時間>`：

1. `cmake --install` 到 `AppDir/usr`：程式、.desktop 檔與圖示（以 app ID `io.github.terry0174.Tsuzuku` 命名）、`share/doc/tsuzuku/LICENSE.txt`
2. linuxdeploy 與它的 Qt 外掛加上 Qt（X11 與 Wayland 的平台外掛，Wayland 的殼層、GNOME 樣式外框與圖形的外掛）和系統可能沒有的函式庫。不放 TLS 等用不到的外掛；Qt 的翻譯只有正體中文，做成程式載入的 `qt_zh_TW.qm`；清空 Qt 外掛在啟動時把平台主題設為 gtk2 的 hook（Qt 6 沒有這個主題，會讓深淺色不照桌面）
3. 第三方授權說明：另外加上 Qt 附帶的 ICU（[resources/licenses/ICU-73.txt](../resources/licenses/ICU-73.txt)）、linuxdeploy 加入的系統函式庫（各自的 Debian 套件的 `copyright` 檔）與 AppImage 的 runtime 內含的函式庫（[third_party/appimage-runtime](../third_party/appimage-runtime)）
4. appimagetool 以靜態的 runtime 包裝：系統不必安裝 libfuse2
5. 檢查內容與需要的 glibc 的版本（設 `MAX_GLIBC=2.35` 時，超過就失敗）；程式是 PIE、有完整的 RELRO（GNU_RELRO 與 BIND_NOW）、堆疊不可執行，Tsuzuku 自己的原始碼以保護的旗標編譯（照 `compile_commands.json`）；在 Xvfb 上以中文開啟 `tests/images/jpeg`（資料寫在 `smoke-test`），確認也找得到 Qt 的翻譯

工具（linuxdeploy、它的 Qt 外掛、appimagetool、runtime）第一次下載到 `~/.cache/tsuzuku-appimage-tools`，版本與 SHA-256 固定在腳本中。正式的 AppImage 在 CI 的 Ubuntu 22.04 建置：在 24.04 做的需要 glibc 2.38（加入的系統函式庫來自 24.04），22.04 不能執行。M20 時約 35 MB（除錯資訊另外打包）。

## CI

CI 在 Windows、macOS、Linux 上建置並執行全部單元測試，另外檢查程式碼格式，並在 Linux 上執行模糊測試（見[模糊測試](#模糊測試)）、量測試覆蓋率（見[測試覆蓋率](#測試覆蓋率)，低於 80% 時失敗），以及在 AddressSanitizer 等之下執行全部測試（見[記憶體錯誤與洩漏](#記憶體錯誤與洩漏)）。

- **只能手動執行**：一次要跑很久，只在每個節點交付驗收前、階段驗收時與修正 CI 找到的問題之後執行（見 [development_process.md](development_process.md)）。repo 在 2026-11-29 轉為公開，GitHub 的標準執行環境不計費（私有期間免費額度有限，用完時等下個月重置）。在 GitHub 的「Actions」頁面選「CI」→「Run workflow」，或執行 `gh workflow run ci.yml`
- **設定**：使用 `ci-windows`、`ci-macos`、`ci-linux` 三個 preset，以 RelWithDebInfo 建置；模糊測試、覆蓋率與 ASan 的工作另外用 `ci-linux-fuzz`、`ci-linux-coverage`、`ci-linux-asan`（後兩個是 Debug）；相依套件以 [vcpkg-triplets/](../vcpkg-triplets) 中自訂的 triplet 只編譯 Release 版，從頭編譯的時間大約減半。Qt 的位置由環境變數 `QT_ROOT_DIR` 提供
- **快取**：Qt 的下載與 vcpkg 編譯好的套件存在 GitHub 的快取中。GitHub 會刪除 7 天沒用到的快取，所以隔一段時間才執行時，要從頭編譯相依套件
- **失敗時**：在該次執行的頁面查看失敗的步驟；測試的記錄會上傳成 artifact，保留 7 天。覆蓋率的 HTML 報告每次都上傳（`coverage-report`，保留 14 天）
- **發布流程**（[.github/workflows/release.yml](../.github/workflows/release.yml)，M20）：做出 Windows 的安裝檔、可攜版、除錯符號與 Linux 的 AppImage、除錯符號，並各自檢查：安裝檔在 CI 中安裝、開啟、程式開著時解除安裝（不移除，M31.5）、解除安裝；AppImage 在 Ubuntu 22.04 以 GCC 12 建置（`MAX_GLIBC=2.35`），在 22.04 與 24.04 開啟（24.04 也在無畫面的 weston 上以 Wayland 開啟，M31.5）。手動執行（`gh workflow run release.yml --ref <分支>`）時，檔案是該次執行的 artifact，給驗收（手動執行要 workflow 已在 main 上；在節點的分支上試它時，對分支的 commit 推送 `test-release-<任意>` 的 tag，跑完刪掉 tag：做出 artifact，也照 `CMakeLists.txt` 的版本做出 Release 的說明與 `SHA256SUMS.txt`（artifact `draft-release`，M26），不建立 Release）；推送 `v<版本>` 的 tag 時，另外建立 GitHub Release 的草稿，附上各檔案的 SHA-256（`SHA256SUMS.txt`）與 CHANGELOG.md 中該版本的說明，tag 與 `CMakeLists.txt` 的版本不同時失敗；草稿由負責人確認後發布
- **固定的版本**（M31.5）：action 釘在 commit（後面的註解是版本），checkout 不保留權杖；發布流程的容器以 digest 指定，容器中的 Python 套件以 [.github/release-requirements.txt](../.github/release-requirements.txt) 固定版本與雜湊（`pip --require-hashes`）。更新時一起改：action 查新版本的 tag 指向的 commit，容器查 Docker Hub 上 tag 的 digest，Python 套件查 PyPI 的雜湊
- **在本機重現 Windows 的 CI**：在 PowerShell 中執行 `$env:QT_ROOT_DIR = 'C:\Qt\6.12.1\msvc2022_64'`，再執行 `scripts\build.cmd test ci-windows`；第一次要另外編譯一份只有 Release 版的相依套件
- **執行 CI 之前先在本機檢查**：`scripts\build.cmd clang-check` 先建置，再以 Build Tools 的 clang-cl 對 src、tests、tools 的每一個原始檔做語法檢查（[scripts/clang-check.ps1](../scripts/clang-check.ps1)，與 MSVC 相同的定義、include 與警告），找出 MSVC 接受、但 macOS 與 Linux 的編譯器不接受的一部分寫法，例如以值取用的 range-for（`-Wrange-loop-construct`）。它找不到全部：Clang 在 MSVC 模式下接受放在使用之後的 `Q_DECLARE_METATYPE`，GCC 也有自己的警告，所以仍以 CI 為準。需要 Visual Studio Installer 的「C++ Clang Compiler for Windows」元件（與 clang-format 相同）
