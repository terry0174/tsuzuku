# Changelog / 更新說明

What changed in each version of Tsuzuku. The `v0.x` tags before 1.0.0 mark the stages of its development and were not released.

Tsuzuku 每個版本的變更。1.0.0 之前的 `v0.x` 是開發階段的標記，沒有發布。

## 1.0.0

The first release. / 第一個版本。

### English

A manga and picture viewer for Windows and Linux, in the spirit of MangaMeeyaCE.

- **Three modes**: thumbnails of folders and archives; preview, one page or two side by side, right to left or left to right; reading, all the pages in one scroll, for webtoons
- **Pictures**: JPEG, PNG, GIF, WebP, AVIF, JPEG XL, TIFF, BMP; animations play
- **Archives**: ZIP (CBZ), RAR (CBR, RAR5 too), 7z (CB7), TAR (CBT), with Japanese, Chinese and Korean file names
- Pages decoded in the background and preloaded; the memory used kept within limits you can set
- Bookmarks, reading history, file operations, keyboard shortcuts you can change, dark and light themes, English and Traditional Chinese
- What went wrong shown on the page and in the error list, a log, crash dumps on Windows

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.0.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.0.0-windows-x64-portable.zip` (the portable version)
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.0.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway)
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

Windows 與 Linux 上看漫畫與圖片的程式，以 MangaMeeyaCE 為藍本。

- **三種模式**：縮圖模式，資料夾與壓縮檔的縮圖；預覽模式，單頁或雙頁、由右往左或由左往右；閱讀模式，所有頁連續捲動，適合條漫
- **圖片**：JPEG、PNG、GIF、WebP、AVIF、JPEG XL、TIFF、BMP，動畫會播放
- **壓縮檔**：ZIP（CBZ）、RAR（CBR，含 RAR5）、7z（CB7）、TAR（CBT），以及其中的日文、中文、韓文檔名
- 在背景解碼、預先載入，記憶體的用量在可以設定的上限內
- 書籤、閱讀歷史、檔案操作、可以自訂的快速鍵、深色與淺色、英文與正體中文的介面
- 出錯時顯示在頁面上與錯誤清單中，並寫入記錄檔；Windows 上當機時留下傾印檔

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.0.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.0.0-windows-x64-portable.zip`（可攜版）
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.0.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS
