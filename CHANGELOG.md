# Changelog / 更新說明

What changed in each version of Tsuzuku. The `v0.x` tags before 1.0.0 mark the stages of its development and were not released.

Tsuzuku 每個版本的變更。1.0.0 之前的 `v0.x` 是開發階段的標記，沒有發布。

## 1.8.0

Simplified Chinese; the interface's wording revised. / 簡體中文的介面；介面的用詞重新整理。

### English

- **Simplified Chinese**: the interface in Simplified Chinese too, with the installer (Windows) and the menu entry (Linux). The translation was made with AI, following a glossary of the interface's terms, and checked in parts: if you find a mistake, please open an issue
- **Language**: Settings → General → Language has Same as the System, English, Traditional Chinese and Simplified Chinese. Tsuzuku started for the first time (with no settings file yet) follows the system's language, English when it is none of these; settings from earlier versions keep their language. Switching to Same as the System when the system has the language in use asks for no restart
- **Fonts**: in Simplified Chinese the interface is in the system's font for it (Microsoft YaHei UI on Windows, Noto Sans CJK SC on Linux), its menus, tooltips and message boxes too; in Traditional Chinese, Microsoft JhengHei UI and Noto Sans CJK TC. Characters that a font lacks are drawn in the language's font
- **Names in archives**: Tsuzuku started for the first time sets the fallback encoding by the system's language: Big5 for Traditional Chinese, GBK for Simplified Chinese, EUC-KR for Korean, Shift-JIS for Japanese and the others (as before); earlier settings keep theirs
- **File sizes**: in KB, MB and GB of 1,024 bytes, as the file managers write them (they were KiB and MiB)
- **Going to a page**: the hint starts with how to go there (Click a thumbnail, Enter: Go), which stays when the bar is too narrow for all of it
- **Welcome screen**: the dates of the books in the interface's language: Dec 22 in English (it was 12/22 in each language)
- **Wording**: many texts rewritten, for example Delete Permanently, Restore All Defaults, Restore and Restore All on the Keyboard Shortcuts page (they said Reset), Same as the System, the Theme, the Interface and the Reading Direction, Go to the Address Bar, Cover on Its Own and Wide Pages on Their Own, Flipped horizontally and vertically and Length of one loop in the image information, Location in the error list, the notice when an animation decodes too slowly, When frames cannot be prepared in time (the animations) and Spacing and Scrolling (the reading mode) in the settings, the note on the automatic scaling quality, and why an item whose name Windows reserves for a device (such as aux.jpg) is left as it is

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.8.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.8.0-windows-x64-portable.zip` (the portable version). Installed over 1.7.0 or an earlier version, the settings, bookmarks and reading history are kept
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.8.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS
- The portable version unpacked over an earlier one leaves the Qt plug-ins it no longer has: delete the files in its `imageformats` folder other than `qgif.dll` and `qtiff.dll`
- Upgrading the portable version (Windows) or the AppImage from 1.6.1 or an earlier version, one still running is not seen by 1.8.0, which opens a second window, once
- Going back to 1.7.0 or an earlier version with the language set to Same as the System or Simplified Chinese, that version shows Traditional Chinese
- Going back to 1.5.0 or an earlier version, the reading history keeps its newest 10 volumes only

### 正體中文

- **簡體中文**：介面也有簡體中文，安裝檔（Windows）與應用程式選單（Linux）也是。翻譯由 AI 照介面的用詞對照表完成，負責人抽看過；發現錯誤時，請開 issue 告訴我們
- **語言**：「設定 → 通用 → 語言」有依系統、English、繁體中文與简体中文。第一次執行（還沒有設定檔）照系統的語言，都不是時用英文；之前的版本的設定照它記的語言。改成依系統、而系統正是目前用的語言時，不會問要不要重新啟動
- **字型**：簡體中文的介面用系統給簡體中文的字型（Windows 是 Microsoft YaHei UI，Linux 是 Noto Sans CJK SC），選單、提示與訊息框也是；繁體中文是 Microsoft JhengHei UI、Noto Sans CJK TC。字型沒有的字改由該語言的字型畫
- **壓縮檔中的檔名**：第一次執行時，備用的編碼照系統的語言：繁體中文 Big5、簡體中文 GBK、韓文 EUC-KR、日文與其他照舊 Shift-JIS；之前的版本的設定照它記的
- **檔案大小**：以 KB、MB、GB 顯示，1,024 位元組為 1 KB，同檔案總管（原本是 KiB、MiB）
- **跳頁**：提示的最前面是「按縮圖、Enter：前往」，列太窄放不下全部時也看得到
- **歡迎畫面**：書的日期照介面的語言：英文是 Dec 22（原本每種語言都是 12/22）
- **用詞**：許多文字重新整理，例如上一本、下一本（原本是上一個、下一個資料夾）；依系統、依主題、依介面、依閱讀方向；還原預設值、全部還原為預設值，快速鍵頁的「還原」「全部還原」（原本是「重設」）；「此動作無法復原」；結實壓縮檔（solid）；備用的編碼；圖片資訊的水平翻轉、垂直翻轉、循環一次的時間；錯誤清單的「位置」；動畫解碼速度不夠時的提示；設定的「來不及處理影格時」（動畫）、「間距與捲動」（閱讀模式）、「處理中圖片的記憶體」與自動的縮放品質的說明；快速鍵頁的提示「按下快速鍵」（原本是「點擊快速鍵」）；名稱是 Windows 保留給裝置的名稱（例如 aux.jpg）時的說明；錯誤與確認的訊息改得更清楚

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.8.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.8.0-windows-x64-portable.zip`（可攜版）。安裝在 1.7.0 或更早的版本上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.8.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS
- 可攜版解壓縮到舊版的資料夾時，不再需要的 Qt 外掛會留著：刪掉 `imageformats` 資料夾中 `qgif.dll`、`qtiff.dll` 以外的檔案
- 從 1.6.1 或更早的版本升級可攜版（Windows）或 AppImage 時，1.8.0 看不到還開著的舊版，會開出第二個視窗（只有那一次）
- 語言是依系統或簡體中文時降回 1.7.0 或更早的版本，那個版本顯示繁體中文
- 降回 1.5.0 或更早的版本時，閱讀歷史只保留最新的 10 本

## 1.7.0

Performance settings; the settings and the menus rearranged. / 效能設定；設定與選單重新整理。

### English

- **Performance presets**: Settings → Performance starts with four presets: Save Memory, Standard (the defaults, as before), High Performance and Custom. A preset sets the caches of thumbnails, pages and solid archives, the memory for images being prepared, the pages read ahead, and how many files are read, images prepared and animation frames prepared at once; changing any of them shows Custom. They are under Details, folded unless the values are your own. The reading and decoding threads (from Advanced) and the animation frames at once (from Animation) moved there, named for what they do (Files read at once, Images prepared at once, and so on)
- **Thumbnails**: the thumbnails on the screen are no longer dropped from the thumbnail cache (with a small cache and large thumbnails, they turned back to loading while scrolling); those beyond the screen that would not fit are not made
- **Sorting a large folder**: changing how a folder of 1,000 items or more is sorted sorts it in the background, so the window no longer stops (100,000 names took about 3 seconds). The old order stays until the new one is ready, and the item you move to meanwhile stays selected
- **Debugging**: the debug overlay is now Performance Information (Debugging), with no key by default (it was F12; the Keyboard Shortcuts page can give it one). On the Diagnostics page: Show performance information, and Write diagnostic data (a crash dump)
- **Animations**: Auto (N) of the animation frames prepared at once counts the decoding threads set (it counted the processors)
- **Linux**: the threads that read and decode pictures run below the interface (Qt does not lower them on Linux), so scrolling and painting stay smooth while thumbnails are made
- **Settings**: the categories are in a list at the left instead of tabs, ten of them: General, Thumbnail Mode, Viewing (what the preview and reading modes share: the display, turning pages, animations), Preview Mode, Reading Mode, Files and Archives, Keyboard Shortcuts, Mouse, Performance and Diagnostics. The hidden items and the search moved to Thumbnail Mode, the names in archives to Files and Archives, the log and the crash dumps to Diagnostics. Each page's Restore Defaults restores that page only. The groups' titles are larger, with the settings a little in from them, and the lines, lists, fields typed into and check boxes show clearly in the dark theme. At the largest fonts a field that does not fit beside its label goes under it, so that the dialog stays within the screen
- **Mouse settings**: the lists of actions show the names of their groups
- **Toolbar**: buttons for the three modes at its right end, the mode shown pressed, their tooltips saying what each is; the preview and reading modes' are off until something is open
- **Menus**: arranged in groups, a few renamed. Interpolation is now Scaling Quality, its choices named for what they do: Auto (Recommended), No Smoothing: Pixels Kept (Nearest Neighbor), Fast (Bilinear), High Quality (Bicubic), Highest Quality (Lanczos) (in the settings, the notice and the shortcuts too). View: rotating and flipping in Rotate and Flip, as in the page's menu; Layout says Always Show the Top Bar and so on; Show or Hide the Control Bars in the preview mode too. Show Bookmarks Bar is now Bookmarks Bar, Copy to Clipboard Copy Image, All Reading History Reading History Manager. Go: Back to Thumbnails (Esc), and the reading mode's pages in the preview mode's order. The preview and reading modes' menus are arranged alike; the folder tree's menu in four groups
- **Back to the thumbnails**: from an image opened from search results, the menus' Back to Thumbnails, 1 and the toolbar's button go back to the results, as Esc does
- **Welcome screen**: 2 and 3 do nothing until something is open (they said the folder had no images)
- **Buttons in the dark theme**: filled, as the fields are (they were transparent, their frame hard to see on a dark background)
- **The program**: on Windows, the program and its libraries are built with Control Flow Guard and are compatible with hardware-enforced stack protection (CET), and the program is smaller (3.7 MB, it was 8.4 MB); on Linux, the protections are set explicitly rather than left to the compiler's defaults

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.7.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.7.0-windows-x64-portable.zip` (the portable version). Installed over 1.6.2 or an earlier version, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.7.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS
- The portable version unpacked over an earlier one leaves the Qt plug-ins it no longer has: delete the files in its `imageformats` folder other than `qgif.dll` and `qtiff.dll`
- Upgrading the portable version (Windows) or the AppImage from 1.6.1 or an earlier version, one still running is not seen by 1.7.0, which opens a second window, once
- Going back to 1.5.0 or an earlier version, the reading history keeps its newest 10 volumes only

### 正體中文

- **效能配置**：「設定 → 效能」最上面有四個配置方案：省記憶體、標準（預設值，同之前）、高效能與自訂。選了配置方案，縮圖、頁面與 solid 壓縮檔的快取，同時處理圖片的記憶體，預先讀取的頁數，以及同時讀取的檔案數、同時處理的圖片數與動畫同時處理的格數一起改；改了其中任何一項顯示「自訂」。這些在「詳細設定」中，數值是自訂時才展開。讀取與解碼的執行緒數（原本在「進階」）與動畫同時解碼的格數（原本在「動畫」）搬到這裡，名稱改為說明用途的（同時讀取的檔案數、同時處理的圖片數等）
- **縮圖**：畫面上的縮圖不再被縮圖快取淘汰（快取小、縮圖大時，捲動時畫面上的縮圖會變回讀取中）；畫面外放不下的縮圖不做
- **項目很多的資料夾的排序**：1,000 個項目以上的資料夾改排序方式時在背景排，畫面不再停住（10 萬個名稱約 3 秒）；排好之前照舊的順序，之間移到的項目排好後仍然選取
- **除錯**：「除錯覆蓋層」改名「效能資訊（除錯用）」，預設不再有按鍵（原本是 F12，可以在快速鍵頁指定）；「診斷」頁的「顯示效能資訊」與「儲存診斷資料（傾印檔）」
- **動畫**：動畫同時處理的格數的「自動 (N)」照設定的解碼執行緒數計算（原本照處理器的數目）
- **Linux**：讀取與解碼圖片的執行緒的優先權低於介面（Qt 在 Linux 不會調低），做縮圖時捲動與繪製照樣順暢
- **設定**：分類改為左側的清單（原本是頁簽），共十類：通用、縮圖模式、看圖（預覽、閱讀模式共用的畫面、翻頁與動畫）、預覽模式、閱讀模式、檔案與壓縮檔、快速鍵、滑鼠、效能與診斷。隱藏的項目與搜尋搬到縮圖模式，壓縮檔中的名稱搬到檔案與壓縮檔，記錄檔與當機傾印搬到診斷。每一頁的「還原預設值」只還原那一頁。分組的標題較大，設定往內縮；深色主題中線、清單、可輸入的欄位與勾選框都看得清楚。最大的字體時，欄位放不下時換到標籤下面，對話框不超出螢幕
- **滑鼠的設定**：動作的清單列出每一組的組名
- **工具列**：最右邊有三個模式的按鈕，目前的模式顯示為按下，提示說明每個模式；還沒開啟位置時預覽、閱讀模式的按鈕停用
- **選單**：分組排列，幾項改名。「內插演算法」改名「縮放品質」，選項照效果命名：自動（建議）、不平滑：保留像素（最近鄰）、快速（雙線性）、高品質（雙三次）、最高品質（Lanczos）（設定、提示與快速鍵也是）。檢視：旋轉與翻轉收進「旋轉與翻轉」（同右鍵選單）；「版面」改為「固定顯示上方列」等；預覽模式也有「顯示或隱藏控制列」。「顯示書籤列」改名「書籤列」，「複製到剪貼簿」改名「複製圖片」，「全部的閱讀歷史」改名「閱讀歷史管理員」。前往：加上「回到縮圖模式」（Esc），閱讀模式的頁照預覽模式的順序。預覽、閱讀模式的右鍵選單排法一致；資料夾樹的右鍵選單分成四組
- **回到縮圖模式**：從搜尋結果開啟的圖片，選單的「回到縮圖模式」、按 1 與工具列的按鈕都回到結果，同 Esc
- **歡迎畫面**：還沒開啟位置時按 2、3 沒有反應（原本提示資料夾中沒有圖片）
- **深色主題的按鈕**：填色，同輸入欄位（原本透明，在深色的背景上框不容易看到）
- **程式本身**：Windows 的程式與它用的程式庫都以 Control Flow Guard 建置，並與硬體強制的堆疊保護（CET）相容，程式也變小（3.7 MB，原本 8.4 MB）；Linux 明確指定保護的旗標，不依賴編譯器的預設

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.7.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.7.0-windows-x64-portable.zip`（可攜版）。安裝在 1.6.2 或更早的版本上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.7.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS
- 可攜版解壓縮到舊版的資料夾時，不再需要的 Qt 外掛會留著：刪掉 `imageformats` 資料夾中 `qgif.dll`、`qtiff.dll` 以外的檔案
- 從 1.6.1 或更早的版本升級可攜版（Windows）或 AppImage 時，1.7.0 看不到還開著的舊版，會開出第二個視窗（只有那一次）
- 降回 1.5.0 或更早的版本時，閱讀歷史只保留最新的 10 本

## 1.6.2

Fixes for 1.6.1. / 1.6.1 的修正。

### English

- **Menus and keys**: no two items of a menu or context menu share an underlined letter any more (pressing a shared one only moved between the items, and several letters changed for that); the arrow keys show as ← → ↑ ↓ in Chinese; Redo is back in the context menu of the thumbnails' empty space, and its default key Ctrl+Y comes first (Ctrl+Shift+Z still works); Enter and Esc in the zoom box of the status bar no longer also do what they are set to do; zooming and the previous and next folder keys work while the pinned folder tree has the keys
- **Settings**: the notes under the settings are readable (drawn in the disabled color, the light theme's were 2.2:1); Reset All on the Keyboard Shortcuts tab asks first when keys were changed; Restore Defaults and Restore All no longer change the language; the Keyboard Shortcuts tab scrolls when the window is short or the font large; Clear while a key waits for Replace keeps the key the box had; in a key box, Esc goes back to the list and Tab and Shift+Tab move on, none of them taken as the key (Reset brings back a default Tab); Custom… for the background chosen again opens the color dialog; the Memory tab follows the font size; the size of the names' font is grayed out when names are not shown under the thumbnails; a note says that changing the archives' name encoding reopens the archive being read; a shortcut file with very long lists no longer takes long to import, its message lists at most 20 problems, and the messages of importing and exporting show file names as written (not as HTML); on a second screen, the dialog fits the main window's screen
- **Dialogs**: the error list and Picture Information take their size from the font (at 32 points they showed a row or two); Enter in the error list goes to the item, as a double-click (it copied the whole list); Picture Information no longer takes the keys when it opens, so the arrow keys still turn pages, and Ctrl+I and Ctrl+E close it and the error list again; the report About copies has `%USERPROFILE%` (Windows) or `~` in place of your user folder, and Tab reaches its links; Picture Information follows a theme change; many errors selected in the error list no longer take seconds when it lists them again
- **Bars and the mouse**: with the top bar hiding, Alt with another key (Alt+↓, Alt+D) no longer brings it out for a moment: Alt pressed and let go alone does; a bar brought out by Tab stays until Tab again or until the mouse has been on it and left; a bar in use (the pinned folder tree with the keys) no longer keeps the other bars out; a menu closed by a click on the page (the right or middle button, or the left one outside the menu bar's menu) no longer also does what that click does there; the wheel over a notice at the bottom right scrolls the page; going to a page (Ctrl+G), the thumbnails stay over the page slider when the top bar comes out
- **Thumbnails, bookmarks and the folder tree**: Tab while renaming ends it, as Enter (the next item's box closed again at once); long names in the lists of the bookmarks bar and the Bookmarks menu are shortened, the whole name in the tooltip (one long name made the menu thousands of pixels wide); the bookmark manager keeps its place when bookmarks change elsewhere; importing bookmarks takes at most 10,000 bookmarks and folders; many thumbnails dragged to the bookmarks bar are saved at once; a menu of the bookmarks bar opened during a drag closes when the drag goes on elsewhere; on KDE set to open with one click, the bookmark manager opens a bookmark with a double-click or Enter; bookmarks and reading history with a location written otherwise (backslashes, a separator at the end) open, and one volume written two ways is one entry; finding in the folder tree no longer says it went back to the first folder as you type (only Enter and F3 do); the folder tree's find bar takes two rows while the panel is too narrow for its field to show six characters beside the count (the field on a row of its own, the count and the buttons under it: the field showed about four), one row as before when wide enough, and at the narrowest panel a long count no longer covers what was typed; hidden archives in the folder tree are faded; the error page's icon is sharp after the window moves to a screen of another scale
- **Touchpad**: zoomed in the preview mode, swiping up and down scrolls as far as you swipe (it went a step at a time); going to a page (Ctrl+G), the hint says to swipe sideways on a touchpad; in the reading mode the smallest swipes scroll (each step was rounded on its own)
- **Preview and reading modes**: a location chosen while the next folder is being found or listed (going on past the last page) is opened as any location, not as the next folder; the blocks at the end and the start of the reading mode, and the cursor of the preview mode, follow folders made, renamed, deleted or moved in Tsuzuku; leaving the reading mode no longer resets Picture Information; stepping an animation with a key held, the notice waits for each frame shown; changing the set zoom of the preview mode loads the next pages ahead again; a picture shown that is replaced by one of the same name is read again
- **Animations**: out of memory while playing one decoded in order, it stops where it is, not marked damaged; in double page, playing in reading order, when the one whose turn it is cannot play, the other one goes on; one judged already in a visit is not judged again, and one whose judging a pause cut short is judged to the end; a damaged animation opened again keeps the frames before the damage
- **Browsing and archives**: deleting, moving or renaming an archive waits also for one still read after it left the open list; opening a file of the folder above by its path (the command line, a drop, Open File) selects that file; an archive's paths beginning with several drive letters are at its top; the archive listings kept for opening again are limited to 64 MB besides 32 archives (4 MB when memory is low); an entry whose name cannot be read is listed by its place in the archive ("� 3") and is in the error list, not left out; a ZIP that cannot be opened for lack of memory says so, and its cover is tried again
- **Pictures and covers**: the memory a lossless WebP takes when decoded smaller counts the whole picture libwebp keeps (it could go over the limits unseen); AVIF pictures longer than 32,768 pixels open, and one larger than libavif decodes says it is not supported (it said damaged); a large file named as a picture that is not one is no longer read whole to find what it is; the cover of a folder taken from one or two levels down follows a picture deleted or moved in Tsuzuku
- **File operations**: undoing a copy or a new folder no longer sends to the trash an item that took its place since ("is another item now"); a disk full while copying says so on Linux and macOS (it said "Unknown error"); copies keep the hidden and system attributes (Windows: a copied `desktop.ini` or `Folder.jpg` showed); in a folder copied on Linux and macOS, a link whose target is gone is made again as a link (moving the folder to another drive failed), and pipes, sockets and devices are left out with the reason (a pipe made the copy wait for ever, and Tsuzuku could not be closed); Show in File Explorer with nothing selected opens the current folder; an external program that cannot be started says so, and choosing one lists all files too (Windows); shortcuts and bookmarks exported without `.json` get it (Linux)
- **Starting**: `--help`, `--version` and a wrong command line print to the terminal on Linux and macOS, and they no longer take the last crash's notice, rename damaged settings or start a log file; on Linux, logging out, shutting down or ending Tsuzuku (`kill`, Ctrl+C) saves the window, the location, the mode and the page, as closing it does; the portable version started by another path to its folder (a junction, `subst`, a network drive, a short name) keeps to one window; on Linux, what keeps to one window is in your own runtime folder (another user, or another `TMPDIR`, no longer gets in the way), and Windows no longer hands paths to a Tsuzuku of another session
- **Diagnostics**: a fatal error inside Qt on Windows leaves a crash dump, and the next start says so; a message with line breaks takes one line of the log
- **Linux**: with a memory limit (a container, a cgroup), the files read no longer count as memory used (after a while, it said memory was low for good); This computer on the Memory tab is the memory installed (32 GB showed 31), within a container's limit; on Wayland without the desktop's settings service (weston), the window frame has minimize, maximize and close
- **Installer and packages**: uninstalling while Tsuzuku runs asks to close it first (it went on, and the files in use stayed behind); an upgrade clears Qt's plug-in folders first, so no plug-in of an earlier version is loaded; the AppImage's third-party notices list its runtime and the libraries in it. Building from the source needs Qt 6.12 (the documents said 6.8)

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.6.2-windows-x64-setup.exe` (the installer), `Tsuzuku-1.6.2-windows-x64-portable.zip` (the portable version). Installed over 1.6.1 or an earlier version, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.6.2-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS
- The portable version unpacked over an earlier one leaves the Qt plug-ins it no longer has: delete the files in its `imageformats` folder other than `qgif.dll` and `qtiff.dll`
- Right after upgrading the portable version (Windows) or the AppImage, an earlier version still running is not seen by 1.6.2, which opens a second window, once
- Going back to 1.5.0 or an earlier version, the reading history keeps its newest 10 volumes only

### 正體中文

- **選單與按鍵**：每個選單與右鍵選單的項目不再有相同的底線字母（相同的字母按下去只在項目間移動，為此改了幾個字母）；中文介面的方向鍵顯示成 ← → ↑ ↓；縮圖空白處的右鍵選單放回「重做」，預設的按鍵 Ctrl+Y 在前（Ctrl+Shift+Z 照樣可以用）；在狀態列的比例輸入框按 Enter、Esc，不再同時執行設給它們的動作；釘選的資料夾樹有焦點時，放大、縮小與上一個、下一個資料夾的按鍵也有作用
- **設定**：設定下方的說明文字看得清楚（原本以停用的顏色畫，淺色主題的對比只有 2.2:1）；快速鍵頁的「全部重設」在改過快速鍵時先問；「還原預設值」「全部還原」不再改語言；視窗矮或字體大時快速鍵頁可以捲動；按鍵在等「取代」時按「清除」，那一格原本的鍵留著；錄製框中按 Esc 回到清單、Tab 與 Shift+Tab 移到下一個，都不會被錄成按鍵（按「重設」拿回預設的 Tab）；背景色再選一次「自訂…」會開啟選色；記憶體頁跟著字體大小；縮圖下方不顯示名稱時，檔名的字體大小變灰；加一則說明：改了壓縮檔的檔名編碼，正在看的壓縮檔會重新開啟；清單很長的快速鍵檔案匯入時不再要很久，訊息最多列 20 項，匯入、匯出的訊息中的檔名照寫的顯示（不當成 HTML）；在第二個螢幕上，對話框照主視窗的螢幕決定大小
- **對話框**：錯誤清單與圖片資訊照字體決定大小（32 點時原本只看得到一兩列）；錯誤清單中按 Enter 前往那個項目，同雙擊（原本是複製整份清單）；圖片資訊開啟時不再取得焦點，方向鍵照樣翻頁，Ctrl+I、Ctrl+E 再按一次可以關閉它與錯誤清單；「關於」複製的報告中，使用者資料夾換成 `%USERPROFILE%`（Windows）或 `~`，Tab 也移得到其中的連結；圖片資訊跟著主題改變；錯誤清單選了很多列時，重新列出不再要好幾秒
- **控制列與滑鼠**：上方列自動隱藏時，Alt 加別的鍵（Alt+↓、Alt+D）不再讓它浮出一下：只按 Alt 再放開才浮出；Tab 叫出的列留到再按 Tab，或滑鼠到過那一列再離開；一列在使用時（釘選的資料夾樹有焦點），不再讓其他列也留著；在頁面上按一下關閉選單（右鍵、中鍵，或在選單列的選單外按左鍵），那一下不再同時在頁面上執行；滑鼠在右下的提示上時，滾輪捲動頁面；跳頁（Ctrl+G）中上方列浮出時，跳頁的縮圖照舊在頁面滑桿上方
- **縮圖、書籤與資料夾樹**：改名時按 Tab 同 Enter，結束改名（原本下一個項目的編輯框隨即又被關掉）；書籤列的清單與「書籤」選單中的長名稱省略，完整的名稱在提示（一個長名稱曾把選單撐到上千像素寬）；書籤在別處改變時，書籤管理員留在原本的位置；書籤一次最多匯入 1 萬個書籤與資料夾；很多縮圖一起拖到書籤列時只存檔一次；拖曳途中展開過書籤列的選單，拖到別處時選單會關閉；KDE 設成「單擊開啟」時，書籤管理員以雙擊或 Enter 開啟書籤；書籤與閱讀歷史中寫法不同的位置（反斜線、結尾的分隔符號）開得了，同一本寫法不同時合併成一筆；資料夾樹的尋找在打字時不再顯示「從頭再找」（只在 Enter、F3 時）；資料夾樹的尋找列在面板窄到輸入框除了個數放不下 6 個字時分成兩列（輸入框一列，個數與按鈕在下一列：原本只看得到約 4 個字），夠寬時照舊一列；面板拖到最窄時，個數長也不再蓋住打的字；資料夾樹中隱藏的壓縮檔畫淡；視窗移到縮放不同的螢幕之後，錯誤畫面的圖示照樣清楚
- **觸控板**：預覽模式放大之後，上下滑動照滑動的量捲動（原本一格一格跳）；跳頁（Ctrl+G）的提示寫明觸控板左右滑動；閱讀模式中最小的滑動也會捲動（原本每一小步各自四捨五入）
- **預覽與閱讀模式**：翻過最後一頁、還在找或列出下一個資料夾時換到別的位置，照一般的位置開啟，不再當成下一個資料夾；閱讀模式結尾、開頭的區塊與預覽模式的游標，跟著在 Tsuzuku 中新增、改名、刪除或移動的資料夾更新；離開閱讀模式之後不再重設圖片資訊；按住按鍵逐格看動畫時，提示等每一格顯示之後才出現；預覽模式「指定比例」改了比例之後，重新預先讀取旁邊的頁；顯示中的圖片被同名的檔案取代時重新讀取
- **動畫**：依序解碼的動畫播放中記憶體不足時，停在原處，不再標成損毀；雙頁「照閱讀順序播放」時，輪到的不能播放，就由另一個接著；同一次開啟已經判斷過能否播放的不再判斷，判斷被暫停打斷的會判斷完；已知損毀的動畫重新開啟時，格數維持到損毀之前
- **瀏覽與壓縮檔**：刪除、移動或改名壓縮檔時，也等離開開著的清單、還在讀的壓縮檔；以路徑開啟上一層的檔案（命令列、拖放、「開啟檔案」）時選取那個檔案；壓縮檔中以幾個磁碟代號開頭的路徑放在最上層；為了再開啟而保留的壓縮檔目錄，除了 32 個，也限制在 64 MB（記憶體不足時 4 MB）；名稱讀不出來的項目以它在壓縮檔中的位置列出（「� 3」），也列進錯誤清單，不再被略過；ZIP 因為記憶體不足開不了時如實說明，封面之後會再試
- **圖片與封面**：無損 WebP 縮小解碼時，記憶體算進 libwebp 保留的整張圖（原本可能不知不覺超過上限）；邊長超過 32,768 像素的 AVIF 打得開，超過 libavif 能解的大小時說明「不支援」（原本說損毀）；副檔名是圖片、內容不是的大檔案，不再為了判斷格式而整個讀進來；資料夾的封面取自下一、兩層的圖片時，跟著在 Tsuzuku 中刪除或移走的圖片更新
- **檔案操作**：復原「複製」「新增資料夾」時，那個位置換成了別的項目就不送進資源回收筒（「現在那裡是另一個項目」）；Linux、macOS 複製到一半磁碟滿時如實說明（原本是「Unknown error」）；副本保留「隱藏」「系統」屬性（Windows：複製的 `desktop.ini`、`Folder.jpg` 原本會顯示出來）；Linux、macOS 複製的資料夾中，目標不在的連結照樣建立成連結（原本跨磁碟的移動因此失敗），管道、socket 與裝置不複製並說明原因（原本遇到管道會一直等，Tsuzuku 也關不掉）；什麼都沒選時「在檔案總管中顯示」開啟目前的資料夾；外部程式啟動不了時如實說明，選程式時也列出所有檔案（Windows）；匯出快速鍵與書籤時沒打 `.json` 會補上（Linux）
- **啟動**：Linux、macOS 的 `--help`、`--version` 與錯誤的命令列印在終端機上，而且不再取走上次當機的提示、改名損毀的設定或開始新的記錄檔；Linux 上登出、關機或結束 Tsuzuku（`kill`、Ctrl+C）時，同關閉視窗一樣儲存視窗、位置、模式與頁；可攜版從其他寫法的路徑啟動（連結點、`subst`、網路磁碟機、短檔名）時照樣只開一個視窗；Linux 上「只開一個視窗」用的檔案放在自己的執行期資料夾（不再被別的使用者或不同的 `TMPDIR` 影響），Windows 不再把路徑交給別的工作階段中的 Tsuzuku
- **診斷**：Windows 上 Qt 內部的致命錯誤會留下傾印檔，下次啟動時提示；有換行的訊息在記錄檔中只佔一行
- **Linux**：有記憶體上限時（容器、cgroup），讀過的檔案不再算成用掉的記憶體（原本看一陣子之後一直顯示記憶體不足）；記憶體頁的「這台電腦」是安裝的大小（32 GB 原本顯示 31），在容器中照它的上限；在沒有桌面設定服務的 Wayland 上（weston），視窗外框有最小化、最大化、關閉
- **安裝檔與發布的檔案**：Tsuzuku 開著時解除安裝，會請你先關閉（原本照樣進行，使用中的檔案留了下來）；升級時先清除 Qt 的外掛資料夾，不再載入舊版留下的外掛；AppImage 的第三方授權說明列出它的 runtime 與其中的函式庫。從原始碼建置需要 Qt 6.12（文件原本寫 6.8）

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.6.2-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.6.2-windows-x64-portable.zip`（可攜版）。安裝在 1.6.1 或更早的版本上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.6.2-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS
- 可攜版解壓縮到舊版的資料夾時，不再需要的 Qt 外掛會留著：刪掉 `imageformats` 資料夾中 `qgif.dll`、`qtiff.dll` 以外的檔案
- 剛升級可攜版（Windows）或 AppImage 時，1.6.2 看不到還開著的舊版，會開出第二個視窗（只有那一次）
- 降回 1.5.0 或更早的版本時，閱讀歷史只保留最新的 10 本

## 1.6.1

Fixes for 1.6.0. / 1.6.0 的修正。

### English

- **Security**: limits for crafted archives and pictures, so that they cannot take the memory or the time without end: listing a compressed TAR or a solid RAR 5 archive unpacks at most 1 GiB (or 100 times the archive's size) and stops also in the middle of a large entry (leaving its folder in the thumbnails), and links and devices count among its entries; the BCJ2 streams of a 7z archive (256 MiB each, as its dictionaries); AVIF pictures with very many items, or with frames or tiles larger than they say; the canvas of an animated WebP (at most 2^29 pixels, whatever the pixel limit: over it, libwebp wrote outside the canvas); the text chunks of PNG pictures (skipped) and their warnings (10 kept); the layers (within the pixel limit) and extra channels (4) of JPEG XL pictures; dav1d 1.6.0 for AVIF. Names that Qt would take for HTML (anyone can put such file names in an archive) are shown as written in tooltips, labels and messages, not as HTML, whose pictures were loaded. Qt's picture plug-ins that Tsuzuku does not use (ICNS, ICO, JPEG, SVG, TGA, WBMP, WebP: Tsuzuku decodes these with its own libraries) are no longer in the packages, and the installer deletes those an earlier version left
- **Names ending in a dot or a space** (Windows): Windows drops the dots and spaces at the end of names, so an item named so (made in WSL or on another system) was taken for the item of the name without them: deleting, copying or moving it worked on that other item. Tsuzuku no longer does it, and says to rename it first (renaming works). Opening such a folder says so too, instead of showing the other folder
- **Saving fails**: when the settings, bookmarks or reading history cannot be saved (the disk full, a folder you cannot write to), the bottom right says so until you click it, again only after a save worked. At startup, when they cannot be read (then not saved over) or are damaged (kept as `.bad-…`), it says so too. Before, only the log had it
- **Data of a later version**: bookmarks, reading history and search history saved by a later version of Tsuzuku are read but not written over (the bottom right says so for the bookmarks and the reading history). Before the first save of a run, the bookmarks and the reading history are copied to `bookmarks.json.bak` and `history.json.bak`. The reading history read keeps up to 1,000 volumes, cut to the maximum only once you change it: settings that could not be read no longer cut it to the default at the next page
- **Archives**: a read error while listing an archive (a network drive dropping for a moment) no longer lists the pages before it as all there is: the archive fails to open ("Cannot read the file"), and opening it again reads it again. A page that cannot be read for a moment is no longer marked damaged
- **Undo and redo**: the selection after them is as after the operation itself (the item after the ones deleted, the folder moved into); deleting items not shown no longer takes the thumbnails back to the top. A folder and items in it selected together are deleted, copied or moved once, with their folder, and put back in order. Redo checks that the item is still the one undone ("was changed after it was undone"). On Linux, an item is put back from the trash only if the trash's record says it came from there. When nothing of an entry can be undone (no trash on some network drives and USB drives), the dialog can take it off the list (Remove from Undo List): it no longer holds back the entries before it; redo too
- **Searching subfolders**: the context menu of a group acts on that group, also when the results change meanwhile; 2 and 3 open a picture of a subfolder, as a double-click does; results coming in no longer cut short renaming, a double-click or a drag; a result renamed when the search stopped at its limit stays in the results; Show in File Explorer opens the folder of the result, with it selected (it opened where the search started); a slight move while pressing a group's title no longer starts a rubber band; ↓ and ↑ in grouped results go through the rows of each group, keeping the column (to the last item of a shorter row); Enter right after typing opens the first result shown; deleting the results at the top no longer scrolls back to the top; Enter, 2 and 3 no longer open an item of a collapsed group; results from several folders can be dragged into one of them; a picture of a subfolder dragged to the bookmarks bar is bookmarked at its page; the error list (Ctrl+E) has the results' errors; F5 makes the results' thumbnails again
- **Ctrl+C** where Copy is not available (in an archive, nothing selected) no longer replaces what was cut or copied with the item's name (thumbnails, folder tree)
- **Picture Information** following the selection in the thumbnails no longer downloads a picture only in the cloud: it shows "Only in the cloud: downloaded when opened" (Ctrl+I downloads it, as before)
- **Folder tree**: double-clicking a long name scrolled sideways opens it; a folder is scrolled into view after the double-click interval, not between the two clicks; Find's "no match" follows the tree, and disabled rows and the "…" of shortened names are not marked; a drive connected while Tsuzuku runs appears (Windows), one removed goes, F5 lists the drives again; an unexpected error while listing a folder in the background no longer ends Tsuzuku: the folder cannot be listed instead
- **Reading history and bookmarks** follow an item renamed or moved in Tsuzuku (undo and redo too): before, they pointed to the old path ("not found"). Bookmarks keep their names
- **Error list**: only the files still in the list (not those deleted, moved or renamed since); a renamed one counts once
- **File names**: a folder whose name ends in a full-width space opens; Japanese kana in Big5 names show (as boxes before, or the archive taken as GBK); user-defined characters in Big5 and GBK names show as `�`, the same on Windows and Linux (on Linux, some made another folder level); characters of GBK that Windows kept in the private use area (ḿ, the vertical punctuation, radicals) show as the real ones, on Linux too
- **Names that are not UTF-8** (Linux): a folder holding items whose names are not UTF-8 (a ZIP made on Japanese Windows and extracted with `unzip`, say) no longer looks empty without a word: the bottom right says how many cannot be shown. Copying such a folder no longer says done without them, moving it to another drive leaves it where it is, and deleting it for good says why it stays. The User Guide tells how to convert the names (`convmv`)
- **Pasting into the same folder by another path** (a junction, a `subst` drive, a short name, a mapped network drive; Windows): a copy next to the item, as in its own folder; a move does nothing. Before, it asked to replace the item, and replacing it sent the item itself to the trash
- **Search bar**: closed and opened again, ↑ starts from the newest search again (it went on from the one shown last; with one search, it did nothing)
- **F11** out of immersive mode entered from full screen: the Full Screen check and button follow the window
- **BMP pictures stored top-down** open; they were taken as damaged

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.6.1-windows-x64-setup.exe` (the installer), `Tsuzuku-1.6.1-windows-x64-portable.zip` (the portable version). Installed over 1.6.0 or an earlier version, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.6.1-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS
- The portable version unpacked over an earlier one leaves the Qt plug-ins it no longer has: delete the files in its `imageformats` folder other than `qgif.dll` and `qtiff.dll`
- Going back to 1.5.0 or an earlier version, the reading history keeps its newest 10 volumes only

### 正體中文

- **安全性**：特製的壓縮檔與圖片加上上限，不會無止境地耗用記憶體與時間：壓縮過的 TAR、solid 的 RAR 5 列出時最多解開 1 GiB（或壓縮檔大小的 100 倍），在大的項目中間也能停止（縮圖模式中離開它的資料夾時），連結與裝置也算在項目數中；7z 的 BCJ2（每段 256 MiB，同字典）；項目非常多、或影格與格子比宣稱的大的 AVIF；動畫 WebP 的畫布（最多 2^29 像素，不論像素上限：超過時 libwebp 會寫到畫布之外）；PNG 的文字區塊（略過）與警告（保留 10 則）；JPEG XL 的圖層（在像素上限之內）與額外通道（4 個）；AVIF 改用 dav1d 1.6.0。Qt 會當成 HTML 的名稱（誰都可以把這種檔名放進壓縮檔）在提示、標籤與訊息中照寫的顯示，不再當成 HTML（其中的圖片會被載入）。Tsuzuku 用不到的 Qt 圖片外掛（ICNS、ICO、JPEG、SVG、TGA、WBMP、WebP：這些格式由 Tsuzuku 自己的函式庫解碼）不再放進發布的檔案，安裝檔也會刪除舊版留下的
- **名稱結尾是句點或空白的項目**（Windows）：Windows 會去掉名稱結尾的句點與空白，所以這種項目（在 WSL 或其他系統建立的）被當成去掉它們的那個名稱：刪除、複製或移動的其實是那一個。改為不執行，說明要先改名（改名照常可以用）。開啟這種資料夾時也說明，不再顯示另一個資料夾的內容
- **存檔失敗**：設定、書籤或閱讀歷史存不進去時（磁碟滿了、沒有寫入權限的資料夾），右下會說明，按一下才消失，存檔成功之後再失敗才再說明。啟動時讀不到（之後不會寫回）或已損毀（留成 `.bad-…`）也說明。原本只寫進記錄檔
- **較新版本的資料**：較新版本的 Tsuzuku 存的書籤、閱讀歷史與搜尋記錄，照讀但不寫回（書籤與閱讀歷史會在右下說明）。每次執行第一次存檔之前，書籤與閱讀歷史複製到 `bookmarks.json.bak`、`history.json.bak`。讀閱讀歷史時保留到 1,000 本，改了上限才截短：設定讀不到時，不再翻一頁就截成預設的筆數
- **壓縮檔**：列出壓縮檔的途中讀檔失敗（網路磁碟斷了一下），不再把前面的頁當成全部：改為開啟失敗（「無法讀取檔案」），再開啟一次會重新讀。暫時讀不到的頁不再標成損毀
- **復原與重做**：之後的選取同原本的操作（刪除的項目之後的那一個、移入的資料夾）；刪除的項目都不在畫面上時，縮圖不再回到最上面。同時選了資料夾與其中的項目時，只隨資料夾刪除、複製或移動一次，復原時照順序放回。重做之前確認還是當初復原的那一個（「在復原之後被改變了」）。Linux 上只有資源回收筒的記錄說是從那裡來的項目才放回。一筆記錄什麼都復原不了時（部分網路磁碟機與隨身碟沒有資源回收筒），對話框可以把它從記錄移除（「從復原的記錄移除」），不再擋住更早的記錄；重做也一樣
- **搜尋子資料夾**：組的右鍵選單作用在那一組，結果在途中改變也是；按 2、3 開啟子資料夾中的圖片（同雙擊）；陸續出現的結果不再打斷改名、雙擊與拖曳；搜尋停在上限時改名的結果不再從結果中消失；「在檔案總管中顯示」開啟結果所在的資料夾並選取它（原本開的是搜尋的起點）；按著組的標題時稍微移動滑鼠不再拉出框選；分組的結果中 ↓、↑ 照每一組的列移動，欄位不變（較短的列到最後一個）；打完字馬上按 Enter 開啟顯示的第一個結果；刪除最上面的結果之後不再捲回最上面；Enter、2、3 不再開啟摺疊的組中的項目；來自幾個資料夾的結果可以拖到其中一個資料夾；子資料夾中的圖片拖到書籤列，加入那一頁的書籤；錯誤清單（Ctrl+E）收結果的錯誤；F5 會重新產生結果的縮圖
- **Ctrl+C**：「複製」不能用的地方（壓縮檔中、沒有選取）不再以項目的名稱蓋掉剪下或複製的項目（縮圖、資料夾樹）
- **圖片資訊**：在縮圖模式跟著選取時，不再下載只在雲端的圖片，改為顯示「只在雲端，開啟時才下載」（按 Ctrl+I 照舊下載）
- **資料夾樹**：橫向捲動之後雙擊長的名稱可以開啟；資料夾在雙擊的間隔之後才捲進畫面，不在兩下點擊之間移動；尋找列的「沒有符合」跟著樹更新，停用的列與縮短名稱的「…」不標示；Tsuzuku 開著時接上的磁碟機會出現（Windows），移除的會拿掉，F5 也重新列出磁碟機；背景列出資料夾時意外的錯誤不再讓 Tsuzuku 結束，改為列不出那個資料夾
- **閱讀歷史與書籤**：在 Tsuzuku 中改名或移動之後跟著改（復原、重做也是），原本指向舊的路徑（「找不到」）。書籤的名稱不變
- **錯誤清單**：只列還在清單中的檔案（不再列之後刪除、移走或改名的），改名的只算一次
- **檔名**：名稱結尾是全形空白的資料夾開得了；Big5 檔名中的日文假名顯示正確（原本是方框，或整個壓縮檔被判斷成 GBK）；Big5 與 GBK 檔名中的造字顯示成 `�`，Windows 與 Linux 相同（Linux 上有些會多出一層資料夾）；Windows 放在私用區的 GBK 標準字（ḿ、直式的標點、部首等）顯示成真正的字，Linux 上也是
- **名稱不是 UTF-8 的項目**（Linux）：資料夾中有名稱不是 UTF-8 的項目時（例如在日文 Windows 上做的 ZIP，以 `unzip` 解開），不再看起來是空的又沒有說明：右下說明有幾個無法顯示。複製這種資料夾時不再說完成卻少了它們，移到其他磁碟時整個資料夾留在原處，永久刪除時說明它留著的原因。使用手冊說明如何轉換名稱（`convmv`）
- **以其他路徑貼到同一個資料夾**（連結點、`subst` 的磁碟機、短檔名、對應的網路磁碟機；Windows）：在項目旁邊建立副本，同貼到它所在的資料夾；移動不做事。原本問要不要取代，取代時把項目本身送進資源回收筒
- **搜尋列**：關閉再打開之後，↑ 從最新的搜尋開始（原本接著上次顯示的那一筆；只有一筆時沒有反應）
- **F11**：從全螢幕進入沉浸模式，再以 F11 離開時，「全螢幕」的勾選與按鈕跟著視窗
- **由上而下儲存的 BMP 圖片**打得開，原本當成損毀

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.6.1-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.6.1-windows-x64-portable.zip`（可攜版）。安裝在 1.6.0 或更早的版本上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.6.1-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS
- 可攜版解壓縮到舊版的資料夾時，不再需要的 Qt 外掛會留著：刪掉 `imageformats` 資料夾中 `qgif.dll`、`qtiff.dll` 以外的檔案
- 降回 1.5.0 或更早的版本時，閱讀歷史只保留最新的 10 本

## 1.6.0

A welcome screen, opening where you left off, all the reading history and more external programs. / 歡迎畫面、啟動時回到上次的位置、全部的閱讀歷史與多個外部程式。

### English

- **Welcome screen**: with nothing open (the first time, or when the last location cannot be opened), the thumbnails' place shows the welcome screen: Open Folder and Open File, the 10 volumes read last (click one to go back to its page, in the mode it was read in), all the reading history, and links to the User Guide, the keyboard shortcuts and the settings. Tab goes through them, Enter opens
- **At startup**: Settings → General → At startup chooses what opens when Tsuzuku starts without a file or folder: the last folder in the thumbnail mode (as before), the last location and mode (back at the page and in the mode it was closed in; in the thumbnail mode, with the item selected then), or the welcome screen. When the last location cannot be opened (an external drive not connected), the welcome screen shows, and the bottom right says so. Opening a file or folder with Tsuzuku opens that one, as before
- **All reading history**: History → All Reading History… (Ctrl+H) lists every volume of the reading history under the day it was read ("Today - Friday, December 25"), each with the time, its folder and page; the field above it searches their names and folders. Open one (double-click or Enter), delete those selected (Delete) or clear them all; those no longer there are drawn faint. The History menu still lists the 10 read last, and Clear Reading History asks first now
- **The cursor shows where a click turns**: in the preview mode, an arrow towards the half of the page the mouse is in, the way a click turns; with a book beside it where a click goes to another folder (at the first or the last page, once a folder is found there), and a bar at its head where it goes back to the first page; it is hidden as soon as a key turns the pages, until the mouse moves
- **Going on where you were**: the volume you read last, opened from the thumbnails, goes on at the page you reached, in the mode Open Folder is set to (in the thumbnails, that page is selected); a hint says so. Read to the end, it is marked with a green check, Finished takes its page's place in the History menu, the welcome screen and All Reading History, and it opens again from its first page
- **The cover in the double page**: with the cover alone, a blank page comes before it, so that the cover is on the side the reading goes towards and a click on it turns on (alone in the middle, a click on half of it turned back, from the first page to the folder before). Shift+D on the cover takes that blank page away and back. Blank pages are white on a dark background and black on a light one, seen as pages; so in the thumbnails of Go to Page (Ctrl+G), white in the dark theme and black in the light one
- **Where you read to, kept**: the page shown as you open a volume counts as read only once you turn a page or stay on it for a tenth of a second. Opening a volume read halfway (a folder opens at its first page in the preview mode) replaced its page with the first one at once
- **User Guide**: Help → User Guide… (F1) opens the User Guide of this version, as the welcome screen's link
- **Scroll bars**: every scroll bar is drawn over what it scrolls now, as the thumbnails', the pages' and the folder tree's since 1.5.0: the lists, the settings, the bookmark manager and the other windows. The pages of the settings keep room on both sides of their settings, for the bar never to cover one
- **Light theme**: the deep blue softened where it covers much: the selection of the lists and the folder tree is light gray (with a frame where the keys are), the menus' item under the mouse light gray, the default buttons light blue
- **More volumes in the history**: Settings → General → Reading history maximum keeps 10 to 1,000 volumes (200 at first; 10 before)
- **More external programs**: Settings → File Operations lists the programs to open files with, each with a name you can change: the first is Open with External Program's, and File → Open With (and the context menu of the thumbnails) lists them all, with the system's default program. The program set in 1.5.0 is the first
- **Fixed**: the scroll bars drawn over the content (1.5.0): the wheel and the buttons other than the left one over them did nothing; a quick move over the edge left the wide bar; dragging one while an auto-hidden bar floated out jumped the content; thumbnails wider than the list had no horizontal bar; the folder tree's horizontal bar flashed at each move; the dark theme's thin bar is clearer over white pages. On a screen scaled more than 100%, the wheel and clicks on the last column (row) of pixels of the maximized or full screen window did nothing
- **Security**: with quotes around its path (as File Explorer's Copy as path gives it), a batch file (.bat, .cmd), refused since 1.0.4, could still be the external program

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.6.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.6.0-windows-x64-portable.zip` (the portable version). Installed over 1.5.0 or an earlier version, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.6.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS
- Going back to 1.5.0 or an earlier version, the reading history keeps its newest 10 volumes only

### 正體中文

- **歡迎畫面**：沒有開啟任何位置時（第一次執行、上次的位置打不開時），縮圖的位置顯示歡迎畫面：開啟資料夾、開啟檔案、最近閱讀的 10 本（按一下回到那一頁與模式）、全部的閱讀歷史，以及使用手冊、快速鍵與設定的連結。Tab 在它們之間移動，Enter 開啟
- **啟動時開啟**：「設定 → 通用 → 啟動時」選擇沒有指定檔案或資料夾時開啟什麼：上次的資料夾（縮圖模式，同之前）、上次的位置與模式（回到關閉時的那一頁與模式；縮圖模式時選取當時的項目），或歡迎畫面。上次的位置打不開時（例如外接硬碟沒有接上），顯示歡迎畫面，右下角會提示。以 Tsuzuku 開啟檔案或資料夾時，照舊開啟那一個
- **全部的閱讀歷史**：「閱讀歷史 → 全部的閱讀歷史…」（Ctrl+H）照看的日期分組（「今天 - 星期五 12月25日」）列出閱讀歷史中的每一本：時間、名稱、所在的資料夾與頁，上方的搜尋框可以找名稱與資料夾。可以開啟（雙擊或 Enter）、刪除選取的（Delete）或全部清除；位置已經不在的畫淡。「閱讀歷史」選單照舊列出最近的 10 本，「清除閱讀歷史」改為先問
- **游標指出點擊往哪裡翻**：預覽模式中，游標是指向滑鼠所在那一半的箭頭，也就是點下去翻頁的方向；在第一頁、最後一頁點下去會換資料夾時（確定那裡有資料夾），箭頭旁多一本書；會回到第一頁時是箭頭加直線；用鍵盤翻頁時游標立刻隱藏，滑鼠移動後再出現
- **接續閱讀**：從縮圖開啟最後讀的那一本時，接著讀到的那一頁，照「開啟資料夾」的設定（縮圖模式時選取那一頁），右下提示接續的頁。讀到最後一頁時，縮圖上標示綠色的打勾，「閱讀歷史」選單、歡迎畫面、全部的閱讀歷史的頁寫「讀完」，再開啟就從第一頁開始
- **雙頁的封面**：封面單頁時，封面前面有一張空白頁，封面在閱讀方向的那一側，點封面就是下一頁（之前封面單獨置中，點到一半是上一頁，在第一頁就換到上一個資料夾）。在封面按 Shift+D 拿掉或加回這張空白頁。空白頁在深色的背景上是白色、淺色的背景上是黑色，看得出是一頁；跳頁（Ctrl+G）的縮圖中也是，深色主題時白色、淺色主題時黑色
- **讀到的頁不被蓋掉**：開啟一本書時顯示的那一頁，翻到別頁或在那一頁停留 0.1 秒才算讀到這裡。之前再開啟讀到一半的書時（開啟資料夾直接以預覽模式顯示第一頁），記下的頁立刻被第一頁蓋掉
- **使用手冊**：「說明 → 使用手冊…」（F1）開啟這個版本的使用手冊，同歡迎畫面的連結
- **捲軸**：所有的捲軸都浮在內容上了（1.5.0 起的縮圖、頁面與資料夾樹之外，清單、設定、書籤管理員與其他視窗）。設定的各頁在內容的左右留空間，捲軸不會蓋到設定
- **淺色主題**：深藍色在面積大的地方改淡：清單與資料夾樹選取的列是淺灰（有焦點時加上框），選單中滑鼠滑過的項目是淺灰，預設的按鈕是淺藍
- **閱讀歷史保留更多**：「設定 → 通用 → 閱讀歷史最多保留」10～1000 本（一開始 200 本，之前是 10 本）
- **多個外部程式**：「設定 → 檔案操作」列出開啟檔案用的程式，每個有名稱（可以改）：第一個是「以外部程式開啟」用的，「檔案 → 以…開啟」（與縮圖的右鍵選單）列出全部與系統預設的程式。1.5.0 設定的那一個程式成為第一個
- **修正**：浮在內容上的捲軸（1.5.0）：滑鼠在捲軸上時滾輪與左鍵以外的按鍵沒有作用；快速劃過邊緣之後留下粗的捲軸；控制列自動隱藏時拖曳捲軸，內容跳一段；縮圖比縮圖區寬時沒有橫的捲軸；資料夾樹的橫捲軸每次移動都閃一下；深色主題的細條在白色的頁面上看得清楚一些。縮放比例大於 100% 的螢幕上，視窗最大化或全螢幕時，最右邊（最下面）那一列像素的滾輪與點擊沒有作用
- **安全性**：外部程式的路徑前後有引號時（檔案總管的「複製為路徑」就是這樣），1.0.4 起不接受的批次檔（.bat、.cmd）仍然可以設成外部程式

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.6.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.6.0-windows-x64-portable.zip`（可攜版）。安裝在 1.5.0 或更早的版本上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.6.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS
- 降回 1.5.0 或更早的版本時，閱讀歷史只保留最新的 10 本

## 1.5.0

Searching the subfolders, covers and sorting; finding in the folder tree, redo and scroll bars over the content. / 搜尋子資料夾、封面與排序；資料夾樹的尋找、重做與浮在內容上的捲軸。

### English

- **Search conditions**: the ⋯ button beside the text of the search bar (Ctrl+F) shows the conditions: the kind (all, pictures, folders and archives), the subfolders too, and leaving out the folders without pictures of their own (those with subfolders, archives or cover pictures only). They are remembered; hidden, the ⋯ is lit while one is changed
- **Search the subfolders**: with the subfolders, the items found anywhere below show as you type, as far down as Settings → Advanced says (5 levels at first; at most 100,000 items are looked at, only the folders and archives when you search for those, and the status bar says when the search stopped there). Archives are matched by their names, not opened
- **Results grouped by folder**: a header for each folder, with how many were found in it; click it to fold or unfold, right-click it to unfold only this group, select it or open the folder. View → Group By → Path (or the empty space's context menu) groups them or not, and Reverse Order reverses the groups; Expand All and Collapse All beside it can have keys (Settings → Keyboard Shortcuts). Not grouped, the folder shows under each name
- **Opening a result and coming back**: a picture opens with the pages of its folder, and Esc, Alt+← or Backspace returns to the results (Backspace too from a folder opened from them); Back returns to the results as you left them, without searching again (F5 searches again). Open Containing Folder in a result's context menu goes to its folder. Renaming, deleting or moving results shows at once; pasting and new folders are off in the results
- **Going through the results**: once a folder or archive is opened from the results (of the folder alone too), the next and previous folder (Alt+↓, Alt+↑, the Go menu, past the last page, the next book at the end of the reading mode) are the next and previous result. A tag at the left of the location field says which ("特典 2 / 15"): click it to return to the results, or its × to go back to the folders beside
- **Search history**: ↑ and ↓ in the search bar bring back the texts searched for before (kept once typing pauses for a second, on Enter, when a result is opened or the field is left; a text typed on takes the place of the one kept on the way; Settings → Advanced clears them). Down no longer goes back to the items: Enter does
- **Covers**: a picture named `cover` (or else `folder`), whatever its extension, is the cover of its folder or archive
- **The cells fill the width**: the thumbnails share the width of the window, with no gap left at the right
- **Natural Sort**: View → Sort By can sort names character by character (10 before 2) with Natural Sort off, as File Explorer does with numerical sorting off
- **Hidden files and folders**: Settings → General → Hidden items lists them, drawn faint with a mark; system files stay unlisted
- **Pictures being read**: a picture being viewed, made a thumbnail of or copied can be moved, renamed or deleted meanwhile (Windows)
- **Empty folders**: right-clicking an empty folder (or where nothing was found) shows the menu of the empty space: a new folder, pasting, refreshing
- **Pictures put back**: a picture deleted elsewhere and put back (from the Recycle Bin) gets its thumbnail again once its folder is opened again, or once it is viewed
- **Redo**: Edit → Redo (Ctrl+Shift+Z or Ctrl+Y) does again what Undo undid: renames again, deletes again, moves again, puts copies and new folders back from the Recycle Bin. As undoing, not what would change where you are or the pages being viewed, and the bottom right says what was redone. A new file operation takes it away
- **Finding in the folder tree**: with the keys in the folder tree, Ctrl+F shows a find bar under its title: the next folder listed whose name holds the text is selected as you type; Enter and F3 go to the next one, Shift+Enter and Shift+F3 to the one before; ↑ and ↓ go through the texts found before (a history of its own); Esc closes it, and Enter then opens the folder found. The field shows how many match and which one is selected (2/8), and the parts of their names that match are highlighted
- **Scroll bars over the content**: the thumbnails, the pages of the preview and the reading mode and the folder tree have scroll bars drawn over them: thin while scrolling, wider when the mouse comes to the edge (drag them, or click the track to go there), fading out after. They take no room: the thumbnails use the whole width
- **Going to a page**: with Ctrl+G, a click on one of the thumbnails shown (or its page number) goes to that page, or to that pair of pages. The wheel moves a page a step meanwhile (a touchpad: swipe sideways), the thumbnails can be dragged sideways, and the page slider dragged stays where you let it go until Enter
- **The folder tree scrolls sideways** to show a name that goes on past the right (at once as you click it), and the folders inside where you are when it goes there. It gets there faster in large folders (below a folder of 3,000 folders: about 0.55 → 0.2 seconds)
- **Scrolling sideways**: in the preview mode, a page wider than the window scrolls sideways with the wheel tilted, a touchpad swiped sideways or Shift+wheel
- **Touchpads**: in the preview mode, a touchpad's swipe only scrolls a page larger than the window, and no longer turns pages (nor over the page slider); the mouse wheel still turns a page a step
- **Archives**: libarchive 3.8.12 and xz 5.8.5, with fixes for some RAR5 and TAR archives

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.5.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.5.0-windows-x64-portable.zip` (the portable version). Installed over 1.4.0 or an earlier version, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.5.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **搜尋的條件**：按搜尋列（Ctrl+F）文字右邊的「⋯」顯示條件：種類（全部、圖片、資料夾與壓縮檔）、包含子資料夾、排除沒有圖片的資料夾（只有子資料夾、壓縮檔或封面圖片的不算有圖片）。都會記住；條件收起時改過的話「⋯」會亮著
- **搜尋子資料夾**：包含子資料夾時，邊打字邊顯示下層各處找到的項目，往下的層數照「設定 → 進階」（一開始是 5 層；最多找 10 萬個項目，只找資料夾與壓縮檔時只算它們，在那裡停止時狀態列會說明）。壓縮檔只比對名稱，不打開
- **結果按資料夾分組**：每個資料夾一個標題，寫著找到幾個；點標題摺疊或展開，按右鍵可以只展開這一組、選取這一組或開啟這個資料夾。「檢視 → 分組方式」（或空白處的右鍵選單）取消「路徑」就不分組，「反向排序」讓組的順序反過來；旁邊的全部展開、全部摺疊可以設快速鍵（「設定 → 快速鍵」）。不分組時，名稱下面寫著所在的資料夾
- **開啟結果與返回**：開啟圖片時頁是它的資料夾的全部圖片，Esc、Alt+← 或 Backspace 回到結果（從結果開啟的資料夾按 Backspace 也是）；返回時照剛才的樣子，不重新找（F5 重新找）。結果的右鍵選單「開啟所在的資料夾」前往它的資料夾。在結果中改名、刪除、移動，立刻跟著改變；結果中不能貼上、新增資料夾
- **依序看搜尋結果**：從結果（只找這一層的也可以）開啟資料夾或壓縮檔之後，上一個、下一個資料夾（Alt+↑、Alt+↓、「前往」選單、翻過最後一頁、閱讀模式結尾的下一本）是上一個、下一個結果。路徑欄左邊的標籤寫著第幾個（「特典 2 / 15」）：按它回到結果，按它的 × 改回同一層的資料夾
- **搜尋記錄**：在搜尋列按 ↑、↓ 換成之前搜尋過的文字（停止輸入 1 秒、按 Enter、開啟結果或點到別處時記下，接著打下去的文字取代打到一半記下的；「設定 → 進階」可以清除）。↓ 不再回到項目，請按 Enter
- **封面**：名稱是 `cover`（沒有時是 `folder`）的圖片，不論副檔名，就是資料夾或壓縮檔的封面
- **格子填滿寬度**：縮圖平均分配視窗的寬度，右邊不再留空
- **自然排序**：「檢視 → 排序方式」取消「自然排序」時，名稱逐字比較（10 在 2 之前），同檔案總管關閉數字排序時
- **隱藏的檔案與資料夾**：「設定 → 通用 → 隱藏的項目」打開時列出，畫淡並加上標記；系統檔照舊不列出
- **正在讀取的圖片**：正在看、產生縮圖或複製中的圖片，也可以同時移動、改名、刪除（Windows）
- **空的資料夾**：在空的資料夾（或搜尋沒有符合的時候）按右鍵，顯示空白處的選單：新增資料夾、貼上、重新整理等
- **還原的圖片**：在別處刪除又從資源回收筒還原的圖片，再次進入資料夾或看過它之後，縮圖會重新產生
- **重做**：「編輯 → 重做」（Ctrl+Shift+Z 或 Ctrl+Y）再做一次剛復原的操作：再改名、再刪除、再移動，複製與新增資料夾從資源回收筒放回。規則同復原：不做會改到目前的位置或正在看的頁的操作，右下角會提示重做了什麼。做了新的檔案操作就不能重做
- **在資料夾樹中尋找**：鍵盤在資料夾樹中時按 Ctrl+F，標題下面出現尋找列：邊打字邊選取下一個名稱包含那些字的資料夾；Enter、F3 到下一個，Shift+Enter、Shift+F3 到上一個；↑↓ 切換之前找過的文字（樹自己一份記錄）；按 Esc 關閉，再按 Enter 開啟找到的資料夾。輸入框中顯示符合的個數與選取的是第幾個（2/8），名稱中符合的字會標示出來
- **浮在內容上的捲軸**：縮圖、預覽與閱讀模式的頁、資料夾樹的捲軸浮在內容上：捲動時是細條，滑鼠移到邊緣時變成粗條（可以拖曳，按在軌道上直接跳到那裡），之後淡出。不佔空間：縮圖用到整個寬度
- **跳頁**：按 Ctrl+G 時，按上方顯示的縮圖（或它的頁碼）前往那一頁，雙頁時那一組。這時滾輪一格移動一頁（觸控板左右滑動），縮圖可以左右拖曳，拖曳滑桿放開時停在那裡，按 Enter 才前往
- **資料夾樹的橫向捲動**：名稱超出右邊時往右捲到看得到（點選時立刻捲動），到了目前的位置時也看得到它裡面的資料夾。在大的資料夾中更快到達（3,000 個資料夾的下一層：約 0.55 → 0.2 秒）
- **左右捲動**：預覽模式中頁面比視窗寬時，滾輪左右傾斜、觸控板左右滑動或 Shift＋滾輪可以左右捲動
- **觸控板**：預覽模式中觸控板的滑動只捲動比視窗大的頁，不再翻頁（在頁面滑桿上也是）；滑鼠滾輪照舊一格一頁
- **壓縮檔**：libarchive 3.8.12 與 xz 5.8.5，修正了部分 RAR5 與 TAR 壓縮檔的問題

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.5.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.5.0-windows-x64-portable.zip`（可攜版）。安裝在 1.4.0 或更早的版本上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.5.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

## 1.4.0

Layout, the folder tree and immersive mode. / 版面、資料夾樹與沉浸模式。

### English

- **Layout**: in the preview and the reading mode, the bars above (the menu bar, the toolbar and the bookmarks bar) and below (the page slider and the status bar) can each always show or hide automatically, the two modes sharing the setting now: Settings → General → Layout (checked, a bar always shows), or View → Layout. A hidden bar shows over the pages when the mouse stays at its edge, without moving them, and hides again when the mouse leaves. The thumbnail mode shows its bars always, as before
- **Full screen follows the layout**: the bars show in full screen as set; until 1.3.0 full screen always hid them in the preview and the reading mode. To see only the pages, uncheck the bars in Layout; Tab shows and hides the bars that hide automatically, as before
- **Go to the location field**: Ctrl+L or Alt+D, as in a browser and the file explorer; a hidden top bar shows meanwhile
- **Upgrading from 1.3.0**: the auto-hiding the preview and the reading mode had apart becomes one: a bar either mode hid hides automatically
- **Folder tree**: a bar of icons at the left of the window opens the folder tree, in every mode (View → Folder Tree; no key unless you set one). It lists the drives, folders and archives and follows where you are; double-click one to go there. Above it: the name of where you are (click it to bring the tree back there) and the pin; its context menu also reveals where you are and collapses all. Not pinned, it shows over the pages and closes when you click outside it; pinned, it stays open beside them. Right-click an item to open, delete, rename or bookmark it or make a new folder in it (the folder you are in and those holding it are not renamed or deleted), and drag thumbnails onto a folder of the tree, or a folder of the tree onto another, to move them there. The left bar shows always in the thumbnail mode; in the preview and the reading mode it hides automatically by default (Layout has a third check for it)
- **Immersive mode**: Shift+F11 (View → Immersive Mode): full screen with every bar of the preview and the reading mode hidden whatever the layout, showing at the edges or with Tab; the thumbnail mode keeps its bars, so there it is full screen, and switching modes keeps it. Shift+F11, Esc or F11 leaves it, back to the window as it was
- **What Ctrl+Z undid**: told at the bottom right ("Rename undone: …"), so that one pressed by mistake is noticed
- **Undo in the preview and the reading mode**: Ctrl+Z there undoes more than deletions now, a folder renamed in the folder tree, say, but not what would change the pages you are viewing (undo that in the thumbnail mode). What would change the folder you are in or one holding it is not undone, in any mode, until you are elsewhere
- **Menus and hiding bars**: a bar that hides automatically no longer hides as a menu opened from it (the menu bar, a toolbar button, the bookmarks bar) is closed with the mouse still over the bar

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.4.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.4.0-windows-x64-portable.zip` (the portable version). Installed over 1.3.0 or an earlier version, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.4.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **版面**：預覽、閱讀模式的上方列（選單列、工具列與書籤列）與下方列（頁面滑桿與狀態列）可以各自固定顯示或自動隱藏，兩個模式現在共用一組設定：「設定 → 通用 → 版面」（勾選的固定顯示），或「檢視 → 版面」。隱藏的列在滑鼠停在它的邊緣時浮出，蓋在頁面上，不移動頁面，滑鼠離開後收回。縮圖模式照舊一律顯示控制列
- **全螢幕跟隨版面**：全螢幕時控制列照設定顯示；1.3.0 之前，預覽、閱讀模式的全螢幕一律隱藏控制列。只想看頁面時，在「版面」取消勾選；Tab 同以前，顯示或隱藏自動隱藏的列
- **前往路徑欄**：Ctrl+L 或 Alt+D，同瀏覽器與檔案總管；上方列隱藏時跟著浮出
- **從 1.3.0 升級**：預覽、閱讀模式各自的自動隱藏合成一組：任一個模式隱藏的那一列就是自動隱藏
- **資料夾樹**：視窗左邊的圖示列打開資料夾樹，三個模式都有（「檢視 → 資料夾樹」；預設沒有快速鍵，可以自己設）。它列出磁碟機、資料夾與壓縮檔，跟著目前的位置，雙擊就到那裡。上方是目前的位置的名稱（點一下樹就回到那裡）與釘選，右鍵選單也能定位到目前的位置、全部摺疊。沒有釘選時浮在頁面上，點面板外就關閉；釘選之後一直開著，在頁面旁邊。在項目上按右鍵可以開啟、刪除、重新命名、加入書籤或在其中新增資料夾（目前的位置與它的上層不能重新命名、刪除），把縮圖拖到樹的資料夾上、或把樹的資料夾拖到另一個資料夾上是移動。左側列在縮圖模式一律顯示；預覽、閱讀模式預設自動隱藏（「版面」多了它的勾選）
- **沉浸模式**：按 Shift+F11（「檢視 → 沉浸模式」）：全螢幕，預覽、閱讀模式不管版面的設定，所有的列都隱藏，滑鼠移到邊緣或按 Tab 時浮出；縮圖模式的列照舊顯示，所以就是全螢幕，切換模式時不離開。再按 Shift+F11、Esc 或 F11 離開，回到原本的視窗
- **Ctrl+Z 復原了什麼**：右下角提示（「已復原重新命名：…」），誤按時也看得出來
- **預覽、閱讀模式的復原**：Ctrl+Z 現在不只復原刪除，例如在資料夾樹中改名的資料夾也能復原，但不復原會改到正在看的頁的操作（請在縮圖模式中復原）。會改到目前的位置或它的上層的操作，任何模式都要到別的地方之後才能復原
- **選單與自動隱藏的列**：從自動隱藏的列打開選單（選單列、工具列的按鈕、書籤列），滑鼠還在列上時關閉選單，列不再跟著收回

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.4.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.4.0-windows-x64-portable.zip`（可攜版）。安裝在 1.3.0 或更早的版本上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.4.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

## 1.3.0

Display and switching volumes. / 顯示與換本。

### English

- **Shrink only, never enlarge**: Settings → General → Image size, or the display mode and page width menus. Fit to window, fit to width and fit to height (and the reading mode's percentage of the window's width) no longer enlarge a picture smaller than the window: it is shown at its original size, centred. Original size, a size of your own and zooming in (Ctrl+=) still go beyond 100%. Off by default, as before
- **Background**: Settings → General → Background colours the space around the pages and the transparent parts of pictures, and in the reading mode the sides, the gaps between pages and the blocks at the end and start of a volume: Same as the Theme (the default, as before), Black, White, Gray, or Custom… for a colour of your own. The text on it (a page that cannot be read, those blocks) changes to stay readable
- **Auto-rotate wide pages** (preview mode): Settings → Preview Mode, or the display mode menu: Don't Rotate (the default), Rotate Right 90° or Rotate Left 90°. When the window is taller than wide, a page wider than tall is turned, as on a screen turned upright; with two pages side by side, only a page shown alone. R and Shift+R turn it on from there
- **Flipping** (preview mode): H flips the page horizontally, V vertically; press again to flip it back. Also in the View menu and the context menu's Rotate and Flip, and the mouse can be set to do it. As rotating, the current page only. If you already use H or V for something else, your keys stay and flipping has none: set them in Settings → Keyboard Shortcuts (Show All lists them)
- **Back from the first page**: Settings → General → Back from the first page. When turning back from the first page goes on to the previous folder (After the last page: Go to the Next Folder), it opens there at Previous Folder's First Page (the default, as before) or Previous Folder's Last Page, in the preview mode and the reading mode (there at the bottom of the last page). Alt+↑ and the menus still open its first page
- **Wide pages** (preview mode, two pages): how wide a picture must be to be shown alone is set beside Show wide pages alone in Settings → Preview Mode: width ÷ height greater than 1.00 to 2.00 (1.00, wider than tall, by default as before). Raised, pages only a little wider than tall stay side by side
- **The next volume in the reading mode: click or drag**: the block below the last page says what comes next; click it, or drag the pages up: an icon slides in over them from the bottom, its colour moving from this volume to the next one as you drag (this volume › the next one; to go back to the first page, an arrow up in a circle that fills), and let go once the next one has filled to go on to the next folder (or back to the first page, as set in Settings → General → After the last page). Let go before that and the icon slides back out. Scrolling (the wheel, the touchpad, the keys) stops at the end, so it never leaves the volume; there, holding a key that scrolls down or turns the page (↓, Space, PageDown, →) works like the drag: held for about 0.2 seconds, it fills in about half a second more (held all the way down to the end, it carries straight on), and pressing it once tells you so. Above the first page is a block like it, out of view when a volume opens: scroll up to it, then click it, drag the pages down or hold ↑ (or ←), to go to the previous folder (when going on to the next folder is set). This replaces 1.2.0's pause-then-scroll and its message
- **The display mode menu**: the toolbar's display mode button, View → Display Mode and the context menu's Display Mode are the same menu, now with Shrink Only, Never Enlarge, and the reading direction and auto-rotate under their titles. View → Reading Direction is gone: the reading direction is in this menu (and in Settings → Preview Mode). The reading mode's page width menu has Shrink Only, Never Enlarge too
- **Context menus**: the preview mode's adds Next Folder and Previous Folder, Display Mode, Rotate and Flip, Reading Mode and Bookmark This Location; the reading mode's adds Next Folder and Previous Folder, Page Width and Bookmark This Location

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.3.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.3.0-windows-x64-portable.zip` (the portable version). Installed over 1.2.0 or an earlier version, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.3.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **只縮小，不放大**：「設定 → 通用 → 圖片的大小」，或顯示方式、頁面寬度的選單。符合視窗、寬度、高度（與閱讀模式的符合視窗寬度的百分比）不再把比視窗小的圖放大，以原始大小置中顯示。原始大小、指定比例與放大（Ctrl+=）照舊可以超過 100%。預設不勾，同之前
- **背景**：「設定 → 通用 → 背景」改變頁面周圍與圖片透明的部分，以及閱讀模式頁面的兩側、頁與頁之間與一本的結尾、開頭的區塊的顏色：照主題（預設，同之前）、黑、白、灰，或以「自訂…」選自己的顏色。上面的文字（讀不出的頁、結尾與開頭的區塊）跟著改變，保持看得清楚
- **自動旋轉**（預覽模式）：「設定 → 預覽模式」或顯示方式的選單：不旋轉（預設）、向右旋轉 90°、向左旋轉 90°。視窗高大於寬時，把寬大於高的頁轉過來，例如直立的螢幕；雙頁時只轉單獨顯示的頁。R、Shift+R 從那個角度再轉
- **翻轉**（預覽模式）：H 水平翻轉、V 垂直翻轉，再按一次恢復；也在「檢視」選單與右鍵選單的「旋轉與翻轉」，滑鼠也可以指定。同旋轉，只作用在目前的頁。H 或 V 已經是你給其他動作的按鍵時，照舊是你的，翻轉沒有按鍵：在「設定 → 快速鍵」設定（「詳細設定」列出）
- **往前翻過第一頁時**：「設定 → 通用 → 往前翻過第一頁時」。在第一頁往回翻、前往上一個資料夾時（「翻過最後一頁時」是「前往下一個資料夾」），到「上一個資料夾的第一頁」（預設，同之前）或「上一個資料夾的最後一頁」，預覽、閱讀模式都是（閱讀模式從最後一頁的底端顯示）。Alt+↑ 與選單照舊到第一頁
- **橫向圖片**（預覽模式的雙頁）：多寬算橫向、單獨顯示，在「設定 → 預覽模式」的「橫向圖片單獨顯示」右邊設定：寬 ÷ 高 大於 1.00～2.00（預設 1.00，即寬大於高，同之前）。調高時，只比正方形寬一點的頁照樣並排
- **閱讀模式的下一本：點擊或拖曳**：最後一頁下面的區塊說明接著是什麼；點擊它，或把頁面往上拖：圖示從畫面的下緣滑入，蓋在頁面上，顏色隨拖曳從這本移到下一本（「這本 › 下一本」；回到第一頁時是圓形中往上的箭頭，由下往上填滿），下一本填滿之後放開，就前往下一個資料夾（或照「設定 → 通用 → 翻過最後一頁時」回到第一頁）。還沒填滿就放開時圖示退回。捲動（滾輪、觸控板、按鍵）停在結尾，不會離開這一本；在結尾長按往下捲動、翻頁的鍵（↓、Space、PageDown、→）同拖曳：按住約 0.2 秒之後，再約半秒填滿（一路按住捲到結尾時直接接著），按一下時提示這個操作。第一頁上面也有同樣的區塊，開啟一本時在畫面之外：往上捲動到它，再點擊、往下拖曳頁面或長按 ↑（或 ←），前往上一個資料夾（設定為前往下一個資料夾時）。取代 1.2.0 的「停一下再捲動」與它的提示
- **顯示方式的選單**：工具列的顯示方式按鈕、「檢視 → 顯示方式」與右鍵選單的「顯示方式」是同樣的選單，加上「只縮小，不放大」，以及有標題的「閱讀方向」與「自動旋轉」。「檢視 → 閱讀方向」拿掉，閱讀方向在這個選單中（與「設定 → 預覽模式」）。閱讀模式的頁面寬度的選單也有「只縮小，不放大」
- **右鍵選單**：預覽模式加上下一個、上一個資料夾，顯示方式，旋轉與翻轉，閱讀模式與將這個位置加入書籤；閱讀模式加上下一個、上一個資料夾，頁面寬度與將這個位置加入書籤

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.3.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.3.0-windows-x64-portable.zip`（可攜版）。安裝在 1.2.0 或更早的版本上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.3.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

## 1.2.0

Shared actions and turning pages with the arrow keys. / 共用的動作與方向鍵翻頁。

### English

- **Keys set once**: zooming in and out (in the thumbnail mode, the thumbnail size) and going to the next and previous folder are global actions now, with the same keys in the three modes; the eight actions of the animation are one group for the preview and the reading mode. Changing their keys once in Settings → Keyboard Shortcuts changes them in every mode
- **Folders: Alt+↓ and Alt+↑** go to the next and previous folder or archive beside this one, in every mode, as Alt+← and Alt+→ go back and forward. **Ctrl+→ and Ctrl+← no longer do**: add them to Next Folder and Previous Folder in Settings → Keyboard Shortcuts if you want them back
- **Page turn direction** (preview mode): Settings → Preview Mode → Page turn direction chooses which of → and ← is the next page: Left to Right (→, the default, as before), Right to Left (←), or By Reading Direction, as a book's pages turn (right to left, the left page is turned over to the right: → is the next page). A picture under it shows the way the page is turned, and one under Reading direction the order the pages are read in; Double page is above them now. → and ← are the new actions Turn Page Left to Right and Turn Page Right to Left; Next Page and Previous Page keep PageDown and PageUp, which the menus show now. A click turns pages as before, and in the reading mode → and ← still go to the next and previous page
- **Zoom**: + and - without Ctrl no longer zoom or change the page width; Ctrl+= and Ctrl+- as before
- **Exit**: Alt+F4 is a key of Exit with Ctrl+Q, and the File menu shows it. On Windows, Alt+F4 closes the window as before
- **Settings → Keyboard Shortcuts**: the actions are in groups: Global, File Operations, Bookmarks, Animation and the three modes. The list has the actions changed most; Show All lists every one. A search finds all of them, listed or not. The action selected, and one whose key is already used, are named with their group ("File Operations: Cut"). In the reading mode, Scroll to the Top and Scroll to the Bottom are named First Page and Last Page, as in the menus
- **Settings → Mouse**: the lists of actions have the same groups, a line between each
- **Your keys**: the keys you changed in 1.0 or 1.1.0 keep working. An action of several modes merged into one gets the keys changed in each (up to three; the preview mode's first); a changed Next Page or Previous Page of the preview mode gives its → or ← to Turn Page Left to Right or Turn Page Right to Left, so the arrows do what they did. An action whose keys you changed keeps your keys and gets none of the new ones (Next Folder changed to N has N, not Alt+↓), and a new key you gave another action stays with it (Up changed to Alt+↑ keeps it; Previous Folder then has no key). The settings are converted when 1.2.0 starts, and saved so
- **Shortcut files**: exported files are of version 3; 1.2.0 imports those of 1.0 and 1.1.0, converting them in the same way. Back in 1.1.0, what 1.2.0 moved or added is left out there, those actions having their default keys, and importing a file of 1.2.0 leaves them out

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.2.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.2.0-windows-x64-portable.zip` (the portable version). Installed over 1.1.0 or 1.0, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.2.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **按鍵只設一次**：放大、縮小（縮圖模式是縮圖的大小）與下一個、上一個資料夾改為全域的動作，三個模式同一組按鍵；動畫的 8 個動作是預覽、閱讀模式共用的一組。在「設定 → 快速鍵」改一次，每個模式都跟著變
- **資料夾：Alt+↓、Alt+↑** 前往同一層的下一個、上一個資料夾或壓縮檔，每個模式都是，同 Alt+←、Alt+→ 返回、前進。**Ctrl+→、Ctrl+← 不再前往資料夾**：要的話在「設定 → 快速鍵」加到「下一個資料夾」「上一個資料夾」
- **翻頁方向**（預覽模式）：「設定 → 預覽模式 → 翻頁方向」選 →、← 哪一個是下一頁：由左向右（→，預設，同之前）、由右向左（←），或依閱讀方向，同實體書（由右至左時將左側的書頁往右翻，→ 是下一頁）。它與「閱讀方向」底下各有一張圖，畫出翻頁的方向與閱讀的順序；「雙頁」移到這兩項的上方。→、← 是新的動作「由左向右翻頁」「由右向左翻頁」；「下一頁」「上一頁」留下 PageDown、PageUp，選單改為顯示這兩個。點擊翻頁照舊，閱讀模式的 →、← 照舊是下一頁、上一頁
- **縮放**：不按 Ctrl 的 +、- 不再放大、縮小或改變頁面寬度；Ctrl+=、Ctrl+- 照舊
- **結束**：Alt+F4 與 Ctrl+Q 都是「結束」的按鍵，「檔案」選單顯示 Alt+F4。Windows 上 Alt+F4 照舊由系統關閉視窗
- **設定 → 快速鍵**：動作分組：全域、檔案操作、書籤、動畫與三個模式。清單列出常改的動作，按「詳細設定」列出全部。搜尋找得到全部的動作，沒有列出的也是。選取的動作與按鍵已用於的動作寫出組（「檔案操作：剪下」）。閱讀模式的「捲到最上面」「捲到最下面」改名為選單中的「第一頁」「最後一頁」
- **設定 → 滑鼠**：動作的清單照同樣的組，每一組以分隔線分開
- **改過的按鍵**：1.0、1.1.0 改過的按鍵照舊有效。幾個模式合併成一個的動作，合併各模式改過的按鍵（最多三組，預覽模式的在前）；預覽模式改過的「下一頁」「上一頁」把 →、← 交給「由左向右翻頁」「由右向左翻頁」，方向鍵的作用不變。改過按鍵的動作照舊用改過的，不加上新的按鍵（例如「下一個資料夾」改成 N 的，只有 N，沒有 Alt+↓）；新的按鍵已經設給其他動作的，留在那個動作（例如「上一層」改成 Alt+↑ 的，照舊是「上一層」，「上一個資料夾」沒有按鍵）。設定在啟動 1.2.0 時轉換，之後照新的寫法保存
- **快速鍵檔**：匯出的檔是版本 3；1.2.0 匯入 1.0、1.1.0 的檔時同樣轉換。回到 1.1.0 時，1.2.0 移動或新增的部分在那裡略過，那些動作用預設的按鍵，匯入 1.2.0 的檔時也略過這些動作

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.2.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.2.0-windows-x64-portable.zip`（可攜版）。安裝在 1.1.0 或 1.0 上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.2.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

## 1.1.0

Keyboard shortcuts and the mouse. / 快速鍵與滑鼠。

### English

- **Several keys for an action**: each action can have up to three keys; Settings → Keyboard Shortcuts has a box to record each. The keys that could not be changed before are in the list now, to change or remove: Esc (leave full screen, or else go back to the thumbnails), PageDown and PageUp, and Ctrl with the keypad's +
- **The two Enter keys** are one key in the shortcuts: a key with Enter works with the main and the keypad's Enter, and is shown as Return. In the thumbnail mode the keypad's Enter goes with the keys of Open; it always opened before
- **New keys**: Alt+Enter switches full screen, as F11 does; + and - without Ctrl zoom in the preview mode and change the page width in the reading mode. An action whose keys you changed in 1.0 keeps your keys and gets none of the new ones; add them in Settings → Keyboard Shortcuts if you want them (Next Page changed to N has only N, not PageDown)
- **The mouse** (a new tab, Settings → Mouse): in the preview and the reading mode, the double-click, the middle and the right button and the side buttons can each do an action of the keyboard shortcuts, or nothing. By default the middle button switches full screen. With an action on the right button, Shift+right-click opens the context menu. The wheel and the click of the preview mode moved here from the Preview Mode tab
- **Clicking to turn pages** (preview mode) follows the reading direction: right to left (the default), the left half of the page turns to the next page and the right half to the previous one; left to right, the other way around. In 1.0 the right half always turned to the next page, so with the default direction a click now turns the other way. Settings → Mouse can also make a click anywhere turn to the next page, or clicks not turn pages. With two pages side by side, the halves meet at the seam between the pages: when they differ in width, a click on the right page is on the right half. Before, the middle of the window divided them
- **Touchpad** (preview mode): a swipe that turned the page turns no more, also as the finger is lifted or the swipe glides on, which turned pages back and forth; the next swipe can come sooner after one. A swipe that scrolls a page larger than the window stops at its end; the next swipe turns the page. The mouse wheel turns as before
- **The side buttons**, pressed twice quickly, act twice (go back twice), in the thumbnail mode too. Before, the second press did nothing
- **Toolbar**: the buttons' tooltips show their keys, as "Back (Alt+Left)"; the zoom buttons' are those of the mode shown
- **Settings**: Alt+M goes to the new Mouse tab; the Memory tab is Alt+Y. On the Keyboard Shortcuts tab, the preview and the reading mode list their actions by kind: turning pages, folders, scrolling, zooming and so on
- **Shortcut files**: exported files are of version 2, for several keys; 1.1.0 imports those of 1.0. Back in 1.0.x, an action with several keys has its default keys there, and importing a file of 1.1.0 leaves such actions out

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.1.0-windows-x64-setup.exe` (the installer), `Tsuzuku-1.1.0-windows-x64-portable.zip` (the portable version). Installed over 1.0, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.1.0-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **一個動作多組按鍵**：每個動作最多三組按鍵，「設定 → 快速鍵」每一組一個錄製框。原本不能改的按鍵收進清單，可以改、可以取消：Esc（離開全螢幕，不是全螢幕時回到縮圖模式）、PageDown、PageUp、Ctrl＋數字鍵盤的 +
- **兩個 Enter 鍵**在快速鍵中是同一個鍵：有 Enter 的按鍵，主鍵盤與數字鍵盤的 Enter 都可以，顯示為 Return。縮圖模式中數字鍵盤的 Enter 跟著「開啟」的按鍵，原本固定是開啟
- **新的按鍵**：Alt+Enter 切換全螢幕，同 F11；不按 Ctrl 的 +、- 在預覽模式放大、縮小，在閱讀模式改變頁面寬度。1.0 改過按鍵的動作照舊用改過的，不加上新的按鍵，要的話在「設定 → 快速鍵」加上（例如「下一頁」改成 N 的，只有 N，沒有 PageDown）
- **滑鼠**（新的頁簽「設定 → 滑鼠」）：預覽模式與閱讀模式的雙擊、中鍵、右鍵與側鍵，可以各指定一個快速鍵中的動作，或不做事；預設中鍵切換全螢幕。右鍵指定動作時，按住 Shift 按右鍵開啟右鍵選單。預覽模式的滾輪與點擊從「預覽模式」頁簽移到這裡
- **點擊翻頁**（預覽模式）改為依閱讀方向：由右至左（預設）時點左半是下一頁、右半是上一頁，由左至右時相反。1.0 一律是右半下一頁，所以預設的閱讀方向下與 1.0 相反。「設定 → 滑鼠」也可以改為整個畫面下一頁或不翻頁。雙頁時以兩頁的接縫為界：兩頁寬度不同時，點在右頁就是右半。原本以視窗的正中間為界
- **觸控板**（預覽模式）：翻頁之後，同一次滑動不再翻頁，手指離開、慣性滑動時也是（原本可能往回翻再往前翻）；一次滑動之後可以更快接著滑下一次。頁面比視窗大時，捲動到底的那一次滑動停在底部，再滑一次才翻頁。滑鼠滾輪照舊
- **側鍵**快速按兩下時執行兩次（返回兩次），縮圖模式也是。原本第二下沒有作用
- **工具列**：按鈕的提示有它的按鍵，例如「返回（Alt+左鍵）」；縮放的按鈕是目前的模式的
- **設定**：Alt+M 是新的「滑鼠」頁簽，「記憶體」頁簽改為 Alt+Y；快速鍵頁簽的「向下捲動一頁」「向上捲動一頁」（Space、Shift+Space）改名為「向下捲動一個畫面」「向上捲動一個畫面」；預覽模式與閱讀模式的動作依類別排列：翻頁、資料夾、捲動、縮放等
- **快速鍵檔**：匯出的檔是版本 2，可以有多組按鍵；1.1.0 照常匯入 1.0 的。回到 1.0.x 時，有多組按鍵的動作在那裡用預設的按鍵，匯入 1.1.0 的檔時略過這些動作

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.1.0-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.1.0-windows-x64-portable.zip`（可攜版）。安裝在 1.0 上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.1.0-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

## 1.0.5

Fixes for 1.0.4. / 1.0.4 的修正。

### English

- **Files only in the cloud** (OneDrive's Files On-Demand and the like, Windows): the thumbnail mode no longer downloads them to make thumbnails and covers, and the reading mode and the two pages side by side no longer download every page of a book to learn their sizes. A picture, an archive, or a folder whose cover is in such a file shows its icon with a cloud mark ("Only in the cloud: downloaded when opened"), and such a page shows a cloud among the thumbnails while the page slider is dragged; what you open is downloaded as before, and once back in the thumbnail mode, its thumbnail is made. Before, browsing a folder in the cloud downloaded the archives and pictures in view
- **Icons of failures**: a picture of more pixels than the limit in the settings, or a file or archive larger than Tsuzuku reads, has an icon of its own (a picture with an arrow across it, in blue), as one not supported does; the error icon is kept for what went wrong, such as a damaged file or one that cannot be read. Before, they had the error icon
- **Folders with archives**: a folder can be renamed, moved or deleted while a cover is being read from an archive in it. Before, Windows could refuse it ("Access is denied") at that moment
- **"Access is denied"** (Windows): when a file operation fails so, the message says why it may be: a file in it open in a program, or ransomware protection (of Windows Security, or of an antivirus) blocking Tsuzuku, to be allowed there
- **Checking the downloads**: each file of the release can be checked to come from Tsuzuku's release workflow on GitHub: `gh attestation verify <file> -R terry0174/tsuzuku --source-ref refs/tags/v1.0.5` (see the User Guide)
- **Linux**: the AppImage is built in a container of Ubuntu 22.04: it still needs glibc 2.35 or later

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.0.5-windows-x64-setup.exe` (the installer), `Tsuzuku-1.0.5-windows-x64-portable.zip` (the portable version). Installed over an earlier 1.0, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.0.5-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway); with Smart App Control on, Windows 11 blocks them
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **只在雲端的檔案**（OneDrive 的「檔案隨選」等，Windows）：縮圖模式不再為了縮圖與封面把它們下載回來，閱讀模式與雙頁也不再為了知道頁的尺寸下載整本。圖片、壓縮檔，以及封面在這類檔案中的資料夾，顯示圖示加上雲朵標示（「只在雲端，開啟時才下載」），拖曳頁面滑桿時的縮圖中，這類的頁顯示雲朵；開啟的照常下載，回到縮圖模式時就做出它的縮圖。原本瀏覽雲端的資料夾時，畫面上的壓縮檔與圖片都會被下載
- **失敗的圖示**：像素超過設定的上限的圖片，以及超過 Tsuzuku 讀取上限的檔案或壓縮檔，與不支援的一樣有自己的圖示（藍色的圖片加上對角的箭頭）；錯誤圖示只用在出了問題的，例如損毀或讀不到的檔案。原本顯示錯誤圖示
- **有壓縮檔的資料夾**：正在從其中的壓縮檔讀取封面時，資料夾也可以改名、移動或刪除。原本那一刻 Windows 可能拒絕（「存取被拒」）
- **「存取被拒」**（Windows）：檔案操作因此失敗時，訊息說明可能的原因：有程式開著其中的檔案，或勒索軟體防護（Windows 安全性或防毒軟體的）擋下了 Tsuzuku，可以在那裡允許
- **確認下載的檔案**：每個檔案都可以確認來自 GitHub 上 Tsuzuku 的發布流程：`gh attestation verify <檔案> -R terry0174/tsuzuku --source-ref refs/tags/v1.0.5`（見使用手冊）
- **Linux**：AppImage 改在 Ubuntu 22.04 的容器中建置，仍是 glibc 2.35 以上

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.0.5-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.0.5-windows-x64-portable.zip`（可攜版）。安裝在之前的 1.0 上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.0.5-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）；開著「智慧型應用程式控制」的 Windows 11 會擋下
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

## 1.0.4

Fixes for 1.0.3. / 1.0.3 的修正。

### English

- **Opening Tsuzuku while it runs**: when the Tsuzuku already running does not respond for about 10 seconds, the new start says so and ends. Before, it opened a second window after 3 seconds, and the two windows saved over each other's settings, reading history and bookmarks
- **Security**: a crafted animation could keep Tsuzuku busy for a very long time. The external program (Settings) can no longer be a batch file (.bat, .cmd): choose the program itself
- **External program**: a shortcut (.lnk) to the program can be chosen. Before, the dialog did not list shortcuts, and one typed in could not be started
- **Folders with archives** (Windows): a folder can be renamed, moved or deleted right after an archive in it was read (for its cover in the thumbnails). Before, Windows refused it ("Access is denied") for 10 to 15 seconds
- **Archives**: names in TAR archives made by `git archive` (GitHub's source downloads too) are read right after their global header: on Windows names that are not ASCII were garbled, on Linux names in Shift-JIS were left out; the file name encoding can be chosen for them. Leaving a folder in the thumbnail mode stops listing a large archive for its cover, which held the next folder back on a slow disk. In an archive, the second of two entries with the same name containing "%1" gets its number and stays a picture. A solid RAR 5 or compressed TAR archive opened while the thumbnails' covers are being made no longer waits behind them, and is not decompressed twice
- **Sorting**: names are sorted the same whatever order they come in. Names starting with ②, ² or ½ go before or after all the numbers together, not among them; on Windows, names starting with "-" or "'" and then letters (as "-omake.jpg") go after the numbered pages. A folder's cover (its first picture) may change
- **Pictures**: 32-bit floating-point TIFF pictures of more than half the pixel limit open; they were reported as corrupt. Thumbnails that were too large are made once the pixel limit is raised, without F5
- **Two pages side by side**: with animations shown alone, an animated WebP or JPEG XL of one frame is paired as it was read, also once it leaves the cache. A page whose size could not be read for a moment (a network drive) is read again the next time, not taken as upright for the rest of the run
- **Animations and copying**: a read error while copying a picture or playing an animation no longer leaves "Copying" or the buffering on for good. Playing in reading order, an animation that cannot play (of one frame, or broken) no longer stops the other one too
- **Damaged animations**: an animation that cannot be opened, or that has a frame that cannot be decoded, is told in a toast each time it is found (which frame, and how many frames play), and it is listed in the error list (Ctrl+E). Before, only the log had it
- **Changing the file name encoding** while the next folder is being found (a slow network folder) no longer jumps to the first page of the archive; Next Page at the last page finds the folder again, and the reading mode no longer stays loading
- **Linux**: renaming that changes only the case works on FAT and exFAT drives and WSL's `/mnt/c`, and can be undone; it said that the name was taken. Show in File Manager no longer stops the window while the file manager starts, nor opens the folder as well, and no longer needs the dbus-send program. Without the converters for file names in archives (Fedora without glibc-gconv-extra), the log and About Tsuzuku say which encodings are missing. Image Information keeps what it shows when X11 minimizes it with the main window
- **Crash reports** (Windows): a portable copy in a very deep folder no longer ends at once when it starts. Crash dumps are written in folders past 260 characters even when Windows' long paths are turned off

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.0.4-windows-x64-setup.exe` (the installer), `Tsuzuku-1.0.4-windows-x64-portable.zip` (the portable version). Installed over an earlier 1.0, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.0.4-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway)
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **程式已在執行時再開啟**：已在執行的 Tsuzuku 約 10 秒沒有回應時，新開啟的說明後結束。原本 3 秒後開出第二個視窗，兩個視窗的設定、閱讀歷史與書籤互相蓋掉
- **安全性**：特製的動畫可能讓 Tsuzuku 忙很久。外部程式（設定）不再接受批次檔（.bat、.cmd）：請選擇程式本身
- **外部程式**：可以選擇程式的捷徑（.lnk）。原本對話框不列出捷徑，打進去的也不能執行
- **有壓縮檔的資料夾**（Windows）：剛讀過其中的壓縮檔（縮圖的封面）之後，資料夾可以立刻改名、移動或刪除。原本 10～15 秒內 Windows 會拒絕（「存取被拒」）
- **壓縮檔**：`git archive` 做的 TAR（GitHub 下載的原始碼也是）在全域的檔頭之後的名稱讀取正確：原本 Windows 上非 ASCII 的名稱是亂碼，Linux 上 Shift-JIS 的名稱被略過；也可以選檔名的編碼。離開縮圖模式的資料夾時，為封面列出的大型壓縮檔會停止，不再讓慢的磁碟上的下一個資料夾等它。壓縮檔中兩個同名、名稱有「%1」的項目，第二個加上編號之後仍是圖片。縮圖的封面還在做的時候開啟 solid 的 RAR 5 或壓縮過的 TAR，不再排在封面後面，也不再解壓縮兩次
- **排序**：不論原本的順序，排出的順序都相同。以 ②、²、½ 開頭的名稱整批排在所有數字之前或之後，不再夾在數字之間；Windows 上以「-」或「'」開頭、後面是文字的名稱（例如「-omake.jpg」）排在數字的頁之後。資料夾的封面（第一張圖）可能因此改變
- **圖片**：超過像素上限一半的 32 位元浮點數 TIFF 可以開啟，原本回報損毀。調高像素上限之後，原本「太大」的縮圖不必按 F5 就會做出來
- **雙頁**：「動畫單獨顯示」時，標示為動畫但只有一格的 WebP、JPEG XL 照讀到的配對，離開快取之後也是。暫時讀不到尺寸的頁（網路磁碟斷一下）下次再讀，不再整個執行期間都當成直的頁
- **動畫與複製**：複製圖片或播放動畫時讀取出錯，不再一直顯示「正在複製」或緩衝中。「依序播放」時，不能播放的動畫（只有一格或損毀）不再讓另一個也停住
- **損毀的動畫**：開不了，或有一格解不出來的動畫，每次發現時以 toast 說明（第幾格、播放幾格），也列入錯誤清單（Ctrl+E）。原本只寫進記錄檔
- **換檔名的編碼**：在找下一個資料夾的途中（很慢的網路資料夾）換編碼，不再跳到壓縮檔的第一頁；之後在最後一頁按下一頁會再找資料夾，閱讀模式也不再一直是讀取中
- **Linux**：在 FAT、exFAT 的隨身碟與 WSL 的 `/mnt/c` 上只改大小寫的改名可以完成，也可以復原；原本說名稱已被使用。「在檔案管理程式中顯示」不再在檔案管理程式啟動時讓視窗停住，也不再另外開啟資料夾，也不再需要 dbus-send 這個程式。缺少壓縮檔中檔名的轉換表時（沒有 glibc-gconv-extra 的 Fedora），記錄檔與「關於 Tsuzuku」說明缺少哪些編碼。X11 上圖片資訊跟著主視窗最小化之後，顯示的內容保留
- **當機報告**（Windows）：可攜版放在很深的資料夾時，不再一啟動就結束。Windows 沒有開啟長路徑時，260 個字元以上的資料夾也寫得出當機傾印

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.0.4-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.0.4-windows-x64-portable.zip`（可攜版）。安裝在之前的 1.0 上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.0.4-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

## 1.0.3

Fixes for 1.0.2. / 1.0.2 的修正。

### English

- **Preview mode, two pages side by side**: when the other page of the pair shown is deleted or replaced, the page now in its place is shown. Before, the deleted picture stayed, and the context menu's file operations over it were on the other page
- **Touchpad**: one swipe turns one page; swipe again after a short pause for the next. Before, a long swipe could turn several pages. A mouse wheel still turns a page for each notch. What is left of a notch no longer carries over to the next swipe, the other direction, or between zooming and turning
- **Preview mode**: a click on the page that closes the context menu no longer turns the page (Windows). Closing the settings, or C and W, in the single page no longer loads the page again (its zoom and rotation kept) after the folder was sorted again. Pages much wider than high shown small are no longer read again and again after the interpolation changes. When the reading direction changes, the error of a page that could not be read moves with its page
- **Reading mode**: after the page shown is deleted, the location bar, the reading history and Image Information show the page now in its place. The page in the status bar (the one Delete deletes) is a page in view: after End and then wider pages, or a click while the view glides to a page, it was the page gone to. A page that could not be read for the moment is shown at its size once read; a page for another width arriving late no longer replaces the sharp one; parts of an enlarged page are no longer drawn from another page after the pages are listed again. At the end of a long strip, "pause, then scroll again" no longer repeats while the sizes of the pages are still being read; an image opened while the next folder is being found is the one shown
- **Keys**: Ctrl and the keypad's + zoom in (larger thumbnails in the thumbnail mode), as Ctrl+= does. In the settings' shortcut field, a modifier alone (Shift switches the Zhuyin input method's language) or leaving with Alt+Tab no longer removes the shortcut; Clear does that. A shortcut of two keys imported stays when its field is left. Shortcuts imported or edited by hand no longer leave an action without a key when one of them goes back to its default
- **Main window and thumbnails**: a click on the page number while the zoom is being typed starts going to a page as it should. A sort order chosen is saved at once. A name being typed when renaming is no longer replaced as the item's thumbnail appears or the clipboard changes. A new folder made just before leaving its folder no longer starts renaming an item of the folder gone to
- **Dragging**: a dialog that appears during a drag (a file operation's progress or error) ends the drag. Before, a click after the dialog closed could drop there, moving the dragged files into the folder clicked
- **Bookmarks**: in the bookmark manager, a folder dragged from the bookmarks bar over itself or a folder in it shows that it cannot go there. A bookmark dropped back where it was no longer saves and redraws the bar
- **Settings**: Esc in a field with a number or program typed and not yet entered (neither Enter nor leaving the field) drops what was typed and leaves the field, without closing the settings; Esc again closes them. The window's × drops it too, and Close applies it. Before, Esc and × applied it. The notes that name keys (the reading mode's width, the debug overlay) say the keys as they are now. A slider dragged and let go where it was shows the value set

**Downloads**:

- Windows 10 (1809 or later) and 11, 64-bit: `Tsuzuku-1.0.3-windows-x64-setup.exe` (the installer), `Tsuzuku-1.0.3-windows-x64-portable.zip` (the portable version). Installed over an earlier 1.0, it keeps your settings, bookmarks and reading history
- Linux with glibc 2.35 or later (Ubuntu 22.04, Debian 12 and later): `Tsuzuku-1.0.3-x86_64.AppImage`
- `SHA256SUMS.txt` has the SHA-256 of each file. The `-symbols` files are for analyzing crashes; they are not needed to run Tsuzuku

How to install and use it: the [User Guide](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.md).

**Known limitations**:

- The packages are not code-signed: Windows may say "Windows protected your PC" (More info, then Run anyway)
- Not supported: HEIC and HEIF pictures, archives with a password, split RAR archives; macOS

### 正體中文

- **預覽模式的雙頁**：顯示中的兩頁的另一頁被刪除或換掉時，顯示補上來的頁。原本被刪除的圖留在畫面上，在它上面按右鍵，檔案操作的對象是另一頁
- **觸控板**：一次滑動翻一頁，停一下再滑動翻下一頁。原本長的滑動可能連翻好幾頁。滑鼠滾輪照舊一格一頁。不到一格的部分不再留到下一次滑動、反方向，或在縮放與翻頁之間沿用
- **預覽模式**：在頁面上點一下關閉右鍵選單時不再翻頁（Windows）。單頁時重新排序之後，關閉設定或按 C、W 不再重新載入這一頁（縮放與旋轉不變）。寬高比很大的頁縮小顯示時，換內插演算法後不再一直重新讀取。切換閱讀方向時，讀取失敗的那一頁的說明跟著那一頁
- **閱讀模式**：刪除顯示中的頁之後，位置欄、閱讀歷史與「圖片資訊」是補上來的那一頁。狀態列的頁（Delete 刪除的頁）是畫面中的頁：原本按 End 之後再放大，或跳頁的滑行中點一下，仍是跳到的那一頁。暫時讀不到的頁之後讀到時照它的尺寸顯示；為另一個寬度讀取、晚到的頁不再蓋掉清楚的頁；重新列出之後，放大的頁不再畫到別頁的一段。長條漫畫的結尾，頁的尺寸還在讀取時不再一直提示「停一下再捲動」；找下一個資料夾的途中開啟的圖片就是顯示的那一張
- **按鍵**：Ctrl＋數字鍵盤的「+」與 Ctrl+= 一樣放大（縮圖模式中是縮圖變大）。設定的快速鍵欄只按一下修飾鍵（注音以 Shift 切換中英）或以 Alt+Tab 離開時，不再清掉快速鍵；移除用「清除」。匯入的兩段按鍵在欄位中點進去再離開也會保留。匯入或手改的快速鍵中有一個改回預設時，不再讓別的動作沒有按鍵
- **主視窗與縮圖**：輸入縮放比例時點頁碼，照常開始跳頁。選了排序方式立即存檔。改名時打的字不再因為縮圖出現或剪貼簿改變而被換回。新增資料夾之後立刻離開那個資料夾，不再對去到的資料夾中的項目開始改名
- **拖曳**：拖曳中跳出對話框（檔案操作的進度或錯誤）時結束拖曳。原本對話框關閉後的一下點擊可能被當成放下，把拖曳的檔案移進點到的資料夾
- **書籤**：書籤管理員中，從書籤列拖來的資料夾經過它自己或它裡面的資料夾時就顯示不能放。書籤放回原處時不再存檔、重畫書籤列
- **設定**：打了還沒套用的數字或外部程式（沒按 Enter、沒離開欄位）時按 Esc，丟掉打的值並離開欄位，不關閉設定，再按一次 Esc 才關閉；按視窗的 × 也丟掉，按「關閉」套用。原本 Esc 與 × 都會套用。說明中提到的按鍵（閱讀模式的寬度、除錯覆蓋層）照目前的快速鍵。滑桿拉走再拉回原處放開時，顯示設定的值

**下載**：

- Windows 10（1809 以上）與 11，64 位元：`Tsuzuku-1.0.3-windows-x64-setup.exe`（安裝檔）、`Tsuzuku-1.0.3-windows-x64-portable.zip`（可攜版）。安裝在之前的 1.0 上，設定、書籤與閱讀歷史都會保留
- glibc 2.35 以上的 Linux（Ubuntu 22.04、Debian 12 以上）：`Tsuzuku-1.0.3-x86_64.AppImage`
- `SHA256SUMS.txt` 是每個檔案的 SHA-256。`-symbols` 的檔案用於分析當機，執行 Tsuzuku 不需要

安裝與使用的方式見[使用手冊](https://github.com/terry0174/tsuzuku/blob/main/docs/USER_GUIDE.zh-TW.md)。

**已知的限制**：

- 沒有程式碼簽章：Windows 可能顯示「Windows 已保護您的電腦」（按「其他資訊」，再按「仍要執行」）
- 不支援：HEIC 與 HEIF 圖片、有密碼的壓縮檔、分割的 RAR 壓縮檔；macOS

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
