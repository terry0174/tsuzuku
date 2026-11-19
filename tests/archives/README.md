# 測試用的壓縮檔

模糊測試 `fuzz_zip` 的起始語料（[M9-zip-cbz.md](../../docs/milestones/M9-zip-cbz.md) 的工作項目 2）。單元測試不用這裡的檔案：它們在測試中以 [ZipWriter.h](../archive/ZipWriter.h) 產生需要的壓縮檔。

| 檔案 | 內容 |
|------|------|
| `stored-and-deflated.zip` | 未壓縮與 Deflate 的項目、資料夾的項目、UTF-8 的檔名（有 UTF-8 旗標） |
| `bzip2.zip` | BZIP2 的項目 |
| `lzma.zip` | LZMA 的項目 |
| `shift-jis.zip` | Shift-JIS 的檔名（表紙.jpg），沒有 UTF-8 旗標 |
| `empty.zip` | 沒有項目的壓縮檔 |
| `lzma-3gb-window.zip` | `fuzz_zip` 找到的輸入：LZMA 的項目在標頭要求約 3 GB 的字典。libzip 沒有設上限時，liblzma 就照著配置（[M9-zip-cbz.md](../../docs/milestones/M9-zip-cbz.md) 的「實作時的決定」9）；留在語料中，再出現時模糊測試立即失敗 |

除了 `lzma-3gb-window.zip`，都以 Python 的 `zipfile` 產生（2026-11-19），內容是 JPEG 的檔頭加上固定的位元組，不是真的圖片；Shift-JIS 的檔名先以同樣長度的 ASCII 名稱寫出，再把兩處標頭中的名稱換成 Shift-JIS 的位元組。
