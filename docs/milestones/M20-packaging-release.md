# M20 打包與發布（1.0）

- 狀態：完成（2026-11-30 通過，第一次交付之後；第六階段的階段驗收同日通過，tag `v1.0.0`）。2026-11-29 開始，M19.5 通過後；同日計畫定案
- 分支：`m20-packaging-release`
- 對應的工作項目：project_plan.md 第六階段的 6.2（打包發布）與交付項目；待處理清單 M6-R3、M19-R2；第六階段的階段驗收（`v1.0.0`）

第六階段的最後一個節點。

## 目標

做出 Windows 的安裝檔與可攜版、Linux 的 AppImage，補上授權、程式的圖示與使用者文件，以 GitHub Actions 自動打包並建立 GitHub Release，保存每個版本的除錯符號；完成第六階段的階段驗收，發布 1.0（`v1.0.0`）。

## 現況

2026-11-29 以程式與建置確認：

- **版本**：0.6.0（`CMakeLists.txt`、`vcpkg.json`）；「關於」顯示版本與環境
- **還沒有的**：授權檔（LICENSE）與第三方的授權說明；程式的圖示（視窗與執行檔都是 Qt 預設的圖示）；Windows 執行檔的版本資訊；安裝規則（CMake 的 `install()`）與打包的腳本。README 還是第一階段的內容（「還不能看圖」）
- **Windows**：建置後以 windeployqt 把 Qt 的 DLL、外掛與 Qt 自己的正體中文翻譯放到執行檔旁；沒有放 VC++ 執行階段（`--no-compiler-runtime`，開發的電腦都有），放了用不到的 TLS 外掛（M6-R3）。vcpkg 的 DLL 由 `tsuzuku_copy_runtime_dlls()` 複製。可攜模式已有（執行檔旁的 `portable.ini`）
- **當機傾印**：Windows 當機時在記錄檔的資料夾寫 minidump，分析要有同一次建置的 PDB，目前沒有保存
- **Linux**：vcpkg 的函式庫靜態連結，Qt 是官方的 6.12（aqtinstall）。Qt 6.12 的函式庫需要 glibc 2.34、libstdc++ 3.4.29（GCC 11 的版本）；我們在 Ubuntu 24.04 以 GCC 13 建置的 Release 需要 glibc 2.36 以上、libstdc++ 3.4.30 以上（以 `objdump` 確認）。新的 glibc 能執行在舊的環境建置的程式，反過來不行：Ubuntu 24.04（glibc 2.39）以上可以執行，Ubuntu 22.04（2.35）不能。Wayland 的 app_id 是執行檔的名稱，沒有 .desktop 檔（M19-R2）
- **CI**（`ci.yml`）：Windows 在 `windows-2025`、Linux 在 `ubuntu-24.04`，只建置與測試，沒有打包
- **公開**：repo 在 2026-11-29 轉為公開（原定 M20 完成後）。轉公開前要確認的三項（roadmap）：授權條款與第三方的授權說明還沒有；私人資訊這次檢查了：以 git 的全部歷史（1,077 個 commit）搜尋負責人的動畫資料夾、MangaMeeyaCE 設定檔的內容（歷史、書籤）、私人的電子郵件與個人資料夾的路徑，都沒有找到；加入過的檔案除了原始碼、文件與腳本，只有測試圖片、測試壓縮檔與 vcpkg 的 patch

## 範圍

- 包含：
  - 程式的圖示（執行檔、視窗、安裝檔、Linux 的桌面）與 Windows 執行檔的版本資訊
  - 授權：LICENSE、第三方的授權說明（隨程式發布，「關於」可以開啟）
  - Windows：部署（排除 TLS 等用不到的外掛（M6-R3），VC++ 執行階段放在程式旁）、可攜版 ZIP（內含 `portable.ini`）、安裝檔（6.2-2）
  - Linux：AppImage，內含 Qt 與 Wayland、GNOME 樣式外框的外掛；.desktop 檔與圖示，app_id 與 .desktop 檔一致（M19-R2；6.2-2）
  - 除錯符號：Windows 的 PDB、Linux 的除錯符號檔，隨每個版本放在 GitHub Release（6.2-6）
  - 自動打包與發布：GitHub Actions 的發布流程；安裝檔與 AppImage 在 CI 的環境中自動試裝、試開（6.2-3、5）
  - 使用者文件：README、使用手冊、貢獻指南、更新說明（6.2-1、4）
  - 發布前的檢查（dev-notes 的兩項）：相依套件在 M18.4 之後的安全公告；從原始碼建置時可以關閉「警告視為錯誤」
  - 第六階段的階段驗收：交付項目的對照、回歸檢查、回顧、CI；版本 1.0.0，tag `v1.0.0` 並發布
- 不包含：
  - macOS 的打包（不保證支援）；Windows、Linux 的 ARM64
  - Flatpak、.deb，以及 winget、Scoop 等套件庫：1.0 之後視需要
  - 程式碼簽章（待確認問題 6）；檢查更新與自動更新（程式不連網路）
  - 6.3 的其他項目（更多語言、介面與效能的最佳化、經營社群）：日常試用後再排

## 設計重點

1. **正式的檔案由 CI 建置**：乾淨的環境、每次相同；本機的建置會在執行檔與 PDB 中記著原始碼與 PDB 的完整路徑（含使用者名稱）。新增 `release.yml`：手動執行時產生全部的檔案（給驗收），推送 `v*` 的 tag 時另外建立 GitHub Release 的草稿，由負責人確認後發布
2. **發布的檔案**（以 1.0.0 為例）：`Tsuzuku-1.0.0-windows-x64-setup.exe`、`Tsuzuku-1.0.0-windows-x64-portable.zip`、`Tsuzuku-1.0.0-x86_64.AppImage`、兩個平台的除錯符號、`SHA256SUMS.txt`
3. **Windows 的部署**：以 CMake 的 `install()` 把程式、vcpkg 的 DLL 與授權檔放到一個資料夾，再以 windeployqt 加上 Qt，排除用不到的外掛（TLS（M6-R3）、軟體算繪的 OpenGL 等）。VC++ 執行階段的 DLL 放在程式旁（Microsoft 允許隨程式散布），可攜版在沒有安裝執行階段的電腦也能執行。安裝檔與可攜版是同一份檔案，可攜版多一個 `portable.ini`
4. **檔案關聯的限制**：Windows 10、11 不讓程式自己變成預設的開啟程式。安裝時勾選的副檔名，是把 Tsuzuku 登記為可以開啟的程式（出現在「開啟檔案」的清單與「預設應用程式」中），由使用者選擇（Windows 第一次開啟時會詢問）。資料夾的右鍵選單在 Windows 11 位於「顯示更多選項」之下（要出現在第一層，需要有簽章的套件，不做）
5. **只開一個視窗**：安裝版與開發中的建置使用相同的資料位置，同時執行時，開啟的路徑會交給先開的那一個（照設計，同「只開一個視窗」）；驗收時先關閉開發的建置
6. **安裝檔在 CI 中試裝**：在 CI 的 Windows 環境中無人值守地安裝（只為目前的使用者）、檢查檔案與登錄、以 `--screenshot` 開啟測試資料、解除安裝並確認清乾淨，不在你的電腦上試裝。AppImage 在 CI 的 Ubuntu 以 Xvfb 試開
7. **除錯符號**：Windows 保存 `tsuzuku.exe` 與 vcpkg 的 DLL 的 PDB（Qt 的由 Qt 官方提供）；Linux 以 `objcopy` 把除錯資訊分到 `.debug` 檔，AppImage 中的程式不含除錯資訊。BUILD.md 加上分析使用者的當機傾印的步驟
8. **第三方的授權說明自動產生**：由 vcpkg 安裝的各套件的授權檔（`share/<套件>/copyright`）、Qt 的授權與 `third_party/` 組成，打包時產生，不手抄；測試確認每個連結的套件都在其中
9. **版本**：交付時改為 1.0.0；階段驗收通過後 tag `v1.0.0`，再改為下一版（1.1.0，第七階段）

## 畫面

- **程式的圖示**（待確認問題 2）：從 16 像素（檔案總管的清單、工作列的小圖示）到 256 像素都要看得出來；選定後做成 Windows 的 .ico（16–256 像素）與 Linux 的 SVG、PNG
- **「關於」**：標題下加一行授權，與「第三方授權」的連結（開啟隨程式的檔案）；計畫確認後以截圖確認
- **安裝程式**：工具的標準畫面（語言照 Windows 的顯示語言，正體中文或英文），不另外設計

## 工作項目

- [x] 1. **程式的圖示與版本資訊**：候選的圖示（計畫確認後先請你選）；Windows 的 .ico、版本資源（檔案內容的「詳細資料」）與視窗的圖示；Linux 的圖示（測試：視窗有圖示、資源中有各個尺寸）
- [x] 2. **授權**：LICENSE、第三方的授權說明（打包時產生）、「關於」的授權連結（測試：說明中有每個連結的 vcpkg 套件與 Qt；連結開啟對的檔案）
- [x] 3. **Windows 的部署與可攜版**：`install()` 規則、windeployqt 的選項（排除 TLS 等，M6-R3）、VC++ 執行階段、可攜版 ZIP、打包的腳本（測試：打包的資料夾中沒有 TLS 外掛、有授權檔；從打包的資料夾以 `--screenshot` 開啟測試資料）
- [x] 4. **Windows 的安裝檔**：安裝位置、開始功能表、檔案關聯、資料夾的右鍵選單、桌面捷徑、升級時處理執行中的程式、解除安裝（測試：CI 中無人值守地安裝、檢查登錄、解除安裝後清乾淨）
- [x] 5. **Linux 的 AppImage**：`install()` 規則、.desktop 檔、圖示、`setDesktopFileName()`（M19-R2）、linuxdeploy 與 appimagetool（靜態的 runtime，不需要 libfuse2）、打包的腳本（測試：app_id 與 .desktop 檔一致的單元測試；在 WSL 與 CI 以 Xvfb 試開 AppImage）
- [x] 6. **除錯符號**：Windows 的 PDB、Linux 的 `.debug`；BUILD.md 的當機傾印分析（確認：以 `--crash` 產生的傾印，用保存的 PDB 看得到函式名稱與行號）
- [x] 7. **自動打包與發布**：`release.yml`（手動執行時的檔案、tag 時的 Release 草稿、SHA-256）；手動執行一次，給驗收
- [x] 8. **使用者文件**：README、使用手冊、貢獻指南、更新說明（1.0.0）、issue 的範本；截圖以測試資料產生
- [x] 9. **發布前的檢查**：相依套件的安全公告（要更新時再問你）；`TSUZUKU_WARNINGS_AS_ERRORS`（預設開啟）；版本改為 1.0.0
- [x] 10. **文件與階段驗收的準備**：project_plan（打包、授權、文件計畫）、BUILD.md（打包、發布、當機傾印）、development_process（發布的步驟）、roadmap；第六階段交付項目的對照、回歸檢查清單；驗收清單

## 驗收清單

命令以 PowerShell 的寫法。檔案用 CI 的發布流程做出的（連結在驗收說明）：在那次執行的頁面下載 `windows` 與 `linux` 兩個 artifact（ZIP），解壓縮。測試資料是 `$env:TEMP\tsuzuku-test`（回歸檢查的準備 2）；第 7 項的 Linux 版用 WSL 中的複本 `~/tsuzuku-test`。

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 先關閉開發的建置。執行 `Tsuzuku-1.0.0-windows-x64-setup.exe`，選「只為我安裝」，看每一頁的預設，安裝 | 第一次執行可能出現「Windows 已保護您的電腦」（沒有簽章：其他資訊 → 仍要執行）；不需要系統管理員；畫面是正體中文；預設勾選圖片、漫畫的壓縮檔與資料夾的右鍵選單，不勾一般的壓縮檔與桌面捷徑；裝在 `%LOCALAPPDATA%\Programs\Tsuzuku`；開始功能表有 Tsuzuku，圖示是紅色的「つ」 | 通過（2026-11-30）：出現 SmartScreen 的警告，如預期 |
| 2 | 在檔案總管：資料夾 `volumes\第01卷` 按右鍵「以 Tsuzuku 開啟」；`archives` 中的一個 `.cbz` 按右鍵「開啟檔案」，選 Tsuzuku；一張 `.jpg` 也是 | 都開啟在安裝版（照設定的模式）；Tsuzuku 開著時，交給開著的視窗 | 通過（2026-11-30） |
| 3 | 「說明」→「關於 Tsuzuku」，按「授權條款」「第三方軟體」 | 版本 1.0.0；以文字編輯器開啟 `LICENSE.txt` 與 `THIRD-PARTY-NOTICES.txt` | 通過（2026-11-30） |
| 4 | 工作管理員的「詳細資料」看 `tsuzuku.exe` 的描述；檔案總管中 `tsuzuku.exe` 的「內容」→「詳細資料」 | 描述是 Tsuzuku；版本 1.0.0、著作權 terry0174；工作列與視窗的圖示是「つ」 | 通過（2026-11-30） |
| 5 | Tsuzuku 開著時，再執行一次安裝檔 | 安裝程式提示要關閉 Tsuzuku，關閉後完成安裝（升級） | 通過（2026-11-30） |
| 6 | 可攜版：`Tsuzuku-1.0.0-windows-x64-portable.zip` 解壓縮到任意資料夾，執行其中的 `tsuzuku.exe`，開啟測試資料；「關於」看資料的位置 | 第一次執行可能出現「Windows 已保護您的電腦」（同第 1 項）；資料在旁邊的 `data` 資料夾，不寫入標準位置；可攜模式與安裝版同時開著時各自一個視窗 | 通過（2026-11-30） |
| 7 | Linux：AI 已把 AppImage 放在 WSL 的 `~/release`。`wsl -d Ubuntu-24.04 --cd "~/tsuzuku-test" -- ~/release/Tsuzuku-1.0.0-x86_64.AppImage volumes`，翻頁、開啟壓縮檔，看「關於」。測試資料用 M19 放在 Linux 的檔案系統的複本：WSL 讀 Windows 的磁碟很慢（M20-02） | 在 WSLg 正常顯示，中文介面；工作列的圖示與名稱是 Tsuzuku；版本 1.0.0 | 通過（2026-11-30）：負責人以交付時的指令（`/mnt/c` 的測試資料）操作，提出 M20-01～03（見驗收紀錄） |
| 8 | README（英文與中文）、使用手冊、貢獻指南、更新說明（GitHub 上看，或在 repo 中） | 內容正確、看得懂；截圖正常 | 通過（2026-11-30） |
| 9 | 第六階段的回歸檢查 R1–R26（見「第六階段的階段驗收」），用安裝版 | 全部通過 | 通過（2026-11-30） |
| 10 | 以安裝版閱讀自己的收藏幾天（6.1-5 的使用者測試） | 與開發的建置相同 | 通過（2026-11-30） |
| 11 | 最後解除安裝（「設定」→「應用程式」） | 程式與開始功能表的捷徑移除，右鍵選單沒有「以 Tsuzuku 開啟」；設定、書籤與閱讀歷史保留（`%LOCALAPPDATA%\Tsuzuku`、`%APPDATA%\Tsuzuku`）。要繼續用安裝版的話，再安裝一次 | 通過（2026-11-30） |
| 12 | CI 與發布流程（AI 交付前執行，連結在驗收說明） | 全部通過 | 通過（交付前：CI `ec96aa2` 46348984557、發布流程 `331e73b` 46346840127） |

## 待確認問題

1. **授權**（repo 已公開，沒有授權檔時，別人不能合法地使用或散布）：
   - A. GPLv3，寫成「第 3 版或之後的版本」（**建議**，project_plan 的建議：衍生的程式也要開源；與 Qt 的 LGPLv3、其他 BSD 類的函式庫都相容）
   - B. MIT（最寬鬆，別人可以拿去做不開源的程式）
2. **程式的圖示**：
   - A. AI 畫 3 個方向的候選（例如「つづく」的「つ」、翻開的漫畫、頁角捲起的書頁），以 16、32、256 像素的截圖給你選，選定後再調整（**建議**）
   - B. 你提供圖示
3. **Windows 的安裝程式**（project_plan 寫的是 NSIS 或 WiX）：
   - A. Inno Setup 7（**建議**）：免費、腳本簡單；「只為我安裝」不需要系統管理員；勾選關聯的副檔名、資料夾的右鍵選單、桌面捷徑是內建的功能；VS Code、Git for Windows 的安裝檔都用它；據 7.0.2 的更新說明有官方的正體中文（實作時確認）。6.5 起請商業使用者購買授權，開源的免費程式不受影響
   - B. NSIS：免費；腳本較低階，「只為我安裝」、檔案關聯要自己寫的較多
   - C. WiX（MSI）：企業以群組原則部署方便；較複雜；v6 起營收超過門檻的使用者要付開源維護費，v7 要明確同意 EULA
   - 選 A 時，在你的電腦安裝 Inno Setup（winget），AI 建置安裝檔用；試裝在 CI（設計重點 6）
4. **Windows 安裝檔的預設**（project_plan：可以勾選要關聯的副檔名，`.zip` 預設不勾）：
   - A. 安裝給「只有我」（預設，不需要系統管理員）或「所有使用者」；圖片（JPEG、PNG、GIF、WebP、AVIF、JPEG XL、TIFF、BMP）與漫畫壓縮檔（`.cbz`、`.cbr`、`.cb7`、`.cbt`）預設勾，一般的壓縮檔（`.zip`、`.rar`、`.7z`、`.tar`）預設不勾；資料夾的右鍵選單「以 Tsuzuku 開啟」預設勾；桌面捷徑預設不勾；解除安裝時保留設定、書籤與記錄（使用手冊寫出位置）（**建議**）
   - B. 同 A，但一般的壓縮檔只有 `.zip` 預設不勾（照 project_plan 的字面）
   - C. 不關聯副檔名，只有資料夾的右鍵選單
5. **Linux**：
   - 格式：AppImage（**建議**，project_plan 寫的兩個之一：一個檔案、內含 Qt，下載就能執行，靜態的 runtime 不必另外安裝 libfuse2）。Flatpak 有沙箱，開啟任意的資料夾要開放檔案權限，上 Flathub 要審核，1.0 之後視需要
   - 最舊的發行版：
     - A. 在 Ubuntu 22.04 建置（CI），照 project_plan 支援 Ubuntu 22.04、Debian 12 以上（**建議**）：在最舊的環境建置，之後的版本都能執行。要以 GCC 12 編譯（目前是 GCC 13），有錯誤在這個節點修正；AI 在 WSL（24.04）做打包的步驟，不另外安裝 22.04
     - B. 在 Ubuntu 24.04 建置（與 WSL、CI 相同）：Ubuntu 24.04 以上可以執行；Ubuntu 22.04 不能；Debian 12（glibc 2.36）目前可以，但程式用到較新的函式時就不行，不保證。project_plan 的支援清單改為 Ubuntu 24.04 以上等
   - app ID：`io.github.terry0174.Tsuzuku`（照 repo 的網址，.desktop 檔與 Wayland 用；定了之後不改）
6. **程式碼簽章**（沒有簽章時，第一次執行下載的安裝檔，Windows 的 SmartScreen 會顯示「Windows 已保護您的電腦」，要按「其他資訊」→「仍要執行」；防毒軟體也較容易誤判）：
   - A. 1.0 不簽章，使用手冊說明怎麼執行；1.0 之後申請 SignPath Foundation（**建議**：開源專案免費；條件是 OSI 認可的授權、由 CI 從公開的原始碼自動建置、所有成員以兩步驟驗證登入；發行者顯示為 SignPath Foundation）
   - B. 購買程式碼簽章憑證：每年數百美元，金鑰要放在硬體或雲端的 HSM
   - C. 不簽章，之後也不申請
7. **使用者文件**：
   - 範圍：README（介紹、截圖、下載與安裝、建置）、使用手冊（安裝、開啟方式、三種模式、快速鍵、設定、可攜模式、記錄檔與當機傾印、回報錯誤、常見問題）、貢獻指南、更新說明。文件計畫中的 ARCHITECTURE.md、API.md 不另外寫：架構在 project_plan，Tsuzuku 沒有給其他程式用的 API（**建議**）
   - 語言：
     - A. 正體中文與英文各一份（**建議**：介面有這兩種語言；repo 公開，英文的使用者也看得懂）
     - B. 只有正體中文（與開發文件相同）
     - C. 只有英文
8. **外部的參與**（貢獻指南的內容）：
   - A. 歡迎 issue（錯誤回報、建議；範本請附上版本與記錄檔）；PR 先開 issue 討論，由你決定（**建議**：程式由 AI 依節點開發，直接送來的 PR 會打亂流程）
   - B. 只收 issue
   - C. 一般的開源流程，歡迎 PR
9. **節點的大小**：
   - A. 一個節點（**建議**：工作項目多，但大多是腳本與文件）
   - B. 拆成 M20 打包（工作項目 1–7、9）與 M20.5 文件與發布（8、10 與階段驗收）

負責人（2026-11-29）：1–9 都照建議。問題 5 負責人問到「需要 glibc 2.36」是不是無法在 Ubuntu 24.04 以上執行：相反，24.04 以上可以，不能執行的是較舊的 22.04；現況與問題 5 的寫法改清楚。

## 實作時的決定

1. **程式的圖示**（工作項目 1，負責人從三個候選選 A）：紅色圓角方塊（上下漸層 `#E8573A`–`#C83C22`）中白色的「つ」，以線條畫成，不用字型。一份 SVG（`resources/icons/tsuzuku.svg`）用在所有大小：16 像素也看得出來，不另畫簡化的版本。視窗的圖示以畫介面圖示的同一個方式畫（`AppIcon()`，SVG 中沒有 `currentColor` 時保持自己的顏色），每個大小各畫一次，不必多部署 Qt 的 SVG 圖示外掛
2. **Windows 的 .ico 由 SVG 產生並 commit**：同測試圖片集的做法，以開發工具 `tsuzuku-make-icons`（`tools/make-icons`）產生，建置時不必執行工具；`test_MakeIcons` 檢查 .ico 的每個大小與 SVG 畫出來的相同（容許邊緣差 4，其他平台的繪製可能有些微差異）。大小：16、20、24、32、40、48、64（100%–200% 的小圖示與大圖示）以 32 位元的點陣圖存，256（檔案總管最大的檢視）以 PNG 存，與 Windows 本身的圖示相同
3. **版本資訊**：檔案描述與產品名稱都是「Tsuzuku」（工作管理員顯示檔案描述）；版本取自 CMake 的 `project()`；著作權寫「Copyright (C) 2026 terry0174」（repo 的擁有者在 GitHub 的名稱，交付時請負責人確認）。`.rc` 只用 ASCII：rc.exe 以系統的字碼頁讀取
4. **第三方的授權說明由 Qt 的 SBOM 與 vcpkg 產生**（工作項目 2）：開發工具 `tsuzuku-make-notices` 在打包時產生 `THIRD-PARTY-NOTICES.txt`。Qt 以 LGPLv3 使用：附上全文與這個版本的原始碼的下載位置（`download.qt.io/archive/qt/6.12/6.12.0/single/`，確認存在）。Qt 內含的第三方程式碼（Windows 51 個：zlib、libpng、libjpeg、PCRE2、HarfBuzz、FreeType、libtiff 等）取自 Qt 6.12 安裝的 SBOM（`<Qt>/sbom/<模組>-6.12.0.spdx.json`，官方安裝程式與 aqtinstall 都有）中 qtbase、qtsvg、qtimageformats（Linux 加上 qtwayland）的附帶與內建的程式碼，略過 Qt 建置用的工具、Qt Test 與 SQLite 外掛；SBOM 只寫授權的識別碼，全文放在 `resources/licenses`（GNU 的 LGPLv3 與 SPDX License List 的 19 種），授權有選擇時（FTL OR GPL-2.0-only）取第一個；Qt 自訂的授權（`LicenseRef-`）用 SBOM 中的全文。vcpkg 的套件取自各套件的 `copyright` 檔（已含授權的全文），略過建置用的工具（`vcpkg-*`、pkgconf）；版本去掉 port 的修訂（`3.2.1#1`）。`third_party/` 的 stb_image_resize2 列在 `third_party/notices.json`。缺少全文時工具失敗，不會產生不完整的說明；`test_MakeNotices` 以這次建置的 Qt 與 vcpkg 產生一次，更新 Qt 之後缺的會在測試中發現。產生的說明約 480 KB（多是各套件的授權全文）
5. **「關於」的授權**（工作項目 2）：標題下一行「以 GNU GPL 第 3 版或之後的版本授權」，打包的版本接著「授權條款」「第三方軟體」兩個連結，以系統的文字編輯器開啟隨程式的檔案（Windows 在執行檔旁，Linux 的 AppImage 在 `../share/doc/tsuzuku`）；沒有打包的建置沒有這兩個檔案，只有文字。一行放不下時換行，對話框的高度加上這一行的高度，報告的空間不變：系統的字體 640×440 → 640×461，32 點 640×556（中文 2 行）、640×611（英文 3 行），報告仍有 5 行。原本計畫寫「第三方授權」，連結改為「第三方軟體」：說明的內容是軟體與它們的授權
6. **Windows 的部署**（工作項目 3）：`cmake --install`（`cmake/Install.cmake`）就做出完整的資料夾：程式、vcpkg 的 DLL（不含建置用的 pkgconf）、VC++ 執行階段（CMake 的 `InstallRequiredSystemLibraries`，放在程式旁；Windows 10 起內建 UCRT）、windeployqt 加上 Qt、`LICENSE.txt`。windeployqt 不放：TLS 與網路資訊（M6-R3）、觸控（`generic`）、軟體算繪的 OpenGL 與 D3D、DXC 的著色器編譯器（程式只用 Qt Widgets 的一般繪製；共約 41 MB）；Qt 的翻譯只有正體中文。打包的腳本（`scripts\build.cmd package`，`scripts/package-windows.ps1`）接著產生授權說明，再自我檢查：必要的檔案、排除的與除錯檔，並在可攜模式下以 `--screenshot` 開啟測試圖片，PATH 只有 Windows 的系統資料夾，確認在沒有開發環境的電腦也能執行。只接受 Release 的建置。計畫寫的「打包的資料夾中沒有 TLS 外掛、有授權檔」「從打包的資料夾以 `--screenshot` 開啟」的測試，因此做在腳本中（打包時與 CI 都會執行），不是單元測試
7. **Windows 的安裝檔**（工作項目 4）：Inno Setup 7（負責人的電腦以 winget 只為目前的使用者安裝 7.1.1，沒有 UAC；官方的正體中文已有 `ChineseTraditional.isl`，確認了待確認問題 3 的說法）。`resources/windows/installer.iss`：AppId 固定（`4DADED65-…`）；預設只為目前的使用者，開始時可以改為所有使用者（登錄寫在 `HKA`：所有使用者時是 HKLM）；只有一個開始功能表的捷徑，不建資料夾；最低 Windows 10 1809（Qt 6）；安裝畫面的語言照 Windows 的顯示語言（英文、正體中文）；最後可以勾選「啟動 Tsuzuku」。檔案關聯：每一種登記在 `OpenWithProgids` 與「預設應用程式」（`Capabilities`、`RegisteredApplications`），分成圖片（`Tsuzuku.Image`）、漫畫的壓縮檔（`Tsuzuku.Comic`）、其他壓縮檔（`Tsuzuku.Archive`）三類，程式讀得了的類型另外全部列在「開啟檔案」的 `Applications\tsuzuku.exe\SupportedTypes`（不論勾選）。資料夾的右鍵選單是 `Directory\shell`（只在資料夾上，不在資料夾的空白處）。升級與解除安裝時以 Restart Manager 關閉執行中的 Tsuzuku（`CloseApplications`），解除安裝時刪除程式與登錄，保留設定、書籤與記錄（在使用者的資料夾，安裝檔不碰）。不顯示授權（GPL 不需要同意）
8. **打包的輸出每次一個資料夾**（工作項目 4）：`build\<preset>\package\<時間>`。開發的電腦上，上一次輸出的文字檔、截圖與 ZIP 會被其他程式（應該是索引服務或防毒軟體）開著幾分鐘，刪不掉時不能讓打包失敗；之前的輸出只嘗試刪除，刪不掉的留到下次。CI 以 `-OutDir` 指定固定的位置
9. **程式的 app ID**（工作項目 5，M19-R2）：`core/AppIdentity`：`kAppId`（`io.github.terry0174.Tsuzuku`）與 `SetAppIdentity()`（程式名稱、版本、`setDesktopFileName()`），取代 `main()` 中原本的兩行。.desktop 檔（`resources/linux`）：名稱、分類（Graphics、Viewer）、正體中文的說明，`Exec=tsuzuku %F`；類型列出程式讀得了的全部（圖片、漫畫與一般的壓縮檔）；不列資料夾（`inode/directory`）：交付前的程式碼審查指出，列了它的程式在沒有設定預設的桌面（Xfce、LXQt 等）可能變成開啟所有資料夾的程式，取代檔案管理員（VS Code 發生過），原本為了「漫畫常是資料夾」而列。`test_AppIdentity` 以副檔名與 MIME 類型的對照表檢查（Windows 上 Qt 內建的 MIME 資料庫不認得漫畫的壓縮檔，不能用它判斷）
10. **Linux 的 AppImage**（工作項目 5）：`scripts/package-linux.sh`。工具固定版本並檢查 SHA-256：linuxdeploy `1-alpha-20251107-1`、linuxdeploy-plugin-qt `1-alpha-20250213-1`、appimagetool `1.9.1`、靜態的 runtime `20251108`（系統不必有 libfuse2；工具本身以 `APPIMAGE_EXTRACT_AND_RUN` 執行，CI 的容器、WSL 不必有 FUSE）。Qt 6.10 起 Wayland 只有一個平台外掛（`libqwayland.so`，`EXTRA_PLATFORM_PLUGINS`）；Wayland 的殼層、外框（GNOME 樣式，M19 決定 17）與圖形的外掛 linuxdeploy 不會自己放，複製進去再補上它們需要的函式庫（Qt D-Bus 等）。不保留：TLS、網路資訊、觸控的外掛（同 Windows）；Qt 外掛的啟動設定把 GNOME、Xfce 上的平台主題設為 gtk2（Qt 6 沒有，深淺色就不照桌面），內容清空（AppRun 指名執行它，刪掉會無法啟動）。Qt 的翻譯：只留正體中文，`qtbase_zh_TW.qm` 做成程式載入的 `qt_zh_TW.qm`（windeployqt 在 Windows 上也是合成一個）。授權說明另外加上 Qt 附帶的 ICU 73.2（`resources/licenses/ICU-73.txt`）與 linuxdeploy 加入的系統函式庫（以 `dpkg -S` 找到套件，附上它的 `copyright` 檔與版本）。開啟測試在 Xvfb 上以中文執行，檢查記錄中有中文介面、沒有「找不到 Qt 的翻譯」
11. **除錯符號**（工作項目 6）：Windows 是程式與 vcpkg 的 DLL 的 PDB（不含建置用的 pkgconf；Qt 的由 Qt 提供，安裝 Qt 時選「Debug Information Files」），打包成 `…-windows-x64-symbols.zip`；程式的 PDB 的位置由 CMake 寫進 `package-info.json`（`TARGET_PDB_FILE`）。Linux 以 `objcopy` 把程式的除錯資訊分到 `tsuzuku.debug`（含靜態連結的 vcpkg 的函式庫），程式去掉除錯資訊並記著它的名稱（`--add-gnu-debuglink`）與 build ID，打包成 `…-x86_64-symbols.tar.xz`；腳本以 `addr2line` 確認 `main()` 對得到 `src/main.cpp` 的行。都隨 GitHub Release 發布（公開；不含私人資訊：正式版由 CI 建置，記著的路徑是 CI 的）
12. **發布流程**（工作項目 7）：`.github/workflows/release.yml`，三個工作：Windows（`windows-2025`；以 winget 安裝 Inno Setup 7，打包後以 `scripts/test-windows-installer.ps1` 試裝）、Linux（`ubuntu-22.04`、GCC 12；`MAX_GLIBC=2.35`）、在 `ubuntu-24.04` 試開 22.04 做的 AppImage。手動執行時，檔案是這次執行的 artifact（給驗收）；推送 `v*` 的 tag 時另外建立 GitHub Release 的草稿：tag 與 `CMakeLists.txt` 的版本不同時失敗，說明取自 `CHANGELOG.md` 該版本的段落，附上 `SHA256SUMS.txt`，由負責人確認後發布。手動執行需要流程已在預設的分支（main）上，否則 `gh workflow run` 回 404：在節點分支上以 `test-release-<編號>` 的 tag 試跑（只產生 artifact，不建立 Release），跑完刪除 tag
13. **Linux 的程式不相依 `libOpenGL.so.0`**（第一次的發布流程發現）：22.04 做的 AppImage 在 24.04 無法啟動，缺 `libOpenGL.so.0`。程式本身不用 OpenGL，但 Qt 的 CMake 設定（FindOpenGL 預設的 GLVND）把 `libOpenGL.so` 與 `libGLX.so` 連結進程式；Ubuntu 的 GCC 預設 `--as-needed`，仍留著它們：它們解析了 Qt6Gui 的 GL 符號，而不在 Qt6Gui 自己的相依中。`libOpenGL.so.0`（libopengl0）不是每個系統都有，AppImage 照慣例也不帶 OpenGL 的函式庫（要用系統的驅動程式）。改為 `OpenGL_GL_PREFERENCE=LEGACY`（只在 Linux）：程式不再直接相依 GL 的函式庫，Qt 的函式庫照舊用 `libGL.so.1`（桌面都有 Mesa）。打包的腳本檢查程式不需要 `libOpenGL.so.0`、`libGLX.so.0`；24.04 的試開安裝桌面本來就有的 `libgl1`、`libegl1`，不裝 libopengl0
14. **只用 Inno Setup 7**（第一次的發布流程發現）：CI 的 Windows 預先裝有 Inno Setup 6，在 PATH 上；打包的腳本原本先找 PATH，用了 6，6 沒有正體中文的語言檔。改為只找 Inno Setup 7 的安裝位置（目前的使用者、所有使用者），不用 PATH 上的 `ISCC.exe`（它的檔案版本是 0.0.0.0，看不出是哪一版）
15. **使用者文件**（工作項目 8）：英文與正體中文各一份，互相連結：`README.md` 與 `README.zh-TW.md`（介紹、截圖、下載、建置、開發方式、授權）、`docs/USER_GUIDE.md` 與 `.zh-TW.md`（安裝、開啟方式、三種模式、書籤與閱讀歷史、快速鍵、設定、資料的位置、回報問題、常見問題；介面的名稱照翻譯檔）、`CONTRIBUTING.md` 與 `.zh-TW.md`（待確認問題 8 的 A：歡迎 issue，PR 先開 issue 討論；提醒記錄檔、「關於」的資料夾路徑與傾印檔中的私人資訊，不要附上沒有權利分享的漫畫）。`CHANGELOG.md` 一個檔案中兩種語言；版本的標題寫 `## <版本>`，不寫日期（GitHub Release 有日期，發布時不必再改檔案）。issue 的範本是 GitHub 的表單（`.github/ISSUE_TEMPLATE`），英文與中文並列：錯誤回報（版本必填，貼上「關於」的內容；記錄檔、檔案）與建議；不能開空白的 issue，改連到使用手冊；標籤用 GitHub 預設的 `bug`、`enhancement`。BUILD.md 等開發的文件維持中文，英文的文件註明
16. **README 的截圖由腳本產生**（工作項目 8）：`scripts/make-screenshots.sh`（Linux、WSL）。開發工具 `tsuzuku-make-test-images --demo` 畫 15 卷不存在的漫畫（彩色的封面、灰階的分格、網點、集中線、直排的對話框；只用圖形不用字型，每次相同，沒有第三方的內容）；放在 `~/Manga` 與 `~/漫畫`（位址列顯示路徑；WSL 的使用者是 `tsuzuku`，不含個人的名稱；已經存在時拒絕執行，結束時刪除），5 個資料夾、10 個 `.cbz`；設定與閱讀歷史寫在暫存資料夾（`XDG_*`），第 3 卷讀到第 13 頁；檔案的時間固定，以 UTC 顯示。以 Xvfb 截取縮圖模式與預覽模式的雙頁（由右往左），英文與中文各兩張（`docs/images`），預設的視窗大小（1200×800）與深色。字型是 Linux 的（英文 DejaVu Sans、中文 Noto Sans CJK），與 Windows 的略有不同
17. **Qt 更新到 6.12.1**（工作項目 9，負責人 2026-11-30 決定）：6.12.1（2026-11-23）修正 17 個 CVE，我們附帶的 qtbase 5 個、qtsvg 2 個（4 個還沒公開內容），qtbase 另外修正 BMP、GIF 解碼的記憶體問題，我們以 Qt 讀這兩種格式。同一個 LTS 的修正版，程式不必改。負責人以 Maintenance Tool 安裝，元件與 6.12.0 相同（MSVC 2022 64-bit、Qt Image Formats 等）；比 6.12.0 少的 `d3dcompiler_47.dll` 打包時本來就排除。CI（`ci.yml`、`release.yml`）、WSL（`wsl-setup.sh` 以 aqtinstall 安裝）、BUILD.md、CLAUDE.md 都改為 6.12.1。第三方授權說明照 6.12.1 的 SBOM 產生（Qt 內含的 FreeType 2.15.0、HarfBuzz 15.1.0、libpng 1.6.59、PCRE2 10.49 等，qtsvg 新增 xsvg 0.2.1，授權全文都有），LGPL 的原始碼位置 `download.qt.io/archive/qt/6.12/6.12.1/single/` 確認存在
18. **相依套件的安全公告**（工作項目 9）：比對 M18.4（11-27）之後的（工作紀錄 2026-11-30）。vcpkg 的 17 個套件沒有影響我們的版本的新公告。libarchive 與 libzip 上游已修正、還沒發布的問題（沒有 CVE），負責人決定等上游發布（待處理清單 M20-R1）。兩者都是上游正式版的原始碼，我們的 overlay 只加上記憶體的上限（libarchive 的 `limit-dictionary.patch`、libzip 上游的建置選項 `LIMIT_LZMA_WINDOW`）與 vcpkg 的建置 patch，RAR5、TAR、ZIP 的目錄的程式是原版。影響：都沒有寫入記憶體；正常工具做出的檔案只可能遇到 RAR5 的（以 RAR 對 solid 壓縮檔以較小的字典追加檔案，少見；後面的頁解錯），其他三個要特製的檔案（列出時背景耗 CPU 數分鐘、內容錯誤、大量配置記憶體）。我們的程式：Qt 的解碼器以指定的格式呼叫並關閉自動偵測（使用者的檔案不會到 QtSvg），QRegularExpression 只有固定的樣式，libjpeg-turbo 沒有開快速升採樣，libarchive 只開 RAR、RAR5、7z、TAR

## 第六階段的階段驗收

M20 是第六階段的最後一個節點：M20 通過後進行階段驗收（development_process「階段驗收」），通過後 tag `v1.0.0`，發布 1.0.0（development_process「發布」）。交付項目的對照與回歸檢查清單在交付驗收前準備好（工作項目 10）；重新規劃與回顧在 M20 通過後，與回歸檢查的結果一起提出。

**結果**：2026-11-30 通過，tag `v1.0.0`；發布流程建立 GitHub Release 的草稿，由負責人確認後發布。交付項目 6 項全部達成；回歸檢查 R1–R26 負責人以安裝版走完，都通過（驗收紀錄 M20-01～M20-03 是第 7 項的 Linux 版提出的）；CI 以交付前的最終程式 `ec96aa2`（46348984557）為準，驗收時只改了文件。重新規劃與回顧在 tag 之後提出，負責人同意（見工作紀錄）。

### 交付項目的對照

project_plan「第六階段：測試與發布」的 6 項交付項目：

| # | 交付項目 | 節點 | 確認的方式與結果 |
|---|----------|------|------------------|
| 1 | 測試覆蓋率 >80% | M19.5 | M19.5 驗收通過（第 1 項）：行 92.8%、函式 97.1%（Linux，gcovr）；CI 的覆蓋率工作低於 80% 時失敗；M20 交付前的 CI：行 92.9%、函式 97.1%（46348984557） |
| 2 | 效能達標 | M19.5 | M19.5 驗收通過（第 5 項，與 MangaMeeyaCE、Honeyview 對照）：最後一頁、按住比兩者快；開啟、翻頁比 Honeyview 快，比 MangaMeeyaCE 慢（約 50–70、6–10 毫秒），負責人接受，日常試用後評估（待處理 M19.5-R1、R2）；結果寫在 project_plan 的成功指標 |
| 3 | Windows、Linux 的安裝檔，以及 Windows 可攜版 | M20 | 驗收清單第 1–6 項，用 CI 的發布流程做出的檔案；安裝檔在 CI 中安裝、開啟、解除安裝，AppImage 在 Ubuntu 22.04、24.04 開啟 |
| 4 | 完整文件 | M20 | 驗收清單第 8 項：README、使用手冊、貢獻指南、更新說明（英文與正體中文）；開發的文件（project_plan、BUILD.md、development_process）隨各節點更新 |
| 5 | 開源儲存庫 | M19、M20 | repo 在 2026-11-29 轉為公開（M19；私人資訊在 M20 規劃時檢查了全部的歷史）；M20 加上授權（GPLv3）、第三方的授權說明、貢獻指南與 issue 的範本 |
| 6 | 穩定的 1.0 版 | M20 | 驗收清單第 7 項（以安裝版閱讀自己的收藏幾天，6.1-5 的使用者測試）與下面的回歸檢查；CI 全部通過 |

第六階段另外的工作項目（6.1-2 Linux 的實際執行測試、6.1-3 記憶體洩漏檢測、6.1-6 修正錯誤）在 M19、M19.5 驗收通過。

### 回歸檢查

從之前各節點的驗收清單中，挑出第六階段可能影響的部分：
- M19：系統記憶體不足時快取讓出空間；拖曳圖改為畫在主視窗內（各平台，M19 的決定 16）；各平台的修正
- M19.5：啟動時視窗直接出現、以最大化啟動時第一頁整張讀入、改變大小時立刻縮放；縮圖模式畫系統圖示的格子；切換資料夾時在背景釋放頁面快取
- M20：安裝版（CI 建置的 Release）；程式的圖示與版本；「關於」的授權

第五階段的回歸檢查（M18.5 的 R1–R22）涵蓋了之前的主要功能，這次照樣走一遍，再加上第六階段的 R23–R26（書籤的匯入選到資料夾時的訊息很難從檔案對話框操作到，由單元測試確認）。全部以**安裝版**操作（驗收清單第 1 項安裝的 1.0.0），同時確認發布的檔案。

準備：
1. 先關閉開發的建置；驗收清單第 1 項已經安裝 1.0.0。下面的 `$t` 是安裝版的程式：`$t = "$env:LOCALAPPDATA\Programs\Tsuzuku\tsuzuku.exe"`
2. 測試資料：`powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1 -Memory`（重新產生 `$env:TEMP\tsuzuku-test`；要安裝 7-Zip）。R17 會移動檔案，先複製一份：`Copy-Item -Recurse "$env:TEMP\tsuzuku-test\volumes" "$env:TEMP\tsuzuku-test\拖曳"`
3. 雙頁開著的話，按 D 回到單頁；字體大小是「依系統」；「通用」的「開啟資料夾」是預覽模式（預設）

| # | 來源 | 操作 | 預期結果 | 結果 |
|---|------|------|----------|------|
| R1 | M7-1、2；M14-23 | `& $t "$env:TEMP\tsuzuku-test\volumes\第01卷"`；按 →、←、Space、Home、End | 直接以預覽模式顯示第一張，「符合視窗」一次顯示一頁；翻頁正常；狀態列顯示頁碼、檔名與縮放比例 | 通過 |
| R2 | M8-1、2、7 | `& $t "$env:TEMP\tsuzuku-test\1000-images\0001.jpg"`，按 F12 後以一般的速度翻 20 頁；再連續翻 300 頁後看工作管理員 | 翻頁延遲在 100 毫秒以內，來源是快取；記憶體約 300 MB 以內 | 通過 |
| R3 | M7-6、8、9、11；M14-20 | 開啟 `sizes` 的 `tall.jpg`：按 M 切換顯示方式；Ctrl+=、Ctrl+-、R；翻到 `broken.jpg` | 五種顯示方式、縮放與旋轉正常；`broken.jpg` 顯示錯誤畫面，可以繼續翻頁 | 通過 |
| R4 | M7-12；M9.5-10～13；M14-11 | 開啟 `1000-images` 的第一張，拖曳頁面滑桿；按 Ctrl+G，輸入 500 後按 Enter；按 3，在閱讀模式再做一次 | 拖曳時一格一頁、顯示前後頁的縮圖，放開後前往；Ctrl+G 以鍵盤操作滑桿，Enter 前往第 500 頁；閱讀模式相同 | 通過 |
| R5 | M9-1～3；M17-1～3 | 開啟 `archives`，雙擊 `日文（Shift-JIS）.zip`，按 1 看檔名；開啟 `archives-m17`，逐一開啟 `RAR5.cbr`、`7z solid.cb7`、`TAR gzip.cbt`，從第一頁翻到最後一頁；再開啟 `RAR4 Shift-JIS.rar` | 封面與標示、檔名正確；每一頁正常顯示（RAR5-1～RAR5-5、M17-1～M17-10）；`RAR4 Shift-JIS.rar` 的名稱沒有亂碼 | 通過 |
| R6 | M17-5～8 | `archives-m17` 中開啟 `RAR 加密內容.cbr`、`RAR 加密檔名.rar`、`RAR4 solid.rar`、`7z 損毀.7z` | 加密的頁說明「已加密：不支援加密的 RAR」；加密檔名、RAR 4 以前的 solid、損毀的以錯誤畫面的版面說明原因 | 通過 |
| R7 | M17-15～18 | 開啟 `archive-pages.7z`，按住 → 連續翻頁；按 End、Home；按 D 從第一頁連續翻頁；在第 500 頁附近停 15 秒以上再按 → | 翻頁流暢；第一次 End 約 18 秒（左下角有載入中的圖樣），Home 很快；雙頁時翻頁流暢；停 15 秒後很快翻到下一頁 | 通過 |
| R8 | M12-2～5；M17-14 | 開啟 `animation\01 counter.gif`：按 P、.、,、]、[；再開啟 `archives-m17\7z 動畫.7z` 看 `01 counter.gif` | 暫停、逐格、速度正常；壓縮檔中的動畫照常播放 | 通過 |
| R9 | M16.5-5～7 | 以閱讀模式開啟 `animation`，慢慢捲動 | 畫面中央的動畫播放，其他的顯示第一格；換成新的中央的動畫時，原本的回到第一格 | 通過 |
| R10 | M16.5-1、2 | 縮圖模式開啟 `10000-files`；開啟 `1000-images\0001.jpg`，按住 → 連續翻頁 | 0.2 秒後左下角出現載入中的圖樣，列出後消失；讀取超過 0.2 秒時出現圖樣，翻到快取中的頁時不閃 | 通過 |
| R11 | M13-1～4、6 | 開啟 `double-page`（顯示第一張），按 D；按 → 到第 6 頁；到 `[13 14]` 按 Shift+D；拖曳頁面滑桿；最後按 D 回到單頁 | 封面單獨置中；兩頁相同高度、接得起來；跨頁圖單獨一組；位移一頁之後的組接得起來；滑桿一格一組 | 通過 |
| R12 | M11-3、5 | 開啟 `interpolation\chart.png`，按 I 五次；按 Ctrl+= 放大到 400%，拖曳到四個角落 | 右下角依序顯示五種演算法，畫質跟著變；拖曳時沒有錯位、接縫或閃爍 | 通過 |
| R13 | M14-21；M16.5-9 | `1000-images` 以閱讀模式開啟，按 F12，用滾輪連續捲動，按 End | 捲動流暢；記憶體在頁面快取的上限內 | 通過 |
| R14 | M5-1 | 在縮圖模式開啟 `1000-images`，捲動 | 看得到的縮圖在 1 秒內出現，捲動流暢 | 通過 |
| R15 | M16.6-1、5 | 縮圖模式開啟 `natural-sort`，按 Ctrl+F 輸入「1 巻」；開啟 `volumes\第01卷`，搜尋「00」按 Enter，再按 2、3、1 | 只剩「第１巻」「第１０巻」；預覽、閱讀模式中是全部的頁，回到縮圖模式時搜尋列與結果還在 | 通過 |
| R16 | M18-2、4、5、11、16 | 書籤列沒有顯示時按 Ctrl+Shift+B；開啟 `volumes` 按 ☆；開啟 `第01卷`，在閱讀模式看第 3 頁按 Ctrl+D，按「完成」；按書籤列的這兩個書籤；看「書籤」選單與書籤管理員；試完在書籤管理員刪除這兩個書籤 | 加入、開啟書籤正常（「第01卷 (3/10)」以閱讀模式開啟第 3 頁）；選單與管理員都列出它們 | 通過 |
| R17 | M18.3-2～4、8 | 縮圖模式開啟 `拖曳`（準備 2）：把「第02卷」拖到「第01卷」上，再按 Ctrl+Z；回到上一層，把 `拖曳` 拖到書籤列（試完刪除這個書籤） | 移進去，復原後回來；加入書籤 | 通過 |
| R18 | M6-2；M6.5-1、3、10 | 縮圖模式：在 `images` 的項目上與空白處按右鍵；選兩張圖片按 Ctrl+C，到 `covers` 中的一個資料夾按 Ctrl+V；看「編輯」選單，按 Ctrl+Z | 右鍵選單照舊；複製、貼上正常；「編輯」選單顯示可以復原的操作，Ctrl+Z 復原 | 通過 |
| R19 | M10-8、10 | 在 `sizes` 的 `tall.jpg` 按 Ctrl+I；再按 Ctrl+E | 圖片資訊列出格式、尺寸、解碼器與耗時；錯誤清單列出 `broken.jpg` | 通過 |
| R20 | M15-1、6；M16.5-10；M18.5 | 看設定的 9 個頁簽；「通用」的字體大小改為 24 點，關閉再開啟設定，看每一頁（捲到最後）；按「全部還原」→「取消」；最後字體大小改回「依系統」 | 每組有標題，勾選方塊左邊有標籤；24 點時對話框不超出螢幕，控制項跟著變大，每一頁的列都不重疊；「全部還原」先確認，取消時都不變 | 通過 |
| R21 | M18.4-2；M20 | 「說明」→「關於 Tsuzuku」 | 版本 1.0.0；Qt 6.12.1；函式庫的版本同 M18.4：dav1d 1.5.5、libjxl 0.13.0、libarchive 3.8.11 | 通過 |
| R22 | M11-10；M12-20；M13-13；M14-5；M18.5 | 記下目前的內插演算法、動畫的設定、閱讀方向與單頁或雙頁、閱讀模式的頁面寬度、「記憶體」的 solid 壓縮檔快取與解碼的記憶體，結束程式再開啟 | 都保留 | 通過 |
| R23 | M19.5 的決定 13–15 | 關閉 Tsuzuku，在檔案總管的 `volumes\第01卷` 上按右鍵「以 Tsuzuku 開啟」；把視窗最大化、還原，再拖曳視窗的邊改變大小 | 視窗直接出現（沒有淡入的動畫），第一頁很快以正確的大小畫出；最大化、還原時頁面立刻以新的大小顯示，拖曳時停下就重新縮放 | 通過 |
| R24 | M19.5 的決定 16（M18.5-R3） | 開啟 `1000-images\0001.jpg` 翻幾頁，按 Ctrl+→ 換到下一個資料夾，再按 Ctrl+← 回來；重複幾次 | 每次換資料夾第一頁很快出現，不卡頓 | 通過 |
| R25 | M19.5 的決定 17（M16.6-R1） | 縮圖模式開啟 `10000-files`，快速捲動到最後 | 格子的系統圖示照舊，捲動流暢 | 通過 |
| R26 | M19 的決定 16；M19-13 | 縮圖模式按住一卷拖曳，在縮圖上移動；移到書籤列，停在書籤的資料夾上等選單展開，移進選單；再移回縮圖；按 Esc | 拖曳圖在滑鼠下、半透明，跟著移動；在書籤列與選單上不顯示（以插入的橫線、反白表示位置），回到縮圖再出現；Esc 後沒有移動 | 通過 |

### CI

| 日期 | 程式 | 結果 |
|------|------|------|
| 2026-11-30 | M20 的節點分支 `331e73b`（46346832567） | Windows、macOS、Linux、覆蓋率、ASan、格式通過；模糊測試在設定時失敗：M20 的安裝規則安裝 `tsuzuku`，模糊測試的建置沒有它（`ec96aa2` 修正） |
| 2026-11-30 | M20 的最終程式 `ec96aa2`（46348984557） | 7 個工作全部通過（覆蓋率：行 92.9%、函式 97.1%） |
| 2026-11-30 | 發布流程 `331e73b`（46346840127，tag `test-release-3`，已刪除） | 全部通過：Windows 的打包與安裝檔的試裝，AppImage 在 22.04 建置、在 22.04 與 24.04（以 FUSE 掛載）開啟。給驗收的 1.0.0 |
| 2026-11-30 | tag `v1.0.0`（`0f78032`，46370861726） | 全部通過：重新建置全部的檔案，建立 GitHub Release 的草稿（5 個檔案與 `SHA256SUMS.txt`）；負責人確認後發布 |

## 驗收說明

**第一次交付（2026-11-30）**：

- **完成**：工作項目 1–10，含第六階段的階段驗收的準備（交付項目的對照、回歸檢查 R1–R26，見「第六階段的階段驗收」；tag `v1.0.0` 與發布在通過後）。Windows 全部 109 個測試執行檔通過（新增 `test_MakeIcons`、`test_WindowsResources`、`test_MakeNotices`、`test_WindowsInstaller`、`test_AppIdentity`），建置沒有警告，格式與 clang-cl 檢查通過；Linux（WSL）的 Debug、Release 沒有警告、108 個全部通過。CI：最終的程式 `ec96aa2`（46348984557）7 個工作全部通過：Windows、macOS、Linux、模糊測試、覆蓋率（行 92.9%、函式 97.1%）、ASan、格式（第一次的 `331e73b` 模糊測試在設定時失敗，見工作紀錄）
- **要驗收的檔案**：發布流程做出的 1.0.0（https://github.com/terry0174/tsuzuku/actions/runs/46346840127 ，`331e73b`；之後的 commit 只有模糊測試的建置設定與文件，打包的內容相同）：在那次執行的頁面下載 `windows` 與 `linux` 兩個 artifact。AppImage 也已放在 WSL 的 `~/release`（驗收清單第 7 項）
- **要驗收的**：驗收清單第 1–12 項；第 9 項是第六階段的回歸檢查 R1–R26，用安裝版
- **改了的既有測試**：沒有（main 上既有的 `test_AboutDialog`、`test_Icons` 只新增測試函式）。這個節點新增的 `test_AppIdentity` 在程式碼審查後改為檢查 .desktop 檔**沒有**列出資料夾（實作時的決定 9）
- **程式碼審查**：交付前以 `/code-review` 審查這個節點的全部修改，7 項：修正 5 項，1 項記進待處理清單（M20-R2），1 項不採用（`test_MakeNotices` 不略過），見工作紀錄（2026-11-30）
- **相依套件**：Qt 6.12.0 → 6.12.1（負責人決定，安全修正）；libarchive、libzip 上游已修正、還沒發布的問題等上游（待處理清單 M20-R1）
- **已知的限制**：沒有程式碼簽章（第一次執行時 SmartScreen 警告，使用手冊說明）；macOS 不發布；HEIC、有密碼的壓縮檔、分割的 RAR 不支援；Linux 的 AppImage 需要 glibc 2.35 以上
- **請負責人確認**：
  - 實作時的決定 1–18，特別是：9（.desktop 不列資料夾）、12（發布流程與 `test-release-*` 的試跑）、13（Linux 的程式不直接相依 OpenGL 的函式庫）、15、16（使用者文件與 README 的截圖）、17（Qt 6.12.1）
  - 著作權寫「Copyright (C) 2026 terry0174」（決定 3）
  - 待處理清單的 M20-R1（libarchive、libzip 等上游）、M20-R2（安裝檔重新安裝時取消勾選的關聯，建議下一個版本）
  - 建議（範圍以外）：開啟 GitHub 的「私下回報安全問題」，並加上 `SECURITY.md`

## 工作紀錄

### 2026-11-29

- 負責人：M19.5 通過，開始 M20
- 起點：main 的 `c74d77c`（M19.5 驗收通過），建立分支 `m20-packaging-release`；Windows 建置沒有警告，104 個測試全部通過
- 讀現況：roadmap 的 M20、project_plan 的 6.2、6.3、跨平台編譯設定、文件計畫、開源授權建議；程式的版本、部署與「關於」；CI；待處理清單 M6-R3、M19-R2 與 dev-notes 中 M20 的三項（程式碼簽章與防毒軟體的誤判、關閉「警告視為錯誤」的選項、發布前比對相依套件的安全公告）
- Linux：以 `objdump` 看 Qt 6.12 的函式庫與我們的 Release 需要的 glibc、libstdc++ 的版本（見現況）
- 公開前的私人資訊檢查：見現況
- 查工具的授權與 CI 的環境：Inno Setup（zlib 類的授權，6.5 起請商業使用者購買授權）、WiX（v6 起的開源維護費）、SignPath Foundation 的條件、AppImage 的靜態 runtime；CI 的 `windows-2025` 可能沒有預先安裝 Inno Setup（runner-images 的 issue），發布流程中自己安裝
- 負責人：待確認問題 1–9 都照建議，計畫定案；決定寫進 project_plan v3.07（開啟方式的檔案關聯、跨平台編譯設定、6.2、授權、文件計畫、風險評估）
- 工作項目 1：畫了三個方向的候選（SVG）：A「つ」（紅色的圓角方塊中白色的「つ」）、B 翻開的漫畫（藍色的封面、白色的頁與分格）、C 折起一角的漫畫頁（黑色的分格、斜的一格，由右往左讀，折起左下角，黃色）。以小程式用 Qt 的 SVG 繪製（同程式中 `QIcon` 的畫法）畫出 16、20、24、32、48、64、256 像素，淺色與深色的背景，16 與 32 另外放大 4 倍；比較圖在 `build/scratch/icons/M20-icon-candidates.png`（不進版控）
- 負責人選 A（「つ」）
- 工作項目 1 完成：`resources/icons/tsuzuku.svg`（候選 A）；`AppIcon()` 與 `main()` 設定所有視窗的圖示；開發工具 `tsuzuku-make-icons` 產生 `resources/windows/tsuzuku.ico`；`resources/windows/tsuzuku.rc.in`（圖示 `IDI_ICON1`、版本資訊）。測試：`test_MakeIcons`（新增 8 個：繪製、.ico 的目錄與遮罩、讀回、拒絕不是正方形或太大的、程式的 .ico 與 SVG 一致：產生 .ico 之前失敗）、`test_WindowsResources`（Windows，新增 3 個：版本、名稱、圖示的各個大小：加入 .rc 之前全部失敗）、`test_Icons` 加上 2 個（兩種主題下顏色相同、每個大小各畫一次）。以 PowerShell 從建好的 `tsuzuku.exe` 取出檔案總管看到的圖示與版本資訊確認
- 工作項目 2 完成：`LICENSE`（GNU 的 gpl-3.0.txt，SHA-256 與官方相同）；開發工具 `tsuzuku-make-notices`（`tools/make-notices`）、`resources/licenses`（20 種授權的全文與說明）、`third_party/notices.json`；「關於」的授權與連結；README 的授權；BUILD.md 的「第三方授權說明」。測試：`test_MakeNotices`（新增 10 個：vcpkg 的套件與略過的工具、Qt 的 SBOM 與略過的部分、順序與內容、缺少全文時失敗、這次建置的 Qt 與套件都有全文：暫時拿掉 `FTL.txt` 時失敗）；`test_AboutDialog` 加上 4 個（兩種位置的連結、沒有檔案時只有文字、32 點時不截斷且報告仍有空間：修正前失敗，標籤 215 < 300）。截圖：系統的字體與 32 點、中文與英文、深淺色
- 工作項目 3 完成：`cmake/Install.cmake`、`scripts/package-windows.ps1`、`scripts\build.cmd package`、`resources/windows/portable.ini`。以 dev-release 打包：資料夾 50.4 MB（56 個檔案）、可攜版 ZIP 19.9 MB；檢查與可攜模式的開啟都通過（截圖：中文介面、JPEG 正常顯示）。BUILD.md 的「打包」、CLAUDE.md 的打包指令、project_plan v3.10
- 在負責人的電腦以 winget 安裝 Inno Setup 7.1.1：msstore 來源的憑證檢查失敗（防毒軟體檢查 HTTPS），指定 `--source winget`；`--scope user` 安裝在 `%LOCALAPPDATA%\Programs\Inno Setup 7`，沒有 UAC
- 工作項目 4 完成：`resources/windows/installer.iss`（登錄的部分以小程式產生一次，之後照一般的檔案維護）、`package-windows.ps1` 加上安裝檔、`scripts/test-windows-installer.ps1`（CI 中的試裝，不在 GitHub Actions 之外執行）。以 dev-release 打包：安裝檔 15.6 MB。測試：`test_WindowsInstaller`（新增 3 個：每一種類型都登記在對的類別與勾選項目、只有程式讀得了的類型、勾選的預設）。試裝在工作項目 7 的 CI 中第一次執行
- 打包時刪除上一次的輸出失敗：每次都是文字檔、截圖與 ZIP 被其他程式開著（DLL、exe 都刪得掉；沒有檔案總管的視窗開著，也沒有遺留的 tsuzuku.exe；稍後單獨刪除又可以），重試半分鐘仍然如此，應該是索引服務或防毒軟體在讀新的檔案。改為每次寫到自己的資料夾（`package\<時間>`），之前的只嘗試刪除；CI 以 `-OutDir` 指定還不存在的位置（實作時的決定 8）
- 失誤：`05cd120` 的 commit 前，格式檢查失敗（新的 `test_WindowsInstaller.cpp` 沒有格式化），但指令以 `;` 串接，照樣 commit 並 push；已經 push，不改寫歷史，下一個 commit 補上格式。之後 commit 前的檢查一律以 `&&` 串接
- 工作項目 5 完成：`core/AppIdentity`、`resources/linux` 的 .desktop 檔、`cmake/Install.cmake` 的 Linux 規則、`scripts/package-linux.sh`、`resources/licenses/ICU-73.txt`。在 WSL 以 dev-release 打包：AppImage 63 MB（程式本身還帶著除錯資訊 93 MB，工作項目 6 分出）；Qt 的第三方程式碼 70 個、套件 59 個（含系統函式庫）；在 24.04 做的需要 glibc 2.38（加入的系統函式庫來自 24.04），正式的在 CI 的 22.04 做。過程中發現並修正：`objdump` 對非 ELF 檔回傳錯誤，在 `pipefail` 下腳本靜默結束；AppImage 中沒有程式載入的 `qt_zh_TW.qm`；啟動時的 gtk2 設定。測試：`test_AppIdentity`（新增 3 個：名稱與 app ID、.desktop 檔的名稱與圖示、類型涵蓋讀得了的全部：以 Windows 的 MIME 資料庫判斷時 `.cbz` 失敗，改為對照表）。Linux（WSL）的 Debug 建置沒有警告，108 個測試全部通過
- 工作項目 6 完成：`package-windows.ps1` 與 `package-linux.sh` 加上除錯符號，`package-info.json` 加上程式的 PDB。Windows 的除錯符號壓縮後 38.2 MB（程式的 PDB 93 MB 與 vcpkg 的 22 個）；Linux 的 `tsuzuku.debug` 壓縮後 21 MB，AppImage 63 → 35 MB。確認：以打包的 Release 在 offscreen 下 `--crash access` 產生傾印（PATH 不含開發環境，資料寫在可攜版的 `data`），以小程式（DbgHelp，`build/scratch`）用保存的 PDB 讀出當機在 `tsuzuku::CrashHandler::Crash`（`CrashHandler.cpp:474`）；Linux 的 `tsuzuku.debug` 由腳本以 `addr2line` 確認。BUILD.md 的「分析當機的傾印檔」、project_plan v3.13
- 下一步：工作項目 7（GitHub Actions 的發布流程）

### 2026-11-30

- 工作項目 7：`release.yml`（`ba44b68`）。`gh workflow run` 回 404：手動執行需要流程已在 main 上，改為在分支上以 `test-release-*` 的 tag 試跑（`7aa06bf`，實作時的決定 12）
- 第一次試跑（tag `test-release-1`，執行 46293835850）：Linux 的 AppImage（22.04）通過；Windows 在編譯安裝檔時失敗：用了 PATH 上預先裝的 Inno Setup 6，沒有正體中文的語言檔（實作時的決定 14）；24.04 的試開失敗：缺 `libOpenGL.so.0`（實作時的決定 13）。修正後在 WSL 以 dev-release 確認：建置沒有警告、108 個測試通過、程式不再相依 GL 的函式庫、打包與新的檢查通過
- 工作項目 8：README（英文與正體中文，改寫為 1.0 的介紹）、使用手冊、貢獻指南、`CHANGELOG.md`（1.0.0）、issue 的範本（實作時的決定 15）。使用手冊中介面的名稱以翻譯檔對照，快速鍵、資料的位置、閱讀模式的寬度與程式核對過
- README 的截圖：`tsuzuku-make-test-images --demo` 與 `scripts/make-screenshots.sh`（實作時的決定 16）。產生工具的這個模式沒有單元測試，同它的其他模式（M12 的動畫、M13 的雙頁、M18.5 的大圖），以截圖確認畫面
- 第二次試跑（tag `test-release-2`，執行 46298493049，`2c155eb`）：三個工作全部通過（Windows 25.5 分鐘、Linux 19.5 分鐘、24.04 的試開）。安裝檔第一次在 CI 中試裝：只為目前的使用者安裝、檢查檔案與登錄、以 `--screenshot` 開啟測試圖片、解除安裝並確認清乾淨，都通過。artifact：`windows` 65 MB、`linux` 53 MB（保留到 2027-02-27）。這次是 0.6.0，給驗收的在交付前以最終的程式再跑一次；試跑的 tag 都已刪除
- 工作項目 9：`TSUZUKU_WARNINGS_AS_ERRORS`（預設開啟；確認：OFF 時建置檔沒有 `/WX`，`/W4` 照舊，ON 時有）；版本改為 1.0.0
- 失誤：為了確認這個選項，在沒有 Visual Studio 環境的 shell 直接以 `cmake -S . -B build/dev` 重新設定，失敗（找不到 Ninja），build/dev 的快取被清掉大半（vcpkg 的設定），之後的設定找不到 vcpkg 的套件。刪掉 `CMakeCache.txt` 與 `CMakeFiles` 重新設定（vcpkg 的套件有快取），全部重新建置。之後設定一律經過 `build.cmd` 或先載入 VsDevCmd
- 重新建置後 `test_SingleInstance` 一執行就當掉、沒有輸出（exit 139），刪掉它的 `.exe`、`.ilk`、`.pdb` 以 `-j 2` 重新連結後通過（CLAUDE.md 記的連結出損毀的檔案，這個節點第一次）；其他 108 個在同一次建置通過，建置沒有警告
- WSL（`9f43310`，版本 1.0.0）：GCC 的 `-Werror` 照選項開關（OFF 時建置檔中 0 個）；Debug、Release 都沒有警告，108 個測試全部通過
- 工作項目 9 的安全公告（以子代理查 NVD、OSV、GitHub 的安全公告、oss-security、Debian、Ubuntu 與 Qt 的發布說明，比對 M18.4（11-27）之後的）：
  - vcpkg 的 17 個套件：沒有影響我們的版本的新公告。上游還沒發布、沒有 CVE 的修正：libarchive（RAR5 的 solid 擴大視窗時讀到未初始化的記憶體、TAR 的 ACL 耗時呈平方成長：1.6 KB 的檔案列出約 2 分鐘、sparse 的剩餘部分讀兩次）、libzip（中央目錄沒有預先讀入時算錯而大量配置）；liblzma、libpng、libwebp、libjpeg-turbo 的修正我們用不到（libjpeg-turbo 的在快速升採樣，我們沒有開）
  - Qt 6.12.0：6.12.1（2026-11-23，`download.qt.io` 確認）修正 17 個 CVE，我們附帶的 qtbase 5 個、qtsvg 2 個，其中 4 個還沒公開內容；qtbase 另外修正 BMP（短的色盤）、GIF（未初始化的緩衝區）解碼的記憶體問題，內含的 libpng、FreeType、HarfBuzz、PCRE2 也更新。確認我們的程式：Qt 的解碼器以指定的格式（gif、tiff、bmp）呼叫並關閉自動偵測，使用者的檔案不會到 QtSvg；QRegularExpression 只有固定的樣式；BMP、GIF 確實經過 qtbase 的解碼器
  - 負責人（2026-11-30）：Qt 現在更新到 6.12.1，負責人以 Maintenance Tool 安裝；libarchive、libzip 等上游發布新版，記進待處理清單
- 第六階段的階段驗收的準備（交付項目 6 項的對照、回歸檢查 R1–R26，見「第六階段的階段驗收」）與完整的驗收清單（12 項）寫好；project_plan v3.15、development_process v1.10（發布的步驟）、CLAUDE.md（README 的截圖）
- **暫停**（負責人要關機）。停在：等負責人以 Maintenance Tool 安裝 Qt 6.12.1（MSVC 2022 64-bit 與 Qt Image Formats；6.12.0 先保留）
- **下一步**：
  1. Qt 6.12.1 裝好後：本機的 `CMakeUserPresets.json` 改為 `C:/Qt/6.12.1/msvc2022_64`；刪除 build/dev、build/dev-release 的 `CMakeCache.txt`，經過 `build.cmd` 重新設定，全部重新建置與測試；clang-check；以 dev-release 打包並看授權說明（Qt 6.12.1 的 SBOM，原始碼的位置 `download.qt.io/archive/qt/6.12/6.12.1/single/` 已確認存在）
  2. `ci.yml`、`release.yml`、`scripts/wsl-setup.sh` 的 `QT_VERSION` 改為 6.12.1；BUILD.md、CLAUDE.md 中 `C:/Qt/6.12.0` 的路徑；WSL 重跑 `wsl-setup.sh`（以 aqtinstall 裝 6.12.1、改 WSL 的 `CMakeUserPresets.json`），Debug、Release 建置與測試，打包 AppImage
  3. 節點文件：實作時的決定（Qt 6.12.1、安全公告的比對）；回歸檢查 R21 加上 Qt 6.12.1；roadmap 的待處理清單加上 libarchive、libzip 的上游修正；工作項目 9 打勾
  4. 交付前：`/code-review`、`ci.yml` 的 7 個工作、以最終的程式跑發布流程（`test-release-3`，給驗收的 1.0.0 檔案，跑完刪除 tag），AppImage 放到 WSL 的 `~/release`；驗收說明、roadmap
- 負責人（重開機後）：已安裝 Qt 6.12.1，請先確認、不改程式。確認：元件與 6.12.0 相同，Tsuzuku 用到的都有，少的 `d3dcompiler_47.dll` 打包時本來就排除；以 6.12.1 的 SBOM 產生授權說明，全文都有；aqtinstall 的套件庫有 6.12.1。libarchive、libzip：上游的修正都已合併、還沒發布，沒有公布日期（libarchive 的 `patch/3.8` 與 3.8.11 相同；libzip 的在下一版 1.13）；我們用的是上游正式版的原始碼，只加上記憶體的上限；正常的檔案只可能遇到 RAR5 的（少見），其他三個要特製的檔案，都沒有寫入記憶體。負責人：照計畫繼續（libarchive、libzip 等上游）
- 切換 Qt 6.12.1（實作時的決定 17）：本機的 `CMakeUserPresets.json`，刪除各建置資料夾的 `CMakeCache.txt` 重新設定。Windows 的 Debug 沒有警告、109 個測試全部通過，Release 沒有警告。WSL：第一次重跑 `wsl-setup.sh` 時 WSL 無法啟動（`CreateVm/ERROR_TIMEOUT`，Windows 正在全部重新建置），建置結束後正常；以 aqtinstall 裝好 6.12.1，Debug、Release 都沒有警告、108 個測試全部通過，AppImage 打包成功（Linux 的授權說明有 Qt 的 69 個第三方程式碼）。CI、BUILD.md、CLAUDE.md 一起改（`31d74db`）
- 交付前的程式碼審查（`/code-review` high，節點的全部修改）7 項：
  1. （重要）.desktop 檔列了 `inode/directory`：可能變成開啟所有資料夾的程式。拿掉（`eaed13d`，改了既有的測試 `test_AppIdentity` 的 `desktopFile_types_coverWhatTheProgramReads`，實作時的決定 9）
  2. （重要）打包的 `-OutDir` 是相對路徑時失敗。先轉成絕對路徑（`4be92df`；修正前以相對路徑打包確實失敗，ISCC 在 `resources\windows` 底下找檔案）
  3. 安裝檔重新安裝時取消勾選的類型，之前的關聯不會移除：只讓 Tsuzuku 留在「開啟檔案」的清單，不改變預設的程式；要加 [Code] 與 CI 的重新安裝測試，記進待處理清單 M20-R2，請負責人決定
  4. CI 的試裝沒有逾時：安裝、開啟、解除安裝最多等兩分鐘（`61517c5`）。在本機試這個函式時以 Start-Process 執行了 cmd 與 ping，可能在負責人的桌面閃過命令列視窗（失誤，之後加上 `-WindowStyle Hidden`）
  5. 「關於」的授權連結沒有做 HTML 跳脫：資料夾名稱像實體（`a&amp;b`）時開錯檔案。修正並加上測試（`3854c37`，修正前失敗）
  6. `test_MakeNotices` 讀這次建置的 Qt 的 SBOM，發行版的 Qt 沒有時失敗：照專案的規則不略過測試，BUILD.md 寫明需要 Qt 的 SBOM（`331e73b`，不採用略過）
  7. 24.04 的試開以解開的方式執行，測不到 FUSE：改為以 FUSE 掛載（`ed7f2f8`）。在 WSL（只有 fuse3）以 FUSE 掛載 1.0.0 的 AppImage，在 Xvfb 畫出截圖
- 交付前的檢查：Windows 的 Debug 109 個測試全部通過、沒有警告；clang-check 248 個檔案沒有問題；WSL（`331e73b`）的 Debug、Release 沒有警告、108 個全部通過
- CI（`331e73b`，46346832567）：6 個工作通過，模糊測試在設定時失敗：`cmake/Install.cmake`（M20）無條件安裝 `tsuzuku`，模糊測試的建置只有 `tsuzuku_core`。M20 之前沒有跑過 ci.yml、發布流程不建模糊測試，所以現在才發現。在本機以 dev-fuzz 重現同樣的錯誤，改為只在有 `tsuzuku` 時加入安裝規則（`ec96aa2`），重跑 CI
- 發布流程（`331e73b`，46346840127，tag `test-release-3`）全部通過，作為給驗收的 1.0.0。之後的 commit 只有模糊測試的建置設定與文件，打包的內容相同。tag 已刪除，artifact 保留到 2027-02-28。AppImage 下載到 WSL 的 `~/release`（雜湊值與 artifact 相同），以 FUSE 試開正常
- CI 重跑（`ec96aa2`，46348984557）：7 個工作全部通過（覆蓋率：行 92.9%、函式 97.1%）。交付驗收
- 建議（範圍以外，交付時請負責人決定）：GitHub 的「私下回報安全問題」（private vulnerability reporting）目前關閉。看圖程式會讀取來路不明的檔案，日後可以開啟，並加上 `SECURITY.md` 說明怎麼回報
- 負責人驗收：
  - 第 1 項：下載的安裝檔出現 SmartScreen 的「Windows 已保護您的電腦」，負責人問是否正常：沒有簽章（待確認問題 6 的 A），SmartScreen 檢查從網路下載、還沒有信譽的檔案，如預期（第 1 項、使用手冊、更新說明都有寫）。第 6 項的可攜版也可能出現，補進第 6 項的預期結果
  - 第 7 項：M20-01～03（見驗收紀錄）；第 7 項的指令改用 `~/tsuzuku-test`
  - 負責人：M20-01、M20-03 都在 1.0 之後修（待處理清單 M20-R4、M20-R3）；其他項目測試完畢。驗收清單第 1–12 項記為通過，等負責人判定節點通過
- 負責人：M20 通過（2026-11-30）；著作權寫 terry0174、實作時的決定 1–18、M20-R2（下一個版本）都照建議；私下回報安全問題在 1.0 發布前加上：repo 的設定以 `gh api` 開啟（`enabled: true`），`SECURITY.md`（英文與正體中文）、貢獻指南與開 issue 的入口加上連結（`ef47173`）
- 第六階段的階段驗收通過：project_plan 改為第七階段開發中（v3.16）、roadmap v2.31；接著在 main tag `v1.0.0`（發布流程重新建置，建立 GitHub Release 的草稿），版本號改為 1.1.0。重新規劃與回顧在 tag 之後提出
- tag `v1.0.0`（`0f78032`）的發布流程（46370861726）全部通過，建立 GitHub Release 的草稿：5 個檔案與 `SHA256SUMS.txt`，說明取自 CHANGELOG。與驗收的檔案（`331e73b`）相比只差文件與模糊測試的建置設定。版本號改為 1.1.0（`09c6100`：建置沒有警告、109 個測試通過），main 已 push
- 負責人：1.0.0 已發布（2026-11-30）
- 第六階段的重新規劃與回顧（負責人同意）：
  - 回顧寫進 CLAUDE.md 與 development_process v1.11：commit 前的檢查以 `&&` 串接並確認暫存的內容、不直接執行 cmake、試會啟動程式的腳本時隱藏視窗、改了最上層的 CMake 時建置模糊測試、Linux 版的測試資料用 `~/tsuzuku-test`
  - 1.0 之後：下一個是 M21 1.0 之後的修正（M20-R2～R4，發布 1.0.1）；修正版 1.0.x、新功能 1.x.0；每個節點規劃前看 GitHub 的 issue 與安全回報、處理不受信任資料的函式庫的新版（M20-R1）
  - 負責人調整：程式碼簽章暫不申請（待處理清單 M20-R5）；書架（第七階段）改為預定 2.0.0，短時間不處理（project_plan v3.17、roadmap v2.32）

## 驗收紀錄

驗收清單第 7 項中負責人以 WSLg 開啟 Linux 版時提出（2026-11-30）。量測都用 1.0.0，每次都是新開的程式：WSL 中在 Xvfb 上、設定與資料寫在暫存資料夾（`XDG_*`），Windows 以可攜版的 `--screenshot`；不在負責人的桌面，不動負責人的設定。

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|
| M20-01 | 錯誤 | 輕微 | 「說明」→「開啟記錄檔資料夾」沒有反應，終端機顯示 `qt.qpa.services: Launch of ' file:///home/tsuzuku/.local/share/Tsuzuku/logs' failed: Unable to detect a launcher` | WSL 的 Ubuntu 沒有開啟資料夾的程式：Qt 6.12.1 的 `QDesktopUnixServices`（看了原始碼）先試桌面的 portal，再找 `xdg-open`、KDE 與 GNOME 的開啟指令、幾個瀏覽器，WSL 都沒有。一般的 Linux 桌面有 `xdg-open` 與檔案管理員，不會發生；AppImage 的 AppRun 只執行清空的 Qt 啟動設定，沒有設定會影響交給系統的程式的環境變數（解開 1.0.0 確認）。程式的問題：失敗時只寫記錄檔，畫面上沒有提示，「關於」的授權連結也一樣（「在檔案管理員中顯示」、以關聯的程式開啟失敗時有狀態列的訊息）。負責人：1.0 之後修 | 延後（M20-R4） |
| M20-02 | 環境 | 輕微 | 第一次進入資料夾載入較久 | 測試資料在 Windows 的磁碟（`/mnt/c`），WSL 經過與 Windows 之間的檔案分享讀取：列出資料夾時每個檔案的大小與日期約 1 毫秒（Tsuzuku 的記錄：1,000 個 1.07 秒、10,000 個 10.4 秒；只列檔名時 1,000 個 13 毫秒），讀內容約慢 30 倍（11.7 MB：165 對 6 毫秒）。第一次進入（列出與畫面上的縮圖）：`volumes` Windows 0.22–0.31 秒、WSL 讀 `/mnt/c` 0.13–0.15、讀 Linux 的磁碟 0.07；`1000-images` Windows 0.12–0.16、`/mnt/c` 約 1.2；`10000-files` Windows 0.13–0.23、`/mnt/c` 超過 10 秒、Linux 的磁碟 0.12–0.16。一般的 Linux 不會這樣。M19 的驗收用 Linux 的檔案系統的 `~/tsuzuku-test`，第 7 項的指令沒有沿用（AI 的疏忽），改用它 | 已完成（第 7 項的指令） |
| M20-03 | 錯誤 | 輕微 | 以閱讀模式開啟 `animation`，第一張約 5–10 秒才出現；之前的測試（M19）沒有這麼慢 | 重現（Xvfb、負責人設定的複本、開啟資料夾改為閱讀模式）：縮圖模式顯示 `/mnt/c` 的 `tsuzuku-test` 2 秒後開啟 `animation`，第一頁 10,982 毫秒；等 25 秒再開 52 毫秒；先看 `volumes` 58 毫秒；直接開啟 `animation` 約 50 毫秒（`/mnt/c` 與 Linux 的磁碟相同）。原因：資料夾的封面在讀檔的執行緒（預設 2 個）上列出整個資料夾，`10000-files`、`10000-images` 在 `/mnt/c` 各約 10 秒，列出中途不能取消，離開資料夾也一樣，閱讀模式的頁面排在後面。M19 的 `~/tsuzuku-test` 沒有這兩個資料夾，又在 Linux 的磁碟。Windows、一般的 Linux 列出 10,000 個約 0.06–0.2 秒，不會察覺。負責人：1.0 之後修 | 延後（M20-R3） |

## 結果

- 通過日期：2026-11-30（第一次交付即通過；驗收紀錄 M20-01～M20-03 是負責人在第 7 項以 WSLg 操作時提出：M20-02 改了第 7 項的指令，M20-01、M20-03 負責人決定 1.0 之後修）
- 延後的項目：M20-01、M20-03（待處理清單 M20-R4、M20-R3，1.0 之後一起修）。待處理清單的 M6-R3（打包時排除 TLS 外掛，決定 6）、M19-R2（Linux 的打包，決定 9、10）在 M20 完成，從清單移除
- 請負責人確認的（第一次交付）：實作時的決定 1–18 照現在的做法；著作權寫 terry0174；M20-R1 等上游發布（負責人已決定）、M20-R2 下一個版本；私下回報安全問題在 1.0 發布前加上（`ef47173`，repo 的設定以 gh 開啟）
- 新的待處理：M20-R1～M20-R4，見 roadmap 的待處理清單
- CI：交付前的 `ec96aa2`（46348984557）7 個工作全部通過；之後只有文件的修改。給驗收的 1.0.0 是發布流程 `331e73b`（46346840127）做的；發布的檔案在 tag `v1.0.0` 時由發布流程重新建置
