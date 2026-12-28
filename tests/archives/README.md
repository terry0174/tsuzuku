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
| `methods.zip` | 同一份內容（文字，加上 8 KiB 沒有規律的位元組）以不壓縮、Deflate、BZIP2、LZMA、zstd 存放的項目：`test_ZipReader` 確認各壓縮方式讀得到原本的內容（M18.4，更新相依套件時）。XZ 是 `test_ZipReader` 的 XZ 視窗的測試（`zipfile` 寫不出 XZ） |
| `lzma-3gb-window.zip` | `fuzz_zip` 找到的輸入：LZMA 的項目在標頭要求約 3 GB 的字典。libzip 沒有設上限時，liblzma 就照著配置（[M9-zip-cbz.md](../../docs/milestones/M9-zip-cbz.md) 的「實作時的決定」9）；留在語料中，再出現時模糊測試立即失敗 |

除了 `lzma-3gb-window.zip`，都以 Python 的 `zipfile` 產生（2026-11-19；`methods.zip` 是 2026-11-27 以 Python 3.14，它才能寫 zstd），內容是 JPEG 的檔頭加上固定的位元組，不是真的圖片；Shift-JIS 的檔名先以同樣長度的 ASCII 名稱寫出，再把兩處標頭中的名稱換成 Shift-JIS 的位元組。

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

### `rar4-shift-jis.rar`

以 Python 寫出的 RAR 4（不壓縮，寫法同 `scripts/make-test-folders.ps1` 的 `TsuzukuTest.Rar`）。名稱以 Shift-JIS 存放，沒有 RAR 的 Unicode 名稱：`表紙.txt`、`ソ\能.txt`。表、ソ、能的第二個位元組都是 0x5C，與 RAR 4 的資料夾分隔相同，libarchive 會把它們換成 `/`（[M17-rar-7z.md](../../docs/milestones/M17-rar-7z.md) 的實作時的決定 4）。

### `rar4-unicode-latin1.rar`

以 Python 寫出的 RAR 4（不壓縮，寫法同上）：`表紙.txt` 的名稱是 Shift-JIS 的位元組（沒有 Unicode 名稱），`Café.txt` 有 RAR 的 Unicode 名稱（檔案標頭的旗標 0x0200），其中的字都在 Latin-1 的範圍。libarchive 在 Windows 的 C locale 把這種 Unicode 名稱轉成位元組時，é 變成一個位元組 E9，與存成位元組的名稱分不出來（M17 的 /code-review 發現）。

### `rar4-undecodable-folder.rar`

以 Python 寫出的 RAR 4（不壓縮，寫法同上）：`001.txt` 在名稱是位元組 81 20 的資料夾中（Shift-JIS、Big5、GBK 都無法解碼），兩者之間是 RAR 4 的資料夾分隔 `\`。無法解碼的資料夾，提示要顯示它自己的位元組，不是整個路徑的（M17 的 /code-review 發現）。

### `rar4-unreadable-name.rar`

以 Python 寫出的 RAR 4（不壓縮，寫法同上）：`001.txt`（「page 1」），與一個標了 Unicode 名稱（檔案標頭的旗標 0x0200）、名稱卻是 Shift-JIS 的位元組 `82 A0 2E 74 78 74`（あ.txt，沒有 NUL）的項目（「page 2」）。libarchive 把這種名稱當成 UTF-8，轉換失敗，項目沒有名稱（[M31.5-ui-platform-fixes.md](../../docs/milestones/M31.5-ui-platform-fixes.md) 的 ARC-06）。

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
| `several-blocks.7z` | `7z a -t7z -ms=2f` | solid，兩個區塊（`01.txt`～`04.txt`，每個區塊兩個檔案）：第一個與最後一個檔案在不同的區塊（M17 的 /code-review 發現） |

## 字典大小的上限（M17）

libarchive 照壓縮檔的宣告配置字典，最多約 4 GiB；Tsuzuku 以 `vcpkg-ports/libarchive` 的 patch 限制在 256 MiB（7-Zip 最大壓縮的大小，[M17-rar-7z.md](../../docs/milestones/M17-rar-7z.md) 的待確認問題 9）。這些是真的壓縮檔，內容同上面的 7z（`01.txt`～`03.txt`），只改了宣告的大小：解壓縮時給比壓縮時大的字典，結果不變。

| 檔案 | 宣告 | 預期 |
|------|------|------|
| `dictionary-256mib.7z` | LZMA2 的字典 256 MiB | 讀得出來 |
| `dictionary-384mib.7z` | LZMA2 的字典 384 MiB | 太大 |
| `dictionary-4gib.7z` | LZMA2 的字典約 4 GiB | 太大。也是 `fuzz_libarchive` 的起始語料：patch 不見時，模糊測試配置 4 GiB 立即失敗 |
| `ppmd-256mib.7z` | PPMd 的記憶體 256 MiB | 讀得出來 |
| `ppmd-257mib.7z` | PPMd 的記憶體 257 MiB | 太大 |
| `dictionary-256mib.tar.xz` | xz 的 LZMA2 字典 256 MiB | 讀得出來 |
| `dictionary-384mib.tar.xz` | xz 的 LZMA2 字典 384 MiB | 太大 |

產生的方式（2026-11-25）：
- 7z：以 7-Zip 26.06 建立、標頭不壓縮（`7z a -t7z -mhc=off`，PPMd 加上 `-m0=PPMd`），再改標頭中編碼器的屬性（LZMA2 的字典是一個位元組，PPMd 的記憶體是四個位元組），重新計算標頭的兩個 CRC
- tar.xz：以 Python 的 `tarfile` 與 `lzma`（字典 1 MiB）產生，再改區塊標頭中 LZMA2 的屬性，重新計算區塊標頭的 CRC32

## TAR（M17）

以 Python 的 `tarfile` 產生（2026-11-25，GNU 格式），內容同 ZIP：JPEG 的檔頭加上固定的位元組，不是真的圖片。

| 檔案 | 內容 |
|------|------|
| `shift-jis.tar` | Shift-JIS 的檔名（表紙.jpg、第1話/001.jpg） |
| `pages.tar.gz` | 以 gzip 壓縮：001.jpg、002.jpg |
