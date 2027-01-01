# 參與 Tsuzuku

[English](CONTRIBUTING.md)

謝謝你幫忙。Tsuzuku 的開發方式比較特別：程式由 AI（Claude Code）撰寫，負責人決定要做什麼、逐一驗收每個節點，見 [docs/development_process.md](docs/development_process.md)。所以參與的方式是 issue。

## 回報錯誤

以「Bug report」的表單開 issue，附上：

- **版本**：「說明 → 關於 Tsuzuku」，按「複製」後貼上。除了版本、系統與函式庫，還有 Tsuzuku 存放資料的資料夾，其中可能有你的使用者名稱，可以換掉
- **發生了什麼事**：做了什麼、發生什麼事、原本預期如何；是不是每次都會發生
- **記錄檔**：「說明 → 開啟記錄檔資料夾」，最新的 `tsuzuku-<日期>-<時間>.log`。其中有開啟過的檔案路徑，請先看過，把不想公開的換掉
- **Windows 上當機之後**：同一個資料夾中的 `.dmp` 檔。它是程式的一部分記憶體，可能包含你的檔案名稱，願意公開再附上
- **打不開或顯示不對的檔案**：說明是什麼檔案（格式、大小、由什麼程式產生）。不要附上你沒有權利分享的漫畫或圖片；可以的話，做一個有同樣問題的小檔案

## 安全問題

例如特製的檔案讓 Tsuzuku 當掉、誤用記憶體：請私下回報，不要開 issue，見 [SECURITY.md](SECURITY.md)。

## 提出建議

以「Feature request」的表單開 issue：想做什麼、現在怎麼做。Tsuzuku 的目標是以 MangaMeeyaCE 為藍本、快速而簡單的看圖程式（[docs/project_plan.md](docs/project_plan.md)）；要不要做、什麼時候做，由負責人決定。

## Pull request

請先開 issue 討論想修改的地方。程式由 AI 依照計畫逐一節點撰寫，沒有先討論就送來的 pull request 可能接不上，可能會被關閉。要不要修改、怎麼修改，由負責人決定：合併你的 pull request，或在某個節點中撰寫。

## 翻譯

介面有英文、正體中文與簡體中文。簡體中文由 AI 照介面的用詞對照表翻譯，負責人抽看過；發現錯誤時，請開 issue 告訴我們。翻譯檔是 Qt Linguist 的格式，在 [resources/translations](resources/translations)。想加上其他語言時，請先開 issue。

## 建置與程式碼

各平台的建置與測試：[docs/BUILD.md](docs/BUILD.md)。程式碼與測試的慣例在 [CLAUDE.md](CLAUDE.md)，也就是 AI 遵循的說明。

## 授權

你貢獻的內容，與 Tsuzuku 同樣以 GNU 通用公共授權條款第 3 版或之後的版本授權。
