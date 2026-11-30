# M21 1.0 之後的修正（1.0.1）

- 狀態：完成（2026-11-30 通過，第二次交付之後，tag `v1.0.1`）。2026-11-30 開始，第六階段的重新規劃之後；同日計畫定案
- 分支：`m21-post-1.0-fixes`
- 對應的工作項目：project_plan.md「1.0 之後的維護」的 1；待處理清單 M20-R2、M20-R3、M20-R4

## 目標

修正 1.0.0 的三個問題，發布修正版 1.0.1：重新安裝時取消勾選的關聯會留著（M20-R2）、讀檔的執行緒被封面佔住（M20-R3）、交給系統開啟失敗時沒有提示（M20-R4）。

## 範圍

- 包含：
  - M20-R2：安裝檔在升級或重新安裝時，移除這次沒有勾選的類別（圖片、漫畫的壓縮檔、一般的壓縮檔）的關聯，以及資料夾的右鍵選單
  - M20-R3：找資料夾的封面時只列出名稱與類型，不取每個檔案的大小與日期；列出時可以中途停止（離開資料夾時）
  - M20-R4：「說明」→「開啟記錄檔資料夾」與「關於」的「授權條款」「第三方軟體」，交給系統開啟失敗時顯示訊息與位置
  - 版本 1.0.1：版本號、`CHANGELOG.md`；以發布流程做出 1.0.1 驗收，通過後 tag `v1.0.1` 發布，版本號改回 1.1.0（development_process「發布」的「1.0 之後的版本」）
- 不包含：
  - M20-R1（libarchive、libzip 上游的修正）：規劃前查過，兩者都還沒發布新版（libarchive 3.8.11、libzip 1.12.1，與我們的相同），上游發布後再做
  - 保留一個讀檔的執行緒給正在看的頁面（M20-R3 的另一個做法，見待確認問題 1）
  - 安裝時改變「只為我」與「所有使用者」：兩者的登錄在不同的位置，原本的那一份由它自己的解除安裝清掉，照舊

## 現況

規劃前的檢查（development_process「發布之後」）：GitHub 上沒有 issue，也沒有安全回報；libarchive、libzip 沒有新版。

1. **M20-R2**：`resources/windows/installer.iss` 的 [Registry] 只寫入勾選的項目（`Tasks:`），沒有 [Code]。重新安裝時取消勾選，之前寫入的 `OpenWithProgids`、`Capabilities\FileAssociations` 與 `Directory\shell\Tsuzuku` 都留著，要完整解除安裝才清掉
2. **M20-R3**：`Vfs::FindCover` 以 `ListUnsorted` → `FileSystemBackend::List` 列出整個資料夾，`List` 取每個檔案的大小與日期（`QDirListing` 的 `size()`、`lastModified()`）。Linux 上這要逐一詢問（stat）；WSL 讀 `/mnt/c` 時每個約 1 毫秒。在 WSL 以 Qt 6.12.1 的 `QDirListing` 實測 `/mnt/c` 的 `10000-images`（10,000 個項目）：

   | 列出時取得 | 時間 |
   |------------|------|
   | 名稱與類型（`isDir()`） | 44 毫秒 |
   | 名稱、類型、大小與日期 | 13,599 毫秒 |

   Linux 的 readdir 直接給出類型（Qt 的 `fillFromDirEnt`，看了 6.12.1 的原始碼），不必詢問；Windows 的列出本來就一起給大小與日期，不受影響。封面只需要名稱與類型。另外 `List` 中途不檢查取消：離開資料夾時 `ThumbnailService` 取消了工作（`token->Cancel()`），但列出要做完才停
3. **M20-R4**：`MainWindow::OnOpenLogFolder` 以 `QDesktopServices::openUrl` 開啟，失敗時只寫記錄檔；「關於」的連結以 `setOpenExternalLinks(true)` 交給 Qt，失敗時沒有任何提示。「在檔案管理員中顯示」與「以關聯的程式開啟」失敗時有狀態列的訊息。WSL 這類沒有 `xdg-open` 與檔案管理員的環境才會失敗（M20-01）

## 設計重點

1. **M20-R2：依已登記的副檔名清除，不重複列出副檔名**。安裝的最後（`CurStepChanged` 的 `ssPostInstall`），讀 `Software\Tsuzuku\Capabilities\FileAssociations`（`HKA`：只為我時是目前的使用者，所有使用者時是本機）的每個值：名稱是副檔名，內容是類別（`Tsuzuku.Image`、`Tsuzuku.Comic`、`Tsuzuku.Archive`）。類別的勾選項目（images、comics、archives）這次沒有勾時，刪除 `Software\Classes\<副檔名>\OpenWithProgids` 的那個值與 `FileAssociations` 的那個值；資料夾的勾選項目（folders）沒有勾時，刪除 `Software\Classes\Directory\shell\Tsuzuku`。之前登記過的副檔名都在 `FileAssociations` 中，[Code] 不必再列一次。類別本身（`Tsuzuku.Image` 等）與「開啟檔案」的 `SupportedTypes` 照舊不論勾選（M20 的決定 7）。用到的函式（`RegGetValueNames`、`RegQueryStringValue`、`RegDeleteValue`、`RegDeleteKeyIncludingSubkeys`、`WizardIsTaskSelected`）與 `HKA` 在 Inno Setup 7 的編譯器與範例中確認過
2. **M20-R3：找封面只列名稱與類型，可以中途停止**。檔案系統的後端加上只列名稱與類型的列出（`IVfsBackend` 給預設的實作：呼叫原本的列出，壓縮檔與測試的假後端不必改），列出時每個項目之間檢查停止的條件；`FindCover` 對資料夾用它，`ThumbnailService` 把工作的取消傳進去。預期 M20-03 的重現（縮圖模式顯示 `/mnt/c` 的 `tsuzuku-test` 後開啟 `animation`）第一頁不再等 11 秒，`10000-*` 的封面也在 1 秒內出現。一般的列出（縮圖模式、排序要用大小與日期）照舊
3. **M20-R4：一個開啟並在失敗時說明的函式**。`ui/` 加上以系統開啟本機的檔案或資料夾的函式：`QDesktopServices::openUrl`，失敗時照舊寫記錄檔，並顯示訊息（見「畫面」，同「無法貼上」等的訊息框）。「開啟記錄檔資料夾」與「關於」的兩個連結（改為 `linkActivated` 交給這個函式）都用它。測試以替換開啟的函式模擬失敗（`QDesktopServices` 不能讓它失敗）
4. **版本**：工作項目 1 把版本號改為 1.0.1；`CHANGELOG.md` 加上 1.0.1 的段落（英文與正體中文）；交付前以發布流程在節點分支上推送 `test-release-*` 的 tag 做出 1.0.1 驗收（同 M20）

## 畫面

交給系統開啟失敗時（M20-R4；待確認問題 2 的 A）。同「無法貼上」等的警告訊息框；位置可以用滑鼠選取，「複製位置」放到剪貼簿並關閉：

```
┌ 無法開啟 ──────────────────────────────────── ✕ ┐
│ ⚠  無法開啟記錄檔資料夾。                         │
│                                                   │
│    系統沒有可以開啟它的程式，或是開啟失敗。它在： │
│    /home/tsuzuku/.local/share/Tsuzuku/logs        │
│                                                   │
│                          [ 複製位置 ]  [ 確定 ]   │
└───────────────────────────────────────────────────┘
```

「關於」的連結時，第一行是「無法開啟授權條款。」「無法開啟第三方軟體的說明。」。英文：Cannot Open、The log folder could not be opened.、No program was found to open it, or opening it failed. It is here:、Copy Location、OK。

## 工作項目

- [x] 1. 版本號改為 1.0.1（`CMakeLists.txt`、`vcpkg.json`）
- [x] 2. M20-R2：安裝檔的 [Code] 在重新安裝時移除沒有勾選的類別與資料夾的右鍵選單（要加的測試：`test_WindowsInstaller` 新增：關聯的每個勾選項目在 [Code] 中對應它的類別、資料夾的勾選項目刪除右鍵選單；CI 的試裝 `scripts/test-windows-installer.ps1` 加上「全部勾選安裝 → 取消漫畫的壓縮檔與資料夾的右鍵選單重新安裝 → 那兩類的登錄沒有了，圖片的還在」，在工作項目 6 的發布流程中執行）
- [x] 3. M20-R3：只列名稱與類型、可以中途停止的列出；`FindCover` 對資料夾用它；`ThumbnailService` 傳入工作的取消（要加的測試：`test_FileSystemBackend`：只列名稱與類型時資料夾、圖片、壓縮檔的種類正確，停止時中途結束；`test_Vfs`：`FindCover` 的結果不變，停止時沒有封面也沒有錯誤；`test_ThumbnailService`：離開資料夾時，找封面的工作中途停下）。WSL 中以 M20-03 的重現確認，記下修改前後的時間
- [x] 4. M20-R4：開啟失敗時的訊息（要加的測試：失敗時出現訊息框，內容有位置，「複製位置」把位置放到剪貼簿；成功時沒有訊息框；「開啟記錄檔資料夾」與「關於」的兩個連結都經過它）；翻譯；截圖（系統的字體、32 點、英文）
- [x] 5. `CHANGELOG.md` 的 1.0.1（英文與正體中文）
- [x] 6. 交付前：`/code-review`；Windows 全部測試、clang-check；WSL 的 Debug 與 Release；`ci.yml`；發布流程（`test-release-*` 的 tag）做出 1.0.1，AppImage 放到 WSL 的 `~/release`；驗收說明

## 驗收清單

命令以 PowerShell 的寫法。檔案用發布流程做出的 1.0.1（連結在驗收說明）。

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 先關閉開發的建置與 Tsuzuku。執行 `Tsuzuku-1.0.1-windows-x64-setup.exe`，四個勾選項目（圖片、漫畫的壓縮檔、一般的壓縮檔、資料夾的右鍵選單）都勾，安裝 | 升級 1.0.0；「關於」是 1.0.1；設定、書籤與閱讀歷史還在；資料夾的右鍵選單有「以 Tsuzuku 開啟」 | 通過（2026-11-30） |
| 2 | 再執行一次安裝檔，取消「一般的壓縮檔」與「資料夾的右鍵選單」，安裝 | 資料夾的右鍵選單沒有「以 Tsuzuku 開啟」；圖片仍可以用 Tsuzuku 開啟。一般的壓縮檔的登錄由 CI 的試裝確認：檔案總管的「開啟檔案」清單也會列出曾經用來開啟的程式，不一定看得出來 | 通過（2026-11-30） |
| 3 | 再執行一次安裝檔，全部勾選，安裝 | 資料夾的右鍵選單又有「以 Tsuzuku 開啟」 | 通過（2026-11-30） |
| 4 | 「說明」→「開啟記錄檔資料夾」；「關於」→「授權條款」 | Windows 照舊：檔案總管開啟記錄檔的資料夾，文字編輯器開啟授權條款 | 通過（2026-11-30） |
| 5 | Linux：`wsl -d Ubuntu-24.04 --cd "~/tsuzuku-test" -- ~/release/Tsuzuku-1.0.1-x86_64.AppImage volumes`；「說明」→「開啟記錄檔資料夾」；「關於」→「授權條款」「第三方軟體」 | 都出現「無法開啟」，有它的位置；「複製位置」後可以貼上（例如貼到記事本）；按 Esc 也可以關閉；「關於」是 1.0.1 | 通過（2026-11-30，第二次交付）：第一次交付時沒有出現「無法開啟」（M21-02） |
| 6 | Linux，刻意用 Windows 的磁碟（重現 M20-03，需要很慢的大資料夾；`~/tsuzuku-test` 沒有）：`wsl -d Ubuntu-24.04 --cd "$env:TEMP\tsuzuku-test" -- ~/release/Tsuzuku-1.0.1-x86_64.AppImage .`，縮圖模式出現後馬上進入 `animation`，按 3 切到閱讀模式 | 第一張很快出現（1.0.0 是 5–10 秒）；`10000-files`、`10000-images` 的封面也很快出現 | 通過（2026-11-30） |
| 7 | CI 與發布流程（AI 交付前執行，連結在驗收說明） | 全部通過；CI 的試裝含重新安裝的檢查 | 通過（2026-11-30）：發布流程 46424596676；CI 46437783811 |

## 待確認問題

1. **M20-R3 的做法**：
   - A. 只改找封面：只列名稱與類型、可以中途停止（**建議**：直接解決原因，修改小；WSL 讀 `/mnt/c` 的 10,000 個項目由 13.6 秒變成 0.04 秒）
   - B. A 再加上保留一個讀檔的執行緒給正在看的頁面：其他長的讀取（例如很慢的網路磁碟上的大檔案）也不會讓頁面等；但讀檔的執行緒預設 2 個，縮圖與封面只剩 1 個，設為 1 個時沒辦法保留。改的是工作排程的核心，要先量縮圖的速度，修正版不建議
2. **M20-R4 的訊息**：
   - A. 訊息框，附位置與「複製位置」（**建議**，見「畫面」：與「無法貼上」等一致，位置可以直接拿去用）
   - B. 只有狀態列的訊息（同「在檔案管理員中顯示」）；「關於」是對話框，看不到狀態列，連結失敗時在「關於」中加一行文字
   - C. 訊息框，位置可以選取，沒有「複製位置」

負責人（2026-11-30）：1、2 照建議（M20-R3 只改找封面；M20-R4 是附位置與「複製位置」的訊息框）。

## 實作時的決定

1. **重新安裝時移除的範圍**（工作項目 2）：只刪除那個值（`OpenWithProgids` 中的類別、`FileAssociations` 中的副檔名）與資料夾的右鍵選單的機碼；之後空著的 `OpenWithProgids` 與 `.副檔名` 機碼留著，同解除安裝（`uninsdeletevalue` 也只刪值），其他程式可能也在用。類別（`Tsuzuku.Image` 等）不論勾選都留著（M20 的決定 7）。在安裝完成時（`ssPostInstall`）執行，所以解除安裝不受影響。本機不安裝（只在 CI 中試裝），以 Inno Setup 7 的 `ISCC /O-` 編譯確認 [Code] 沒有錯（故意寫錯一個函式名稱的複本會在那一行失敗，確認 `/O-` 也編譯 [Code]）
2. **找封面只列名稱與類型**（工作項目 3）：`IVfsBackend::ListNames(container, stop)`，預設呼叫 `List()`，壓縮檔的後端與測試的假後端不必改（壓縮檔的封面照舊：壓縮檔的列出不會中途停止，離開資料夾時，正在開啟的壓縮檔要列完；M20-03 是資料夾，程式碼審查提到，不在這個節點的範圍）。`FileSystemBackend` 的 `List()` 與 `ListNames()` 共用同一個列出，`ListNames()` 不取大小與日期（`QDirListing` 的 `size()`、`lastModified()`），每個項目之前問一次 stop；停止時回傳已列出的部分，由呼叫的人再問一次 stop，不新增「取消」的錯誤種類。`Vfs::FindCover()` 對資料夾用它，停止時沒有封面、也沒有錯誤。`ThumbnailService` 傳入工作的取消（離開資料夾時 `Request()` 取消不再需要的工作）；取消後不交回結果，本來也會被 `OnJobDone()` 忽略。測試的假後端的 `ListNames()` 同樣計入列出的次數，原本「只列一次」的檢查照樣成立；它在被擋住時每 10 毫秒問一次 stop
3. **開啟失敗時的訊息**（工作項目 4）：`ui/SystemOpen`（`Open(parent, path, failure)`）。警告的訊息框，標題「無法開啟」；第一行由呼叫的人給（「無法開啟記錄檔資料夾。」「無法開啟授權條款。」「無法開啟第三方軟體的說明。」），空一行，原因與位置。全部放在主要的文字，純文字（資料夾的名稱可能像標籤）、可以用滑鼠選取：Qt 6.12.1 的 `setTextInteractionFlags()` 只套用在主要的文字，補充說明那一行不能選取（看了 `qmessagebox.cpp`）。「複製位置」是 `ActionRole` 的按鈕，按了複製並關閉（訊息框的按鈕都會關閉它，同樣看了原始碼）。記錄檔照舊寫一行警告（`Cannot open with the system's program`）。「關於」的連結改為 `linkActivated` 交給它（原本 `setOpenExternalLinks`）。測試以 `SetOpenerForTesting()` 替換 `QDesktopServices::openUrl` 模擬失敗；主視窗的測試在接上之後才加（接上之前觸發「開啟記錄檔資料夾」會真的在負責人的桌面開啟檔案總管）。截圖：在 Windows 上讓訊息框出現就會在負責人的桌面，所以在 WSL 的 Xvfb 以只連結 Qt 與 `SystemOpen.cpp` 的小程式畫出（Linux 的字型、Fusion）：系統的字體 473×114（英文）、365×124（中文）；32 點時 Qt 把寬度限制在約 500 像素，文字與位置換行，全部看得到、按鈕放得下（同程式中其他訊息框）。Esc 與視窗的關閉鈕由「確定」處理（`setEscapeButton`）：有動作按鈕時，Qt 找不到可以當 Esc 的按鈕，兩者都會被忽略（程式碼審查；看了 `detectEscapeButton()`）。限制：Linux 上 Qt 只回報能不能啟動 `xdg-open`（6.12.1 的 `QDesktopUnixServices::launchProcess` 以 `startDetached`），`xdg-open` 在、但沒有能開啟它的程式時（例如 WSL 另外裝了 xdg-utils 而沒有檔案管理員），Qt 回報成功，不會出現訊息，同 1.0.0。要自己執行 `xdg-open` 並等它結束、判斷結果，修正版不做；更新說明寫成「系統沒有可以開啟的程式時」。Wayland（驗收時發現，M21-02）：Qt 先要啟動權杖，`openUrl()` 一律回報成功。所以 Linux 上另外問 `SystemOpen::HasOpener()`：照 Qt 的找法，portal 的 D-Bus 服務檔（`dbus-1/services/org.freedesktop.portal.Desktop.service`，以 `QStandardPaths` 在 XDG 的資料夾中找）或 `xdg-open`、`kde-open`、`kde-open5`、`gnome-open`、`google-chrome`、`firefox`、`mozilla`、`opera` 之一（Qt 的 KDE、GNOME 的只在那個桌面用，這裡不分）。都沒有時，Qt 一定失敗，顯示訊息；`openUrl()` 仍然呼叫（沙箱中的 portal 等這裡沒有找的方式）。不連結 Qt D-Bus：只看服務檔在不在。測試中設了假的開啟函式時，不找系統的程式（`SetHasOpenerForTesting()` 另外指定）

## 驗收說明

**第一次交付（2026-11-30）**：

- **完成**：工作項目 1–6：
  - M20-R2：重新安裝時移除取消勾選的關聯
  - M20-R3：找封面只列名稱與類型、離開資料夾時停止
  - M20-R4：交給系統開啟失敗時的訊息與位置
  - 版本 1.0.1 與 `CHANGELOG.md`
  - 測試與檢查：Windows 全部 110 個測試通過（新增 `test_SystemOpen`），建置沒有警告，格式與 clang-check 通過；WSL 的 Debug、Release 沒有警告、109 個全部通過
- **要驗收的檔案**：發布流程做出的 1.0.1（https://github.com/terry0174/tsuzuku/actions/runs/46395434271 ，`09878d6`）。之後的 commit 只有測試與文件，打包的程式相同。在那次執行的頁面下載 `windows` artifact；AppImage 已放在 WSL 的 `~/release`（第 5、6 項）
- **要驗收的**：驗收清單第 1–7 項
- **WSL 中的確認**（M20-03 的重現，`/mnt/c`）：開啟 `animation` 的第一頁，1.0.0 約 10.5–11.9 秒，1.0.1 約 0.05 秒
- **改了的既有測試**：
  - `test_AboutDialog` 的 `license_filesBesideTheProgram_areLinked`：拿掉 `openExternalLinks()` 的檢查。連結改由 `SystemOpen` 開啟，開啟與失敗由新的測試檢查
  - `test_ThumbnailService` 的 `request_newRequest_dropsTheJobsNoLongerWanted`、`destructor_jobsRunning_dropsTheirResults`：改為擋在讀封面。列出現在一取消就停，原本的寫法走不到交回結果；保留它們原本測的（被丟掉的工作交回的結果不被採用、不交給已刪除的服務）
- **程式碼審查**：5 項。修正 3 項（Esc 與關閉鈕、兩個測試的路徑、CI 試裝的記錄檔）；1 項是 Qt 的限制，改寫更新說明；1 項不在範圍，記為待處理清單 M21-R1
- **CI**：第一次（`09878d6`，46395421315）macOS 的 `test_SystemOpen` 兩個失敗：測試沒有考慮 macOS 的訊息框沒有標題、Esc 以動畫按下。只改測試（`4ce56e6`）後重跑（46414002394），7 個工作全部通過（覆蓋率：行 92.9%、函式 97.1%）
- **已知的限制**：
  - Linux 上 `xdg-open` 在、但沒有能開啟的程式時，不會出現訊息：Qt 只回報能不能啟動 `xdg-open`
  - 壓縮檔中的封面的列出不會中途停止（M21-R1）
- **驗收中提出**：M21-01（Linux 上可以輸入的下拉選單的文字偏上），負責人決定排在下一個節點（M21-R2）
- **請負責人確認**：實作時的決定 1–3；待處理清單的 M21-R1（建議日常試用後評估）
- **通過後**：合併到 main（ff）並 push；tag `v1.0.1` 並 push，發布流程建立 Release 的草稿，由負責人發布；版本號改回 1.1.0；待處理清單移除 M20-R2～R4

**第二次交付（2026-11-30）**：

- **修正**：M21-02（`ade9990`）：Linux 上沒有 Qt 能用的開啟方式時（例如 WSL），「開啟記錄檔資料夾」與「關於」的兩個連結也顯示「無法開啟」。Windows 的行為不變（只在 Linux 判斷，Windows 與 macOS 一律交給系統）
- **要驗收的檔案**：發布流程做出的 1.0.1（https://github.com/terry0174/tsuzuku/actions/runs/46424596676 ，`3844a4f`）。之後的 commit 只有測試與文件，打包的程式相同。AppImage 已換到 WSL 的 `~/release`；Windows 的在那次執行的頁面下載 `windows` artifact
- **要驗收的**：第 5 項（重新驗收）。其他項目：用第一次的檔案驗收過的不必重做（建議：Windows 的程式只多了一個一律成立的判斷，縮圖與安裝檔沒有改），還沒驗收的用新的檔案
- **CI**：46424582002 的 Linux 與覆蓋率（GCC）有一個測試失敗：第一次交付時改的 `test_ThumbnailService` 兩個測試的時序，只改測試（`6e3fbc3`、`1061902`，見工作紀錄）。重跑（46437783811）：7 個工作全部通過（覆蓋率：行 92.9%、函式 97.1%）
- **請負責人確認**：同第一次交付（實作時的決定 1–3；待處理清單的 M21-R1）
- **通過後**：同第一次交付

## 工作紀錄

### 2026-11-30

- 負責人：開始 M21（第六階段的重新規劃：1.0 之後的修正，發布 1.0.1）
- 起點：main 的 `d35bdee`（第六階段的重新規劃與回顧），建立分支 `m21-post-1.0-fixes`；Windows 建置沒有警告，109 個測試全部通過
- 規劃前的檢查：GitHub 上沒有 issue 與安全回報；libarchive 3.8.11、libzip 1.12.1 是最新，M20-R1 不放進來
- 讀現況：安裝檔的 [Registry] 與 CI 的試裝、`test_WindowsInstaller`；`Vfs::FindCover`、`FileSystemBackend::List`、`ThumbnailService` 的取消；`OnOpenLogFolder`、「關於」的連結、`IFileSystemShell` 與測試中的訊息框。Inno Setup 7 的函式與 `HKA` 以安裝的編譯器與範例確認；Qt 6.12.1 的 `QDirListing`（`qdirlisting.cpp`、`qfilesystemiterator_unix.cpp`）以原始碼確認在 Linux 上用 readdir 的類型
- 量測（WSL，`/mnt/c` 的 `10000-images`）：Python 的 `scandir`：只有名稱 56 毫秒、名稱與類型 58 毫秒、逐一詢問大小與日期 15,519 毫秒；Qt 的 `QDirListing`（WSL 中的小程式，跑完刪除）：名稱與類型 44 毫秒、加上大小與日期 13,599 毫秒
- 計畫草稿與待確認問題 1、2（`5be79bc`）
- 負責人：1、2 照建議，計畫定案
- 工作項目 1：版本號 1.0.1（`3fd4fb9`），建置沒有警告、109 個測試全部通過
- 工作項目 2：安裝檔的 [Code]（實作時的決定 1）。`test_WindowsInstaller` 新增 `script_untickedTasks_removeWhatTheyRegistered`：[Registry] 中每個有登錄的勾選項目（images、comics、archives、folders）在 [Code] 都有處理，類別對到它的勾選項目（加 [Code] 之前失敗）。CI 的試裝加上「只勾圖片重新安裝」：圖片的登錄還在，漫畫的壓縮檔與資料夾的右鍵選單沒有了；在工作項目 6 的發布流程中第一次執行（腳本以 PowerShell 的剖析器檢查過語法）（`3f576bd`）
- 工作項目 3：只列名稱與類型的列出（實作時的決定 2）。新增的測試：`test_FileSystemBackend` 的 `listNames_folder_returnsNamesAndKindsOnly`、`listNames_stopRequested_endsEarly`、`listNames_missingFolder_returnsNotFound`；`test_Vfs` 的 `findCover_folder_listsNamesOnly`、`findCover_stopRequested_isNotFoundWithoutError`；`test_ThumbnailService` 的 `request_folderLeftWhileFindingItsCover_stopsTheListing`（列出被擋住時離開資料夾，列出停下、排程器空下來）。前五個行為的測試在實作前失敗（`listNames_missingFolder` 是防止退步）。Windows 建置沒有警告，109 個測試全部通過；WSL 的 Debug、Release 都沒有警告，108 個全部通過
- 工作項目 3 在 WSL 的確認（M20-03 的重現：Xvfb、負責人設定的複本、開啟資料夾為閱讀模式；縮圖模式顯示 `/mnt/c` 的 `tsuzuku-test`，2 秒後開啟 `animation`，各兩次）：第一頁 1.0.0 的 AppImage 11,879、10,479 毫秒 → M21 的 Release 50、52 毫秒；`tsuzuku-test` 的第一個畫面（15 個縮圖，含 `10000-files`、`10000-images` 的封面）1.0.0 在開啟 `animation` 之前沒有完成 → M21 415、361 毫秒（`8448292`）
- 工作項目 4：`ui/SystemOpen`（實作時的決定 3）。新增的測試：`test_SystemOpen`（開啟了沒有訊息、失敗時說明位置且可以選取、「複製位置」放到剪貼簿）；`test_AboutDialog` 的 `license_linkActivated_opensTheFile`、`license_fileNotOpened_saysWhichAndWhere`（接上之前失敗）；`test_MainWindow` 的 `openLogFolder_opened_opensTheLogFolder`、`openLogFolder_notOpened_saysWhereItIs`。改了既有的測試：`test_AboutDialog` 的 `license_filesBesideTheProgram_areLinked` 拿掉 `openExternalLinks()` 的檢查（改由 `SystemOpen` 開啟，由新的測試檢查）。翻譯 6 段。Windows 建置沒有警告，110 個測試全部通過（`1217150`）
- 工作項目 5：`CHANGELOG.md` 的 1.0.1：三項修正、下載（同 1.0.0 的寫法，加上「安裝在 1.0.0 上會保留設定」）、已知的限制。以發布流程的 awk 擷取，只有 1.0.1 的段落
- 交付前的程式碼審查（`/code-review` high，節點的全部修改）5 項：
  1. （重要）「無法開啟」的訊息框按 Esc、視窗的關閉鈕都關不掉：加上 `setEscapeButton`（`test_SystemOpen` 新增 `open_escape_closesTheMessage`，修正前失敗；實作時的決定 3）
  2. （重要）Linux 上 `xdg-open` 在、但沒有能開啟的程式時沒有訊息：Qt 只回報能不能啟動 `xdg-open`，修正版不做；更新說明改為「系統沒有可以開啟的程式時」（實作時的決定 3）
  3. （小）壓縮檔中的封面的列出不會中途停止：不在這個節點的範圍（實作時的決定 2）
  4. （小）`test_ThumbnailService` 的 `request_newRequest_dropsTheJobsNoLongerWanted`、`destructor_jobsRunning_dropsTheirResults` 原本以擋住的列出，讓被丟掉的工作跑到交回結果，測「不採用」「不交給已刪除的服務」；列出現在一取消就停，走不到交回。改為擋在讀封面（讀取失敗也會交回），並檢查確實讀了：改了既有的測試，保留它們原本測的
  5. （小）CI 的試裝中，重新安裝的記錄檔蓋掉第一次的：分開（`tsuzuku-setup-again.log`）
- 交付前的檢查（`09878d6`）：Windows 建置沒有警告、110 個測試全部通過；clang-check 250 個檔案沒有問題；WSL 的 Debug、Release 沒有警告、109 個全部通過
- 發布流程（tag `test-release-4`，`09878d6`，46395434271）全部通過：Windows 的打包與試裝（第一次含「只勾圖片重新安裝」的檢查）、AppImage 在 22.04 建置、在 22.04 與 24.04 開啟。給驗收的 1.0.1
- CI（`09878d6`，46395421315）：macOS 的 `test_SystemOpen` 兩個失敗（其他工作在暫停時還在跑或已通過）：`open_notOpened_saysWhereItIs` 的標題是空的（macOS 的訊息框不顯示標題，Qt 依 macOS 的規範不設）；`open_escape_closesTheMessage` 按 Esc 之後還沒關（macOS 上 Qt 以 `animateClick()` 按下 Esc 的按鈕，動畫之後才關，看了 `QMessageBox::keyPressEvent`）。程式沒有問題，是測試沒有考慮這兩個平台差異；打包的程式不變，給驗收的 1.0.1 仍可用
- 負責人：M21-01（輸入框的文字偏上）排在下一個節點（M21-R2）
- **暫停**（負責人要關機）。停在：CI 46395421315 的 Windows、模糊測試還在跑（GitHub 上，關機不影響）
- **下一步**：
  1. 修 `test_SystemOpen` 的兩個平台差異：macOS 不比對標題；Esc 改為按下後等它關（以計時器檢查，逾時才自己按「確定」），Windows 全部測試
  2. 看 CI 46395421315 其他工作的結果；修好後重跑 `ci.yml`
  3. 刪除 `test-release-4` 的 tag；1.0.1 的 AppImage 下載到 WSL 的 `~/release`（發布流程 46395434271 的 `linux` artifact）
  4. 驗收說明、roadmap 改為驗收中、交付
- 負責人（重開機後）：繼續。起點：`96c99de`，Windows 建置沒有警告、110 個測試全部通過。CI 46395421315 其他 6 個工作（Windows、Linux、模糊測試、覆蓋率、ASan、格式）都通過，只有 macOS 的 `test_SystemOpen`
- `test_SystemOpen` 的兩個平台差異（只改測試）：標題只在 macOS 以外比對（6.12.1 的 `QMessageBox::setWindowTitle()` 在 macOS 不設標題）；Esc 改為按下後等訊息框關閉（macOS 上 Qt 以 `animateClick()` 在動畫之後才按下），5 秒後還開著才由測試按「確定」並判定失敗。Windows 全部 110 個測試通過，clang-check 250 個檔案沒有問題
- `test-release-4` 的 tag 已刪除；1.0.1 的 AppImage（46395434271 的 `linux` artifact）放到 WSL 的 `~/release`，SHA-256 與 artifact 相同；在 Xvfb 以 FUSE 試開：Tsuzuku 1.0.1、Qt 6.12.1，截圖正常
- WSL（`4ce56e6`）：修改過的 `test_SystemOpen` 在 Linux 通過
- CI 重跑（`4ce56e6`，46414002394）：7 個工作全部通過（覆蓋率：行 92.9%、函式 97.1%）。交付驗收
- 負責人驗收：第 5 項沒有出現「無法開啟」，終端機只有 Qt 的三行 `Launch of ' file:///…' failed: Unable to detect a launcher`（驗收紀錄 M21-02）。原因：WSLg 是 Wayland，Qt 的 `openUrl()` 在要到啟動權杖之前就回報成功。我的測試用假的開啟函式，截圖在 X11（Xvfb），兩者都走同步的流程，沒有碰到 Wayland 的這條路；Linux 的介面行為也要考慮 Wayland 的差異（失誤，階段回顧時整理）
- M21-02 的修正（`ade9990`，實作時的決定 3）：`SystemOpen::HasOpener()`。先寫的 `open_reportedButNoProgramToOpenIt_saysWhereItIs` 在修正前失敗。Windows 建置沒有警告，110 個測試全部通過；WSL 的 Debug、Release 沒有警告，109 個全部通過；WSL 本身（沒有 portal、`xdg-open`）以小程式問 `HasOpener()`：false（跑完刪除）
- 發布流程（tag `test-release-5`，`3844a4f`，46424596676）全部通過：Windows 的打包與試裝（含重新安裝的檢查）、AppImage 在 22.04 建置、在 22.04 與 24.04 開啟。給第二次驗收的 1.0.1
- CI（`3844a4f`，46424582002）：Linux 與覆蓋率（都是 GCC）的 `test_ThumbnailService` 的 `destructor_jobsRunning_dropsTheirResults` 失敗（讀封面的次數 0，應為 1），其他 5 個工作通過。原因是程式碼審查第 4 項改的測試的時序：工作一開始就設為「讀取中」，那時可能還在列出資料夾；測試看到「讀取中」就取消，取消落在列出時，列出一取消就停（M20-R3），走不到讀封面。`request_newRequest_dropsTheJobsNoLongerWanted` 是同樣的寫法。整個測試執行檔一起跑時很少碰到（前兩次 CI、Windows 與 WSL 的全部測試都通過）；WSL 中只跑那一個測試函式時，200 次失敗 178 次（Debug 177 次），訊息與 CI 相同；另一個要等兩個工作都開始，200 次都通過。程式沒有問題，只改測試：
  1. 等到開始讀封面（測試的假後端在擋住之前就計入讀取的次數）才取消，再確認仍是「讀取中」（`6e3fbc3`）。只跑那兩個測試函式各 200 次：Windows、WSL 的 Debug 與 Release 都通過
  2. 擋住的讀取在測試提早結束時也放開（`qScopeGuard`，同 `request_folderLeftWhileFindingItsCover_stopsTheListing`）：否則等待的檢查失敗時，收尾一直等被擋住的讀取，卡到 ctest 逾時而不是失敗。故意改成等不到時，約 37 秒後失敗並結束（`1061902`）。Windows 上有一次單獨執行時逾時：當時 clang-check 與 WSL 的建置佔滿 CPU，排程器的執行緒是較低的優先順序，推測 10 秒內沒有讀到封面，就是這種卡住；之後 410 次沒有再出現
- 修改後（`1061902`）：Windows 建置沒有警告，110 個測試全部通過；WSL 的 Debug、Release 沒有警告、109 個全部通過，兩個測試函式各 200 次都通過；clang-check 250 個檔案沒有問題
- 1.0.1 的 AppImage 換成 46424596676 的 `linux` artifact（WSL 的 `~/release`），SHA-256 與 artifact 相同；在 Xvfb 試開：Tsuzuku 1.0.1、Qt 6.12.1。AppImage 沒有附帶 `xdg-open` 等開啟的程式與 portal 的服務檔，AppRun 與 hook 不改 PATH、`XDG_DATA_DIRS`：打包後 `HasOpener()` 的判斷與 WSL 中的小程式相同。`test-release-5` 的 tag 已刪除
- CI 重跑（`1061902`，46437783811）：7 個工作全部通過（覆蓋率：行 92.9%、函式 97.1%）
- 第二次交付
- 負責人：驗收通過

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|
| M21-01 | 調整 | 輕微 | Linux：設定對話框中的輸入框（例如字體大小）文字偏上（負責人 2026-11-30 在 WSLg 中看到，交付前提出；這次或下次處理都可以） | 在 WSL 的 Xvfb 重現（暫時加在 WSL 複本的測試中畫出每一頁，跑完還原）：可以輸入的下拉選單（字體大小、閱讀模式的「最多」）的文字比旁邊的數字欄與標籤高約 1 像素（「No limit」第 99–108 列，框 95–114；數字欄「100%」第 101–109 列，框 96–114，置中）；數字欄、一般的下拉選單沒有偏。樣式表中文字欄的內距不是原因（下拉選單內的文字欄去掉上下內距，位置不變）。原因還要查（可能是 Fusion 擺放可以輸入的下拉選單內的文字欄），要在 Windows 與 Linux 截圖比較；負責人的畫面有縮放，看起來更明顯。AI 建議下一個節點（已在跑 1.0.1 的 CI 與發布流程，外觀的小問題）；負責人：排在下一個節點 | 延後（M21-R2） |
| M21-02 | 錯誤 | 一般 | 驗收清單第 5 項：WSLg 中「開啟記錄檔資料夾」與「關於」的兩個連結，沒有出現「無法開啟」（終端機有 Qt 的 `Launch of ' file:///…' failed: Unable to detect a launcher`） | 在 Wayland 上，Qt 先向 compositor 要啟動權杖，`openUrl()` 立刻回報成功，拿到權杖後才開啟，失敗只寫記錄（6.12.1 的 `QDesktopUnixServices::runWithXdgActivationToken()`，看了原始碼）。AI 的測試以假的開啟函式、截圖在 X11（同步的流程）進行，沒有碰到這條路（AI 的疏漏）。修正：Linux 上另外確認系統有沒有 Qt 能用的開啟方式（portal 的 D-Bus 服務、`xdg-open` 等程式，`SystemOpen::HasOpener()`），沒有就顯示訊息（實作時的決定 3）。測試：`test_SystemOpen` 新增 `open_reportedButNoProgramToOpenIt_saysWhereItIs`（Qt 回報成功、但沒有開啟的程式：修正前失敗）、`hasOpener_programsOrPortal_lookedForOnLinux`（空的 PATH 與資料夾中沒有、加上 portal 或 `xdg-open` 就有） | 已修正 |

## 結果

- 通過日期：2026-11-30（第二次交付通過；第一次交付時第 5 項沒有出現「無法開啟」（M21-02），修正後重新驗收）
- 延後的項目：M21-01（待處理清單 M21-R2，下一個節點）。待處理清單的 M20-R2～R4 在 M21 完成，從清單移除
- 請負責人確認的：實作時的決定 1–3 照現在的做法；M21-R1 日常試用後評估
- 新的待處理：M21-R1、M21-R2，見 roadmap 的待處理清單
- CI：交付前的 `1061902`（46437783811）7 個工作全部通過；之後只有文件的修改。給驗收的 1.0.1 是發布流程 `3844a4f`（46424596676）做的，之後只改了測試與文件；發布的檔案在 tag `v1.0.1` 時由發布流程重新建置
