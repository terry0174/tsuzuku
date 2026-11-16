# M4 圖片解碼

- 狀態：實作中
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
| 6 | 加上 `--max-megapixels 1` 對 `tests\images` 執行 | 大於 100 萬像素的圖片回報「超過像素上限」，不會解碼 | |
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
    - `--png` 的檔名是原檔名加上 `.png`（`001.jpg.png`），同名的 `001.jpg` 與 `001.png` 不會互相覆蓋；`--csv` 為 UTF-8（含 BOM）、CRLF 換行，Excel 可以直接開啟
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

## 驗收說明

## 工作紀錄

### 2026-11-16

- 完成：節點計畫的草稿；負責人確認待確認問題（收藏是資料夾中的圖片、AVIF 測試圖以 avifenc 產生、完成時執行一次 CI）
- 下一步：從工作項目 1 開始實作

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|

## 結果

- 通過日期：
- 延後的項目：
