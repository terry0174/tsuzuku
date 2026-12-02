# M22 嚴重問題的修正（1.0.2）

- 狀態：完成（2026-12-02 通過，第三次交付之後，tag `v1.0.2`）。2026-12-01 開始，同日計畫定案
- 分支：`m22-critical-fixes`
- 對應的工作項目：project_plan.md「1.0 之後的維護」；待處理清單 M21-R2、M21-R3；2026-12-01 全面審查找到的問題中，會當掉、可能遺失資料、安全性、一般的 JPEG 被當成損毀的幾項

## 目標

修正 1.0.1 中最嚴重的幾類問題，加上排在這個節點的兩項 Linux 的外觀問題，發布修正版 1.0.2。

負責人 2026-12-01 決定：全面審查找到的問題先只處理 bug，分三個節點：M22（這個節點）是嚴重的問題，M23 是介面這一側（預覽、閱讀、主視窗與對話框、縮圖、書籤、快速鍵），M24 是核心這一側（檔案系統、壓縮檔、圖片與動畫、Linux、當機處理）。其他項目在這三個節點之後再決定。

## 範圍

- 包含：
  - 頁的清單變短之後，以過期的索引讀取頁：預覽模式刪除最後一頁、閱讀 → 預覽 → 刪除一頁 → 回閱讀模式。Debug 版會中止，Release 版是未定義行為
  - 檔案操作：跨磁碟的移動會刪掉沒有複製到的檔案；貼上磁碟的根目錄時，目標變成目的資料夾本身；改名失敗時在介面執行緒複製整個檔案；永久刪除指向資料夾的捷徑失敗；復原改名時舊名稱前後的空白被去掉
  - JPEG：檔頭有警告就被當成損毀；警告之後的致命錯誤顯示沒有寫入過的內容
  - 安全性的修正：特製的壓縮檔與動畫讓程式耗用大量的記憶體或時間（4 項，見現況 4；1.0.2 發布後補上細節）
  - RAR 不壓縮（stored）的項目沒有檢查 CRC
  - M21-R2：Linux 上可以輸入的下拉選單文字偏上
  - M21-R3：Linux（Wayland）的視窗外框跟著程式的深淺
  - 版本 1.0.2：版本號、`CHANGELOG.md`；以發布流程做出 1.0.2 驗收，通過後 tag `v1.0.2` 發布，版本號改回 1.1.0
- 不包含：
  - 全面審查找到的其他 bug：M23、M24
  - M20-R1（libarchive、libzip 上游的修正）：規劃前查過，兩者都還沒有新版（libarchive 3.8.11、libzip 1.12.1，與我們的相同）

## 現況

規劃前的檢查（development_process「發布之後」，2026-12-01）：GitHub 上沒有 issue，也沒有安全回報；libarchive、libzip 沒有新版。起點 `b003b5d`。

1. **頁的清單變短之後的索引**：
   - 預覽模式：`PreviewPanel::OnItemsReady()` 先換上新的清單，再呼叫 `UpdatePairing()`；配對變了就發出 `SpreadsChanged`，主視窗的 `UpdatePreviewStatus()` 立刻以 `GetSpreadPages()` 取得頁碼並 `at()`。這時 `index_` 還是舊的（到後面才更新），清單變短到舊的索引以下就超出範圍：最後一頁被刪除、或別的程式刪了檔案後按 F5。`GetSpreadOf()` 找不到配對時直接回傳舊的索引，所以單頁也會遇到；雙頁時 `UpdateDoublePageActions()` → `CanShift()` 更早就 `at()` 了
   - 閱讀模式：`ReadingPanel::Clear()`（離開閱讀模式時）不重設目前的頁 `current_`；不在使用中時重新列出只換清單、不重算 `current_`；`MainWindow::EnterReading()` 先 `UpdateModeWidgets()`（其中以舊的 `current_` 對新的清單 `at()`），之後才 `ShowPage()`
   - 主視窗另有幾處直接對面板的清單 `at()`（狀態列、閱讀歷史、書籤、圖片資訊），都依賴面板給的索引是對的
   - 現有的測試沒有抓到：`test_PreviewPanel` 的重新整理測的是單獨的面板（沒有主視窗接 `SpreadsChanged`）；`test_MainWindow` 沒有在預覽或閱讀模式讓清單變短
2. **檔案操作**：
   - 跨磁碟的移動是「複製後刪除原本的」：`FileTransfer` 的 `Runner::Run()` 一開始掃描要複製的項目，全部複製完後，`DeleteForGood()` **重新列出**來源、把當時在裡面的全部永久刪除。掃描之後才出現的檔案（例如下載或同步程式還在寫入）沒有被複製，卻被刪除。另外掃描用 `QDir::entryList()`，列不出來（網路磁碟暫時的錯誤）時是空的清單，與「空資料夾」分不出來，於是那個資料夾當成「複製成功」，之後再列一次列得出來，就把沒有複製過的檔案刪掉
   - `FileTransfer::Plan()` 以 `QFileInfo::fileName()` 取名稱，結尾是分隔符號的路徑（`D:\`、`/mnt/usb/`）是空的，目標就成了目的資料夾本身：在檔案總管對磁碟按複製、回到 Tsuzuku 貼上時，會詢問「已經有同名的項目」，選「取代」就把目的資料夾送進資源回收筒，再把整個磁碟複製過來
   - `QFile::rename()` 在系統的改名失敗時，會自己改用「複製再刪除」（Qt 6.12 的文件）：`FileOperations::Rename()`（在介面執行緒呼叫）、同一個磁碟的移動、從資源回收筒還原，三處都是。例如對一個被別的程式開著的大壓縮檔按 F2 改名，視窗會在複製期間沒有回應，最後仍然失敗
   - 永久刪除時，指向資料夾的捷徑（.lnk）被當成資料夾（`QFileInfo::isDir()` 跟著捷徑看目標），刪不掉。複製的程式（`FileTransfer.cpp`）已經以 `isShortcut()` 排除
   - 復原改名時呼叫同一個 `Rename()`，它會去掉名稱前後的空白：舊名稱開頭有空白時「復原成功」但名稱沒有改回去
3. **JPEG**：
   - `JpegDecoder` 的 `ReadHeader()` 把 `tj3DecompressHeader()` 的非 0 一律當成損毀；libjpeg-turbo 3.2.1 在讀檔頭時只要有「警告」也回傳 -1。檔頭有小瑕疵（區段之間多了幾個位元組等）、其他看圖軟體打得開的 JPEG，在這裡顯示損毀。解碼的階段本來就接受警告（保留解得出來的部分）
   - `Decode()` 的圖在解碼前沒有初始化（`QImage` 的這個建構式不填像素），而 libjpeg-turbo 的 `tj3GetErrorCode()` 在發生過警告之後一律回傳「警告」，之後的致命錯誤也一樣：漸進式的 JPEG 在後面的掃描損毀時，被當成「有警告但解出來了」，顯示那塊記憶體原本的內容並放進快取
4. **安全性**：4 項，都要特製的檔案才會發生，一般的漫畫檔不會遇到；`SECURITY.md` 把「特製的檔案讓程式無止境地耗用記憶體或時間」列為安全問題。其中一項要修改 libarchive 的修補（`vcpkg-ports/libarchive`）。細節在 1.0.2 發布後補上：
   - **極深、極長的路徑**：`ArchiveBackend` 建立壓縮檔中的資料夾時，每一層都產生到那一層為止的完整路徑，深度 d 時約 d² 個字元；名稱的長度與深度沒有上限，而且每個項目都從第一層開始逐層查詢，同一條很深的資料夾下有大量項目時，時間是項目數 × 深度 × 長度。`LibarchiveReader` 保存的名稱總量也沒有上限：壓縮過的 TAR（pax 的名稱最長 1 MiB）可以用很小的檔案宣稱大量的長名稱。`ContentNavigator` 在執行緒池中的三個工作（找前後的資料夾、列出、找資料夾）沒有接住例外，記憶體不足時程式結束
   - **無法解碼的名稱中有大量分隔符號**：`RawSegments()` 每遇到一個 `/` 或 `\`，就把前後兩段各解碼一次再比較：時間是分隔符號數 × 名稱長度
   - **7z 宣稱大量的項目**：libarchive 3.8.11 的項目上限是 1 億，在回傳第一個項目之前就依檔頭宣稱的數量配置項目表（每個約 88 位元組，1 億個約 8.8 GB）與串流的陣列；檔頭可以是壓縮過的，檔頭宣稱的大小也決定配置的大小
   - **動畫的影格時間**：AVIF 解出第一格之後逐格查詢時間（libavif 每次從頭累加：平方，各格各有時間紀錄時是立方）；WebP 逐格走影格的串列（每次從開頭找：平方）。每次解第一格都做（縮圖、封面、頁面、預載），不能取消
5. **RAR 不壓縮的項目**：libarchive 3.8.11 讀 RAR 4 不壓縮的項目時，資料讀完的那一次呼叫在比對 CRC 之前就回報結束（`archive_read_format_rar_read_data()` 的 `offset_seek >= unp_size`），CRC 的檢查走不到；RAR 5 不壓縮的項目同樣沒有比對（實作時以原始碼確認）。損毀的資料會當成正常的頁交給解碼器。M17 工作項目 7 發現，負責人當時決定不回報上游
6. **M21-R2**：WSL 的 Xvfb 量到可以輸入的下拉選單（設定的字體大小、閱讀模式的「最多」）的文字比旁邊的數字欄與標籤高約 1 像素；數字欄、一般的下拉選單沒有偏。程式自己的樣式（`InterfaceStyle`）只在字體放大時調整左右的寬度，上下的位置是 Fusion 決定的；樣式表中文字欄的內距不是原因（M21-01）
7. **M21-R3**：Wayland 上的外框由 Qt 畫，程式選了 Qt 的 GNOME 樣式外框（`ChooseQtPlatform()` 設 `QT_WAYLAND_DECORATION=adwaita`，M19 決定 17）。Qt 6.12.1 的這個外掛（`qwaylandadwaitadecoration.cpp`）只依桌面的設定服務（xdg-desktop-portal 的 `color-scheme`）決定深淺，不看程式的外觀；WSL 沒有這個服務，一律淺色。程式預設是深色，淺色的桌面上一打開就不一致。Qt 的開發版（2026-11）仍是同樣的做法

## 設計重點

1. **索引一定在清單的範圍內**：
   - `PreviewPanel::OnItemsReady()` 換上新的清單後，立刻算出目前的頁在新清單中的索引，再做配對（之後的流程照舊）
   - `ReadingPanel::Clear()` 把目前的頁設成 −1（與預覽面板一致）；不在使用中時重新列出也重設
   - 兩個面板對外給的索引（目前的頁、這一組的頁）在清單之外時視為沒有：主視窗不必各自檢查，也不會有第三個入口
2. **跨磁碟的移動只刪除複製過的**：複製時記下掃描到並且複製成功的項目；刪除原本的時，先刪這些檔案，再由深到淺以不遞迴的方式移除資料夾。資料夾因為多了東西而移除不了時保留它，並說明「原本的資料夾中還有後來加入的項目，已保留」。掃描時分辨「列不出來」與「空的」：列不出來就讓這個項目失敗，不複製也不刪除
3. **貼上根目錄**：`Plan()` 先去掉結尾的分隔符號；名稱是空的（磁碟或分享的根目錄）就回報問題，不放進計畫
4. **改名不再複製**：Qt 6.12.1 的 `QFile::rename()` 在系統的改名失敗時（任何原因），檔案一律改用整個複製再刪除；`QDir::rename()` 內部也是呼叫它（看了 6.12.1 的 `qfile.cpp`、`qdir.cpp`）。三處改用不會複製的系統呼叫：Windows 是 `MoveFileExW`（不帶 `MOVEFILE_COPY_ALLOWED`，目的已存在時失敗），Linux 是 `renameat2`（`RENAME_NOREPLACE`），macOS 是 `renamex_np`（`RENAME_EXCL`）；失敗就回報。只改大小寫的改名（Windows）照舊可以
5. **捷徑與復原**：刪除的判斷加上 `isShortcut()`（同 `FileTransfer.cpp`）；復原改名時照原本的名稱改回，不修剪、不檢查合法性
6. **JPEG**：讀檔頭時，錯誤只是警告而且寬高有效，就照常讀，警告附在結果上（圖片資訊、錯誤清單看得到）；解碼前先把圖填成灰色（PNG、WebP、JPEG XL 的解碼器都這樣做），致命錯誤的判斷再以 libjpeg-turbo 的原始碼確認，能分辨時當成錯誤
7. **安全性**：限制處理量並接住失敗；libarchive 的部分加在 overlay 的修補中（細節在 1.0.2 發布後補上）：
   - **路徑**：清理後超過 4,096 個字元或 128 層的項目略過（記錄一次警告與數量）；建立資料夾時先以整個上層路徑查詢，已經建好就直接用；資料夾路徑的字元總數上限 1,600 萬（約 32 MB），超過時需要新資料夾的項目略過。`LibarchiveReader` 的名稱總量（原始的位元組）上限 32 MiB，超過時與項目太多相同（顯示「太大」）。`ContentNavigator` 的三個工作接住例外：記憶體不足回報 `OutOfMemory`，其他回報 `Other`
   - **分隔符號**：改為線性的做法：`FilenameDecoder::SeparatorPositions()` 照解碼時逐字元的切法走一次，記下自成一個字元的 `/`、`\`，`RawSegments()` 在這些位置切開、各段解碼一次。結果與原本逐一試切相同，不設額度（解碼量的額度在 Windows 上仍要十幾秒，所以不用）
   - **7z**：libarchive 的 overlay 加上 `limit-7z-header.patch`：項目上限 10 萬（與程式自己的上限相同），檔頭在檔案中與解碼後的大小上限 64 MiB；超過時顯示「太大」，不是「損毀」
   - **動畫**：影格超過上限時不預先收集全部的時間：AVIF 512 格（時間表每格一筆時約 2,200 萬步）、WebP 5,000 格（約 1,250 萬步）。WebP 超過時也不檢查是否都能各自解碼（逐格解碼，結果相同、只是不平行）；這時圖片資訊顯示不出動畫的長度
8. **RAR 的 CRC**：在 libarchive 的 overlay 加修補：不壓縮的項目讀完時比對 CRC，不符就回報錯誤（頁顯示「損毀」）
9. **M21-R2**：先以 Qt 6.12.1 的原始碼查出原因（Fusion 擺放下拉選單內的文字欄、`QLineEdit` 的上下置中），在 WSL 的 Xvfb 與 Windows 截圖比較，再決定修法（例如在 `InterfaceStyle` 調整文字欄的上下位置）。Windows 也有同樣 1 像素的差，兩個平台一起修（待確認問題 5）
10. **M21-R3：程式自帶 GNOME 樣式的外框**：
    - Qt 6.12.1 的 adwaita 外框外掛（約 900 行，授權 LGPL-3.0-only 或 GPL-3.0-only 等，與 Tsuzuku 的 GPLv3 相容）放進 `third_party/`，保留原本的著作權聲明，列進 `third_party/notices.json`（第三方授權說明）
    - 只改深淺的來源：照程式的外觀（程式的調色盤），不看桌面。程式是深色時外框是 GNOME 的深色（標題列 #2E2E32，待確認問題 3 的 A），淺色時是 GNOME 的淺色（照舊），「跟隨系統」時就是桌面的深淺。所以桌面是淺色而程式是深色（預設）時外框是深色，桌面是深色而程式選淺色時外框是淺色（修正前兩者都跟著桌面）。按鈕的配置與標題的字型照舊向桌面的設定服務讀
    - 以靜態外掛編進程式（只在 Linux、找得到 Qt 的 `WaylandClientPrivate` 時），`ChooseQtPlatform()` 改設它；使用者自己設了 `QT_WAYLAND_DECORATION` 時照舊不動。打包不必改（程式碼審查之後改為動態外掛、Qt 6.12 以上才建置，打包時加入外掛：實作時的決定 4）
    - 用到 Qt 的私有 API：升級 Qt 時要跟著更新這份程式碼（記在 BUILD.md 的更新相依套件）
11. **版本**：工作項目 1 把版本號改為 1.0.2；`CHANGELOG.md` 加上 1.0.2 的段落（英文與正體中文；安全性的修正只寫概要）；交付前以發布流程在節點分支上推送 `test-release-*` 的 tag 做出 1.0.2 驗收（同 M21）

## 工作項目

每一項：先寫能重現問題的測試（修正前失敗）→ 修正 → 建置沒有警告 → 全部測試通過 → 格式化 → commit。標「先重現」的，重現不了就記下並劃掉。

- [x] 1. 版本號改為 1.0.2（`CMakeLists.txt`、`vcpkg.json`）
- [x] 2. 頁的清單變短之後的索引（設計重點 1）。要加的測試：`test_MainWindow`：預覽模式在最後一頁時刪除那個檔案並重新列出（單頁、雙頁各一）；閱讀模式到最後一頁 → 切到預覽 → 刪除一頁 → 回閱讀模式。兩個面板：清單變短後，對外給的索引在範圍內
- [x] 3. 檔案操作（設計重點 2～5）。要加的測試：`test_FileTransfer`：跨磁碟的移動中，在複製的途中往來源多放一個檔案，結束後它還在、原本的資料夾保留並說明；列不出的子資料夾讓項目失敗、來源不動；`Plan()` 的來源結尾有分隔符號時目標正確、來源是根目錄時回報問題。`test_FileOperations`：Windows 上被開著（不允許刪除的共用模式）的檔案改名很快失敗、沒有產生新名稱的檔案；指向資料夾的捷徑可以永久刪除（Windows）。`test_UndoHistory`：把「 a.txt」改名為「a.txt」再復原，名稱開頭的空白還在
- [x] 4. JPEG（設計重點 6）。要加的測試：`test_JpegDecoder`：區段之間多一個位元組的 JPEG（測試中由測試圖片插入），讀資訊與解碼都成功並附警告；漸進式的 JPEG 在第二次掃描的表頭截斷，解碼失敗或得到灰色的圖，不是未初始化的內容
- [x] 5. 安全性的修正（設計重點 7）。要加的測試：以特製的輸入確認時間與記憶體有上限、失敗時回報錯誤而不結束程式（細節見現況 4、設計重點 7）
- [x] 6. RAR 不壓縮的項目檢查 CRC（設計重點 8）。要加的測試：`test_LibarchiveReader`：RAR 4、RAR 5 不壓縮的項目改壞一個位元組，讀取回報損毀
- [x] 7. M21-R2（設計重點 9）：先重現與查原因；測試依原因決定（例如可以輸入的下拉選單中，文字欄上下的空白相等）；Windows 與 WSL 截圖比較修改前後
- [x] 8. M21-R3（設計重點 10）。要加的測試：`test_QtPlatform`：沒有設 `QT_WAYLAND_DECORATION` 時設成程式自帶的外框；決定深淺的函式（淺色、深色、跟隨系統）；Linux 上程式自帶的外框有註冊（靜態外掛）。實際的樣子在 WSLg 確認（見待確認問題 4）
- [x] 9. `CHANGELOG.md` 的 1.0.2（英文與正體中文）
- [x] 10. 交付前：`/code-review`；Windows 全部測試、clang-check；WSL 的 Debug 與 Release；`ci.yml`；發布流程（`test-release-*` 的 tag）做出 1.0.2，AppImage 放到 WSL 的 `~/release`；驗收說明

## 驗收清單

（安全性、RAR 的 CRC、在不同的磁碟之間移動與網路分享的細節由自動測試確認。）

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 執行 1.0.2 的安裝檔（升級 1.0.1） | 「關於」是 1.0.2；設定、書籤、閱讀歷史還在 | 通過（2026-12-02） |
| 2 | 預覽模式（單頁）翻到資料夾的最後一頁，按 Delete 並確認；雙頁再做一次 | 顯示新的最後一頁（雙頁是新的最後一組），沒有當掉 | 通過（2026-12-02） |
| 3 | 閱讀模式捲到最後一頁 → 按 2 切到預覽 → 按 Delete 刪除一頁 → 按 3 回閱讀模式 | 閱讀模式正常顯示，沒有當掉 | 通過（2026-12-02） |
| 4 | 在檔案總管對一個磁碟（例如隨身碟）按複製，回到 Tsuzuku 的某個資料夾按貼上 | 說明不能貼上磁碟的根目錄，資料夾沒有被動到 | 通過（2026-12-02） |
| 5 | 開啟有檔頭警告的 JPEG：`$env:TEMP\tsuzuku-m22\jpeg-header-warning.jpg`（測試資料的 `1000-images\0001.jpg` 在 APP0 之後多一個位元組） | 正常顯示；圖片資訊（Ctrl+I）有警告（1.0.1 顯示「損毀」） | 通過（2026-12-02） |
| 6 | Windows 與 Linux：設定 →「通用」的字體大小、「縮圖模式」的檔名字體大小、閱讀模式的「最多」 | 文字與旁邊的數字欄、標籤對齊（與數字欄同高） | 通過（2026-12-02，第二次交付；第一次 Linux 未通過，M22-01） |
| 7 | Linux（WSLg）：外觀選深色、淺色、跟隨系統 | 外框分別是深色、淺色、深色（與程式的內容相同：WSL 沒有桌面的設定，跟隨系統時程式用深色）；切換時立刻跟著變。桌面是深色而程式選淺色的情形 WSL 沒有，由自動測試確認（外框只看程式的外觀） | 通過（2026-12-02） |
| 8 | CI 與發布流程（AI 交付前執行，連結在驗收說明） | 全部通過 | 通過（2026-12-02）：發布流程 46889007597；CI 46888990857（第二次交付：46847212225、46847196806；第一次：46826588465、46826576316） |
| 9 | Windows：設定 → 一般的「主題」切換深色、淺色（M22-04） | 主視窗與設定對話框的標題列與內容一起改變，不會晚一步。切換時的停頓與 1.0.1 相同 | 通過（2026-12-02） |
| 10 | Linux（WSLg）：設定中的下拉選單（一般的「主題」、預覽模式的「閱讀方向」）選一個項目（M22-03） | 清單立刻消失；再打開正常 | 通過（2026-12-02，負責人以 WSL 的 Release 建置確認） |

## 待確認問題

1. **安全性的修正推送到 GitHub 的時機**：修正與測試（含特製的輸入）推送到節點分支就是公開的。
   - A. 照常推送（**建議**）：專案的使用者還很少，從推送到發布只有幾天；文件與 commit 訊息不寫重現的細節，1.0.2 發布後再補。CI 與發布流程都要推送後才能跑
   - B. 安全性的 commit 先留在本機，發布當天才推送：CI 與發布流程沒辦法事先跑，驗收的檔案要等到最後才做得出來
2. **修改 libarchive 的修補**（工作項目 5 的其中一項、工作項目 6）：依規則，動到相依套件要先問。修補只加上限與檢查，不改其他行為；本機重新建置 libarchive 約 5 分鐘，CI 的相依套件快取會重建一次。RAR 的 CRC 照之前的決定不回報上游
3. **M21-R3 深色時外框的顏色**：
   - A. GNOME 的深色（標題列 #2E2E32，**建議**）：與 GNOME 桌面上其他程式一致，對 Qt 原本的程式碼改動最少
   - B. 程式自己的主題色（標題列 #181818，與選單列、工具列同色）：視窗看起來是一整塊；要多改繪製的程式碼，淺色也要對應
4. **M21-R3 的確認方式**：Wayland 的外框在 offscreen 與 Xvfb 都畫不出來。
   - A. 在 WSL 安裝 weston（Wayland 的合成器，可以無畫面執行），由我截圖確認深淺與切換，你再在 WSLg 驗收（**建議**：上次 M21-02 就是沒有在 Wayland 上確認）。要在 WSL 以 apt 安裝 weston
   - B. 不安裝，由你在 WSLg 驗收時確認

負責人（2026-12-01）：1～4 照建議（照常推送；同意修改 libarchive 的修補；深色用 GNOME 的深色；在 WSL 安裝 weston 確認）。另外確認：桌面是深色而程式選淺色時，外框是淺色（照程式的外觀，設計重點 10）。

5. **M21-R2 的 Windows**（實作時，2026-12-02）：量測後 Windows 也有同樣 1 像素的差（閱讀模式「最多」的下拉選單與旁邊的數字欄都顯示「100%」時，文字在第 104–112 列對 105–113 列，框高 23 對 24；Linux 的 Xvfb 是 100–108 對 101–109，框高 22 對 23）。修法不分平台。
   - A. 兩個平台一起修（**建議**）：Windows 上可以輸入的下拉選單高 1 像素、文字下移 1 像素，與數字欄對齊
   - B. 只修 Linux：Windows 照舊；程式中要加平台的判斷

負責人（2026-12-02）：A。

## 實作時的決定

1. **JPEG 警告之後的致命錯誤**（設計重點 6）：libjpeg-turbo 3.2.1 發生過警告之後，`tj3GetErrorCode()` 對之後的致命錯誤也回報「警告」（`turbojpeg.c`），分辨不出來。這種情形與截斷的檔案相同：保留解出來的部分並附上警告，沒有解到的地方是灰色
2. **RAR 的 CRC 不檢查的情形**（設計重點 8）：分割在多個磁碟區的檔案，與 RAR 4 中途跳著讀（seek）過的項目（算出的 CRC 不是依序讀到的資料）照舊不檢查；程式只開單一個檔案、依序讀，兩者都不會遇到
3. **M21-R2 的原因與修法**（設計重點 9）：Fusion 讓可以輸入的下拉選單（`NumberCombo`）比數字欄矮 1 像素，文字欄的上下內縮是 2 像素（數字欄 3 像素）；`QLineEdit` 把文字放在文字欄的中間，於是文字比旁邊的數字欄高 1 像素。內嵌在下拉選單與數字欄中的文字欄不受樣式表影響（Qt 改用外層元件的規則，外層沒有規則），所以樣式表的內距不是原因（M21-01 的觀察）。修法：`InterfaceStyle` 讓可以輸入的下拉選單的文字欄上下內縮 3 像素；`NumberCombo` 的高度取同字型的數字欄的高度（建議高度與最小建議高度中較大的：字型大時，以行距算的最小建議高度較高，版面用它）。兩個平台都套用（待確認問題 5）
   - 驗收時更正（M22-01）：上面的量法有兩個缺陷。一是比的是元件的範圍：Fusion 畫數字欄的框時上下各內縮 1 像素，可以輸入的下拉選單畫滿，兩者同高時畫出來的框差 2 像素（兩個平台都是）。二是把下拉選單的文字換成「100%」來比：實際顯示的「不限制」「依系統」是中文，文字欄依文字外框的高度置中、基線照主字型，Linux 上中文用的備援字型較高，文字往上移 3 像素（數字欄的「0 像素」也是），數字不會。改為：可以輸入的下拉選單的框也內縮 1 像素（`NumberCombo::paintEvent()`）；數字欄與可以輸入的下拉選單的文字放在標籤放同樣文字的位置（`TextAsInALabel`：靠上對齊，上邊距照 QPainter 置中那一行的位置，文字改變時重算）。量法改為量畫出來的框，並以實際顯示的文字與標籤比較
4. **M21-R3 的實作**（設計重點 10）：
   - 深淺的判斷是視窗文字比視窗亮（`IsDarkPalette()`，在 `core/QtPlatform`），與 Qt 在 Windows 上決定深色標題列的方式相同；外框在程式的調色盤改變時（Qt 送給每個視窗的 `ApplicationPaletteChange`）跟著改
   - Linux 上以 Qt 6.12 以上一定建置（找不到 Qt 的 `WaylandClientPrivate` 或 `libwayland-dev` 時，設定就失敗並說明），不是找得到才建：否則 CI 少了套件時，AppImage 會悄悄少了這個修正。CI、發布流程、`scripts/wsl-setup.sh` 與 BUILD.md 加上 `libwayland-dev`。複本用到 Qt 6.12.1 的私有 API，較舊的 Qt（專案的最低版本是 6.8）設定時警告，改用 Qt 的 adwaita（程式碼審查：原本 Qt 6.8 設定就失敗）
   - 授權說明另列在 `third_party/notices-linux.json`，只在 Linux 打包時加入（`scripts/package-linux.sh`）：Windows 版沒有這段程式碼。`test_MakeNotices` 也讀它
   - 類別改名、外掛的鍵是 `tsuzuku`：使用者仍可用 `QT_WAYLAND_DECORATION=adwaita` 選 Qt 自己的
   - 外掛是動態的（`libtsuzuku.so`），Qt 只在 Wayland 上載入：建置在程式旁邊的 `wayland-decoration-client`（Qt 也在程式的資料夾找外掛），AppImage 中在 `usr/plugins/wayland-decoration-client`（`cmake/Install.cmake`）。原本是連結進程式的靜態外掛，程式因此在 X11 上也需要 libwayland-client，而 AppImage 不帶它（linuxdeploy 的排除清單；程式碼審查）。`scripts/package-linux.sh` 檢查程式不需要 Wayland 的函式庫。`IsDarkPalette()` 改為標頭中的 inline 函式，外掛不必連結 `tsuzuku_core`
   - WSL 中「跟隨系統」是深色：WSL 沒有桌面的設定，程式在系統的配色未知時用深色（`IsDarkTheme()`），外框照程式也是深色。驗收清單第 7 項原本寫淺色，已更正
5. **M22-04 的標題列重畫只在 Windows 10**：以另一個啟用狀態畫一次標題列再畫回來，標題列會閃一下；Windows 11 改了外框的深淺會自己重畫，不需要（手邊沒有 Windows 11 可以確認）。只在 Windows 的平台上做（offscreen 等沒有真正的視窗）
6. **M22-03 的修正只在 WSLg 上**：其他的合成器不會顯示隱藏的視窗，不必每次重建視窗。以 `/mnt/wslg` 是否存在判斷（WSLg 在每個 WSL 2 的 Linux 中都放這個資料夾）；在 WSLg 上的程式改用 Windows 的 X 伺服器時也會套用，只是多了重建視窗，沒有其他影響。對象是所有彈出式的視窗（下拉選單的清單、輸入的建議清單等），不只設定中的；選單關閉時 Qt 本來就銷毀它的表面

## 驗收說明

**第一次交付（2026-12-02）**：

- **完成**：工作項目 1–10：
  - 頁的清單變短之後的索引：預覽模式刪除最後一頁、閱讀 → 預覽 → 刪除一頁 → 閱讀，不再當掉
  - 檔案操作：在不同的磁碟之間移動只刪除複製了、之後沒有改變的項目；整個磁碟與網路分享不能貼上；改名不再複製整個檔案；指向資料夾的捷徑可以永久刪除；復原改名照原本的名稱
  - JPEG：檔頭只有警告時照常顯示；沒有解出來的地方是灰色（CMYK 也是）
  - 安全性的修正 4 項（細節在 1.0.2 發布後補上：現況 4、設計重點 7）；RAR 不壓縮的項目檢查 CRC
  - M21-R2（Windows 與 Linux）、M21-R3（Linux 的外框，程式自帶的外掛）
  - 版本 1.0.2 與 `CHANGELOG.md`
  - 測試與檢查（`d7ef8aa`）：Windows 全部 110 個測試通過，建置沒有警告，格式與 clang-check（250 個檔案）通過；WSL 的 Debug、Release 沒有警告、109 個全部通過
- **要驗收的檔案**：發布流程做出的 1.0.2（https://github.com/terry0174/tsuzuku/actions/runs/46826588465 ，`d7ef8aa`）。在那次執行的頁面下載 `windows` artifact；AppImage 已放在 WSL 的 `~/release`（第 6、7 項）
- **要驗收的**：驗收清單第 1–7 項
- **改了的既有測試**：
  - `test_QtPlatform` 的 `choose_decorationNotSet_gnomeStyleOnLinux` 改名為 `choose_decorationNotSet_theProgramsOnLinux`，期望由 `adwaita` 改為程式自帶的 `tsuzuku`（Qt 6.12 以前照舊是 `adwaita`）：外框改用程式自帶的（M21-R3）
  - `test_FileSystemBackend` 的測試小工具 `ReadDenied`：給系統的路徑加上 `\\?\`（原本對名稱結尾有空白的檔案拿掉的是另一個檔案的權限）；Linux、macOS 上也確認真的讀不到。用它的兩個既有測試改為失敗時說明可能是以 root 執行（`QVERIFY2`），檢查的內容不變
- **程式碼審查**：15 項（這個分支造成的 8 項、原本就有的 5 項、小問題 2 項）。13 項修正（8 個 commit），另外修正審查提到的同類缺口（vfs 的路徑，1 個 commit），見工作紀錄的「審查的第 1～9 批」；原本就有的 2 項不在這個節點的範圍：負責人排在 M24（待處理清單 M22-R1、M22-R2）
- **請負責人確認**：實作時的決定 1–4（決定 4 在程式碼審查之後改為動態外掛）
- **通過後**：合併到 main（ff）並 push；tag `v1.0.2` 並 push，發布流程建立 Release 的草稿，由負責人發布；版本號改回 1.1.0；待處理清單移除 M21-R2、M21-R3；1.0.2 發布後在本文件補上安全性的細節

**第二次交付（2026-12-02）**：

- **修正**：M22-01（`6a804f7`）：設定中可以輸入的下拉選單（字體大小、縮圖模式的檔名字體大小、閱讀模式的「最多」）畫出來的框與數字欄同高；文字欄中的中文（「不限制」「依系統」，數字欄的「0 像素」也是）與旁邊的標籤對齊。Windows 的文字位置不變，框也改為與數字欄相同
- **要驗收的檔案**：發布流程做出的 1.0.2（https://github.com/terry0174/tsuzuku/actions/runs/46847212225 ，`6a804f7`）。之後的 commit 只有文件，打包的程式相同。AppImage 已換到 WSL 的 `~/release`；Windows 的在那次執行的頁面下載 `windows` artifact
- **要驗收的**：第 6 項（重新驗收，Linux 與 Windows）。其他項目：用第一次的檔案驗收過的不必重做（這次只改了設定對話框的數字欄與可以輸入的下拉選單），還沒驗收的用新的檔案
- **測試與檢查**（`6a804f7`）：Windows 全部 110 個測試通過（`test_SettingsDialog` 新增 2 個），建置沒有警告，格式與 clang-check 通過；WSL 的 Debug、Release 沒有警告、109 個全部通過；CI（46847196806）7 個工作全部通過（覆蓋率：行 92.9%、函式 97.2%）
- **請負責人確認**：同第一次交付（實作時的決定 1–4；決定 3 已更正）
- **通過後**：同第一次交付

**第三次交付（2026-12-02）**：

- **負責人在第二次驗收時另外回報的三個問題**（驗收紀錄 M22-02～04）：
  - M22-04（`47982eb`）：Windows 上在設定中切換主題，主視窗與設定對話框的標題列與內容一起改變（原本 Windows 10 上過一會兒才變）
  - M22-03（`2312fe3`）：WSLg 上下拉選單選了項目之後，清單立刻消失（原本留在畫面上，點別的地方才消失）；負責人已以 WSL 的建置確認
  - M22-02：WSLg 的限制，不修改程式（負責人同意）
- **要驗收的檔案**：發布流程做出的 1.0.2（https://github.com/terry0174/tsuzuku/actions/runs/46889007597 ，`2312fe3`）。之後的 commit 只有文件，打包的程式相同。AppImage 已換到 WSL 的 `~/release`；Windows 的在那次執行的頁面下載 `windows` artifact
- **要驗收的**：第 9 項（Windows：標題列的重畫只能在桌面上看）。第 10 項已用 WSL 的建置確認，可以用新的 AppImage 再看一次。其他項目：用之前的檔案驗收過的不必重做（這次只改了切換主題時的外框與彈出式的視窗），還沒驗收的用新的檔案
- **測試與檢查**（`2312fe3`）：Windows 全部 110 個測試通過（新增：`test_Appearance` 1 個、`test_QtPlatform` 4 個、`test_SettingsDialog` 1 個），建置沒有警告，格式與 clang-check 通過；WSL 的 Debug、Release 沒有警告、109 個全部通過；CI（46888990857）7 個工作全部通過（覆蓋率：行 92.9%、函式 97.2%）
- **改了的既有測試**：`test_QtPlatform` 的 main 由 `QTEST_GUILESS_MAIN` 改為 `QTEST_MAIN`：新的測試要建立視窗；既有的測試內容不變
- **請負責人確認**：實作時的決定 5、6（新增）；1–4 同第一次交付
- **通過後**：同第一次交付

## 工作紀錄

### 2026-12-01

- 負責人：全面審查找到的問題先只處理 bug，分為 M22～M24；開始 M22
- 規劃前的檢查：GitHub 上沒有 issue 與安全回報；libarchive 3.8.11、libzip 1.12.1 是最新，M20-R1 不放進來
- 起點：main 的 `b003b5d`，建立分支 `m22-critical-fixes`；Windows 建置沒有警告，110 個測試全部通過
- 讀現況：各項問題的程式（`PreviewPanel`、`ReadingPanel`、`MainWindow`、`FileTransfer`、`FileOperations`、`UndoHistory`、`JpegDecoder`、`ArchiveBackend`、`ContentNavigator`、`InterfaceStyle`），libarchive 3.8.11 的 RAR 讀取、libjpeg-turbo 3.2.1 的 `tj3DecompressHeader()` 與 `tj3GetErrorCode()`（vcpkg 的原始碼），Qt 6.12.1 的 `QFile::rename()`、`QDir::rename()`（後者也會複製，設計重點 4 因此改用系統呼叫），`third_party/` 與第三方授權說明的做法
- 計畫草稿與待確認問題 1～4（`ea5a6eb`）
- 負責人：1～4 照建議，計畫定案；問到「桌面是深色、程式是淺色」：外框照程式的外觀（淺色），寫進設計重點 10 與驗收清單第 7 項
- 工作項目 1：版本號 1.0.2，建置沒有警告、110 個測試全部通過（`c32153d`）
- 工作項目 2：預覽面板換上新的清單後立刻算出目前的頁的索引，再做配對；閱讀面板離開時（`Clear()`）目前的頁設為 −1；兩個面板對外給的頁碼（目前的頁、這一組的頁）在清單之外時視為沒有。新增的測試：`test_PreviewPanel` 的 `refresh_fewerPages_thePagesGivenAreInTheList`（在面板發出 `SpreadsChanged`、`PageChanged` 的當下檢查）、`test_ReadingPanel` 的 `clear_thenFewerPages_noCurrentPageOutsideTheList`、`test_MainWindow` 的 `previewMode_lastPageGone_showsTheNewLastPage`、`previewMode_doublePageLastSpreadGone_showsTheNewLastSpread`（第一頁單獨、橫向圖不單獨：001｜002 003｜004）、`readingMode_enteredAgainAfterPagesWentInThePreviewMode_showsAPageOfTheList`。修正前：面板的兩個測試抓到清單外的頁碼（第 3 頁／共 3 頁；閱讀面板留著第 5 頁），主視窗的三個都是 Debug 版的 `QList::at: "index out of range"` 斷言中止；雙頁的測試改過設定後，也確認了修正前同樣中止。Windows 建置沒有警告，110 個測試全部通過（`7738c7c`）
- 工作項目 3：檔案操作。`FileTransfer`：計畫時以 `QDir::cleanPath()` 整理來源，名稱是空的（磁碟或分享的根目錄）回報新的問題 `RootOfAVolume`（貼上與拖曳移動各有說明）；掃描時 `entryList()` 是空的就以 `std::filesystem` 再開一次，列不出來時記下原因，那一層算失敗（搬移時整個項目失敗、已複製的部分刪除，來源不動）；跨磁碟的搬移只刪除掃描到並複製了的項目（由深到淺，資料夾只在空的時候移除），有後來放進的項目時保留並說明。改名不再用 `QFile::rename()`：新的 `RenameItem()`（Windows `MoveFileExW`、Linux `renameat2` 的 `RENAME_NOREPLACE`、macOS `renamex_np` 的 `RENAME_EXCL`；只改大小寫而檔案系統不分大小寫時，經由暫時的名稱改兩次，同 Qt 的做法），用在改名、同一個磁碟的搬移、從資源回收筒還原。永久刪除時捷徑（.lnk）當成檔案。復原改名照原本的名稱（`Rename()` 的 `as_given`）。長路徑的轉換（`WindowsPath()`）從 `SharedFile.cpp` 移到 `utils/Paths.h` 共用。新增的測試（修正前都失敗）：`test_FileTransfer` 的 `plan_sourceEndingWithASeparator_isNamedAsItsFolder`、`plan_rootOfAVolume_isRefused`、`run_moveToAnotherVolume_itemAddedMeanwhile_staysInItsFolder`（複製開始後才放進來源的檔案）、`run_moveFolderHoldingOneThatCannotBeListed_failsAndLeavesTheSource`（Windows 以拒絕列出的權限、其他系統移除權限）；`test_FileOperations` 的 `rename_fileHeldOpen_failsWithoutCopyingIt`、`systemShell_deleteFolderWithShortcut_deletesTheShortcutOnly`（兩者只在 Windows：開著的檔案、捷徑是 Windows 才有的情形）；`test_UndoHistory` 的 `undo_renameFromANameWithASpaceAround_givesItBackAsItWas`；`test_FileActions` 的 `paste_rootOfADrive_saysWhyAndPastesNothing`。修正前：目標是資料夾本身；根目錄被當成「貼進自己裡面」，訊息中是空的名稱；後來放進的檔案被刪掉；列不出的資料夾讓原本的檔案被刪掉；改名失敗的原因是 Qt 複製後刪不掉原本的（「Cannot remove source file」）；捷徑刪不掉；復原沒有改回。翻譯 4 段。Windows 建置沒有警告，110 個測試全部通過；建置一個測試時遇到一次 LNK1235，刪掉它的輸出重新建置後正常

### 2026-12-02

- WSL：`b8323e6` 的 Debug 與 Release 建置沒有警告，109 個測試全部通過
- 工作項目 4：JPEG。讀檔頭時 `tj3DecompressHeader()` 失敗但只是警告（`tj3GetErrorCode()` 是 `TJERR_WARNING`），就照常讀下去，解碼時再回報同樣的警告；解碼前把圖填成灰色（128）。警告之後的致命錯誤分辨不出來（實作時的決定 1）。新增的測試（修正前都失敗）：`test_JpegDecoder` 的 `readInfo_extraneousByteBeforeAMarker_readsIt`、`decode_extraneousByteBeforeAMarker_decodesItWithTheWarning`（測試中在 `baseline.jpg` 插入一個位元組；修正前是「損毀」）、`decode_progressiveCutInItsSecondScanHeader_showsNothingUndecoded`（`progressive.jpg` 的前 303 位元組；修正前是未初始化的內容）。Windows 建置沒有警告，110 個測試全部通過（`687d093`）
- 工作項目 6：RAR 的 CRC。libarchive 的 overlay 加上 `check-stored-crc.patch`：RAR 4 不壓縮的項目讀到結尾、回報結束之前比對 CRC；RAR 5 在讀出不壓縮的項目的最後一段時比對（與壓縮的項目同一個函式），結束照舊由讀取不壓縮資料的函式回報。上游的 master 也還沒有檢查（2026-12-02）。新增的測試 `test_LibarchiveReader` 的 `read_storedEntryDamaged_isCorrupt`（RAR 4、RAR 5 的測試檔改一個位元組：回報資料損毀，RAR 4 之後的項目照常讀到）；修正前兩者都讀到改壞的內容而沒有錯誤。第一版的 RAR 5 修改把項目標成已結束，下一次呼叫回報的結束位置是 0，libarchive 判為區塊的順序錯誤，完好的檔案也讀不到（既有的 `open_rar5_listsAndReadsEveryEntry` 抓到），改為只比對。解碼檢查工具比對修補前後的測試資料夾（M17 的 RAR、7z、TAR 等；RAR 4 的檔案都是不壓縮的項目）：79 個檔案的結果相同，120 張 PNG 逐位元組相同。本機重新建置 libarchive 約 5 分鐘（兩次）。Windows 建置沒有警告，110 個測試全部通過（`ce3dc89`）
- WSL：`ce3dc89`（含 `687d093`）的 Debug 與 Release 建置沒有警告，109 個測試全部通過；overlay 改了，先重新設定（vcpkg 重新建置 libarchive）
- 工作項目 5（安全性）的第 1 項：新增 6 個測試（修正前都失敗）。Windows 建置沒有警告，110 個測試全部通過。內容在 1.0.2 發布後補上，見 M22 結案後的紀錄（`d41b899`）
- 工作項目 5 的第 2 項：新增 2 個測試（其中 1 個在修正前失敗，另一個測新加的函式）。Windows 建置沒有警告，110 個測試全部通過；建置時連續遇到 LNK1235，原因是增量連結讓測試執行檔的 PDB 長到每個 700 MB 以上（`build/dev/tests` 共 24 GB），刪掉超過 200 MB 的 `.pdb`、`.ilk` 後正常（`6dd3803`）
- 工作項目 5 的第 3 項：libarchive 的 overlay 加上 `limit-7z-header.patch`；新增 3 個測試、既有的 1 個加 2 列（修正前都失敗）。解碼檢查工具比對修補前後的測試資料夾：結果與 PNG 都相同。本機重新建置 libarchive 約 5 分鐘。Windows 建置沒有警告，110 個測試全部通過（`4c6c5e1`）
- 工作項目 5 的第 4 項：新增 2 個測試（各 2 列，「超過」的列在修正前失敗）。Windows 建置沒有警告，110 個測試全部通過。工作項目 5 完成，內容在 1.0.2 發布後補上，見 M22 結案後的紀錄（`22ce49d`）
- WSL：`4c6c5e1`（含第 1～3 項）的 Debug 與 Release 建置沒有警告，109 個測試全部通過
- 工作項目 7：M21-R2。以截圖工具（設定對話框的每一頁，可以輸入的下拉選單與數字欄顯示同樣的「100%」，量框、文字欄與文字的列）在 Windows 與 WSL 的 Xvfb 量：兩個平台都是下拉選單的文字高 1 像素（實作時的決定 3）。負責人選兩個平台一起修（待確認問題 5）。修正後兩個平台在系統字體與 32 點時，閱讀模式那列的下拉選單與數字欄的框、文字欄、文字的列都相同；Windows 與 Linux 的對話框大小不變（系統字體、32 點）。新增的測試 `test_SettingsDialog` 的 `numberBoxes_besideASpinBox_theirTextsLevel`（系統字體、16 點、32 點，同高、文字欄的位置相同；修正前高度 22 對 23）。第一版只取數字欄的建議高度，16 點時差 1（數字欄的最小建議高度較高），改為兩者中較大的。Windows 建置沒有警告，110 個測試全部通過（`6b52fa5`）
- 暫停（負責人要關機）：工作項目 1～7 完成，都已 push。WSL 驗過到 `4c6c5e1`；`22ce49d`（工作項目 5 的第 4 項）與 `6b52fa5` 只在 Windows 跑過全部測試，下次先在 WSL 建置並測試。下一步：工作項目 8（M21-R3：程式自帶 GNOME 樣式的外框；上游的原始碼已下載到本機，要在 WSL 安裝 weston 確認），再來是 9（`CHANGELOG.md`）、10（交付前的檢查）。遇到的問題：建置時連續的 LNK1235 是測試執行檔的 PDB 過大（見第 2 項的紀錄）
- 接續：起點檢查時 `test_MainWindow` 的 `previewMode_doublePageLastSpreadGone_showsTheNewLastSpread`（工作項目 2 新增）失敗：刪除頁的檔案時它還開著（縮圖、頁面在背景讀取；Windows 上開著的檔案刪不掉），重開機後讀得較慢才出現。工作項目 2 的三個測試改為等到檔案可以刪除（`QTRY_VERIFY`）。第一次改成 `QTRY_VERIFY(QFile::remove(...))` 每次都失敗：`QTRY_VERIFY` 等到成立之後會再算一次運算式，檔案已經刪掉，第二次回傳 false；改為「刪掉了或已經不存在」。三個測試連續 10 次通過；Windows 建置沒有警告，110 個測試全部通過（`7ae4fb0`）
- WSL：`7ae4fb0`（含 `22ce49d`、`6b52fa5`）的 Debug 與 Release 建置沒有警告，109 個測試全部通過
- 工作項目 8：M21-R3。Qt 6.12.1 的 adwaita 外框外掛（qtwayland 的 `v6.12.1`，commit `966a42a1`）複製到 `third_party/qtwayland-adwaita`，深淺改照程式的調色盤（實作時的決定 4；修改的地方有 `Tsuzuku:` 註解，README 記著更新的步驟）。`ChooseQtPlatform()` 設 `QT_WAYLAND_DECORATION=tsuzuku`。WSL 安裝 `libwayland-dev` 與 weston（待確認問題 4）。以無畫面的 weston（`--backend=headless --debug`）與 `weston-screenshooter` 截圖：修改前三種外觀的外框都是淺色；修改後深色、淺色、跟隨系統分別是深色、淺色、深色，與程式的內容相同；另以小程式在執行中切換深 → 淺 → 深，外框每次跟著變。新增的測試：`test_QtPlatform` 的 `choose_decorationNotSet_theProgramsOnLinux`（原本的 `..._gnomeStyleOnLinux`，期望改為 `tsuzuku`）、`decoration_onLinux_builtIntoTheProgram`（Linux 上靜態外掛登記一次、鍵是 `tsuzuku`，其他平台沒有）；`test_Appearance` 的 `isDarkPalette_eachTheme_asTheProgram`（深色、淺色、跟隨系統時系統是淺色與深色，不論系統的配色）；`test_MakeNotices` 也讀 `notices-linux.json`。第一次在 WSL 截圖時建置中途失敗（截圖小程式的錯誤），跑到的是修改前的程式，改為建置失敗就停止。WSL 的 Debug 以修改後的檔案建置沒有警告，109 個測試全部通過；Windows 建置沒有警告，110 個測試全部通過（`06cfebd`）
- 工作項目 9：`CHANGELOG.md` 的 1.0.2（英文與正體中文）：當機、在不同磁碟之間移動、貼上整個磁碟、改名與捷徑、JPEG、RAR、安全性（只寫概要）、設定的數字欄、Linux 的外框；下載與已知的限制同 1.0.1，版本號改為 1.0.2
- 工作項目 10：交付前的程式碼審查（`/code-review`）找到 15 項（這個分支造成的 8 項、原本就有的 5 項、小問題 2 項）：13 項修正，原本就有的 2 項不在這個節點的範圍（記在本機，交付時請負責人決定放到哪個節點）
- 審查的第 1 批，Windows 的路徑：`WindowsPath()` 一律轉成絕對路徑並加上 `\\?\`（原本超過 260 字元才加），與 Qt 交給系統的路徑相同。沒有它時，Windows 會去掉名稱結尾的空白與句點：名稱結尾有空白的資料夾改名時，改到的是沒有空白的同名資料夾。永久刪除時去掉唯讀的 `MakeWritable()`、掃描時判斷資料夾列不列得出的 `ListingError()` 也改用它（原本超過 260 字元就失敗）。新增的測試：`test_FileOperations` 的 `rename_nameEndingWithASpace_renamesThatItem`（修正前改到沒有空白的資料夾）、`systemShell_deleteReadOnlyFolderOfALongPath_removesIt`（兩者只在 Windows）；`test_FileTransfer` 的 `run_copyFolderHoldingAnEmptyFolderOfALongPath_copiesIt`。後兩者在這台電腦修正前也通過（系統開了長路徑），留作回歸測試。Windows 建置沒有警告，110 個測試全部通過
- 審查的第 2 批，改名與同一個磁碟的搬移：系統說是同一個磁碟區、卻因為是另一個裝置而不能改路徑時（btrfs 的子卷、overlayfs；Windows 的 `ERROR_NOT_SAME_DEVICE`），`RenameItem()` 回報跨裝置，搬移改為複製再刪除（與跨磁碟相同，有進度、可以取消），原本直接失敗。檔案系統不能拒絕覆蓋時（Linux 的 NFS、9p、FUSE 回傳 EINVAL；macOS 的 FAT、exFAT、SMB 回傳 ENOTSUP），檔案先建立第二個連結（名稱已有項目時被拒絕）再移除原本的，同 Qt 的做法；原本先檢查再改名，中間出現的項目會被覆蓋，macOS 則是完全不能改名。新增的測試：`test_FileTransfer` 的 `run_moveRefusedAsAcrossDevices_copiesThenDeletesTheSources`（修正前項目以系統的訊息失敗）、`run_moveRefusedForAnotherReason_failsWithoutCopying`；`test_FileOperations` 的 `renameWithoutReplacing_fileAndFolder_getTheirNewNames`、`renameWithoutReplacing_nameTaken_refusesAndKeepsBoth`、`renameWithoutReplacing_linkToAFile_movesTheLinkItself`（Linux、macOS；競態無法以測試重現）。WSL：`/mnt/c`（9p）上 `renameat2` 的「不覆蓋」確實回傳 EINVAL，改名與搬移的測試以 9p 的暫存資料夾執行，走到新的做法並通過；只改大小寫的改名在 9p 上修改前後都失敗（原本就有的問題，記在本機）。Windows 建置沒有警告，110 個測試全部通過；WSL 的 Debug 建置這三個測試沒有警告、全部通過。建置時又連續遇到 LNK1235（PDB 在 190～210 MB 也會），刪掉所有 `.ilk` 與超過 100 MB 的 `.pdb` 後正常
- 審查的第 3 批，JPEG 的檔頭：警告之後的失敗也回報為警告（實作時的決定 1），沒有色彩空間的檔案（例如兩個色版，libjpeg-turbo 不能解碼）原本照常讀下去、解成整張灰色的圖；改為損毀，與沒有警告時相同。新增的測試 `test_JpegDecoder` 的 `readInfo_noColorSpaceAfterAWarning_failsAsCorrupt`（測試中把 `baseline.jpg` 改成兩個色版、插入一個位元組；修正前讀得到資訊）。Windows 建置沒有警告，110 個測試全部通過
- 審查的第 4 批，CMYK 的 JPEG 沒有解到的地方：`QImage::fill()` 給顏色時以 QPainter 畫，QPainter 不能畫在 CMYK 的圖上，工作項目 4 的灰色預填對 CMYK 沒有作用（是原本的記憶體，每次解 CMYK 的 JPEG 還記錄 QPainter 的 3 個警告）；改為直接填入灰色的位元組，Photoshop 的反轉 CMYK 先填反轉後的值（審查指出的是這種圖會是黑色）。新增的測試 `decode_progressiveCmykCutInItsSecondScanHeader_showsNothingUndecoded`（測試中以 TurboJPEG 產生漸進式的 CMYK，在第二次掃描的表頭截斷；修正前是 Debug 版堆積的填充值）。Windows 建置沒有警告，110 個測試全部通過
- 審查的第 5 批，Linux 的外框（實作時的決定 4 已更新）：外掛改為動態的 `libtsuzuku.so`，建置在程式旁邊的 `wayland-decoration-client`（Linux 的程式在 `build/<preset>/src`），AppImage 中在 `usr/plugins/wayland-decoration-client`；原本連結進程式，程式在 X11 上也需要 libwayland-client，而 AppImage 不帶它。只在 Qt 6.12 以上建置，較舊的 Qt 設定時警告、改用 Qt 的 adwaita（原本 Qt 6.8 設定就失敗）。`IsDarkPalette()` 改為標頭中的 inline 函式，外掛不連結 `tsuzuku_core`。`scripts/package-linux.sh`：Qt 的外框外掛照舊複製到同一個資料夾，並檢查程式不需要 Wayland 的函式庫。測試：`test_QtPlatform` 的 `decoration_onLinux_builtIntoTheProgram` 改為 `decoration_onLinux_aPluginNextToTheProgram`（讀外掛檔案的中繼資料：IID 與鍵 `tsuzuku`；程式中沒有靜態的外框外掛），`choose_decorationNotSet_theProgramsOnLinux` 依有沒有建置外掛期望 `tsuzuku` 或 `adwaita`；新的測試放在原本的靜態外掛上，兩個都失敗。WSL：程式需要的函式庫中沒有 Wayland 的（`readelf -d`），外掛需要 Qt 的 Svg、WaylandClient、Gui、DBus、Core；以無畫面的 weston 截圖，深色、淺色、跟隨系統的外框分別是深色、淺色、深色，與工作項目 8 相同；Debug 建置沒有警告，109 個測試全部通過。Windows 建置沒有警告，110 個測試全部通過。AppImage 在交付前的發布流程確認
- 審查的第 6 批，整個分享：`Plan()` 以名稱是不是空的判斷整個磁碟；整個分享（`\\server\share`）的名稱是分享名，原本照常貼上或搬移（搬移到另一個磁碟時，複製之後會刪掉分享中的一切）。改為也以 `IsRootPath()` 判斷，與整個磁碟相同地拒絕。`test_FileTransfer` 的 `plan_rootOfAVolume_isRefused` 加上分享的兩種寫法（Windows；修正前沒有拒絕，`localhost` 的分享，修正後不會去查）。Windows 建置沒有警告，110 個測試全部通過
- 審查的第 7 批，跨磁碟搬移最後的刪除：檔案原本以 `DeleteForGood()` 刪，複製之後還在寫入的檔案（下載）被刪掉，複製到的是較舊的內容；複製之後被換成資料夾的，連同裡面的一切被刪掉。改為掃描時記下檔案的修改時間，刪除前比較：大小或時間不同、或已經是資料夾的保留；檔案以新的 `DeleteFileForGood()` 刪（不刪資料夾，唯讀的也刪得掉）；已經不在的算刪掉了。保留時的說明分資料夾（放進了其他項目或有項目改變）與檔案（有改變）。新增的測試：`test_FileTransfer` 的 `run_moveToAnotherVolume_filesChangedMeanwhile_stayAsTheyAre`（複製途中一個檔案變大、一個只改了時間）、`run_moveToAnotherVolume_fileBecameAFolderMeanwhile_keepsWhatItHolds`；修正前兩者的檔案或資料夾都被刪掉。翻譯 2 段（原本的 1 段改寫）。Windows 建置沒有警告，110 個測試全部通過
- 審查的第 8 批，vfs 的路徑（審查的第 2 項提到同樣的缺口）：資料夾列出來是空的時再問系統原因的 `DiagnoseEmptyListing()`，與檔案開不了時再開一次取得錯誤碼的 `OpenFailureKind()`，給系統的路徑沒有 `\\?\`：名稱結尾有空白的空資料夾被當成不存在，開不了的檔案問到的是沒有空白的另一個檔案（原因變成「其他」）。改用 `WindowsPath()`。新增的測試：`test_FileSystemBackend` 的 `list_emptyFolderEndingWithASpace_returnsNoItemsAndNoError`、`read_fileEndingWithASpaceWithoutPermission_returnsAccessDenied`（Windows；修正前都失敗）；測試小工具 `ReadDenied` 也改用它（原本拿掉的是沒有空白的那個檔案的權限）。Windows 建置沒有警告，110 個測試全部通過
- 審查的第 9 批，以 root 執行的測試：拿掉權限的測試小工具（`test_FileTransfer` 的 `ListingDenied`、`test_FileSystemBackend` 的 `ReadDenied`）在 Linux、macOS 上只看 `chmod` 成功；root 仍然讀得到，測試以不相干的方式失敗（搬移成功了、列得出內容、讀得到資料）。改為也以 `access()` 確認讀不到，失敗時說明可能是以 root 執行（仍然失敗，不略過）。WSL 以 root 執行三個測試：修改前失敗在結果，修改後失敗在這個說明；以一般使用者執行都通過。Windows 建置沒有警告，110 個測試全部通過
- `CHANGELOG.md` 的 1.0.2 補上審查中修正、1.0.1 就有的兩項：在不同的磁碟之間移動時，途中有改變或被換成資料夾的檔案也保留；整個網路分享也不能貼上。其餘的審查項目是這個分支造成又修好的（1.0.1 沒有），或極少見的情形（名稱結尾有空白、超過 260 字元的路徑），不寫進更新說明
- 交付前的檢查（`d7ef8aa`）：Windows 建置沒有警告、110 個測試全部通過；clang-check 250 個檔案沒有問題；改了安裝規則，本機也建置了模糊測試（`dev-fuzz`），沒有警告；WSL 的 Debug、Release 沒有警告、109 個全部通過
- 發布流程（tag `test-release-6`，`d7ef8aa`，46826588465）全部通過：Windows 的打包與試裝、AppImage 在 22.04 建置（打包腳本新的檢查：外框外掛在 `usr/plugins/wayland-decoration-client`、程式不需要 Wayland 的函式庫）、在 22.04 與 24.04 開啟。給驗收的 1.0.2。`test-release-6` 的 tag 已刪除
- 1.0.2 的 AppImage（46826588465 的 `linux` artifact）放到 WSL 的 `~/release`（1.0.0、1.0.1 保留），SHA-256 與 artifact 相同。AppImage 中有 Qt 的兩個外框外掛與程式自帶的 `libtsuzuku.so`；在 Xvfb（X11）試開：Tsuzuku 1.0.2、Qt 6.12.1，截圖正常；在無畫面的 weston（Wayland）試開：深色、淺色的外框照程式的外觀
- CI（`d7ef8aa`，46826576316）：7 個工作全部通過（覆蓋率：行 92.9%、函式 97.2%）
- 交付驗收
- 負責人：程式碼審查中不在範圍的 2 項排在 M24（roadmap 的待處理清單 M22-R1、M22-R2）
- 驗收清單第 5 項的檔案在交付時沒有做出來（清單寫著「測試資料中加一張」，測試資料的工具沒有加），負責人問到時補做：`$env:TEMP\tsuzuku-m22\jpeg-header-warning.jpg`，由測試資料的 `1000-images\0001.jpg` 在 APP0 之後插入一個位元組（與 `test_JpegDecoder` 的做法相同）。以發布流程的 1.0.2 可攜版（`build/scratch`）開啟：正常顯示，記錄檔有 libjpeg-turbo 的警告（多餘的位元組）
- 負責人：驗收清單第 6 項，Linux 未通過（截圖：閱讀模式「最多」的下拉選單比數字欄高，文字偏上）
- M22-01：量負責人的截圖：可以輸入的下拉選單畫出來的框 23 像素、數字欄 21，「不限制」比標籤「最多」高 3 像素。在 WSL 的 X11、Wayland 都重現（另以小程式照程式從主視窗打開設定，切換主題、改字體大小也一樣）：工作項目 7 只比元件的範圍、文字換成「100%」來比，沒有看到。原因與修法見驗收紀錄 M22-01、實作時的決定 3 的更正。新增的測試：`test_SettingsDialog` 的 `numberBoxes_besideASpinBox_theirFramesLineUp`（畫出來的框的上下緣，修正前下拉選單 90–112、數字欄 91–111）、`numberBoxes_textOfAnyFont_whereALabelPutsIt`（文字欄靠上、上邊距照標籤的置中；修正前不是靠上）。以真正的字型截圖量（系統字體與 32 點、中文與英文介面）：Linux 的框相同，中文與標籤的上緣相同（「不限制」104–115 對「最多」104–115，「像素」205–216 對「頁與頁的間距」205–216），32 點時數字與英文上移 1 像素，與英文標籤的上緣相同；Windows 文字的位置與修正前完全相同（介面字型本身有中文），框相同；兩個平台的對話框與每一頁的大小不變。32 點時「字體大小」那一列的「依系統」比標籤高 2 像素，是標籤比下拉選單高、兩者上緣對齊的版面（修正前差 10 像素），沒有改。第一版只照主字型的行放（中文仍比標籤高 1 像素：標籤依實際用到的字型置中），改為照標籤的置中。Windows 建置沒有警告，110 個測試全部通過；WSL 的 Debug 建置沒有警告，`test_SettingsDialog` 通過
- 交付前的檢查（`6a804f7`）：Windows 建置沒有警告、110 個測試全部通過；clang-check 250 個檔案沒有問題；WSL 的 Debug、Release 沒有警告、109 個全部通過
- 發布流程（tag `test-release-7`，`6a804f7`，46847212225）全部通過：Windows 的打包與試裝、AppImage 在 22.04 建置、在 22.04 與 24.04 開啟。給第二次驗收的 1.0.2。`test-release-7` 的 tag 已刪除
- 1.0.2 的 AppImage 換成 46847212225 的 `linux` artifact（WSL 的 `~/release`），SHA-256 與 artifact 相同；外框外掛在 AppImage 中、程式不需要 Wayland 的函式庫；在 Xvfb（X11）與無畫面的 weston（Wayland）試開：Tsuzuku 1.0.2、Qt 6.12.1，外框的深淺照程式的外觀
- CI（`6a804f7`，46847196806）：7 個工作全部通過（覆蓋率：行 92.9%、函式 97.2%）
- 第二次交付
- 負責人：驗收清單第 6 項通過；另外回報三個問題，在這次一起解決（M22-02～04，見驗收紀錄）
- M22-04：原因有兩個。一是切換主題時 `ApplyTheme()` 先向 Qt 要求配色，Qt 當下以當時的調色盤（還是之前的）設定每個視窗外框的深淺，新的調色盤由 Qt 排進事件迴圈再送給每個視窗：淺色換深色時，外框在內容換好之後才變深。二是 Windows 10 改了外框的深淺之後不會重畫標題列，要等下一次畫它（例如視窗的啟用狀態改變），深色換淺色也一樣。修正：換好調色盤與樣式表之後，當下把調色盤的改變送給每個視窗（`UpdateWindowFrames()`，先給視窗的元件，外框讀它的調色盤）；Windows 10 上再把標題列以另一個啟用狀態畫一次、再畫回原本的狀態（`WM_NCACTIVATE`），讓它立刻重畫。新增的測試 `test_Appearance` 的 `applyTheme_switching_windowFramesTakeTheNewPaletteAtOnce`（主視窗與其上的對話框在切換的當下收到調色盤的改變，視窗的調色盤已是新的；系統切換深淺時也是）；修正前沒有收到。以小程式在 Windows 的平台確認（建立但不顯示的主視窗與對話框，讀回外框的設定 `DWMWA_USE_IMMERSIVE_DARK_MODE`）：修正前淺色換深色的當下兩者都是淺色，事件迴圈之後才是深色；修正後當下就是深色，深色換淺色、跟隨系統也是。標題列實際重畫的樣子要在桌面上看，請負責人驗收時確認。Windows 建置沒有警告，110 個測試全部通過
- 負責人：M22-02、M22-03 在 X11 與 1.0.1 也會發生；M22-03 選的項目有套用、點別的地方清單會消失，選單與右鍵選單不會留下。Windows 上以 Debug 版（`build\dev`）切換主題「不延遲但整個卡住」，1.0.1 不會。量切換主題的時間（真正的主視窗開著測試資料夾、從選單打開設定，offscreen）：Debug 每次約 3.3 秒、Release 約 0.33 秒，修改前後相同，卡住的是 Debug 版本身。負責人：可以接受
- M22-03：負責人在 WSLg 試：留下的清單不會隨滑鼠反白（不是真的清單），預覽模式的「閱讀方向」也會；以記錄 Wayland 訊息的腳本執行（`WAYLAND_DEBUG`），選了項目時程式就關閉了清單（`xdg_popup` 銷毀），但清單的表面（`wl_surface`）留到設定對話框關閉才銷毀；「檔案」選單關閉時表面立刻銷毀，所以不會留下。WSLg 的原始碼：Windows 上的視窗只在表面銷毀時刪除，隱藏的表面不再更新。修正：新的 `HiddenPopupDestroyer`（`core/QtPlatform`）在彈出式的視窗隱藏後銷毀它在平台上的視窗（Qt 再顯示時重新建立，QWidget 支援這個流程），只在 WSLg 上（有 `/mnt/wslg` 時，`IsWslg()`）由 `main.cpp` 建立。新增的測試：`test_QtPlatform` 的 `isWslg_itsFolder_onLinuxOnly`、`hiddenPopupDestroyer_popupHidden_itsWindowOfThePlatformGoes`、`hiddenPopupDestroyer_popupShownAgainAtOnce_keepsIt`、`hiddenPopupDestroyer_otherWindowsOrWithoutIt_keepTheirs`（測試改為有視窗的 `QTEST_MAIN`）；`test_SettingsDialog` 的 `lists_windowDestroyedOnceClosed_openChooseAndCloseAgain`（以滑鼠選兩次，清單每次都關閉、再打開正常）。修正前銷毀的兩個測試失敗。Windows 建置沒有警告，110 個測試全部通過
- 負責人問 M22-02 在實際的 Linux 上會怎樣：對話框會留在主視窗上面。程式告訴桌面對話框屬於主視窗（負責人的記錄中有 `xdg_toplevel.set_parent`），Wayland 的規範寫明這樣的視窗疊在父視窗之上，X11 的 `WM_TRANSIENT_FOR` 也是；只有在 WSLg 上，排列視窗的 Windows 不知道這個關係（沒有實際的 Linux 電腦，依規範與記錄判斷）。負責人同意記為 WSLg 的限制、不修改程式（M22-02 不處理）
- 負責人以 WSL 的 Release 建置（`~/tsuzuku/build/dev-release/src/tsuzuku`）在 WSLg 確認 M22-03 通過（驗收清單第 10 項）
- WSL：`2312fe3` 的 Debug 與 Release 建置沒有警告，109 個測試全部通過。X11（Xvfb）上以小程式在 `HiddenPopupDestroyer` 之下開關設定的「主題」與「閱讀方向」各三輪：每次選了項目，清單就關閉、X 的視窗銷毀，再打開時是新的視窗
- 交付前的檢查（`2312fe3`）：Windows 建置沒有警告、110 個測試全部通過；clang-check 250 個檔案沒有問題
- 發布流程（tag `test-release-8`，`2312fe3`，46889007597）全部通過：Windows 的打包與試裝、AppImage 在 22.04 建置、在 24.04 開啟。給第三次驗收的 1.0.2。`test-release-8` 的 tag 已刪除
- 1.0.2 的 AppImage 換成 46889007597 的 `linux` artifact（WSL 的 `~/release`），SHA-256 與 artifact 相同；外框外掛在 AppImage 中、程式不需要 Wayland 的函式庫；在 Xvfb（X11）與無畫面的 weston（Wayland）試開：Tsuzuku 1.0.2、Qt 6.12.1；記錄檔有「WSLg: the windows of closed popups are destroyed」（在 WSL 中偵測到 WSLg）
- CI（`2312fe3`，46888990857）：7 個工作全部通過（覆蓋率：行 92.9%、函式 97.2%）
- 第三次交付
- 負責人：驗收通過
- 負責人發布 1.0.2（2026-12-02，發布流程 46903773719 建立的草稿）。補上安全性的修正（工作項目 5）的細節：現況 4、設計重點 7；各項的測試（修正前都失敗）：
  - 第 1 項，路徑（`d41b899`）：`test_ArchiveBackend` 的 `list_entryBeyondTheLimits_isLeftOut`（名稱 4,096／4,097 個字元、路徑 128／129 層的項目，超過的略過；修正前 5 個都列出）、`list_foldersBeyondTheLimit_leftOutWithTheirEntries`（100 個項目各 128 層、路徑約 3,900 個字元；修正後列出 62 個完整的與 1 個建到一半的，38 個略過；修正前 100 個都列出，約 100 MB）；`test_LibarchiveReader` 的 `open_namesBeyondTheLimit_isTooLarge`（gzip 的 TAR，68 個 50 萬位元組的名稱，檔案約 35 KB；修正前照常開啟）；`test_ContentNavigator` 的 `listing_throws_reportsTheErrorWhenReady`、`findSibling_parentThrows_toldWhyNone`、`goToSibling_parentThrows_saysWhy`（列出時丟出 `std::bad_alloc`；修正前在 WSL 確認程式中止）
  - 第 2 項，分隔符號（`6dd3803`）：`test_FilenameDecoder` 的 `separatorPositions_charactersOfTheirOwn`（新的函式）；`test_ArchiveBackend` 的 `list_undecodableNamesOfManySeparators_listedAtOnce`（60 個名稱各有 4,000 個 `/` 與無法解碼的位元組，與同樣長度、沒有分隔符號的名稱比較時間；修正前在 WSL 的 Debug 是 27,971 對 101 毫秒）
  - 第 3 項，7z（`4c6c5e1`）：`test_LibarchiveReader` 的 `open_7zOfMoreEntriesThanTheLimit_isTooLarge`（手工的檔頭宣稱 100,001 個項目）、`open_7zHeaderLargerThanTheLimit_isTooLarge`（檔頭宣稱 64 MiB 多 1 位元組）、`kindOfMemoryError_message_limitOrNoMemory` 加 2 列；修正前都是「損毀」
  - 第 4 項，動畫（`22ce49d`）：`test_WebpDecoder` 的 `decode_framesUpToTheScanLimit_lookedAtAhead`（5,000／5,001 格）、`test_AvifDecoder` 的 `decode_framesUpToTheTimeLimit_giveTheirTimes`（512／513 格，每格一筆時間紀錄）；修正前「超過」的列失敗

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|
| M22-01 | 錯誤 | 輕微 | 驗收清單第 6 項，Linux（WSLg 的 AppImage）未通過：閱讀模式「最多」的下拉選單比旁邊的數字欄高，文字「不限制」比標籤「最多」高（負責人的截圖：畫出來的框 23 對 21 像素，文字高 3 像素） | 工作項目 7 的修正與量法不對（實作時的決定 3 的更正）：Fusion 畫數字欄的框時上下各內縮 1 像素，同高的下拉選單畫滿，框差 2 像素；中文用的備援字型較高，文字欄裡的中文往上移 3 像素，量的時候文字換成了「100%」。可以輸入的下拉選單的框也內縮 1 像素；數字欄與下拉選單的文字放在標籤放同樣文字的位置。Linux（X11、Wayland）的框相同、中文與標籤對齊；Windows 文字的位置不變、框相同；對話框與每一頁的大小不變 | 已修正 |
| M22-02 | 錯誤 | 一般 | Linux（WSLg）：開著設定對話框時點對話框外面，對話框跑到最下層，幾秒後才自己回到最上層（Windows 正常：對話框留在最上層，不能操作外面） | WSLg 的限制，X11 與 1.0.1 也是：程式告訴桌面對話框屬於主視窗（Wayland 的 `set_parent`），WSLg 的 Linux 這一端知道（所以對話框幾秒後回到上面），但在 Windows 桌面上排列視窗的 Windows 不知道，點主視窗時先把主視窗放到前面。實際的 Linux 桌面依 Wayland 的規範（`set_parent` 的視窗疊在父視窗之上）與 X11 的同樣規則，讓對話框留在主視窗上面。程式無法改變，負責人同意不修改程式 | 不處理 |
| M22-03 | 錯誤 | 一般 | Linux（WSLg）：設定對話框中的下拉選單選了項目之後不會關閉（Windows 正常） | 選的項目有套用，留下的清單不會隨滑鼠反白，點別的地方才消失；X11 與 1.0.1 也是。程式其實關了清單，留下的是畫面：WSLg 要等視窗的表面被銷毀才把它從 Windows 的桌面移除，Qt 關閉清單時保留它的表面給下一次用（選單的表面在關閉時就銷毀，所以不會留下）。改為在 WSLg 上，彈出式的視窗（清單等）關閉後銷毀它在平台上的視窗，再打開時由 Qt 重新建立（實作時的決定 6）。負責人以 WSL 的 Release 建置在 WSLg 確認（驗收清單第 10 項） | 已修正 |
| M22-04 | 錯誤 | 輕微 | Windows：在設定中切換主題，視窗的外框仍是之前的主題，過一會兒才變（Linux 正常） | 兩個原因：切換時 Qt 先以之前的調色盤設定外框的深淺，新的調色盤經由事件迴圈才送到視窗（淺色換深色時外框晚一步才變深）；Windows 10 改了外框的深淺之後不會立刻重畫標題列。改為換好調色盤時當下送給每個視窗，Windows 10 再讓標題列重畫（實作時的決定 5）。測試與 Windows 上的小程式確認外框的設定在切換的當下就是新的深淺；標題列的重畫請負責人在桌面上確認（驗收清單第 9 項）。切換時的停頓（Release 約 0.33 秒）與修改前相同，負責人可以接受 | 已修正 |

## 結果

- 通過日期：2026-12-02（第三次交付通過；第一次交付時第 6 項 Linux 未通過（M22-01），第二次交付後負責人另外回報 M22-02～04）
- 延後的項目：沒有。M22-02 是 WSLg 的限制，不修改程式（負責人同意）。待處理清單的 M21-R2、M21-R3 在 M22 完成，從清單移除
- 請負責人確認的：實作時的決定 1–6 照現在的做法
- 新的待處理：M22-R1、M22-R2（交付前的程式碼審查找到、1.0.1 就有的問題，排在 M24），見 roadmap 的待處理清單
- CI：交付前的 `2312fe3`（46888990857）7 個工作全部通過；之後只有文件的修改。給驗收的 1.0.2 是發布流程 `2312fe3`（46889007597）做的；發布的檔案在 tag `v1.0.2` 時由發布流程重新建置
- 1.0.2 已發布（2026-12-02，[GitHub Release](https://github.com/terry0174/tsuzuku/releases/tag/v1.0.2)）；安全性的修正（工作項目 5）的細節在發布後補上：現況 4、設計重點 7、工作紀錄
