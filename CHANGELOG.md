# Changelog / 更新說明

What changed in each version of Tsuzuku. The `v0.x` tags before 1.0.0 mark the stages of its development and were not released.

Tsuzuku 每個版本的變更。1.0.0 之前的 `v0.x` 是開發階段的標記，沒有發布。

## 1.0.2

Fixes for 1.0.1. / 1.0.1 的修正。

### English

- **Crashes**: deleting the last page shown in the preview mode (one page or two side by side), or refreshing a folder after another program deleted pages, could close Tsuzuku; so could going back to the reading mode after deleting pages in the preview mode
- **Moving between drives**: files put into a folder while it is being moved to another drive stay in the original folder, which is kept, instead of being deleted without having been copied; so do files that change meanwhile (a download still being written) or are replaced by a folder. A folder whose contents cannot be listed (for example a network drive's error) makes the move fail and leaves the original as it is
- **Pasting a whole drive** (copied in File Explorer) is refused with a message. Before, it could replace the folder pasted into. A whole network share is refused too: moved to another drive, all it held was deleted once copied
- **Renaming** a file another program has open fails at once, instead of the window not responding while Windows copied the whole file. Shortcuts to folders can be deleted for good; undoing a rename gives back a name with spaces at its start or end as it was
- **JPEG**: pictures whose header has a small flaw (bytes too many between its parts), which other viewers open, are shown instead of "corrupt", with a warning in Image Information. What a damaged progressive JPEG does not hold is gray, not leftover memory
- **RAR**: a damaged entry stored without compression is reported as damaged, as a compressed one is; before, its damaged data was shown as a page
- **Security**: limits for crafted archives and animations (the length and depth of names, the folders of an archive, the header of a 7z, the frames looked at ahead), so that they cannot take the memory or the time without end; running out of memory while listing a folder is reported instead of closing Tsuzuku
- **Settings**: a number that can be typed or chosen (the font size, the reading mode's largest width) lines up with the number box beside it and its label; on Linux it was a pixel higher (on Windows too, less visibly)
- **Appearance**: switching between dark and light in the settings changes the windows' title bars together with their contents; on Windows 10 they changed a while later
- **Linux**: on Wayland (GNOME, WSLg), the window's frame is dark or light as Tsuzuku's appearance, not as the desktop's. Before, it was light on desktops that do not tell, as WSLg. On WSLg, a list (such as those of the settings) no longer stays on the screen after an item was chosen in it

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.0.2-windows-x64-setup.exe` (the installer), `Tsuzuku-1.0.2-windows-x64-portable.zip` (the portable version). Installed over 1.0.1 or 1.0.0, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.0.2-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway)
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **當機**：預覽模式（單頁或雙頁）刪除顯示中的最後一頁，或別的程式刪了頁之後重新整理資料夾，可能讓 Tsuzuku 結束；在預覽模式刪除頁之後回到閱讀模式也是
- **在不同的磁碟之間移動**：移動的途中放進資料夾的檔案留在原本的資料夾（保留它），不再沒有複製就被刪除；途中有改變（例如還在下載）或被換成資料夾的檔案也是。列不出內容的資料夾（例如網路磁碟的錯誤）讓這次移動失敗，原本的資料夾不動
- **貼上整個磁碟**（在檔案總管中複製的）會說明不能貼上。原本可能取代貼上的資料夾。整個網路分享也一樣：原本移動到另一個磁碟時，複製之後會刪掉分享中的一切
- **改名**別的程式開著的檔案時立刻失敗，不再在 Windows 複製整個檔案的期間視窗沒有回應。指向資料夾的捷徑可以永久刪除；復原改名時，開頭或結尾有空白的名稱照原樣改回
- **JPEG**：檔頭有小瑕疵（區段之間多了位元組）、其他看圖軟體打得開的圖片，照常顯示而不是「損毀」，「圖片資訊」中有警告。損毀的漸進式 JPEG 沒有解出來的地方是灰色，不是記憶體中殘留的內容
- **RAR**：不壓縮的項目損毀時，與壓縮的項目一樣回報損毀；原本損毀的內容會當成頁顯示
- **安全性**：特製的壓縮檔與動畫加上上限（名稱的長度與層數、壓縮檔中的資料夾、7z 的檔頭、預先查看的影格），不會無止境地耗用記憶體與時間；列出資料夾時記憶體不足會回報錯誤，不再讓 Tsuzuku 結束
- **設定**：可以輸入或選擇的數字（字體大小、閱讀模式的「最多」）與旁邊的數字欄、標籤對齊；Linux 上原本高 1 像素（Windows 也是，比較不明顯）
- **外觀**：在設定中切換深色、淺色時，視窗的標題列與內容一起改變；Windows 10 上原本過一會兒才變
- **Linux**：在 Wayland 上（GNOME、WSLg），視窗外框的深淺照 Tsuzuku 的外觀，不是桌面的。原本在不提供這項設定的桌面（例如 WSLg）上是淺色。在 WSLg 上，下拉選單（例如設定中的）選了項目之後不再留在畫面上

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.0.2-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.0.2-windows-x64-portable.zip`（可攜版）。安裝在 1.0.1 或 1.0.0 上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.0.2-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

## 1.0.1

Fixes for 1.0.0. / 1.0.0 的修正。

### English

- **Installer**: installing again or upgrading with a kind of file no longer ticked takes away what an earlier install registered for it, so Tsuzuku is no longer offered in "Open with" for that kind. The same goes for "Open with Tsuzuku" in the context menu of folders
- **Folder covers**: finding a folder's cover lists only the names of its items, without their sizes and dates, and stops when the folder is left. On Linux, folders with many files on a slow drive (a network drive, `/mnt/c` in WSL) no longer make the page you open wait: in WSL it took up to about 11 seconds
- **Opening with the system's program**: when the system has no program to open the log folder (Help → Open Log Folder) or a link in About, as in WSL, a message says so and where it is, with a button to copy the location. Before, nothing happened

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.0.1-windows-x64-setup.exe` (the installer), `Tsuzuku-1.0.1-windows-x64-portable.zip` (the portable version). Installed over 1.0.0, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.0.1-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway)
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **安裝檔**：重新安裝或升級時取消勾選的檔案類型，之前登記的關聯會移除，那類檔案的「開啟檔案」清單中不再有 Tsuzuku。資料夾的右鍵選單「以 Tsuzuku 開啟」也一樣
- **資料夾的封面**：找封面時只列出名稱，不取每個檔案的大小與日期，離開資料夾時就停止。在 Linux 上，慢的磁碟（網路磁碟、WSL 的 `/mnt/c`）中檔案很多的資料夾，不再讓開啟的頁面等待：在 WSL 中原本最多約 11 秒
- **以系統的程式開啟**：「說明」→「開啟記錄檔資料夾」與「關於」中的連結，系統沒有可以開啟的程式時（例如 WSL），顯示訊息與它的位置，可以複製位置。原本沒有任何反應

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.0.1-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.0.1-windows-x64-portable.zip`（可攜版）。安裝在 1.0.0 上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.0.1-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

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
