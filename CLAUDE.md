# CLAUDE.md

Claude Code 每次對話都會自動讀取本檔。這裡只放摘要，完整的流程見 [docs/development_process.md](docs/development_process.md)。

## 專案

Tsuzuku：以 C++20 與 Qt 6（Widgets）重製 MangaMeeyaCE 的漫畫閱讀器，Windows 優先。需求與設計見 [docs/project_plan.md](docs/project_plan.md)。程式由 AI 撰寫，負責人決策與驗收。1.0.0 在 2026-11-30 發布（GitHub Release）；之後的版本與發布見 development_process 的「發布」。

## 每次工作

- **開始**：讀 [docs/roadmap.md](docs/roadmap.md) → 進行中節點的 `docs/milestones/M*.md`（工作項目與最近的工作紀錄）→ `git status`、`git log --oneline -10` → 建置並執行全部測試，確認起點正常
- **新節點的規劃**：先看 GitHub 上新的 issue 與安全回報（`gh issue list`、`gh api repos/terry0174/tsuzuku/security-advisories`），以及處理不受信任資料的函式庫（libarchive、libzip 等）有沒有新版與安全公告，整理給負責人決定（development_process 的「發布之後」）。不在 GitHub 上公開回覆，負責人要求時除外
- **工作項目**：一次只做一項。先寫測試 → 實作 → 建置（不能有警告）→ 全部測試通過 → 格式化 → 勾選節點文件 → 與程式一起 commit
- **結束或暫停**：在節點文件寫工作紀錄（完成了什麼、停在哪裡、下一步、遇到的問題），跟著 commit
- **向負責人說明現況或做法**（例如請負責人選 A、B 時）：先以程式、截圖或函式庫的原始碼確認，不憑印象（第五階段的回顧：M18.5-01 說選單的圖示也是 16、M18.5-07 說箭頭在兩端，都說錯了）
- **遇到問題**：
  - 規格沒寫到的小細節：自行決定，記在節點文件的「實作時的決定」
  - 會影響需求、畫面結構或架構：停下來問負責人
  - 同一個問題試了三種做法仍然失敗：停下來整理現況與選項，交給負責人決定
  - 需要擴大範圍：記下來並建議放到哪個節點，不直接擴大

## 建置與測試（Windows）

一般的命令列沒有 Visual Studio 的建置環境，一律透過腳本（它會自動載入）：

| 用途 | Git Bash | PowerShell、cmd |
|------|----------|-----------------|
| 建置 | `cmd //c "scripts\build.cmd build"` | `scripts\build.cmd build` |
| 建置並執行全部測試 | `cmd //c "scripts\build.cmd test"` | `scripts\build.cmd test` |
| 只執行部分測試 | `cmd //c "scripts\build.cmd test dev -R Settings"` | `scripts\build.cmd test dev -R Settings` |
| 格式化 | `cmd //c "scripts\build.cmd format"` | `scripts\build.cmd format` |
| 檢查格式 | `cmd //c "scripts\build.cmd format-check"` | `scripts\build.cmd format-check` |
| 以 clang-cl 檢查（CI 之前） | `cmd //c "scripts\build.cmd clang-check"` | `scripts\build.cmd clang-check` |
| 打包（Windows，Release） | `cmd //c "scripts\build.cmd package dev-release"` | `scripts\build.cmd package dev-release` |

- **不要直接執行 `cmake`**，只是確認設定也不要：沒有 Visual Studio 的環境時設定會失敗，並清掉建置資料夾的快取，要全部重新設定與建置（第六階段的回顧，M20）
- preset 預設為 `dev`（Debug），效能相關的檢查用 `dev-release`；兩者定義在本機的 `CMakeUserPresets.json`（不進版控）
- 建置輸出很長，導向到暫存資料夾的記錄檔，再看錯誤與結尾
- 程式在 `build/dev/tsuzuku.exe`；測試執行檔在 `build/dev/tests/`
- **負責人可能開著 `build/dev/tsuzuku.exe`**：不要關閉它。這時連結 `tsuzuku.exe` 會失敗（LNK1168），改以 `cmd //c "scripts\build.cmd build dev -- -k 0"` 建置其他目標，再直接執行 ctest（見 BUILD.md 的「Windows」）
- **截圖檢查畫面**：`build/dev/tsuzuku.exe --screenshot <檔案.png>`，再用 Read 看圖。視窗只在記憶體中繪製，不會出現在桌面；程式照常寫入設定與記錄檔（標準位置）。不要用 `QT_QPA_PLATFORM=offscreen`，那樣找不到字型，文字會變成方框
- **改了介面時**：截圖除了系統的字體，也看最大的字體（32 點）與英文的介面（文字較長）；版面改變時，量對話框與每一頁的大小，與修改前比較（第五階段的回顧：M18.5-01、03、04 是負責人在回歸檢查時發現的）
- **只開一個視窗**：不加 `--screenshot` 執行 `tsuzuku.exe` 時，負責人開著程式的話，路徑會交給負責人的視窗。不要執行 `--version`、`--help`：Windows 上以對話框顯示，出現在負責人的桌面並停住（第五階段的回顧，M18.5）。要實際執行程式確認時，用 `build/scratch` 中的可攜版複本（有 `portable.ini`，資料位置不同）；複本沒有 offscreen 外掛，要以 offscreen 執行時指定 `QT_QPA_PLATFORM_PLUGIN_PATH=C:/Qt/6.12.1/msvc2022_64/plugins/platforms`，否則 Qt 的錯誤對話框會出現在負責人的桌面
- **自己寫的小程式**（截圖、量測、重現問題）的執行檔與可攜版複本放在 `build/scratch`（不進版控；負責人在 Avast 排除了 `build/`）。放在暫存資料夾等其他位置時，Avast 會把每個新的程式放進沙箱分析，在負責人的桌面跳出視窗（第五階段的回顧：11-17～11-28 跳出的都是暫存資料夾的小程式）
- **試會啟動其他程式的腳本或函式時**，以隱藏的視窗執行（PowerShell 的 `Start-Process -WindowStyle Hidden`）：不要在負責人的桌面閃出命令列視窗（第六階段的回顧，M20）
- **直接執行測試執行檔**（例如只跑一個測試函式）：從 repo 的根目錄執行，指定 `QT_QPA_PLATFORM=offscreen` 與 `QT_QPA_PLATFORM_PLUGIN_PATH=C:/Qt/6.12.1/msvc2022_64/plugins/platforms`，並設逾時。在 `build/dev` 資料夾中執行時，會載入那裡為程式部署的 Qt DLL，找不到 offscreen 外掛，Debug 的錯誤對話框出現在負責人的桌面、測試停住（第三階段的回顧，M13）
- **與系統整合的功能**（輸入法、焦點、當機處理等）：offscreen 或不取得焦點的視窗不會載入輸入法等模組（M10-02），要以真正的環境確認；不在負責人的桌面開視窗時，以小程式重現（例如以 `ITfThreadMgr::Activate()` 載入輸入法）
- 第一次 configure 時，vcpkg 會編譯相依套件（約 15 分鐘），之後使用快取
- **Linux（WSL2 的 `Ubuntu-24.04`，M19）**：原始碼在 Linux 的 `~/tsuzuku`（`origin` 是 Windows 的 repo），環境由 `scripts/wsl-setup.sh` 準備（BUILD.md 的「在 Windows 的 WSL 中」）。在 Windows commit 之後同步：`wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- git pull --ff-only`；建置與測試：`wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- cmake --build --preset dev`、同樣的 `-- ctest --preset dev`；交付前也建置並測試 `dev-release`（CI 的 Linux 是 Release，GCC 最佳化時多一些警告，例如 `-Wmaybe-uninitialized`，M19）。Git Bash 中在前面加 `MSYS_NO_PATHCONV=1`，否則 `/mnt/c` 這類路徑會被改成 Windows 的路徑。`--` 之後的指令會再經過 Linux 的 shell（`$` 被展開），含變數的寫成腳本檔再執行
- **打包 AppImage（M20）**：`wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- bash scripts/package-linux.sh build/dev-release`（WSL 的 clone 要先同步；在 24.04 做的只能在 glibc 2.38 以上執行，正式的由 CI 在 22.04 做）
- **README 的截圖（M20）**：介面改變時重新產生並 commit：`wsl -d Ubuntu-24.04 --cd "~/tsuzuku" -- bash scripts/make-screenshots.sh build/dev-release`（先建置 `tsuzuku` 與 `tsuzuku-make-test-images`；示範用的漫畫，寫到 `docs/images`）
- **不要在 WSL 中直接開啟 `tsuzuku`**：WSLg 會把視窗開在負責人的桌面；要看畫面時以 `env -u WAYLAND_DISPLAY QT_QPA_PLATFORM=xcb xvfb-run -a` 執行（虛擬的 X 伺服器；程式照 Qt 的選擇優先用 Wayland，只加 `xvfb-run` 仍會開在 WSLg 上，M19），測試本來就以 offscreen 執行
- **Linux 版的驗收與量測**，測試資料用 Linux 的檔案系統上的 `~/tsuzuku-test`：WSL 讀 `/mnt/c` 的每個檔案約 1 毫秒，大資料夾慢 100 倍以上，看到的不是一般 Linux 的速度。寫驗收清單時，沿用上一個節點確認過的做法（第六階段的回顧：M20-02、03）
- **連結出損毀的檔案**（LNK1235、LNK1236，或測試執行檔一執行就當掉、沒有輸出）：多在剛寫出 `tsuzuku_core.lib` 之後，不是程式的錯。刪掉那幾個輸出（`.exe`、`.ilk`、`.pdb`），以 `cmd //c "scripts\build.cmd build dev -- -j 2"` 重新建置；同一次建置出現的警告（例如 LNK4075）也不算數，重新建置後再看（第五階段的回顧：M18.3 一次、M18.5 五次）

## CI

- GitHub Actions（`.github/workflows/ci.yml`）在 Windows、macOS、Linux 建置並執行全部測試，另外檢查格式；只能手動執行
- AI 自行執行，不必先問負責人：repo 在 2026-11-29 轉為公開（原定 M20 之後），GitHub 的標準執行環境不計費
- 但不要每改一次就跑（太費時間，負責人）：節點的功能驗收完畢、介面定稿之後的交付前一次，階段驗收時一次，修正 CI 找到的問題時修完一批再跑一次。發布流程的試跑（`test-release-*` 的 tag）同樣只在介面定稿之後的交付做
- 介面定稿之前的交付只做本機的檢查（2026-12-15 負責人決定：一個節點的介面常要來回修改多次，每次交付都跑太花時間）：Windows 的建置與全部測試、格式、clang-check，WSL 的 Debug、Release 建置與測試；負責人以本機的 `build\dev-release\tsuzuku.exe` 驗收。改了只有其他平台才編譯的程式（`#ifdef` 的 macOS、Linux 部分、建置設定）也等到介面定稿之後的交付以 CI 一起確認，平常先以 clang-check 與 WSL 的 Linux 建置抓問題
- CI 無法執行時（例如 GitHub 的問題）：交付時以本機的 `ci-windows`、clang-check 與 WSL 的 Linux 建置與測試代替，恢復後補跑，記在節點文件；有幾個 tag 要補跑時，先只跑最新的，通過就不必補跑較舊的，失敗時才跑較舊的找出是哪個階段造成的（2026-11-28 負責人決定；私有期間的 2026-11-21～11-28 免費額度用完，工作幾秒內就失敗、註記提到 payments 或 spending limit）
- 執行 CI 之前先跑 `scripts\build.cmd clang-check`，在本機抓出一部分 macOS、Linux 才會發現的錯誤
- 改了最上層的 CMake（安裝規則、選項、找套件）時，本機也建置一次模糊測試（`scripts\build.cmd build dev-fuzz`，BUILD.md 的「模糊測試」）：它只建 `tsuzuku_core`，一般的建置看不出問題（第六階段的回顧：M20 的安裝規則讓 CI 的模糊測試在設定時就失敗）
- 以 GitHub CLI 操作：`gh workflow run ci.yml` 觸發（預設在 main 執行，其他分支加 `--ref <分支>`）、`gh run watch <執行編號>` 等待結果、`gh run view <執行編號> --log-failed` 看失敗的記錄
- 在本機重現 Windows 的 CI：見 [docs/BUILD.md](docs/BUILD.md) 的「CI」

## 程式碼慣例

- **命名**：型別與函式為 PascalCase（`VfsPath`、`GetLocation()`）；變數、參數與結構欄位為 snake_case；類別的私有成員以底線結尾（`images_`）；介面以 I 開頭（`IVfsBackend`）；signal 為 PascalCase，slot 以 On 開頭；覆寫 Qt 的虛擬函式時沿用 Qt 的名稱
- **namespace**：全部放在 `tsuzuku`
- **格式**：由 `.clang-format` 決定，commit 前執行 format
- **模組**：`core/`、`diagnostics/` 等屬於 `tsuzuku_core`，不可使用 QtWidgets；介面放在 `ui/`
- **Qt**：字串與路徑用 `QString`，檔案、執行緒、JSON 用 Qt 的類別，字串格式化用 `QString::arg()`
- **介面文字**：以英文撰寫並用 `tr()` 標記。修改後執行 `cmd //c "scripts\build.cmd build dev --target update_translations"` 更新 `resources/translations/` 的每一個翻譯檔（`tsuzuku_*.ts`；M33 起是正體中文與簡體中文），每一種語言都補上翻譯（照 M33 的用詞對照表）；`test_Translations` 會檢查每一個翻譯檔沒有漏翻。記錄檔的訊息一律英文
- **函式庫 API**：以 `build/dev/vcpkg_installed/x64-windows/include` 的標頭檔與 Qt 文件為準，不憑記憶
- **語言**：註解用英文；文件與 commit 訊息用正體中文（台灣用語）

## 測試

- Qt Test，每個測試一個執行檔，放在 `tests/` 底下與 `src/` 相同的子資料夾，以 `tsuzuku_add_test()` 加入
- 測試函式名稱為「被測的函式_情境_預期結果」，例如 `load_missingFile_usesDefaults`
- 新增或修改行為時，同一個 commit 要有對應的測試；修正錯誤時，先寫能重現錯誤的測試
- 測試必須穩定：不連網路、不依賴本機的檔案、不用固定時間等待（用 `QSignalSpy::wait`、`QTRY_*`），檔案寫在 `QTemporaryDir`
- 測試不依賴平台之間的差異：中文名稱的排序、字型的寬度（offscreen 沒有字型）、計時器的精確度
- 不得刪除、略過（`QSKIP`）或放寬測試來讓它通過；認為測試寫錯時，在交付驗收時說明理由
- 以 `QTest::mouseDClick` 模擬雙擊之後，補上 `QTest::mouseRelease`：否則 Qt 記得的滑鼠按鍵一直是按下的，同一個執行檔中之後的測試會受影響，單獨執行時卻通過（第四階段的回顧，M16）

## Git

- 每個節點一個分支（例如 `m1-dev-foundation`）；可以自行 commit 與 push 節點分支
- commit 標題為 `類別(模組): 標題`：類別有 doc、feat、fix、build、refactor、test、chore；模組如 core、vfs、image、ui、diagnostics、cmake、vcpkg、ci、scripts、plan、process、roadmap、build（建置說明）、readme
- 一個 commit 只做一件事
- commit 前的檢查（建置、測試、格式）以 `&&` 串接，失敗就不 commit；檔案在 commit 時才加入暫存區，先以 `git diff --cached --stat` 確認內容與訊息相符（第六階段的回顧：M19 兩個 commit 說含文件其實沒有、M19.5 先加入暫存區的檔案進了別的 commit、M20 格式檢查失敗仍然 commit）
- 負責人判定節點「通過」後，才以 fast-forward 合併到 main 並 push；版本的 tag 在階段驗收或修正版（1.0.x）的節點通過後。改寫已 push 的歷史、新增或更新相依套件，要先問

## 不要做的事

- 不移動、刪除或修改負責人的檔案（例如漫畫收藏）；測試與手動測試只用測試資料或暫存資料夾
- 不做節點範圍以外的修改；看到其他問題記下來
- 不以停用功能、略過測試、降低警告層級的方式讓建置或測試通過
