# M20 打包與發布（1.0）

- 狀態：進行中（2026-11-29 開始，M19.5 通過後；同日計畫定案）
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
- [ ] 7. **自動打包與發布**：`release.yml`（手動執行時的檔案、tag 時的 Release 草稿、SHA-256）；手動執行一次，給驗收
- [x] 8. **使用者文件**：README、使用手冊、貢獻指南、更新說明（1.0.0）、issue 的範本；截圖以測試資料產生
- [ ] 9. **發布前的檢查**：相依套件的安全公告（要更新時再問你）；`TSUZUKU_WARNINGS_AS_ERRORS`（預設開啟）；版本改為 1.0.0
- [ ] 10. **文件與階段驗收的準備**：project_plan（打包、授權、文件計畫）、BUILD.md（打包、發布、當機傾印）、development_process（發布的步驟）、roadmap；第六階段交付項目的對照、回歸檢查清單；驗收清單

## 驗收清單

命令以 PowerShell 的寫法。計畫確認後補齊，預計：

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 從 CI 的發布流程下載安裝檔（連結在驗收說明），先關閉開發的建置，安裝（只為我） | 不需要系統管理員；開始功能表有 Tsuzuku，圖示正確 | |
| 2 | 在資料夾上按右鍵「以 Tsuzuku 開啟」；在 `.cbz` 上以「開啟檔案」選 Tsuzuku | 都以設定的模式開啟 | |
| 3 | 「說明」→「關於」 | 版本 1.0.0，授權與第三方授權可以開啟 | |
| 4 | 程式開著時再執行一次安裝檔，之後解除安裝 | 升級時處理執行中的程式；解除安裝後程式移除，設定保留 | |
| 5 | 可攜版解壓縮到任意資料夾執行 | 資料在 `data/`，不寫入標準位置 | |
| 6 | Linux：在 WSLg 執行 AppImage，開啟測試資料 | 正常顯示，工作列的圖示與名稱正確 | |
| 7 | 以安裝版閱讀自己的收藏幾天（6.1-5 的使用者測試） | 與開發的建置相同 | |
| 8 | README、使用手冊 | 內容正確、看得懂 | |
| 9 | CI 與發布流程 | 全部通過 | |
| 10 | 第六階段的回歸檢查（另列） | 全部通過 | |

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
9. **程式的 app ID**（工作項目 5，M19-R2）：`core/AppIdentity`：`kAppId`（`io.github.terry0174.Tsuzuku`）與 `SetAppIdentity()`（程式名稱、版本、`setDesktopFileName()`），取代 `main()` 中原本的兩行。.desktop 檔（`resources/linux`）：名稱、分類（Graphics、Viewer）、正體中文的說明，`Exec=tsuzuku %F`；類型列出程式讀得了的全部（圖片、漫畫與一般的壓縮檔）與資料夾（`inode/directory`：漫畫常是資料夾）。`test_AppIdentity` 以副檔名與 MIME 類型的對照表檢查（Windows 上 Qt 內建的 MIME 資料庫不認得漫畫的壓縮檔，不能用它判斷）
10. **Linux 的 AppImage**（工作項目 5）：`scripts/package-linux.sh`。工具固定版本並檢查 SHA-256：linuxdeploy `1-alpha-20251107-1`、linuxdeploy-plugin-qt `1-alpha-20250213-1`、appimagetool `1.9.1`、靜態的 runtime `20251108`（系統不必有 libfuse2；工具本身以 `APPIMAGE_EXTRACT_AND_RUN` 執行，CI 的容器、WSL 不必有 FUSE）。Qt 6.10 起 Wayland 只有一個平台外掛（`libqwayland.so`，`EXTRA_PLATFORM_PLUGINS`）；Wayland 的殼層、外框（GNOME 樣式，M19 決定 17）與圖形的外掛 linuxdeploy 不會自己放，複製進去再補上它們需要的函式庫（Qt D-Bus 等）。不保留：TLS、網路資訊、觸控的外掛（同 Windows）；Qt 外掛的啟動設定把 GNOME、Xfce 上的平台主題設為 gtk2（Qt 6 沒有，深淺色就不照桌面），內容清空（AppRun 指名執行它，刪掉會無法啟動）。Qt 的翻譯：只留正體中文，`qtbase_zh_TW.qm` 做成程式載入的 `qt_zh_TW.qm`（windeployqt 在 Windows 上也是合成一個）。授權說明另外加上 Qt 附帶的 ICU 73.2（`resources/licenses/ICU-73.txt`）與 linuxdeploy 加入的系統函式庫（以 `dpkg -S` 找到套件，附上它的 `copyright` 檔與版本）。開啟測試在 Xvfb 上以中文執行，檢查記錄中有中文介面、沒有「找不到 Qt 的翻譯」
11. **除錯符號**（工作項目 6）：Windows 是程式與 vcpkg 的 DLL 的 PDB（不含建置用的 pkgconf；Qt 的由 Qt 提供，安裝 Qt 時選「Debug Information Files」），打包成 `…-windows-x64-symbols.zip`；程式的 PDB 的位置由 CMake 寫進 `package-info.json`（`TARGET_PDB_FILE`）。Linux 以 `objcopy` 把程式的除錯資訊分到 `tsuzuku.debug`（含靜態連結的 vcpkg 的函式庫），程式去掉除錯資訊並記著它的名稱（`--add-gnu-debuglink`）與 build ID，打包成 `…-x86_64-symbols.tar.xz`；腳本以 `addr2line` 確認 `main()` 對得到 `src/main.cpp` 的行。都隨 GitHub Release 發布（公開；不含私人資訊：正式版由 CI 建置，記著的路徑是 CI 的）
12. **發布流程**（工作項目 7）：`.github/workflows/release.yml`，三個工作：Windows（`windows-2025`；以 winget 安裝 Inno Setup 7，打包後以 `scripts/test-windows-installer.ps1` 試裝）、Linux（`ubuntu-22.04`、GCC 12；`MAX_GLIBC=2.35`）、在 `ubuntu-24.04` 試開 22.04 做的 AppImage。手動執行時，檔案是這次執行的 artifact（給驗收）；推送 `v*` 的 tag 時另外建立 GitHub Release 的草稿：tag 與 `CMakeLists.txt` 的版本不同時失敗，說明取自 `CHANGELOG.md` 該版本的段落，附上 `SHA256SUMS.txt`，由負責人確認後發布。手動執行需要流程已在預設的分支（main）上，否則 `gh workflow run` 回 404：在節點分支上以 `test-release-<編號>` 的 tag 試跑（只產生 artifact，不建立 Release），跑完刪除 tag
13. **Linux 的程式不相依 `libOpenGL.so.0`**（第一次的發布流程發現）：22.04 做的 AppImage 在 24.04 無法啟動，缺 `libOpenGL.so.0`。程式本身不用 OpenGL，但 Qt 的 CMake 設定（FindOpenGL 預設的 GLVND）把 `libOpenGL.so` 與 `libGLX.so` 連結進程式；Ubuntu 的 GCC 預設 `--as-needed`，仍留著它們：它們解析了 Qt6Gui 的 GL 符號，而不在 Qt6Gui 自己的相依中。`libOpenGL.so.0`（libopengl0）不是每個系統都有，AppImage 照慣例也不帶 OpenGL 的函式庫（要用系統的驅動程式）。改為 `OpenGL_GL_PREFERENCE=LEGACY`（只在 Linux）：程式不再直接相依 GL 的函式庫，Qt 的函式庫照舊用 `libGL.so.1`（桌面都有 Mesa）。打包的腳本檢查程式不需要 `libOpenGL.so.0`、`libGLX.so.0`；24.04 的試開安裝桌面本來就有的 `libgl1`、`libegl1`，不裝 libopengl0
14. **只用 Inno Setup 7**（第一次的發布流程發現）：CI 的 Windows 預先裝有 Inno Setup 6，在 PATH 上；打包的腳本原本先找 PATH，用了 6，6 沒有正體中文的語言檔。改為只找 Inno Setup 7 的安裝位置（目前的使用者、所有使用者），不用 PATH 上的 `ISCC.exe`（它的檔案版本是 0.0.0.0，看不出是哪一版）
15. **使用者文件**（工作項目 8）：英文與正體中文各一份，互相連結：`README.md` 與 `README.zh-TW.md`（介紹、截圖、下載、建置、開發方式、授權）、`docs/USER_GUIDE.md` 與 `.zh-TW.md`（安裝、開啟方式、三種模式、書籤與閱讀歷史、快速鍵、設定、資料的位置、回報問題、常見問題；介面的名稱照翻譯檔）、`CONTRIBUTING.md` 與 `.zh-TW.md`（待確認問題 8 的 A：歡迎 issue，PR 先開 issue 討論；提醒記錄檔、「關於」的資料夾路徑與傾印檔中的私人資訊，不要附上沒有權利分享的漫畫）。`CHANGELOG.md` 一個檔案中兩種語言；版本的標題寫 `## <版本>`，不寫日期（GitHub Release 有日期，發布時不必再改檔案）。issue 的範本是 GitHub 的表單（`.github/ISSUE_TEMPLATE`），英文與中文並列：錯誤回報（版本必填，貼上「關於」的內容；記錄檔、檔案）與建議；不能開空白的 issue，改連到使用手冊；標籤用 GitHub 預設的 `bug`、`enhancement`。BUILD.md 等開發的文件維持中文，英文的文件註明
16. **README 的截圖由腳本產生**（工作項目 8）：`scripts/make-screenshots.sh`（Linux、WSL）。開發工具 `tsuzuku-make-test-images --demo` 畫 15 卷不存在的漫畫（彩色的封面、灰階的分格、網點、集中線、直排的對話框；只用圖形不用字型，每次相同，沒有第三方的內容）；放在 `~/Manga` 與 `~/漫畫`（位址列顯示路徑；WSL 的使用者是 `tsuzuku`，不含個人的名稱；已經存在時拒絕執行，結束時刪除），5 個資料夾、10 個 `.cbz`；設定與閱讀歷史寫在暫存資料夾（`XDG_*`），第 3 卷讀到第 13 頁；檔案的時間固定，以 UTC 顯示。以 Xvfb 截取縮圖模式與預覽模式的雙頁（由右往左），英文與中文各兩張（`docs/images`），預設的視窗大小（1200×800）與深色。字型是 Linux 的（英文 DejaVu Sans、中文 Noto Sans CJK），與 Windows 的略有不同

## 驗收說明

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
- 建議（範圍以外，交付時請負責人決定）：GitHub 的「私下回報安全問題」（private vulnerability reporting）目前關閉。看圖程式會讀取來路不明的檔案，日後可以開啟，並加上 `SECURITY.md` 說明怎麼回報

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|

## 結果

- 通過日期：
- 延後的項目：
