# M1 開發基礎

- 狀態：完成（2026-11-13）
- 分支：`m1-dev-foundation`
- 對應的工作項目：project_plan.md 的 1.1-3、1.1-5、1.1-7、1.1-8、1.3-1、1.3-2、1.3-3，以及 1.4-1 的 `--verbose`

## 目標

建立之後每個節點都會用到的基礎：單元測試、AI 的開發設定，以及程式骨架（資料位置、設定、日誌、主視窗）。同時以這個節點走完第一次完整的開發循環，確認流程可行。

## 範圍

**包含**：
- 程式碼分成兩個函式庫與執行檔；單元測試架構（Qt Test + CTest）
- AI 開發設定：`.clang-format`、建置腳本、`CLAUDE.md`、截圖檢查
- 命令列參數、資料位置（含可攜模式）、設定檔、日誌
- 主視窗骨架與「關於」對話框；介面文字的翻譯流程

**不包含**：
- 開啟資料夾與檔案瀏覽、快速鍵系統：M3
- 整體版面（是否有工具列、路徑列等）：M3 以線框圖確認。M1 的主視窗只有選單列、空白的內容區與狀態列
- CI，以及 GCC、Clang 的警告設定：M2
- 設定介面、只開一個視窗：M6
- 當機傾印：M10

## 設計重點

### 程式碼結構

```
src/
├── main.cpp              # 建立 QApplication，執行啟動流程，顯示主視窗
├── core/                 # tsuzuku_core
│   ├── Application       # 啟動流程
│   ├── AppPaths          # 資料位置
│   ├── CommandLine       # 命令列參數
│   └── Settings          # 設定檔
├── diagnostics/          # tsuzuku_core
│   ├── Logger            # 日誌
│   └── EnvironmentInfo   # 版本與環境資訊（原本 main.cpp 的內容）
└── ui/                   # tsuzuku_ui
    ├── MainWindow        # 主視窗
    └── AboutDialog       # 「關於」對話框
tests/                    # 與 src/ 相同的子資料夾，每個測試一個執行檔
resources/translations/   # 介面文字的翻譯檔
scripts/build.cmd         # 建置、測試、格式化
```

- 兩個靜態函式庫：
  - `tsuzuku_core`（core/、diagnostics/，之後還有 vfs/、image/ 等）：只連結 QtCore、QtGui，以及解碼與壓縮檔的函式庫
  - `tsuzuku_ui`（ui/）：再加上 QtWidgets
- core 的程式碼誤用 QtWidgets 時無法編譯，守住 project_plan.md「只有 ui/ 依賴 QtWidgets」的規則
- 單元測試直接連結這兩個函式庫

### 程式碼慣例

寫進 `CLAUDE.md`，沿用 project_plan.md 程式碼範例與目前 main.cpp 的寫法：
- **命名**：
  - 型別與函式為 PascalCase（`VfsPath`、`GetLocation()`）
  - 變數與結構欄位為 snake_case，類別的私有成員以底線結尾（`images_`）
  - 介面以 I 開頭（`IVfsBackend`）
  - signal 為 PascalCase，slot 以 On 開頭；覆寫 Qt 的虛擬函式時沿用 Qt 的名稱
- **namespace**：全部放在 `tsuzuku` namespace
- **格式**：以 Google 風格為基礎，縮排 4 格、函式的大括號換行、每行最多 100 字元；使用 Build Tools 內附的 clang-format（22.1.3）
- **其他**：字串與路徑使用 Qt 型別（見 project_plan.md 的「隨 Qt 一併調整的實作」）；註解使用英文

### 編譯器警告

MSVC 使用 `/W4 /WX`：警告一律視為錯誤，AI 無法忽略警告。Qt 與 vcpkg 的標頭檔不檢查（`/external:W0`）。

### 測試的執行環境

- 測試執行檔放在 `build/<preset>/tests/`，與 tsuzuku.exe 分開：tsuzuku.exe 旁有 windeployqt 複製的 Qt DLL，混在一起容易載入錯的檔案
- CTest 執行測試時：
  - 把 Qt 的 bin 資料夾加進 PATH
  - 設定 `QT_QPA_PLATFORM=offscreen`，UI 測試不會在桌面跳出視窗
- 上述環境變數的設定需要 CMake 3.22 的 `ENVIRONMENT_MODIFICATION`，因此 CMake 最低版本由 3.21 改為 3.22。Build Tools 內附 4.3.1，Ubuntu 22.04 為 3.22.1，都符合
- preset：
  - `CMakePresets.json` 加上 build、test preset
  - 本機的 `CMakeUserPresets.json` 加上 `dev` 的 build、test preset，以及 Release 用的 `dev-release`

### 啟動流程

1. 解析命令列參數
2. 決定資料位置（標準或可攜模式）
3. 載入設定；遇到的問題先暫存
4. 啟動日誌：保留份數與等級依設定，`--verbose` 時為除錯等級；寫入環境資訊，以及第 3 步暫存的問題
5. 載入翻譯，建立主視窗

### 資料位置

依 project_plan.md 的「資料位置（AppPaths）」，Windows 上的實際位置如下：

| 資料 | 標準位置 | 可攜模式 |
|------|----------|----------|
| 設定 | `%LOCALAPPDATA%\Tsuzuku\settings.json` | `data\settings.json` |
| 記錄檔 | `%LOCALAPPDATA%\Tsuzuku\logs\` | `data\logs\` |
| 書架、書籤、閱讀進度（之後的節點） | `%APPDATA%\Tsuzuku\` | `data\` |
| 縮圖快取（之後的節點） | `%LOCALAPPDATA%\Tsuzuku\cache\` | `data\cache\` |

可攜模式的 `data\` 無法建立或寫入時，改用標準位置，並寫進記錄檔與「關於」。

### 設定檔

- 以 `QSaveFile` 寫入：寫到一半當機或斷電，原本的檔案也不會毀損
- 讀取時逐項檢查型別與範圍，不合法的項目改用預設值，並寫進記錄檔
- 整個檔案無法解析時：
  - 原檔改名備份為 `settings.json.bad-<日期時間>`，改用預設值
  - 在狀態列與記錄檔說明原因
- 不認得的項目原樣保留，舊版或新版程式寫入的設定不會遺失
- M1 只實作用到的項目：`ui.window_geometry`、`ui.language`、`diagnostics.log_level`、`diagnostics.max_log_files`；其他項目由各節點加入

### 日誌

- 分類依 project_plan.md 的「錯誤處理與診斷」（`tsuzuku.vfs`、`tsuzuku.image` 等），另加 `tsuzuku.app`，用於啟動與一般訊息
- 每次啟動寫一個記錄檔（例如 `tsuzuku-20261113-102321.log`），保留最新的 `diagnostics.max_log_files` 份（預設 10）
- 每行記錄時間（到毫秒）、等級、分類、執行緒與訊息。每則訊息立即寫出，當機時不會遺失最後的訊息
- 記錄檔開頭寫入環境資訊：版本、作業系統、Qt 與各函式庫的版本、目前的模式與資料位置
- 等級：
  - 預設為 info
  - `--verbose` 或 `diagnostics.log_level` 設為 `debug` 時，也記錄除錯訊息
  - Qt 的 `QT_LOGGING_RULES` 環境變數也有效

### 介面文字

- 程式中的文字以英文撰寫並以 `tr()` 標記；另外維護正體中文翻譯檔 `resources/translations/tsuzuku_zh_TW.ts`，建置時自動編譯並內嵌到執行檔
- 依設定 `ui.language` 載入翻譯（預設 `zh-TW`，見 project_plan.md 的「設定項目」）
- 之後每個有介面的節點都同步更新翻譯檔；單元測試檢查沒有漏翻的文字

### AI 的建置腳本與截圖

- **建置腳本** `scripts\build.cmd [configure|build|test|format] [preset]`：
  - 以 vswhere 找到 Build Tools，載入 x64 的建置環境
  - 沒有 `VCPKG_ROOT` 時，從使用者環境變數讀取
  - preset 預設為 `dev`
  - AI 在一般的命令列以這個腳本建置與測試，負責人也可以使用
- **截圖** `tsuzuku.exe --screenshot <檔案>`（不列在說明中）：
  - 開啟主視窗，等畫面完成後存成 PNG 並結束
  - AI 搭配 `QT_QPA_PLATFORM=offscreen` 在背景執行，不會在桌面跳出視窗。這時外觀會變成 Qt 的 Fusion 樣式，只用來檢查版面

## 畫面

主視窗（骨架）：

```
+--------------------------------------------------+
| [1]                                              |
+--------------------------------------------------+
|                                                  |
|                                                  |
|                       [2]                        |
|                                                  |
|                                                  |
+--------------------------------------------------+
| [3]                                              |
+--------------------------------------------------+
```

1. 選單列：「檔案」（結束）、「說明」（開啟記錄檔資料夾、關於 Tsuzuku）
2. 內容區（QStackedWidget）：M1 先放空白頁，縮圖、預覽、閱讀模式由之後的節點加入
3. 狀態列：顯示訊息，例如設定檔無法讀取時的說明

「關於」對話框：

```
+----------------------------------------+
| [1]                                    |
|                                        |
| +------------------------------------+ |
| | [2]                                | |
| |                                    | |
| |                                    | |
| +------------------------------------+ |
|                      [3]      [4]      |
+----------------------------------------+
```

1. 程式名稱與版本
2. 環境資訊（可以選取的文字）：Qt 與各函式庫的版本、AV1 解碼器、Qt 可讀取的圖片格式、目前的模式（標準或可攜）與各資料位置
3. 「複製」按鈕：把環境資訊複製到剪貼簿，回報問題時可以直接貼上
4. 「關閉」按鈕

參考：一般 Windows 程式的「關於」對話框；環境資訊的內容依 project_plan.md 的「錯誤處理與診斷」。

## 工作項目

- [x] 1. **建置架構與測試架構**：CMake 3.22、兩個函式庫與執行檔、編譯器警告、`tests/` 與建立測試用的 CMake 函式、build 與 test preset；把 main.cpp 的版本資訊移到 `EnvironmentInfo`
  - 測試：各函式庫都有版本、AV1 解碼器是 dav1d、Qt 能讀取 GIF、BMP、TIFF
- [x] 2. **AI 開發設定**：`.clang-format`、`scripts\build.cmd`、`CLAUDE.md`
  - 驗證：以腳本完成建置與測試；格式檢查沒有差異
- [x] 3. **命令列參數** `CommandLine`：`--verbose`、`--help`、`--version`、路徑（M3 才使用）、`--screenshot`
  - 測試：各種參數組合的解析結果、未知參數的錯誤訊息
- [x] 4. **資料位置** `AppPaths`
  - 測試：標準模式、可攜模式、`data\` 無法建立時改用標準位置、執行檔路徑含中文
- [x] 5. **設定檔** `Settings`
  - 測試：沒有檔案時用預設值、寫入後讀回、型別錯誤的項目改用預設值、檔案損毀時備份並改用預設值、不認得的項目原樣保留
- [x] 6. **日誌** `Logger`
  - 測試：寫入記錄檔、只保留最新的 N 份、除錯訊息依等級過濾、多個執行緒同時寫入不會錯亂
- [x] 7. **啟動流程** `Application`：依「啟動流程」串起命令列、資料位置、設定與日誌
  - 測試：可攜模式下設定與記錄檔都寫在 `data\`、設定檔損毀的原因會寫進記錄檔
- [x] 8. **主視窗骨架、「關於」對話框與翻譯**，並記住視窗大小與位置
  - 測試：主視窗有選單列、內容區與狀態列；視窗位置會寫進設定並還原；載入翻譯後選單顯示中文；翻譯檔沒有漏翻
- [x] 9. **截圖** `--screenshot`
  - 驗證：AI 產生主視窗的截圖並檢查
- [x] 10. **更新文件**：README 的建置與測試說明，project_plan.md 的目錄樹與 CMake 最低版本

## 驗收清單

驗收前的準備：VS Code 目前還沒有安裝 CMake Tools 與 C/C++ 擴充功能，請先安裝（見 README 的「建置」）。

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 在 VS Code 選擇 `dev` preset 並建置 | 建置成功，沒有警告 | |
| 2 | 在 VS Code 的「測試」面板執行全部測試 | 全部通過 | |
| 3 | 在命令列執行 `scripts\build.cmd test` | 建置並執行全部測試，全部通過 | |
| 4 | 依驗收說明故意改壞一個測試，再執行測試 | 顯示失敗的測試與原因；改回後恢復通過 | |
| 5 | 執行 `build\dev\tsuzuku.exe` | 開啟主視窗，標題為 Tsuzuku，選單與狀態列為中文 | |
| 6 | 「說明」→「關於 Tsuzuku」，按「複製」後貼到記事本 | 顯示版本、各函式庫的版本（AV1 解碼器為 dav1d）、目前為標準模式與各資料位置；貼上的內容與對話框相同 | |
| 7 | 「說明」→「開啟記錄檔資料夾」 | 檔案總管開啟 `%LOCALAPPDATA%\Tsuzuku\logs`；最新的記錄檔開頭有版本與環境資訊 | |
| 8 | 以 `tsuzuku.exe --verbose` 執行後關閉，查看最新的記錄檔 | 比一般執行多出除錯（debug）等級的訊息 | |
| 9 | 調整視窗大小與位置後關閉，再開啟 | 恢復上次的大小與位置 | |
| 10 | 在 tsuzuku.exe 旁建立空白的 `portable.ini` 後執行；再刪除 `portable.ini` 執行一次 | 有 `portable.ini` 時，執行檔旁出現 `data\`，內有設定與記錄檔，「關於」顯示可攜模式；刪除後恢復標準位置 | |
| 11 | 關閉程式，把 `settings.json` 改成不合法的內容（例如只留一個 `{`），再執行 | 程式正常開啟並改用預設值；原檔備份為 `settings.json.bad-<日期時間>`；狀態列與記錄檔說明原因 | |
| 12 | 執行 `tsuzuku.exe --version` 與 `tsuzuku.exe --help` | 分別顯示版本與參數說明 | |
| 13 | 閱讀 `CLAUDE.md` | 內容與 development_process.md 一致，沒有看不懂或不同意的規則 | |

## 待確認問題

兩個問題都已確認（2026-11-13），照建議進行：

1. **介面文字**：程式中以英文撰寫，另外維護正體中文翻譯，從 M1 開始
2. **設定檔損毀時的提示**：只在狀態列與記錄檔說明，不跳出對話框

## 實作時的決定

- **測試執行檔的位置**（工作項目 1）：Windows 上 `qt_standard_project_setup()` 會把所有執行檔放在建置資料夾的最上層，和 tsuzuku.exe 混在一起，測試因此載入 windeployqt 複製的 Qt（缺少 offscreen 外掛）而失敗。改為由 `tsuzuku_add_test()` 指定輸出到 `build/<preset>/tests/`
- **`tsuzuku_ui` 的建立時機**（工作項目 1）：沒有原始檔的函式庫無法建立，等工作項目 8 加入主視窗時再建立；在那之前，執行檔直接連結 QtWidgets
- **測試輸出**（工作項目 3）：Windows 上沒有主控台時（VS Code 的測試面板、CI、AI 的工具），Qt Test 會把結果送到偵錯器而不是標準輸出，測試失敗時 CTest 什麼都顯示不出來。測試執行時加上環境變數 `QT_FORCE_STDERR_LOGGING=1`，強制輸出到標準輸出
- **截圖的方式**（工作項目 9）：原本計畫搭配 `QT_QPA_PLATFORM=offscreen` 截圖，但 offscreen 平台找不到系統字型，文字都變成方框。改為以一般的 Windows 平台繪製，並設定 `Qt::WA_DontShowOnScreen`：視窗只在記憶體中繪製，不會出現在桌面，截圖的樣式與字型也和實際使用時相同
- **vcpkg 的 DLL 改由 CMake 複製**（工作項目 8）：vcpkg 預設在每個執行檔連結後執行 z-applocal 複製 DLL。Ninja 同時執行多個時，主控台的字碼頁會停在 UTF-8，之後編譯的檔案標頭檔相依遺失（修改標頭檔後不會重新編譯，建置記錄也多出上千行「注意: 包含檔案」）。改為關閉 vcpkg 的這個步驟，由 `tsuzuku_copy_runtime_dlls()` 以 `cmake -E copy_if_different` 複製
- **Qt 自己的翻譯**（工作項目 8）：windeployqt 改為部署 Qt 的正體中文翻譯（原本為 `--no-translations`），參數說明、標準按鈕等 Qt 內建的文字也顯示中文
- **環境資訊的語言**（工作項目 8）：「關於」中的標籤（模式、設定檔等）翻成中文，函式庫名稱與版本維持原文；記錄檔中的環境資訊一律英文，方便搜尋與回報
- **批次檔的換行**（工作項目 2）：`.gitattributes` 加上 `*.cmd`、`*.bat` 一律以 CRLF checkout。cmd.exe 在 LF 換行的批次檔中可能找不到標籤，在其他電腦 clone 時（例如沒有開啟 `core.autocrlf`）也能正常執行

## 驗收說明

**完成的項目**：工作項目 1–10 全部完成，沒有延後的項目。10 個測試執行檔全部通過，建置沒有警告。

**驗收前的準備**：
1. 在 VS Code 安裝 CMake Tools 與 C/C++ 擴充功能
2. 本機的 `CMakeUserPresets.json` 已加上 `dev` 的 build、test preset 與 `dev-release`（內容同 README 的範例）
3. 在 VS Code 中，CMake Tools 的設定、建置、測試 preset 都選 `dev`

**驗收清單第 4 項（故意改壞一個測試）**：
1. 開啟 `tests/core/test_CommandLine.cpp`，把第 46 行的 `QVERIFY(result.options.verbose);` 改成 `QVERIFY(!result.options.verbose);`
2. 執行測試：`test_CommandLine` 失敗，訊息指出 `parse_verbose_setsVerbose` 與第 46 行
3. 改回原樣（或執行 `git checkout -- tests/core/test_CommandLine.cpp`），再執行一次，全部通過

**測試資料**：M1 不需要。

**已知的限制**：
- `--help`、`--version` 以訊息方塊顯示：Windows 的視窗程式沒有主控台可以輸出
- 設定檔目前只有 4 個項目（`ui.language`、`ui.window_geometry`、`diagnostics.log_level`、`diagnostics.max_log_files`），其他項目由之後的節點加入
- 建置時曾出現一次 `LNK1235`（連結器讀到損毀的 `tsuzuku_core.lib`），重新建置就正常，應該是暫時性的（例如防毒軟體正在掃描剛產生的檔案）。如果經常發生，可以考慮讓防毒軟體略過 `build` 資料夾，這需要你決定

**程式碼審查**（`/code-review`）：找到 10 個問題，修正 6 個：
- 記錄檔：同一秒啟動兩個程式時會互相覆寫；輪替的新舊順序判斷錯誤；結束時與其他執行緒的訊息競爭
- 設定：沒有先讀取就儲存時，會以預設值覆蓋設定檔
- CMake：靜態連結時沒有 DLL 可複製會讓建置失敗；preset 的最低版本仍是 3.21

另外 2 個只補上說明，2 個不修改：
- 補上說明：libjpeg-turbo 的版本取自標頭檔（TurboJPEG 沒有查詢版本的函式）；日誌負責所有的日誌過濾規則
- 不修改：「關於」與記錄檔各自整理環境資訊，是因為前者要翻譯、後者一律英文；開啟「關於」時重新收集版本資訊只花幾毫秒

自我驗證時也發現並修正了建置腳本的一個問題：建置失敗的結束碼為負數時，腳本仍會繼續執行測試。

**建議特別留意**：
- 「實作時的決定」中 vcpkg 的 DLL 改由 CMake 複製：這是建置流程的改變，原因與重現方式都記在 commit `df9b4c1`
- 主視窗的畫面我已用 `--screenshot` 檢查過：選單列顯示「檔案(F)」「說明(H)」，內容區空白，狀態列在最下方

## 工作紀錄

### 2026-11-13

- 完成：建立分支 `m1-dev-foundation`，撰寫節點計畫；負責人確認計畫，兩個待確認問題都照建議
- 完成：工作項目 1–7（建置與測試架構、AI 開發設定、命令列、資料位置、設定檔、日誌、啟動流程），6 個測試全部通過
- 遇到的問題：測試執行檔與 tsuzuku.exe 放在一起而載入錯的 Qt、沒有主控台時看不到測試輸出、建置腳本在 Git Bash 下的幾個問題，都已解決（見「實作時的決定」）
- 完成：工作項目 8–10（主視窗、「關於」、翻譯、截圖、文件）。過程中找出 vcpkg 複製 DLL 的步驟會讓標頭檔相依遺失，改由 CMake 複製
- 完成：自我驗證（重新建置、全部測試、實際執行與截圖）與程式碼審查，修正審查與自我驗證找到的問題
- 下一步：交付驗收，等負責人依驗收清單操作
- 負責人驗收通過，沒有回報問題；合併到 main

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|

## 結果

- 通過日期：2026-11-13（負責人判定全部通過，驗收紀錄沒有問題）
- 延後的項目：無
