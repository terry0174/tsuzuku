# M2 CI

- 狀態：完成（2026-11-13）
- 分支：`m2-ci`
- 對應的工作項目：project_plan.md 的 1.1-2、1.1-6

## 目標

建立 Windows、macOS、Linux 的 CI，確認三個平台都能建置並通過全部測試。完成後改為只能手動執行：repo 目前是私有的，免費額度有限，macOS 又以 10 倍計算，因此平時不自動執行，在階段驗收時才執行一次。同時讓 AI 能自行觸發 CI 並查看結果。

## 範圍

**包含**：
- GitHub CLI（`gh`）：AI 用來觸發 CI、查看結果
- GitHub Actions 的工作流程（`.github/workflows/ci.yml`）：三個平台建置並執行單元測試，另有一個作業檢查程式碼格式
- CI 只編譯 Release 版的相依套件（自訂的 vcpkg triplet），從頭編譯的時間大約減半
- vcpkg 的二進位快取與 Qt 的下載快取
- GCC、Clang 的警告設定，與 MSVC 一致：警告一律視為錯誤
- 修正在 macOS、Linux 上才出現的建置或測試問題
- 完成後改為只能手動執行；開發流程的「階段驗收」加上手動執行 CI
- 建置說明 `docs/BUILD.md`（三個平台）；README 改為摘要並連結過去

**不包含**：
- 模糊測試：M4（有解碼器之後）
- clang-tidy 靜態分析：M4 前後再評估，屆時程式碼較多，比較能判斷哪些檢查有用
- CI 狀態徽章：改為手動執行後，徽章只反映最後一次手動執行的結果，意義不大
- 自動打包與發布：M20
- 程式的功能：M2 不改變程式的行為

## 設計重點

### 工作流程

| 項目 | 做法 |
|------|------|
| 觸發 | M2 期間：push 到 `m2-ci` 分支時執行（只改文件時不執行）。完成後：只能手動執行，在 GitHub 的「Actions」頁面點「Run workflow」，或執行 `gh workflow run ci.yml` |
| 重複執行 | 同一個分支有新的執行時，取消還在執行的舊執行 |
| 平台 | `windows-2025`（Visual Studio 2026）、`macos-15`（Apple Silicon）、`ubuntu-24.04`；某個平台失敗時，其他平台仍會跑完 |
| 建置 | RelWithDebInfo：相依套件只編譯 Release 版，以 `vcpkg-triplets/` 中自訂的 triplet 指定。本機開發用 Debug，CI 用 Release，也能多抓到最佳化相關的問題 |
| Qt | 以 install-qt-action 安裝 6.12.0 與 Qt Image Formats，下載的檔案會快取 |
| vcpkg | 使用與本機相同版本的 vcpkg；二進位快取以 GitHub 的 actions/cache 保存（vcpkg 內建的 GitHub 快取已在 2025 年移除）。相依套件編譯完就先存快取，之後的步驟失敗也不必重新編譯 |
| 測試 | 執行全部單元測試（ctest）；失敗時把測試記錄上傳，保留 7 天 |
| 格式 | 在 Linux 上以與本機相同版本（22）的 clang-format 檢查格式 |

Windows 的作業直接以 `scripts\build.cmd` 建置與測試，順便確認這個腳本在乾淨的環境中也能用。

### 執行時間與費用

- 從頭編譯（只編 Release 版的相依套件）：每個平台預估 10–25 分鐘；使用快取：5–10 分鐘
- GitHub 會刪除 7 天沒用到的快取，因此平時手動執行多半要從頭編譯。估計一次完整執行用掉 250–450 分鐘的額度；每個階段跑一次，在每月免費的 2,000 分鐘內
- M2 期間會反覆執行：先在本機驗證 Windows 用的設定，CI 上先讓 Windows、Linux 通過，最後才處理 macOS，盡量減少 macOS 的執行次數
- 免費方案的額度用完後，通常只會停止執行，不會自動扣款

### AI 觸發與查看 CI

- `gh workflow run ci.yml` 觸發（合併到 main 之後才能手動觸發）、`gh run watch` 等待結果、`gh run view --log-failed` 查看失敗的記錄
- 安裝由 AI 執行，登入由負責人在終端機執行一次 `gh auth login`

### 警告設定

- GCC、Clang：`-Wall -Wextra -Wpedantic -Werror`，Qt 與 vcpkg 的標頭檔不檢查
- 與 MSVC 的 `/W4 /WX` 一致：任何平台上有警告，CI 就失敗

### 建置說明

- `docs/BUILD.md`：三個平台的完整步驟（要安裝的工具、`CMakeUserPresets.json` 範例、建置與測試的指令），內容與 CI 實際執行的步驟一致
- README 只留簡短的摘要與連結

## 工作項目

- [x] 1. **GitHub CLI**：安裝；由負責人登入
- [x] 2. **CI 用的 preset 與 triplet**：`CMakePresets.json` 新增 `ci-windows`、`ci-macos`、`ci-linux`（設定、建置、測試），`vcpkg-triplets/` 新增三個平台只編 Release 版的 triplet；Qt 的位置由環境變數提供
  - 驗證：在本機以 `ci-windows` 建置並通過測試
- [x] 3. **GCC、Clang 的警告設定**
- [x] 4. **CI 工作流程**：三個平台的建置與測試、快取、格式檢查；M2 期間 push 到 `m2-ci` 時執行
  - 驗證：三個平台都通過；第二次執行時快取生效
- [x] 5. **修正其他平台的問題**：在 macOS、Linux 才出現的編譯錯誤、警告或測試失敗。實際會遇到哪些問題，要等 CI 第一次執行後才知道
  - 結果：程式本身沒有遇到只在 macOS、Linux 出現的錯誤、警告或測試失敗；修正的都是 CI 環境的問題（見工作紀錄）
- [x] 6. **確認失敗會被發現**：在暫時的分支故意讓一個測試失敗，確認 CI 顯示失敗與原因，之後刪除該分支
- [x] 7. **文件**：`docs/BUILD.md`、README、`CLAUDE.md`（觸發與查看 CI 的方式）、project_plan.md（CI 一節與目錄樹）
- [x] 8. **改為只能手動執行**：結案時移除 `m2-ci` 的自動觸發；合併到 main 後手動執行一次，確認可用

## 驗收清單

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 在瀏覽器開啟 GitHub 上的 repo，點上方的「Actions」 | 看到 CI 的執行記錄 | |
| 2 | 點 `m2-ci` 分支最新的一次執行 | Windows、macOS、Linux 與格式檢查四個作業都是綠色勾勾 | |
| 3 | 點開 Windows 的作業，展開執行測試的步驟 | 10 個測試全部通過 | |
| 4 | 開啟 AI 提供的「故意失敗」那次執行 | 顯示紅色叉叉，記錄中看得到失敗的測試名稱與原因 | |
| 5 | 比較第一次與之後的執行時間 | 使用快取的執行明顯較快 | |
| 6 | 閱讀 `docs/BUILD.md` | 看得懂，步驟與目前的開發環境一致 | |
| 7 | GitHub 右上角頭像 → Settings → Billing and licensing，查看 Actions 的用量與預算 | 本月用量在免費額度內；預算（支出上限）為 0 | |
| 8 | 合併到 main 之後：Actions 頁面 → CI → Run workflow | 可以手動執行；之後 push 不會自動執行 CI | |

## 待確認問題

兩個問題都已確認（2026-11-13）：

1. **repo 維持私有**：CI 完成並確認可用後，改為只能手動執行，在階段驗收時執行；CI 只編譯 Release 版的相依套件
2. **GitHub CLI**：由 AI 安裝，負責人登入

## 實作時的決定

1. **CI 用的 triplet 自訂在 `vcpkg-triplets/`**：vcpkg 內建同名的 triplet（Windows 的是官方 triplet，macOS、Linux 的是沒有經過官方測試的社群 triplet），但 macOS 的最低版本要與 `CMAKE_OSX_DEPLOYMENT_TARGET`（13.0）一致，內建的沒有設定，因此自訂。三個平台放在同一處，設定一目了然，也不受 vcpkg 修改內建 triplet 的影響。Windows 動態連結（與本機相同），macOS、Linux 靜態連結（與 vcpkg 的預設相同）
2. **只編 Release 版的 triplet 也能複製 DLL**：triplet 沒有 debug 資料夾時，`tsuzuku_copy_runtime_dlls()` 在 Debug 建置也複製 Release 版的 DLL。其他 triplet 找不到 Debug 版的 DLL 表示安裝不完整，讓複製失敗，不改用 Release 版
3. **各平台的 preset 明確設定 `VCPKG_HOST_TRIPLET`**：值與 vcpkg 的預設相同，套件不必重新編譯。vcpkg 只有在這個變數有設定時，才會把 host triplet 的工具（pkgconf）加入 `CMAKE_PROGRAM_PATH`；CI 的目標 triplet 與 host 不同，不設定就找不到 pkgconf。macOS、Linux 的 runner 本來就有系統的 pkg-config，所以只有 Windows 會失敗。設定在三個平台共用的 preset，個人的 preset 改用其他 triplet 時也不會遇到同樣的問題。host triplet 維持 vcpkg 的預設（Debug、Release 都編）：改成只編 Release 版只省下 pkgconf 約 7 秒，卻會改變所有套件的 hash，讓快取全部失效
4. **`scripts\build.cmd` 保留原本的 `VCPKG_ROOT`**：Visual Studio 2026 的 VsDevCmd 會執行 `vcpkg-init.cmd`，把 `VCPKG_ROOT` 改成 Visual Studio 內附的 vcpkg，它的版本與 `builtin-baseline` 不同
5. **Qt 以 aqtinstall 的固定 commit 安裝**：Qt 6.11 起，線上 repository 中 Windows 的套件改為每個架構一個資料夾。aqtinstall 最新的正式版 3.3.0（2025-06）不支援，支援的修改（2026-03）還沒有發行，因此以 install-qt-action 的 `aqtsource` 安裝 master 的固定 commit；三個平台使用同一版。aqtinstall 發行新版後改回正式版
6. **vcpkg 快取的 key 與儲存條件**：key 涵蓋會改變套件 hash 的設定：preset、runner 映像的版本（編譯器更新）、vcpkg 的 commit，以及 `vcpkg.json`、overlay port、triplet、`CMakePresets.json` 的 hash；找不到完全相同的 key 時，以前綴還原較舊的快取。設定成功才以完整的 key 儲存：完全命中的快取不會再儲存，若存成不完整的快取，之後每次都要重新編譯。設定失敗時，已編譯的套件另存為 `<key>-partial-<執行編號>`，下次以前綴還原，只編譯剩下的。執行被取消時不存（結案後只能手動執行，很少取消；取消時正在寫入的檔案也可能不完整）。舊的套件不會從快取中清掉，但每份快取只有 8–22 MB，7 天沒用到就會被 GitHub 刪除，不會接近 10 GB 的上限
7. **格式檢查以 pipx 安裝 clang-format 22.1.3**：與本機 Visual Studio 2026 Build Tools 內附的版本相同；修正版之間的排版也可能不同，因此固定版本，日後一起更新

## 驗收說明

- **完成**：工作項目 1–7。工作項目 8（改為只能手動執行）在判定通過後進行：移除 push 的自動觸發，合併到 main 後手動執行一次；驗收清單第 8 項屆時再確認
- **驗收方式**：在瀏覽器開啟 GitHub 上的 repo 操作，不需要在本機建置（M2 不改變程式的行為）。各項目對應的執行：

  | 驗收清單 | 執行 |
  |----------|------|
  | 2、3 | `m2-ci` 最新的一次：[43386062670](https://github.com/terry0174/tsuzuku/actions/runs/43386062670)（code review 修正後） |
  | 4 | 故意失敗：[43384811604](https://github.com/terry0174/tsuzuku/actions/runs/43384811604)。分支已刪除，執行記錄還在；各平台的測試記錄（artifact）保留到 11 月 20 日 |
  | 5 | 從頭編譯：43384811604（Windows 23.5 分鐘、macOS 4.5 分鐘、Linux 10 分鐘）；使用快取：43386062670（Windows 5 分鐘、macOS 1 分鐘、Linux 2.5 分鐘）。第一次執行（43380875037）的 Windows 在安裝 Qt 時就失敗，不適合拿來比較 |

- **本機**：`scripts\build.cmd test` 照常使用。`CMakePresets.json` 有修改，下次設定時 vcpkg 會重新檢查套件，但不會重新編譯（已在本機確認）
- **額度**：M2 期間共執行 5 次，估計用掉約 280 分鐘（每月免費 2,000 分鐘）；合併後手動執行一次，從頭編譯約再用 110 分鐘。實際用量請以 GitHub 的 Billing 頁面為準（驗收清單第 7 項）
- **已知的限制**：
  - Qt 以 aqtinstall 的開發版（固定 commit）安裝，等它發行新版後改回正式版（記在待辦）
  - GitHub 會刪除 7 天沒用到的快取，所以階段驗收時多半要從頭編譯，一次約 110 分鐘的額度
  - macOS、Linux 只在 CI 上建置並執行單元測試，沒有實際執行程式（第六階段才實機測試）
- **請留意**：合併後 push 不會再自動執行 CI；要執行時在 Actions 頁面點「Run workflow」，或請 AI 執行（階段驗收以外，AI 會先詢問）

## 工作紀錄

### 2026-11-13

- 完成：建立分支 `m2-ci`，撰寫節點計畫；負責人確認：repo 維持私有，CI 完成後改為手動執行；可以安裝 GitHub CLI
- 完成：工作項目 1–7。CI 從第三次執行起，三個平台與格式檢查都通過
- 遇到的問題（都已修正，原因見「實作時的決定」）：
  - 本機以 `ci-windows` 設定時，用到 Visual Studio 內附的 vcpkg（VsDevCmd 改掉了 `VCPKG_ROOT`），而且找不到 pkgconf（沒有設定 `VCPKG_HOST_TRIPLET`）
  - 第一次執行（43380875037）：Windows 在安裝 Qt 時失敗，aqtinstall 3.3.0 不支援 Qt 6.12 在 Windows 的新目錄結構。失敗後還存下空的 vcpkg 快取，之後每次都會從頭編譯。改用 aqtinstall 的固定 commit、修正快取的儲存條件，並刪除空的快取
  - 第二次執行（43382424347）：Windows 找不到 pkgconf（修正還沒推送）。已編好的套件存成部分快取，第三次執行以前綴還原，不必重編
  - 程式本身沒有遇到只在 macOS、Linux 出現的編譯錯誤、警告或測試失敗
- 工作項目 6：在暫時的分支 `m2-ci-fail-demo` 把 `parse_screenshot_readsFile` 的預期值改錯（43384811604）。三個平台都顯示失敗，記錄中有失敗的測試名稱、實際值與預期值，測試記錄也上傳了；Windows 的作業也確認 `scripts\build.cmd` 在測試失敗時會讓步驟失敗。確認後刪除分支與它的快取
- code review（`/code-review`）：修正 5 項：DLL 複製的條件、host triplet 改設在共用的 preset、快取的 key、clang-format 固定版本、補寫工作紀錄。不修改 5 項：
  - 執行被取消時不存部分快取、快取不清除舊的套件：見決定 6
  - host 的工具也編 Debug 版：見決定 3
  - `-Werror` 無法關閉：目前只有 CI 與負責人的環境會建置，開放他人從原始碼建置之前再加選項（記在待辦）
  - 勾選與程式分開 commit、aa86432 同時修改了 preset 與 DLL 的複製：已 push 的歷史不改寫。勾選要等 CI 或本機驗證完成，依 commit 慣例以 `doc(roadmap)` 另外提交
- 實際的執行時間（每個作業；從頭編譯時，大部分是在編 vcpkg 的套件）：

  | 平台 | 從頭編譯 | 其中 vcpkg 的套件 | 使用快取 |
  |------|----------|-------------------|----------|
  | Windows | 23.5 分鐘 | 11–18 分鐘 | 4–5 分鐘 |
  | macOS | 4–4.5 分鐘 | 3 分鐘 | 1 分鐘 |
  | Linux | 10–12.5 分鐘 | 7.5–10 分鐘 | 2.5–4 分鐘 |

- 額度（每個作業無條件進位到分鐘，Windows ×2、macOS ×10）：一次完整執行，從頭編譯約 110 分鐘，使用快取約 25 分鐘，都比計畫的估計（250–450 分鐘）少。M2 共執行 5 次，約 280 分鐘
- 停在：交付驗收
- 下一步：負責人驗收。判定通過後進行工作項目 8：移除 push 的自動觸發、合併到 main、手動執行一次 CI
- 負責人驗收通過，沒有回報問題。移除 push 的自動觸發（工作項目 8），合併到 main；接著在 main 手動執行一次 CI
- 合併後在 main 手動執行 CI（[43388821485](https://github.com/terry0174/tsuzuku/actions/runs/43388821485)）：三個平台與格式檢查都通過。main 上還沒有快取，從頭編譯：Windows 23.5 分鐘、Linux 12.5 分鐘、macOS 4.5 分鐘，約 112 分鐘的額度；push main 時沒有自動執行。M2 共執行 6 次，約 390 分鐘

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|

## 結果

- 通過日期：2026-11-13（負責人判定全部通過，驗收紀錄沒有問題）
- 延後的項目：無
