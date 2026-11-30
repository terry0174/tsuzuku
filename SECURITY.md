# Security policy / 安全政策

[English](#english) · [正體中文](#正體中文)

## English

Tsuzuku opens files that may come from anywhere: pictures and archives. A file made to crash it, to read or write memory it should not, or to use up memory or time without end is a security problem. Tsuzuku itself does not connect to the internet.

### Reporting a problem

Please do not open a public issue. Report it privately on GitHub: the **Security** tab of the repository, then **Report a vulnerability** ([the form](https://github.com/terry0174/tsuzuku/security/advisories/new)). Only the owner of the repository sees the report.

Include:

- The version (Help → About Tsuzuku, then Copy) and the system
- What happens, and how to make it happen
- A file that shows it, if you can: preferably a small one made for the purpose. Do not attach manga or pictures you have no right to share

Problems in the libraries Tsuzuku includes (Qt, libarchive, libzip, the image decoders) are welcome too. They are fixed by updating the library in a new version of Tsuzuku; please report them to the library as well.

### What happens next

The owner replies in the report, and the fix comes in a new version; you are credited if you wish. As with the rest of Tsuzuku, the code is written by an AI and checked by the owner ([CONTRIBUTING.md](CONTRIBUTING.md)).

### Supported versions

Fixes go into the newest version only: [the latest release](https://github.com/terry0174/tsuzuku/releases/latest).

## 正體中文

Tsuzuku 會開啟來自各處的檔案：圖片與壓縮檔。特製的檔案讓程式當掉、讀寫不該讀寫的記憶體，或無止境地耗用記憶體與時間，都是安全問題。Tsuzuku 本身不連網路。

### 回報問題

請不要開公開的 issue，改在 GitHub 私下回報：repo 的「Security」頁籤，再按「Report a vulnerability」（[表單](https://github.com/terry0174/tsuzuku/security/advisories/new)）。只有 repo 的負責人看得到回報。

請附上：

- 版本（「說明 → 關於 Tsuzuku」，按「複製」）與系統
- 發生了什麼事、怎麼重現
- 可以的話，附上會發生問題的檔案：最好是為此做的小檔案。不要附上你沒有權利分享的漫畫或圖片

Tsuzuku 內含的函式庫（Qt、libarchive、libzip、圖片的解碼器）的問題也歡迎回報。修正的方式是在 Tsuzuku 的新版本更新該函式庫；也請回報給該函式庫。

### 之後

負責人在回報中回覆，修正在新的版本發布；你願意的話，會列出你的名字致謝。與 Tsuzuku 的其他部分相同，程式由 AI 撰寫、負責人確認（[貢獻指南](CONTRIBUTING.zh-TW.md)）。

### 支援的版本

只修正最新的版本：[最新的版本](https://github.com/terry0174/tsuzuku/releases/latest)。
