# 測試圖片集

解碼器的單元測試、模糊測試的起始語料，以及解碼檢查工具的驗收都使用這裡的圖片（設計見 [M4-image-decoding.md](../../docs/milestones/M4-image-decoding.md) 的「測試圖片集」）。

## 來源

所有圖片都由 [tools/make-test-images](../../tools/make-test-images) 畫出測試圖案，再以專案使用的函式庫編碼；AVIF 以 libavif 官方的 `avifenc` 從同樣的圖案產生；Qt 無法寫出的 GIF、32 位元 BMP 與多頁 TIFF 依格式的規格直接寫出（以 Edge 與 Windows 的 WIC 確認過）。沒有任何第三方的圖片，可以自由散布。

重新產生（覆寫這個資料夾中的圖片與 `manifest.json`；輸出每次都相同，Git 只會看到真正的改變）：

```powershell
scripts\build.cmd build
build\dev\tsuzuku-make-test-images.exe tests\images
```

## 測試圖案

64 × 48 像素，分成四塊不同的顏色（左上紅、右上綠、左下藍、右下黃）。八種方向會把四種顏色排成八種不同的樣子（其中一半寬高互換），方向錯了一定看得出來；顏色是飽和色，沒有轉換色彩描述檔也看得出來。另有透明度不同的四塊（255、192、128、64）、右下角完全透明的一種（GIF 只有一個透明色），以及四種灰階。

## 資料夾

| 資料夾 | 內容 |
|--------|------|
| `reference/` | 參考圖：轉正、sRGB 的 8 位元 PNG，是解碼結果應該有的樣子 |
| `jpeg/`、`png/`、`webp/`、`avif/`、`jxl/`、`qt/` | 各格式的正常圖片與特殊情況 |
| `broken/` | 損毀、被截斷、宣稱的尺寸超過上限的檔案 |
| `other/` | 副檔名錯誤、只有 HEIC 檔頭、未知格式、空檔案 |

## manifest.json

列出每張圖片與解碼結果應該有的樣子：

| 欄位 | 意思 |
|------|------|
| `file` | 圖片，相對於這個資料夾 |
| `reference` | 參考圖；預期失敗的檔案沒有 |
| `compare` | `exact`：每個像素的每個色版相差在 2 以內（色彩轉換的進位）；`lossy`：四塊的顏色在容許的誤差內，平均誤差也小；`partial`：尺寸與參考圖相同，內容不比對（例如被截斷的檔案） |
| `warning` | 解碼的警告中應該出現的字 |
| `error` | 預期的失敗原因（`LoadError` 的分類，例如 `corrupt`） |
| `description` | 這張圖檢查什麼 |
