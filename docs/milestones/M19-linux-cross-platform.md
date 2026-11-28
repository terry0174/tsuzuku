# M19 Linux 與跨平台

- 狀態：完成（2026-11-29 通過，第一次交付之後）
- 分支：`m19-cross-platform-quality`
- 對應的工作項目：project_plan.md 的 6.1（測試與最佳化）的 2（Linux 的實際執行測試）、6（修正錯誤）；待處理清單 M12-R6、M18.5-R1；第五階段的重新規劃（CI 先只以 `v0.5.0` 補跑）。6.1 的 1、3、4（覆蓋率、記憶體洩漏、效能）與 M16.6-R1、M18.5-R2 在 M19.5

## 目標

第六階段的第一個節點：Linux 能實際執行，各平台的建置與測試恢復通過，系統記憶體不足時不當機。

原本的 M19「跨平台測試與品質」範圍大，規劃時拆成兩個節點（待確認問題 1，負責人選 A）：這個節點做 Linux 與跨平台；測試覆蓋率（>80%）、記憶體洩漏檢測、與 MangaMeeyaCE、Honeyview 的效能對照在 M19.5「品質」。

## 現況（2026-11-28）

- **其他平台**：GitHub CI 從 11-21（M12 交付）起額度用完，之後都沒有執行。M12～M18.5 的修改（動畫、雙頁、閱讀模式、設定介面、RAR／7z／TAR、書籤、拖曳、記憶體）都還沒有在 Linux、macOS 上編譯與測試過，只以 clang-cl 檢查。有平台分支的檔案約 37 個（含測試與工具），主要是：檔案操作（資源回收筒與復原、複製與移動）、剪貼簿中的檔案、只開一個視窗、當機處理（傾印檔只有 Windows）、壓縮檔的檔名、電腦的記憶體量、量測工具
- **這台電腦**：Windows 10 22H2、16 GB、6 核 12 執行緒、虛擬化已開啟，C 槽約 650 GB 可用。WSL 已安裝（WSL 3.0.5、WSLg 1.0.79：Linux 程式的視窗可以顯示在 Windows 的桌面），但還沒有 Linux 發行版。BUILD.md 已有 Ubuntu 24.04 的建置步驟
- **覆蓋率**：沒有量過
- **記憶體洩漏**：沒有檢測過。CI 的模糊測試在 Linux 以 AddressSanitizer 執行，只涵蓋解碼器與壓縮檔的串接程式
- **效能**：成功指標中量過的都達標：翻頁 <100 毫秒（M8：快取約 4 毫秒、讀取約 26 毫秒）、記憶體的預算（M18.5）、1,000 張圖片的縮圖 1 秒內出現（M5）。與 MangaMeeyaCE、Honeyview 的對照沒有做（M8 改為選擇做）
- **待處理清單**：M12-R6（測試的閘門）、M16.6-R1（畫系統圖示的格子慢）、M18.5-R1（系統記憶體不足時縮小快取）、M18.5-R2（書籤的匯入選到資料夾時的訊息）；M18.5-R3（切換資料夾時頁面快取的釋放）日常試用後評估

## 範圍

**M19 Linux 與跨平台**（這個節點）：

- 包含：
  - Linux 的開發環境：WSL2 的 Ubuntu 24.04（同 CI 的 Linux），AI 在其中建置並執行全部測試（待確認問題 2）
  - M12 以後的程式在 Linux 上的建置錯誤與測試失敗
  - 測試的閘門（M12-R6）：各平台的測試穩定
  - 系統記憶體不足時縮小快取（M18.5-R1）：Windows 與 Linux（macOS 只要能編譯）
  - Linux 的實際執行測試：負責人以 WSLg 開啟 Linux 版，照驗收清單操作與平台有關的部分
  - CI 的補跑：12 月額度重置後以 `v0.5.0` 執行；macOS、Linux 的問題在這個節點修正
- 不包含：
  - 覆蓋率、記憶體洩漏、效能的對照與瓶頸、M16.6-R1、M18.5-R2、M18.5-R3 的量測：M19.5
  - macOS 的實機測試：不保證支援，只維持 CI 的建置與測試通過
  - Linux 的打包（AppImage 等）：M20

**M19.5 品質**（M19 之後，開始前再細分）：測試覆蓋率 >80%（先量基準，再補測試）；記憶體洩漏檢測（Linux 的 AddressSanitizer／LeakSanitizer，用 M19 的環境；長時間操作後記憶體回到原本的量）；效能瓶頸與 MangaMeeyaCE、Honeyview 的對照（方式在規劃時討論：兩者只能在你的桌面執行）；M16.6-R1、M18.5-R2；M18.5-R3 的實測。

## 設計重點

### Linux 的環境：WSL2（待確認問題 2，負責人選 A）

- **發行版**：Ubuntu 24.04，與 CI 的 Linux 相同。安裝時不開視窗（`wsl --install --no-launch`，或以 `wsl --import` 匯入 Ubuntu 官方的 WSL 映像檔），再以 root 建立一般使用者並設為預設
- **工具與相依套件**：照 BUILD.md 的 Linux 一節；Qt 6.12.0 以 aqtinstall 安裝，版本與模組同 CI
- **原始碼**：放在 Linux 的檔案系統（`~/tsuzuku`），以 git 從 Windows 的 repo 同步；在 `/mnt/c` 上建置很慢
- **AI 的建置與測試**：在 WSL 中建置，以 offscreen 執行全部測試；要看畫面時以 Xvfb（虛擬的 X 伺服器）截圖，不在你的桌面開視窗。之後 GitHub 的額度用完時，交付前也在這裡跑 Linux 的建置與測試（寫進 CLAUDE.md）
- **你的實際執行**：WSLg 讓 Linux 程式的視窗像一般的視窗出現在桌面，以 PowerShell 的一行指令開啟
- **限制**：WSLg 不是完整的桌面。沒有檔案管理員（無法從檔案管理員拖曳檔案進來、看資源回收筒的畫面），輸入法要另外安裝與設定（fcitx5），縮放跟著 Windows。這些以自動測試與指令確認（例如資源回收筒的資料夾），需要時另用 Hyper-V 的虛擬機
- **空間與時間**：約 5 GB（發行版、Qt、vcpkg 的套件與建置；規劃時估計 15 GB）；第一次編譯相依套件約 15 分鐘

### Linux 的實際執行測試：與平台有關的部分

依程式中的平台分支，挑出要在 Linux 上實際操作的：

- **檔案**：刪除到資源回收筒與復原（freedesktop.org 的 Trash）、大小寫不同的同名檔案（Linux 區分大小寫）、以 `.` 開頭的隱藏檔、符號連結、沒有權限的資料夾
- **剪貼簿**：Tsuzuku 中複製、剪下、貼上檔案（Linux 以 `text/uri-list` 與 `x-special/gnome-copied-files`）
- **只開一個視窗**：已經開著時再開啟，路徑交給原本的視窗
- **位置**：設定、記錄檔、閱讀歷史與書籤（`~/.config`、`~/.local/share`）；可攜版（`portable.ini`）
- **檔名**：壓縮檔內的 Shift-JIS、Big5；Linux 的路徑是位元組，不是 UTF-8 的檔名
- **字型與外觀**：中文、日文字型（`fonts-noto-cjk`）、字體大小、深色模式
- **記憶體**：設定畫面的電腦記憶體量、量測工具（Linux 以 RssAnon＋VmSwap 代替認可大小，M18.5）
- **當機**：Linux 不寫傾印檔（M10 的設計，交給系統）；確認 `--crash` 時程式結束、不會停住

其餘功能（翻頁、壓縮檔、動畫、雙頁、閱讀模式、書籤、拖曳）以全部的自動測試與驗收清單中幾項代表性的操作確認。

### 系統記憶體不足時（M18.5-R1）

M18.5 的實測：快取不讓出空間，之後的頁、縮圖「記憶體不足」；快取設得比可用的記憶體大時仍可能當掉。照 M18.5-R1 的安排：

- **剩下多少**（程式還能要的量）：
  - Windows：系統剩餘的認可量（`GlobalMemoryStatusEx`）與 Job Object 的上限減去程式的認可量（`QueryInformationJobObject`、`GetProcessMemoryInfo`）取小的；另外接收系統的記憶體不足通知（`CreateMemoryResourceNotification`：看的是可用的實體記憶體）
  - Linux：`/proc/meminfo` 的 MemAvailable 與 cgroup v2 的 `memory.max` 減 `memory.current`（WSL、容器）取小的。Linux 預設通常不會配置失敗，而是由系統結束用很多記憶體的程式（OOM killer），所以要更早讓出
  - macOS：只要能編譯
- **讓出**：
  1. 剩下的少於 512 MB（待確認問題 3，負責人選 A），或收到系統的通知：頁面、縮圖、solid 壓縮檔的快取釋放保留的頁以外的項目（顯示中、預先載入的頁照樣保留），直到門檻以上或沒有可以釋放的
  2. 快取長大之前：剩下的不夠就先丟掉最舊的（只求不當機的做法）
  3. 載入時配置失敗：三個快取讓出一部分後重試一次，仍失敗才說明「記憶體不足」
- **查的頻率**：快取放進新的項目時，以及每隔一段時間（例如 1 秒）；查一次的成本是讀幾個系統的數字
- **測試**：以假的「剩下多少」測試三個快取的反應，不依賴本機的記憶體；再以量測工具實測：Windows 的 Job Object（`--limit-mb`），Linux 的 cgroup（例如 `systemd-run --user -p MemoryMax=…`），重跑 M18.5 會當掉的情境（整段操作限制 300 MB、縮圖快取 4096 MB 限制 512 MB）

### 測試的閘門（M12-R6）

照 M12 修正 `test_AnimationPlayer` 的 `DecodeGate` 的方式（閘門的狀態與工作共用，閘門結束後被擋住的工作不會用到已經釋放的記憶體），修改 `test_PreviewPanel`、`test_ThumbnailService` 的 `DecodeGate`、`test_PageLoader` 的 `LaneGate` 與 `test_TaskScheduler` 的 `Gate`。修改後在 Windows 與 Linux 各重複執行多次。

### CI 的補跑

- 12 月額度重置後以 `gh workflow run ci.yml --ref v0.5.0` 執行一次（第五階段的重新規劃）。在那之前先在 WSL 修好 Linux 的問題，補跑時主要看 macOS
- 修正後在節點分支再執行一次（交付前）
- macOS 只修建置錯誤與測試失敗；沒有實機查不出原因時，停下來與你討論，不略過測試

### 平台差異的調查（2026-11-28，負責人要求）

M19-01、M19-03 之後，找還有哪些地方可能有類似的平台問題，以及 macOS 上的情形。方法：在程式中找依賴視窗系統的用法（抓住滑鼠、視窗的位置與前後、最小化、提示、剪貼簿、找滑鼠下的視窗等），再對照 Qt 6.12 的原始碼（Wayland 外掛在 qtbase 的 `src/plugins/platforms/wayland`，macOS 在 `src/plugins/platforms/cocoa`）與 Wayland 的協定。Qt 原始碼由一個代理查找、附行號，其中影響實作的兩點（平台的預設選擇、Wayland 上主視窗的位置）抽查屬實。macOS 沒有實機，都是從原始碼推論。

**Linux（Wayland）**

| 編號 | 現象 | 原因 | 影響 | 建議 |
|------|------|------|------|------|
| P1 | 拖曳圖卡住、拖曳找錯視窗 | 程式不能移動自己的視窗，也不知道視窗在哪裡 | — | 已處理（決定 16、18） |
| P2 | 再開一次（只開一個視窗）時，原本的視窗可能不會跳到前面 | 帶到前面要有桌面發的「啟動權杖」；程式在背景時 Qt 用的是舊的輸入序號，桌面可以拒絕（GNOME 改為通知「已就緒」）；`raise()` 沒有作用（`qwaylandxdgshell.cpp`） | 路徑照常切換（驗收清單第 7 項），只是視窗留在後面 | 第二個程式把啟動它的程式給的權杖（`XDG_ACTIVATION_TOKEN`）傳給第一個，第一個帶到前面之前設定；Qt 沒有公開的 API，以環境變數交給 Qt。從終端機執行時通常沒有權杖 |
| P3 | 最小化時動畫繼續播放、解碼 | Wayland 不告訴程式視窗最小化了，`isMinimized()` 永遠是否（協定沒有這個狀態）；桌面暫停視窗（suspended）或停止畫面更新時，Qt 把視窗標為「沒有顯示」（`isExposed()`） | 最小化時仍用 CPU（預覽、閱讀模式的動畫） | 動畫在「最小化或沒有顯示」時暫停；macOS 被完全遮住時也會標為沒有顯示 |
| P4 | 視窗的位置不會還原（大小會） | 視窗的位置由桌面決定 | 每次開啟的位置由桌面決定 | 無法處理，記為已知的差異 |
| P5 | 把書籤拖到書籤管理員的視窗沒有反應 | 放開滑鼠之前，事件只交給按下的視窗（決定 18） | M18 的功能在 Wayland 上不能用（書籤管理員中的拖曳、從書籤管理員拖到書籤列照常） | 記為已知的差異；要支援時改用系統的拖曳，工作量大 |
| P6 | 已顯示的提示移到新位置時可能停在原處 | 移動彈出的小視窗要桌面支援 xdg-shell 第 3 版的 reposition；不支援時停在第一次的位置 | 設定的「記憶體」圖表在不同的色塊間移動時（WSLg 支援的版本未知） | 驗收時順便看 |
| P7 | 「剪下」的標記在別的程式複製後，要回到 Tsuzuku 才更新 | 程式只在取得焦點時收到剪貼簿的內容 | 輕微，回到程式即更新 | 不處理 |
| P8 | 工作列、Dock 的圖示與名稱 | Wayland 以 app_id 對應 .desktop 檔，不用程式設定的視窗圖示；app_id 目前是執行檔名稱 `tsuzuku` | 沒有 .desktop 檔時是一般的圖示 | M20 打包時安裝 .desktop 檔與圖示，名稱一致；外框的外掛（決定 17）一起打包 |
| P9 | GNOME 樣式的外框是淺色 | 淺色、深色照桌面的設定，不看程式的外觀（決定 17） | WSL 一律淺色 | 不處理 |

另外：Wayland 上 `QCursor::setPos()` 要桌面支援 pointer-warp，程式沒有用到；X11 上視窗的半透明要有合成器，決定 16 之後不再用到。

**macOS（不保證支援；只是推論）**

| 編號 | 現象 | 原因 | 影響 | 建議 |
|------|------|------|------|------|
| Q1 | 選單列的「書籤」選單中不能拖曳、沒有右鍵選單、沒有插入的橫線 | macOS 的選單列在螢幕上方，是系統畫的選單，Qt 的事件不經過（`qmenubar.cpp`、`qcocoamenu.mm`） | 點選開啟照常；書籤列的資料夾選單、右鍵選單是 Qt 畫的，照常 | 記為已知的差異 |
| Q2 | 從 Finder 以 Tsuzuku 開啟資料夾、拖到 Dock 的圖示，不會開啟那個位置 | macOS 以 `QFileOpenEvent` 傳路徑，不在命令列（`qcocoaapplicationdelegate.mm`）；程式沒有處理，也要在 Info.plist 宣告檔案類型 | macOS 上從 Finder 開啟 | 要支援 macOS 時處理 |
| Q3 | 觸控板的慣性捲動 | 手指離開後還有一段捲動事件（`ScrollMomentum`）；滑鼠的滾輪也帶像素量（`qnsview_mouse.mm`） | 閱讀模式到最後一頁再捲動要先停一下，不會誤觸；M19-04 的判斷看捲動的階段，滑鼠照段數。預覽模式以滾輪翻頁時，一次滑動加上慣性可能翻好幾頁 | 要支援 macOS 時再看 |
| Q4 | 按鍵 | Command 對應 Qt 的 Ctrl（快速鍵 Ctrl+D 變成 ⌘D，Ctrl+點選多選變成 ⌘+點選），實體的 Control+點選是右鍵 | 符合 macOS 的習慣 | 不處理 |
| Q5 | 「設定」「關於」移到應用程式選單 | 系統依選單的文字移動（載入 Qt 的中文翻譯時「設定」「關於」開頭的也算）；「結束」不在其中，會與系統的「結束」重複 | 輕微 | 要支援 macOS 時指定選單的角色 |
| Q6 | 剩下多少記憶體 | 程式沒有實作 macOS 的查詢（M19 的設計） | 只有配置失敗時讓出後重試 | 已知 |

macOS 上最小化（`isMinimized()`）、視窗的位置、拖曳（決定 16 之後與其他平台相同）都正常。

## 工作項目

- [x] 1. **Linux 的環境**：WSL2 安裝 Ubuntu 24.04（不開視窗）、工具、Qt 與 vcpkg；在 WSL 建置並執行全部測試；BUILD.md 加上 WSL 的做法，CLAUDE.md 加上在 WSL 建置與測試的指令（要加的測試：無；全部測試在 Linux 的結果記在工作紀錄）
- [x] 2. **Linux 的建置與測試**：修正 M12 以後的程式在 Linux 上的建置錯誤、警告與測試失敗（要加的測試：程式的錯誤先寫能在 Linux 重現的測試；測試依賴平台差異的，照 CLAUDE.md 的規則修改測試，交付時說明）
- [x] 3. **測試的閘門**（M12-R6）：四個測試的閘門（要加的測試：修改的是測試本身；在 Windows、Linux 各重複執行確認穩定）
- [x] 4. **剩下多少記憶體**：Windows（認可量、Job Object、系統的通知）、Linux（MemAvailable、cgroup v2）（要加的測試：解析 `/proc/meminfo` 與 cgroup 的檔案；查到的值在合理的範圍）
- [x] 5. **快取在記憶體不足時讓出**：低於門檻或收到通知時釋放保留的頁以外的項目；快取長大之前檢查；配置失敗時讓出後重試一次（要加的測試：以假的「剩下多少」測試三個快取；配置失敗的重試）
- [x] 6. **記憶體不足的實測**：量測工具以 Job Object（Windows）與 cgroup（Linux）限制記憶體，重跑 M18.5 的情境（要加的測試：視量測工具的修改而定）
- [x] 7. **Linux 的實際執行測試**：AI 先以自動測試與 Xvfb 的截圖確認驗收清單的 Linux 部分，再交給你以 WSLg 操作；發現的問題修正（要加的測試：修正錯誤時先寫重現的測試）
- [x] 8. **CI 的補跑**：12 月額度重置後以 `v0.5.0` 執行，修正 macOS、Linux 的問題；交付前在節點分支再執行一次
- [x] 9. **文件**：project_plan（6.1、記憶體不足時、Linux 的測試方式）、BUILD.md、roadmap；驗收清單

## 驗收清單

命令以 PowerShell 的寫法。第 1–10 項是 Linux 版（WSL 中的 Debug 建置，AI 已建置好），以 WSLg 開啟：視窗像一般的視窗出現在桌面，標題列是 GNOME 的樣式（淺色：WSL 沒有桌面的深色設定）；關閉視窗就結束。測試資料在 Linux 的檔案系統（`~/tsuzuku-test`，AI 從測試資料複製的一部分，加上 `case`）。

注意：
- 只操作 `~/tsuzuku-test` 中的檔案：在 Linux 版中刪除 `/mnt/c` 下的檔案，會在 C 槽的最上層建立 Linux 的資源回收筒（`.Trash-1000`）
- WSL 中沒有輸入法，打不了中文；從 Windows 的檔案總管拖進來也不支援（WSLg 的限制）
- Linux 版的設定、閱讀歷史與書籤在 Linux 中（`~/.config`、`~/.local/share`），與 Windows 版的分開

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | `wsl -d Ubuntu-24.04 -- ~/tsuzuku/build/dev/src/tsuzuku ~/tsuzuku-test/volumes/第01卷` | Linux 版的視窗出現，中文正常顯示；以預覽模式顯示第一張，翻頁正常 | 通過（2026-11-29） |
| 2 | Esc 回到縮圖模式；開啟 `double-page`，按 D；按 3 到閱讀模式捲動 | 縮圖、雙頁、閱讀模式與 Windows 版相同 | 通過（2026-11-29） |
| 3 | 開啟 `archives` 的 `日文（Shift-JIS）.zip`，按 1 看檔名；`archives-m17` 的 `RAR5.cbr`、`7z solid.cb7`、`TAR gzip.cbt` 翻到最後 | 檔名正確，每一頁正常顯示 | 通過（2026-11-29） |
| 4 | 開啟 `animation` 中的 `01 counter.gif` | 照常播放 | 通過（2026-11-29） |
| 5 | 在 `delete` 中刪除一張圖片（Delete），再按 Ctrl+Z | 移到資源回收筒，復原後回來 | 通過（2026-11-29） |
| 6 | 在 `images` 選兩張圖片按 Ctrl+C，到 `covers` 中的一個資料夾按 Ctrl+V | 複製過去 | 通過（2026-11-29） |
| 7 | 程式開著時，在 PowerShell 再執行一次第 1 項的指令，把 `第01卷` 換成 `第02卷` | 不會開第二個視窗，原本的視窗切換到第02卷 | 通過（2026-11-29） |
| 8 | 在閱讀模式按 Ctrl+D 加入書籤，從書籤列開啟；縮圖模式把 `volumes` 中的一卷拖到另一卷上，再按 Ctrl+Z | 與 Windows 版相同 | 通過（2026-11-29） |
| 9 | 設定：「通用」的字體大小改為 24 點、外觀改為淺色再改回；看「記憶體」的電腦記憶體 | 版面正常；記憶體是 WSL 的量（約 8 GB） | 通過（2026-11-29） |
| 10 | 開啟 `case`（同一資料夾中有 `a.jpg` 與 `A.jpg`） | 兩張都列出（第 1 / 2 頁），各自顯示 | 通過（2026-11-29） |
| 11 | Windows：`build\dev-release\tsuzuku-memory-check.exe session "$env:TEMP\tsuzuku-test" --limit-mb 300`；`build\dev-release\tsuzuku-memory-check.exe thumbs "$env:TEMP\tsuzuku-test\10000-images" --thumbnail-mb 4096 --limit-mb 512`（M18.5 時會當掉的兩個情境，各約 1 分鐘） | 不會當掉，最後一行是 `within the budget` | 通過（2026-11-29） |
| 12 | Linux（WSL）以 cgroup 限制記憶體、不准用 swap：`wsl -d Ubuntu-24.04 --cd "$env:TEMP\tsuzuku-test" -- sudo systemd-run --quiet --scope -p MemoryMax=300M -p MemorySwapMax=0 sudo -u tsuzuku env QT_QPA_PLATFORM=offscreen /home/tsuzuku/tsuzuku/build/dev-release/tools/memory-check/tsuzuku-memory-check session .` | 不會被系統結束；最後一行是 `within the budget` | 通過（2026-11-29） |
| 13 | Windows 版與 Linux 版：縮圖模式按住一卷拖曳，在縮圖上移動；移到書籤列，停在書籤的資料夾上等選單展開，移進選單；再移回縮圖；按 Esc | 拖曳圖在滑鼠下、半透明，跟著移動；在書籤列與選單上不顯示（以插入的橫線、反白表示位置），回到縮圖再出現；Esc 後沒有移動（M19-03） | 通過（2026-11-28） |
| 14 | Windows 版與 Linux 版：開啟 `animation` 中的 `01 counter.gif`，播放中最小化，等 5 秒再還原 | 數字從最小化時繼續，沒有在最小化時往前跑（決定 20）。Linux（WSLg）上要看桌面是否在最小化時停止畫面更新，不停止時照常往前跑，記下結果即可 | 通過（2026-11-29） |

## 待確認問題

負責人（2026-11-28）：1–3 都選 A（建議），同意在 WSL 安裝 Ubuntu 24.04。

1. **拆成兩個節點**：
   - A. M19「Linux 與跨平台」＋ M19.5「品質」（覆蓋率、記憶體洩漏、效能）（**建議**：Linux 的環境是記憶體洩漏檢測（LeakSanitizer）與 Linux 覆蓋率的前提；CI 的補跑也在 M19 的期間；每次驗收的範圍比較小）
   - B. 一個節點
2. **Linux 的測試方式**：
   - A. WSL2 的 Ubuntu 24.04（**建議**：WSL 與 WSLg 已經裝好，只要安裝發行版；AI 能自己建置與測試，也是之後本機的 Linux CI）。需要你同意在 WSL 安裝 Ubuntu 24.04（估計約 15 GB）
   - B. Hyper-V 的虛擬機（Ubuntu Desktop）：完整的桌面（檔案管理員、資源回收筒、輸入法、從檔案管理員拖曳），但要你下載、安裝與設定，AI 只能透過指令操作
   - C. 兩個都用：先用 A，WSLg 確認不了的桌面整合之後再用 B
3. **記憶體不足的門檻**（M18.5-R1）：
   - A. 剩下的少於 512 MB 時讓出（**建議**：預設的三個快取最多約 640 MB，剩 512 MB 時讓出還來得及；Windows 也在系統通知時讓出）
   - B. 依電腦記憶體的比例（例如剩下少於 10%）：16 GB 的電腦是 1.6 GB，讓出得比較早
   - C. 只在系統通知時：Windows 的通知看的是實體記憶體，不是配置會失敗的認可量；Linux 沒有同樣的通知，擋不住當機

4. **Linux 上用 X11 還是 Wayland**（2026-11-28，M19-01、M19-03）：WSLg 中 Qt 以 Wayland 執行（記錄檔中 Wayland 外掛的警告）。Wayland 不讓程式擺放自己的視窗，也只讓彈出式選單抓住滑鼠：我們自己做的拖曳（M18.3，Windows 的系統拖曳會當掉）的拖曳圖是跟著滑鼠移動的小視窗，又抓住滑鼠，所以拖曳圖卡住或不出現（放下照常有效：放手時以游標的位置找目標）。視窗的外框由 Qt 自己畫（Wayland 的做法），沒有 Windows 的細框線
   - A. Linux 上優先用 X11（XWayland），沒有 X11 時才用 Wayland（**建議**）：WSLg 與 GNOME、KDE 等桌面都有 XWayland；拖曳與視窗位置同 Windows，外框由 X11 的視窗管理員畫。缺點：Wayland 的桌面開了非整數的縮放時，X11 的程式可能較模糊；使用者可以自己設 `QT_QPA_PLATFORM=wayland`。直接支援 Wayland 記進待處理清單
   - B. 現在就直接支援 Wayland：拖曳改成 Wayland 也能用的做法（系統的拖曳，或拖曳圖畫在視窗內、蓋不到選單），工作量較大，效果要再試
   - 負責人（2026-11-28）：A（實作時的決定 15）
   - 負責人（2026-11-28，以 WSLg 試過 Wayland 之後）：改為拖曳圖畫在主視窗內，Windows、Linux 一致（決定 16，取代 M18.3-03 的「拖曳圖在選單上面」）；Linux 回到 Wayland，外框用 GNOME 樣式（決定 17）

5. **平台差異的調查結果，哪些在 M19 處理**（2026-11-28，見「平台差異的調查」）：
   - A. M19 處理 Wayland 的 P2（再開一次時把視窗帶到前面）、P3（最小化或沒有顯示時暫停動畫）；P8 記進 M20（打包）；macOS 的記進待處理清單；其他記為已知的差異（**建議**：Linux 是發布的平台，P2、P3 是 Linux 使用者每天會遇到的；各要一兩個測試，工作量小到中）
   - B. M19 都不處理，全部記進待處理清單
   - 負責人（2026-11-28）：A；P5 接受為已知的差異。P8 記進 roadmap 的待處理 M19-R2（M20），macOS 的記為 M19-R3；已知的差異寫進 project_plan 的「顯示」

## 實作時的決定

1. **WSL 的環境**（工作項目 1）：`scripts/wsl-setup.sh`，從 Windows 的 repo 以 root 執行，重跑時只補缺的部分。使用者 `tsuzuku`（不需密碼的 sudo）；套件是 BUILD.md 的 Linux 一節，加上 Qt 的 xcb 外掛執行時需要的函式庫（WSLg、Xvfb 都經過 X11）、Xvfb 與中日文字型（`fonts-noto-cjk`）；Qt 以 aqtinstall 安裝，commit 與模組同 CI；vcpkg 取 `vcpkg.json` 的 builtin-baseline；原始碼 clone 到 `~/tsuzuku`，`origin` 是 Windows 的 repo，以 git 同步；`CMakeUserPresets.json` 用只有 Release 的 triplet（同 CI，相依套件只編一次；Debug 的 Tsuzuku 在 Linux 連結 Release 的相依套件沒有問題），並帶 `VCPKG_ROOT`（`wsl -- cmake …` 不經登入的 shell，讀不到 `~/.profile`）
2. **shell 腳本以 LF checkout**（`.gitattributes` 的 `*.sh text eol=lf`）：Windows 的 checkout 依 `core.autocrlf` 轉成 CRLF，從 WSL 以 bash 執行時 bash 不認得 `\r`
3. **`wsl` 的 `--` 之後的指令會再經過 Linux 的 shell**：引號重組、`$` 被展開。第一次建置時記錄檔的路徑因此變成空的；含變數的指令寫成腳本檔再執行（CLAUDE.md）
4. **Linux 的建置**（工作項目 2）：GCC 13 只有一個錯誤，`-Werror=unused-parameter`：`LibarchiveReader.cpp` 的 `NameBytes()` 的 `utf8` 只在 Windows 用到。其他平台的語系由 QCoreApplication 依環境設定（現在的系統是 UTF-8），不必切換，以 `Q_UNUSED` 標記（`ce1547d`）
5. **書籤列的選單只以左鍵選擇項目**（工作項目 2）：Windows 以外，QMenu 把右鍵的放開也當成點一下（Windows 只有右鍵選單這樣），`test_BookmarkBar` 的 `more_rightClickInItsMenu_opensNoBookmark` 在 Linux 上失敗：書籤被開啟。書籤列填的選單（「更多」、資料夾、「書籤」選單）放開左鍵以外的按鍵時不交給 QMenu，各平台都照 Windows 的行為；右鍵選單的事件由 Qt 另外送，不受影響（`88f40c7`）
6. **修改的既有測試**（工作項目 2）：`test_MainWindow` 的 `doublePage_contextMenuImageInfo_showsThePageClicked` 在 Linux 上平行執行全部測試時失敗，單獨跑 5 次都通過。翻頁後圖片資訊立刻跟著換頁（`PageChanged`），那一組要等兩頁讀好才顯示；負載高時右鍵選單還在上一組上，得到的是那一組的頁。測試改為先等那一組顯示出來（`GetPageAt()` 是 003.png）再開選單（`285d021`）。程式的行為照舊：右鍵選單對的是看得到的頁
7. **測試的閘門**（工作項目 3，M12-R6）：`test_PreviewPanel`、`test_ThumbnailService` 的 `DecodeGate`、`test_PageLoader` 的 `LaneGate`、`test_TaskScheduler` 的 `Gate`，號誌（與 `Gate` 的計數）改放在與工作共用的 `shared_ptr` 中，同 M12 的 `test_AnimationPlayer`；`test_ReadingLoader` 的 `LaneGate`（M14）本來就是這樣寫。競態很少發生，沒有能穩定重現的測試；修改後在 Windows、Linux 各把這四個測試重複執行 10 次都通過（`b53f724`）
8. **剩下多少記憶體**（工作項目 4）：`SystemMemory::Query()`（core）。Windows：系統剩餘的認可量（`ullAvailPageFile`）與程式所在的 Job Object 的限制減去程式的認可量（`PrivateUsage`）取小的；整個 Job 的限制（`JOB_OBJECT_LIMIT_JOB_MEMORY`）也以程式本身的認可量估計：Windows SDK 公開的標頭檔沒有查整個 Job 目前用量的結構，程式也不另外啟動程式。系統的記憶體不足通知（`CreateMemoryResourceNotification`，建立一次一直留著）以查詢的方式讀，不另開執行緒等它。Linux：`/proc/meminfo` 的 MemAvailable，與 `/proc/self/cgroup` 的 cgroup（version 2）和它上層的 `memory.max` 減 `memory.current` 取最小的（限制可能在上層，例如 scope 外面的 slice）；cgroup version 1 不看。macOS 不知道。解析的部分以固定的字串與暫存資料夾中的假 cgroup 測試；Windows 另外把測試程式放進有記憶體限制的 Job Object，確認查到的不超過限制留下的。WSL 中從 `wsl --` 開的程式在 `/non-systemd`，沒有限制（`4c81385`）
9. **快取在記憶體不足時讓出**（工作項目 5）：`MemoryWatch`（core）每秒查一次 `SystemMemory`：剩下的少於 512 MB，或系統發出記憶體不足的通知時「不足」；剩下 768 MB 以上才解除（快取一讓出就解除的話，快取長回來又馬上不足）。狀態改變時通知（`LowChanged`），主視窗把它交給三個快取：頁面快取（閱讀模式共用）只留顯示中與預先載入的頁，丟掉影格，不足的期間不再長大；縮圖服務只留最近一次要求的（畫面中的）縮圖，失敗的佔的空間小、照樣保留，背景檢查做出來的不留；solid 壓縮檔的快取放掉解出的內容（需要時再從壓縮檔讀），不足的期間不保留，索引照樣保留。「快取長大之前檢查」做成：不足的期間快取不長大；兩次查詢之間配置失敗時，立刻視為不足（`ReportOutOfMemory()`，下一項的重試）。不足與解除寫進記錄檔（`tsuzuku.cache`）（`10fb178`）
10. **配置失敗時讓出後重試一次**（工作項目 5）：放在 `ImageLoader::Decode()`：預覽、閱讀模式、縮圖的解碼都經過它，一處涵蓋。解碼回報「記憶體不足」時，呼叫主視窗交給它的 `MemoryWatch::Relief()`，再解一次；仍失敗才回報「記憶體不足」。`Relief()` 在解碼的執行緒上呼叫：把 `ReportOutOfMemory()` 排進主執行緒（三個快取讓出），等它做完才返回，主執行緒忙的時候最多等 2 秒；在主執行緒上直接做。結束程式時排程器先等解碼的執行緒，`MemoryWatch` 那時還在；萬一不在，排進去的呼叫被丟掉，等到 2 秒為止。只看解碼器回報的失敗：深處的程式庫丟出 `std::bad_alloc` 時照舊由工作的例外處理回報（少見），動畫的影格另有自己的處理（M12）。測試：Windows 把測試程式放進有記憶體限制的 Job Object（多 64 MB），解一張解開後 244 MB 的 PNG：讓出時解除限制，第二次成功；不解除時，讓出一次後回報記憶體不足；其他失敗不讓出（各平台）
11. **Linux 的 Release 建置**（工作項目 2，工作項目 6 時發現）：GCC 最佳化時（`dev-release`，CI 的 Linux 是 Release）在 `LibarchiveReader::ReadIndex()` 報 `-Wmaybe-uninitialized`：RAR 的檔頭（`std::optional`）在 `switch` 中第二次用到時被當成可能沒有設定，GCC 對 `std::optional` 的已知誤判。改成一開始就算出是否是 solid 的 RAR 5，兩處都用它；不關掉警告。Debug 不做這項分析，所以工作項目 2 沒有發現。CLAUDE.md：交付前在 WSL 也建置並測試 `dev-release`
12. **記憶體不足的實測**（工作項目 6）：量測工具（Release）重跑 M18.5 會當掉的兩個情境。Windows 以 Job Object（`--limit-mb`）；Linux 以 cgroup（`systemd-run --scope -p MemoryMax=… -p MemorySwapMax=0`：不准用 swap，超過時系統結束程式），測試資料從 `/mnt/c` 讀。第一次量測找到工作項目 5 的兩個漏洞：不足的期間捲走的縮圖沒有丟，縮圖的情境照樣當掉（`e1a8e5d`）；動畫照樣緩衝約 220 MB 的影格，認可大小到 286～291 MB（`0845c4d`）。修正後（單位 MiB）：

    | 情境 | M18.5 | Windows（4 次） | Linux（2 次） |
    |------|-------|-----------------|---------------|
    | 縮圖：快取 4096 MB，限制 512 MB | 當掉 | 都完成；程式的峰值 123–125，認可大小 131–134 | 都完成；程式的峰值 49，私人記憶體 58–61 |
    | 整段操作：限制 300 MB | 4 次中當掉 1 次 | 都完成；程式的峰值 112–122，認可大小約 150 | 都完成；程式的峰值 132–165，私人記憶體 211–238 |

    都沒有記憶體不足的失敗，在預算內；一開始就進入不足（限制比 512 MB 小）。Linux 的私人記憶體（RssAnon＋VmSwap）比 Windows 的認可大小多，是 glibc 放掉的記憶體不一定馬上還給系統
13. **閱讀模式的滾輪**（M19-04）：原本滾輪的事件只要帶像素量，就當成會自己捲的觸控板（macOS），按像素直接捲，不平滑，也不判斷到最後一頁要前往下一個資料夾。Windows 的滾輪沒有像素量；Wayland 的有。改為事件帶捲動的階段（觸控板的手勢，macOS 與 Wayland 都有）或只有像素量時才按像素捲，按像素捲到最後也前往下一個資料夾（同滾輪，等畫面停下來，慣性的不算）；其他的照 Windows 依段數平滑捲動。修改的既有測試：`test_ReadingPanel` 的 `wheel_pixels_scrollAsTheyCome`，觸控板的事件加上捲動的階段（原本沒有階段，現在那是 Wayland 的滾輪）（`f40b1d3`）
14. **對話框的按鈕不帶圖示**（M19-02）：Linux 的佈景讓對話框的標準按鈕（關閉、確定、取消）帶圖示，Windows 的不帶；`InterfaceStyle` 一律不帶，各平台一致。測試的 offscreen 平台不給圖示，測試以會給圖示的底層樣式代替 Linux 的佈景（`4128349`）
15. **Linux 上優先用 X11**（待確認問題 4，負責人選 A；M19-01、M19-03）：建立 `QApplication` 之前（`ChooseQtPlatform()`），使用者沒有設定 `QT_QPA_PLATFORM` 時設為 `xcb;wayland`：先用 X11（Wayland 的桌面上是 XWayland），沒有 X11 時才用 Wayland；使用者自己設定的照舊。其他平台不動。啟動時的環境資訊（記錄檔、「關於」）加上 Qt 的平台（`Platform: xcb`），回報問題時看得出來。確認：WSLg 的環境中（`DISPLAY` 與 `WAYLAND_DISPLAY` 都有）以 `--screenshot` 開啟，記錄檔是 `Platform: xcb`（修改前是 Wayland）。實作時 Linux 的建置發現 `qputenv()` 要 `QByteArrayView` 的完整定義（GCC；MSVC 沒有報錯）。直接支援 Wayland 記進待處理清單 M19-R1
16. **拖曳圖畫在主視窗內**（待確認問題 4，負責人決定；M19-03）：拖曳圖不再是跟著滑鼠移動的小視窗，改為書籤列所在的視窗（主視窗）裡的元件，由程式移動，各平台一致（Wayland 不讓程式移動自己的視窗）。滑鼠在書籤列、書籤選單上或主視窗外時隱藏：選單是另外的視窗，視窗裡的圖畫不到它上面；書籤列的資料夾選單在它下方展開，圖會被蓋住一半。那裡以游標、插入的橫線與資料夾反白表示放在哪裡；回到主視窗再出現。取代 M18.3-03（選單展開後拖曳圖仍在上面）。半透明（70%）改為畫的時候淡化，不用視窗的透明度（X11 要有合成器才有）。拖曳圖不擋找滑鼠下的元件：`WA_TransparentForMouseEvents` 的子元件 `QWidget::childAt()` 會略過（Qt 6.12 的原始碼），M18.3-01 在浮動視窗挖洞、自己找滑鼠下的視窗（`WidgetAt()`）與 M18.3-03 把圖拉回最上層的處理都拿掉，改用 `QApplication::widgetAt()`。拖曳中抓住滑鼠（`grabMouse()`）在 Wayland 上不做：只有彈出式選單能抓，Qt 會警告；按下的視窗本來就收到滑鼠直到放開（試用版 c 在 WSLg 確認過）。程式的另一個視窗（書籤管理員）蓋在主視窗上時，圖在它下面，不另外判斷（Wayland 上不知道視窗的位置）
17. **Linux 回到 Wayland，外框用 GNOME 樣式**（待確認問題 4，負責人決定；M19-01；取代決定 15）：`ChooseQtPlatform()` 不再設定 `QT_QPA_PLATFORM`，照 Qt 的選擇：有 `WAYLAND_DISPLAY` 或 `XDG_SESSION_TYPE=wayland` 時優先用 Wayland，否則 X11（Qt 6.12 的 `qguiapplication.cpp`；WSLg 兩者都有，用 Wayland）；拖曳在兩者上都能用（決定 16）。使用者沒有設定 `QT_WAYLAND_DECORATION` 時設為 `adwaita`：Wayland 上由 Qt 畫外框的桌面（GNOME、WSLg）用 GNOME 樣式，有細框線與陰影。Qt 只在 GNOME（`XDG_CURRENT_DESKTOP`）自己選它，其他桌面選陽春的樣式（沒有框線與陰影，M19-01）；KDE 這類由桌面畫外框的不受影響。GNOME 樣式的淺色、深色照桌面的設定（桌面的設定服務 xdg-desktop-portal 的 `color-scheme`），不看程式自己的外觀；WSL 沒有這個服務，一律淺色（Qt 6.12 的 `qwaylandadwaitadecoration.cpp`）。發布時（M20）外框的外掛要一起打包（它用到 Qt SVG 與 Qt D-Bus）。測試：`test_QtPlatform` 改寫為四個（平台照 Qt 的選擇、外框；修改前在 Linux 失敗）
18. **Wayland 上拖曳只看書籤列所在的視窗**（M19-03）：Wayland 不讓程式知道自己的視窗在哪裡，Qt 把每個主視窗當成在螢幕的左上角（Qt 6.12 的 `qwaylandwindow.cpp`），找滑鼠下的視窗（`QApplication::widgetAt()`）時，後開的視窗（書籤管理員、圖片資訊）會被當成蓋在主視窗的左上方，拖曳在那裡找不到縮圖的資料夾；而且放開之前滑鼠的事件只交給按下的視窗。所以 Wayland 上拖曳只在書籤列所在的視窗（主視窗）中找滑鼠下的元件，選單照舊。限制：Wayland 上把書籤列、選單的書籤拖到書籤管理員的視窗不會有反應（M18 的功能，其他平台照舊；書籤管理員的項目拖到書籤列是系統的拖曳，照常）；書籤管理員蓋在主視窗上時，放在它上面等於放在下面的主視窗（調查的 W5）。測試：`test_BookmarkBar` 的 `addDrag_onWayland_onlyTheBarsWindowIsLookedAt`（以 `SetWaylandForTesting()` 模擬；修改前失敗）
19. **再開一次時，Wayland 上把啟動權杖交給執行中的程式**（待確認問題 5 選 A；調查的 P2）：Wayland 只在程式有桌面發的啟動權杖時才讓它的視窗跳到前面；在背景的程式只能用舊的輸入序號要權杖，桌面可以拒絕（Qt 6.12 的 `qwaylandxdgshell.cpp`）。桌面啟動程式時給的權杖在環境變數 `XDG_ACTIVATION_TOKEN`：再開一次的程式（不顯示視窗）把它連同路徑交給執行中的程式（要求多一個 `activation_token`，沒有時不加；舊的程式略過它，協定版本不變），執行中的程式在 Wayland 上帶到前面之前把它放進自己的環境變數（`PassActivationToken()`），Qt 用掉後刪除；其他平台不用（Windows 照舊以 `AllowSetForegroundWindow()`）。Qt 沒有公開的 API 設定權杖，只能經由環境變數。從終端機執行時通常沒有權杖，照舊（WSLg 中從 PowerShell 執行也是），所以以自動測試確認：`test_SingleInstance` 的 `forward_activationTokenOfThisStart_handedOverWithThePaths`、`forward_noActivationToken_noneHandedOver`（修改前失敗），`test_QtPlatform` 的 `passActivationToken_onWayland_setForQt`、`passActivationToken_elsewhereOrWithoutOne_nothing`（修改前編譯失敗）
20. **視窗看不到時暫停動畫**（待確認問題 5 選 A；調查的 P3）：原本只在視窗最小化時暫停（M12），Wayland 不告訴程式視窗最小化了（協定沒有這個狀態，`isMinimized()` 永遠是否）。改為「最小化，或系統沒有顯示視窗（`QWindow::isExposed()`）」時暫停：桌面暫停視窗（xdg-shell 的 suspended）或停止畫面更新時，Qt 把視窗標為沒有顯示；macOS 上完全被遮住的視窗也是（Qt 6.12 的 `qcocoawindow.mm`），一併省下解碼。在記憶體中繪製的視窗（`WA_DontShowOnScreen`，截圖）系統不會顯示，不算看不到。新增 `WindowSight`（監看元件所在的視窗：狀態改變，以及系統的視窗是否顯示），預覽模式與閱讀模式原本各自監看最小化的程式改用它。WSLg 的桌面是否在最小化時停止畫面更新不確定（不是的話照舊播放）。測試：`test_WindowSight`（新增 5 個），`test_PreviewPanel`、`test_ReadingPanel` 的 `animation_windowNotShownBySystem_pausesAndPlaysOn`（以隱藏視窗模擬，修改前失敗）
21. **勾選方框的深淺看調色盤，不看平台**（M19-06）：Fusion 畫勾選方框時，外框是視窗色調暗再調亮，平台說是深色時調亮得多（Qt 6.12 的 `qfusionstyle.cpp`：`outline.lighter(240)`，否則 `lighter(110)`）。Windows 會回報深色；WSL 的 Linux 沒有桌面的設定，回報未知，我們的外觀照樣是深色，外框就成了 `#181818` 疊在 `#1F1F1F` 上，看起來方框消失了。`InterfaceStyle` 改為自己畫勾選方框：與 Fusion 相同的顏色與形狀，深淺由調色盤（視窗色的亮度）決定。Windows 上改動前後的截圖逐像素比對：深色 0 個像素不同，淺色 204 個像素差 1 級（混色的進位）。曾試過 VS Code 的畫法（輸入欄的底色與框線），訊息框中較明顯，但設定對話框的分頁（`#3D3D3D`）比輸入欄的底色（`#313131`）亮，方框反而看不見，所以維持 Fusion 的樣子。測試：`test_InterfaceStyle` 的 `checkBox_eachTheme_frameStandsOut`（修改前失敗）、`checkBox_checkedOrPartly_aMarkInside`（自己畫之後的記號）
22. **CI 在 macOS 上找到的五個測試失敗：都是平台的差異，改測試**（工作項目 8）：程式本身不改，五個既有的測試改為不依賴平台的差異（交付時列出）。`test_MainWindow` 的 `hideCursorIfIdle_pointerInUse_triesAgainAfterAWhile`：offscreen 在彈出式選單出現時把系統的作用中視窗換成選單、關閉時不換回（Qt 6.12 的 `qoffscreenwindow.cpp`）；macOS 以外 Qt 在選單開著時忽略這個改變，macOS 上照做（`QApplicationPrivate::notifyActiveWindowChange()` 的 `#ifndef Q_OS_MACOS`），選單關掉後沒有作用中的視窗，游標一直不隱藏。真正的 macOS 在選單關掉時把作用中的視窗還給主視窗，測試在選單關掉後照樣啟用主視窗。`bookmarkManager_openABookmark_closesAndGoesThere`：觸發書籤管理員後沒等它成為作用中的視窗就按 Enter，清單沒有焦點，Enter 不是管理員處理（`eventFilter()` 要清單有焦點），交給清單自己的處理：Windows、Linux 是開啟，macOS 是重新命名（`QAbstractItemView::keyPressEvent()`）；改為等它成為作用中的視窗再按。`test_SettingsDialog` 的 `labels_withAMnemonic_giveTheirControlTheFocus` 與 `pages_focusOnASettingOutOfView_scrollsToIt`：Qt 在 Apple 的平台上不提供字母鍵（`qkeysequence.cpp` 的 `qt_sequence_no_mnemonics`，照 macOS 的慣例），macOS 上前者改為確認沒有字母鍵，後者改以設定焦點代替按字母鍵（捲動看的是焦點的改變）；字母鍵記為 macOS 的已知差異（roadmap 的 M19-R3、project_plan 7.3 的鍵盤）。`groups_eachTab_theSettingsOfTable1InOrder`：「自訂比例」與「顯示方式」在同一列、垂直置中，macOS 的字型下數字框比清單高，上緣比前一個設定高；改為檢查每個設定不整個在前一個的上方（下緣不在前一個的上緣之上），列的先後照樣檢查
23. **交付前的程式碼審查**（M19 分支對 main，九項）：修正五項，測試先寫：預覽模式在視窗看不到時才開啟的動畫照樣播放與解碼（閱讀模式會先暫停；P3 之後 Wayland 上最小化也算），改為同閱讀模式（`test_PreviewPanel` 的 `animation_openedWhileMinimized_playsOnceRestored`，修改前失敗）；主視窗一定以系統的記憶體查詢，測試機剩不到 512 MB 時無關的測試會失敗，加上 `MemoryWatch::SetProgramQueryForTesting()`，`test_MainWindow` 一律給足夠的記憶體（`test_MemoryWatch` 的 `programQuery_setForTesting_usedInsteadOfTheSystems`）；交給 Qt 的啟動權杖若沒有用掉，會留給之後從 Tsuzuku 啟動的程式，帶到前面之後清掉（`PassActivationToken()` 回報是否交出）；`SingleInstance::Forward()` 的註解（權杖沒有路徑時也交出）；三個測試的名稱改為「函式_情境_結果」。說明不修：(1) Windows 的剩餘認可量（`ullAvailPageFile`）以目前的認可上限計算，分頁檔由系統管理大小時，接近上限 Windows 會加大分頁檔，程式卻已讓出快取（負責人的電腦就是：目前上限 17,374 MB）。只影響效能，那時整台電腦的記憶體也吃緊，先讓出快取不算壞事，建議維持（負責人 2026-11-29：照建議維持）；(2) macOS 查不到剩多少，配置失敗讓出後下一秒就解除不足，快取長回來又可能失敗（macOS 不保證支援）；(3) 結束程式時若解碼剛好配置失敗，讓出最多等 2 秒（決定 10 已記）；(4) 記憶體不足的期間縮圖快取的淘汰順序被打亂，只在畫面中的那幾張之間，影響可以忽略

## 驗收說明

**第一次交付（2026-11-29）**：

- **完成**：工作項目 1–9。驗收清單第 1–14 項在工作項目 7 中負責人已以 WSLg 與 Windows 版驗收通過；驗收紀錄 M19-01～M19-04、M19-06 已完成，M19-05（WSLg 與小狼毫）負責人決定不處理
- **測試與建置**：全部 100 個測試執行檔通過（新增 `test_SystemMemory`、`test_MemoryWatch`、`test_QtPlatform`、`test_WindowSight`），Windows 與 Linux（WSL 的 Debug、Release）建置沒有警告，格式與 clang-cl 檢查（224 個檔案）沒有問題。CI：repo 轉為公開後補跑，節點分支在 Windows、macOS、Linux、模糊測試與格式全部通過（見工作紀錄的最後一筆）
- **改了的既有測試**（M19 以前就有的）：
  - `test_MainWindow`：`doublePage_contextMenuImageInfo_showsThePageClicked`（先等那一組顯示，決定 6）、`hideCursorIfIdle_pointerInUse_triesAgainAfterAWhile` 與 `bookmarkManager_openABookmark_closesAndGoesThere`（macOS，決定 22）、`init()`（假的記憶體查詢，決定 23）
  - `test_ReadingPanel`：`wheel_pixels_scrollAsTheyCome`（觸控板的事件加上捲動的階段，決定 13）
  - `test_BookmarkBar`：`drag_image_theMouseInItsMiddleALittleLow`、`addDrag_image_theMouseInItsMiddleALittleLow`（拖曳圖在視窗中、書籤列下方，加上半透明的檢查）；M18.3-03 的 `drag_aMenuOpensOverTheImage_theImageGoesOnTop` 換成 `drag_overTheBarOrItsMenusOrOutOfTheWindow_theImageHidden`（負責人決定的行為改變，決定 16）
  - `test_SettingsDialog`：`labels_withAMnemonic_giveTheirControlTheFocus`、`pages_focusOnASettingOutOfView_scrollsToIt`（macOS 沒有字母鍵）、`groups_eachTab_theSettingsOfTable1InOrder`（同一列的設定高度不同），決定 22
  - `test_PreviewPanel`、`test_ThumbnailService`、`test_PageLoader`、`test_TaskScheduler` 的測試閘門（M12-R6，決定 7）
- **程式碼審查**：交付前以 `/code-review` 審查這個節點的全部修改，九項：修正五項，說明不修四項（決定 23）
- **請負責人決定**：審查的 (1)：Windows 的剩餘認可量以目前的認可上限計算，分頁檔由系統管理大小時，程式會比必要的早讓出快取（你的電腦就是：目前上限 17,374 MB）。只影響效能，那時整台電腦的記憶體也吃緊，建議維持
- **已知的限制**：Wayland 上的差異（project_plan 的 Linux「顯示」：視窗的位置不還原、書籤不能拖到書籤管理員等）；macOS 的已知差異（roadmap 的 M19-R3，含沒有字母鍵）；WSLg 中小狼毫會攔截單鍵快速鍵（M19-05）
- **請負責人確認**：實作時的決定 1–23，特別是：拖曳圖畫在主視窗內（決定 16，取代 M18.3-03）、Linux 照 Qt 的選擇優先用 Wayland 與 GNOME 樣式的外框（決定 17）、Wayland 上拖曳只看書籤列所在的視窗（決定 18）、勾選方框的畫法（決定 21）、macOS 的測試修改（決定 22）
- **通過後**：以 fast-forward 合併到 main；下一個節點是 M19.5 品質（覆蓋率、記憶體洩漏與效能）；待處理清單的 M12-R6、M18.5-R1、M19-R1 在 M19 完成，移出清單

## 工作紀錄

### 2026-11-28

- 負責人：第五階段的重新規劃與回顧照建議；開始 M19
- 起點：main 的 `26d7b66`（第五階段的重新規劃與回顧），建立分支 `m19-cross-platform-quality`
- 讀現況：project_plan 6.1、品質保證與成功指標；待處理清單；程式中的平台分支；CI 的 Linux 設定與 BUILD.md 的 Linux 一節；這台電腦的 WSL（已安裝、有 WSLg、沒有發行版）、虛擬化、記憶體與磁碟
- 寫出計畫草稿與待確認問題 1–3（`eef8a63`）
- 起點的建置與測試：版本號改為 0.6.0 後全部重新編譯，建置成功；`test_ErrorText` 一執行就當掉、沒有任何輸出（連結損毀，同 M18.5），照 CLAUDE.md 刪掉它的輸出、以 `-j 2` 重新連結後 68 項通過；全部 96 個測試通過
- 負責人：待確認問題 1–3 都照建議；舊分支可以刪除。計畫定案：拆成 M19 Linux 與跨平台、M19.5 品質；Linux 以 WSL2 的 Ubuntu 24.04；記憶體剩不到 512 MB 時快取讓出。節點文件改名為 `M19-linux-cross-platform.md`，狀態改為進行中（roadmap v2.16、project_plan v2.98）
- 刪除已合併的 `m18.5-memory` 分支（本機與 GitHub）
- 工作項目 1：WSL 安裝 Ubuntu 24.04（`--no-launch --web-download`，沒有開視窗），建立使用者、安裝套件、Qt 6.12.0（aqtinstall）、vcpkg（`9fa95bf`），clone 到 `~/tsuzuku`。第一次設定時 vcpkg 編譯相依套件約 14 分半；環境全部約 5 GB。整理成 `scripts/wsl-setup.sh`（重跑一次確認只補缺的部分）；`.gitattributes` 讓 `.sh` 以 LF checkout；BUILD.md 的「在 Windows 的 WSL 中」、CLAUDE.md 的 Linux 指令（決定 1–3）
- 第一次在 Linux 建置：只有一個錯誤，`LibarchiveReader.cpp` 的 `NameBytes()` 的 `utf8` 只在 Windows 用到，GCC 的 `-Werror=unused-parameter`。tsuzuku_core 連結不了，測試都沒有執行：工作項目 2
- 工作項目 2：修正後 Linux 的建置沒有錯誤與警告，全部 96 個測試中兩個失敗：書籤列的「更多」選單按右鍵開啟了書籤（決定 5）、雙頁的圖片資訊的測試沒有等那一組顯示（決定 6）。未 commit 的修改以 patch 帶到 WSL 試，再分別 commit（`ce1547d`、`88f40c7`、`285d021`）。Windows 建置沒有警告、全部 96 個通過；Linux 全部 96 個通過，再連續跑兩次也全部通過
- 工作項目 3（M12-R6）：四個測試的閘門改為與工作共用狀態（決定 7）。Windows、Linux 全部 96 個通過，這四個測試各重複 10 次都通過（`b53f724`）
- 工作項目 4：`SystemMemory`（決定 8）。測試先寫，修改前連結失敗（還沒有實作）；Windows、Linux 全部 97 個通過（`4c81385`）
- 工作項目 5 的前半：`MemoryWatch` 與三個快取的 `SetLowMemory()`（決定 9）。測試先寫，修改前編譯失敗（還沒有這些介面）：`test_MemoryWatch`（新）、`test_ImageCache`、`test_ThumbnailService`、`test_ArchiveDataCache` 各兩、三個，`test_MainWindow` 的 `memoryLow_theCachesLetGo`。Windows、Linux 全部 98 個通過。後半是載入時配置失敗的重試
- 工作項目 5 的後半：配置失敗時讓出後重試一次（決定 10）。測試先寫，修改前編譯失敗：`test_ImageLoader` 三個（兩個只在 Windows）、`test_MemoryWatch` 兩個。`test_ImageLoader` include `windows.h` 時，RPC 標頭檔的巨集 `small` 換掉了測試中的變數名稱：定義 `WIN32_LEAN_AND_MEAN`。建置時 `tsuzuku-memory-check.exe` 又一次連結損毀（LNK1163），照 CLAUDE.md 刪掉重新以 `-j 2` 建置。Windows、Linux 全部 98 個通過
- 工作項目 6：記憶體限制下重跑 M18.5 會當掉的兩個情境（決定 12）。第一次在 Windows 量時，縮圖的情境照樣當掉（記錄檔：約 3,600 張後讀檔記憶體不足，主執行緒配置失敗），整段操作最後播放動畫時影格約 220 MB：都是工作項目 5 沒做完整，各自先寫重現的測試再修正（`e1a8e5d`、`0845c4d`）。我的量測腳本一開始找不到記錄檔、Linux 的工具路徑寫錯（Linux 的程式在 `build/dev/src/`，BUILD.md 原本也寫錯，`cc3141e`），重跑
- 建置 Linux 的 Release 量測工具時，GCC 最佳化時的 `-Wmaybe-uninitialized`（決定 11，`c1eea51`）：CI 的 Linux 也會失敗。修正後 Linux 的 Release 建置沒有警告，全部 98 個通過
- 工作項目 7（AI 的部分）：WSL 中的 Linux 版（Debug，目前的分支）全部 98 個通過。Linux 的檔案系統準備測試資料 `~/tsuzuku-test`（測試資料的一部分，加上 `case`：`a.jpg`、`A.jpg`）。以 Xvfb 截圖（不在負責人的桌面）：預覽模式（中文字型、路徑、頁碼）、縮圖模式（資料夾的封面）、壓縮檔（日文、中文、韓文檔名的 ZIP 的封面，損毀與加密的圖示，狀態列的錯誤數）、大小寫不同的兩個檔案（第 1 / 2 頁）都正常；`images`、`sizes` 沒有封面是測試資料故意的（第一張是空檔案、損毀的圖片）。資源回收筒、剪貼簿中的檔案、只開一個視窗由 Linux 上的自動測試涵蓋。驗收清單第 1–10 項改為負責人以 WSLg 操作的指令與注意事項
- 負責人以 WSLg 開啟 Linux 版，提出四點（驗收紀錄 M19-01～M19-04）。查 Linux 版的記錄檔：Qt 以 Wayland 執行（Wayland 外掛的警告「This plugin supports grabbing the mouse only for popup windows」）。M19-02、M19-04 是我們的程式，測試先寫、修改前失敗，修正後 Windows、Linux 全部 98 個通過；M19-01、M19-03 是 Wayland 的限制，問負責人（待確認問題 4）
- 負責人：待確認問題 4 選 A。`ChooseQtPlatform()`：Linux 上優先用 X11（決定 15），環境資訊加上 Qt 的平台；測試先寫、修改前編譯失敗。Linux 的建置發現少了 include（GCC）；Windows 99 個、Linux 99 個全部通過，WSLg 中的記錄檔是 `Platform: xcb`。WSL 中的 Debug 與 Release 版更新，請負責人重試 M19-01～M19-04（roadmap v2.17：待處理清單 M19-R1）
- 失誤：工作項目 3、4 的文件紀錄以 heredoc 把 Python 腳本傳給 Python，中文被以系統的編碼（cp950）讀錯，對不到原文而沒有寫入；commit 時沒有把編輯與 commit 串在一起，`b53f724`、`4c81385` 的訊息說包含文件，其實沒有。補在下一個 commit；之後腳本一律寫成檔案再執行，編輯失敗時不 commit
- 負責人以 WSLg 比較：X11 是白色粗框、拖曳圖不透明，拖曳圖與選單殘留約 1 秒；Wayland 試用 GNOME 樣式的外框與只表示拖曳中的做法 c（試用版，未 commit）時沒有殘留。負責人決定：拖曳圖畫在主視窗內、各平台一致（決定 16），Linux 回到 Wayland 並用 GNOME 樣式的外框（決定 17）；試用版還原。決定 16：測試先寫（`test_BookmarkBar` 改兩個、取代一個，`test_MainWindow` 新增一個），修改前失敗；Windows 99 個全部通過
- 決定 17：`ChooseQtPlatform()` 不再指定 X11，外框設為 GNOME 樣式；測試先寫，修改前在 Linux 失敗（Windows 不受影響）。`927951b`（決定 16）在 Linux 建置沒有警告、99 個全部通過
- 決定 18：Wayland 上 Qt 把每個主視窗當成在螢幕左上角（代理查 Qt 6.12 的原始碼，抽查屬實），書籤管理員開著時拖曳會找錯視窗；改為只看書籤列所在的視窗。測試先寫，修改前編譯失敗，加上測試用的切換後失敗；Windows 99 個全部通過
- 平台差異的調查（負責人要求）：程式中依賴視窗系統的用法，對照 Qt 6.12 的原始碼（一個代理查找、附行號，抽查兩點屬實）。Wayland 9 項（P1 已處理）、macOS 6 項，記在「平台差異的調查」；哪些在 M19 處理請負責人決定（待確認問題 5）
- 決定 16–18 在 Linux：`37ea707` 的 Debug、Release 建置都沒有警告，99 個全部通過；WSLg 的環境中以 `--screenshot` 開啟，記錄檔是 `Platform: wayland`。WSL 中的 Debug 與 Release 版已更新。停在：等負責人回答待確認問題 5（含 P5 是否接受）、以 WSLg 重試 M19-01、M19-03 與驗收清單第 13 項；下一步依回答處理 P2、P3，再做工作項目 7 的其餘部分
- 負責人：M19-01、M19-03 與驗收清單第 13 項通過；待確認問題 5 選 A，P5 接受為已知的差異。roadmap 新增待處理 M19-R2（Linux 的打包，M20）、M19-R3（macOS 的已知差異），project_plan 的「顯示」加上已知的差異。下一步：P2、P3
- P2（決定 19）：測試先寫，修改前失敗或編譯失敗；Windows 99 個全部通過
- P3（決定 20）：測試先寫，兩個面板的新測試修改前失敗，`test_WindowSight` 修改前編譯失敗；`test_WindowSight` 的最後一個測試一度卡住：測試把 `WindowSight` 放在堆疊上又以子元件為父物件，元件被別的視窗刪除時連帶刪掉堆疊上的物件，改為與面板相同以 `new` 建立。Windows 100 個全部通過
- P2、P3 在 Linux：`ddfb311` 的 Debug、Release 建置都沒有警告，100 個全部通過，WSLg 的環境中是 `Platform: wayland`；clang-cl 檢查 224 個檔案沒有問題。WSL 中的 Debug 與 Release 版已更新。停在：請負責人看驗收清單第 14 項（P3），P2 從 PowerShell 執行時沒有權杖，以自動測試確認；下一步是工作項目 7 的其餘部分（負責人以 WSLg 操作驗收清單第 1–12 項，現在是 Wayland），再來是工作項目 8（12 月補跑 CI）、9（文件）
- 負責人（2026-11-29）：驗收清單第 14 項通過；重跑驗收清單時提出兩點（驗收紀錄 M19-05、M19-06）。M19-05 是 WSLg 與小狼毫：WSL 的套件中有 `msrdc.exe`，小狼毫預設的 `app_options` 已對 `cmd.exe` 設英文，可以同樣設定，等負責人決定。M19-06：以截圖小程式在 Windows 截取同一個對話框，深色時方框淡但看得到，Fusion 的原始碼顯示外框的亮度看平台回報的深淺；先試 VS Code 的畫法，設定對話框的分頁上方框反而看不見，改為 Fusion 的畫法但深淺看調色盤（決定 21）。測試先寫，修改前失敗；Windows 100 個全部通過
- M19-06 在 Linux：`c2fae88` 的 Debug、Release 建置都沒有警告，100 個全部通過；WSL 中的 Debug 與 Release 版已更新。停在：請負責人以 WSLg 重看刪除時的「不要再詢問」（M19-06），回答 M19-05 是否設定小狼毫；之後繼續驗收清單第 1–12 項
- 負責人（2026-11-29）：M19-06 確認通過；M19-05 先不用理會（不設定小狼毫）；驗收清單第 1–12 項通過（Linux 版以 Wayland 執行）。工作項目 7 完成。工作項目 8 等 12 月額度重置；先做工作項目 9（文件）
- 工作項目 9：project_plan 的記憶體管理（系統記憶體不足時縮小快取改為 M19 的實作，配置失敗時讓出後重試）、測試策略（Linux 的實際執行測試、記憶體不足的實測）；BUILD.md 的記憶體量測工具加上 Linux 以 cgroup 限制的做法。其他文件已隨各項修改更新（BUILD.md 的 WSL、Linux 的顯示，CLAUDE.md 的 WSL 指令，roadmap 的待處理清單）。剩下工作項目 8（12 月補跑 CI）
- 負責人（2026-11-29）把 repo 改為公開：GitHub 的標準執行環境不計費，工作項目 8 不必等 12 月。`v0.5.0` 的 CI 補跑已開始（46164131638，五個工作都在執行）。CI 的規則跟著改（負責人：要改，但不要每改一次就跑）：CLAUDE.md、development_process.md v1.8、`ci.yml` 的註解
- 工作項目 8：`v0.5.0` 的 CI（46164131638）：格式、Windows 通過；macOS、Linux、模糊測試在 `LibarchiveReader.cpp` 的編譯錯誤失敗（M17 加入，M19 的決定 4、11 已修正），測試沒有執行。`LibarchiveReader.cpp` 在 `v0.3.0`、`v0.4.0` 還沒有，造成的階段已知，較舊的 tag 不補跑。節點分支 `17fc6f7` 的 CI（46166441093）：格式、Windows、Linux、模糊測試通過；macOS 100 個中 98 個通過，`test_MainWindow` 兩個、`test_SettingsDialog` 三個函式失敗，都是平台的差異（決定 22），改測試；Windows 100 個全部通過。中途網路斷線、負責人重開電腦，CI 沒有受影響
- 修正後在節點分支 `d05f90c` 再跑一次 CI（46170248834）：Windows、macOS、Linux、模糊測試、格式全部通過。工作項目 8 完成；M12～M18.5 各節點文件「結果」中待補跑的 CI，以及第三、四、五階段驗收的 CI 表格，記上補跑的結果。下一步：交付前的檢查（程式碼審查、本機的 `ci-windows`、WSL 的 Debug 與 Release 建置和測試）
- 交付前的檢查：WSL 的 Release 建置沒有警告、100 個全部通過；程式碼審查九項，修正五項、說明不修四項（決定 23）。Windows 100 個全部通過
- 交付前的 CI（審查的修正之後，`cdcee59`，46174849563）：Windows、macOS、Linux、模糊測試、格式全部通過；clang-cl 檢查 224 個檔案沒有問題。交付驗收（驗收說明：第一次交付）
- 負責人（2026-11-29）：M19 驗收通過；審查的 (1)（Windows 的剩餘認可量）照建議維持（決定 23）。以 fast-forward 合併到 main，刪除節點分支

## 驗收紀錄

工作項目 7 中負責人以 WSLg 開啟 Linux 版時發現（2026-11-28）。

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|
| M19-01 | 調整 | 輕微 | 視窗的外框線不見了 | WSLg 中 Qt 以 Wayland 執行，外框由 Qt 自己畫，選了陽春的樣式（沒有框線與陰影）。負責人先選 A（Linux 上優先用 X11，決定 15），以 WSLg 比較後改回 Wayland，外框用 GNOME 樣式（決定 17；WSL 中是淺色，照桌面的設定）。測試：`test_QtPlatform` 的四個（修改前在 Linux 失敗）；`test_EnvironmentInfo` 的 `collect_reportsThePlatform`（決定 15 時加的，記錄檔看得出 Qt 的平台） | 已完成 |
| M19-02 | 錯誤 | 輕微 | 許多按鈕前面多了圖示 | Linux 的佈景讓對話框的標準按鈕帶圖示；我們的樣式改為一律不帶（決定 14，`4128349`）。測試：`test_InterfaceStyle` 的 `styleHint_dialogButtons_noIcons`（修改前失敗） | 已完成 |
| M19-03 | 錯誤 | 一般 | 縮圖模式拖曳圖片、資料夾時沒有拖曳圖，或拖曳圖卡住（放手後有移動或加入書籤） | Wayland 不讓程式擺放視窗，也只讓彈出式選單抓住滑鼠；我們的拖曳圖是跟著滑鼠移動的小視窗。負責人先選 A（Linux 上優先用 X11，決定 15）；以 WSLg 比較 X11（白色粗框、拖曳圖不透明，拖曳圖與選單殘留約 1 秒）與 Wayland（試用 GNOME 樣式的外框、只表示拖曳中的做法 c，沒有殘留）後，改為拖曳圖畫在主視窗內，各平台一致（決定 16）。測試：`test_BookmarkBar` 的 `drag_image_theMouseInItsMiddleALittleLow`、`addDrag_image_theMouseInItsMiddleALittleLow`（改為在視窗中、書籤列下方，加上半透明的檢查）、`drag_overTheBarOrItsMenusOrOutOfTheWindow_theImageHidden`（取代 M18.3-03 的測試），`test_MainWindow` 的 `itemDrag_image_inTheWindowOverTheThumbnailsNotOverTheBookmarksBar`（修改前失敗）。Wayland 上拖曳只看書籤列所在的視窗（決定 18）：`addDrag_onWayland_onlyTheBarsWindowIsLookedAt`（修改前失敗） | 已完成 |
| M19-04 | 錯誤 | 一般 | 閱讀模式捲動不像 Windows 順暢；最後一頁捲動時不會前往下一個資料夾 | 滾輪的事件帶像素量（Wayland）時被當成觸控板：不平滑、不前往下一個資料夾。改為只有觸控板的手勢才按像素捲（決定 13，`f40b1d3`）。測試：`test_ReadingPanel` 的三個（修改前失敗）。另外負責人開的是 Debug 版，WSLg 的畫面又經過遠端桌面傳送，順暢度本來就不如 Windows：比較時用 Release 版 | 已完成 |
| M19-05 | 環境 | 輕微 | 小狼毫開著（中文模式）時，在 Linux 版按 D 切換雙頁被輸入法攔截；微軟注音沒有這個問題 | WSLg 的 Linux 視窗由 Windows 的遠端桌面程式（`C:\Program Files\WSL\msrdc.exe`）顯示，按鍵先經過 Windows 的輸入法，Linux 的程式管不到；Windows 版中 Qt 在焦點不是文字欄位時替視窗關掉輸入法，所以沒有問題。真正的 Linux 桌面上輸入法在 Linux 中，照理不會（未實測）。不改程式；小狼毫可以指定這個程式預設英文（`weasel.custom.yaml` 的 `app_options/msrdc.exe` 設 `ascii_mode: true`，它預設的設定對 `cmd.exe` 就是這樣；WSLg 本來就打不了中文），負責人：先不用理會（2026-11-29） | 不處理 |
| M19-06 | 錯誤 | 輕微 | 刪除時的「不要再詢問」，前面的勾選方框消失了 | 深色外觀下 Fusion 依平台回報的深淺畫外框，WSL 回報未知，外框幾乎與背景同色；Windows 上同一個對話框看得到（截圖確認）。改為依調色盤決定（決定 21），Windows 的樣子不變。測試：`test_InterfaceStyle` 的 `checkBox_eachTheme_frameStandsOut`（修改前失敗）。負責人以 WSLg 確認（2026-11-29） | 已完成 |

## 結果

- 通過日期：2026-11-29（第一次交付即通過；驗收紀錄 M19-01～M19-06 是工作項目 7 中負責人以 WSLg 操作時提出，都在節點內處理，M19-05 負責人決定不處理）
- 延後的項目：沒有。待處理清單的 M12-R6（測試的閘門）、M18.5-R1（系統記憶體不足時縮小快取）、M19-R1（直接支援 Wayland）在 M19 完成，從清單移除
- 請負責人決定的（第一次交付）：審查的 (1)（Windows 的剩餘認可量以目前的認可上限計算）照建議維持（決定 23）
- 新的待處理：M19-R2（Linux 的打包，M20）、M19-R3（macOS 的已知差異，要支援 macOS 時），見 roadmap 的待處理清單
- CI：交付前的 `cdcee59`（46174849563）在 Windows、macOS、Linux、模糊測試與格式全部通過；之後只有文件的修改
