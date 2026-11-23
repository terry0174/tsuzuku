# Tsuzuku 專案規劃

以 C++ 與 Qt 重製 MangaMeeyaCE 的跨平台漫畫閱讀器。

## 專案概述

以 C++ 重新實作 MangaMeeyaCE 漫畫閱讀器，重視效能、跨平台支援與現代化的記憶體管理。

## 專案目標

開發這個工具，是為了解決目前使用的看圖軟體遇到的問題：

| 問題 | 出現在 | Tsuzuku 的做法 |
|------|--------|----------------|
| 不支援新的圖片格式 | MangaMeeyaCE | 直接使用各格式的解碼函式庫，支援 AVIF、JPEG XL、WebP（含動畫）等格式（見「支援格式」） |
| 遇到錯誤時無法偵錯 | MangaMeeyaCE、Honeyview | 讀取失敗時顯示是哪個檔案、什麼原因，並寫入記錄檔（見「錯誤處理與診斷」） |
| 讀取速度太慢 | Honeyview | 效能列為最高優先：背景解碼、預載與快取，並以實測數據和現有工具比較 |
| 沒有類似縮圖模式的功能 | Honeyview | 縮圖模式列為第一階段的目標 |

## 核心需求

1. **效能優先**：快速載入圖片、流暢切換、智慧記憶體快取
2. **新圖片格式**：除了常見格式（JPG、PNG、GIF、WebP），也支援 AVIF、JPEG XL 等新格式；壓縮檔支援 ZIP（CBZ）、RAR（CBR）、7z（CB7）
3. **可偵錯性**：讀取失敗時，使用者看得到是哪個檔案、在哪個階段、什麼原因，並留下可追查的記錄
4. **跨平台支援**：Windows 10/11、macOS（Apple Silicon）、Linux；以 Windows 優先開發
5. **記憶體管理**：智慧快取機制，快取大小可設定
6. **開源友善**：採用開源授權，程式碼結構清晰
7. **使用者體驗**：完整的快速鍵支援（全域與各模式可分別自訂）、滑鼠操作可自訂、記住最近讀過的書（閱讀歷史）

## 重啟調整

本版（v2）是計畫暫停一段時間後重新啟動的修訂。以下記錄相對於 v1.9 的決定與理由，細節都已寫入本文各節。

### 確定的方向

1. **移除 DLL 外掛擴充系統**：刪除外掛管理器與外掛介面、`plugins/` 目錄、設定檔的 `plugins` 區塊、原第五階段（外掛功能），以及外掛相關的風險與文件。新格式改為在原始碼中加入對應的解碼器（見「技術選型」）。HTTP、資料庫等資料來源不再列入規劃，日後如有需要，直接在原始碼中新增後端。
2. **不支援 Windows 7**：最低需求改為 Windows 10（1809 以上，x64）。Qt 6 本身也不支援 Windows 7/8，與第 3 項一致。
3. **GUI 改用 Qt**：wxWidgets 改為 Qt 6（Qt Widgets），相關設計全部改寫，見下一小節。
4. **依專案目標新增需求**：「新圖片格式」與「可偵錯性」列為核心需求；新增「支援格式」與「錯誤處理與診斷」；成功指標加入以 MangaMeeyaCE、Honeyview 為對照的效能基準。

### 隨 Qt 一併調整的實作

- **版本**：最低 Qt 6.8；開發與發布使用 Qt 6.12 LTS（2026 年 9 月發布）。Qt 6.12 是最後一個支援 Windows 10 的 Qt 版本。
- **使用 Qt Widgets，不使用 Qt Quick（QML）**：主視窗、選單、設定與快速鍵對話框是 Widgets 的強項，而且全部用 C++ 開發，不必引入 QML。三種檢視模式本來就要自訂繪製；如果之後 CPU 繪製不夠快，可在 Widgets 中改用 `QRhiWidget`（Qt 6.7 起）以 GPU 繪製。
- **非 UI 模組也使用 QtCore**：字串與路徑一律使用 `QString`，背景工作使用 `QThreadPool`，結果以 signal 傳回 UI 執行緒。Windows 上的 `std::string` 路徑預設走系統字碼頁，遇到日文、中文檔名容易出錯，改用 Qt 型別可以避開，也省去型別轉換。只有 `ui/` 依賴 QtWidgets。
- **以 Qt 內建功能取代自製或第三方元件**：

| 用途 | 原規劃 | 改為 |
|------|--------|------|
| 快速鍵 | 自製 `KeyboardShortcut` 類別與跨平台按鍵對應 | `QKeySequence`、`QAction`、`QKeySequenceEdit` |
| 執行緒池 | 自製 `ThreadPool` | `QThreadPool`，外包一層 `TaskScheduler` 處理優先順序與取消 |
| 日誌 | 自製 `Logger` | `QLoggingCategory` 與自訂訊息處理器 |
| JSON | nlohmann/json | `QJsonDocument` |
| 單元測試 | Google Test | Qt Test |
| 次要的圖片格式 | stb_image | `QImageReader`（GIF、BMP、TIFF） |
| 自然排序 | 只提到壓縮檔內 | `QCollator`（numeric mode），檔案系統與壓縮檔共用 |
| 多語系 | 未指定 | Qt Linguist（`tr()`、`.ts`／`.qm`） |
| 部署 | 未指定 | windeployqt、macdeployqt、linuxdeploy |

### 採納的建議（v2.1）

v2.0 提出的建議已全部採納並寫入本文：

**架構與實作**

- **A1 統一的虛擬路徑（VFS）**：位置以「實體路徑 + 壓縮檔內路徑」表示。資料夾與壓縮檔之間的導覽（例如從一卷直接翻到下一卷）不再受限於「一次只持有一個 Provider」。原 `IContentProvider` 精簡為只負責列出與讀取的 `IVfsBackend`。見「虛擬檔案系統（VFS）與導覽」。
- **A2 相依套件管理**：以 vcpkg manifest 固定各解碼函式庫與 libzip、libarchive 的版本，並加入 `CMakePresets.json`。見「跨平台編譯設定」。
- **A3 Windows 優先**：第一到第五階段以 Windows 開發與測試；macOS、Linux 由 CI 確保可編譯並通過單元測試，實機測試與打包在第六階段。macOS 只出 Apple Silicon（arm64）版。
- **A4 C++20**：見「技術選型」。

**功能**

- **B1 雙頁配對規則**：橫向圖片單獨顯示、封面單頁、位移一頁。見「雙頁顯示規則」與「雙頁配對（PagePairing）」。
- **B2 壓縮檔檔名編碼**：非 UTF-8 的檔名以可設定的備援編碼（預設 CP932）解碼。見「壓縮檔讀取器」。
- **B3 閱讀進度自動記憶**：與書架分開，提前到第二階段，並釐清書架、書籤、閱讀進度三個名詞（M10 簡化為閱讀歷史）。見「書架、書籤與閱讀歷史」。
- **B4 開啟方式**：命令列參數、拖放、Windows 檔案關聯。見「開啟方式」。
- **B5 壓縮檔封面**：縮圖模式中，壓縮檔比照資料夾顯示封面。
- **B6 閱讀模式寬度上限**：可設定頁面的最大寬度。
- **B7 RAR、7z**：以 libarchive 支援，排在第五階段。見「支援格式」。
- **B8 可攜模式**：見「可攜模式」與「設定系統與資料位置」。
- **B9 滑鼠操作可自訂**：見「滑鼠操作」。

**開發順序**

- **C1**：ZIP/CBZ 讀取與閱讀進度提前到第二階段。見「開發階段規劃」。

### 影像解碼不使用 libvips（v2.3）

v2.2 以前規劃以 libvips 解碼與縮放。建立建置設定時才發現，在「Windows 優先、以 MSVC 編譯、以 PDB 分析當機」的條件下，取得 libvips 的每一種方式都有明顯的缺點：

| 取得方式 | 缺點 |
|----------|------|
| vcpkg（以 MSVC 編譯） | 官方 port 沒有 AVIF、JPEG XL 的 feature，連 GIF 載入器也被關閉，需要自行維護 overlay port；libvips 上游的 Windows 版以 MinGW 編譯，MSVC 版只有 vcpkg 在維護 |
| 官方預先編譯的 Windows 版 | 以 llvm-mingw 編譯，不附 PDB；JPEG XL 只在 all 版，而 all 版另含 ImageMagick、poppler、FFTW 等用不到的套件；C++ API 與 MSVC 的 ABI 不相容 |
| MSYS2 | 整個專案都要改用 MinGW，無法產生 PDB |

因此改為直接使用各格式的解碼函式庫（見「技術選型」）：全部是 vcpkg 官方 port，以 MSVC 編譯並有 PDB，錯誤也能對應到確切的階段與函式庫。代價是解碼層、縮放與色彩處理要自己實作，也要自行負責測試與防範惡意檔案，因應方式見「圖片載入器」與「品質保證」。

## 功能需求

### 1. 預覽模式（Preview Mode）

**功能說明**：
- 依序顯示目前資料夾或壓縮檔中的圖片
- 只顯示支援的圖片格式
- 適合快速瀏覽單張圖片
- 看到最後一張時繼續翻頁，預設前往同一層的下一個資料夾或壓縮檔（例如下一卷）；也可以設定為回到第一張，或停在最後一張（見「翻過最後一頁時」）
- 前往其他資料夾時（翻過最後一頁、Ctrl+→、Ctrl+←），同一層的每一個資料夾與壓縮檔都停，不跳過沒有圖片的與無法開啟的；到達的沒有圖片時，回到縮圖模式顯示它，無法開啟的在縮圖模式說明原因（M9 驗收時負責人決定，M9.5；原本跳過沒有圖片的）

**顯示方式**：
- 原始大小：圖片的一個像素對應螢幕的一個實體像素，最清楚；在縮放比例 150% 的螢幕上看起來會比較小
- 符合視窗寬度
- 符合視窗高度
- 符合視窗
- 指定比例：以指定的比例顯示（原始大小為 100%），翻頁後保持。選它時以畫面上目前的比例為準（先放大縮小到想要的大小，再選它固定）；這時 Ctrl+=、Ctrl+- 改變指定的比例並存起來；也可以點狀態列的縮放比例直接輸入數字（M14 規劃時負責人選擇，待處理清單 M12-R2）

**單頁、雙頁**：另外以 D 切換。雙頁時兩頁並排，像翻開的書，上面的顯示方式對整組套用，兩頁的左右依閱讀方向；配對方式見「雙頁顯示規則」（M13 規劃時負責人決定；原本是六種顯示方式，四種單頁加上雙頁（由左至右）、雙頁（由右至左））。「封面單頁」與「橫向圖片單獨顯示」也可以在預覽模式中以快速鍵（C、W）或「檢視 → 顯示方式」切換，與設定是同一個（M13 驗收時負責人提出，M13-02）。

**頁碼與跳頁**：
- 狀態列顯示「第 x / y 頁」、檔名與縮放比例；雙頁時顯示兩頁的頁碼（例如「第 4–5 / 180 頁」）
- 以頁面滑桿快速跳頁。頁面滑桿是狀態列上方獨立的一列，橫跨整個寬度；一律由左至右（第一頁在左端），不受閱讀方向影響
- 跳頁：拖曳頁面滑桿，或按 Ctrl+G（點狀態列的頁碼也一樣）以鍵盤操作頁面滑桿：← → 一頁、PageUp／PageDown 十頁、Home／End 頭尾、輸入數字跳到那一頁，Enter 前往、Esc 取消；操作中狀態列顯示按鍵的提示，畫面上的頁面在前往之前不變（M9 驗收時負責人提出，M9.5；取代原本「跳到第 N 頁」的對話框）
- 拖曳或以鍵盤操作頁面滑桿時，在滑桿上方顯示目標頁與前後頁的縮圖：目標頁在正中間、比較大，前後頁的張數依視窗的寬度，與滑桿一樣由左至右排列，每張標上頁碼；可在設定中關閉（「跳頁時顯示縮圖」；M7 規劃時負責人提出）
- 拖曳或以鍵盤操作頁面滑桿時改變視窗大小（例如按 F11）：取消跳頁，不換頁，縮圖收起（M14 驗收時負責人決定，待處理清單 M9.5-R1）
- 雙頁時，頁面滑桿與跳頁時的縮圖以組為單位，與實際看到的相同：滑桿一格一組（以鍵盤操作時 ← → 一組、PageUp／PageDown 十組，輸入的數字仍是頁碼，前往包含那一頁的一組）；縮圖的每個位置是一組，組的順序與滑桿一樣由左至右，同一組兩頁的左右與畫面相同，跨頁圖與頁面一樣高（M13 規劃時負責人提出；細節見 [M13-double-page.md](milestones/M13-double-page.md)）

**翻頁的方向**：翻頁的按鍵與點擊固定，不受閱讀方向影響：→ 是下一頁、← 是上一頁，Ctrl+→、Ctrl+← 是下一個、上一個資料夾，點擊畫面的右半是下一頁、左半是上一頁；Space、PageDown、滾輪、Home、End 也一樣，頁面滑桿與拖曳時的縮圖一律由左至右。閱讀方向只決定內容的順序：雙頁時兩頁的左右（見「雙頁顯示規則」），以及比視窗寬的頁面從哪一邊開始看：由右至左時從右邊開始，Space 與滾輪往左捲動（M7 驗收時負責人決定，M7-02）。

**翻過最後一頁時**：在設定中選擇：前往同一層的下一個資料夾或壓縮檔，顯示第一頁（預設）；回到這個資料夾的第一頁；或停在最後一頁。往前翻過第一頁時，設定為前往下一個資料夾的，前往上一個資料夾的第一頁；其他兩種停在第一頁。Ctrl+→、Ctrl+← 不受這個設定影響（M7 驗收時負責人決定，M7-03）。前往的資料夾不論有沒有圖片（M9.5，見上面的「功能說明」）。

**進入與離開**：在縮圖模式雙擊圖片、按 Enter 或 2 進入；Esc、Backspace、返回（Alt+←）或 1 回到縮圖模式，並選取剛才看的圖片。模式的按鍵依序是 1 縮圖模式、2 預覽模式、3 閱讀模式（M14 驗收時負責人提出；原本 1 是預覽模式、2 是縮圖模式）。開啟資料夾、開啟圖片時進入哪一種模式，見「開啟方式」。

**旋轉**：向右、向左旋轉 90 度，只轉目前這一頁，翻頁後恢復，不改變檔案。

**工具列**：加上顯示方式、縮小、放大與全螢幕的按鈕；縮圖模式也有縮小、放大（改變縮圖大小）與全螢幕。

**控制列的隱藏**：上方的控制列（選單列與工具列）與下方的控制列（頁面滑桿與狀態列）各自可以設定為自動隱藏，預設一律顯示。隱藏時多出看圖的空間；滑鼠移到畫面的上方（下方）邊緣停留片刻，或按 Tab，才以浮動的方式覆蓋在圖片上顯示，不改變中間的版面。全螢幕時一律自動隱藏。閱讀模式有自己的一組設定。細節見 [M7-preview-mode.md](milestones/M7-preview-mode.md)。

**內插演算法**：
- 自動（預設）：縮小時用面積平均，放大時用雙三次
- Nearest-Neighbor（最近鄰）
- Bilinear（雙線性）
- Bicubic（雙三次）
- Lanczos（Lanczos 重新取樣）
- 在「檢視」選單、設定的「預覽」頁簽選擇，或按 I 依序切換，切換時以 toast 顯示名稱；縮小、放大（包括手動放大）與旋轉都套用
- 選單與設定中，每個選項後面簡單標註速度與品質，例如「雙三次（較慢／高品質）」（M11 規劃時負責人提出）

**動畫格式（GIF、WebP、AVIF、JPEG XL）**（M12 規劃時負責人確認，細節見 [M12-animation.md](milestones/M12-animation.md)）：
- 可播放 GIF、WebP 動畫，以及 AVIF 影像序列、JPEG XL 動畫；APNG 只顯示第一格
- 依每一格的顯示時間播放；0 ms、10 ms 的影格以 100 ms 播放（與瀏覽器相同）
- 可選擇自動播放或手動播放（預設自動播放）
- 可選擇是否循環播放（預設循環）：循環時一直重複，不理會檔案中的循環次數；不循環時播放一次，停在最後一格
- 可以暫停、逐格（下一格、上一格），調整播放速度（0.25× 到 2.5×，每 0.25 一級，可以一鍵重設為 1×；負責人提出，M12 驗收時由 0.25×～4× 的七級改為這樣）
- 緩衝（負責人提出）：開始播放前先解碼約 1 秒的影格；解碼跟不上時停下來，左下角顯示載入中的圖樣，緩衝好再播放
- 同時解碼（M12 驗收時負責人選擇）：每一格都是完整畫面、不依賴前一格的 WebP，同時解碼幾格，解碼一格比顯示一格還久的大動畫也能以檔案的速度播放，上一格也只要解那一格；其他動畫一次解一格。同時解碼的格數可以設定（預設依處理器的數量）
- 解碼跟不上時（M12 驗收通過時負責人提出）：放不下全部影格、要邊播邊解碼的動畫，自動播放前的緩衝量出解碼比播放慢時，預設不自動播放，停在第一格並以 toast 警告（按 P 照常播放）；可以在設定中改為照常播放（停下來緩衝）。放得下全部影格的不算（第一輪之後就順暢）
- 設定的「動畫」頁簽（M12 驗收時負責人提出）：播放速度、同時解碼的格數、解碼跟不上時、自動播放、循環播放
- 顯示目前影格／總影格數
- 控制項：播放／暫停按鈕在工具列，影格（播放速度不是 1× 時加上速度）在狀態列；「檢視」選單的「動畫」，動畫的頁面在右鍵選單加上播放／暫停。M12 評估後維持 M7 暫定的位置，不改為浮在圖片上的控制列。工具列的動畫控制項由左至右是自動播放、循環播放（可切換的按鈕，與「檢視 → 動畫」是同一個設定）、播放／暫停、目前的播放速度（可以展開下拉選擇速度），只在動畫的頁面出現（M13 驗收時負責人提出，M13-03）
- 影格放在頁面快取中，與頁面共用上限；最近看過的動畫留在快取，翻回來不必再解碼（負責人決定，見「圖片快取」）

**讀取失敗**：
- 在畫面上顯示錯誤原因（檔案路徑、偵測到的格式、錯誤訊息），不略過、不中斷瀏覽

**效能最佳化**：
- 以快取預載前後頁
- 非同步載入，避免阻塞 UI

### 2. 縮圖模式（Thumbnail Mode）

**功能說明**：
- 快速預覽目前資料夾中的所有檔案
- 類似 macOS Finder 或 Windows 檔案總管的檔案管理方式
- 以「圖片 + 名稱」為單位顯示
- 由左至右、由上至下排列

**顯示規則**：
- **圖片檔**：直接顯示縮圖 + 檔名
  - 採用讀取快速、記憶體用量低的方式
  - 延遲載入（Lazy Loading）：縮圖進入可視區域時才載入
- **資料夾**：顯示「封面 + 資料夾底圖／圖示 + 資料夾名稱」
- **壓縮檔**：顯示「封面 + 壓縮檔標示 + 檔名」，雙擊即進入壓縮檔
- **封面**：依自然排序的第一張圖片；最上層沒有圖片時，往第一個子資料夾或壓縮檔找（依名稱，兩者一起排；最多兩層，壓縮檔算一層）。壓縮檔與壓縮檔內的資料夾，規則與資料夾相同
- **不支援的格式**：顯示系統預設圖示 + 檔名
- **讀取失敗的圖片**：顯示錯誤圖示 + 檔名，滑鼠停留時顯示失敗原因
- **閱讀進度**：最後讀的那一本（閱讀歷史的第一筆）的封面右上角標示讀到第幾頁，例如「45 / 180」；只標示它本身，包含它的資料夾或壓縮檔不標示（M10 負責人決定，見「書架、書籤與閱讀歷史」）

**縮圖大小**：可以調整，格子的版面隨之改變。
- 大小分為 64、80、96、128、160、200（預設）、256、320、400、512 十級（邏輯像素，見「外觀」）；在縮圖模式以 Ctrl+=、Ctrl+- 或 Ctrl+滾輪 跳到上一級或下一級，設定介面也用同一組級距
- 格子是正方形，邊長為縮圖大小：直的、橫的圖片都完整放在格子內
- 欄數依視窗寬度自動計算
- 名稱顯示在圖片下方，最多兩行，高度依字體大小計算；可以在設定中隱藏名稱。名稱的字體大小可以另外設定（預設與介面相同），改了立即生效

**切換資料夾**：Ctrl+→、Ctrl+← 前往同一層的下一個、上一個資料夾或壓縮檔，與檔案總管一樣每一個都停，包括沒有圖片的；順序與縮圖相同。兩端以提示（toast，見「外觀」）說明（M9 驗收時負責人提出，M9.5）；找不到時說明原因：上一層無法列出（例如網路磁碟中斷）、目前的資料夾已不在上一層（在別處改名或刪除）、在磁碟的最上層（M9.5-R2，M10）。

**排序**：資料夾與壓縮檔在前，其他檔案在後。可依名稱（預設，自然排序：1.jpg、2.jpg、…、10.jpg）、修改日期或檔案大小排序，也可以反向。排序方式同時套用到預覽與閱讀模式的頁面順序，以及前往下一個資料夾或壓縮檔時的順序。

**狀態列**：左邊是項目數；右邊是選取的資訊：選取一個時是大小與修改時間，圖片另外顯示尺寸（例如 1600 × 2400，製作縮圖時一併取得；M7 驗收時負責人提出，M7-04）；選取多個時是個數與檔案的總大小。

**檔案操作**：見「檔案操作」。

**動畫格式（GIF、WebP、AVIF、JPEG XL）**：
- 只以第一個影格作為縮圖
- 不播放動畫，降低效能負擔

**效能最佳化**：
- 虛擬捲動（Virtual Scrolling），檔案數量很多時也維持流暢
- 縮圖快取
- 可視區域外的縮圖延後載入

### 3. 閱讀模式（Reading Mode）

**功能說明**：
- 由上而下依序顯示目前資料夾或壓縮檔中的所有圖片
- 只顯示支援的圖片格式
- 適合連續閱讀漫畫、條漫（長條圖）等

**顯示方式**：單欄連續顯示，整欄置中。預設每一頁的寬度相同，比頁面寬度窄的圖片放大到頁面寬度，一本書的寬度一致；也可以改為原始大小（見「頁面寬度」）。頁與頁之間預設不留空隙，條漫接得起來（間距可以設定）。連續捲動主要用於條漫，條漫本來就是單欄；一般漫畫要雙頁閱讀時，使用預覽模式。

**頁面寬度**：兩種，以 M、工具列的下拉與「檢視 → 頁面寬度」切換；改了就存成設定（M14 規劃時負責人決定，待處理清單 M12-R2；原始大小與超過 100% 是 M14 驗收時負責人提出）：
- 符合視窗寬度的百分比（預設）：每一頁寬度相同。100% 是視窗寬度；「符合視窗寬度」在寬螢幕上會把頁面放得很大、捲動距離很長，因此設定中可以指定像素的上限，視窗比上限寬時 100% 是上限。百分比 20%～400%，可以用工具列的下拉與「檢視 → 頁面寬度」（200%、150%、100%～50%）、Ctrl+=、Ctrl+-、Ctrl+滾輪（100% 以下每次 10%，以上依預覽模式的縮放級距：125%、150%、200%、300%、400%）、Ctrl+0（回到 100%）改變，也可以點狀態列的「寬度 80%」直接輸入
- 原始大小：每一頁照圖片本身的像素顯示（同預覽模式的原始大小：圖片的一個像素對應螢幕的一個實體像素），寬度各自不同、各自置中。這時 Ctrl+=、Ctrl+-、Ctrl+滾輪改回百分比，從目前的頁在畫面上的寬度起算
- 頁面比視窗寬時可以左右捲動（見「捲動」），一開始置中；改變寬度時畫面中央的那一點不動

**捲動**：滾輪、↓ ↑ 捲動一小段，Space、Shift+Space（PageDown、PageUp）一個畫面，→ ← 到下一頁、上一頁的頂端，Home、End 到第一頁的頂端、最後一頁的底部；拖曳捲動（放開就停，沒有慣性）。預設平滑捲動，可以關閉。不顯示垂直捲軸，位置看頁面滑桿（M14 規劃時負責人決定）。頁面比視窗寬時左右捲動：拖曳（任何方向）、Shift+滾輪、觸控板左右滑動，不顯示水平捲軸（M14 驗收時負責人選擇）。

**目前的頁**：畫面垂直中央那條線所在的頁。狀態列的頁碼與檔名、閱讀歷史、圖片資訊與檔案操作的快速鍵都以它為準。

**頁碼與跳頁**：同預覽模式，狀態列顯示目前頁碼；頁面滑桿（拖曳時顯示縮圖）、Ctrl+G 跳頁，跳到的那一頁頂端對齊畫面的頂端。

**一本的結尾**：最後一頁下面接著「這是最後一頁」與下一個資料夾的名稱；畫面停在底部之後繼續往下捲動（滾輪、↓、Space、→）時依預覽模式的「翻過最後一頁時」設定（前往下一個資料夾、回到第一頁、停在最後一頁），第一頁的頂端往上捲動時同理。快速轉動滾輪到底、觸控板的慣性不會直接跳到別的資料夾：畫面要先停一下再捲（M14 實作時決定）；到底之後還沒停下就繼續捲動時，右下角提示停一下再捲動（M14 驗收時負責人提出）。Ctrl+→、Ctrl+← 直接前往下一個、上一個資料夾。

**進入與離開**：按 3 或「檢視 → 閱讀模式」，從預覽模式進入時停在同一頁；2 切換到預覽模式、Esc 與 1 回到縮圖模式，也停在同一頁。開啟圖片、開啟資料夾時可以直接以閱讀模式顯示（設定的「通用」頁簽，見「開啟方式」；M14 驗收時負責人提出，取代「閱讀」頁簽的「開啟圖片時以閱讀模式顯示」）。

**控制列的隱藏**：同預覽模式，閱讀模式有自己的一組設定。

**內插演算法**：與預覽模式共用同一個設定（「預覽」頁簽、I），選項見「預覽模式」（M14 規劃時負責人決定；原本各自一個）。

**動畫格式（GIF、WebP、AVIF、JPEG XL）**：
- 只顯示第一個影格
- 不播放動畫，維持閱讀流暢

**讀取失敗**：
- 以錯誤佔位區塊顯示原因，不影響其他頁面
- 佔位區塊的高度是說明的文字加上上下的留白，不依其他頁的寬高比估計；說明跟著頁面捲動（M14 驗收時負責人提出）

**效能最佳化**：
- 以快取預載接下來的圖片
- 虛擬捲動，只繪製可見區域的圖片
- 非同步載入，避免長時間阻塞 UI
- 很高的圖片（條漫常見一張高數萬像素）分段縮放與繪製

### 4. 雙頁顯示規則

預覽模式的雙頁顯示依以下規則：

- **跨頁圖**：橫向圖片（寬大於高）視為跨頁，單獨佔一個雙頁位置
- **封面單頁**：第一頁單獨顯示（可在設定中關閉）
- **位移一頁**：以快速鍵在目前這一組的第一頁前面（插入上一頁，Shift+D）或後面（插入下一頁，Ctrl+Shift+D）插入一張空白頁，後面的配對整體往後移一頁：這一頁顯示在它該在的那一側，另一側是空白（像實體書一樣），不是單獨顯示在中間。再按同一個取消，按另一個改成另一種；可以插入好幾處。用來修正插頁或缺頁造成的錯位：缺頁時依缺的是這一頁之前或之後那一頁選擇。只在雙頁時可以使用，單頁顯示時略過空白頁（M7 驗收時負責人提出，M7-01；前面或後面由 M13 驗收時負責人提出，M13-01）
- **閱讀方向**：由右至左時，每組的第一頁顯示在右側
- **排版**：同一組的兩頁縮放成相同的高度，緊貼並排、中間不留縫，整組置中；單獨一組的一頁（封面、跨頁圖、最後落單的一頁）置中
- **動畫**：同一組的兩頁都是動畫時，依設定「兩個都播」（預設）、「按閱讀順序播」（頁碼小的先播一輪，再換另一個，輪流）或「單獨顯示」（動畫的頁面與跨頁圖一樣單獨一組）；設定在「動畫」頁簽（M13 規劃時負責人提出）
- **不依每本書記住**：閱讀方向、單頁或雙頁是整體的設定，在預覽模式中切換時存成設定，與顯示方式相同；位移一頁的標記只在看這本書的期間有效，前往別的資料夾或壓縮檔時清除（M13 規劃時負責人決定；原本依資料夾或壓縮檔分別記住，再次開啟時沿用）

### 5. 開啟方式

- **命令列參數**：`tsuzuku <路徑>`。檔案總管的「開啟檔案」、把檔案拖到捷徑上，都是透過命令列參數傳入
  - 圖片：開啟所在的資料夾，以設定「開啟圖片」的模式顯示該圖片：預覽模式（預設）或閱讀模式（M14；M14 驗收時由「閱讀」頁簽的勾選改為「通用」頁簽的選項）；壓縮檔內的圖片也一樣（例如 `D:\漫畫\第01卷.zip\001.jpg`）
  - 壓縮檔：與資料夾相同（M9 負責人決定；原本是以預設檢視模式開啟，並回到上次閱讀的頁面。M10 決定不自動回到上次的頁面，改由「閱讀歷史」跳往）
  - 資料夾：依設定「開啟資料夾」：縮圖模式、預覽模式（預設）或閱讀模式。資料夾本身有圖片時（不看子資料夾）以這個模式顯示第一張；沒有圖片時以縮圖模式顯示（M14 驗收時負責人提出；原本一律以縮圖模式開啟）
- **開啟資料夾的其他方式**：在縮圖模式中雙擊或按 Enter 開啟資料夾、壓縮檔，「開啟資料夾」（Ctrl+Shift+O）、以「開啟檔案」選擇壓縮檔，都依「開啟資料夾」的設定；上一層、上一頁、下一頁、縮圖模式的 Ctrl+→ ←、閱讀歷史、啟動時開啟上次的位置照舊（M14 驗收時負責人決定；工具列的位置只顯示、不能輸入）
- **拖放**：把檔案或資料夾拖到視窗上開啟，規則同上
- **沒有指定路徑**（直接執行程式）：開啟上次關閉時的位置；找不到或無法存取時（例如外接硬碟沒有接上），顯示提示畫面
- **Windows 檔案關聯**：由安裝程式設定。使用者可以勾選要關聯的副檔名；`.zip` 預設不勾，避免搶走壓縮軟體的關聯
- **只開一個視窗**：程式已經在執行時，再次開啟檔案（例如在檔案總管中雙擊）會交給既有的視窗，不另開新視窗；這也避免多個執行個體同時寫入設定與閱讀歷史而互相覆蓋。可攜版與安裝版的資料位置不同，可以同時執行（實作見「只開一個視窗（SingleInstance）」）

### 6. 滑鼠操作

- **滾輪**（預覽模式）：翻頁或縮放，可在設定中選擇；按住 Ctrl 時為另一種。翻頁時，頁面比視窗高（或寬）就先捲動，到底之後再翻頁
- **滾輪在頁面滑桿上**（預覽模式）：翻頁，一格一頁，向下是下一頁；不受「以滾輪縮放」的設定影響（M7 驗收時負責人決定，M7-05）
- **點擊**（預覽模式）：點擊畫面的右半是下一頁、左半是上一頁（可關閉），不受閱讀方向影響
- **雙擊**（預覽模式）：關閉點擊翻頁時切換全螢幕；點擊翻頁開啟時沒有作用（連點兩下就是翻兩頁）
- **拖曳**：放大時平移畫面；拖曳不會觸發點擊翻頁
- **閱讀模式**：滾輪捲動，Ctrl+滾輪改變頁面寬度，頁面比視窗寬時 Shift+滾輪左右捲動；拖曳捲動（放開就停，比視窗寬時任何方向）；滾輪在頁面滑桿上一格一頁，同預覽模式（M14）

### 7. 書架、書籤與閱讀歷史

| 名詞 | 意思 | 產生方式 |
|------|------|----------|
| 書架 | 收藏的漫畫清單，可分類、加標籤 | 手動加入或掃描資料夾 |
| 書籤 | 某本漫畫中特定頁面的標記 | 手動新增 |
| 閱讀歷史 | 最近 10 個以預覽、閱讀模式開啟的資料夾或壓縮檔，與各自上次看的頁面 | 自動記錄 |

- 選單列的「閱讀歷史」列出這 10 個，最新的在最上面，每項是名稱與讀到第幾頁（例如「第01卷.zip　45 / 180」，名稱相同時加上上一層的名稱），點一下以上次使用的模式（預覽或閱讀模式）開啟上次看的那一頁（M14；之前一律以預覽模式）；最下面是「清除閱讀歷史」
- 縮圖模式中，最後讀的那一本的封面標示讀到第幾頁（見「縮圖模式」）
- 不會自動回到上次的頁面：開啟資料夾或壓縮檔、前往下一本，都與平常相同（M10 負責人決定，取代原本每本書的閱讀進度與「再次開啟時自動回到上次閱讀的頁面」）
- 閱讀歷史不需要先把漫畫加入書架
- 書架排在第一版發布之後（第七階段）；要怎麼簡化（例如只保留釘選資料夾與最近開啟），之後再討論

### 8. 可攜模式

- 執行檔旁有 `portable.ini` 時啟用：設定、書架、書籤、閱讀歷史、縮圖快取與記錄檔，都存放在執行檔旁的 `data/` 資料夾，方便放在隨身碟使用
- 沒有 `portable.ini` 時，使用系統的標準位置
- 執行檔所在的資料夾無法寫入時（例如安裝在 Program Files），改用標準位置，並在記錄檔與「關於」中說明

### 9. 檔案操作

縮圖模式對選取的項目，可以使用以下全部。預覽模式只對目前的圖片提供在檔案總管中顯示、複製到剪貼簿、移到資源回收筒（之後顯示下一張）與復原刪除（M7 規劃時負責人決定）；閱讀模式同預覽模式的四項，快速鍵與選單列對目前的頁，右鍵選單對按右鍵的那一頁，刪除後下一頁接上（M14 規劃時負責人決定）：
- 在檔案總管中顯示（macOS 為 Finder）：開啟所在的資料夾並選取這些項目；縮圖模式什麼都沒選時開啟目前的資料夾
- 複製圖片到剪貼簿（選單上是「複製到剪貼簿」，與檔案的「複製」區分）：剪貼簿一次只能放一張圖片，縮圖模式中只對目前的項目（有焦點框的那一個）
- 以外部程式開啟（預設為系統關聯的程式，可在設定中指定）：選取多個時每個各開一次，超過 10 個時先確認
- 刪除：預設移到資源回收筒（預設會先確認，可在設定中關閉）；可在設定的「檔案操作」頁簽改為永久刪除，永久刪除一律確認（不能關閉，預設按鈕是「取消」）。無法移到資源回收筒時（例如網路磁碟機）只說明原因，不會改成永久刪除
- 剪下（Ctrl+X）、複製（Ctrl+C）、貼上（Ctrl+V）檔案與資料夾（M6.5）：貼上到目前的資料夾，可以與檔案總管互相貼上；在同一個資料夾貼上複製的項目時加上「- 複製」；同名時詢問取代、略過或保留兩者（可以套用到全部），取代的項目移到資源回收筒；複製、移動、刪除在背景執行，超過 0.5 秒時顯示進度並可以取消，進行中不能開始其他檔案操作
- 復原（Ctrl+Z）：重新命名、移到資源回收筒、複製、剪下後貼上（移動）、新增資料夾都可以連續復原，保留這次執行程式的期間；永久刪除無法復原；復原複製時，副本移到資源回收筒（M6.5）
- 新增資料夾（Ctrl+Shift+N，縮圖模式）：在目前的資料夾建立「新增資料夾」，已有同名的項目時是「新增資料夾 (2)」等，建立後選取它並直接編輯名稱（同重新命名）；復原時移到資源回收筒；壓縮檔內不能使用（M10 驗收時負責人提出，M10-03；M6 與 M6.5 規劃時原本不做）
- 重新命名（F2）：檔案與資料夾，一次一個項目。縮圖模式中與檔案總管相同，在格子的名稱位置直接編輯：預先選取主檔名（不含副檔名），Enter 或點別處確定、Esc 取消；名稱不合法或已有同名的項目時說明原因，項目維持原本的名稱

壓縮檔內的圖片只能複製到剪貼簿，或在檔案總管中顯示壓縮檔本身。實作見「檔案操作（FileOperations、FileActions）」。

### 10. 外觀

- **字體大小**：整個介面（選單、工具列、狀態列、縮圖的名稱、對話框）的字體大小可以設定，預設依系統，關閉設定時生效。縮圖的名稱可以另外設定字體大小（見「縮圖模式」）。版面依字體大小計算，不寫死像素，字體變大時文字不會被切掉。介面使用樣式表，Qt 的 `QApplication::setFont()` 不能與樣式表一起使用（Qt 的文件），因此字體大小也寫在樣式表中
- **縮圖大小**：見「縮圖模式」
- **提示（toast）**（M9.5 驗收時負責人提出）：操作的結果與提示，例如「這是最後一個資料夾」「這個資料夾沒有圖片」「已複製…」，以及預覽模式前往其他資料夾時的名稱、「這是最後一頁」、「正在讀取…」，在內容區的右下角以 toast 顯示：蓋在縮圖或頁面上，不改變版面；預覽模式在頁面滑桿的上方，控制列隱藏、全螢幕時在視窗的右下角
  - 好幾個時疊起來，最新的在最下面；相同的訊息不重複出現，已經顯示的重新計時
  - 約 3 秒後淡出；「正在讀取…」在讀好時消失；啟動時的設定通知留到點掉為止
  - 點一下立即移除；切換位置時，上一個位置的提示消失
  - 狀態列不再顯示提示，一律顯示目前位置的內容（原本的提示蓋住項目數 5 秒，切換資料夾也不會清掉，看起來像卡住；M9.5-01）
- **尺寸的單位**：設定中的像素一律是邏輯像素，會跟著系統的顯示縮放比例放大，在縮放比例 100% 與 150% 的螢幕上看起來一樣大；圖片依實體像素產生（見「繪製最佳化」的 High DPI），在高解析度螢幕上也清楚。字體大小以點為單位
- **配色與質感**：參考 VS Code（Dark Modern 與 Light Modern 的配色）。只改配色與質感，版面不變；預設深色，也可以選淺色或跟著系統（`ui.theme`）
- **圖示**：使用 Qt 內建的圖示或自行繪製（SVG），不引入需要另外授權的圖示集；真的需要時再討論
- **做法**：所有平台使用 Qt 的 Fusion 樣式，由色票產生調色盤與樣式表；縮圖格子由 delegate 自己畫；圖示依調色盤的文字色繪製，換配色時跟著變。深淺色以 `QStyleHints::setColorScheme()` 告訴系統，Windows 的標題列跟著變。設計見 [M3.5-appearance.md](milestones/M3.5-appearance.md)

### 11. 日後可擴充的功能

以下功能其他看圖軟體有提供，但暫時不列入開發階段，記錄下來供日後評估：

| 功能 | 說明 | 參考 |
|------|------|------|
| 自動拆開跨頁圖 | 單頁顯示時，把橫向的跨頁圖拆成左右兩頁，順序依閱讀方向決定 | — |
| 自動裁切白邊 | 裁掉頁面四周的空白，放大實際內容 | YACReader |
| 放大鏡 | 在游標附近放大顯示局部 | NeeView（Loupe 模式） |
| PDF | 許多掃描書以 PDF 發布；需要另外加入 PDF 函式庫 | NeeView |
| 壓縮檔中的壓縮檔 | 目前列為不支援。VFS 可以延伸成多層的壓縮檔內路徑，但壓縮檔的讀取會變複雜 | NeeView |
| 影像調整 | 調整亮度、對比、伽瑪，改善偏黃或對比不足的舊掃描檔 | — |
| 投影片放映 | 依設定的間隔自動翻頁 | NeeView |

## 支援格式

### 圖片格式

主要格式直接以各自的解碼函式庫解碼；GIF、BMP、TIFF 交給 Qt 的 `QImageReader`。Qt 能讀哪些格式取決於安裝的 Qt 模組（TIFF 需要 Qt Image Formats 模組），打包時要確認。

| 格式 | 優先度 | 解碼 | 備註 |
|------|--------|------|------|
| JPEG | 必要 | libjpeg-turbo | 含漸進式 JPEG；縮圖可在解碼時縮小 |
| PNG | 必要 | libpng | 含透明度 |
| GIF | 必要 | Qt（`QImageReader`） | 含動畫 |
| WebP | 必要 | libwebp | 含動畫；縮圖可在解碼時縮小 |
| AVIF | 必要 | libavif + dav1d | 新格式 |
| JPEG XL | 必要 | libjxl | 新格式 |
| HEIF／HEIC | 選用 | 暫不支援 | 需要 libheif 與 HEVC 解碼器（libde265），HEVC 有專利問題 |
| TIFF | 選用 | Qt（Qt Image Formats 模組） | 含多頁 TIFF |
| BMP | 選用 | Qt（`QImageReader`） | |

- 「關於」與診斷資訊列出各解碼函式庫的版本，以及 Qt 實際可用的圖片外掛（`QImageReader::supportedImageFormats()`）。遇到不支援的格式時，錯誤訊息要說明原因（例如「此版本不支援 HEIC」），而不是籠統的「無法開啟」。
- 開啟檔案時以檔頭（magic bytes）判斷實際格式，副檔名只作參考：副檔名錯誤（例如 `.jpg` 實際是 WebP）時仍能正確開啟，並在診斷資訊中標示。列出資料夾時為了速度，先依副檔名分類。

### 壓縮檔格式

| 格式 | 副檔名 | 函式庫 | 階段 | 備註 |
|------|--------|--------|------|------|
| ZIP | `.zip`、`.cbz` | libzip | 第二階段 | 非 UTF-8 檔名的處理見「壓縮檔讀取器」 |
| ZIP（密碼保護） | `.zip`、`.cbz` | libzip | 第五階段 | |
| RAR | `.rar`、`.cbr` | libarchive | 第五階段 | 含 RAR5；不支援加密的 RAR |
| 7z | `.7z`、`.cb7` | libarchive | 第五階段 | solid 壓縮以循序解壓縮並快取 |
| TAR | `.tar`、`.cbt` | libarchive | 第五階段 | |

- 壓縮檔也以檔頭判斷實際格式：副檔名錯誤（例如 `.cbz` 實際上是 RAR，這種情形很常見）時仍能開啟，並在診斷資訊中標示。
- 目前不支援巢狀壓縮檔（壓縮檔中的壓縮檔），列為不支援的檔案；日後可擴充，見「日後可擴充的功能」。

## 技術選型

### 程式語言：C++20

**選擇理由**：
- concepts、指定初始化（designated initializers）、預設的比較運算子（`= default`）、`std::span` 等功能，讓介面更清楚、更安全
- Qt 6 支援 C++20
- 專案尚未開始實作，現在升級沒有遷移成本

**使用原則**：
- 語言功能可以自由使用
- 標準函式庫功能以三個平台都支援為準：Apple Clang 的標準函式庫對部分 C++20 功能支援較晚（例如 `std::jthread`、`std::format`），使用前要先確認；CI 會在三個平台編譯，可以及早發現
- 字串格式化使用 `QString::arg()`，不依賴 `std::format`

### GUI 框架：Qt 6（Qt Widgets）

**版本**：最低 Qt 6.8；開發與發布使用 Qt 6.12 LTS。

**選擇理由**：
- 完整跨平台（Windows、macOS、Linux），各平台的 API 一致
- model/view 架構（`QListView`、`QAbstractItemModel`）內建虛擬化，適合大量縮圖
- 內建快速鍵（`QKeySequence`、`QAction`、`QKeySequenceEdit`）、多語系（Qt Linguist）、High DPI 與深色模式支援
- QtCore 提供執行緒池、跨執行緒的 signals/slots、JSON 與 Unicode 路徑處理，可以減少第三方相依套件
- 成熟穩定，文件與社群資源豐富
- 開源授權為 LGPLv3：以動態連結使用，可搭配 GPL 或 MIT 等授權

**為什麼用 Qt Widgets 而不是 Qt Quick（QML）**：
- 主視窗、選單、設定與快速鍵對話框屬於傳統桌面介面，正是 Widgets 的強項
- 全部以 C++ 開發，不必引入 QML 與 JavaScript
- Qt Quick 的優勢在 GPU 繪製與動畫；本專案的檢視區以自訂繪製為主，之後若需要 GPU 繪製，可在 Widgets 中改用 `QRhiWidget`

### 影像解碼與縮放

#### 解碼：直接使用各格式的函式庫

| 格式 | 函式庫 |
|------|--------|
| JPEG | libjpeg-turbo（TurboJPEG API） |
| PNG | libpng |
| WebP | libwebp |
| AVIF | libavif + dav1d |
| JPEG XL | libjxl |

**選擇理由**：
- **可偵錯**：讀檔頭、解碼、套用方向與色彩、縮放等步驟都在自己的程式碼中，錯誤可以對應到確切的階段與函式庫。以 vcpkg 用 MSVC 編譯，所有函式庫都有 PDB，可以逐步追進解碼器
- **建置單純**：全部是 vcpkg 官方 port，需要的功能都有，以 MSVC 編譯是常態
- **速度**：libjpeg-turbo、libwebp 都有 SIMD 最佳化。JPEG 可在解碼時直接縮小（DCT 縮放，例如 1/2、1/4、1/8），WebP 可直接解碼成指定尺寸，產生縮圖很快
- **與 Qt 整合**：直接解碼到 `QImage` 的記憶體；執行緒全由 `QThreadPool` 管理，dav1d、libjxl 的內部執行緒數由我們設定：預覽的頁面用處理器的數量、最多 4 個，縮圖 1 個（M8）

**取捨**：
- 解碼層要自己寫，包括動畫、ICC 色彩描述檔、EXIF 方向、透明度等細節，並自行負責測試與防範惡意檔案（見「圖片載入器」與「品質保證」）
- 各函式庫改版時的 API 變動要自己跟進（libjxl 仍是 0.x 版）
- 錯誤訊息的詳細程度取決於各函式庫：libjpeg-turbo、libpng、libavif 會說明原因，libwebp 只有狀態碼，libjxl 只回報失敗

為什麼不使用 libvips，見「影像解碼不使用 libvips（v2.3）」。

#### 次要格式：Qt `QImageReader`

- GIF、BMP、TIFF 交給 Qt 解碼，GIF 動畫也由 Qt 處理
- 取代原規劃的 stb_image：Qt 已經內建，不需要額外的函式庫
- 主要格式不交給 Qt 的原因：Qt 官方版內建的 libjpeg-turbo 沒有啟用 SIMD，JPEG 解碼明顯較慢；`QImageReader` 的錯誤只有籠統的分類；AVIF、JPEG XL 也需要另外安裝外掛

#### 縮放

對應預覽與閱讀模式的內插演算法，預設為「自動」：

| 演算法 | 實作 |
|--------|------|
| 自動（預設） | 縮小時使用 Qt 的平滑縮放（面積平均），放大時使用雙三次；大小相同時不縮放 |
| 最近鄰 | 縮小：Qt（`Qt::FastTransformation`）；放大：繪製時以最近鄰放大 |
| 雙線性 | 縮小：Qt 的平滑縮放（`Qt::SmoothTransformation`，面積平均），Qt 已針對 SSE4、NEON 最佳化，縮圖也使用這個方式；放大：繪製時以雙線性放大 |
| 雙三次 | stb_image_resize2 的 Catmull-Rom（B=0、C=0.5，多數看圖、修圖軟體的「雙三次」） |
| Lanczos | stb_image_resize2 的自訂濾鏡：3 瓣（6 個取樣點，ImageMagick、Pillow、FFmpeg 的預設；stb_image_resize2 內建的是 2 瓣與 2.5 瓣） |

放大（大於 100%）時（M11 規劃時決定）：整頁放大太大（4000 × 6000 放大到 400% 要 1.5 GB），不整頁放大。最近鄰、雙線性在繪製時從原圖放大看得到的部分。雙三次、Lanczos（以及「自動」）在背景只縮放看得到的部分，加上畫面外上下左右各約四分之一個畫面，主執行緒 1:1 繪製；捲動、拖曳超出這個範圍時重新計算，算好之前那裡以雙線性繪製。頁面整頁都在畫面內時，看得到的部分就是整頁：與縮小相同，讀取時就放大好、放進頁面快取。

計算直接使用 sRGB 的數值，與 Qt 相同，不轉換成線性光。預乘 alpha 的圖片在雙三次、Lanczos 的過衝之後，修正為顏色不超過 alpha。

stb_image_resize2 是單一標頭檔，授權為 public domain 或 MIT，可以把一次縮放分給多個執行緒處理（目前這一頁最多 4 個，預載的頁面 1 個）。它在 2026 年 10 月從 stb 搬到獨立的 repo（`nothings/stb_image_resize`），vcpkg 沒有對應的 port；M11 把 2.51（2026-11-17）放進 `third_party/`，並記錄來源版本。

#### 色彩管理

- 以 Qt 的 `QColorSpace` 讀取 ICC 色彩描述檔，並轉換為 sRGB
- Qt 不支援的描述檔記錄在診斷資訊中；必要時再加入 lcms2

### 壓縮檔支援

#### ZIP：libzip

**選擇理由**：
- 專注於 ZIP 格式，效能佳
- 開啟時讀取中央目錄，可以隨機存取任一項目，適合跳頁
- 跨平台，API 簡潔
- CMake 支援良好
- 可從記憶體或自訂資料來源讀取（`zip_source`）

#### RAR、7z、TAR：libarchive

**選擇理由**：
- 一個函式庫支援 RAR（含 RAR5）、7z、TAR 等多種格式
- RAR 讀取為獨立實作，不需要 unrar 的授權
- BSD 授權

**限制**：循序讀取的 API，隨機跳頁較慢（solid 壓縮尤其明顯）；不支援加密的 RAR。處理方式見「壓縮檔讀取器」。

### 資料儲存：JSON

#### 函式庫：Qt JSON（`QJsonDocument`）

**選擇理由**：
- Qt 內建，不需額外的相依套件
- 與 `QString`、`QVariant` 整合良好

#### 用途

- 應用程式設定檔
- 書架資料
- 書籤
- 閱讀歷史

### 建置系統：CMake

**選擇理由**：
- 業界標準，跨平台
- Qt 6 官方的建置系統（`qt_add_executable`、`qt_add_resources`、`qt_add_translations`）
- 搭配 vcpkg manifest 與 `CMakePresets.json`，各平台、各 IDE 使用相同的相依套件與建置設定
- 支援多種編譯器（MSVC、GCC、Clang）

### 版本控制：Git

## 專案架構設計

### 模組劃分

```
tsuzuku/
├── .github/
│   └── workflows/
│       └── ci.yml                        # CI：三平台編譯與單元測試、模糊測試、格式檢查（手動執行）
├── src/
│   ├── main.cpp                          # 程式進入點
│   ├── core/                             # 核心模組
│   │   ├── Application.h/cpp             # 啟動流程：命令列、資料位置、設定、日誌、翻譯
│   │   ├── AppPaths.h/cpp                # 設定、資料、快取、記錄檔的位置（標準位置或可攜模式）
│   │   ├── CommandLine.h/cpp             # 命令列參數（QCommandLineParser）
│   │   ├── SingleInstance.h/cpp          # 只開一個視窗（QLocalServer／QLocalSocket；Windows 另以具名 mutex 確保只有一個）
│   │   ├── Settings.h/cpp                # 設定管理（QJsonDocument）
│   │   ├── SettingSteps.h/cpp            # 數字設定的級距（縮圖大小的十級、設定的滑桿）與上一級、下一級
│   │   ├── FileOperations.h/cpp          # 檔案操作：刪除（資源回收筒或永久刪除）、從資源回收筒還原、在檔案總管中顯示、以外部程式開啟；系統的部分以 IFileSystemShell 隔開
│   │   ├── FileTransfer.h/cpp            # 複製與移動（貼上）：計畫每個項目的去處與同名的處理，再逐一複製或移動，回報進度、可以取消
│   │   ├── FileJob.h/cpp                 # 在背景執行緒執行長時間的檔案操作（複製、移動、刪除、復原），進度送回視窗
│   │   ├── UndoHistory.h/cpp             # 可以復原的檔案操作（重新命名、移到資源回收筒、複製、移動、新增資料夾）與反向的操作
│   │   ├── ThemePreference.h             # 配色的選擇（深色、淺色、跟著系統）
│   │   ├── DisplayMode.h                 # 預覽模式的顯示方式（原始大小、符合視窗寬度、高度、符合視窗、指定比例）
│   │   ├── ReadingDirection.h            # 閱讀方向（由右至左、由左至右）
│   │   ├── PageGeometry.h/cpp            # 預覽模式的頁面大小與位置：顯示方式、縮放的級距、旋轉、捲動，以實體像素計算
│   │   ├── PagePairing.h/cpp             # 雙頁配對規則（預覽模式）
│   │   ├── ReadingLayout.h/cpp           # 閱讀模式各頁的位置：頁面寬度、間距、看得到的頁、目前的頁、尺寸改變時的錨點（M14）
│   │   ├── DoublePageAnimation.h         # 雙頁時同一組的兩個動畫怎麼播（M13）
│   │   ├── KeyboardShortcutManager.h/cpp # 快速鍵管理（QAction／QKeySequence）
│   │   ├── KeyAction.h/cpp               # 快速鍵動作與情境列舉，以及在設定檔中的名稱
│   │   └── AnimationSpeed.h              # 動畫的播放速度：選項與加快、減慢（M12）
│   ├── diagnostics/                      # 錯誤處理與診斷
│   │   ├── EnvironmentInfo.h/cpp         # Qt 與各函式庫的版本、可讀取的格式
│   │   ├── LogCategories.h/cpp           # 日誌分類（tsuzuku.app、tsuzuku.vfs 等）
│   │   ├── LogLevel.h                    # 日誌等級
│   │   ├── Logger.h/cpp                  # 日誌（QLoggingCategory、記錄檔輪替）
│   │   ├── LoadError.h/cpp               # 讀取失敗的錯誤資訊（階段、原因的分類、函式庫的訊息）
│   │   ├── ErrorCenter.h/cpp             # 收集錯誤，提供給錯誤清單
│   │   ├── LibraryVersions.h/cpp         # 各圖片與壓縮檔函式庫的版本
│   │   ├── PerfTimer.h/cpp               # 讀取、解碼、縮放的耗時統計
│   │   └── CrashHandler.h/cpp            # 當機傾印（Windows minidump）
│   ├── vfs/                              # 虛擬檔案系統（統一的路徑與導覽）
│   │   ├── VfsPath.h/cpp                 # 虛擬路徑（實體路徑 + 壓縮檔內路徑）
│   │   ├── VfsNode.h/cpp                 # 項目資訊（名稱、類型、大小、修改時間）、排序
│   │   ├── VfsError.h/cpp                # 列出或讀取失敗的原因
│   │   ├── IVfsBackend.h                 # 後端介面（列出、讀取）
│   │   ├── FileSystemBackend.h/cpp       # 檔案系統後端
│   │   ├── ArchiveBackend.h/cpp          # 壓縮檔後端（管理已開啟的壓縮檔與索引）
│   │   ├── Vfs.h/cpp                     # 對外介面：列出、讀取、上一層與同層計算、封面
│   │   └── ContentNavigator.h/cpp        # 目前位置、瀏覽記錄、導覽操作
│   ├── archive/                          # 壓縮檔模組
│   │   ├── ArchiveReader.h               # 壓縮檔讀取介面
│   │   ├── ZipReader.h/cpp               # ZIP（libzip）
│   │   ├── LibarchiveReader.h/cpp        # RAR、7z、TAR（libarchive）
│   │   ├── FilenameDecoder.h/cpp         # 壓縮檔內檔名的編碼判斷與轉換
│   │   ├── SharedFile.h/cpp              # 開啟壓縮檔時不妨礙改名與刪除（Windows 的 FILE_SHARE_DELETE）
│   │   └── ArchiveFactory.h/cpp          # 依檔頭建立對應的讀取器
│   ├── image/                            # 影像模組
│   │   ├── ImageLoader.h/cpp             # 圖片載入器：讀取、判斷格式、像素上限、解碼、轉 sRGB、轉正、錯誤回報
│   │   ├── FormatSniffer.h/cpp           # 以檔頭判斷實際格式
│   │   ├── ImageDecoder.h                # 解碼器介面與解碼結果
│   │   ├── Decoders.h/cpp                # 依格式找解碼器；HEIC 回報不支援
│   │   ├── decoders/                     # 各格式的解碼器
│   │   │   ├── JpegDecoder.h/cpp         # libjpeg-turbo（TurboJPEG）
│   │   │   ├── PngDecoder.h/cpp          # libpng
│   │   │   ├── WebpDecoder.h/cpp         # libwebp（含動畫）
│   │   │   ├── AvifDecoder.h/cpp         # libavif + dav1d（含影像序列）
│   │   │   ├── JpegXlDecoder.h/cpp       # libjxl（含動畫）
│   │   │   ├── QtDecoder.h/cpp           # QImageReader（GIF、BMP、TIFF；GIF 的動畫）
│   │   │   └── FileStructure.h/cpp       # Qt 不回報的事：GIF、BMP 是否被截斷，TIFF 的頁數；GIF 完整的影格、每一格的時間與循環次數
│   │   ├── Orientation.h/cpp             # EXIF 方向的解析與套用
│   │   ├── ColorManagement.h/cpp         # ICC 色彩描述檔轉 sRGB（QColorSpace）
│   │   ├── Resampler.h/cpp               # 縮放：Qt 的最近鄰與平滑縮放、stb_image_resize2 的雙三次與 Lanczos（可以只縮放一部分、分給多個執行緒）
│   │   ├── StbImageResize.cpp            # stb_image_resize2 的實作（只在這裡編譯一次）
│   │   ├── ImageCache.h/cpp              # 圖片快取
│   │   ├── ThumbnailService.h/cpp        # 縮圖：排程、記憶體中的快取、資料夾封面、錯誤清單的背景檢查
│   │   ├── PageLoader.h/cpp              # 預覽模式的頁面：在背景讀取、解碼並以內插演算法縮放到畫面上的大小（放大超過畫面時只縮放看得到的部分）；雙頁時一組的兩頁各有自己的位置（M13）
│   │   ├── PageSizeScanner.h/cpp         # 雙頁：在背景讀一本書所有頁面的檔頭（轉正後的尺寸、是否為動畫），分批送回配對（M13）
│   │   ├── AnimationDecoder.h/cpp        # 動畫的影格：逐格解碼（每一格都能單獨解碼時也可以單獨解某一格），與第一格一樣轉 sRGB、轉正（M12）
│   │   ├── AnimationFrames.h             # 動畫影格的目標大小、準備好的影格、留在頁面快取的影格（M12）
│   │   └── AnimationPlayer.h/cpp         # 動畫的播放：在背景逐格解碼並縮放（能單獨解碼的同時解幾格）、緩衝、依顯示時間換格、播放速度（M12）
│   ├── library/                          # 書架、書籤與閱讀歷史
│   │   ├── Library.h/cpp                 # 書架（收藏清單）
│   │   ├── Manga.h/cpp                   # 書架中的漫畫項目
│   │   ├── BookmarkStore.h/cpp           # 書籤（手動標記的頁面）
│   │   ├── ReadingHistory.h/cpp          # 閱讀歷史（最近 10 本與上次看的頁面，自動記錄）
│   │   └── LibraryScanner.h/cpp          # 資料夾掃描
│   ├── ui/                               # 使用者介面（Qt Widgets）
│   │   ├── MainWindow.h/cpp              # 主視窗（QMainWindow + QStackedWidget，處理拖放；預覽模式的頁面滑桿、狀態列、控制列的隱藏、全螢幕）
│   │   ├── AboutDialog.h/cpp             # 「關於」對話框（版本、環境資訊、資料位置）
│   │   ├── Appearance.h/cpp              # 套用字體大小與外觀（Fusion 樣式、調色盤、樣式表、深淺色）
│   │   ├── Icons.h/cpp                   # 介面的圖示：依配色著色的 SVG（QIconEngine）
│   │   ├── Screenshot.h/cpp              # 把視窗存成 PNG（--screenshot，供 AI 檢查畫面）
│   │   ├── Theme.h/cpp                   # 色票（VS Code 的 Dark Modern、Light Modern）、調色盤與樣式表
│   │   ├── ErrorText.h/cpp               # 讀取失敗的原因（翻譯過的文字）：縮圖的提示、錯誤佔位畫面與錯誤清單共用
│   │   ├── InterpolationText.h/cpp       # 內插演算法的名稱與速度、品質的標註：選單、設定與提示共用
│   │   ├── AnimationText.h               # 播放速度的文字（例如 1.5×）：選單、設定、提示與狀態列共用（M12）
│   │   ├── PreviewPanel.h/cpp            # 預覽模式面板：繪製、翻頁、平移與縮放、滑鼠與快速鍵、錯誤佔位畫面；提示的內容（由主視窗以 toast 顯示）
│   │   ├── ToastStack.h/cpp              # 右下角的提示（toast）：疊起來、相同的不重複、點一下移除
│   │   ├── BufferingIndicator.h/cpp      # 動畫緩衝時，檢視區左下角的載入中圖樣（M12）
│   │   ├── PageSlider.h/cpp              # 預覽模式的頁面滑桿（點一下跳到那裡、拖曳或以鍵盤操作時只更新頁碼）
│   │   ├── PageSliderPreview.h/cpp       # 跳頁時的縮圖（拖曳或以鍵盤操作頁面滑桿；向 ThumbnailService 要）
│   │   ├── ElidedLabel.h/cpp             # 太長時在中間以「…」省略的標籤（狀態列的檔名）
│   │   ├── ThumbnailPanel.h/cpp          # 縮圖模式面板（QListView）
│   │   ├── ThumbnailModel.h/cpp          # 縮圖資料模型（QAbstractListModel）
│   │   ├── ThumbnailDelegate.h/cpp       # 縮圖格子繪製（QStyledItemDelegate）
│   │   ├── FileActions.h/cpp             # 檔案操作的動作、確認與結果（選單、右鍵選單、快速鍵共用）；對話框與剪貼簿以 IFileActionsUi 隔開
│   │   ├── FileClipboard.h/cpp           # 剪貼簿中的檔案清單（與檔案總管互通的複製與剪下）；系統的剪貼簿以 IFileClipboard 隔開
│   │   ├── FileProgressDialog.h/cpp      # 檔案操作的進度對話框（超過 0.5 秒才出現，可以取消）
│   │   ├── ReadingPanel.h/cpp            # 閱讀模式面板
│   │   ├── LibraryPanel.h/cpp            # 書架面板
│   │   ├── SettingsDialog.h/cpp          # 設定對話框（頁簽：通用、縮圖、預覽、動畫、閱讀、檔案操作、快速鍵、進階）
│   │   ├── ShortcutsPage.h/cpp           # 設定對話框的快速鍵頁簽
│   │   ├── ImageInfoDialog.h/cpp         # 圖片資訊（不擋住主視窗的對話框，跟著目前的圖片）
│   │   ├── ErrorListDialog.h/cpp         # 錯誤清單（不擋住主視窗的對話框，跟著目前的位置）
│   │   └── DebugOverlay.h/cpp            # 除錯覆蓋層
│   └── utils/                            # 工具類別
│       ├── NaturalSort.h/cpp             # 自然排序（數字依數值，其他文字以 QCollator）
│       ├── Paths.h                       # 路徑的比較（Windows 不分大小寫）、項目是否存在（含指向不存在的連結）
│       └── TaskScheduler.h/cpp           # 背景工作排程（讀取與解碼兩組 QThreadPool：優先順序、取消）
├── resources/                            # 資源檔
│   ├── icons/                            # 介面的圖示（自行繪製的 SVG）
│   ├── translations/                     # 翻譯檔（Qt Linguist .ts，例如 tsuzuku_zh_TW.ts）
│   └── fonts/                            # 字型
├── tests/                                # 單元測試（Qt Test），子資料夾與 src/ 相同
│   ├── CMakeLists.txt                    # tsuzuku_add_test()：每個測試一個執行檔
│   ├── core/                             # 例如 test_Settings.cpp、test_PagePairing.cpp；FakeShell.h 為假的系統操作（資源回收筒、檔案總管、啟動程式）；FakeJobControl.h 記錄進度、可以取消
│   ├── diagnostics/                      # 例如 test_Logger.cpp；test_CrashHandler.cpp 以子程序執行自己，當機後檢查傾印檔
│   ├── library/                          # 例如 test_ReadingHistory.cpp
│   ├── vfs/                              # 例如 test_ContentNavigator.cpp；FakeBackend.h 為記憶體中的假後端
│   ├── utils/                            # 例如 test_NaturalSort.cpp
│   ├── image/                            # 例如 test_JpegDecoder.cpp、test_ImageLoader.cpp；DecoderTestSupport.h 比對測試圖片集
│   ├── archive/                          # 例如 test_ZipReader.cpp、test_FilenameDecoder.cpp；ZipWriter.h 在記憶體中寫出測試用的 ZIP
│   ├── ui/                               # 例如 test_MainWindow.cpp；FakeClipboard.h 為記憶體中的剪貼簿
│   ├── resources/                        # test_Translations.cpp：翻譯檔沒有漏翻
│   ├── tools/                            # test_DecodeCheck.cpp
│   └── images/                           # 測試圖片集（各格式、特殊情況與損毀檔案，含參考圖與 manifest.json）
├── tools/                                # 工具（CMake 選項 TSUZUKU_BUILD_TOOLS）
│   ├── decode-check/                     # 解碼檢查工具 tsuzuku-decode-check
│   └── make-test-images/                 # 產生測試圖片集（開發用）；驗收與量測用的動畫（M12）；雙頁的驗收頁面（M13）
├── fuzz/                                 # 模糊測試（libFuzzer：格式判斷、EXIF 與檔案結構、各解碼器；之後加上壓縮檔讀取）
├── third_party/                          # 直接放進專案的函式庫：stb_image_resize2（標頭檔、授權與來源說明，M11）
├── docs/                                 # 文件
│   ├── project_plan.md                   # 本文件
│   ├── development_process.md            # 開發流程（AI 撰寫、負責人驗收）
│   ├── roadmap.md                        # 驗收節點與進度
│   ├── milestones/                       # 各驗收節點的計畫、工作紀錄與驗收紀錄
│   ├── BUILD.md                          # 建置說明
│   └── ARCHITECTURE.md                   # 架構文件
├── cmake/                                # CMake 函式
│   ├── CompilerWarnings.cmake            # 編譯器警告，一律視為錯誤
│   └── RuntimeDlls.cmake                 # 把 vcpkg 的 DLL 複製到執行檔的資料夾（每個資料夾一次）
├── scripts/                              # 開發用的腳本
│   ├── build.cmd                         # 在任何命令列建置、測試、格式化、clang-cl 檢查（Windows）
│   ├── clang-check.ps1                   # CI 之前以 clang-cl 檢查全部原始碼（build.cmd clang-check）
│   └── make-test-folders.ps1             # 產生驗收用的測試資料夾（M3、M5、M7）
├── .clang-format                         # 程式碼格式
├── CLAUDE.md                             # AI 每次對話自動讀取的開發規則與指令
├── CMakeLists.txt                        # 主要 CMake 設定
├── CMakePresets.json                     # 建置設定（產生器、建置資料夾、vcpkg toolchain、CI 用的設定）
├── vcpkg.json                            # 相依套件清單（vcpkg manifest）
├── vcpkg-ports/                          # vcpkg overlay port
│   ├── dav1d/                            # 暫時套用上游修正（MSVC 19.52），vcpkg 更新後移除
│   └── libzip/                           # 更新到 1.12.1 並限制 LZMA 的視窗（M9），vcpkg 更新後改以其他方式設定上限
├── vcpkg-triplets/                       # CI 用的 vcpkg triplet：相依套件只編譯 Release 版
├── README.md                             # 專案說明
├── .gitignore
└── LICENSE
```

## 核心功能模組設計

### 1. 虛擬檔案系統（VFS）與導覽

**設計目標**：
- 以統一的虛擬路徑表示位置，資料夾與壓縮檔一視同仁
- 導覽（進入、上一層、同層切換）可以跨越資料夾與壓縮檔的邊界，例如從一個壓縮檔直接翻到同資料夾的下一個壓縮檔（下一卷）
- 列出與讀取都可在背景執行緒進行
- 後端可以替換，方便以假後端進行單元測試

**設計概念**：
- 位置以「實體路徑 + 壓縮檔內路徑」表示。例如 `D:/漫畫/作品A/第01卷.zip` 裡的 `第1話/001.jpg`：實體路徑是壓縮檔本身，壓縮檔內路徑是 `第1話/001.jpg`。
- 壓縮檔在導覽上等同資料夾：可以進入、列出內容、回到上一層；壓縮檔根目錄的上一層，就是它所在的資料夾。壓縮檔內的結構（例如只有一個外層資料夾、只有章節的資料夾）不另外處理，與硬碟上相同結構的資料夾一樣，翻頁也沿用相同的規則（M9 負責人決定）。
- 同層切換以「上一層的內容」計算：取上一層中所有資料夾與壓縮檔，依目前的排序方式（預設為名稱的自然排序）找出目前位置的下一個或上一個。因此無論目前在資料夾還是壓縮檔內，「下一卷」都能正確運作。
- 原規劃的 `IContentProvider` 精簡為無狀態的 `IVfsBackend`，只負責列出與讀取；導覽狀態集中在 `ContentNavigator`。

**導覽範例**：

```
D:/漫畫/作品A/
├── 第01卷.zip
│   ├── 001.jpg
│   ├── …
│   └── 180.jpg
├── 第02卷.zip
└── 第03卷/
```

| 目前位置 | 操作 | 結果 |
|----------|------|------|
| `第01卷.zip` 的最後一頁 | 下一頁 | `第02卷.zip` 的第一頁 |
| `第02卷.zip` 的第一頁 | 上一頁 | `第01卷.zip` 的第一頁 |
| `第01卷.zip` | 上一層 | `D:/漫畫/作品A/`，並選取 `第01卷.zip` |
| `第02卷.zip` | 下一個資料夾 | `第03卷/` |

翻過最後一頁、第一頁的結果依「翻過最後一頁時」的設定，表中是預設值（前往下一個資料夾）。前往的資料夾沒有圖片時（例如只有說明檔），預覽模式回到縮圖模式顯示它（M9.5）。

#### 1.1 核心型別

```cpp
// 虛擬路徑：實體路徑 + 壓縮檔內路徑，都以 '/' 分隔；host 是乾淨的絕對路徑
struct VfsPath {
    QString host;   // 檔案系統上的實體路徑（資料夾、檔案或壓縮檔）
    QString inner;  // 壓縮檔內的路徑；不在壓縮檔內時為空字串

    QString ToDisplayString() const;           // 依平台的寫法，例如 D:\漫畫\作品A\第01卷.zip\第1話\001.jpg
    QString GetName() const;                   // 最後一段：檔名或資料夾名稱
    std::optional<VfsPath> GetParent() const;  // 上一層；壓縮檔（根目錄）的上一層是它所在的資料夾
    friend bool operator==(const VfsPath&, const VfsPath&) = default;
};

// 是否為同一個位置：Windows 上 host 不分大小寫（使用者輸入的路徑可能與列出的大小寫不同）
bool IsSameLocation(const VfsPath& a, const VfsPath& b);

enum class NodeKind { Folder, Archive, Image, Other };
NodeKind KindFromFileName(QStringView name);  // 依副檔名判斷，列出時使用（快速）

// 項目資訊（值型別，可在執行緒間自由複製）
struct VfsNode {
    VfsPath path;
    QString name;        // 顯示名稱（壓縮檔內的檔名已解碼，見「壓縮檔讀取器」）
    NodeKind kind;
    qint64 size = 0;
    QDateTime modified;  // UTC
    // 壓縮檔內無法完整解碼的檔名：原始位元組與解碼用的編碼（例如 "Shift-JIS"），
    // 縮圖的提示以十六進位列出；解不出來的位元組在 name 中是「�」（M9）
    QByteArray undecoded_name;
    QString name_encoding;
};

// 列出或讀取失敗的原因；畫面上依 kind 顯示翻譯過的文字，detail（系統或函式庫的訊息）
// 附在下一行，也寫入記錄檔
struct VfsError {
    enum class Kind {
        NotFound, AccessDenied, NotAFolder, NotAFile,
        TooLarge,           // 檔案超過讀取的上限
        Unsupported,        // 這個版本不支援的壓縮檔格式（RAR、7z、TAR 到 M17）；detail 是格式的名稱
        Corrupt,            // 壓縮檔損毀，或根本不是壓縮檔（M9）
        DataCorrupt,        // 壓縮檔中項目的資料損毀：CRC 錯誤、無法解壓縮、比宣告的長或短（M9）
        Encrypted,          // 加密的項目，密碼在 M17；detail 是加密的方式（M9）
        UnsupportedMethod,  // 不支援的壓縮方式；detail 例如 "Deflate64 (method 9)"（M9）
        Other,
    };
    Kind kind;
    VfsPath path;
    QString detail;
};

// 排序方式（設定 viewer.sort）；資料夾與壓縮檔一律排在其他檔案之前
enum class SortKey { Name, Modified, Size };  // Name 為自然排序

struct SortOptions {
    SortKey key = SortKey::Name;
    bool descending = false;
};

// 資料夾與壓縮檔一組在前，其他檔案在後，各組依 key 排序，相同時依名稱；反向只反轉組內的順序
void SortNodes(QList<VfsNode>& nodes, const SortOptions& options);
```

- 程式內部一律使用結構化的 `VfsPath`；書籤與閱讀歷史也分開儲存 `host` 與 `inner` 兩個欄位，避免解析字串時的歧義
- 從字串（命令列參數、拖放）取得路徑時，由 `Vfs::Parse()` 轉成乾淨的絕對路徑；第二階段加入壓縮檔後，再從左到右探測檔案系統，找出壓縮檔的邊界
- 列出資料夾時依副檔名判斷 `NodeKind`（快速）；實際開啟時再以檔頭確認格式
- 自然排序（`utils/NaturalSort`）：名稱中的數字依數值比較（含全形數字，開頭的 0 不影響），其他文字依系統語言、不分大小寫；仍然相同時以字碼決定，排序結果固定。數字部分自己比較，不用 `QCollator` 的數字模式，各平台的結果才會一致

#### 1.2 後端與 Vfs

```cpp
// 列出的結果：項目（未排序），或失敗的原因
struct VfsListing {
    QList<VfsNode> nodes;
    std::optional<VfsError> error;  // 失敗時 nodes 是空的
};

// 後端：負責某一類容器（檔案系統的資料夾、壓縮檔）的列出與讀取；沒有導覽狀態
class IVfsBackend {
public:
    virtual ~IVfsBackend() = default;

    virtual VfsListing List(const VfsPath& container) = 0;  // 可能耗時，在背景執行緒呼叫
    // 讀取整個檔案；超過 max_size 位元組時不讀取，回報 TooLarge。讀取失敗的 LoadError 帶著 VfsError
    virtual VfsData Read(const VfsPath& path, qint64 max_size) = 0;
    // 只讀檔案的開頭 size 位元組（檔頭）：資料夾直接讀，壓縮檔只解壓縮項目的開頭（M13）
    virtual VfsData ReadHead(const VfsPath& path, qint64 size) = 0;
};

// 對外介面：依路徑分派給對應的後端，並提供導覽計算；沒有狀態，可從任何執行緒呼叫
class Vfs {
public:
    Vfs(IVfsBackend& file_system, IVfsBackend& archives);  // 檔案系統與壓縮檔的後端

    // 列出容器內的項目：資料夾與壓縮檔在前，其他在後，各自依 sort 排序
    VfsListing List(const VfsPath& container, const SortOptions& sort = {});

    // 由字串解析（命令列參數、拖放、file:// URL）
    std::optional<VfsPath> Parse(const QString& text) const;

    // 導覽計算（不改變狀態）
    std::optional<VfsPath> Parent(const VfsPath& location) const;  // 見 VfsPath::GetParent()
    // 同層的下一個、上一個資料夾或壓縮檔，順序與 List() 相同
    std::optional<VfsPath> NextSibling(const VfsPath& location, const SortOptions& sort = {});
    std::optional<VfsPath> PreviousSibling(const VfsPath& location, const SortOptions& sort = {});
    // 封面：依名稱的自然排序取第一張圖片（不受排序方式影響）；資料夾中沒有圖片時，
    // 往第一個子資料夾或壓縮檔找，最多兩層（壓縮檔算一層）；壓縮檔的封面規則相同（M9）。
    // folder 本身無法列出時（例如損毀的壓縮檔），*error 說明原因
    std::optional<VfsPath> FindCover(const VfsPath& folder, std::optional<VfsError>* error = nullptr);
};
```

- **FileSystemBackend**：以 Qt 6.8 起提供的 `QDirListing` 列出，比 `QDirIterator` 快；Windows 上大小、修改時間與隱藏屬性直接來自系統的列舉結果。`QDirListing` 與 `QDirIterator` 都不回報錯誤，無法存取的資料夾看起來和空的一樣，所以結果是空的時，再以 `std::filesystem` 確認是真的空，還是找不到、不是資料夾或拒絕存取。不顯示隱藏檔與系統檔（`Thumbs.db`、`desktop.ini`、`.DS_Store`）。讀取以 `QFile`
- **ArchiveBackend**：透過 `ArchiveReader`（見「壓縮檔讀取器」）存取壓縮檔，把壓縮檔內的路徑整理成資料夾結構，讓壓縮檔內的子資料夾也能導覽：目錄中沒有列出的資料夾依檔案的路徑補上；路徑整理成乾淨的相對路徑（`\` 改為 `/`，去掉開頭的 `/`、磁碟代號、`.` 與 `..`）；略過 `__MACOSX/` 與 `Thumbs.db` 等系統檔；巢狀壓縮檔列為其他檔案；同一個路徑出現兩次時都保留，後面的名稱加上「 (2)」（M9）
- **快取**：`Vfs` 快取最近列出的資料夾清單（同層計算會重複用到上一層的清單）；`ArchiveBackend` 保留最近使用的已開啟壓縮檔與其索引（LRU，最多 8 個），在縮圖模式捲動大量壓縮檔時避免重複開啟；壓縮檔的大小或修改時間改變時重新開啟，閒置約 10 秒就關閉（例如要退出隨身碟時不會被擋住）；開著的壓縮檔也能刪除、移動、重新命名（見「ZipReader」）
- **執行緒安全**：`Vfs` 可從背景執行緒呼叫；加入快取後，內部快取以互斥鎖保護
- **測試**：以記憶體中的假後端（`tests/vfs/FakeBackend.h`）測試導覽，可以讓某個資料夾的列出暫停，測試連續切換

#### 1.3 ContentNavigator（導覽控制器）

```cpp
// 目前位置、瀏覽記錄與導覽操作；列出內容在背景執行緒進行
class ContentNavigator : public QObject {
    Q_OBJECT
public:
    explicit ContentNavigator(Vfs& vfs, QObject* parent = nullptr);

    // 前往資料夾或壓縮檔；select：列出後要選取的項目（例如命令列指定的圖片）
    void Navigate(const VfsPath& location, const std::optional<VfsPath>& select = std::nullopt);
    VfsPath GetLocation() const;
    QList<VfsNode> GetItems() const;           // 目前位置的所有項目（已排序）
    QList<VfsNode> GetImages() const;          // 只取圖片
    std::optional<VfsError> GetError() const;  // 列出失敗的原因
    bool IsListing() const;
    // ItemsReady 時要選取的項目：回到上一層或上一頁時，是剛才所在的資料夾
    std::optional<VfsPath> GetSelection() const;

    void SetSortOptions(const SortOptions& sort, const std::optional<VfsPath>& select = std::nullopt);
    void Refresh(const std::optional<VfsPath>& select = std::nullopt);  // 舊的項目保留到新的送達
    void Clear();                                // 回到沒有位置的狀態

    bool CanGoUp() const;
    bool GoUp();                                 // 上一層，選取剛才所在的資料夾
    // 同一層的下一個、上一個資料夾或壓縮檔（例如下一卷），包括沒有圖片的；在背景找，
    // 兩端時發出 FolderNotFound（M9.5）
    bool GoToNextSibling();
    bool GoToPreviousSibling();

    // 瀏覽記錄
    bool CanGoBack() const;
    bool CanGoForward() const;
    bool GoBack();
    bool GoForward();

signals:
    void LocationChanged(const VfsPath& location);  // 位置改變（內容可能還在列出中）
    void ItemsReady();                              // 列出完成或重新排序；失敗時見 GetError()
};
```

- 列出在自己的執行緒池中進行，網路磁碟機很慢時也不會擋住下一個資料夾；連續切換位置時，只採用最後一次的結果；解構時等背景工作結束
- 前往同一層的下一個、上一個資料夾或壓縮檔也在背景找（要列出上一層）：找的期間不重複找，找到後才前往，兩端時發出訊號（M9，M7-R5）。不論有沒有圖片都停，縮圖模式與預覽模式相同（M9.5；原本預覽模式只停在有圖片的，要開啟壓縮檔看有沒有圖片）
- 起始位置（`SetHome`、`GoHome`）目前沒有用到，需要時再加

書籤不由 `ContentNavigator` 管理，見「書架、書籤與閱讀歷史的實作」。

#### 1.4 UI 整合

三種顯示模式（預覽、縮圖、閱讀）都透過 `ContentNavigator` 存取內容：

```cpp
// PreviewPanel 範例：看完最後一張時，直接前往下一個資料夾或壓縮檔
class PreviewPanel : public QAbstractScrollArea {
    Q_OBJECT
public:
    PreviewPanel(ContentNavigator* navigator, ImageLoader* loader, QWidget* parent = nullptr)
        : QAbstractScrollArea(parent), navigator_(navigator), image_loader_(loader) {
        connect(navigator_, &ContentNavigator::ItemsReady, this, &PreviewPanel::OnItemsReady);
    }

    void NextImage() {
        if (current_index_ + 1 < images_.size()) {
            ShowImage(current_index_ + 1);
        } else {
            navigator_->GoToNextSibling();  // 例如從第01卷.zip 到第02卷.zip，列出後顯示第一張
        }
    }

    void PreviousImage() {
        if (current_index_ > 0) {
            ShowImage(current_index_ - 1);
        } else {
            navigator_->GoToPreviousSibling();  // 上一個資料夾也從第一張開始（M7-03）
        }
    }

private:
    void OnItemsReady() {
        images_ = navigator_->GetImages();
        if (images_.isEmpty()) {
            return;
        }
        // 從第一頁開始；由閱讀歷史跳往時，直接指定上次看的那一頁（見「書架、書籤與閱讀歷史的實作」）
        ShowImage(0);
    }

    void ShowImage(qsizetype index) {
        current_index_ = index;
        // 由 ImageLoader 在背景執行緒載入，完成後以 signal 通知面板重繪
        image_loader_->Request(images_[index].path, LoadPriority::Current);
    }

    ContentNavigator* navigator_;  // 由 MainWindow 持有
    ImageLoader* image_loader_;
    QList<VfsNode> images_;
    qsizetype current_index_ = 0;
};
```

#### 1.5 優勢

- **導覽一致**：資料夾與壓縮檔使用相同的操作，跨越邊界也不需要特別處理
- **解耦**：UI 只認得 `VfsPath` 與 `VfsNode`，不需要知道資料從哪裡來
- **可測試**：以記憶體中的假後端（FakeBackend）測試各種導覽情境，不需要準備真的檔案
- **可擴充**：新增壓縮格式只需新增一個 `ArchiveReader` 實作

### 2. 圖片快取（ImageCache）

**設計目標**：
- 預載前後頁，達到即時翻頁
- LRU（最近最少使用）快取策略
- 快取大小可設定（`cache.memory_limit_mb`，介面上稱為「頁面快取的記憶體」，預設 256MB）
- 只有記憶體快取；縮圖的磁碟快取延後到 M9 之後評估（M8 決定）

**主要特性**（M8 定案，細節見 [M8-cache-and-timing.md](milestones/M8-cache-and-timing.md)）：
```cpp
class ImageCache {
    // 以路徑、檔案大小與修改時間為鍵（檔案改變後重新讀取）
    // 只快取依目前顯示尺寸縮放後的 QImage，可直接繪製；以原始大小顯示、或原圖小於畫面時，就是原圖
    //   目前這一頁的原圖另外保留，需要時才讀取（放大到 100% 以上、旋轉、改變視窗大小），換頁時釋放
    //   原本的設計是每一頁另外快取原圖；M8 改為只快取畫面上的大小，記憶體少很多，很大的圖片也能預載
    // 以 QImage::sizeInBytes() 計算實際用量，超出上限時清除最久未使用的項目；預載範圍內的頁面保留
    // 切換到其他資料夾時釋放原本資料夾的頁面；重新整理（F5）時全部釋放
    // 只在主執行緒使用（背景工作把結果交回主執行緒），不需要鎖
};
```
- 動畫的影格（M12，負責人決定）：也放在頁面快取中，與頁面共用上限。全部的影格放得下（上限扣掉目前這一頁與預載的頁面之後）時全部保留，翻走後留在快取，翻回來大小相同時不必再解碼；放不下時邊播邊解碼，只保留接下來約 2 秒的影格。超過上限時先擠掉其他動畫的影格（保留第一格），再擠掉最久沒看的頁面；目前這一頁與預載的頁面不擠掉
- 預載：目前這一頁顯示之後，依序預載下 1、上 1、下 2、下 3、上 2、上 3 頁（`cache.preload_pages`，預設前後各 3 頁，0 為不預載）；優先順序為目前這一頁 > 預載 > 縮圖；不跨資料夾預載

**效能最佳化**：
- `QImage` 採隱式共享（implicit sharing），在執行緒間傳遞不需要複製像素資料
- 非同步載入，避免阻塞 UI
- JPEG、WebP 在解碼時直接縮小，降低縮圖與縮小顯示的記憶體用量
- 支援大圖漸進式載入

### 3. 圖片載入器（ImageLoader）

**功能**：
- 透過 `Vfs` 讀取：檔案系統與壓縮檔內的圖片走相同的流程
- 多執行緒非同步載入，完成後以 signal 通知 UI 執行緒
- 進度回報
- 錯誤處理與重試；失敗時產生 `LoadError`（見「錯誤處理與診斷」）

**解碼流程**：
1. 以 `Vfs::Read()` 把檔案內容讀進記憶體（超過 1 GB 的檔案不讀，回報「檔案太大」）
2. 以檔頭判斷實際格式（`FormatSniffer`；副檔名只作參考，兩者不一致時加上警告）；空檔案回報「損毀」，HEIC 回報「此版本不支援」
3. 依格式選擇解碼器（`FindDecoder()`），先讀取檔頭資訊（尺寸、方向、影格數），並檢查像素上限（`performance.max_image_megapixels`）
4. 解碼成 `QImage`。產生縮圖（`LoadOptions::fit_within`）時，JPEG、WebP 直接在解碼時縮小：JPEG 從 libjpeg-turbo 的 n/8 比例中選最小、但仍涵蓋縮圖尺寸的（無損 JPEG 不能縮小），WebP 直接輸出縮圖的尺寸；縮圖的大小依檔案中的方向轉成儲存時的方向再交給解碼器
5. 色彩管理（ICC 色彩描述檔或 AVIF 的 CICP 轉 sRGB）與套用方向（EXIF 方向、AVIF 的旋轉與鏡像），由 `ImageLoader` 統一處理；libjxl 與 Qt（TIFF）自己轉正，有損的 JPEG XL 由 libjxl 直接輸出 sRGB
6. 縮放：縮圖以 Qt 的平滑縮放縮到剛好放進格子（`FitWithin()`：保持比例、不放大，圖片與格子一起轉向時結果也剛好轉向），尺寸只由原圖決定，各格式一致。縮圖在第 5 步之前先縮小，色彩管理與轉正只處理縮圖大小的像素；CMYK 例外（Qt 縮放時會不經描述檔轉成 RGB），在第 5 步之後才縮小。預覽與閱讀模式的縮放（`Resampler`）在 M7、M11 加入

一律從記憶體解碼，解碼器不需要處理檔案路徑，也就沒有非 ASCII 路徑的問題。任何一步失敗時，`LoadError` 都會記錄對應的階段、原因的分類、依檔頭判斷的格式、解碼器與函式庫的錯誤訊息，並寫入記錄檔。`ImageLoader::Load()` 是同步的，不保留狀態，可以在多個執行緒同時呼叫；也可以分成 `Read()` 與 `Decode()`，讓讀取與解碼在不同的執行緒進行（縮圖如此）。非同步、優先順序與取消由 `TaskScheduler` 處理（見「多執行緒載入」）。

**解碼器介面**（M4 實作；動畫的其餘影格由 M12 的 `AnimationDecoder` 逐格解碼，每一格都能單獨解碼的 WebP 也可以單獨解某一格）：
```cpp
// 只讀檔頭就能取得的資訊（像素上限、頁面尺寸與雙頁配對使用）
struct ImageInfo {
    QSize size;                                     // 檔案中的尺寸，套用方向前
    Orientation orientation = Orientation::Normal;  // 檔案中的方向
    int frame_count = 1;                            // 動畫的影格數
    bool animated = false;                          // 檔頭寫明是動畫（WebP、JPEG XL、AVIF），或已讀到第二格（GIF）；雙頁「單獨顯示」動畫時配對用（M13）
};

struct DecodeOptions {
    qint64 max_pixels = 0;            // 寬 × 高超過時拒絕，在配置記憶體之前
    std::optional<QSize> target_size; // 縮圖要放進的大小（儲存時的方向）：JPEG、WebP 可以解成
                                      // 較小的圖，但不小於 FitWithin() 的尺寸；像素上限仍依原圖
};

// 解碼器的結果：還沒轉正、還沒轉換色彩，交給 ImageLoader 統一處理
struct DecodedImage {
    QImage image;                    // 每個色版 8 位元：RGB32、ARGB32 預乘；CMYK 的 JPEG 為 CMYK8888
    Orientation orientation;         // 還要套用的方向
    QByteArray icc_profile;          // 還要套用的 ICC 色彩描述檔
    QColorSpace declared_color_space;// 格式宣告的色彩空間（AVIF 的 CICP、Qt 讀到的 TIFF 描述檔）
    bool srgb = false;               // 解碼器已輸出 sRGB（libjxl），不再轉換
    int bit_depth = 8;               // 檔案中每個色版的位元數
    int frame_count = 1;             // 動畫的影格數；這裡只解第一格（M12 起其餘由 AnimationDecoder 解碼）
    int plays = 0;                   // 動畫依檔案播放幾次，0 為一直循環（圖片資訊，M12）
    QList<int> delays_ms;            // 動畫每一格的顯示時間（圖片資訊，M12）
    QStringList warnings;            // 例如被截斷的檔案只解出部分內容
};

// 解碼器不保留狀態，同一個解碼器可以在多個執行緒同時使用
class ImageDecoder {
public:
    virtual ~ImageDecoder() = default;
    virtual QString GetName() const = 0;  // 例如 "libjpeg-turbo 3.2.1"
    virtual std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const = 0;
    virtual std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                               DecodeError* error) const = 0;
};
```

`DecodeError` 是原因的分類（與 `LoadError` 相同）加上函式庫的英文訊息；`ImageLoader` 再補上路徑、階段、格式與解碼器，成為 `LoadError`。各格式的處理細節見 [M4-image-decoding.md](milestones/M4-image-decoding.md)。

**防範損毀與惡意檔案**：漫畫壓縮檔常從網路取得，一律視為不受信任的輸入。
- 解碼前先讀檔頭，尺寸超過像素上限（可設定）時直接回報錯誤，避免「解壓縮炸彈」（檔案很小，解出來卻有數十 GB）耗盡記憶體
- 寬 × 高 × 每像素位元組數等計算一律檢查溢位
- 動畫的畫布同樣受像素上限限制；保留的影格受頁面快取的上限限制，放不下時邊播邊解碼（M12）
- 被截斷的檔案：解碼器能解出部分內容時（例如 libjpeg-turbo 對被截斷的 JPEG 只回報警告），盡量顯示，並在 `warnings` 中標示
- 各解碼器的串接程式與 EXIF 解析都納入模糊測試（見「品質保證」）

**執行緒**：解碼在 `TaskScheduler` 的工作中同步執行。dav1d 與 libjxl 本身也能多執行緒解碼：同時產生大量縮圖時設為單執行緒，解碼目前頁的大圖時才使用多執行緒，避免執行緒數量暴增。

**支援格式**：見「支援格式」。

### 4. 壓縮檔讀取器（ArchiveReader）

**設計模式**：工廠模式 + 策略模式。`ArchiveFactory` 依檔頭選擇讀取器：

| 讀取器 | 格式 | 函式庫 |
|--------|------|--------|
| `ZipReader` | ZIP、CBZ | libzip |
| `LibarchiveReader` | RAR、CBR、7z、CB7、TAR、CBT | libarchive |

**介面**（M9 實作）：
```cpp
// 壓縮檔的一個項目，照壓縮檔的記錄：檔名已解碼但沒有整理（可能用 `\`、以 `/` 開頭），
// 路徑由 ArchiveBackend 整理
struct ArchiveEntry {
    QString name;
    QByteArray raw_name;  // 原始位元組
    FilenameDecoder::Encoding name_encoding = FilenameDecoder::Encoding::Utf8;
    bool name_complete = true;  // 每個位元組都解得出來；解不出來的是 U+FFFD
    bool folder = false;        // 資料夾的項目（名稱以 / 或 \ 結尾）
    qint64 size = 0;            // 解壓縮後的大小，依目錄的宣告
    QDateTime modified;         // UTC；不知道時無效
    bool encrypted = false;
    quint16 method = 0;         // 壓縮方式，依 ZIP 的編號
};

// 讀取一個壓縮檔（ZIP、RAR、7z 共用）：開啟時建立的索引與項目的內容。
// 不保證執行緒安全：ArchiveBackend 同一個壓縮檔一次只在一個執行緒讀取
class ArchiveReader {
public:
    virtual ~ArchiveReader() = default;
    virtual QString GetFormat() const = 0;                      // 例如 "ZIP"，用在訊息與記錄檔
    virtual const QList<ArchiveEntry>& GetEntries() const = 0;  // 開啟時建立的索引
    // entries[index] 的內容；超過 max_size 位元組時不讀取，回報 TooLarge
    virtual VfsData Read(qsizetype index, qint64 max_size) = 0;
};
```

開啟：`ArchiveFactory::Open(path, options, &error)` 讀檔頭的 512 位元組選擇讀取器並開啟；RAR、7z、TAR 在 M17 之前回報不支援的格式，不認得的檔頭交給 libzip 試（例如前面接著其他資料的自解壓縮檔）。`ArchiveOptions` 是檔名編碼的兩個設定。密碼在 M17 與加密的支援一起加入。

#### 4.1 ZipReader（libzip）

- 開啟時讀取中央目錄建立索引，可以隨機存取任一項目；不用 `ZIP_CHECKCONS`（它一次讀取每個項目的本機標頭，大的壓縮檔很慢），libzip 讀取每個項目時仍會檢查它的本機標頭。項目數上限 100,000
- 名稱的排序與資料夾相同（`SortNodes()`）
- 讀取項目：先依目錄宣告的大小檢查上限，不讀取也不配置記憶體；讀完宣告的大小後再讀一個位元組，資料必須在這裡結束（比宣告的長就是資料損毀，防範解壓縮炸彈），libzip 也在這時檢查 CRC。加密與不支援的壓縮方式在讀取之前回報（M9）
- LZMA、XZ 的視窗限制在 256 MiB（libzip 的建置選項 `LIMIT_LZMA_WINDOW`，見 v2.34）
- 密碼保護（M17）：以 `zip_set_default_password()` 設定密碼；密碼錯誤時回報明確的原因
- Windows 上自行以 `CreateFileW()` 開啟（寬字元路徑，加上 `FILE_SHARE_DELETE`），再以 `zip_source_win32handle_create()` 交給 libzip：開著的壓縮檔也能刪除、移到資源回收筒、重新命名（libzip 自己開啟時只共用讀取與寫入，M9 確認）
- libzip 的 `zip_t` 不保證執行緒安全：同一個壓縮檔的讀取以互斥鎖序列化

#### 4.2 LibarchiveReader（libarchive）

- libarchive 是循序讀取的 API：開啟時掃描一次所有項目的標頭，建立索引
- 非 solid 壓縮：讀取指定項目時重新開啟，跳過前面項目的資料
- solid 壓縮（7z、RAR 常見）：要取得後面的項目，必須先解壓縮前面的資料。因此依閱讀順序循序解壓縮，並把解出的頁面放進快取（記憶體不足時寫到暫存資料夾）
- 不支援加密的 RAR，遇到時明確回報「不支援加密的 RAR」

#### 4.3 檔名編碼（FilenameDecoder）

許多日文 ZIP 沒有設定 UTF-8 旗標，檔名是 Shift-JIS（CP932）；中文 ZIP 則可能是 Big5 或 GBK。libzip 預設只在 UTF-8 與 CP437 之間判斷，其他編碼會變成亂碼，排序也會跟著出錯。RAR5 與 7z 規定使用 Unicode 檔名，這個問題主要出現在 ZIP。

**處理方式**：
1. 以 `ZIP_FL_ENC_RAW` 取得檔名的原始位元組
2. 設定了 UTF-8 旗標、帶有 Info-ZIP 的 Unicode 路徑欄位，或本身是合法的 UTF-8 的檔名，直接採用
3. 否則自動判斷：把一個壓縮檔中不是 UTF-8 的檔名（最多 1,000 個）分別以 Shift-JIS（cp932）、Big5（cp950）、GBK（cp936）解碼，加總每個字元的代價，選代價最小的編碼。代價：無法解碼的位元組 10、私用區的字元 5、控制字元 5、半形片假名 3、不常用的雙位元組字元 1；「常用」依各編碼標準的配置判斷（Shift-JIS 的符號、假名與第一水準漢字，Big5 的符號與常用字，GBK 的符號與 GB 2312 的一級漢字），不需要字頻表。分不出來時依序取設定的編碼 `archive.fallback_filename_encoding`（預設 `cp932`）、Big5、GBK、Shift-JIS。關閉自動判斷（`archive.detect_filename_encoding`）時一律以設定的編碼解碼（M9 負責人決定；原本一律以備援編碼解碼）
4. 解碼失敗的位元組以「�」顯示（每個位元組一個，各平台相同），並保留原始位元組，在錯誤清單中以十六進位顯示，方便追查（M9 先在縮圖的提示與記錄檔中顯示）
5. 針對單一壓縮檔改用其他編碼：延後（M9 負責人同意）；M13 規劃時移到 M17，與其他壓縮檔的功能一起做（負責人決定；原本與 M13 的「依每本書記住」一起考慮，M13 決定不依每本書記住）

**轉換**：Windows 使用 `MultiByteToWideChar()`，macOS、Linux 使用 iconv。字元依各編碼的前導與第二個位元組切出；macOS、Linux 逐字交給 iconv：macOS 14 起的 iconv 對無法解碼的位元組放進別的字元並計數，不一定回報錯誤（M9 的 CI 發現）。

```cpp
// 壓縮檔內檔名的編碼判斷與轉換
class FilenameDecoder {
public:
    enum class Encoding { Utf8, ShiftJis, Big5, Gbk };

    explicit FilenameDecoder(Encoding encoding);  // macOS、Linux 上建立 iconv 的轉換器

    // 以這個編碼解碼；解不出來的位元組以 U+FFFD 取代，這時 *complete 為 false
    QString Decode(QByteArrayView raw, bool* complete = nullptr) const;

    static bool IsUtf8(QByteArrayView raw);  // ASCII 也是
    // 一個壓縮檔中不是 UTF-8 的檔名是哪一種編碼；分不出來時依序取 preferred、Big5、GBK、Shift-JIS
    static Encoding Detect(const QList<QByteArray>& names, Encoding preferred);

    // 設定檔中的名稱（"cp932"、"cp950"、"cp936"），與介面上的名稱（"Shift-JIS" 等）
    static std::optional<Encoding> FromName(QStringView name);
    static QString NameOf(Encoding encoding);
    static QString DisplayNameOf(Encoding encoding);
};
```

iconv 的編碼名稱先試 CP932、CP950、CP936，沒有時改用 SHIFT_JIS、BIG5、GBK（glibc 沒有 CP950；有些 Shift_JIS 的實作把 0x5C 當成日圓符號，所以 CP932 優先）。

#### 4.4 效能與錯誤

**效能考量**：
- 第一次開啟時建立檔案索引
- 快取壓縮檔的目錄結構（`ArchiveBackend` 保留最近使用的壓縮檔）
- 延遲解壓縮（需要時才解壓縮）

**錯誤**：`VfsError` 的種類區分壓縮檔損毀（`Corrupt`）、項目的資料損毀（`DataCorrupt`）、加密的項目（`Encrypted`）、不支援的壓縮方式（`UnsupportedMethod`）、不支援的壓縮檔格式（`Unsupported`，例如改名成 .zip 的 RAR）與太大（`TooLarge`）；讀取失敗的 `LoadError` 帶著它，介面依種類說明，不使用籠統的「無法開啟」。無法開啟的壓縮檔，縮圖是錯誤圖示，提示說明原因；只有封面讀不到時，與資料夾相同顯示系統圖示，提示封面的原因。檔名無法完整解碼不算錯誤，照常顯示，提示列出原始位元組（M9）。密碼錯誤在支援密碼時（M17）加入。

### 5. 三種檢視模式的實作（UI 模組）

#### 5.1 預覽模式（PreviewPanel）

**核心功能**：
- 單張圖片翻頁瀏覽，看完最後一張時前往下一個資料夾或壓縮檔（可設定為回到第一張或停在最後一張）
- 5 種顯示方式：
  - 原始大小（1:1）
  - 符合視窗寬度
  - 符合視窗高度
  - 符合視窗（最佳縮放）
  - 指定比例：選它時以目前的比例為準，可以直接輸入數字（M14）
- 單頁、雙頁（D）：雙頁時顯示方式對整組套用，兩頁的左右依閱讀方向（M13）
- 4 種內插演算法，預設為「自動」
- 鍵盤翻頁
- 滑鼠：滾輪翻頁或縮放、點擊左半或右半翻頁（依設定）
- 拖曳平移
- 狀態列顯示頁碼，可拖曳頁面滑桿（狀態列上方獨立的一列）或以鍵盤操作它跳頁（Ctrl+G）；跳頁時顯示前後頁的縮圖

**實作要點**：
- 繼承 `QAbstractScrollArea`，在 viewport 的 `paintEvent` 中繪製；放大後以拖曳、按鍵與滾輪平移，不顯示捲軸（以符合視窗寬度顯示時，捲軸佔用寬度會改變顯示的大小）
- 頁面的大小與位置由 `PageGeometry` 計算：縮放比例以實體像素計算，頁面的左上角對齊實體像素，高解析度螢幕上也以 1:1 繪製
- 背景執行緒（`PageLoader`）讀取、解碼並以選擇的內插演算法（`Resampler`，M11）縮放到畫面上的大小，主執行緒只做 1:1 繪製，不在 `paintEvent` 中縮放。100% 以上時，最近鄰、雙線性由原圖繪製看得到的部分，雙三次、Lanczos 在背景縮放看得到的部分（見「縮放」）
- 切換內插演算法（M11）：目前這一頁先重畫，需要時讀取原圖並保留，之後連續切換只要重新縮放；前後頁在切換停下 0.5 秒後重新預載。頁面快取記下每張圖用的演算法
- 動畫（M12）：`AnimationPlayer` 在背景逐格解碼，依畫面上的大小與內插演算法縮放，依每一格的顯示時間換格；開始前與跟不上時先緩衝。每一格都能單獨解碼的 WebP 同時解碼幾格（`animation_frames_at_once`，M12 驗收時負責人選擇），其他動畫一次一格、依序。影格放在頁面快取中（見「圖片快取」）
- 控制列浮動顯示時，頁面依浮動之前的位置與大小排版與繪製，圖片不移動、不重新縮放
- 頁面快取與預載（M8）：在背景預載前後各 3 頁，翻到時直接從快取繪製（見「圖片快取」）；預載在目前這一頁顯示之後才開始，不與它搶處理器
- 縮小解碼（M8）：以符合視窗、寬度、高度顯示，畫面上的大小小於原圖的一半時，JPEG、WebP 直接解出較小的圖（不小於畫面上的大小）再縮放；放大到需要更多像素、以 100% 以上顯示時才讀取原圖
- 改變視窗大小時，停下約 0.1 秒才重新縮放，期間拉伸顯示（M8，M7-R1）
- 雙頁模式由 `PagePairing`（見 5.4）決定哪些頁面並排，再並排繪製兩張圖片；`PageGeometry`、`PageLoader` 與頁面快取以一組（一或兩頁）為單位，單頁顯示就是每組一頁（M13）
- 雙頁時配對要知道每一頁的形狀：`PageSizeScanner` 在背景只讀檔頭（`IVfsBackend::ReadHead()` 讀前 64 KB，檔頭不在其中時讀整個檔案；`ImageLoader::ReadHeader()` 給出轉正後的尺寸，「單獨顯示」動畫時也給出是否為動畫），先讀目前這一頁附近，再從第一頁依序讀，每一批送回時重新配對，目前這一頁不變；讀過的在這次執行期間保留（M13）
- 一組的頁面都到了才一起換上；還不知道尺寸的頁面暫時當作與另一頁一樣大，載入後以解出的尺寸重新配對（M13）
- 雙頁時每個位置一個 `AnimationPlayer`：兩個都播時各自依影格時間播放，P 與逐格對兩個；按閱讀順序播時輪流各播一輪；記憶體由頁碼小的先決定，另一個用剩下的（M13）
- 點擊與拖曳以移動距離區分（`QApplication::startDragDistance()`），平移時不會誤觸翻頁
- 頁面滑桿：拖曳或以鍵盤操作時只更新顯示的目標頁碼，放開（按 Enter）後才載入該頁，避免途中解碼大量圖片
- 以鍵盤操作頁面滑桿時（M9.5），焦點在滑桿上，跳頁的按鍵先於快速鍵交給它；其他按鍵沒有作用，檔案操作的快速鍵與在位置欄中輸入時相同不作用（Delete 不會刪除畫面上的頁面）。焦點離開（點到別處、選單列、其他視窗）、滑桿隱藏或視窗大小改變時取消，焦點回到原本的元件
- 跳頁時的縮圖（`PageSliderPreview`）向 `ThumbnailService` 要縮圖，與縮圖模式共用背景工作與記憶體快取；每次只要看得到的幾張，拖曳經過的不產生。縮圖的高度是縮圖大小的級距（128、160、200，依預覽區的高度），視窗大小改變後沿用已經做好的縮圖（M8，M7-R2）
- 雙頁時頁面滑桿的每一格是一組，跳頁時的縮圖每個位置是一組（M13）：配對改變（尺寸送回、位移一頁、切換單雙頁）時滑桿的格數跟著變，位置仍是包含目前這一頁的一組；拖曳或以鍵盤操作中改變時，格數與縮圖照開始時的配對，放開或按 Enter 時前往目標頁（輸入的頁碼，或目標組的第一頁）現在所在的一組。並排的兩頁與縮圖模式共用縮圖，單獨一組的一頁要整格大小的縮圖，跨頁圖才能與頁面一樣高
- 提示（M9.5）：頁面上不畫提示。`PreviewPanel` 決定提示的內容與時機（前往其他資料夾的名稱、兩端、翻過最後一頁、「正在讀取…」），以訊號交給主視窗，主視窗以右下角的 toast（`ToastStack`，見「外觀」）顯示；「正在讀取…」在頁面顯示或被別的提示取代時消失

#### 5.2 縮圖模式（ThumbnailPanel）

**核心功能**：
- 格狀版面顯示所有檔案
- 延遲載入（只載入可見區域）
- 資料夾與壓縮檔顯示封面
- 雙擊開啟檔案、進入資料夾或壓縮檔
- 多選（點選、Ctrl、Shift、框選、全選）與右鍵選單；拖放開啟由主視窗處理（見「開啟方式」）
- 最後讀的那一本（閱讀歷史的第一筆）標示讀到第幾頁
- 排序：名稱、修改日期、大小，可反向
- 檔案操作（見「檔案操作」）
- 虛擬捲動

**實作要點**：
- `QListView`（`IconMode`）+ `ThumbnailModel`（`QAbstractListModel`）+ `ThumbnailDelegate`（`QStyledItemDelegate`）
- 設定 `setUniformItemSizes(true)`：所有格子同尺寸，版面計算不必逐項查詢；model/view 架構只繪製可見項目，等於內建虛擬捲動。項目極多時可再搭配 `setLayoutMode(QListView::Batched)`
- 延遲載入：`ThumbnailPanel` 依捲動位置算出看得到的項目，依序向 `ThumbnailService` 要求縮圖（看得到的由左上到右下，再來是下一頁與上一頁）；`ThumbnailModel` 只讀取結果，縮圖完成時更新那一格。捲動、改變大小、縮圖大小與縮放比例改變，在同一輪事件迴圈中只要求一次
- 每次新的要求都丟掉還沒開始讀取的工作（捲離的項目），已經開始的做完並存起來，捲回來時用得到；切換位置時也丟掉
- 產生縮圖：在讀取的執行緒依順序讀檔，再交給解碼的執行緒；JPEG、WebP 在解碼時直接縮小，其他格式完整解碼後以 Qt 的平滑縮放縮小。縮圖依螢幕的實體像素產生（縮圖大小 × 縮放比例），在高解析度螢幕上也清楚
- 封面：由 `Vfs::FindCover()` 找出資料夾的第一張圖片，再產生縮圖；畫成封面加上左下角的資料夾圖示。壓縮檔與壓縮檔內的資料夾規則相同，壓縮檔的左下角是壓縮檔的圖示；資料夾沒有圖片時也往壓縮檔找（M9）
- 縮圖快取：記憶體中，以路徑、檔案大小、修改時間與縮圖尺寸為鍵（檔案改變後自動重新產生），上限依 `cache.thumbnail_memory_limit_mb`（預設 128 MB；M8 由 256 MB 調降，記憶體優先給頁面快取），超過時丟掉最久沒用到的；切換資料夾時保留（回到上一層時封面立即出現）；失敗與沒有封面的結果也記下來。重新整理（F5）時重新產生。磁碟快取（存放於快取位置）延後到 M9 之後評估（M8 決定：壓縮檔的封面要解壓縮才拿得到，那時效益較大）
- 讀取中顯示淡色的圖片圖示；讀取失敗顯示錯誤圖示，滑鼠停留時 tooltip 依序是名稱、翻譯過的原因、格式與解碼器、函式庫的訊息（原因的文字在 `ui/ErrorText`）；失敗也交給 `ErrorCenter`。無法列出的子資料夾（例如沒有權限）照常畫成資料夾，tooltip 說明原因，也交給 `ErrorCenter`（M10）
- 開啟資料夾後，第一個畫面的縮圖全部出現所花的時間寫入除錯等級的記錄，用來和其他看圖軟體比較
- 閱讀進度：`ThumbnailDelegate` 在閱讀歷史第一筆的封面右上角畫出「45 / 180」的標籤（`page_index` 與 `total_pages`），滑鼠停留的提示也寫出；標籤隨縮圖縮放，高度是左下角資料夾、壓縮檔圖示的一半（M10-01）；縮圖太小、放不下頁數時只畫標籤的底色，頁數在提示中
- 不支援的格式以 `QFileIconProvider` 取得系統圖示。Windows 的圖示沒有大尺寸時，256 像素的版本只在左上角畫上小圖示：這時切出那個小圖示，以原本的大小置中（不放大）
- 資料夾掃描在背景執行緒進行
- 選取：`ExtendedSelection`，在空白處拖曳框選。「目前的項目」（有焦點框的那一個）與「選取的項目」分開：開啟與複製圖片對目前的項目，其他檔案操作對選取的項目。右鍵在沒有選取的項目上時先改為只選取它，在空白處時取消選取（與檔案總管相同）
- 縮圖模式的動作（選取上下左右、開啟、全選、放大與縮小縮圖）由 `KeyboardShortcutManager` 建立，加到面板（`Qt::WidgetWithChildrenShortcut`）。選取上下左右把方向鍵交給清單本身處理，Shift+方向鍵與 Shift+點選延伸的起點因此正確；數字鍵盤的 Enter 固定也能開啟
- 縮圖大小的級距在 `core/SettingSteps`，與設定的滑桿共用。Ctrl+滾輪每一格一級，觸控板的小幅捲動累積到一格才算；改變大小後，滑鼠下的項目（以鍵盤或選單調整時是目前的項目）留在同樣的高度
- 不顯示名稱（`viewer.thumbnail_mode.show_filenames`）時，格子只有縮圖，名稱在滑鼠停留的提示中

#### 5.3 閱讀模式（ReadingPanel）

**核心功能**：
- 垂直捲動，單欄連續顯示所有圖片，整欄置中；頁與頁的間距可設定（預設 0）
- 頁面寬度：符合視窗寬度的百分比（每一頁寬度相同；像素的上限）或原始大小，以 M、工具列、Ctrl+=、Ctrl+-、Ctrl+滾輪與狀態列的直接輸入改變；頁面比視窗寬時左右捲動
- 狀態列顯示目前頁碼（畫面垂直中央那條線所在的頁），可拖曳頁面滑桿或以鍵盤操作它跳頁（Ctrl+G），→ ← 到下一頁、上一頁的頂端
- 內插演算法與預覽模式共用
- 平滑捲動、拖曳捲動；不顯示垂直捲軸
- 虛擬捲動（只繪製可見的圖片）
- 一本的結尾接著說明的區塊，繼續捲動依「翻過最後一頁時」的設定

**實作要點**（M14 規劃時定案）：
- 繼承 `QAbstractScrollArea`；各頁的位置與整欄的高度由 `ReadingLayout`（`core/`，純計算）依各頁尺寸計算：看得到的頁、目前的頁，以及尺寸改變時以目前看的位置為錨點算出新的捲動位置
- 符合視窗寬度：頁面寬度 = min（視窗寬度, `max_width_px`）× `max_width_percent`，比頁面寬度窄的圖片放大到頁面寬度；原始大小：每一頁照圖片的實體像素。每一頁各自置中，最寬的頁比視窗寬時有水平的捲動位置（M14 驗收時改；原本是 min（視窗寬度, 視窗寬度 × `max_width_percent`, `max_width_px`），百分比 20–100）
- 只繪製與可視區域相交的頁面；看得到的頁面以「目前頁」的優先順序載入，往下、往上預載（`cache.preload_pages`），捲出範圍的取消；與預覽模式共用頁面快取的上限
- 頁面尺寸由 `PageSizeScanner`（M13）在背景讀檔頭（不需完整解碼）；還沒取得時以已知頁面的寬高比估計，取得後修正，並保持目前的閱讀位置不跳動
- 比頁面寬度大的圖片解碼後整頁縮小；放大的圖片保留原圖，雙三次、Lanczos 時分段（1024 實體像素）縮放畫面附近的段落，最近鄰、雙線性時在繪製時放大；還沒讀好的頁面畫灰色的區塊與頁碼
- 平滑捲動：計時器每一格移動剩下距離的一部分，目的地從上一個目的地起算；遠於兩個畫面時先跳近再滑過去（M14 實作時決定）
- 以 `Resampler` 縮放成畫面上的實體像素大小，繪製時 1:1；動畫只解第一格

#### 5.4 雙頁配對（PagePairing）

預覽模式使用的純邏輯元件，不依賴 UI，可以直接做單元測試。

**規則**（對應「雙頁顯示規則」）：
1. 依閱讀順序逐頁處理
2. 橫向圖片（寬大於高）單獨成一組
3. 開啟「封面單頁」時，第一頁單獨成一組
4. 被「位移一頁」標記的頁面，前面或後面插入一張空白頁；空白頁與一般的頁面一樣配對（後面的由 M13-01 加入）
5. 其餘頁面與下一頁成一組；下一頁若屬於第 2 項，本頁單獨成一組
6. 由右至左閱讀時，同一組的第一頁顯示在右側
7. 空白頁不單獨成一組：落單的空白頁（例如標記的頁面後來讀到是跨頁圖）略過（M13）
8. 「雙頁時的動畫」選「單獨顯示」時，動畫（影格數大於 1）與第 2 項相同，單獨成一組（M13）

**頁面尺寸**：配對需要知道每一頁是否為橫向，而前面的跨頁圖會影響後面所有頁的配對，因此在背景讀取所有頁面的檔頭。尚未取得時先暫定為直向，取得後重新配對，並保持目前顯示的頁面不變。

**不依每本書記住**（M13 規劃時負責人決定）：閱讀方向、單頁或雙頁是整體的設定。位移一頁的標記以頁面檔名記在記憶體中，資料夾中的檔案增減時仍能對應；只在看這本書的期間有效，前往別的資料夾或壓縮檔時清除，不寫入檔案。

```cpp
struct PairingOptions {
    bool first_page_single = true;   // 封面單頁
    bool wide_page_single = true;    // 橫向圖片（跨頁圖）單獨顯示
    bool animation_single = false;   // 動畫單獨顯示（「雙頁時的動畫」選「單獨顯示」，M13）
};

// 一頁的資訊（從檔頭取得）
struct PageShape {
    QSize size;              // 轉正後的尺寸
    bool animated = false;   // 影格數大於 1
};

// 一個顯示單位：一頁或兩頁，其中一個位置可能是位移一頁插入的空白頁
struct Spread {
    int first_page;
    int page_count;          // 1 或 2，不算空白頁
    int blank_slot = -1;     // 空白頁的位置：0（第一個）、1（第二個）；-1 沒有
};

class PagePairing {
public:
    // pages：各頁的資訊；blank_before、blank_after：被「位移一頁」標記，前面、後面插入空白頁的頁面
    static QList<Spread> Pair(const QList<PageShape>& pages,
                              const PairingOptions& options,
                              const QSet<int>& blank_before,
                              const QSet<int>& blank_after = {});
};

// 使用範例（C++20 指定初始化）
const auto spreads = PagePairing::Pair(pages,
                                       {.first_page_single = true, .wide_page_single = true},
                                       blank_before, blank_after);
```

**通用的繪製最佳化**：
- 背景執行緒只產生 `QImage`（`QPixmap` 只能在 GUI 執行緒使用）
- 高品質縮放（雙三次、Lanczos）由 `Resampler` 在背景執行緒完成
- 只繪製可見區域
- High DPI：以實體像素（邏輯尺寸 × `devicePixelRatio`）計算縮放目標，並設定 `QImage::setDevicePixelRatio()`，避免在高解析度螢幕上模糊
- 預設以 `QPainter`（CPU）繪製；若成為瓶頸，再評估 `QRhiWidget` 或 `QOpenGLWidget`

#### 5.5 檔案操作（FileOperations、FileActions）

功能見功能需求「檔案操作」。分成兩層；會影響系統的部分（資源回收筒、檔案總管、啟動程式、對話框、剪貼簿）都以介面隔開，測試時換成假的，執行測試不會真的移動檔案、開啟視窗或蓋掉剪貼簿的內容：

- `core/FileOperations`：刪除、在檔案總管中顯示、以外部程式開啟；系統的動作經過 `IFileSystemShell`（`SystemShell` 是真的實作）
  - 從資源回收筒還原（M6.5，復原刪除）：移到資源回收筒時記下 Qt 回報的位置；還原時把項目移回原處，並刪除資源回收筒列出它的紀錄（Windows 是同一個資料夾中的 `$I…`，freedesktop 是 `info/` 中的 `.trashinfo`；macOS 沒有紀錄），原本的資料夾不在時重新建立
  - 移到資源回收筒只用 `QFile::moveToTrash()`：系統無法放進資源回收筒時，Qt 6.12 中止並回報失敗，不會改成永久刪除
  - 永久刪除自行實作，各平台相同：逐層刪除，符號連結與 junction 只刪連結本身，不會刪到連結指向的內容；某個項目失敗時繼續刪其他的，回報第一個失敗的檔案與原因；Windows 上唯讀的檔案與資料夾先去掉唯讀（Qt 的 `QFile::permissions()` 不回報資料夾的唯讀屬性，以 Windows 的屬性 API）。不用 `QDir::removeRecursively()`：Qt 的文件說它不適合使用者看得到的資料夾，也不回報原因
  - 在檔案總管中顯示：Windows 以 `SHOpenFolderAndSelectItems` 選取多個項目（連結 shell32、ole32）；macOS 以 `open -R`（只選取第一個）；Linux 以 `dbus-send` 呼叫 freedesktop 的 `org.freedesktop.FileManager1.ShowItems`，不支援時開啟資料夾
  - 以外部程式開啟：預設 `QDesktopServices::openUrl()`（系統關聯的程式）；指定程式時以 `QProcess::startDetached()`，檔案的路徑當作參數；資料夾一律以檔案總管開啟
  - 每次刪除都寫入記錄檔（`tsuzuku.vfs`）：移到資源回收筒或永久刪除的項目各一行，失敗的各一行警告與原因（系統的訊息），之後可以查「檔案去哪了」
- `core/FileTransfer`（M6.5）：貼上分兩步。先在主執行緒計畫每個項目的去處（在同一個資料夾貼上時加上「- 複製」、同名的衝突、拒絕把資料夾貼到它自己裡面），依回答處理同名（取代、略過、保留兩者的「(2)」）；再在背景複製或移動。檔案以 1 MB 為單位複製，可以中途取消，保留修改時間與唯讀屬性；同一個磁碟區直接改變路徑，其他磁碟區整個項目複製完才刪除來源；取代的項目先移到資源回收筒；不跟隨指向資料夾的連結；從不覆寫已有的項目。每個項目寫入記錄檔
- `core/UndoHistory`（M6.5）：這次執行期間可以復原的操作，一次操作一筆；復原時改回名稱、從資源回收筒還原、把副本移到資源回收筒或把項目移回原處，再還原貼上時被取代的項目。永久刪除不記錄
- `ui/FileActions`：以 `KeyboardShortcutManager` 建立檔案操作的全域動作，選單、右鍵選單與快速鍵共用，依選取決定能不能使用；確認、失敗的說明與剪貼簿經過 `IFileActionsUi`（`DialogFileActionsUi` 以 `QMessageBox` 實作）
  - 刪除的確認：移到資源回收筒以問號圖示，可以勾「不要再詢問」；永久刪除以警告圖示，預設按鈕是「取消」，沒有「不要再詢問」。部分失敗時列出失敗的項目與原因，成功的照常刪除；完成後選取被刪除的最後一個項目的下一個（沒有的話是前一個）
  - 刪除、貼上（複製、移動）與復原都在背景執行（`core/FileJob`：專用的執行緒，進度每 0.1 秒送回視窗；Windows 上該執行緒以單執行緒套間初始化 COM，資源回收筒需要），超過 0.5 秒才顯示進度對話框（`ui/FileProgressDialog`，可以取消）；進行中其他檔案操作變灰，一次只做一個（M6.5；原本刪除在介面的執行緒進行，待處理清單 M6-R1）
  - 剪下、複製、貼上（M6.5）：選取的項目以 `ui/FileClipboard` 放入剪貼簿（網址清單，Windows 上是檔案總管的檔案清單；剪下以 Windows 的 Preferred DropEffect，或 GNOME、KDE 的標記表示；系統的剪貼簿以 `IFileClipboard` 隔開），剪下的項目在縮圖中以一半的不透明度繪製；貼上到目前的資料夾，同名時以對話框詢問（Enter 是保留兩者），完成後選取貼上的項目，剪下的項目貼上後清空剪貼簿
  - 復原（M6.5）：重新命名、移到資源回收筒、貼上都記在 `core/UndoHistory`，「編輯 → 復原」顯示下一個要復原的操作；復原前檢查項目還在、原處沒有其他項目，否則說明原因並移除該筆
  - 壓縮檔內的項目（M9）：只能複製到剪貼簿、在檔案總管中顯示壓縮檔本身，其他動作停用；檔案操作只交出項目的 `path.host`，不停用的話會變成操作整個壓縮檔（M6-R2）
  - 複製到剪貼簿（圖片，Ctrl+Shift+C）：在讀取的執行緒讀檔、解碼的執行緒以完整大小解碼（與縮圖相同的轉正與色彩管理，像素上限也相同），優先於縮圖；連續複製時只有最後一次的結果放進剪貼簿
  - 名稱依系統：Windows 是「資源回收筒」「在檔案總管中顯示」，macOS 是「垃圾桶」「在 Finder 中顯示」，Linux 是「垃圾桶」「在檔案管理程式中顯示」；不使用資源回收筒時，「移到資源回收筒」改名為「刪除」

### 6. 書架、書籤與閱讀歷史的實作

三者的定義見功能需求「書架、書籤與閱讀歷史」。各自獨立儲存，位置一律以 `VfsPath` 的 `host` 與 `inner` 兩個欄位記錄；檔案存放在資料位置（見「設定系統與資料位置」）。

| 資料 | 負責類別 | 檔案 |
|------|----------|------|
| 閱讀歷史 | `ReadingHistory` | `history.json` |
| 書籤 | `BookmarkStore` | `bookmarks.json` |
| 書架 | `Library` | `library.json` |

#### 6.1 閱讀歷史（ReadingHistory）

M10 規劃時，負責人把原本每本書的閱讀進度（`ProgressStore`：每個資料夾或壓縮檔都記錄，最多 5,000 筆，再次開啟時自動回到上次的頁面，縮圖上每本都標示）簡化為閱讀歷史：

- 記錄最近 10 個以預覽、閱讀模式開啟的資料夾或壓縮檔，新的在前；同一個位置只有一筆，再次開啟時移到最前面
- 每筆記錄上次看的頁面：檔名，以及索引作為備援（檔案改名或刪除時，以索引找同一個位置的頁面）；總頁數（縮圖的標示）與時間
- 上次看的頁面是預覽模式最後顯示的那一頁（讀好或讀取失敗都算），閱讀模式的目前的頁（M14）；拖曳頁面滑桿或以鍵盤操作它時經過的頁面不算，只在縮圖模式看縮圖也不算
- 翻頁後 3 秒寫入，連續翻頁只寫一次；切換位置、回到縮圖模式與結束程式時立即寫入，以 `QSaveFile` 寫入。因為只開一個視窗，不會有兩個執行個體同時寫入（見「開啟方式」）
- 讀不了時（損毀）改名保留，從空的開始，寫入記錄檔
- 位置以路徑記錄：改名或移動後是另一個位置；可攜版與安裝版的資料位置不同，各自記錄
- 閱讀方向、單頁或雙頁、位移一頁不依每本書記住（M13 規劃時負責人決定，見「雙頁顯示規則」），閱讀歷史不增加欄位
- 記下最後看的模式（`mode`：`preview` 或 `reading`），從閱讀歷史開啟時以那個模式開啟；沒有這個欄位（M14 之前的紀錄）或不認得時當作預覽模式（M14 規劃時負責人決定）

```json
{
  "version": "1.0",
  "entries": [
    {
      "location": { "host": "D:/漫畫/作品A/第01卷.zip", "inner": "" },
      "page_name": "045.jpg",
      "page_index": 44,
      "total_pages": 180,
      "mode": "reading",
      "updated": "2026-11-20T10:30:00Z"
    }
  ]
}
```

#### 6.2 書籤（BookmarkStore）

- 新增、刪除書籤，以及快速跳到書籤所在的頁面
- 頁面同樣以檔名記錄

```json
{
  "version": "1.0",
  "bookmarks": [
    {
      "location": { "host": "D:/漫畫/作品A/第01卷.zip", "inner": "" },
      "page_name": "120.jpg",
      "note": "第 5 話開頭",
      "created": "2026-11-12T10:35:00Z"
    }
  ]
}
```

#### 6.3 書架（Library）

第七階段（第一版發布之後）實作；以下是原規劃，簡化方式之後再討論。

```json
{
  "library": {
    "version": "1.0",
    "shelves": [
      {
        "id": "shelf-001",
        "name": "我的收藏",
        "manga_list": [
          {
            "id": "manga-001",
            "title": "漫畫標題",
            "location": { "host": "D:/漫畫/作品A/第01卷.zip", "inner": "" },
            "cover_image": "001.jpg",
            "total_pages": 180,
            "tags": ["動作", "冒險"],
            "rating": 5
          }
        ]
      }
    ]
  }
}
```

書架怎麼顯示閱讀進度，第七階段再討論（M10 起只記錄最近 10 本的閱讀歷史）。

**功能**：
- 自動掃描資料夾
- 擷取中繼資料
- 顯示閱讀進度（做法再討論）
- 標籤與分類
- 搜尋與篩選

### 7. 設定系統與資料位置

#### 7.1 資料位置（AppPaths）

所有檔案位置都由 `AppPaths` 決定，其他模組不直接呼叫 `QStandardPaths`：

| 資料 | 標準位置 | 可攜模式 |
|------|----------|----------|
| 設定（`settings.json`） | `QStandardPaths::AppConfigLocation` | `data/` |
| 書架、書籤、閱讀歷史 | `QStandardPaths::AppDataLocation` | `data/` |
| 縮圖快取 | `QStandardPaths::CacheLocation` | `data/cache/` |
| 記錄檔 | `QStandardPaths::AppLocalDataLocation` 下的 `logs/` | `data/logs/` |

- 執行檔旁有 `portable.ini` 時啟用可攜模式，`data/` 位於執行檔所在的資料夾
- 該資料夾無法寫入時（例如安裝在 Program Files），改用標準位置，並寫入記錄檔
- 目前使用的模式與各個資料位置，顯示在「關於」與診斷資訊中

#### 7.2 設定項目

```jsonc
{
  "ui": {
    "language": "zh-TW",
    "font_size": 0,                    // 整個介面的字體大小（點，8–32）；0 = 依系統
    "theme": "dark",                   // "dark"（預設）, "light", "system"（跟著系統）
    "window_geometry": "...",
    "toolbar_visible": true
  },
  "viewer": {
    "open_folder_mode": "preview",     // 開啟資料夾（或壓縮檔）時，資料夾本身有圖片則以這個模式顯示第一張："thumbnail", "preview"（預設）, "reading"；沒有圖片時一律縮圖模式（M14 驗收時負責人提出；原本規劃的 default_view_mode 沒有實作）
    "open_image_mode": "preview",      // 開啟圖片時："preview"（預設）, "reading"（M14 驗收時負責人提出，取代 reading_mode.open_images）
    "last_location": {                 // 上次關閉時的位置，沒有指定路徑時開啟
      "host": "",
      "inner": ""
    },
    "reading_direction": "right_to_left",  // 所有的書共用，在預覽模式中切換時也存到這裡（M13 決定不依每本書記住）
    "double_page": {                   // 雙頁（預覽模式）
      "enabled": false,                // 雙頁顯示（D）；在預覽模式中切換時也存到這裡（M13）
      "first_page_single": true,       // 封面單頁
      "wide_page_single": true         // 橫向圖片（跨頁圖）單獨顯示
    },
    "sort": {                          // 排序方式，套用到所有清單
      "key": "name",                   // "name"（自然排序）, "modified", "size"
      "descending": false
    },
    "preview_mode": {
      "display_mode": "fit_window",    // "original_size", "fit_width", "fit_height", "fit_window", "custom_scale"（指定比例，M14）；雙頁時對整組套用（雙頁另外開關，見 double_page.enabled，M13）
      "custom_scale": 100,             // 指定比例（%，10–800），display_mode 為 "custom_scale" 時使用（M14，M12-R2）
      "at_last_page": "next_folder",   // 翻過最後一頁時："next_folder"（前往下一個資料夾，預設）, "first_page"（回到第一頁）, "stay"（停在最後一頁）
      "interpolation": "auto",         // "auto"（預設）, "nearest", "bilinear", "bicubic", "lanczos"
      "animation_autoplay": true,      // 動畫自動播放（GIF、WebP、AVIF、JPEG XL）
      "animation_loop": true,          // 動畫循環播放：一直重複，不理會檔案中的循環次數
      "animation_speed": 1,            // 動畫的播放速度：0.25 到 2.5，每 0.25 一級（M12，負責人提出）
      "animation_frames_at_once": 0,   // 動畫同時解碼的格數：0（自動，依處理器的數量，最多 4）, 1, 2, 3, 4, 6, 8；只用於每一格都能單獨解碼的 WebP（M12 驗收時負責人提出）
      "animation_too_slow": "stop",    // 解碼跟不上時（只用於放不下全部影格的動畫的自動播放）："stop"（不自動播放並警告，預設）, "play"（照常播放，跟不上時停下來緩衝）（M12 驗收通過時負責人提出）
      "animation_double_page": "play_both", // 雙頁時同一組的兩頁都是動畫："play_both"（兩個都播，預設）, "in_order"（按閱讀順序播）, "single"（單獨顯示：動畫的頁面單獨一組）（M13 規劃時負責人提出）
      "slider_thumbnails": true,       // 跳頁時（拖曳或以鍵盤操作頁面滑桿）顯示目標頁與前後頁的縮圖
      "auto_hide_top_bar": false,      // 上方的控制列（選單列與工具列）自動隱藏
      "auto_hide_bottom_bar": false    // 下方的控制列（頁面滑桿與狀態列）自動隱藏
    },
    "thumbnail_mode": {
      "thumbnail_size": 200,           // 縮圖的大小（邏輯像素）：64, 80, 96, 128, 160, 200, 256, 320, 400, 512
      "lazy_load": true,               // M8 與磁碟快取一起決定（關閉時預先產生整個資料夾的縮圖）
      "show_filenames": true,          // 在縮圖下方顯示名稱（最多兩行）
      "filename_font_size": 0          // 名稱的字體大小（點，8–32）；0 = 與介面相同
    },
    "reading_mode": {                  // 內插演算法與預覽模式共用 preview_mode.interpolation；虛擬捲動一律使用（M14 規劃時拿掉 interpolation、virtual_scroll）
      "width_mode": "fit_width",       // 頁面寬度："fit_width"（符合視窗寬度的百分比，預設）, "original_size"（原始大小）（M14 驗收時負責人提出）
      "max_width_percent": 100,        // 符合視窗寬度的百分比（20–400，100 = 符合視窗寬度）；工具列、Ctrl+=、Ctrl+- 與狀態列的直接輸入改的就是它
      "max_width_px": 0,               // 符合視窗寬度的上限（100% 的寬度）：邏輯像素（0 = 不限制）
      "page_gap": 0,                   // 頁與頁的間距（邏輯像素，0 = 接在一起）（M14）
      "smooth_scrolling": true,
      "auto_hide_top_bar": false,      // 上方的控制列自動隱藏（閱讀模式自己的設定，M14）
      "auto_hide_bottom_bar": false    // 下方的控制列自動隱藏
    }
  },
  "mouse": {
    "preview_wheel": "turn_page",      // "turn_page"（翻頁）, "zoom"（縮放）；按住 Ctrl 時為另一種
    "preview_click_to_turn": true      // 點擊畫面的左半、右半翻頁
  },
  "file_operations": {
    "confirm_move_to_trash": true,     // 移到資源回收筒前先確認
    "use_trash": true,                 // 刪除時移到資源回收筒；false = 永久刪除（一律確認）
    "external_program": ""             // 以外部程式開啟時使用的程式；空字串 = 系統關聯的程式
  },
  "archive": {
    "detect_filename_encoding": true,      // 自動判斷不是 UTF-8 的檔名是 Shift-JIS、Big5 或 GBK（M9）
    "fallback_filename_encoding": "cp932"  // 分不出來時優先、關閉自動判斷時一律使用："cp932"（Shift-JIS）, "cp950"（Big5）, "cp936"（GBK）
  },
  "cache": {
    "memory_limit_mb": 256,            // 頁面快取的記憶體上限（MB）：64, 128, 256, 512, 1024, 2048, 3072, 4096（3072 在 M12 驗收時加上）；預覽模式保留的頁面與動畫的影格（M12）
    "thumbnail_memory_limit_mb": 128,  // 縮圖快取的記憶體上限（MB）：64, 128, 256, 512, 1024, 2048, 4096；縮圖模式與頁面滑桿的縮圖
    "preload_pages": 3,                // 預載目前這一頁的前後各幾頁（0–10）；0 = 不預載
    "enable_disk_cache": false         // 縮圖的磁碟快取（延後到 M9 之後評估）
  },
  "performance": {
    "thread_count": 0,                 // 解碼的執行緒數（0–64）；0 = 依 CPU 核心數自動決定
    "read_thread_count": 2,            // 讀取檔案的執行緒數（1–8），依順序讀；收藏在 HDD 時 1–2 較快
    "image_quality": "high",
    "max_image_megapixels": 100        // 像素上限（百萬像素，10–1000）：超過的圖片不解碼，回報「超過像素上限」
  },
  "diagnostics": {
    "log_level": "info",               // "debug", "info", "warning"
    "max_log_files": 10,               // 保留的記錄檔數量
    "show_debug_overlay": false,       // 預覽模式的除錯覆蓋層（F12 切換）：每頁的讀取、解碼、縮放耗時、翻頁延遲、預載與快取
    "write_crash_dump": true           // 當機時寫出 minidump（Windows，M10）
  },
  "keyboard_shortcuts": {
    "global": {
      "quit": "Ctrl+Q",
      "toggle_fullscreen": "F11",
      "open_file": "Ctrl+O",
      "open_folder": "Ctrl+Shift+O",
      "settings": "Ctrl+,",
      "toggle_thumbnail_mode": "1",    // 1 縮圖、2 預覽、3 閱讀模式（M14 驗收時負責人提出；原本 1 是預覽模式、2 是縮圖模式）
      "toggle_preview_mode": "2",
      "toggle_reading_mode": "3",
      "go_back": "Alt+Left",
      "go_forward": "Alt+Right",
      "go_up": "Backspace",
      "refresh": "F5",
      "show_image_info": "Ctrl+I",
      "show_error_list": "Ctrl+E",
      "toggle_debug_overlay": "F12",
      "copy_image": "Ctrl+Shift+C",    // 複製到剪貼簿（圖片）；M6.5 起 Ctrl+C 是檔案的複製
      "cut": "Ctrl+X",
      "copy": "Ctrl+C",
      "paste": "Ctrl+V",
      "undo": "Ctrl+Z",
      "show_in_explorer": "Ctrl+Shift+E",
      "open_externally": "",           // 預設不指定
      "move_to_trash": "Delete",
      "rename": "F2"
    },
    "preview_mode": {
      "next_image": "Right",           // 下一頁（不受閱讀方向影響）
      "previous_image": "Left",        // 上一頁
      "page_down": "Space",            // 往下一個畫面：頁面比視窗大時先捲動，到底時翻到下一頁
      "page_up": "Shift+Space",
      "scroll_down": "Down",
      "scroll_up": "Up",
      "first_image": "Home",
      "last_image": "End",
      "go_to_page": "Ctrl+G",
      "next_folder": "Ctrl+Right",     // 下一個資料夾（不受閱讀方向影響）
      "previous_folder": "Ctrl+Left",
      "toggle_control_bars": "Tab",    // 顯示或隱藏控制列
      "rotate_clockwise": "R",
      "rotate_counterclockwise": "Shift+R",
      "zoom_in": "Ctrl+=",
      "zoom_out": "Ctrl+-",
      "zoom_fit": "Ctrl+0",
      "zoom_original": "Ctrl+1",
      "input_zoom": "",                // 直接輸入比例（指定比例）：預設不指定（M14）
      "toggle_double_page": "D",
      "shift_page_pairing": "Shift+D", // 位移一頁：在目前這一組的第一頁前面插入空白頁，再按一次取消
      "shift_page_pairing_after": "Ctrl+Shift+D", // 位移一頁：在目前這一組的第一頁後面插入空白頁（M13-01）
      "toggle_first_page_single": "C", // 封面單頁（M13-02）
      "toggle_wide_page_single": "W",  // 橫向圖片單獨顯示（M13-02）
      "switch_display_mode": "M",
      "switch_interpolation": "I",
      "toggle_animation": "P",         // 動畫的播放／暫停（M12）
      "next_frame": ".",               // 動畫的下一格
      "previous_frame": ",",           // 動畫的上一格
      "speed_up_animation": "]",       // 加快動畫的播放速度
      "slow_down_animation": "[",      // 減慢動畫的播放速度
      "reset_animation_speed": "\\",  // 動畫的播放速度重設為 1×（M12 驗收時加入）
      "toggle_animation_autoplay": "", // 動畫的自動播放、循環播放：預設不指定（M13-03）
      "toggle_animation_loop": ""
    },
    "thumbnail_mode": {
      "select_next": "Right",
      "select_previous": "Left",
      "select_up": "Up",
      "select_down": "Down",
      "open_selected": "Return",       // Qt 中主鍵盤的 Enter 鍵是 Return，"Enter" 指數字鍵盤的 Enter
      "select_all": "Ctrl+A",
      "increase_size": "Ctrl+=",
      "decrease_size": "Ctrl+-"
    },
    "reading_mode": {
      "scroll_down": "Down",
      "scroll_up": "Up",
      "page_down": "Space",            // 往下一個畫面（PageDown 固定也是）
      "page_up": "Shift+Space",
      "next_image": "Right",           // 下一頁、上一頁：捲到那一頁的頂端（M14）
      "previous_image": "Left",
      "scroll_to_top": "Home",
      "scroll_to_bottom": "End",
      "go_to_page": "Ctrl+G",
      "next_folder": "Ctrl+Right",
      "previous_folder": "Ctrl+Left",
      "switch_interpolation": "I",
      "zoom_in": "Ctrl+=",             // 頁面寬度加寬、減窄一級，回到 100%（M14）
      "zoom_out": "Ctrl+-",
      "zoom_fit": "Ctrl+0",
      "switch_display_mode": "M",      // 頁面寬度：符合視窗寬度的百分比與原始大小切換（M14 驗收時負責人提出）
      "input_zoom": "",                // 直接輸入頁面寬度：預設不指定（M14）
      "toggle_control_bars": "Tab"     // 顯示或隱藏控制列（M14）
    }
  }
}
```

**快速鍵說明**：
- **global**：全域快速鍵，任何模式下都有效
- **preview_mode**：預覽模式專用
- **thumbnail_mode**：縮圖模式專用
- **reading_mode**：閱讀模式專用
- 每個快速鍵都可以由使用者自訂；固定的按鍵除外：縮圖模式中數字鍵盤的 Enter（開啟），預覽模式的 Esc（回到縮圖模式，全螢幕時先離開全螢幕）、PageDown、PageUp（下一頁、上一頁），閱讀模式的 Esc（同預覽模式）、PageDown、PageUp（往下、往上一個畫面，M14）
- 模式快速鍵不可與全域快速鍵重複；不同模式之間可以重複（見「快速鍵管理系統」）
- 支援組合鍵：Ctrl、Shift、Alt、Meta；macOS 上 Qt 會把 Ctrl 對應到 Command 鍵、Meta 對應到 Control 鍵
- 支援特殊鍵：F1–F12、Home、End、PageUp、PageDown、Space 等
- 設定檔以 `QKeySequence::PortableText` 格式儲存

#### 7.3 設定介面（SettingsDialog）

- 頁簽：通用（語言、主題、字體大小；M14 驗收時由「外觀」改名，加上開啟資料夾、開啟圖片）、縮圖、預覽（M7：顯示方式、閱讀方向、滑鼠、翻過最後一頁時、滑桿的縮圖、控制列的隱藏；M11：內插演算法；M13：雙頁顯示、封面單頁、橫向圖片單獨顯示）、動畫（M12 驗收時負責人提出：播放速度、同時解碼的格數、解碼跟不上時、自動播放、循環播放；M13：雙頁時）、閱讀（M14：頁面寬度、頁與頁的間距、平滑捲動、控制列的隱藏）、檔案操作、快速鍵（`ShortcutsPage`，見「快速鍵管理系統」）、進階；之後的節點在用到時加上
- 只在特定範圍生效的設定放在那個頁簽，兩個模式都用到的才放在「進階」（M9.5 驗收通過時負責人決定）：縮圖快取的上限在「縮圖」；頁面快取的上限與預載的頁數在「預覽」；刪除方式在「檔案操作」。「進階」是讀取與解碼的執行緒數、像素上限（全部的解碼都適用：縮圖、頁面、複製到剪貼簿）、壓縮檔內的檔名、記錄、除錯覆蓋層與當機時寫出傾印檔（只在 Windows 顯示，M10）
- 改了立即套用，只有「關閉」按鈕：寫入 `Settings` 並通知主視窗，主視窗只套用改變的部分（主題會重新排版整個介面）；介面的字體大小例外，關閉設定時才套用，設定對話框不會在調整時跟著變大；0.5 秒後存檔，連續改變只存一次，結束程式時立即存檔。每次改變寫入記錄檔（設定的名稱與新的值）
- `Settings` 的寫入函式把值限制在有效的範圍內，之後讀出的一定是寫入的值
- 數字的設定（字體大小除外）以滑桿在固定的級距間選擇，不直接輸入；級距集中在 `core/SettingSteps`，縮圖面板的 Ctrl+滾輪 也用同一組。拖動時只更新旁邊的值，放開或以方向鍵調整時才套用；settings.json 中不在級距上的值仍然有效，滑桿停在最接近的一級並顯示實際的值
- 字體大小是數字方塊（8–32 點，最小值顯示「依系統」）；縮圖頁簽的「名稱的字體大小」相同（最小值顯示「與介面相同」），按 Enter 或離開方塊時立即套用
- 每個頁簽有「還原預設值」，把那一頁的設定改回預設值（快速鍵頁簽是「全部重設」）
- 對話框沒有預設按鈕：在文字框、數字方塊按 Enter 只套用輸入的值，不會按下任何按鈕；Esc 或「關閉」關閉對話框
- 執行中套用：主題、縮圖大小、名稱與其字體大小、讀取與解碼的執行緒數（`TaskScheduler::SetThreadCount()`）、縮圖快取與頁面快取的上限（變小時立即丟掉最久沒用到的）、預載的頁數、除錯覆蓋層、像素上限、記錄等級、檔案操作的設定。語言與保留的記錄檔數量在重新啟動後生效，旁邊註明；關閉設定時，若這次改了這兩項而且與執行中的不同，詢問是否立即重新啟動（M6.5 驗收時加入）

#### 7.4 只開一個視窗（SingleInstance）

功能見「開啟方式」。同一個資料位置只有一個程式執行，設定與閱讀歷史只有一個程式寫入：

- 名稱由資料位置（設定檔所在的資料夾）產生：`tsuzuku-` 加上路徑的 SHA-256 前 16 個字元（Windows 上不分大小寫與斜線的方向）。可攜版與安裝版的資料位置不同，可以同時執行
- 啟動時，在建立記錄檔之前先以 `QLocalSocket` 連線：有程式在執行時交出路徑（一行 JSON：協定版本與完整路徑），對方回答「ok」後結束，不會多出記錄檔，也不會因為輪替刪掉舊的記錄檔。對方 3 秒沒有回應時自己開啟視窗，並寫入記錄檔
- 沒有程式在執行時以 `QLocalServer` 等待連線，只接受同一個使用者（`UserAccessOption`）。Windows 的 `QLocalServer` 允許多個程式以同一個名稱等待（具名管道可以有多個執行個體），因此另以同名的 mutex（`Local\`，每個登入的工作階段各自一份）確保只有一個，程式結束（包括當機）時由 Windows 釋放；Linux、macOS 也不能只靠 socket 檔案：Qt 以 `UserAccessOption` 在別處建立 socket 再改名放上，會蓋掉已在等待連線的程式的檔案，因此以同名的鎖定檔（`QLockFile`，暫存資料夾）確保只有一個；程式結束（包括當機）後，鎖定檔依程序編號判斷已失效，不以時間判斷（程式可能開著好幾天）。取得名稱後，留下的 socket 檔案一定是當機的程式留下的，直接刪除。關閉時先停止等待連線再放開名稱：Qt 關閉時會刪除該路徑的 socket 檔案，那時可能已是下一個程式的
- 名稱被佔住卻沒有等待連線時（同時啟動的另一個還在準備，或正在關閉的程式），每 0.2 秒再試一次交出或取得名稱，共 6 次
- 交出後沒有得到回答的路徑不再重送；已在執行的程式之後讀到時也不開啟（新啟動的已經放棄等待、自己開啟視窗；Windows 上那個要求根本收不到，其他平台回答送不出去時略過並寫入記錄檔），同樣的路徑不會開兩次
- 程式關閉時（事件迴圈結束後）立即放開名稱，之後啟動的不必等它結束（設定已在關閉視窗時存檔）
- 收到時以命令列相同的規則開啟，視窗恢復並帶到最前面；Windows 不讓背景程式自己搶到前面，由新啟動的程式先呼叫 `AllowSetForegroundWindow()`
- `--screenshot`、`--help`、`--version` 與命令列有錯誤時不使用：截圖檢查不會把路徑交給開著的程式，也不會佔住名稱
- 使用 Qt Network 模組（`QLocalServer`、`QLocalSocket`）

### 8. 快速鍵管理系統（KeyboardShortcutManager）

**設計目標**：
- 全域與各模式分別設定快速鍵
- 快速鍵衝突偵測
- 動態綁定與解除綁定
- 視覺化的快速鍵設定介面

**以 Qt 實作**：
- 按鍵組合以 `QKeySequence` 表示：設定檔用 `toString(QKeySequence::PortableText)`／`fromString()` 轉換，介面上顯示用 `NativeText`；macOS 上 Qt 會自動把 Ctrl 對應到 Command 鍵，不需要自行處理
- 每個（情境, 動作）對應一個 `QAction`：全域動作加到主視窗（`Qt::WindowShortcut`）；模式動作加到該模式的面板（`Qt::WidgetWithChildrenShortcut`），只在該面板取得焦點時有效
- 原設計的 `HandleKeyEvent()` 與 `RegisterActionHandler()` 由 `QAction::triggered` signal 取代
- 衝突規則：
  - 同一情境內不可重複
  - 模式情境不可與全域情境重複：兩者同時有效時，Qt 會判定為 ambiguous，兩個都不會觸發
  - 不同模式之間可以重複（例如預覽與閱讀模式都以 Ctrl+G 跳到指定頁）
- 快速鍵錄製使用 `QKeySequenceEdit`

**核心介面設計**：
```cpp
// KeyAction.h
enum class KeyAction {
    // 全域
    Quit,
    ToggleFullscreen,
    OpenFile,
    OpenFolder,
    Settings,
    TogglePreviewMode,
    ToggleThumbnailMode,
    ToggleReadingMode,
    GoBack,
    GoForward,
    GoUp,
    Refresh,
    ShowImageInfo,          // 圖片資訊
    ShowErrorList,          // 錯誤清單
    ToggleDebugOverlay,     // 除錯覆蓋層
    CopyImage,              // 複製圖片到剪貼簿
    ShowInExplorer,         // 在檔案總管中顯示
    OpenExternally,         // 以外部程式開啟
    MoveToTrash,            // 移到資源回收筒

    // 預覽模式（部分動作也用於閱讀模式）
    NextImage,              // 下一頁（不受閱讀方向影響；閱讀模式：捲到下一頁的頂端）
    PreviousImage,
    FirstImage,
    LastImage,
    GoToPage,               // 跳到指定頁（也用於閱讀模式）
    NextFolder,             // 下一個資料夾（也用於閱讀模式）
    PreviousFolder,
    ToggleControlBars,      // 顯示或隱藏控制列（也用於閱讀模式）
    RotateClockwise,
    RotateCounterclockwise,
    ZoomIn,                 // 放大、縮小、符合視窗（閱讀模式：頁面寬度）
    ZoomOut,
    ZoomFit,
    ZoomOriginal,
    InputZoom,              // 直接輸入比例（預覽模式）或頁面寬度（閱讀模式）（M14）
    ToggleDoublePage,
    ShiftPagePairing,       // 位移一頁：在前面插入空白頁（修正雙頁配對錯位）
    ShiftPagePairingAfter,  // 位移一頁：在後面插入空白頁（M13-01）
    ToggleFirstPageSingle,  // 封面單頁、橫向圖片單獨顯示（M13-02）
    ToggleWidePageSingle,
    SwitchDisplayMode,
    SwitchInterpolation,
    ToggleAnimation,        // 動畫的播放／暫停（M12）
    NextFrame,              // 動畫的下一格、上一格
    PreviousFrame,
    SpeedUpAnimation,       // 動畫的播放速度：加快、減慢、重設為 1×
    SlowDownAnimation,
    ResetAnimationSpeed,
    ToggleAnimationAutoplay,  // 動畫的自動播放、循環播放（M13-03）
    ToggleAnimationLoop,

    // 縮圖模式
    SelectNext,
    SelectPrevious,
    SelectUp,
    SelectDown,
    OpenSelected,
    SelectAll,
    IncreaseSize,
    DecreaseSize,

    // 閱讀模式（捲動與往下、往上一個畫面也用於預覽模式）
    ScrollDown,
    ScrollUp,
    PageDown,
    PageUp,
    ScrollToTop,
    ScrollToBottom
};

enum class KeyContext {
    Global,
    PreviewMode,
    ThumbnailMode,
    ReadingMode
};

struct ShortcutConflict {
    KeyContext context;
    KeyAction action;
};

// KeyboardShortcutManager.h
class KeyboardShortcutManager : public QObject {
    Q_OBJECT
public:
    // 不用 singleton：由主視窗建立並持有，測試各自建立
    explicit KeyboardShortcutManager(QObject* parent = nullptr);

    // 套用 settings.json 中改寫的快速鍵（keyboard_shortcuts）；不合法或衝突的改回預設值，
    // 回傳的警告寫入記錄檔。先全部套用再檢查衝突，兩個快速鍵互換也能成立
    QStringList LoadFromSettings(const QJsonObject& shortcuts);
    // 存回 settings.json：只含與預設不同的快速鍵（清除的存為空字串）；設定的快速鍵頁簽使用（M6）
    QJsonObject SaveToSettings() const;

    // 建立帶有快速鍵的 QAction（快速鍵改變時跟著更新）；全域動作加到主視窗、
    // 模式動作加到該模式的面板（QWidget::addAction()）
    QAction* CreateAction(KeyContext context, KeyAction action, QObject* parent);

    // 綁定與解除綁定
    bool BindShortcut(KeyContext context, KeyAction action, const QKeySequence& sequence);
    void UnbindShortcut(KeyContext context, KeyAction action);

    // 查詢
    QKeySequence GetShortcut(KeyContext context, KeyAction action) const;
    std::optional<KeyAction> GetAction(KeyContext context, const QKeySequence& sequence) const;
    // 預設值：快速鍵頁簽以粗體標出改過的快速鍵、重設單一快速鍵時使用
    static QKeySequence GetDefaultShortcut(KeyContext context, KeyAction action);

    // 衝突偵測：模式情境會一併檢查全域情境；全域情境會檢查所有模式
    QList<ShortcutConflict> GetConflicts(KeyContext context, const QKeySequence& sequence,
                                         std::optional<KeyAction> exclude = std::nullopt) const;

    // 重設為預設值
    void ResetToDefaults();
    void ResetContext(KeyContext context);

    // 取得某個情境的所有快速鍵
    std::map<KeyAction, QKeySequence> GetAllShortcuts(KeyContext context) const;

signals:
    void ShortcutChanged(KeyContext context, KeyAction action);

private:
    struct Binding {
        QKeySequence sequence;
        QAction* action = nullptr;  // 由 owner 擁有
    };
    std::map<KeyContext, std::map<KeyAction, Binding>> bindings_;
};
```

**使用範例**：
```cpp
// 初始化（主視窗的成員）
KeyboardShortcutManager shortcuts;
shortcuts.LoadFromSettings(settings.GetKeyboardShortcuts());

// 全域動作：加到主視窗
QAction* quit = shortcuts.CreateAction(KeyContext::Global, KeyAction::Quit, main_window);
main_window->addAction(quit);
QObject::connect(quit, &QAction::triggered, qApp, &QCoreApplication::quit);

QAction* fullscreen = shortcuts.CreateAction(KeyContext::Global, KeyAction::ToggleFullscreen, main_window);
QObject::connect(fullscreen, &QAction::triggered, main_window, &MainWindow::ToggleFullscreen);

// 模式動作：加到預覽面板，只在預覽面板取得焦點時有效
QAction* first = shortcuts.CreateAction(KeyContext::PreviewMode, KeyAction::FirstImage, preview_panel);
QObject::connect(first, &QAction::triggered, preview_panel, &PreviewPanel::FirstImage);

// 自訂快速鍵
const QKeySequence sequence = QKeySequence::fromString(QStringLiteral("Ctrl+Home"));
if (shortcuts.GetConflicts(KeyContext::PreviewMode, sequence).isEmpty()) {
    shortcuts.BindShortcut(KeyContext::PreviewMode, KeyAction::FirstImage, sequence);
}
```

**快速鍵設定介面**（設定對話框的「快速鍵」頁簽：編輯、錄製、衝突偵測與重設在第一階段的 M6，匯入與匯出、搜尋在第四階段）：
```cpp
class ShortcutsPage : public QWidget {
    Q_OBJECT
public:
    explicit ShortcutsPage(KeyboardShortcutManager& shortcuts, QWidget* parent = nullptr);

    // 情境與動作的名稱（翻譯過的）；之後的節點加入動作時在這裡加上名稱
    static QString ContextText(KeyContext context);
    static QString ActionText(KeyAction action);

signals:
    void ShortcutsChanged();  // 設定對話框據此把改過的快速鍵寫回設定

private:
    QTreeWidget* tree_;         // 依情境分組的動作與目前的快速鍵（只列出已經有作用的動作）
    QKeySequenceEdit* edit_;    // 錄製快速鍵（只接受一組按鍵）
    QLabel* conflict_;          // 衝突的說明，旁邊是「取代」按鈕
    QKeySequence pending_;      // 等待「取代」的快速鍵

    void TryBind(const QKeySequence& sequence);  // 沒有衝突時套用，有衝突時說明
    void OnReplace();
    void OnClear();
    void OnReset();
    void OnResetAll();
};
```

**快速鍵設定介面特性**：
- 分類顯示：依情境分組（全域、縮圖模式；預覽、閱讀模式在實作那些模式時加入）
- 即時衝突偵測：輸入快速鍵時立即檢查，說明與哪個動作衝突，可以選擇「取代」（另一個動作改為沒有快速鍵）；檢查也包括還沒列出的情境的預設快速鍵
- 快速鍵錄製：點選輸入框後按下組合鍵，即自動填入（`QKeySequenceEdit`）
- 清除、重設單一快速鍵，或全部重設
- 改了立即生效，存回 settings.json（只存與預設不同的；這個版本不認得的項目，例如較新的版本寫入的，原樣保留）
- 匯入／匯出（JSON 格式）與搜尋：第四階段

**跨平台**：
- Windows／Linux：以 Ctrl 為主要修飾鍵
- macOS：Qt 自動把 Ctrl 對應到 Command 鍵
- 各平台的鍵盤配置差異由 Qt 處理

### 9. 錯誤處理與診斷（Diagnostics）

MangaMeeyaCE 與 Honeyview 遇到錯誤時都無法偵錯，這是本專案要解決的主要問題之一。

**設計目標**：
- 任何讀取失敗都看得到：哪個檔案、在哪個階段、什麼原因
- 錯誤只影響單一檔案，不中斷瀏覽，也不讓程式當掉
- 留下足夠的記錄，事後可以追查（包括當機）
- 速度問題也能追查：每頁的讀取、解碼、縮放耗時

**錯誤資訊**：
```cpp
// 一次讀取失敗的完整資訊
struct LoadError {
    enum class Stage {
        Read,     // 讀取檔案或壓縮檔項目
        Decode,   // 解碼
        Scale     // 縮放
    };

    // 原因的分類：介面依此顯示翻譯過的原因，解碼檢查工具依此統計（M4）
    enum class Reason {
        ReadFailed,         // 讀不到檔案：見 read_error
        UnknownFormat,      // 檔頭不屬於任何圖片格式
        UnsupportedFormat,  // 認得但此版本不解碼（HEIC）
        TooLarge,           // 超過像素上限，或檔案太大
        Corrupt,            // 解碼器拒絕這份資料
        OutOfMemory,
        Other,
    };

    VfsPath path;             // 例如 D:/漫畫/第01卷.zip 裡的 003.jpg
    Stage stage;              // 失敗的階段
    Reason reason;            // 原因的分類
    QString detected_format;  // 依檔頭判斷的實際格式（可能與副檔名不同）
    QString decoder;          // 使用的解碼器與版本，例如 libjpeg-turbo 3.2.1、Qt 6.12.0
    QString message;          // 底層函式庫的錯誤訊息（英文），例如 tj3GetErrorStr() 的內容
    std::optional<VfsError> read_error;  // 讀取階段：VFS 回報的原因
    QDateTime time;           // 發生時間
};

// 收集目前位置的讀取錯誤，提供給縮圖提示、錯誤佔位畫面與錯誤清單
class ErrorCenter : public QObject {
    Q_OBJECT
public:
    void Report(const LoadError& error);  // 可從背景執行緒呼叫
    QList<LoadError> GetErrors() const;   // 目前位置的所有錯誤
    void Clear();                         // 切換位置時清除

signals:
    void ErrorReported(const LoadError& error);  // 通知 UI 更新
};
```

**錯誤呈現**：
- 縮圖模式：錯誤圖示 + 檔名，滑鼠停留時顯示原因
- 預覽、閱讀模式：錯誤佔位畫面，顯示檔案路徑、格式與原因，可一鍵複製
- 錯誤清單（M10）：不擋住主視窗的對話框（Ctrl+E），跟著目前的位置，列出目前資料夾或壓縮檔中讀取失敗的圖片、無法開啟的壓縮檔與資料夾、無法解碼的檔名；開著時以最低的優先順序在背景產生其餘項目的縮圖，找出全部的錯誤（同時只讀幾個檔案，讀好的檔案不在記憶體中堆積；做好的縮圖只在快取放得下時才留下，不擠掉看得到的；回到檢查過的資料夾時，已知的錯誤照樣列出）。可以複製選取的或全部的內容（欄位以 Tab 分隔），方便回報或比對；雙擊一列選取那個項目。狀態列有錯誤時顯示錯誤數，點一下開啟錯誤清單
- 壓縮檔內無法解碼的檔名：在錯誤清單中顯示原始位元組（十六進位）與解碼用的編碼
- 損毀或被截斷的檔案：解碼器能解出部分內容時，盡量顯示，並標示警告（見「圖片載入器」）

**圖片資訊**（M10）：
- 顯示檔案路徑、大小、實際格式（以及是否與副檔名一致）、尺寸、色彩空間、位元深度、ICC 設定檔、EXIF 方向、使用的解碼器與解碼耗時；可以複製
- 動畫加上影格數、依檔案的播放次數與 1× 時一輪的時間（M12）
- 不擋住主視窗的對話框（Ctrl+I），跟著目前的圖片（縮圖模式的目前項目、預覽模式的頁面）；在背景以完整的大小重新讀取與解碼，兩個模式的內容一致

**環境資訊**（「關於」與診斷資訊）：
- Qt 與各解碼函式庫的版本，以及 Qt 可用的圖片外掛
- 目前是否為可攜模式，以及各個資料位置

**日誌**：
- 以 `QLoggingCategory` 分類，例如 `tsuzuku.image`、`tsuzuku.archive`、`tsuzuku.vfs`、`tsuzuku.cache`、`tsuzuku.ui`
- 寫入記錄檔並輪替（保留最近 N 份），選單提供「開啟記錄檔資料夾」
- 可在設定中，或以命令列參數 `--verbose` 開啟除錯等級；也支援 Qt 的 `QT_LOGGING_RULES` 環境變數
- 解碼器回報的警告（例如 libjpeg-turbo 對損毀資料的警告）也寫進同一份日誌

**效能診斷**：
- 每頁記錄讀取、解碼、縮放的耗時與快取是否命中，寫入除錯等級的日誌；縮放註明內插演算法與縮放的範圍（M11）。翻頁延遲（從翻頁到新的一頁畫好）也是，例如 `Page shown in 3.6 ms (cache): <路徑>`
- 動畫開始時記錄影格數與影格保留的方式（全部保留與記憶體，或邊播邊解碼），停止時記錄解碼了幾格、平均與最長的解碼時間、平均的縮放時間、等待的次數與時間（M12）
- 可開啟除錯覆蓋層（F12，`diagnostics.show_debug_overlay`），在預覽區的左上角即時顯示這些數據，以及前後頁的預載狀態、頁面快取與縮圖快取的用量（M8）。縮放寫出演算法，例如「縮放（Lanczos）12.3 ms」，「自動」寫出它選的演算法，只縮放看得到的部分時加上那部分的大小（M11）。動畫加上一列：第幾格、保留的方式與記憶體、是否來自快取、最近一格的解碼與縮放時間、播放中等待的次數與時間（M12）。雙頁時兩頁依頁碼的順序各自列出，翻頁時間後面是兩頁各自的來源（讀取、快取），兩個動畫各一列，另外顯示已讀了幾頁的尺寸（M13）
- 用於和 MangaMeeyaCE、Honeyview 的效能比較（見「成功指標」）

**當機處理**：
- Windows：攔截未處理的例外（`SetUnhandledExceptionFilter`），以及 `abort()`、沒有攔截的 C++ 例外、呼叫純虛擬函式、C 執行階段的無效參數；由啟動時預先建立的執行緒寫出 minidump（DbgHelp 的 `MiniDumpWriteDump()`），在記錄檔最後寫一行原因（M10）。程式中的其他模組可能換掉未處理例外的處理常式（例如輸入法小狼毫在視窗取得焦點時），當機就不會寫出傾印檔：主視窗在焦點改變後、寫傾印檔的執行緒每秒，發現被換掉就放回來（M10-02）
- 傾印檔放在記錄檔的資料夾（`tsuzuku-<日期時間>.dmp`，約 0.3～1.2 MB：各執行緒的堆疊與它們指向的記憶體），保留最近 5 個；當機時另外寫一個 `crash.txt`，下次啟動時讀取，以提示告知，點掉為止。測試用的當機：隱藏的命令列選項 `--crash access|stack|abort|exception`，分析的方式見 [BUILD.md](BUILD.md) 的「分析當機的傾印檔」
- 發布版產生除錯符號（例如以 RelWithDebInfo 建置），並保存每個版本的 PDB，才能分析 minidump
- macOS、Linux：先依賴系統的當機報告；跨平台方案（如 Crashpad）視需要再評估

## 效能最佳化策略

### 1. 記憶體管理

**智慧快取**：
- 以 LRU 演算法自動清理
- 監控系統記憶體壓力
- 快取上限可設定
- 以 `QImage::sizeInBytes()` 計算實際用量

**大圖片**：
- 解碼前檢查像素上限（見「圖片載入器」）
- JPEG、WebP 需要縮小顯示時，在解碼時直接縮小，不必先解出完整尺寸
- 其他格式必須完整解碼。很長的條漫（例如 800×80,000 像素，約 250 MB）會讓記憶體用量暴增；若成為問題，再改為分段解碼與顯示

### 2. 多執行緒載入

```cpp
// 背景工作：
// - 列出資料夾、建立壓縮檔索引
// - 壓縮檔解壓縮
// - 圖片解碼
// - 縮圖產生
// - 預載、讀取頁面尺寸

class TaskScheduler {
    // 兩組執行緒（各一個 QThreadPool），優先權較低，捲動與繪製不受影響：
    //   讀取檔案：performance.read_thread_count 個（預設 2），依順序讀（HDD 不必在很多檔案之間來回移動讀寫頭）
    //   解碼：performance.thread_count 個（0 = QThread::idealThreadCount()）
    // 執行中可以改變執行緒數（SetThreadCount()，設定介面使用）：等待中的工作在新的執行緒開始，
    // 減少時執行中的工作照常做完
    // 依優先順序排程：目前頁 > 預載 > 縮圖 > 背景（錯誤清單開著時檢查其餘的項目，M10）；
    // 同一優先順序依送出的順序
    // 每個工作屬於一個 job，帶一個取消的標記（TaskToken）：讀完交給解碼的接續工作共用它，
    // 翻頁或捲動後取消一次，兩者都不做；還沒開始的在取出時略過，已經開始的在步驟之間檢查
    // 結果由工作自己排進 UI 執行緒（QMetaObject::invokeMethod）
};
```

### 3. 繪製最佳化

- 背景執行緒完成解碼與縮放，GUI 執行緒只做 1:1 繪製
- 只繪製可見區域
- 縮小顯示時，JPEG、WebP 在解碼時直接縮小，降低解碼成本
- 解碼器直接寫入 `QImage` 的記憶體，不另外複製像素

### 4. 導覽與壓縮檔

- `Vfs` 快取最近列出的資料夾清單，同層切換不必重新掃描上一層
- `ArchiveBackend` 保留最近使用的已開啟壓縮檔，縮圖模式顯示大量壓縮檔封面時不必重複開啟；閒置約 10 秒就關閉

## 跨平台編譯設定

### 相依套件管理

- **解碼函式庫、libzip、libarchive**：以 vcpkg manifest（`vcpkg.json`）管理，`builtin-baseline` 固定版本，三個平台與 CI 使用相同的版本。vcpkg 要以 git clone 取得（`builtin-baseline` 必須在 vcpkg 的 git 歷史中找得到），並以環境變數 `VCPKG_ROOT` 指定位置
- **Qt**：使用官方線上安裝程式或 aqtinstall（用 vcpkg 編譯 Qt 非常耗時）
- **`CMakePresets.json`**：定義各平台的設定（產生器、建置資料夾、vcpkg toolchain、triplet），VS Code、Visual Studio、CLion 共用。Qt 的安裝路徑等個人設定放在 `CMakeUserPresets.json`（不進版控，`.gitignore` 已排除）：繼承 `windows-debug` 等設定，再加上 `CMAKE_PREFIX_PATH`。CI 則由安裝 Qt 的 action 設定環境變數
- **pkg-config**：libjxl 只提供 pkg-config 檔，沒有 CMake 設定檔；Windows 又沒有內建 pkg-config，所以由 vcpkg 編譯 pkgconf，作為建置時使用的工具（host 相依套件）

各 port 啟用的 features：

| port | features | 說明 |
|------|----------|------|
| libavif | dav1d | libavif 本身不含 AV1 解碼器，以 dav1d 解碼 |
| libjpeg-turbo、libpng、libwebp、libjxl | 預設 | libwebp 的動畫解碼（demux）包含在基本功能中 |
| libzip | 預設（bzip2、AES）＋ liblzma、zstd | 支援 ZIP 的 bzip2、xz、zstd 壓縮方式；AES 用於第五階段的密碼保護 ZIP。以 overlay（`vcpkg-ports/libzip`）更新到 1.12.1，建置時以 `LIMIT_LZMA_WINDOW` 把 LZMA、XZ 的視窗限制在 256 MiB：沒有上限時，惡意的壓縮檔可以讓 liblzma 配置到 4 GiB（M9 的模糊測試發現；vcpkg 的 port 停在 1.11.4，1.12 才有這個選項，並修正了安全公告 GHSA-m3wq-j48p-jxwh） |
| libarchive | bzip2、lzma、zstd（關閉預設 features） | 7z、TAR 常見的壓縮方式；RAR 的解壓縮是 libarchive 內建的。用不到的 crypto（OpenSSL）、xar、lz4 不編譯 |

除了 dav1d，所有 port 都是 vcpkg 官方的版本。dav1d 1.5.4 無法以 MSVC 19.52（Build Tools 2026）編譯，上游已經修正（commit `a34e0685`）但還沒發布新版，因此暫時以 overlay port（`vcpkg-ports/dav1d/`，由 `vcpkg.json` 的 `vcpkg-configuration` 指定）套用這個修正；vcpkg 的 dav1d port 收錄修正後就移除。更新 `builtin-baseline` 後，以測試圖片集確認解碼結果沒有改變（見「品質保證」）。

### 共通 CMake 設定

最低 CMake 3.22：`CMakePresets.json` 使用第 3 版格式（需要 3.21），測試的環境設定使用 `ENVIRONMENT_MODIFICATION`（需要 3.22）。各個 CMake 檔案的內容：

| 檔案 | 內容 |
|------|------|
| `CMakeLists.txt` | C++20、MSVC 的 `/utf-8`；尋找 Qt（Core、Gui、Widgets、Svg、Network、LinguistTools）與各函式庫；在 `project()` 之前關閉 vcpkg 複製 DLL 的步驟 |
| `src/CMakeLists.txt` | 靜態函式庫 `tsuzuku_core`（不連結 QtWidgets）與 `tsuzuku_ui`；介面文字的翻譯（`qt_add_translations`，.qm 內嵌在 `tsuzuku_core`）；介面的圖示（`qt_add_resources`，內嵌在 `tsuzuku_ui` 的 `:/icons`）；執行檔 `tsuzuku`，Windows 上建置後執行 windeployqt |
| `tests/CMakeLists.txt` | `tsuzuku_add_test()`：每個測試一個執行檔，輸出到 `build/<preset>/tests/`，執行時把 Qt 的 bin 加進 PATH |
| `cmake/CompilerWarnings.cmake` | `tsuzuku_enable_warnings()`：專案自己的程式碼，MSVC 以 `/W4 /WX`、GCC 與 Clang 以 `-Wall -Wextra -Wpedantic -Werror` 編譯，警告一律視為錯誤；Qt 與 vcpkg 的標頭檔不檢查 |
| `cmake/RuntimeDlls.cmake` | `tsuzuku_copy_runtime_dlls()`：連結後把 vcpkg 的 DLL 複製到執行檔旁；只編 Release 版的 triplet（CI）在 Debug 建置也複製 Release 版 |

- libjxl 只提供 pkg-config 檔，以 vcpkg 建置的 pkgconf 尋找（`PkgConfig::JXL`）；舊版 CMake 的 FindPkgConfig 不會尋找 pkgconf 這個名稱，因此先以 `find_program` 指定。pkgconf 屬於 host triplet 的工具：目標 triplet 與 host 不同時（例如 CI 的 preset），vcpkg 只有在 `VCPKG_HOST_TRIPLET` 有設定時才會把 host 的工具加入搜尋路徑，因此各平台的 preset 都明確設定（值與 vcpkg 的預設相同）
- 靜態連結的 triplet（macOS、Linux）中，libjpeg-turbo 只有 `-static` 版的 target
- vcpkg 預設在每個執行檔連結後執行 `vcpkg z-applocal` 複製 DLL。Ninja 同時執行多個時，主控台的字碼頁會停在 UTF-8，MSVC 之後輸出的 `/showIncludes` 與 Ninja 預期的系統字碼頁不符，標頭檔相依因此遺失（修改標頭檔後不會重新編譯）。所以關閉這個步驟（`VCPKG_APPLOCAL_DEPS`），改由 `tsuzuku_copy_runtime_dlls()` 以 `cmake -E copy_if_different` 複製

### Windows（10／11）

主要的開發與測試平台。

**編譯器**：MSVC，可以安裝 Visual Studio 2022 以上，或只有編譯工具的 Build Tools for Visual Studio。`CMakePresets.json` 只提供 MSVC 的設定：要產生 PDB，才能用 Visual Studio 或 WinDbg 分析 minidump（見「錯誤處理與診斷」）；Qt 提供的 MinGW 是 GCC，除錯資訊為 DWARF 格式，無法這樣分析。

**開發環境**：VS Code（CMake Tools 與 C/C++ 擴充套件）或 Visual Studio 都可以，兩者都直接使用 `CMakePresets.json`。在 VS Code 中以 C/C++ 擴充套件提供的 MSVC 偵錯器（`cppvsdbg`）除錯；只安裝 Build Tools 時，minidump 以 WinDbg 分析。

**相依套件**：
- Qt：官方線上安裝程式或 aqtinstall（MSVC 版）
- 解碼函式庫、libzip、libarchive：vcpkg（manifest 模式，triplet 為 `x64-windows`，以 DLL 連結）

**注意**：
- Qt 6 只支援 Windows 10（1809 以上）與 Windows 11
- Qt 6.12 是最後支援 Windows 10 的 Qt 版本
- 部署時以 `windeployqt` 收集 Qt 的 DLL，以及 Qt 本身需要的 plugins（例如 `platforms/qwindows.dll`）。開發時每次建置後也會自動執行 `windeployqt`，讓建置資料夾中的執行檔可以直接執行；vcpkg 的 DLL 則由 vcpkg 的 toolchain 自動複製
- vcpkg 有些 port 以 git 透過 HTTPS 下載原始碼（例如 libavif 需要的 libyuv）。如果 Git 出現憑證錯誤（常見於防毒軟體或代理伺服器攔截 HTTPS 的環境），改用 Windows 的憑證存放區：`git config --global http.sslBackend schannel`

### macOS

**目標**：只出 Apple Silicon（arm64）版。Homebrew 的相依套件只有單一架構，做 Universal Binary 必須自行編譯兩份相依套件；Apple 也已宣布 macOS 26 是最後支援 Intel Mac 的版本。

**最低版本**：macOS 13（Qt 6.11 的需求；採用 Qt 6.12 時以官方文件為準）

**部署**：以 `macdeployqt` 產生 .app 與 DMG

**相依套件的最低版本**：vcpkg 的 `arm64-osx` triplet 沒有指定最低 macOS 版本，相依套件會以建置環境的 macOS 版本為準。發布前（第六階段）要改用自訂 triplet，將 `VCPKG_OSX_DEPLOYMENT_TARGET` 設為 13.0，否則在較舊的 macOS 上可能無法執行。

### Linux

**支援的發行版**：
- Ubuntu 22.04 以上
- Fedora
- Arch Linux
- Debian 12 以上

**相依套件**：
- 發行版套件庫中的 Qt 可能太舊（例如 Ubuntu 24.04 為 Qt 6.4），開發時使用 Qt 官方安裝程式或 aqtinstall
- 解碼函式庫、libzip、libarchive 使用 vcpkg，與其他平台相同的版本
- 以 AppImage（linuxdeploy 與 linuxdeploy-plugin-qt）或 Flatpak（KDE Runtime）發布，內含 Qt，不依賴系統的 Qt 版本

### CI（GitHub Actions）

- 在 Windows、macOS、Linux 上編譯並執行單元測試，另外檢查程式碼格式；第一到第五階段只在 Windows 實機測試，其他平台靠 CI 及早發現問題
- repo 為私有時只能手動執行，在每個階段驗收時執行一次：私有 repo 的免費額度有限，macOS 又以 10 倍計算。repo 公開後再評估是否改為每次推送都執行
- 以 RelWithDebInfo 建置，相依套件以自訂的 triplet（`vcpkg-triplets/`）只編譯 Release 版，從頭編譯的時間大約減半
- Qt 以 install-qt-action 安裝；vcpkg 的二進位快取以 actions/cache 保存，縮短建置時間
- 執行方式與設定見 [BUILD.md](BUILD.md) 的「CI」

## 相依套件清單

### 必要

| 函式庫 | 版本 | 用途 | 授權 |
|--------|------|------|------|
| Qt（Core、Gui、Widgets、Svg、Network） | 6.8+（使用 6.12 LTS） | GUI 與核心基礎設施；GIF、BMP、TIFF 解碼；介面圖示（SVG）；只開一個視窗（`QLocalServer`） | LGPLv3 |
| libjpeg-turbo | 3.2.1 | JPEG 解碼 | IJG、BSD-3-Clause、zlib |
| libpng | 1.6.59 | PNG 解碼 | libpng License |
| libwebp | 1.6.0 | WebP 解碼（含動畫） | BSD-3-Clause |
| libavif、dav1d | 1.4.2、1.5.4 | AVIF 解碼 | BSD-2-Clause |
| libjxl | 0.12.0 | JPEG XL 解碼 | BSD-3-Clause |
| stb_image_resize2 | 2.51（`third_party/`，M11 加入） | 雙三次與 Lanczos 縮放 | public domain 或 MIT |
| libzip | 1.12.1 | ZIP 壓縮檔 | BSD-3-Clause |
| libarchive | 3.8.9 | RAR、7z、TAR 壓縮檔 | BSD-2-Clause |

除了 Qt 與 stb_image_resize2，版本都由 vcpkg 的 `builtin-baseline` 固定，表中是目前的版本；libzip 例外，由 overlay port 固定（見「相依套件管理」）。TIFF 需要 Qt Image Formats 模組。

### 開發用

- vcpkg：相依套件管理（manifest 模式）
- pkgconf：由 vcpkg 編譯，CMake 透過它找到 libjxl
- libFuzzer 與 AddressSanitizer：模糊測試（CI 在 Linux 上以 Clang 執行）
- Qt Test：單元測試（Qt 模組）
- Qt Linguist：多語系翻譯工具
- clang-format、clang-tidy：程式碼格式與靜態分析

## 建置工具需求

### 共通

- CMake 3.22 以上與 Ninja
- Git
- vcpkg（以 git clone 取得，並設定環境變數 `VCPKG_ROOT`）
- 支援 C++20 的編譯器

### 各平台

**Windows**：
- Visual Studio 2022 以上，或 Build Tools for Visual Studio（搭配 VS Code）；安裝「使用 C++ 的桌面開發」（內含 CMake 與 Ninja）
- 使用 VS Code 時：CMake Tools 與 C/C++ 擴充套件
- Qt 線上安裝程式或 aqtinstall（MSVC 版）

**macOS**：
- Xcode 15 以上（Apple Silicon）
- Ninja（例如 `brew install ninja`）
- Qt 線上安裝程式或 aqtinstall

**Linux**：
- GCC 11 以上或 Clang 14 以上
- Ninja，以及 vcpkg 編譯相依套件所需的系統工具（見 vcpkg 文件）
- Qt 線上安裝程式或 aqtinstall

## 開發階段規劃

第一到第五階段以 Windows 開發與實機測試，macOS、Linux 由 CI 確保可以編譯並通過單元測試；兩者的實機測試與打包在第六階段。

每個階段再分成數個驗收節點（M1、M2…），由 AI 撰寫程式、負責人驗收：各節點的範圍與目前進度見 [roadmap.md](roadmap.md)，開發與驗收的流程見 [development_process.md](development_process.md)。

### 第一階段：完成縮圖模式

**目標**：實作縮圖模式，讓使用者可以瀏覽資料夾中的圖片，並可從命令列或拖放開啟。縮圖模式是 Honeyview 缺少的功能，因此列為第一個階段。

**工作項目**：

**1.1 基礎架構**：
1. 設定 CMake 建置系統（C++20）、`vcpkg.json` 與 `CMakePresets.json`（已完成）
2. 設定 CI（GitHub Actions）：Windows、macOS、Linux 編譯並執行單元測試
3. 建立基本的 Qt Widgets 介面架構（QMainWindow + QStackedWidget）
4. 建立測試圖片集（各格式的特殊情況與損毀檔案，見「品質保證」）
5. 建立單元測試架構（Qt Test）
6. 撰寫建置說明 BUILD.md
7. 程式碼分成函式庫與執行檔，單元測試直接連結函式庫
8. AI 開發設定（見 [development_process.md](development_process.md)）：`CLAUDE.md`、在一般的命令列也能建置與測試的腳本、clang-format 設定與編譯器的警告層級、讓 AI 截圖檢查畫面的方式

**1.2 虛擬檔案系統（VFS）**：
1. 實作 VfsPath 與 VfsNode
2. 實作 IVfsBackend 與 FileSystemBackend
3. 實作 Vfs（列出、讀取、上一層與同層計算、排序、封面）
4. 實作 ContentNavigator（目前位置、瀏覽記錄、在背景列出內容）
5. 撰寫單元測試（以記憶體中的假後端測試導覽情境）

**1.3 設定、日誌與診斷**：
1. 實作 AppPaths（標準位置與可攜模式）
2. 實作設定系統（JSON 讀寫）
3. 實作日誌系統（QLoggingCategory、記錄檔輪替）
4. 實作 LoadError 與 ErrorCenter
5. 實作設定介面：以頁簽分類（外觀、縮圖、檔案操作、快速鍵、進階），改了立即套用（介面的字體大小在關閉設定時套用），每個頁簽有「還原預設值」；數字的設定（字體大小除外）以級距加滑桿選擇，不直接輸入；快速鍵頁簽可以編輯與錄製（由第四階段提前，匯入與匯出仍在第四階段）；進階頁簽有讀取與解碼的執行緒數、縮圖快取的上限、刪除時是否使用資源回收筒、像素上限與記錄的設定
6. 實作快速鍵管理系統：
   - 定義 KeyAction 與 KeyContext
   - 實作 KeyboardShortcutManager（以 QAction 承載）
   - 載入預設快速鍵
7. 實作外觀：參考 VS Code 的配色與質感（預設深色，可以選淺色或跟著系統），以及介面的圖示

**1.4 開啟方式**：
1. 命令列參數（QCommandLineParser）：開啟圖片、資料夾或壓縮檔，以及 `--verbose`
2. 拖放檔案或資料夾到視窗開啟
3. 只開一個視窗：以 `QLocalServer`／`QLocalSocket` 把開啟要求轉給已在執行的視窗；以資料位置區分，可攜版與安裝版可以同時執行

**1.5 縮圖模式**：
1. 實作 FormatSniffer 與 ImageDecoder 介面
2. 實作各格式的解碼器：JPEG、PNG、WebP、AVIF、JPEG XL，以及交給 Qt 的 GIF、BMP、TIFF（先處理靜態圖片，動畫在第三階段）
3. 實作 ImageLoader：方向（EXIF 方向、AVIF 的旋轉與鏡像）、色彩管理、像素上限與錯誤回報
4. 以測試圖片集撰寫解碼器的單元測試；CI 加入解碼器與 EXIF 解析的模糊測試
5. 實作 TaskScheduler（QThreadPool：優先順序與取消）
6. 實作 ThumbnailModel 與 ThumbnailPanel（QListView IconMode）
7. 實作延遲載入（只為可見項目送出請求，捲離時取消）
8. 產生縮圖：JPEG、WebP 在解碼時直接縮小，其他格式以 Qt 的平滑縮放縮小
9. 實作資料夾的封面顯示（壓縮檔先以系統圖示顯示，第二階段改為封面）
10. 讀取失敗的錯誤圖示與原因提示
11. 大量項目（10,000 個以上）的效能驗證
12. 實作檔案選取與互動、排序切換，以及檔案操作（在檔案總管中顯示、複製圖片到剪貼簿、以外部程式開啟、刪除：預設移到資源回收筒、重新命名）
13. 將快速鍵系統整合到縮圖模式
14. 解碼檢查工具（命令列）：解碼一個資料夾內的所有圖片，列出格式、解碼器、尺寸、耗時與錯誤，並可把解碼結果存成 PNG。用來檢查實際收藏的相容性，以及更新 vcpkg baseline 後比對解碼結果。之後加上：以縮圖（M5）、預覽模式的頁面（M8，`--page`）的方式解碼，以及頁面的內插演算法（M11，`--interpolation`），比較速度與畫質；動畫的每一格（M12，`--frames`）
15. 檔案管理：複製、剪下、貼上檔案與資料夾，以及重新命名、刪除、複製、剪下、貼上的復原（M6.5）

**交付項目**：
- Windows 版可正常執行；macOS、Linux 在 CI 上可編譯並通過單元測試
- 可瀏覽檔案系統，導覽邏輯有單元測試
- 必要格式的靜態圖片都能正確解碼，並通過測試圖片集的比對
- 縮圖模式完整實作，可瀏覽資料夾中的圖片，可排序並進行基本的檔案操作
- 可從命令列或拖放開啟；重複開啟時交給既有的視窗
- 讀取失敗的檔案會顯示原因，並寫入記錄檔
- 可攜模式、基本設定系統、快速鍵系統可運作
- 延遲載入與大量項目的效能驗證完成
- 可以用解碼檢查工具檢查實際收藏的解碼結果

---

### 第二階段：初步完成預覽模式與 ZIP 支援

**目標**：可以翻頁看圖、開啟 ZIP/CBZ，並記住最近讀過的書（閱讀歷史）。完成這個階段後，日常閱讀漫畫的基本需求就能滿足。

**工作項目**：

**2.1 預覽模式基礎**：
1. 實作 PreviewPanel 基本架構（QAbstractScrollArea）
2. 實作單頁顯示（原始大小、符合視窗寬度／高度／視窗）
3. 實作翻頁：鍵盤，以及滑鼠滾輪與點擊左半、右半（依設定）；方向鍵與點擊固定，不受閱讀方向影響
4. 實作拖曳平移、縮放（Ctrl＋滾輪，或依設定）與旋轉
5. 與 ContentNavigator 整合：看完最後一張時前往下一個資料夾或壓縮檔（可設定為回到第一張或停在最後一張）
6. 將快速鍵系統整合到預覽模式
7. 讀取失敗時的錯誤佔位畫面
8. 狀態列（頁碼、檔名、縮放比例）與跳頁（狀態列上方的頁面滑桿、跳到第 N 頁）
9. 基本的全螢幕：F11 切換，全螢幕時控制列自動隱藏，按 Esc 離開（由第四階段提前：完成第二階段後就開始日常試用，看圖時需要全螢幕）
10. 控制列的隱藏：設定中可以讓預覽模式上方、下方的控制列隱藏，滑鼠移到邊緣或按快速鍵時以浮動的方式顯示，不改變中間的版面（第一階段的階段驗收時負責人提出）
11. 拖曳頁面滑桿時顯示目標頁與前後頁的縮圖，可在設定中關閉（M7 規劃時負責人提出）
12. 預覽模式的檔案操作：在檔案總管中顯示、複製到剪貼簿、移到資源回收筒、復原刪除
13. 工具列的看圖按鈕（顯示方式、縮小、放大、全螢幕），以及設定的「預覽」頁簽（含滑鼠的選項，由 4.2-5 提前）

**2.2 快取**：
1. 實作 ImageCache（LRU 快取）
2. 實作預載策略（目前頁 ±3 頁）
3. 最佳化記憶體管理（含像素上限，以及 dav1d、libjxl 的執行緒數設定）
4. 效能測試與最佳化

**2.3 ZIP/CBZ 讀取**：
1. 實作 ArchiveReader 介面、ArchiveFactory 與 ZipReader（libzip）
2. 實作 FilenameDecoder（檔名編碼判斷與轉換）
3. 實作 ArchiveBackend，並整合到 Vfs
4. 縮圖模式顯示壓縮檔封面
5. 錯誤處理：壓縮檔損毀、不支援的壓縮方式、加密項目、檔名無法解碼，分別回報
6. 撰寫單元測試（含 Shift-JIS、Big5 檔名的測試檔）

**2.4 閱讀歷史**（M10 由閱讀進度簡化，負責人決定）：
1. 實作 ReadingHistory：最近 10 個以預覽、閱讀模式開啟的資料夾或壓縮檔，與各自上次看的頁面
2. 選單列的「閱讀歷史」：點一下以預覽模式開啟上次看的那一頁
3. 翻頁後延遲寫入，切換位置與結束程式時立即寫入
4. 縮圖模式中，最後讀的那一本標示讀到第幾頁

**2.5 診斷工具**：
1. 圖片資訊對話框
2. 錯誤清單（M10 改為不擋住主視窗的對話框）
3. 效能計時（讀取、解碼、縮放）與除錯覆蓋層
4. Windows 當機傾印（minidump）

**2.6 鍵盤操作與切換資料夾**（M9 驗收時負責人提出，M9.5）：
1. 縮圖模式以 Ctrl＋← → 切換同一層的資料夾或壓縮檔，每一個都停
2. 跳頁改為以鍵盤操作頁面滑桿（Ctrl+G 或點頁碼），顯示與拖曳時相同的縮圖；取代跳頁的對話框
3. 切換資料夾時不跳過沒有圖片的資料夾或壓縮檔，兩個模式相同；預覽模式到達沒有圖片的資料夾時回到縮圖模式
4. 提示訊息改為在右下角以 toast 顯示，取代狀態列的提示與預覽模式畫面上的提示（M9.5 驗收時負責人提出）
5. 設定的「進階」頁簽中只在特定範圍生效的項目，移到對應的頁簽（M9.5 驗收通過時負責人提出）

**交付項目**：
- 預覽模式可翻頁看圖，支援 4 種單頁顯示方式；狀態列顯示頁碼，可用滑桿或輸入頁碼跳頁，拖曳滑桿時看得到前後頁的縮圖
- 可以全螢幕看圖（F11 切換，Esc 離開）
- 滑鼠滾輪與點擊翻頁依設定運作
- 可開啟 ZIP/CBZ，日文（Shift-JIS）與中文（Big5）檔名正確顯示
- 縮圖模式顯示壓縮檔封面
- 可以從一個壓縮檔直接翻到同資料夾的下一個壓縮檔
- 從選單列的閱讀歷史回到最近讀過的書，從上次看的那一頁繼續；縮圖上看得到最後讀的那一本讀到第幾頁
- 快取運作正常、翻頁流暢，記憶體用量在合理範圍內
- 圖片資訊、錯誤清單、效能計時與當機傾印可用

---

### 第三階段：完成預覽模式

**目標**：完成預覽模式的進階功能。

**工作項目**：

**3.1 內插功能**：
1. 實作 Resampler；把 stb_image_resize2 放進 `third_party/`，並記錄來源版本
2. 實作 4 種內插演算法，以及預設的「自動」（見「技術選型」的「縮放」）：
   - 自動：縮小用 Qt 的平滑縮放，放大用雙三次
   - Nearest-Neighbor（最近鄰）：Qt
   - Bilinear（雙線性）：Qt 的平滑縮放
   - Bicubic（雙三次）：stb_image_resize2 的 Catmull-Rom
   - Lanczos（Lanczos 重新取樣）：stb_image_resize2 的自訂濾鏡（3 瓣）
3. 實作內插演算法的切換介面：「檢視」選單、I、設定的「預覽」頁簽；選項標註速度與品質
4. 最佳化各演算法的效能（大圖分給多個執行緒縮放）

**3.2 動畫功能**：
1. 實作 GIF 動畫：
   - 解析多個影格（由 `QImageReader` 解碼，含各影格的顯示時間）
   - 動畫播放器
   - 自動播放／手動播放切換
   - 循環播放選項
   - 顯示影格數
2. 實作 WebP 動畫，以及 AVIF 影像序列、JPEG XL 動畫（M12 規劃時加入）
3. 最佳化動畫播放效能：影格與頁面快取共用上限，放不下時邊播邊解碼；開始前與跟不上時先緩衝
4. 播放速度、逐格（M12 規劃時負責人提出）

**3.3 雙頁模式**：
1. 實作 PagePairing（跨頁圖單獨顯示、封面單頁、位移一頁）與單元測試
2. 在背景讀取所有頁面的尺寸；取得前暫定為直向，取得後重新配對
3. 實作單頁、雙頁的切換（D）：四種顯示方式對整組套用（M13 規劃時負責人決定；原本是雙頁（由左至右）、雙頁（由右至左）兩種顯示方式）
4. 兩頁的左右依閱讀方向；頁面滑桿與跳頁時的縮圖以組為單位（M13 規劃時負責人提出）
5. 最佳化雙頁顯示效果
6. 閱讀方向、單頁或雙頁是整體的設定，位移一頁的標記只在看這本書的期間有效（M13 規劃時負責人決定；原本依每本書記住）
7. 雙頁時的動畫：兩個都播（預設）、按閱讀順序播或單獨顯示，在設定中選擇（M13 規劃時負責人提出）
8. 設定介面加入雙頁規則的選項（由 4.2-5 提前到 M13）

**交付項目**：
- 4 種內插演算法與「自動」都可用
- GIF、WebP、AVIF、JPEG XL 動畫可正常播放
- 支援 4 種顯示方式，以及單頁、雙頁的切換
- 雙頁配對能正確處理跨頁圖與封面，並可手動位移一頁；頁面滑桿與跳頁時的縮圖以組為單位
- 預覽模式功能完整

---

### 第四階段：完成閱讀模式

**目標**：實作閱讀模式，支援連續捲動閱讀。

**工作項目**：

**4.1 閱讀模式**：
1. 實作 ReadingPanel 垂直捲動版面（QAbstractScrollArea）
2. 實作單欄顯示（頁面寬度：符合視窗寬度的百分比與像素的上限，或原始大小；頁與頁的間距）與頁面寬度的設定
3. 實作虛擬捲動（只繪製可見的圖片）
4. 實作平滑捲動與拖曳捲動
5. 實作圖片預載策略
6. 整合內插演算法（與預覽模式共用設定）
7. 狀態列顯示頁碼，並可跳到指定頁；一本的結尾與前往下一個資料夾
8. 將快速鍵系統整合到閱讀模式
9. GIF／WebP 在閱讀模式只顯示第一個影格
10. 控制列的隱藏：閱讀模式自己的設定，做法同預覽模式（2.1-10）
11. 閱讀模式的檔案操作；閱讀歷史以上次使用的模式開啟（M14 規劃時負責人決定）
12. 預覽模式的「指定比例」與直接輸入比例、閱讀模式的頁面寬度（待處理清單 M12-R2，M14 規劃時負責人選擇）
13. 設定的「通用」頁簽（由「外觀」改名）：開啟資料夾、開啟圖片時進入的模式；模式的按鍵改為 1 縮圖、2 預覽、3 閱讀模式（M14 驗收時負責人提出）

**4.2 模式切換與設定介面**：
1. 三種模式無縫切換
2. 最佳化模式切換效能
3. 全域快速鍵處理
4. 快速鍵設定介面的匯入與匯出、搜尋（編輯、錄製、衝突偵測與重設在第一階段完成，見 1.3-5）
5. 設定介面的雙頁規則與滑鼠操作的選項：分別提前到 M13（見 3.3-8）與 M7（見 2.1-13）
6. 全螢幕的細部調整，例如滑鼠游標自動隱藏、各模式在全螢幕時的行為（基本的全螢幕在第二階段完成）
7. 外觀的細部調整（配色與深色模式在第一階段完成，見 1.3-7）

**交付項目**：
- 閱讀模式完整實作，可設定頁面最大寬度
- 虛擬捲動效能最佳化完成
- 三種模式切換流暢
- 快速鍵、滑鼠與雙頁規則都可在設定介面中調整
- 所有預設快速鍵運作正常

---

### 第五階段：進階壓縮檔支援與書籤

**目標**：支援密碼保護的 ZIP 與 RAR、7z，並完成書籤功能。

**工作項目**：

**5.1 進階壓縮檔支援**：
1. 密碼保護的 ZIP（輸入密碼的對話框；密碼錯誤時明確回報）
2. 實作 LibarchiveReader：RAR（CBR）、7z（CB7）、TAR（CBT）
3. solid 壓縮檔的循序解壓縮與快取策略
4. 最佳化大型壓縮檔的效能
5. 測試各種壓縮檔（含 RAR5、solid 7z、副檔名錯誤與損毀的檔案）
6. 撰寫單元測試

**5.2 書籤**：
1. 實作 BookmarkStore：新增／刪除書籤、快速跳到書籤

**交付項目**：
- 密碼保護的 ZIP 可正常開啟
- 可開啟 RAR、7z、TAR（不含加密的 RAR）
- 書籤功能完整

---

### 第六階段：測試與發布

**目標**：跨平台實機測試、最佳化與打包發布。

**工作項目**：

**6.1 測試與最佳化**：
1. 提高單元測試覆蓋率
2. macOS、Linux 實機測試（第一到第五階段只在 CI 上編譯並執行單元測試）
3. 記憶體洩漏檢測
4. 效能瓶頸分析與最佳化（與 MangaMeeyaCE、Honeyview 對照）
5. 使用者測試與回饋
6. 修正錯誤

**6.2 打包發布**：
1. 撰寫使用者文件
2. 製作安裝檔與可攜版：
   - Windows：windeployqt + NSIS／WiX 安裝程式（可勾選要關聯的副檔名，`.zip` 預設不勾）；另提供可攜版 ZIP（內含 `portable.ini`）
   - macOS（arm64）：macdeployqt + DMG
   - Linux：AppImage／Flatpak
3. 準備 GitHub Release
4. 撰寫 README 與貢獻指南
5. 設定自動打包與發布（GitHub Actions）
6. 保存每個發布版本的除錯符號（PDB／dSYM）

**6.3 其他**：
1. 完善多語系支援
2. 最佳化使用者介面
3. 持續的效能最佳化
4. 完善文件
5. 經營社群

**交付項目**：
- 測試覆蓋率 >80%
- 效能達標
- 各平台的安裝檔，以及 Windows 可攜版
- 完整文件
- 開源儲存庫
- 穩定的 1.0 版

---

### 第七階段：書架

**目標**：第一版發布之後加入書架。要怎麼簡化（例如只保留釘選資料夾與最近開啟，或保留完整的分類與標籤）之後再討論，工作項目依討論結果調整。

**工作項目**（原規劃）：
1. 設計資料模型（JSON Schema）
2. 實作 Library、Manga 類別
3. 實作 LibraryPanel 介面
4. 實作資料夾掃描
5. 實作搜尋與篩選
6. 在書架中顯示閱讀進度（M10 起只記錄最近 10 本的閱讀歷史，做法再討論）

**交付項目**：
- 書架功能（範圍依討論結果）

## 開源授權建議

**推薦**：GPLv3 或 MIT

**GPLv3**：
- ✅ 強制開源，防止閉源分支
- ❌ 較嚴格，可能限制商業使用

**MIT**：
- ✅ 最大的自由度
- ✅ 容易整合到其他專案
- ❌ 允許閉源分支

**建議**：採用 **GPLv3**，維持開源精神，與原版 MangaMeeyaCE 一致

**相依套件授權**：Qt（LGPLv3）以動態連結使用。解碼函式庫（libjpeg-turbo、libpng、libwebp、libavif、dav1d、libjxl）、libzip、libarchive 以及它們的相依套件都是 BSD 類的寬鬆授權，stb_image_resize2 為 public domain 或 MIT，所以 macOS、Linux 上的靜態連結也沒有限制，GPLv3 與 MIT 都可以選擇。

## 品質保證

### 程式碼規範

- 遵循 C++ Core Guidelines
- C++20：語言功能可以自由使用，標準函式庫功能以三個平台都支援為準（見「技術選型」）
- 使用 clang-format 統一格式
- 使用 clang-tidy 靜態分析

### 測試策略

測試的分類、規則與完成的定義，見 [development_process.md](development_process.md) 的「單元測試與品質」。

- 單元測試（Qt Test），重點：
  - 導覽：跨資料夾與壓縮檔的上一層、同層切換（以假後端測試）
  - 雙頁配對：跨頁圖、封面單頁、位移一頁
  - 檔名編碼：Shift-JIS、Big5、GBK 與合法 UTF-8 的測試檔
  - 解碼器：以測試圖片集比對解碼結果
- **測試圖片集**（`tests/images/`）：每種格式都涵蓋常見的特殊情況，例如 EXIF 方向（8 種）、AVIF 的旋轉與鏡像、CMYK JPEG、漸進式 JPEG、ICC 色彩描述檔、透明度、16 位元 PNG、10 位元 AVIF、動畫，以及損毀與被截斷的檔案。每張圖附參考圖，解碼結果與參考圖比對（容許些微誤差）。方向、色彩這類錯誤不會讓程式報錯，只會讓畫面不對，只能靠比對發現。圖片只使用可以自由散布的來源
- **模糊測試**（`fuzz/`）：以 libFuzzer 測試各解碼器的串接程式、EXIF 解析與壓縮檔讀取，CI 在 Linux 上以 Clang 與 AddressSanitizer 執行
- 整合測試
- 效能測試：固定的測試資料集，與 MangaMeeyaCE、Honeyview 對照
- 異常檔案測試：損毀、被截斷、副檔名錯誤、尺寸超大的圖片與壓縮檔
- 記憶體洩漏檢測（Valgrind／ASan）

### 持續整合

- GitHub Actions：在三個平台上編譯並執行單元測試；repo 私有期間只在階段驗收時手動執行
- 第六階段加入自動打包與發布

## 文件計畫

1. **README.md**：專案介紹、功能、截圖
2. **BUILD.md**：各平台的詳細建置說明（Qt、vcpkg、CMake presets）
3. **ARCHITECTURE.md**：架構設計文件
4. **CONTRIBUTING.md**：貢獻指南
5. **API.md**：核心模組 API 文件
6. **USER_GUIDE.md**：使用手冊（含可攜模式、如何查看記錄檔、回報錯誤）
7. **development_process.md**：開發流程（已建立）
8. **roadmap.md**：驗收節點與進度（已建立）
9. **CLAUDE.md**：AI 的開發規則，以及建置與測試的指令（M1 建立）

## 風險評估

| 風險 | 影響 | 因應措施 |
|------|------|----------|
| Qt 學習曲線（model/view、signals/slots） | 低 | 參考官方文件與範例 |
| AI 撰寫的程式碼有錯誤或偏離需求 | 中 | 先寫測試再實作、交付前以 `/code-review` 審查、每個驗收節點由負責人驗收（見 [development_process.md](development_process.md)） |
| 解碼結果不正確（方向、色彩、透明度等細節） | 中 | 測試圖片集與參考圖比對；這類錯誤不會報錯，只能靠比對發現 |
| 惡意或損毀的檔案（解壓縮炸彈、尺寸溢位） | 中 | 像素上限、溢位檢查、模糊測試；解碼函式庫隨 vcpkg 更新 |
| 解碼函式庫的 API 變動（libjxl 仍是 0.x 版） | 低 | 以 vcpkg baseline 固定版本；更新後以測試圖片集驗證 |
| 上游套件與最新版 MSVC 不相容（例如 dav1d 1.5.4 與 MSVC 19.52） | 中 | 以 overlay port 暫時套用上游的修正；更新 baseline 時確認能否移除 |
| libwebp、libjxl 的錯誤資訊較少 | 低 | 至少記錄失敗的步驟與狀態碼 |
| dav1d、libjxl 的內部執行緒與 QThreadPool 疊加，造成執行緒過量 | 低 | 大量產生縮圖時設為單執行緒，平行化放在工作層級 |
| 記憶體用量過高（超大圖片、長條漫） | 中 | 像素上限、快取上限；JPEG、WebP 在解碼時縮小；必要時改為分段解碼 |
| 非 ASCII 檔名（路徑與壓縮檔內檔名） | 中 | 路徑一律使用 QString，圖片一律從記憶體解碼；壓縮檔檔名以 FilenameDecoder 處理 |
| VFS 跨壓縮檔導覽的邊界情況 | 低 | 以假後端撰寫導覽情境的單元測試 |
| solid 壓縮的 RAR／7z 隨機存取慢 | 中 | 依閱讀順序循序解壓縮並快取 |
| libarchive 不支援加密的 RAR | 低 | 明確顯示「不支援加密的 RAR」 |
| macOS、Linux 的問題較晚發現（Windows 優先） | 中 | CI 在三個平台編譯並執行單元測試；Qt 各平台行為一致；第六階段實機測試 |
| Apple Clang 對部分 C++20 標準函式庫功能支援較晚 | 低 | 標準函式庫功能以三個平台都支援為準，CI 會及早發現 |
| 跨平台繪製差異 | 低 | Qt 自行繪製元件，各平台行為一致 |
| 大型壓縮檔效能 | 低 | 建立索引、延遲解壓縮 |
| Windows 10 支援期限 | 中 | Qt 6.12 是最後支援 Windows 10 的版本。以 Qt 6.12 LTS 為基準，日後升級 Qt 時再決定是否停止支援 Windows 10（Windows 10 已於 2025 年 10 月結束支援） |
| Qt 部署體積較大 | 低 | windeployqt 排除不需要的模組與翻譯檔 |
| Linux 發行版內建的 Qt 版本太舊 | 低 | 以 AppImage／Flatpak 發布，內含 Qt |
| 相依函式庫相容性 | 低 | 以 vcpkg 固定版本 |

## 成功指標

1. **效能**：
   - 圖片切換延遲 <100ms
   - 記憶體用量 <500MB（一般使用）
   - 支援 >10,000 頁的壓縮檔
   - 開啟含 1,000 張圖片的資料夾時，可視範圍內的縮圖在 1 秒內出現（目標值，需以實測校正）
   - 以 MangaMeeyaCE、Honeyview 為對照建立效能基準，相同測試資料下各項不慢於兩者

2. **相容性**：
   - 通過所有目標平台的測試
   - 支援 95% 常見的 ZIP／CBZ、RAR／CBR、7z／CB7 檔案
   - 日文（Shift-JIS）與中文（Big5、GBK）檔名的 ZIP 能正確顯示檔名
   - 「支援格式」中標為必要的圖片格式全部可正常開啟

3. **可偵錯性**：
   - 每次讀取失敗都會顯示檔案與原因，並寫入記錄檔
   - Windows 上當機時會留下 minidump 與日誌

4. **品質**：
   - 測試覆蓋率 >80%
   - 零嚴重錯誤
   - 使用者滿意度 >4.5/5

## 下一步

1. ✅ 確認技術方案（v1.9）
2. ✅ 初始化 Git 儲存庫
3. ✅ 建立 CMake 專案骨架
4. ✅ 確認 v2 的調整（A1–C1 全部採納）
5. ✅ 建置設定：C++20、`vcpkg.json`、`CMakePresets.json`
6. ✅ 影像解碼改為直接使用各格式的函式庫（v2.3）
7. ✅ 建置開發環境（Build Tools 2026、Qt 6.12、vcpkg），在 Windows 完成第一次建置
8. ✅ 確定開發流程與驗收節點（[development_process.md](development_process.md)、[roadmap.md](roadmap.md)）
9. ⏳ 第一階段開發：從 M1 開始，進度見 [roadmap.md](roadmap.md)

---

**文件版本**：2.61
**最後更新**：2026-11-23
**狀態**：第四階段開發中，進度見 [roadmap.md](roadmap.md)

**更新說明**：

**v2.61（本次更新）**：
- M14 驗收時的需求變更（負責人提出、選擇）：
  - 閱讀模式的頁面寬度加上原始大小（M 切換），百分比的範圍改為 20%～400%，以「符合視窗寬度」（有像素的上限時是上限）為 100%；100% 以上依預覽模式的縮放級距；頁面比視窗寬時左右捲動（拖曳、Shift+滾輪、觸控板），不顯示水平捲軸。設定加上 `reading_mode.width_mode`，快速鍵加上閱讀模式的 `switch_display_mode`（M）
  - 閱讀模式讀取失敗的頁：高度是說明的文字加上上下的留白，說明跟著頁面捲動
  - 一本的結尾：到底之後還沒停下就繼續捲動時，以 toast 提示停一下再捲動
  - 拖曳頁面滑桿時改變視窗大小，改為取消跳頁（預覽模式也一樣；待處理清單 M9.5-R1）
  - 設定的「外觀」頁簽改名為「通用」，加上「開啟資料夾」（`viewer.open_folder_mode`：縮圖、預覽、閱讀模式，預設預覽模式；資料夾本身有圖片時以這個模式顯示第一張）與「開啟圖片」（`viewer.open_image_mode`：預覽、閱讀模式，預設預覽模式），拿掉「閱讀」頁簽的「開啟圖片時以閱讀模式顯示」（`reading_mode.open_images`）與沒有實作的 `default_view_mode`。「開啟方式」依此修改
  - 模式的按鍵改為 1 縮圖模式、2 預覽模式、3 閱讀模式
  - 7.3 的頁簽補上「閱讀」（v2.59 漏了）；第四階段的工作項目 4.1 加上 13

**v2.60**：
- M14 依實作更新：閱讀模式一本的結尾要畫面停在底部之後繼續捲動（→ 也算）；5.3 的分段縮放與平滑捲動的做法

**v2.59**：
- M14 規劃定案（負責人回答待確認問題 1–15）：
  - 閱讀模式：每一頁寬度相同、比頁面寬度窄的圖片放大；頁面寬度是視窗寬度、百分比、像素上限中最小的，百分比可以用工具列、Ctrl+=、Ctrl+-、Ctrl+滾輪、狀態列的直接輸入改變，存成設定；頁與頁的間距（預設 0）；→ ← 到下一頁、上一頁的頂端；拖曳捲動、不顯示垂直捲軸；目前的頁是畫面垂直中央的那一頁；一本的結尾依「翻過最後一頁時」；內插演算法與預覽模式共用（拿掉 `reading_mode.interpolation`），拿掉 `virtual_scroll`；檔案操作同預覽模式；控制列自己的設定
  - 「開啟圖片時以閱讀模式顯示」的設定（所有開啟圖片的方式）；閱讀歷史以上次使用的模式開啟
  - 預覽模式的第五種顯示方式「指定比例」：選它時以目前的比例為準，Ctrl+=、Ctrl+- 改變並存起來，點狀態列的縮放比例可以直接輸入數字（待處理清單 M12-R2）
  - 快速鍵：閱讀模式加上 → ←、Ctrl+=、Ctrl+-、Ctrl+0、Tab；兩個模式加上直接輸入比例（`input_zoom`，預設不指定）
  - 目錄樹加上 `ReadingLayout`；第四階段的工作項目 4.1 依定案修改，加上 11、12
  - 閱讀歷史記下最後看的模式（`mode`），格式的範例加上這個欄位

**v2.58**：
- 第三階段完成（v0.3.0），狀態改為第四階段開發中；文件版本的欄位更正（v2.56、v2.57 時沒有跟著改）

**v2.57**：
- M13 驗收時的需求變更（負責人提出）：位移一頁可以選擇在目前這一組的第一頁前面（Shift+D）或後面（Ctrl+Shift+D）插入空白頁（M13-01）；「封面單頁」「橫向圖片單獨顯示」可以在預覽模式中以快速鍵（C、W）與「檢視 → 顯示方式」切換（M13-02）；工具列的動畫控制項由左至右是自動播放、循環播放、播放／暫停、目前的播放速度（下拉選擇速度），自動播放、循環播放可以指定快速鍵（M13-03）

**v2.56**：
- 依 M13 的實作更新：目錄樹（`DoublePageAnimation`、`PageSizeScanner`，`PageLoader` 的位置，測試圖片工具的雙頁頁面）；`IVfsBackend::ReadHead()` 只讀檔頭；預覽面板的背景讀尺寸、一組一起換上、每個位置一個動畫播放器；頁面滑桿操作中配對改變時的處理與縮圖的大小；除錯覆蓋層的雙頁

**v2.55**：
- M13 規劃第二輪（負責人確認）：「按閱讀順序播」是輪流播；雙頁時頁面滑桿與跳頁時的縮圖的細節（PageUp／PageDown 十組、輸入的數字是頁碼、同一組兩頁的左右與畫面相同、跨頁圖與頁面一樣高）；「雙頁時」的設定在「動畫」頁簽

**v2.54**：
- M13 規劃時的需求變更（負責人決定、提出）：六種顯示方式改為四種，另外以 D 切換單頁、雙頁，四種都對整組套用；閱讀方向、單頁或雙頁不依每本書記住，改為整體的設定，位移一頁的標記只在看這本書的期間有效；同一組的兩頁都是動畫時，依設定兩個都播（預設）、按閱讀順序播或單獨顯示（`animation_double_page`）；雙頁時頁面滑桿與跳頁時的縮圖以組為單位；雙頁的排版（相同高度、中間不留縫、置中）；配對規則補上落單的空白頁與單獨顯示的動畫；設定介面的雙頁選項由 4.2-5 提前到 M13（3.3-8）；針對單一壓縮檔改用其他編碼移到 M17

**v2.53**：
- M12 驗收通過時的需求變更（負責人提出）：放不下全部影格的動畫，自動播放前量出解碼比播放慢時，預設不自動播放並以 toast 警告，設定 `animation_too_slow` 可以改為照常播放；「動畫」頁簽的自動播放、循環播放移到最下方

**v2.52**：
- M12 驗收時的需求變更（負責人選擇、提出）：每一格都是完整畫面的 WebP 動畫同時解碼幾格（原本一律一次一格、依序），同時解碼的格數可以設定（`animation_frames_at_once`，預設依處理器的數量）；設定對話框加上「動畫」頁簽（自動播放、循環播放、播放速度由「預覽」頁簽移過來）；頁面快取的記憶體加上 3072 MB

**v2.51**：
- M12 驗收時的需求變更（負責人提出）：動畫的播放速度改為 0.25× 到 2.5×、每 0.25 一級（原本 0.25×～4× 七級）；加上重設播放速度（快速鍵 \，設定 `reset_animation_speed`）

**v2.50**：
- 依 M12 的實作更新：目錄樹（`AnimationSpeed`、`AnimationDecoder`、`AnimationFrames`、`AnimationPlayer`、`AnimationText`、`BufferingIndicator`，各解碼器的動畫）；解碼結果的播放次數與每一格的時間；圖片資訊的播放次數與一輪的時間；動畫的日誌與除錯覆蓋層；解碼檢查工具的 `--frames`

**v2.49**：
- M12 規劃（負責人確認）：動畫加上 AVIF 影像序列、JPEG XL（APNG 只顯示第一格）；播放的規則（自動播放、循環播放不理會檔案中的次數、0 ms 以 100 ms 播放）；控制項維持 M7 暫定的位置；快速鍵 P、.、,；播放速度（]、[，設定 `animation_speed`）與緩衝（負責人提出）；影格放在頁面快取中，與頁面共用上限，並保留最近看過的動畫（負責人決定）

**v2.48**：
- 依 M11 的實作更新：目錄樹（`Resampler`、`StbImageResize.cpp`、`InterpolationText`、`third_party/`）；效能診斷的記錄與除錯覆蓋層註明內插演算法；解碼檢查工具的 `--interpolation`

**v2.47**：
- M11 規劃（負責人確認）：stb_image_resize2 2.51 放進 `third_party/`；雙三次為 Catmull-Rom、Lanczos 為 3 瓣；放大時雙三次、Lanczos 只縮放看得到的部分；切換的介面（「檢視」選單、I、預覽頁簽），選項標註速度與品質（負責人提出）

**v2.46**：
- 第二階段完成（v0.2.0），狀態改為第三階段開發中

**v2.45**：
- M10 驗收時的需求變更（負責人確認）：縮圖模式加上新增資料夾（Ctrl+Shift+N，快速鍵設定 `new_folder`），建立後直接編輯名稱，可以復原（M10-03）

**v2.44**：
- M10 驗收時的修改：閱讀進度的標籤隨縮圖縮放（M10-01）；其他模組換掉未處理例外的處理常式時放回來（M10-02）

**v2.43**：
- 依 M10 的程式碼審查更新錯誤清單的背景檢查：同時只讀幾個檔案、回到檢查過的資料夾時照樣列出已知的錯誤

**v2.42**：
- 依 M10 的實作更新：切換資料夾找不到時的原因（M9.5-R2）；無法列出的子資料夾在縮圖模式說明原因並列入錯誤清單；`TaskScheduler` 的背景優先順序與錯誤清單的背景檢查；傾印檔的大小、`crash.txt` 與分析的方式；目錄樹加上 `tests/library` 與 `test_CrashHandler`

**v2.41**：
- M10 規劃時的需求變更（負責人決定）：閱讀進度簡化為閱讀歷史
  - 記錄最近 10 個以預覽、閱讀模式開啟的資料夾或壓縮檔，與各自上次看的頁面（`ReadingHistory`，`history.json`）；原本是每本書的閱讀進度（`ProgressStore`，最多 5,000 筆）
  - 選單列加上「閱讀歷史」，點一下以預覽模式開啟上次看的那一頁；不再自動回到上次的頁面，設定 `reading_progress` 移除
  - 縮圖模式只標示最後讀的那一本讀到第幾頁，不標示包含它的上層；原本每本都標示未讀、讀到第幾頁或已讀完
  - 依每本書記住閱讀方向、單頁或雙頁（M13）原本存在每本書的閱讀進度中，存放的方式改在 M13 規劃時決定；書架怎麼顯示閱讀進度（第七階段）再討論
- M10 的其他決定：錯誤清單是不擋住主視窗的對話框，跟著目前的位置，開著時在背景檢查其餘的項目，狀態列顯示錯誤數；圖片資訊跟著目前的圖片；傾印檔放在記錄檔的資料夾，保留 5 個，下次啟動時告知；目錄樹的 `ProgressStore`、`ErrorListPanel` 改為 `ReadingHistory`、`ErrorListDialog`

**v2.40**：
- M9.5 驗收通過時的需求變更（負責人決定，2.6-5）：設定的「進階」頁簽中只在特定範圍生效的項目移到對應的頁簽：縮圖快取的上限移到「縮圖」，頁面快取的上限與預載的頁數移到「預覽」，刪除方式移到「檔案操作」；像素上限（全部的解碼都適用）、除錯覆蓋層（診斷用）留在「進階」。7.3 加上歸類的原則，「檔案操作」的刪除改為在檔案操作頁簽設定

**v2.39**：
- 依 M9.5 驗收時修改的實作更新：5.1 的實作要點加上提示（頁面上不畫提示，內容以訊號交給主視窗的 toast）

**v2.38**：
- M9.5 驗收時的需求變更（負責人決定，2.6-4）：提示訊息改為在右下角以 toast 顯示，狀態列的提示與預覽模式畫面上的提示都改；好幾個時疊起來，相同的不重複；點一下移除；狀態列不再顯示提示（M9.5-01：原本的提示蓋住項目數，看起來像卡住）。「外觀」加上「提示」，切換資料夾的兩端改以提示說明，目錄樹加上 `ToastStack`

**v2.37**：
- 依 M9.5 的實作更新：5.1 的核心功能與實作要點（以鍵盤操作頁面滑桿：操作中檔案操作的快速鍵不作用，焦點離開或視窗大小改變時取消）；目錄樹移除 `GoToPageDialog`，`PageSlider`、`PageSliderPreview` 的說明加上鍵盤操作；設定檔中 `slider_thumbnails` 的說明

**v2.36**：
- M9 驗收時的需求變更（負責人決定），新的節點 M9.5（第二階段，2.6）：
  - 縮圖模式以 Ctrl＋← → 切換同一層的資料夾或壓縮檔，像檔案總管一樣每一個都停
  - 跳頁改為以鍵盤操作頁面滑桿（Ctrl+G 或點頁碼），顯示與拖曳時相同的縮圖，取代跳頁的對話框；「拖曳頁面滑桿時顯示縮圖」改名為「跳頁時顯示縮圖」
  - 切換資料夾時不跳過沒有圖片的資料夾或壓縮檔，兩個模式相同（原本預覽模式跳過沒有圖片的與無法開啟的）；預覽模式到達沒有圖片的資料夾時回到縮圖模式

**v2.35**：
- 依 M9 的實作更新：`ArchiveReader` 的介面（`ArchiveEntry`、讀取的大小上限、`ArchiveFactory` 開啟，密碼在 M17）、`ZipReader` 讀取項目的檢查、`FilenameDecoder` 的介面與判斷編碼的代價、`VfsError` 的新種類與 `VfsNode` 無法解碼的檔名、`IVfsBackend::Read()`、`FindCover()` 回報原因、壓縮檔中重複的路徑、壓縮檔錯誤的顯示方式；目錄樹加上 `SharedFile`（讀取檔頭也不妨礙改名與刪除，程式碼審查）

**v2.34**：
- libzip 以 overlay 更新到 1.12.1，LZMA、XZ 的視窗限制在 256 MiB（M9 的模糊測試發現 liblzma 會照著壓縮檔的標頭配置到 4 GiB；負責人同意）

**v2.33**：
- 依 M9（ZIP／CBZ）的計畫更新（負責人決定）：
  - 壓縮檔內保留資料夾（原本的設計）；壓縮檔等同一層資料夾，壓縮檔內的結構（外層資料夾、章節資料夾）不另外處理，翻頁沿用 M7 的規則
  - 檔名不是 UTF-8 時，自動判斷是 Shift-JIS、Big5 或 GBK（新設定 `archive.detect_filename_encoding`）；針對單一壓縮檔改用其他編碼延後，與 M13 一起考慮
  - 從命令列、拖放開啟壓縮檔時，與資料夾相同以縮圖模式顯示內容（原本是以預設檢視模式開啟，並回到上次閱讀的頁面）
  - `ArchiveBackend` 保留最多 8 個開啟的壓縮檔，閒置時關閉；Windows 上加上 `FILE_SHARE_DELETE` 開啟，開著時也能刪除、移動、重新命名
  - 預覽模式前往下一卷改在背景找（M7-R5）；資料夾的封面也往壓縮檔找；壓縮檔內的項目只能複製到剪貼簿、在檔案總管中顯示壓縮檔本身

**v2.32**：
- 依 M8 的實作更新：預載在目前這一頁顯示之後才開始；縮小解碼（畫面上的大小小於原圖的一半時）；改變視窗大小時停下才重新縮放；頁面滑桿的縮圖高度對齊縮圖的級距；dav1d、libjxl 的執行緒數；翻頁延遲的記錄與除錯覆蓋層的內容

**v2.31**：
- 依 M8（快取與效能計時）的計畫更新（負責人確認）：
  - 頁面快取只保存畫面上的大小；目前這一頁的原圖另外保留，需要時才讀取（原本每一頁另外快取原圖）
  - 預載的順序、快取的釋放規則；不跨資料夾預載
  - `cache.memory_limit_mb`（介面上為「頁面快取的記憶體」）的預設值由 500 MB 改為 256 MB；`cache.thumbnail_memory_limit_mb` 的預設值由 256 MB 改為 128 MB，兩者合計在記憶體目標（一般使用 <500MB）以內
  - 縮圖的磁碟快取（`cache.enable_disk_cache`）延後到 M9 之後評估

**v2.30**：
- M7 驗收時負責人決定：滑鼠在頁面滑桿上時，滾輪翻頁，一格一頁（M7-05，原為待處理清單的 M7-R4）

**v2.29**：
- M7 驗收時負責人提出的變更：
  - 翻頁的按鍵與點擊固定，不受閱讀方向影響：→、← 是下一頁、上一頁，Ctrl+→、Ctrl+← 是下一個、上一個資料夾，點擊右半是下一頁；快速鍵的名稱改回 `next_image`、`previous_image`、`next_folder`、`previous_folder`（v2.26 改以方向命名）。閱讀方向只決定內容的順序：雙頁時兩頁的左右，以及比視窗寬的頁面從哪一邊開始（M7-02）
  - 翻過最後一頁時可以設定：前往下一個資料夾（預設）、回到第一頁、停在最後一頁；往前翻過第一頁時，前往上一個資料夾的第一頁（原本是最後一頁），或停在第一頁（M7-03）
  - 縮圖模式選取一張圖片時，狀態列顯示圖片的尺寸（M7-04）
  - 雙頁的「位移一頁」改為在這一頁前面插入空白頁，這一頁顯示在它該在的那一側；可以插入好幾處，單頁顯示時略過（M7-01，M13）

**v2.28**：
- 依 M7（預覽模式）的實作更新：5.1 的實作要點（不顯示捲軸、`PageGeometry`、`PageLoader`、控制列浮動時頁面不移動）；目錄樹加上 `DisplayMode`、`ReadingDirection`、`PageGeometry`、`PageLoader`、`PageSlider`、`PageSliderPreview`、`GoToPageDialog`、`ElidedLabel`，設定對話框的頁簽加上「預覽」

**v2.27**：
- M7 計畫確認時的修正（負責人提出）：頁面滑桿與拖曳時的縮圖一律由左至右，不受閱讀方向影響；動畫不顯示幀率（v2.26 加上的，負責人說明不需要）

**v2.26**：
- 依 M7（預覽模式）的計畫更新（負責人確認，兩輪討論）：
  - 畫面：工具列加上看圖的按鈕；頁面滑桿是狀態列上方獨立的一列，拖曳時顯示目標頁與前後頁的縮圖（新需求，2.1-11；設定 `viewer.preview_mode.slider_thumbnails`）
  - 控制列的隱藏的細節：上方是選單列與工具列，下方是頁面滑桿與狀態列，各自設定（`auto_hide_top_bar`、`auto_hide_bottom_bar`），Tab 顯示或隱藏，全螢幕時一律自動隱藏
  - 翻頁：方向鍵、點擊（改為左半、右半）與頁面滑桿依閱讀方向；預覽模式的方向鍵動作改以方向命名（`page_left`、`page_right`、`folder_left`、`folder_right`）；新的預覽模式動作 `page_down`、`page_up`、`scroll_down`、`scroll_up`、`toggle_control_bars`；關閉點擊翻頁時雙擊切換全螢幕；Esc、PageDown、PageUp 是固定的按鍵
  - 進入與離開預覽模式；旋轉；預覽模式的檔案操作只有四項（2.1-12）；工具列的按鈕與設定的「預覽」頁簽，滑鼠的選項由 4.2-5 提前（2.1-13）
  - 動畫（M12）：狀態列加上幀率；控制項的位置暫定為播放／暫停在工具列，影格與幀率在狀態列

**v2.25**：
- 第一階段的階段驗收（重新規劃，負責人提出）：預覽模式與閱讀模式的控制列可以設定為隱藏，滑鼠移到邊緣或按快速鍵時以浮動、覆蓋的方式顯示，不改變中間的版面（2.1-10 在 M7、4.1-10 在 M14；細節在 M7 規劃時決定）
- 第一階段完成（v0.1.0），狀態改為第二階段開發中

**v2.24**：
- M6.5 驗收時的需求變更（負責人提出，M6.5-01）：設定中改了要重新啟動才生效的選項（語言、保留的記錄檔數量），關閉設定時詢問是否立即重新啟動

**v2.23**：
- 依 M6.5（檔案管理）的實作更新「檔案操作」：複製與移動（`core/FileTransfer`）、背景執行與進度（`core/FileJob`、`ui/FileProgressDialog`）、復原（`core/UndoHistory`，從資源回收筒還原）、與檔案總管互通的剪貼簿（`ui/FileClipboard`）；刪除改在背景執行（原待處理清單 M6-R1）
- 目錄樹加上 `FileTransfer`、`FileJob`、`UndoHistory`、`FileClipboard`、`FileProgressDialog`、`tests/core/FakeJobControl.h`、`tests/ui/FakeClipboard.h`

**v2.22**：
- M6.5 計畫確認（負責人確認）：剪下、複製、貼上、復原的做法與快速鍵（Ctrl+X、Ctrl+C、Ctrl+V、Ctrl+Z，設定檔中的名稱 `cut`、`copy`、`paste`、`undo`）；「複製到剪貼簿」的預設快速鍵改為 Ctrl+Shift+C

**v2.21**：
- M6 驗收時的需求變更（負責人確認）：新增檔案管理（複製、剪下、貼上，以及重新命名、刪除、複製、剪下、貼上的復原），排入新的節點 M6.5（第一階段，1.5-15）；「複製圖片」在選單上改名為「複製到剪貼簿」

**v2.20**：
- M6 驗收時的需求變更（負責人確認）：檔案操作加上重新命名（F2，快速鍵設定 `rename`），在縮圖的格子中直接編輯名稱；進階設定的「刪除時使用資源回收筒」改為「刪除方式」下拉選單（設定仍是 `file_operations.use_trash`）

**v2.19**：
- M6 驗收時的需求變更（負責人確認）：介面的字體大小改為關閉設定時生效；縮圖的名稱可以另外設定字體大小（`viewer.thumbnail_mode.filename_font_size`，預設與介面相同，改了立即生效）；設定的每個頁簽加上「還原預設值」
- 字體大小改以樣式表套用：介面使用樣式表時，`QApplication::setFont()` 改變的字體不會傳到已經存在的視窗元件（Qt 的文件說兩者不能一起使用；M6 驗收發現只有部分介面跟著變）

**v2.18**：
- 依 M6（縮圖模式完成）的實作更新：檔案操作的做法（新增「檔案操作（FileOperations、FileActions）」：`core/FileOperations` 與 `ui/FileActions`，系統的部分以介面隔開；永久刪除不跟隨連結；Windows 以 `SHOpenFolderAndSelectItems` 選取多個項目）；新增「設定介面（SettingsDialog）」與「只開一個視窗（SingleInstance）」（Windows 另以具名 mutex 確保只有一個）
- 檔案操作補上規格沒寫到的細節：縮圖模式的複製圖片只對目前的項目（剪貼簿一次只能放一張圖片）；以外部程式開啟超過 10 個項目時先確認；在檔案總管中顯示時，什麼都沒選就開啟目前的資料夾
- 縮圖模式的實作要點加上多選、快速鍵、Ctrl+滾輪、不顯示名稱，以及沒有大尺寸的系統圖示（M5-01）；`TaskScheduler` 執行中可以改變執行緒數；`KeyboardShortcutManager::GetDefaultShortcut()` 與 `ShortcutsPage` 依實作修改
- 相依套件加上 Qt Network（`QLocalServer`）；目錄樹加上 `SettingSteps`、`FileOperations`、`FileActions`、`tests/core/FakeShell.h`，移除 `utils/FileUtils`
- 依 M6 程式碼審查與截圖檢查的修正：只開一個視窗沒有回答時不重送、關閉時立即放開名稱；唯讀的資料夾也能永久刪除；刪除時顯示等待的游標；快速鍵存回設定時保留不認得的項目；設定對話框沒有預設按鈕

**v2.17**：
- 依 M6（縮圖模式完成）的計畫更新（負責人確認）：設定介面以頁簽分類（外觀、縮圖、檔案操作、快速鍵、進階），改了立即套用；數字的設定（字體大小除外）以級距加滑桿選擇，不直接輸入
- 快速鍵的編輯、錄製、衝突偵測與重設由第四階段提前到第一階段（M6），以設定對話框的頁簽取代 `ShortcutConfigDialog`；匯入與匯出、搜尋仍在第四階段。`KeyboardShortcutManager` 加上 `SaveToSettings()`
- 刪除可以在進階設定中改為永久刪除（新設定 `file_operations.use_trash`），永久刪除一律確認；無法移到資源回收筒時不改成永久刪除
- 新設定：`performance.read_thread_count`（讀取的執行緒數，原本固定 2）、`cache.thumbnail_memory_limit_mb`（縮圖快取的上限，原本固定 256 MB）

**v2.16**：
- 依 M5（縮圖顯示）的實作更新：`TaskScheduler` 分成讀取（2 個執行緒，依順序）與解碼兩組執行緒（收藏放在 HDD）；縮圖由 `ThumbnailPanel` 依捲動位置要求，`ThumbnailService` 排程、快取與找封面；`DecodeOptions::target_size`、`LoadOptions::fit_within` 與 `ImageLoader::Read()`；縮圖先縮小再做色彩管理與轉正；`Vfs::FindCover()`
- 設定 `performance.thread_count` 開始使用；`viewer.thumbnail_mode.lazy_load` 與 `cache.enable_disk_cache` 移到 M8
- 目錄樹加上 `ErrorText`、`clang-check.ps1`

**v2.15**：
- 依 M4（圖片解碼）的實作更新圖片載入器：解碼器只解碼，方向與色彩由 `ImageLoader` 統一套用；解碼器介面（`ImageInfo` 帶檔案中的尺寸與方向、`DecodeOptions`、`DecodedImage`、`DecodeError`、不保留狀態）；`LoadError` 加上原因的分類與讀取階段的 `VfsError`
- 新增設定 `performance.max_image_megapixels`（像素上限，預設 100，範圍 10–1000）
- 目錄樹加上 `Decoders`、`QtDecoder`、`FileStructure`、`LibraryVersions`、解碼檢查工具與測試圖片集的產生工具（`tools/`）、模糊測試（`fuzz/`）

**v2.14**：
- 依 M3.5（外觀）的實作更新：外觀的做法（Fusion 樣式、由色票產生調色盤與樣式表、依配色著色的 SVG 圖示）；目錄樹加上 `ThemePreference.h`、`Icons.h/cpp`、`Theme.h/cpp`；使用 Qt SVG 模組繪製圖示

**v2.13**：
- 外觀提前到第一階段（1.3-7）：負責人在 M3 驗收時提出（M3-02），介面的配色與質感參考 VS Code，只改配色與質感、版面不變；預設深色（`ui.theme` 的預設值改為 `dark`），也可以選淺色或跟著系統；圖示使用 Qt 內建的或自行繪製，不引入需要另外授權的圖示集
- 第四階段的 4.2-7 改為外觀的細部調整

**v2.12**：
- 依 M3（檔案瀏覽）的實作更新虛擬檔案系統：列出時回報錯誤（`VfsError`、`VfsListing`）；讀取移到圖片解碼（M4）、封面移到縮圖顯示（M5）；`FileSystemBackend` 以 `QDirListing` 列出；`ContentNavigator` 加上要選取的項目、`Clear()`，不做起始位置
- 自然排序的規則與位置（`utils/NaturalSort`）；快速鍵管理不用 singleton，設定的載入回傳警告
- 目錄樹加入新的檔案與驗收用的測試資料腳本

**v2.11**：
- 新增「外觀」：整個介面的字體大小可以設定（`ui.font_size`），版面依字體大小計算；縮圖模式補上「縮圖大小」可以調整（`viewer.thumbnail_mode.thumbnail_size`，64–512 像素）。兩者的設定介面在第一階段的基本設定介面（1.3-5）
- 開啟方式：沒有指定路徑時，開啟上次關閉時的位置（`viewer.last_location`）
- 定下尺寸的方案：設定中的像素一律是邏輯像素；縮圖大小分十級，以 Ctrl+=、Ctrl+-、Ctrl+滾輪 調整；格子是正方形，欄數自動計算（移除 `columns` 設定）；名稱最多兩行；預覽模式的「原始大小」為實體像素 1:1
- 「日後可擴充的功能」改為第 11 節

**v2.10**：
- 依 M2（CI）的實作更新：repo 私有期間 CI 只能手動執行，在階段驗收時執行一次；CI 的相依套件只編譯 Release 版（`vcpkg-triplets/`）；GCC、Clang 的警告也一律視為錯誤
- 目錄樹加入 `vcpkg-triplets/`

**v2.9**：
- 基本的全螢幕（F11 切換、隱藏選單列與狀態列、Esc 離開）由第四階段提前到第二階段（2.1-9）：完成第二階段後就開始日常試用，看圖時需要全螢幕。第四階段保留細部調整（4.2-6）

**v2.8**：
- 依 M1（開發基礎）的實作更新：CMake 最低版本改為 3.22；程式碼分成 `tsuzuku_core`、`tsuzuku_ui` 兩個靜態函式庫；測試依模組分子資料夾；目錄樹加入 `cmake/`、`scripts/`、`.clang-format` 與新增的檔案
- vcpkg 的 DLL 改由 CMake 複製，原因見「共通 CMake 設定」
- 「共通 CMake 設定」改為說明各個 CMake 檔案的內容，不再複製整份 `CMakeLists.txt`

**v2.7**：
- 新增開發流程（`development_process.md`）與驗收節點（`roadmap.md`）：程式由 AI 撰寫，負責人驗收；第一到第六階段分成 20 個驗收節點
- 第一階段新增：程式碼分成函式庫與執行檔、AI 開發設定（`CLAUDE.md`、建置與測試腳本、clang-format、截圖檢查）、解碼檢查工具
- 風險評估新增「AI 撰寫的程式碼有錯誤或偏離需求」；目錄樹加入新的文件

**v2.6**：
- 在 Windows 完成第一次建置（Build Tools 2026、Qt 6.12、vcpkg）
- dav1d 1.5.4 無法以 MSVC 19.52 編譯，暫時以 overlay port 套用上游的修正
- 補充 Git 以 HTTPS 下載原始碼時的憑證問題與解法

**v2.5**：
- 新增功能：頁碼與跳頁、縮圖顯示閱讀進度、依每本書記住閱讀方向與雙頁設定、只開一個視窗、基本檔案操作與排序選項
- 內插演算法新增「自動」並設為預設：縮小用面積平均，放大用雙三次
- 新增「日後可擴充的功能」：自動拆開跨頁圖、自動裁切白邊、放大鏡、PDF、壓縮檔中的壓縮檔、影像調整、投影片放映（暫不實作）
- 書架移到第一版發布之後（第七階段），簡化方式待討論
- 移除閱讀模式的雙頁顯示，以及預覽模式的翻頁動畫

**v2.4**：
- Windows 可以只安裝 Build Tools for Visual Studio，以 VS Code 開發與除錯

**v2.3**：
- 影像解碼不再使用 libvips，改為直接使用各格式的解碼函式庫（libjpeg-turbo、libpng、libwebp、libavif + dav1d、libjxl），GIF、BMP、TIFF 交給 Qt；原因見「影像解碼不使用 libvips（v2.3）」
- 縮放改用 Qt 的平滑縮放與 stb_image_resize2，色彩管理改用 Qt 的 `QColorSpace`
- 新增解碼器介面、防範損毀與惡意檔案的設計，以及測試圖片集與模糊測試；開發階段與風險評估隨之調整
- 移除 libvips 的 overlay port；不再需要 GLib，因此取消 `QT_NO_KEYWORDS`
- HEIF／HEIC 暫不支援

**v2.2**：
- 建立建置設定（`vcpkg.json`、`CMakePresets.json`、`CMakeLists.txt`），並依實際內容修正本文：
  - vcpkg 官方的 libvips port 缺少 AVIF、JPEG XL、GIF 與 highway，改用 overlay port；列出各 port 啟用的 features
  - libheif 關閉預設 features，排除 GPL 授權的 x265 與有專利問題的 libde265；libarchive 不編譯 crypto、xar、lz4
  - CMake 最低版本改為 3.21（`CMakePresets.json` 第 3 版）；Windows 只支援 MSVC
  - 定義 `QT_NO_KEYWORDS`，程式碼改用 `Q_SIGNALS` 等巨集，避免與 GLib／GIO 的標頭衝突
  - 補充 macOS 相依套件的最低版本設定，以及靜態連結的授權說明

**v2.1**：
- 採納 v2.0 提出的全部建議（A1–A4、B1–B9、C1），並寫入本文：
  - 以虛擬檔案系統（VFS）取代切換 Provider 的設計，導覽可跨越資料夾與壓縮檔
  - 以 vcpkg manifest 與 `CMakePresets.json` 管理相依套件與建置設定；改用 C++20
  - Windows 優先開發，CI 確保三個平台可編譯；macOS 只出 arm64 版
  - 新增雙頁配對規則、壓縮檔檔名編碼處理、閱讀進度自動記憶、命令列與拖放開啟、壓縮檔封面、閱讀模式寬度上限、RAR／7z 支援、可攜模式、滑鼠操作設定
  - 開發階段調整：ZIP/CBZ 讀取與閱讀進度提前到第二階段；CI 提前到第一階段
- 書籤改由 BookmarkStore 管理，ContentNavigator 不再處理書籤；閱讀進度不再寫在書架資料中
- 圖片一律讀進記憶體後再由 libvips 解碼，不再傳檔案路徑給 libvips

**v2.0**：
- 文件改為繁體中文（台灣用語）
- 新增「專案目標」：補足 MangaMeeyaCE 與 Honeyview 的不足
- 新增「重啟調整」章節，列出已確定的調整與待確認的建議
- 移除 DLL 外掛擴充系統（原第 8 節、原第五階段與相關內容）
- 不再支援 Windows 7，最低需求為 Windows 10
- GUI 由 wxWidgets 改為 Qt 6（Qt Widgets），並以 Qt 內建功能取代自製的快速鍵類別、執行緒池與日誌，以及 nlohmann/json、Google Test、stb_image
- 新增「支援格式」與「錯誤處理與診斷」；第一、二階段加入診斷相關工作
- 修正：
  - 章節編號重複（兩個「2.」、外掛小節編號為 7.x）
  - macOS 最低版本前後不一致（文字寫 10.15、CMake 設 11.0），依 Qt 的需求改為 macOS 13
  - Universal Binary 與 Homebrew 單一架構的相依套件衝突
  - libvips 沒有內建 BMP 載入器，BMP 改由 QImageReader 解碼
  - 縮圖模式的非同步載入需要執行緒池，TaskScheduler 由第二階段移到第一階段
  - 預設快速鍵 Backspace 同時用於全域 `go_up` 與縮圖模式 `go_to_parent`（兩者功能相同），刪除後者
  - 縮圖模式的 `open_selected` 由 `Enter` 改為 `Return`（Qt 中 `Enter` 指數字鍵盤的 Enter）
  - 設定範例的 `fit_to_window` 與註解中的 `fit_window` 不一致，統一為 `fit_window`；含註解的設定範例改標為 `jsonc`
  - 專案目錄名稱改為 `tsuzuku/`，目錄樹依實際檔案位置調整
- 精簡 v1.9 以前的更新說明

**先前版本**：
- **v1.9**（2026-01-07）：依功能優先度重新劃分七個開發階段，刪除時間估算
- **v1.8**：新增 GIF／WebP 動畫在三種模式下的處理規格
- **v1.7**：新增快速鍵管理系統與快速鍵設定介面
- **v1.6**：外掛系統分為圖片格式與內容提供者兩類（v2.0 已移除）
- **v1.5**：新增內容提供者抽象層（v2.1 改為虛擬檔案系統）
- **v1.4**：新增三種顯示模式的功能需求與設計
