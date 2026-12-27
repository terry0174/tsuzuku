# 測試用的 AVIF

測試圖片集（[tests/images](../images)）之外、單元測試另外用到的 AVIF。測試圖片集的圖片都是 64×48 的測試圖案，數量也由解碼檢查工具的測試核對，所以放在這裡。

| 檔案 | 內容 | 用在 |
|------|------|------|
| `tile-128x96.avif` | 128×96 的單張圖片（四個角顏色不同的漸層）。`test_AvifDecoder` 以它的影像資料組成 2×1 的 grid：grid 的每一格至少要 64×64（MIAF），測試圖片集的圖片不夠大 | `test_AvifDecoder` 的 grid（[M31-bug-fixes.md](../../docs/milestones/M31-bug-fixes.md) 的工作項目 2） |

`tile-128x96.avif` 以 libavif 1.4.2 官方發行的 `avifenc`（GitHub 的 windows-artifacts.zip，與專案的 libavif 同一版；只在產生時使用，同測試圖片集，見 [M4-image-decoding.md](../../docs/milestones/M4-image-decoding.md)）從 Python 寫出的 PNG 產生：

```text
avifenc -d 8 -y 444 -q 90 --jobs 1 --speed 6 tile-128x96.png tile-128x96.avif
```

PNG 的像素：第 x 欄、第 y 列是 (255·x/127, 255·y/95, 255 − (紅 + 綠)/2)，各取整數。
