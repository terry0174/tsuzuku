# 測試用的壓縮檔

模糊測試的起始語料：`fuzz_zip`（ZIP，[M9-zip-cbz.md](../../docs/milestones/M9-zip-cbz.md) 的工作項目 2）與 `fuzz_libarchive`（RAR、7z、TAR，[M17-rar-7z.md](../../docs/milestones/M17-rar-7z.md)）。

單元測試大多在測試中產生需要的壓縮檔：ZIP 以 [ZipWriter.h](../archive/ZipWriter.h)，7z、TAR 以 libarchive（[LibarchiveWriter.h](../archive/LibarchiveWriter.h)）。寫不出來的才讀這裡的檔案（`test_LibarchiveReader`、`test_ArchiveFactory`）：RAR（只有 WinRAR 能建立），以及不是 solid 或加密的 7z（libarchive 寫出的 7z 都是 solid，也不能加密）。

## ZIP（M9）

| 檔案 | 內容 |
|------|------|
| `stored-and-deflated.zip` | 未壓縮與 Deflate 的項目、資料夾的項目、UTF-8 的檔名（有 UTF-8 旗標） |
| `bzip2.zip` | BZIP2 的項目 |
| `lzma.zip` | LZMA 的項目 |
| `shift-jis.zip` | Shift-JIS 的檔名（表紙.jpg），沒有 UTF-8 旗標 |
| `empty.zip` | 沒有項目的壓縮檔 |
| `lzma-3gb-window.zip` | `fuzz_zip` 找到的輸入：LZMA 的項目在標頭要求約 3 GB 的字典。libzip 沒有設上限時，liblzma 就照著配置（[M9-zip-cbz.md](../../docs/milestones/M9-zip-cbz.md) 的「實作時的決定」9）；留在語料中，再出現時模糊測試立即失敗 |

除了 `lzma-3gb-window.zip`，都以 Python 的 `zipfile` 產生（2026-11-19），內容是 JPEG 的檔頭加上固定的位元組，不是真的圖片；Shift-JIS 的檔名先以同樣長度的 ASCII 名稱寫出，再把兩處標頭中的名稱換成 Shift-JIS 的位元組。

## RAR（M17）

### `libarchive/`

libarchive 3.8.9 的測試資料（[`libarchive/test/`](https://github.com/libarchive/libarchive/tree/v3.8.9/libarchive/test) 中的 `*.rar.uu`，解開 uuencode 後的檔案，內容未改）。授權見同一個資料夾的 `COPYING`（libarchive 的授權，與上游逐位元組相同）。

| 檔案 | 內容 |
|------|------|
| `test_read_format_rar.rar` | RAR 4：`test.txt`、`testdir/test.txt`、符號連結 `testlink`、空的資料夾 |
| `test_read_format_rar_unicode.rar` | RAR 4：Unicode 的日文名稱，與一個以原始位元組（UTF-8）存放的名稱 |
| `test_read_format_rar_encryption_data.rar` | RAR 4：只加密內容 |
| `test_read_format_rar_encryption_header.rar` | RAR 4：連檔名也加密 |
| `test_read_format_rar_invalid1.rar` | RAR 4：損毀 |
| `test_read_format_rar5_stored.rar` | RAR 5：不壓縮的 `helloworld.txt` |
| `test_read_format_rar5_multiple_files.rar` | RAR 5：不是 solid，幾個檔案 |
| `test_read_format_rar5_multiple_files_solid.rar` | RAR 5：solid，幾個檔案 |
| `test_read_format_rar5_unicode.rar` | RAR 5：Unicode 的名稱（表情符號等） |
| `test_read_format_rar5_encrypted.rar` | RAR 5：部分的檔案只加密內容 |
| `test_read_format_rar5_encrypted_filenames.rar` | RAR 5：連檔名也加密 |
| `test_read_format_rar5_truncated_huff.rar` | RAR 5：損毀 |

### `rar4-solid-flag.rar`、`rar4-solid-encrypted-names.rar`

由 `libarchive/` 的檔案改成：主標頭加上 solid 的旗標（0x0008），並重新計算標頭的 CRC（從標頭的類型到結尾的 CRC32，取低 16 位元）。用來測試 RAR 4 以前的 solid 壓縮檔的判斷（libarchive 不能讀，見 [M17-rar-7z.md](../../docs/milestones/M17-rar-7z.md) 的待確認問題 8）：

| 檔案 | 由 | 預期 |
|------|----|------|
| `rar4-solid-flag.rar` | `test_read_format_rar.rar` | 不支援 RAR 4 以前的 solid 壓縮檔 |
| `rar4-solid-encrypted-names.rar` | `test_read_format_rar_encryption_header.rar`（連檔名也加密） | 已加密：先說明加密，不是 solid |

## 7z（M17）

以 7-Zip 26.06 建立，內容都是 `01.txt`～`03.txt`（「page 1 content」等）：

| 檔案 | 指令 | 內容 |
|------|------|------|
| `solid.7z` | `7z a -t7z` | 7-Zip 的預設：LZMA2，solid（一個區塊） |
| `not-solid.7z` | `7z a -t7z -ms=off` | 不是 solid |
| `encrypted-data.7z` | `7z a -t7z -ptest` | 只加密內容（密碼 test） |
| `encrypted-names.7z` | `7z a -t7z -ptest -mhe=on` | 連檔名也加密 |

## TAR（M17）

以 Python 的 `tarfile` 產生（2026-11-25，GNU 格式），內容同 ZIP：JPEG 的檔頭加上固定的位元組，不是真的圖片。

| 檔案 | 內容 |
|------|------|
| `shift-jis.tar` | Shift-JIS 的檔名（表紙.jpg、第1話/001.jpg） |
| `pages.tar.gz` | 以 gzip 壓縮：001.jpg、002.jpg |
