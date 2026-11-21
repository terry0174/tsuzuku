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

動畫（M12）以同樣的顏色畫出多格：第一格是測試圖案，之後的影格在畫面的一部分畫上方塊，檢查透明、GIF 的三種 disposal、WebP 的混合與清除、各格的顯示時間與循環次數。每一格解碼後整個畫面應有的樣子由產生工具算出，存成以檔名命名的參考圖，例如 `qt/animation.gif` 的第 3 格是 `reference/qt-animation-3.png`；兩格的簡單動畫直接用 `pattern-rgb.png` 與轉半圈的 `pattern-rgb-180.png`。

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
| `frames` | 動畫的每一格（M12）：`reference` 是這一格解碼後整個畫面的參考圖（依 `compare` 比對），`delay` 是檔案中的顯示時間（毫秒）；第一格與 `reference` 相同。被截斷的動畫只列出截斷之前完整的影格 |
| `plays` | 動畫依檔案播放幾次，0 為一直循環。GIF 的 NETSCAPE2.0 記的是第一次之後重複的次數，這裡已經加上 1；沒有這個擴充的 GIF 播放一次 |
