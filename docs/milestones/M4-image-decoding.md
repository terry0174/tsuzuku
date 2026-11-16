# M4 圖片解碼

- 狀態：完成（2026-11-16）
- 分支：`m4-image-decoding`
- 對應的工作項目：project_plan.md 的 1.1-4（測試圖片集）、1.3-4（LoadError 與 ErrorCenter）、1.5-1（FormatSniffer 與 ImageDecoder 介面）、1.5-2（各格式的解碼器）、1.5-3（ImageLoader）、1.5-4（解碼器的單元測試與模糊測試）、1.5-14（解碼檢查工具）；以及 M3 留下的 `Vfs::Read()`

## 目標

必要格式的靜態圖片都能正確解碼，方向與顏色正確；失敗時說得出是哪個檔案、哪個階段、什麼原因，損毀或惡意的檔案不會讓程式當掉。這個節點沒有新的畫面：以解碼檢查工具（命令列）檢查測試圖片集與你自己的收藏，M5 起縮圖與預覽才用到這裡的解碼。

## 範圍

**包含**：
- 讀取檔案內容：`Vfs::Read()`（檔案系統；壓縮檔內的項目在 M9）
- 以檔頭判斷實際格式（`FormatSniffer`），副檔名只作參考
- 各格式的解碼器：JPEG（libjpeg-turbo）、PNG（libpng）、WebP（libwebp）、AVIF（libavif + dav1d）、JPEG XL（libjxl），以及交給 Qt 的 GIF、BMP、TIFF。HEIC 明確回報「此版本不支援」
- `ImageLoader`：讀取 → 判斷格式 → 檢查像素上限 → 解碼 → 套用方向 → 轉成 sRGB，失敗時產生 `LoadError`
- `LoadError` 與 `ErrorCenter`（收集錯誤，M5 起給縮圖的錯誤提示與錯誤清單使用）
- 像素上限的設定 `performance.max_image_megapixels`
- 測試圖片集與參考圖（`tests/images/`），以及產生它們的工具
- 解碼器的單元測試；模糊測試（`fuzz/`）與 CI 的模糊測試工作
- 解碼檢查工具 `tsuzuku-decode-check`（命令列）

**不包含**：
- 縮圖、背景工作排程（`TaskScheduler`）、延遲載入、解碼時直接縮小（JPEG、WebP）：M5。解碼器介面先保留「目標尺寸」的參數
- 在畫面上顯示圖片（預覽模式）：M7；圖片快取（`ImageCache`）：M8
- 壓縮檔內的圖片：M9；解碼檢查工具也在 M9 起才能檢查壓縮檔（你的收藏是資料夾中的圖片，M4 就能檢查）
- 動畫（GIF、WebP、AVIF、JPEG XL）：M12。M4 只解出第一格，並標示「動畫只顯示第一格」
- 雙三次、Lanczos 等縮放演算法：M11
- 錯誤清單面板、圖片資訊對話框：之後的節點（錯誤的資料在 M4 就準備好）
- 高動態範圍（HDR）的色調對應：不在計畫中，遇到時標示警告

## 設計重點

### 模組

| 位置 | 內容 | 函式庫 |
|------|------|--------|
| `src/image/` | `FormatSniffer`、`ImageDecoder`（介面）、`decoders/` 各格式的解碼器、`Orientation`（EXIF 方向的解析與套用）、`ColorManagement`（轉成 sRGB）、`ImageLoader` | `tsuzuku_core`（不使用 QtWidgets） |
| `src/diagnostics/` | `LoadError`、`ErrorCenter`、日誌分類 `tsuzuku.image` | `tsuzuku_core` |
| `src/vfs/` | `Vfs::Read()`、`IVfsBackend::Read()` | `tsuzuku_core` |
| `tools/decode-check/` | 解碼檢查工具，程式在 `build\dev\tsuzuku-decode-check.exe` | 連結 `tsuzuku_core` |
| `tools/make-test-images/` | 產生測試圖片集與參考圖（開發用，產生的圖片放進 repo） | 連結各格式的函式庫 |
| `fuzz/` | 模糊測試的目標 | 連結 `tsuzuku_core` |

### 解碼流程

1. `Vfs::Read()` 把整個檔案讀進記憶體（一律從記憶體解碼，解碼器不處理路徑，也就沒有非 ASCII 路徑的問題）。檔案超過 1 GB 時直接回報「檔案太大」，避免把影片之類的大檔案整個讀進來
2. `FormatSniffer` 以檔頭判斷格式；與副檔名不一致時照實際格式解碼，並加上警告
3. 解碼器先只讀檔頭，取得寬、高與方向；寬 × 高超過像素上限時回報錯誤，不配置記憶體（防範「解壓縮炸彈」）
4. 解碼成 `QImage`（每個色版 8 位元：不透明的為 `Format_RGB32`，有透明度的為 `Format_ARGB32_Premultiplied`）
5. 套用方向，再依色彩描述檔轉成 sRGB
6. 回傳圖片與資訊（格式、解碼器與版本、原始尺寸、方向、位元深度、色彩描述、警告、各步驟的耗時）

### 介面與 project_plan 的差異

依 project_plan「圖片載入器」與「錯誤處理與診斷」實作，以下幾點調整（實作時同步更新 project_plan）：

1. **方向與色彩由 `ImageLoader` 統一套用**：解碼器只負責解碼，回傳原始的影像與中繼資料（ICC 色彩描述檔、EXIF 方向、AVIF 的旋轉與鏡像）。各格式共用同一套方向與色彩的程式碼，比較不會有格式之間行為不一致的問題
2. **`LoadError` 加上原因的分類**（例如未知的格式、不支援的格式、超過像素上限、檔案損毀、讀取失敗）：解碼檢查工具依此統計，M5 的錯誤提示可以顯示翻譯過的原因，函式庫的英文訊息另外附上；讀取階段的錯誤帶著 `VfsError`
3. **`ImageLoader` 先提供同步的 `Load()`**：可以在任何執行緒呼叫，彼此不共用狀態。非同步、優先順序與取消在 M5 的 `TaskScheduler`
4. **新增設定 `performance.max_image_megapixels`**：像素上限，預設 100（百萬像素，約 10,000 × 10,000，解碼後約 400 MB），範圍 10–1000。project_plan 寫了「可設定」但沒有設定項目

### 各格式

| 格式 | 解碼 | M4 處理的特殊情況 |
|------|------|-------------------|
| JPEG | libjpeg-turbo（TurboJPEG） | 基線與漸進式、灰階、CMYK（Adobe 的反轉 CMYK）、ICC、EXIF 方向；被截斷的檔案解出可以解的部分並加上警告；限制漸進式的掃描次數，避免刻意做出的檔案耗盡 CPU |
| PNG | libpng | 灰階、調色盤（含透明）、透明度、16 位元（轉成 8 位元）、交錯式、ICC（iCCP）；尺寸上限交給 libpng 一起檢查 |
| WebP | libwebp | 有損、無損、透明度、ICC；動畫只解第一格 |
| AVIF | libavif + dav1d | 8 與 10 位元、透明度、旋轉與鏡像（irot、imir）、ICC 與 CICP 的色彩空間（例如 Display P3）；dav1d 先以單執行緒解碼（多執行緒在 M8 調整） |
| JPEG XL | libjxl | 無損與有損、透明度、方向（由 libjxl 套用）、ICC 或內建的色彩描述、16 位元；直接要求 libjxl 輸出 sRGB |
| GIF、BMP、TIFF | Qt（`QImageReader`） | GIF 只解第一格；TIFF 的方向與 ICC 由 Qt 處理，多頁 TIFF 只解第一頁；Qt 的配置上限設成與像素上限相同 |
| HEIC | 不支援 | 依檔頭認出，回報「此版本不支援 HEIC」，而不是籠統的「無法開啟」 |

### 方向

- JPEG：EXIF 的方向標記（自己寫的 EXIF 解析程式，所有位移與長度都檢查範圍，並納入模糊測試）
- AVIF：irot（旋轉）與 imir（鏡像）
- JPEG XL：由 libjxl 依檔頭套用
- TIFF：由 Qt 依方向標記套用
- PNG、WebP 中的 EXIF 方向：不套用，與 libpng、libwebp 及多數看圖軟體相同

### 色彩管理

- 以 Qt 的 `QColorSpace` 讀取 ICC 色彩描述檔，轉成 sRGB；CMYK 的 JPEG 若附 CMYK 描述檔，也由 Qt 轉換（Qt 6.8 起支援），沒有描述檔時以簡單的公式轉成 RGB
- AVIF 的 CICP（例如 Display P3、BT.2020）轉成對應的 `QColorSpace` 再轉換；HDR（PQ、HLG）不做色調對應，標示警告
- JPEG XL 交給 libjxl 自己的色彩轉換輸出 sRGB
- Qt 無法處理的描述檔：照原本的數值顯示，在結果中標示「未轉換：<原因>」，並寫入記錄檔（必要時再評估加入 lcms2）

### 像素上限與防範惡意檔案

漫畫壓縮檔常從網路取得，一律視為不受信任的輸入：

- 先讀檔頭、檢查寬 × 高，再配置記憶體；所有大小的計算都檢查溢位
- 各函式庫本身的上限也一起設定：libjpeg-turbo 的像素上限與掃描次數上限、libpng 的寬高與區塊大小上限、libavif 的尺寸上限、Qt 的配置上限
- 被截斷的檔案：函式庫能解出部分內容時（例如 libjpeg-turbo），盡量回傳並加上警告
- 一個檔案失敗只影響那個檔案；任何輸入都不能讓程式當掉，由模糊測試確認

### 錯誤資訊

- `LoadError`：路徑、階段（讀取、解碼、縮放）、原因的分類、依檔頭判斷的格式、解碼器與版本、函式庫的錯誤訊息（英文）、時間；讀取階段另附 `VfsError`
- `ErrorCenter`：收集目前位置的錯誤，可以從背景執行緒回報，以 signal 通知介面；切換位置時清除。M4 完成並測試，M5 起接到縮圖的錯誤提示
- 解碼器的警告與錯誤寫入記錄檔（分類 `tsuzuku.image`）

### 測試圖片集

- 放在 `tests/images/`，每張圖附參考圖（PNG，已轉正、sRGB），單元測試把解碼結果與參考圖比對：無損的格式要完全相同（色彩轉換容許 ±2），有損的格式比對平均誤差，並檢查四個角的顏色（方向錯了一定會不一樣）
- **圖片全部自己產生**：以 `tools/make-test-images` 畫出測試圖案（四個角顏色不同、一角有標記，八種方向轉出來都不一樣；含飽和色，色彩轉換錯了看得出來），再用各格式的函式庫編碼，沒有授權的問題。AVIF 以 libavif 官方的 `avifenc` 從同樣的圖案產生（開發時使用一次，見待確認問題 2）
- 涵蓋的情況：

| 格式 | 情況 |
|------|------|
| JPEG | 基線、漸進式、灰階、CMYK、ICC（Display P3）、EXIF 方向 1–8、被截斷、損毀 |
| PNG | 全彩、透明、灰階、調色盤（含透明）、16 位元、交錯式、ICC、被截斷、CRC 錯誤、宣稱的尺寸超過上限 |
| WebP | 有損、無損、透明、ICC、動畫（第一格）、損毀 |
| AVIF | 8 位元、10 位元、透明、旋轉、鏡像、ICC、CICP（Display P3）、損毀 |
| JPEG XL | 無損、有損、透明、方向、16 位元、ICC、損毀 |
| GIF、BMP、TIFF | GIF 靜態與動畫（第一格）、透明；BMP 24 與 32 位元；TIFF 全彩、方向、ICC |
| 其他 | 副檔名錯誤（例如 `.jpg` 實際是 PNG）、HEIC（只有檔頭，確認訊息）、未知的格式、空檔案 |

### 解碼檢查工具

`tsuzuku-decode-check`：解碼一個資料夾中的所有圖片，列出結果；可以把解碼結果存成 PNG，與其他看圖軟體比對。

```
tsuzuku-decode-check <資料夾或檔案> [--recursive] [--png <輸出資料夾>] [--csv <報表檔>] [--max-megapixels <數值>]
```

- 每個檔案一列：結果（OK、WARNING、ERROR）、實際格式（與副檔名不同時標示）、尺寸、方向、色彩、解碼耗時、檔名，以及警告或錯誤的原因
- 最後列出統計：各結果、各格式的數量，以及最慢的幾個檔案
- `--png`：把轉正、轉成 sRGB 的結果存成 PNG，保留原本的資料夾結構
- `--csv`：完整的報表（UTF-8，可以用 Excel 開啟）
- 以多個執行緒同時解碼，只讀取，不會改動任何檔案
- 輸出為英文，與記錄檔相同（錯誤訊息多半來自函式庫，本來就是英文）

輸出的樣子（示意）：

```
Result   Format  Size       Orient  Colour           Decode ms  File
OK       JPEG    1600x2400  1       sRGB                  12.3  001.jpg
OK       PNG     1600x2400  -       Display P3 > sRGB      8.1  002.png
WARNING  WebP    1600x2400  -       sRGB                   9.4  003.jpg  extension .jpg, actually WebP
ERROR    HEIC    -          -       -                        -  004.heic  decode: HEIC is not supported in this version

120 files: 117 OK, 2 warnings, 1 error. JPEG 100, PNG 17, WebP 2, HEIC 1.
```

### 模糊測試

- 以 libFuzzer 與 AddressSanitizer 測試：格式判斷、各解碼器的串接程式、EXIF 解析，以測試圖片集作為起始的語料
- CMake 選項 `TSUZUKU_BUILD_FUZZERS`（預設關閉）。本機以 MSVC 的 `/fsanitize=fuzzer` 執行；CI 新增一個 Linux（Clang）的工作，每個目標執行數分鐘
- 發現的問題先寫成能重現的單元測試再修正

## 畫面

沒有新的畫面；解碼檢查工具的輸出見上面的示意。

## 工作項目

每一項都先寫測試再實作。

- [x] 1. **`LoadError`、`ErrorCenter` 與日誌分類 `tsuzuku.image`**
  - 測試：`tests/diagnostics/test_ErrorCenter.cpp`：回報、從背景執行緒回報、清除、signal
- [x] 2. **`Vfs::Read()`**：檔案系統的讀取、檔案大小的上限，壓縮檔內的位置回報「尚未支援」
  - 測試：`tests/vfs/test_FileSystemBackend.cpp`、`tests/vfs/test_Vfs.cpp` 加上讀取、找不到、拒絕存取、資料夾、超過大小上限
- [x] 3. **測試圖片集的工具與比對**：`tools/make-test-images`（測試圖案與參考圖、各格式的寫出）、`tests/images/README.md`（每張圖的用途與重新產生的方法）、測試用的比對函式（完全相同、平均誤差、四角顏色）
  - 測試：比對函式本身的測試；圖案在八種方向下都不同
- [x] 4. **`FormatSniffer`**：各格式的檔頭、HEIC、未知、太短的檔案
  - 測試：`tests/image/test_FormatSniffer.cpp`
- [x] 5. **解碼器介面、`Orientation`、`ColorManagement`**：EXIF 解析與八種方向的套用、ICC 與 CICP 轉成 sRGB
  - 測試：`tests/image/test_Orientation.cpp`（含損毀的 EXIF）、`tests/image/test_ColorManagement.cpp`
- [x] 6. **JPEG 解碼器**（libjpeg-turbo）
- [x] 7. **PNG 解碼器**（libpng）
- [x] 8. **WebP 解碼器**（libwebp）
- [x] 9. **AVIF 解碼器**（libavif + dav1d）
- [x] 10. **JPEG XL 解碼器**（libjxl）
- [x] 11. **Qt 解碼器（GIF、BMP、TIFF）與 HEIC 的訊息**
  - 6–11 各自把對應的圖片加入測試圖片集；測試 `tests/image/test_<格式>Decoder.cpp`：與參考圖比對、檔頭資訊、像素上限、被截斷與損毀的檔案
- [x] 12. **`ImageLoader`**：整個流程、像素上限的設定、副檔名不一致的警告、各步驟的耗時、錯誤的階段與原因
  - 測試：`tests/image/test_ImageLoader.cpp`：以測試圖片集跑完整流程；`tests/core/test_Settings.cpp` 加上 `performance.max_image_megapixels`
- [x] 13. **解碼檢查工具**：參數、輸出、統計、PNG 與 CSV、多執行緒
  - 測試：`tests/tools/test_DecodeCheck.cpp`：以測試圖片集執行，檢查輸出的結果與統計、存出的 PNG
- [x] 14. **模糊測試**：`fuzz/` 的目標、CMake 選項、CI 的工作；本機以 MSVC 各執行一段時間，發現的問題補上單元測試並修正
- [x] 15. **文件**：project_plan（介面的調整、設定項目、目錄樹）、BUILD.md（解碼檢查工具、模糊測試的建置與執行）

## 驗收清單

命令以 PowerShell 的寫法。

驗收前的準備：
1. 建置：`scripts\build.cmd build`

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 執行 `build\dev\tsuzuku-decode-check.exe tests\images --recursive` | 正常的圖片都是 OK；損毀、被截斷、HEIC、未知格式的檔案是 ERROR 或 WARNING，並說明原因；最後列出統計 | |
| 2 | 執行 `build\dev\tsuzuku-decode-check.exe tests\images --recursive --png "$env:TEMP\tsuzuku-decoded"`，用 Windows 的「相片」或其他看圖軟體開啟輸出的 PNG | 全部是正的（八種方向、旋轉、鏡像都轉正）；顏色與 `tests\images\reference` 中的參考圖相同 | |
| 3 | 對自己的收藏執行，例如 `build\dev\tsuzuku-decode-check.exe "D:\漫畫" --recursive --csv "$env:TEMP\decode-report.csv"` | 沒有預期外的失敗；失敗的都有清楚的原因；記下總共的時間 | |
| 4 | 從收藏中挑幾張（手機拍的照片、有色彩描述檔的圖、特別大的圖），以 `--png` 存出，與 Honeyview 或 MangaMeeyaCE 比較 | 方向與顏色相同 | |
| 5 | 對 `tests\images\broken` 執行 | 程式沒有當掉，每個檔案都有階段與原因 | |
| 6 | 加上 `--max-megapixels 1` 對收藏中的一個資料夾執行，例如 `build\dev\tsuzuku-decode-check.exe "D:\漫畫\某一本" --max-megapixels 1`（測試圖片集的圖片都很小，看不出差別） | 大於 100 萬像素的頁面是 ERROR，原因為「more than the limit of 1 megapixels」，統計的 Errors 為 too large；不會解碼 | |
| 7 | 模糊測試的 CI 結果（交付前我執行並回報） | 沒有發現當機或記憶體錯誤 | |

## 待確認問題

已確認（2026-11-16）：

1. **收藏的形式**：資料夾中的圖片。解碼檢查工具在 M4 就能直接檢查，不需要處理壓縮檔
2. **AVIF 的測試圖片**：照建議，開發時下載 libavif 官方的 `avifenc`，只用來產生測試圖片；工具不放進專案，程式與 CI 都不需要它
3. **CI**：可以，實作完成、交付驗收前執行一次

## 實作時的決定

1. **測試圖片的第二意見**：產生的圖片除了與參考圖比對，也以 Qt 自己的讀取器（JPEG、PNG）讀一次，確認產生器寫出的就是 manifest 所說的樣子（方向、顏色），避免產生器與解碼器犯同樣的錯而互相掩蓋
2. **libpng 的錯誤處理**：libpng 以 `setjmp`／`longjmp` 回報錯誤（C++ 中也是它文件上的用法）。呼叫 `setjmp` 的兩個函式不放任何有解構子的物件，跳回時不會略過解構；MSVC 對 C++ 中的 `setjmp` 一律警告（C4611），只在這兩個函式關閉這個警告並註明理由。另外兩種做法都不合適：libpng 的簡化介面拿不到 ICC 描述檔，也無法保留被截斷檔案已讀到的列；從 C 的程式碼中丟出 C++ 例外則不具可攜性
3. **被截斷的 PNG 保留已讀到的列**，並在警告中說明讀到第幾列，與瀏覽器相同。PNG 的 gAMA、cHRM 不套用（只用 ICC），與多數看圖軟體相同
4. **AVIF 的測試圖片**：以 libavif 1.4.2 官方發行的 `avifenc`（GitHub 的 windows-artifacts.zip，與專案的 libavif 同一版）從同樣的測試圖案產生，只在開發時使用；產生工具加上 `--avifenc` 選項，沒有給時保留資料夾中已有的 AVIF 檔案，其他格式照常重新產生。影像序列的檔頭含有建立時間，產生後歸零，輸出才會每次相同。Qt 沒有 AVIF 的讀取器，改以 Edge（Chromium 自己的解碼器）開啟產生的檔案，確認旋轉、鏡像與 Display P3 都正確
5. **AVIF 採寬鬆的檢查**（`AVIF_STRICT_DISABLED`）：接受缺少規格要求、但解碼用不到的 box（例如 pixi）的檔案，與瀏覽器相同；dav1d 先以單執行緒解碼（M8 調整）。HDR（PQ、HLG）不做色調對應，加上警告
6. **JPEG XL 的色彩只有一部分交給 libjxl**：有損的檔案（XYB）由 libjxl 直接輸出 sRGB；無損或由 JPEG 重新壓縮的檔案，色彩空間不是 sRGB 時，取 libjxl 給的 ICC 描述檔（檔案只有內建的色彩描述時由它產生），交給 `ColorManagement` 以 Qt 轉換。計畫原本寫全部由 libjxl 轉換，但這類檔案要另外接上 libjxl 的色彩管理模組，遇到它無法使用的描述檔時整張圖都解不出來；交給 Qt 則與其他格式相同，照原本的數值顯示並加上警告。方向照計畫由 libjxl 套用。被截斷的檔案以 `JxlDecoderFlushImage` 取出已解出的部分並加上警告。測試圖片比計畫多了灰階、有損的 Display P3，以及由 JPEG 無損重新壓縮的檔案（收藏中的 JPEG XL 多半是這樣來的）。Qt 與 Windows 10 的 Edge 都沒有 JPEG XL 的解碼器，這些圖片沒有第二意見；轉正由 libjxl 依規格處理，不經過專案的程式碼，結果與另外畫出的參考圖相符
7. **交給 Qt 的格式另外檢查檔案結構**：`QImageReader` 只用 `FormatSniffer` 判斷的格式讀取（不再自行猜測）。Qt 遇到被截斷的 GIF、BMP 會解出讀得到的部分、其餘填黑，卻不回報錯誤，所以另外走一次檔案結構（`FileStructure`：GIF 的區塊、BMP 檔頭算出的像素結尾），被截斷時加上警告；Qt 的 TIFF 讀取器回報的頁數不可靠（同一個讀取器第一次問是 1），頁數改由 TIFF 的目錄鏈計算。多頁 TIFF 不算動畫：只顯示第一頁並加上警告。Qt 拒絕寬 × 高超過 16384 × 16384 的 BMP 檔頭，這種檔案回報「損毀」而不是「超過像素上限」，測試改用 20000 × 10000。Qt 的配置上限是全域設定，由擁有像素上限的 `ImageLoader` 設定（工作項目 12）。Qt 寫不出的 GIF、32 位元 BMP、多頁 TIFF 由產生器依規格寫出，並以 Edge（GIF、BMP）與 Windows 的 WIC（TIFF 的頁數、方向標記、ICC）確認；GIF 的透明另外加了一張右下角全透明的參考圖
8. **找解碼器與不支援的格式**：`FindDecoder()` 依格式給出共用的解碼器，HEIC 回報「不支援」並說明此版本不支援 HEIC，未知的格式回報「未知的格式」。空檔案在測試圖片集中預期為「損毀」（檔案是壞的，而不是格式不明），由 `ImageLoader` 判斷
9. **`ImageLoader` 的細節**：
   - `Load()` 從 `Vfs` 讀取；另有 `Decode()` 接受已讀進記憶體的內容（模糊測試用）
   - 先以解碼器的 `ReadInfo()` 讀檔頭，取得檔案中的尺寸與方向（包括由 libjxl、Qt 自己轉正的格式），檢查像素上限後才解碼；解碼器本身也再檢查一次
   - 先轉色彩再轉正：結果相同，CMYK 先轉成 RGB 再轉正比較單純
   - 副檔名與實際格式不同時加上警告（例如「extension .jpg, actually PNG」）；沒有副檔名的檔案不警告
   - 結果附上檔案中的尺寸與方向、色彩空間與是否轉換、位元深度、影格數、警告，以及讀取與解碼（含色彩與轉正）的耗時
   - 像素上限可以低於設定的範圍（解碼檢查工具的 `--max-megapixels 1`）：10–1000 的範圍只用來檢查設定檔
   - Qt 的配置上限至少為像素上限 × 8 位元組（16 位元的 TIFF），進位到 MB。它是全域的設定，只調高、不調低，免得之後建立的載入器降低另一個載入器需要的上限（程式碼審查時發現）；像素上限最多 1,000 億，計算不會溢位
   - 失敗與有警告的圖片都以警告等級寫入記錄檔（分類 `tsuzuku.image`）
10. **解碼檢查工具的細節**：
    - 工作放在程式庫 `tsuzuku_decode_check`，`main.cpp` 只處理命令列與輸出，測試直接呼叫同一套程式
    - 只檢查副檔名屬於已知圖片格式的檔案（含 HEIC，才看得到「不支援」），其他檔案略過；依自然排序，以多個執行緒同時解碼，每一列依檔案順序在知道結果時立刻印出
    - 多了 `--threads <n>`（預設每個處理器一個），方便比較耗時
    - Windows 的主控台以 UTF-16 輸出（`WriteConsoleW`），任何字碼頁都能正確顯示日文、中文檔名，也不改動主控台的設定；導向到檔案或管線時輸出 UTF-8。PowerShell 5.1 的 `>` 會依主控台的字碼頁轉換，完整的報表請用 `--csv`
    - `--png` 的檔名是原檔名加上 `.png`（`001.jpg.png`），同名的 `001.jpg` 與 `001.png` 不會互相覆蓋；需要的資料夾在開始解碼前一次建立（多個執行緒同時建立同一個新資料夾時，`QDir::mkpath()` 偶爾失敗）。`--csv` 為 UTF-8（含 BOM）、CRLF 換行，Excel 可以直接開啟
    - 結束代碼：全部解碼成功為 0，有檔案失敗為 1，輸入或輸出無法使用為 2
    - 工具關閉 `tsuzuku.*` 的記錄輸出：表格已經包含同樣的資訊
    - 對整個測試圖片集執行時發現灰階參考圖帶著 RGB 的 ICC（libpng 會警告），已修正產生器
11. **模糊測試的做法**：
    - 九個目標：`fuzz_parsers`（格式判斷、EXIF、GIF／BMP／TIFF 的結構），以及每個解碼器一個（解碼後也做色彩轉換與轉正）。像素上限設為 400 萬，讓每次輸入都很快
    - 模糊測試的建置只有 `tsuzuku_core` 與這些目標：加上 libFuzzer 涵蓋率的程式碼要連結 libFuzzer 的執行期，程式本身、單元測試與工具在這個設定下不建置（CMake 會拒絕）。Windows 由 windeployqt 把 Qt 放到目標旁邊，AddressSanitizer 的 DLL 從編譯器的資料夾複製
    - MSVC 的 AddressSanitizer 不能與 Debug 的執行期檢查並用，所以用 RelWithDebInfo；preset 為 `windows-fuzz`、`linux-fuzz`、`ci-linux-fuzz`（本機另加 `dev-fuzz`）
    - CI 的工作以 Clang 18 建置，每個目標執行 `fuzz_seconds` 秒（預設 120）；vcpkg 的套件與 Linux 的建置相同，沿用它的快取
    - 第三方函式庫沒有加上 AddressSanitizer：它們內部的記憶體錯誤只有在當機時才會發現（它們本身由 OSS-Fuzz 持續測試）
    - 建置九個目標時發現 vcpkg DLL 的複製在同時連結時會互相覆蓋，已改為每個資料夾複製一次
    - 本機以 MSVC 執行：九個目標同時各執行 10 分鐘，共約 1,000 萬次輸入（JPEG XL 最慢，約 4.8 萬次），沒有發現當機或記憶體錯誤
    - CI 的模糊測試（Linux、Clang）找到一個問題：動畫 WebP 宣告巨大的畫布時，libwebp 的動畫解碼器先配置整個畫布（約 4 GB），像素上限才檢查。經由 `ImageLoader` 時會先以檔頭檢查而不受影響，但解碼器本身違反約定；已改為先檢查，找到的輸入寫成單元測試。本機沒有找到，是因為 Windows 上的 libFuzzer 不能限制單次配置的大小（`-malloc_limit_mb`），配置失敗時只當成損毀的檔案：兩個平台都要跑
12. **交付前的程式碼審查**（`/code-review`，整個節點的變更）：
    - 修正七個錯誤，各自先寫成能重現的測試：灰階描述檔的透明圖片失去透明度；新建的 `ImageLoader` 降低全域的 Qt 配置上限；像素上限極大時溢位（含解碼檢查工具的 `--max-megapixels`）；被截斷的不透明 WebP 留下 alpha 不是 255 的像素；只有一格的 WebP 動畫也加上警告；被截斷的 WebP 丟掉 ICC 描述檔；ftyp 的大小為 0 或 1 時把 AVIF 誤判為 HEIC
    - 六個解碼器相同的錯誤函式整合為 `SetDecodeError()`；兩個測試的名稱補上情境
    - 留到 M5：`ImageLoader` 先以 `ReadInfo()` 讀檔頭再 `Decode()`，檔頭會解析兩次（JPEG XL 的動畫會數兩次影格）。不影響結果，M5 量測縮圖的效能時再決定是否合併
    - 之後自己試跑驗收步驟時，另外發現解碼檢查工具的 `--png` 偶爾少寫 PNG（見 10），已修正並加強測試

## 驗收說明

- **完成**：工作項目 1–15。全部 38 個測試執行檔通過、建置沒有警告、格式檢查通過；測試圖片集 94 個檔案（含 4 張參考圖）都走過完整的載入流程；模糊測試在本機（MSVC）九個目標各執行 10 分鐘，修正程式碼審查的問題後再各執行 4 分鐘，沒有發現問題；`/code-review` 的 10 項處理見「實作時的決定」12；CI：第四次執行全部通過（Windows、macOS、Linux 的建置與測試、格式檢查、模糊測試），前三次發現的問題與修正見工作紀錄
- **建置**：`scripts\build.cmd build`。解碼檢查工具在 `build\dev\tsuzuku-decode-check.exe`；用法見 [BUILD.md](../BUILD.md) 的「解碼檢查工具」，`--help` 也會列出
- **工具的輸出**：每個檔案一列（結果、依檔頭判斷的格式、轉正後的尺寸、檔案中的方向、色彩、解碼毫秒、檔名、原因），最後是統計。結束代碼：全部解碼成功為 0，有檔案失敗為 1（測試圖片集有故意損毀的檔案，所以是 1）
- **只讀取**：工具不會修改收藏中的任何檔案；`--png`、`--csv` 只寫到你指定的位置
- **速度**：`build\dev` 是 Debug 建置，解碼比正式版慢數倍。第 3 項想記下接近實際的時間，可以先執行 `scripts\build.cmd build dev-release`，改用 `build\dev-release\tsuzuku-decode-check.exe`
- **PowerShell**：以 `>` 把輸出存成檔案時，PowerShell 5.1 會依主控台的字碼頁轉換，日文、中文檔名可能變成亂碼；要保存結果請用 `--csv`（直接在主控台顯示沒有這個問題）
- **已知的限制**：
  - 動畫（GIF、WebP、AVIF、JPEG XL）只顯示第一格，並標示 WARNING（M12）
  - HEIC 不支援，回報「HEIC is not supported in this version」
  - HDR（PQ、HLG）的圖片不做色調對應，並標示 WARNING
  - 被截斷的 GIF、BMP 由 Qt 解碼，未解出的部分是黑色；其他格式是灰色或透明
  - 寬 × 高超過 16384 × 16384 的 BMP，Qt 不讀，回報「損毀」而不是「超過像素上限」
  - 壓縮檔內的圖片要到 M9
- **請特別留意**：第 3、4 項（你自己的收藏）是這個節點最重要的檢查。有預期外的 ERROR 或 WARNING 時，把那幾列（或 CSV）給我，我會判斷是檔案本身的問題還是解碼器的問題

## 工作紀錄

### 2026-11-16

- 完成：節點計畫的草稿；負責人確認待確認問題（收藏是資料夾中的圖片、AVIF 測試圖以 avifenc 產生、完成時執行一次 CI）
- 完成：工作項目 1–15，每項各自 commit 並 push；全部 38 個測試執行檔通過
- 自我驗證：
  - 測試圖片的第二意見：JPEG、PNG、WebP 以 Qt 的讀取器，AVIF、GIF、BMP 以 Edge（Chromium 自己的解碼器）開啟，TIFF 以 Windows 的 WIC 檢查頁數、方向標記與 ICC（見「實作時的決定」1、4、7）
  - 以解碼檢查工具檢查整個測試圖片集，並把 `--png` 的結果排在一頁上以 Edge 截圖：全部轉正、顏色與參考圖相同；被截斷的檔案顯示已解出的部分
  - 程式截圖：仍可正常開啟與瀏覽資料夾
  - 模糊測試：本機以 MSVC 九個目標各執行 10 分鐘（約 1,000 萬次輸入），修正審查的問題後再各執行 4 分鐘，都沒有發現問題
  - `/code-review`（整個節點）：10 項中修正 7 個錯誤、整合重複的函式、修正兩個測試名稱，1 項效能問題留到 M5（「實作時的決定」12）
  - 試跑驗收步驟：發現 `--png` 偶爾少寫 PNG，已修正
- CI 的第一次執行（負責人同意的那一次，run 43831559292）：
  - Windows（建置與全部測試，RelWithDebInfo）、格式檢查：通過
  - macOS：建置失敗。測試檔的 `Q_DECLARE_METATYPE` 放在使用之後，MSVC 接受、Clang 拒絕。改為在 `TestImages.h` 宣告一次
  - Linux：建置失敗。測試圖片產生器中省略成員的指定初始化，GCC 13 以 `-Wmissing-field-initializers` 警告（視為錯誤）。改為先建立具名的選項；產生的圖片完全相同。GCC 在失敗前已把核心程式庫全部編譯過，沒有警告
  - 模糊測試（Clang 18，九個目標各 120 秒）：建置通過；`fuzz_webp` 找到動畫 WebP 先配置畫布再檢查像素上限的問題（「實作時的決定」11），已修正並寫成單元測試；其他八個目標沒有發現問題
  - 本機嘗試以 clang-cl 檢查這類錯誤：61 個檔案都能編譯，但 clang-cl 為了與 MSVC 相容，同樣接受放在後面的 `Q_DECLARE_METATYPE`，不能代替 macOS 與 Linux 的建置，因此需要再執行一次 CI
- 遇到的問題：
  - libjxl 要另外接上色彩管理模組才能轉換無損圖片的顏色，而無法使用的描述檔會讓整張圖解不出來：改為只有有損的檔案交給 libjxl（「實作時的決定」6）
  - Qt 默默解出被截斷的 GIF、BMP，TIFF 的頁數第一次問是 1：另外檢查檔案結構（「實作時的決定」7）
  - 灰階參考圖被 Qt 寫進 RGB 的 ICC：解碼檢查工具檢查參考圖時發現，已修正產生器
  - `.gitattributes` 的 `* text=auto` 會把看起來像文字的測試檔當成文字檔：測試圖片集改為照原樣保存
  - 多個執行檔同時連結時，複製 vcpkg DLL 會互相覆蓋（建置九個模糊測試目標時出現）：改為每個資料夾複製一次
  - 模糊測試的建置：加上 libFuzzer 涵蓋率的程式碼要連結 libFuzzer 的執行期，程式本身因此不能一起建置；MSVC 的 AddressSanitizer 不能用 Debug（「實作時的決定」11）
  - libwebp 的編碼器與 muxer 都會把只有一格的動畫寫成靜態圖片：測試檔依容器規格直接寫出
  - 偶發的建置問題：有一次連結時 `tsuzuku_core.lib` 回報符號表損毀，重試即正常（推測是防毒軟體在檢查剛寫出的檔案）；有一次產生器覆寫參考圖時被拒絕存取，是 Avast 的勒索軟體防護擋下的（專案在受保護的「桌面」底下，剛編譯、未簽章的程式連續改寫圖片，負責人看到 Avast 的提示），重試即正常，測試圖片沒有受到影響
- CI 的第二次執行（負責人同意，run 43839712257）：Windows、格式檢查、模糊測試（九個目標，沒有發現問題）通過；macOS、Linux 這次編譯到 M3.5 的 `test_Theme`、`test_ThumbnailDelegate` 時失敗：以值取用 `QByteArray` 的 range-for，Clang 與 GCC 以 `-Wrange-loop-construct` 警告（M3.5 沒有在 macOS、Linux 上建置過，第一次 CI 在更早的錯誤就停下）。改為以參考取用：這是 M4 範圍外的檔案，但不改 CI 無法通過
  - 這次 GCC 已編譯過全部原始檔，只剩 `test_Icons.cpp`、`test_DecodeCheck.cpp` 沒有排到；以 clang-cl 檢查全部 96 個原始檔，修正後沒有錯誤（clang-cl 能發現這類警告，但發現不了第一次的兩種問題）
- 停在：交付驗收；macOS、Linux 的建置還要再執行一次 CI 確認，需要負責人同意
- 下一步：負責人驗收
- CI 的第三次執行（負責人同意，run 43885539570；模糊測試每個目標 10 秒，第二次已各跑 120 秒）：Windows、格式檢查、模糊測試通過；macOS、Linux 的建置通過，38 個測試中 37 個通過（M4 的測試全部通過）。失敗的是 M3 的 `test_FileSystemBackend`：測試在 QFile 把資料寫到磁碟之前就設定修改時間，macOS、Linux 關檔時又把時間更新為現在（Windows 不會）。改為先 flush 再設定（與 `test_Logger` 相同）；正式的程式碼沒有問題
- CI 的第四次執行（負責人同意，run 43888381930）：全部通過，包括 Windows、macOS、Linux 的建置與 38 個測試、格式檢查與模糊測試
- 負責人驗收通過（2026-11-16），驗收時沒有提出問題；另外詢問了 Avast 的提示（見「遇到的問題」），程式碼簽章記為 M20 的建議。合併到 main

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|

## 結果

- 通過日期：2026-11-16（負責人判定通過）
- 延後的項目：`ImageLoader` 的檔頭解析兩次（程式碼審查的效能建議），M5 量測縮圖效能時再決定；其餘範圍都已完成
