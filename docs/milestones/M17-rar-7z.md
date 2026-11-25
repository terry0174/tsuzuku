# M17 RAR、7z、TAR 與檔名的編碼

- 狀態：驗收中。畫面在 2026-11-25 定案（待確認問題 1 選 A 並改變需求：不支援有密碼的 ZIP；2–7 照建議），寫進 project_plan（v2.75）
- 分支：`m17-rar-7z`
- 對應的工作項目：project_plan 5.1（進階壓縮檔支援；負責人決定不支援有密碼的 ZIP）；roadmap 待處理清單的 M12-R5（壓縮檔中的動畫再解壓縮一次）、M9-R1（以其他編碼重新開啟）

## 目標

- RAR（CBR）、7z（CB7）、TAR（CBT）與 ZIP 一樣可以看：縮圖模式的封面、開啟、翻頁
- solid 壓縮檔（7z 預設是 solid）循序翻頁流暢，往回翻不用從頭解壓縮
- 加密的 ZIP、RAR、7z 清楚說明不支援，不是籠統的「無法開啟」
- 檔名亂碼的壓縮檔，可以改用其他編碼重新開啟

## 範圍

- 包含：
  - 以 libarchive 讀取 RAR（RAR 1.5～4、RAR5）、7z、TAR：開啟時建立索引、讀取項目、檔名的解碼
  - solid 壓縮檔的循序解壓縮與快取
  - 加密的 ZIP、RAR、7z 的訊息（不支援解密）
  - 以其他編碼重新開啟（M9-R1）
  - 壓縮檔中的動畫：播放時沿用載入頁面時讀到的資料，不再解壓縮一次（M12-R5）
  - 大型壓縮檔的效能量測（Release）
  - 測試資料：單元測試與手動驗收用的 RAR、7z、TAR
- 不包含：
  - 有密碼的 ZIP（輸入密碼）：負責人決定不支援（2026-11-25，原本是 project_plan 5.1-1）
  - 分割的 RAR（`.part1.rar`）、自解壓縮檔（`.exe`）
  - RAR 4 以前的 solid 壓縮檔：libarchive 不能讀，說明不支援（待確認問題 8）
  - 寫入壓縮檔（新增、刪除壓縮檔中的檔案）

## 設計重點

### 現況

- ZIP、CBZ 以 libzip 讀取（M9）。RAR、7z、TAR（含 CBR、CB7、CBT）已經依檔頭認得格式、在縮圖模式顯示為壓縮檔，但開啟時顯示「不支援的壓縮檔格式（RAR）」
- 加密的 ZIP 項目顯示「已加密：還不支援密碼」
- 壓縮檔保持開著最近用過的 8 個，閒置 10 秒關閉；同一個壓縮檔一次只在一個執行緒讀取（`ArchiveBackend`）
- 檔名的編碼：名稱不是 UTF-8 的 ZIP 自動判斷 Shift-JIS、Big5、GBK（M9）；判斷錯了時只能改設定（全部的壓縮檔）
- 壓縮檔中的動畫：開始播放時再讀一次檔案，壓縮檔中的要再解壓縮一次（M12-R5）
- 函式庫：libarchive 3.8.9 已在相依套件中（含 zlib、bzip2、lzma、zstd），還沒有使用

### 定案（待確認問題 1–4）

**格式**（libarchive）：
- RAR 1.5～4（solid 的除外，待確認問題 8：說明「不支援 RAR 4 以前的 solid 壓縮檔」）、RAR5；7z 的常見方法（LZMA、LZMA2、BZip2、Deflate、PPMd、BCJ、BCJ2）；TAR（POSIX、GNU，壓縮過的 TAR 也可以，libarchive 自動解開）
- 照舊依檔頭判斷格式：副檔名錯了也能開（例如實際是 RAR 的 `.cbz`）
- 檔名：RAR5、7z 是 Unicode；舊的 RAR 與 TAR 不是 UTF-8 的檔名，同 ZIP 自動判斷 Shift-JIS、Big5、GBK（M9）
- 名稱的排序、壓縮檔中的資料夾、封面的規則都同 ZIP（M9）

**加密的 ZIP、RAR、7z**（待確認問題 1、2）：都不支援解密，說明原因：
- ZIP：負責人決定不支援有密碼的 ZIP（不詢問密碼）。加密的項目列得出，頁面與縮圖顯示讀取失敗，原因「已加密：不支援有密碼的 ZIP」
- RAR、7z：libarchive 不能解密（RAR 的解密也沒有開放的程式庫）
  - 只加密檔案內容：列得出項目；頁面與縮圖顯示讀取失敗，原因「已加密：不支援加密的 RAR」（7z 同）
  - 連檔名也加密（RAR 的「加密檔名」、7z 的「加密檔案名稱」）：整個壓縮檔無法開啟，原因「不支援加密的 RAR」

**solid 壓縮檔**（7-Zip 預設建立 solid 的 7z；RAR 可以選擇）：
- 要讀後面的項目，必須先解壓縮前面的全部資料
- 循序讀取：壓縮檔開著時記住解壓縮到哪裡，往後翻頁時接著解，不用從頭開始
- 快取（待確認問題 3）：解出的項目（檔案的內容，還不是解碼後的圖片）只放在記憶體，上限 256 MB（同頁面快取的預設），不加設定。途中經過的項目也留著：往前翻、跳回去看過的頁不用再解壓縮。超過上限時，先丟掉離目前讀到的位置最遠的
- 直接跳到很後面的頁（例如從縮圖模式開啟第 300 頁），或跳回快取已經丟掉的頁時，要從頭解壓縮：超過 0.2 秒時左下角出現載入中的圖樣（M16.5）
- 縮圖模式的封面：照舊是依名稱的第一張圖片，通常也是壓縮檔中的第一個，很快就讀得到
- 非 solid 的 RAR、7z 與 TAR：直接跳到要讀的項目

**動畫**（M12-R5）：播放壓縮檔中的動畫時，沿用載入頁面時讀到的資料，不再解壓縮一次（solid 的壓縮檔代價更大）；有 ICC 描述檔的動畫，開啟時解析一次，不是每一格重新解析

**效能**（project_plan 5.1-4）：Release 量測，記在實作時的決定：列出 1,000 頁的壓縮檔、循序翻頁、跳到最後一頁再跳回來、100 個壓縮檔的封面；solid 與非 solid 的 7z、RAR 各一

**測試資料**（待確認問題 4）：
- 7z、TAR：單元測試中以 libarchive 的寫入功能產生（同 ZIP 的 `ZipWriter`）；手動驗收的測試資料以 7-Zip 產生（這台電腦有安裝；沒有時略過 7z 的部分）
- RAR：從 libarchive 原始碼的測試資料取幾個小的 RAR 檔放進 `tests/`（BSD 授權，註明來源）：RAR4、RAR5、solid、加密、損毀；手動驗收的測試資料也用它們

### 定案：以其他編碼重新開啟（M9-R1，待確認問題 5–7）

自動判斷錯了（例如簡體中文的檔名判斷成日文）時，針對那一個壓縮檔改用其他編碼：

- 在哪裡選（待確認問題 5）：縮圖模式的右鍵選單加上「檔名的編碼」子選單：在壓縮檔上是那個壓縮檔；在壓縮檔中（位置在壓縮檔內）時，空白處的右鍵選單是目前的壓縮檔
- 可選的編碼（待確認問題 7）：自動判斷（括號中是判斷出的編碼）、Shift-JIS（日文）、Big5（正體中文）、GBK（簡體中文）、UTF-8；目前用的那一個打勾。名稱都是 UTF-8 或 Unicode 的壓縮檔（RAR5、7z、UTF-8 的 ZIP）不需要，子選單是灰色的
- 選了之後以那個編碼重新列出：在壓縮檔中時回到它的最上層（路徑可能改變），縮圖與封面重新產生
- 記住多久（待確認問題 6）：程式開著的期間；關閉後回到自動判斷（同 M13 決定不依每本書記住設定）

## 畫面

### 圖 1：檔名的編碼（右鍵選單）

```
+--------------------------+
| [1]                      |
| [2]                      |
+--------------------------+
| [3]                    > |+--------------------------+
+--------------------------+| [4]                      |
                            | [5]                      |
                            | [6]                      |
                            | [7]                      |
                            | [8]                      |
                            | [9]                      |
                            +--------------------------+
```

1. 開啟、以外部程式開啟、在檔案總管中顯示（照舊）
2. 剪下、複製、複製到剪貼簿、移到資源回收筒、重新命名、圖片資訊（照舊）
3. 檔名的編碼（新增）：在壓縮檔上；在壓縮檔中時，空白處的右鍵選單在「重新整理」之前
4. 自動判斷（Shift-JIS）：括號中是判斷出的編碼
5. Shift-JIS（日文）
6. Big5（正體中文）
7. GBK（簡體中文）
8. EUC-KR（韓文）（驗收時加上，M17-03）
9. UTF-8

目前用的那一個打勾；名稱都是 Unicode 的壓縮檔，3 是灰色的。

### 圖 2：加密的壓縮檔的訊息

```
+------------------------------------------------------------------+
| [1]                                                              |
+------------------------------------------------------------------+
|                                                                  |
|                              [2]                                 |
|                              [3]                                 |
|                                                                  |
|                        [4]                                       |
|                                                                  |
+------------------------------------------------------------------+
```

1. 選單列與工具列（照舊）
2. 圖示（驗收時加上，M17-02）：不支援的（加密、不支援的壓縮檔）是琥珀色的禁止符號；損毀等錯誤是紅色的裂開的圖片，同圖片的錯誤畫面
3. 「無法開啟這個壓縮檔」（M9），粗體
4. 連檔名也加密的 RAR、7z：原因、名稱、路徑各一行，「不支援加密的 RAR」「作品.cbr」「D:\…\作品.cbr」；損毀時最後一行是程式庫的訊息。版面同圖片的錯誤畫面（驗收時改，M17-01：原本是「不支援加密的 RAR：D:\…\作品.cbr」一行，置中）

只加密內容時（ZIP、RAR、7z），列得出頁，每頁的錯誤畫面與縮圖的提示說明「已加密：不支援有密碼的 ZIP」（RAR、7z 是「不支援加密的 RAR（7z）」），圖示也是不支援的圖示。

## 工作項目

- [x] 1. **讀取 RAR、7z、TAR**：`LibarchiveReader`：開啟時建立索引（項目、大小、時間、加密）、檔名的解碼、讀取項目（非 solid 跳過前面的項目）；`ArchiveFactory` 依格式選擇（要加的測試：新的 `test_LibarchiveReader`；7z、TAR 以 libarchive 產生，RAR 用測試資料）
- [x] 2. **solid 壓縮檔**：循序讀取（記住解壓縮到哪裡）與快取（要加的測試：往後讀不從頭解壓縮、往前讀用快取、超過上限時丟掉最遠的）
- [x] 3. **加密的 ZIP、RAR、7z**：錯誤的種類與文字（只加密內容、連檔名也加密）（要加的測試：`test_LibarchiveReader`、`test_ZipReader`、`test_ErrorText`；要改的既有測試：加密的 ZIP 的文字，交付時列出）
- [x] 4. **以其他編碼重新開啟**（M9-R1，畫面定案後）：右鍵選單、重新列出（要加的測試：`test_ArchiveBackend`、`test_MainWindow`）
- [x] 5. **動畫**（M12-R5）：播放時沿用載入頁面時讀到的資料；ICC 描述檔解析一次（要加的測試：`test_AnimationPlayer`、`test_PreviewPanel`）
- [x] 6. **效能**：Release 量測大型壓縮檔（solid 與非 solid），記在實作時的決定；需要時改善
- [x] 7. **測試資料、文件與截圖**：`make-test-folders.ps1` 加上 RAR、7z、TAR 與加密的 ZIP 的測試資料；project_plan（支援格式、4、4.1、4.2、4.3、4.4）、翻譯；截圖確認錯誤的提示與右鍵選單；驗收清單依實作補上細節

## 驗收清單

建置：先關閉開著的 Tsuzuku，以 Debug 建置（`scripts\build.cmd build`）；第 15–18 項用 Release（`scripts\build.cmd build dev-release`，程式是 `build\dev-release\tsuzuku.exe`）。測試資料：建置之後重新產生（`powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1`）。M17 加上 `archives-m17` 與 `archive-pages.7z`：RAR 由腳本寫出（不壓縮），solid 的 RAR5 與加密檔名的 RAR 取自 libarchive 的測試資料（只有文字檔）；7z 以 7-Zip 建立（沒有安裝 7-Zip 時沒有 7z）；TAR 以 Windows 的 tar.exe 建立。

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 縮圖模式開啟 `$env:TEMP\tsuzuku-test\archives-m17` | 有圖片的壓縮檔顯示封面：RAR4.cbr、RAR4 Shift-JIS.rar、RAR5.cbr、RAR 截斷.cbr、其實是 RAR.cbz、TAR.cbt、TAR gzip.cbt、7z solid.cb7、7z 非 solid.7z、7z 動畫.7z。`RAR5 solid（文字檔）.rar` 沒有圖片，是系統圖示。其他的滑鼠停在上面時，提示說明原因（第 5–8 項）。狀態列是「18 個壓縮檔」，錯誤的數目是 5（無法開啟的 5 個）。無法開啟的 5 個中，不支援的 `RAR 加密檔名.rar`、`7z 加密檔名.7z`、`RAR4 solid.rar` 是琥珀色的禁止符號，損毀的 `RAR 損毀.rar`、`7z 損毀.7z` 是紅色的裂開的圖片（M17-02） | |
| 2 | 逐一開啟 RAR4.cbr、RAR5.cbr、TAR.cbt、TAR gzip.cbt、7z solid.cb7、7z 非 solid.7z，從第一頁翻到最後一頁 | 每一頁正常顯示，頁上的標示依序是 RAR4-1～RAR4-5、RAR5-1～RAR5-5；TAR 與 7z 是 M17-1～M17-10 | |
| 3 | 開啟 `RAR4 Shift-JIS.rar`（名稱是 Shift-JIS 的位元組，沒有 RAR 的 Unicode 名稱） | 列出資料夾「ソ」、`ページ.jpg`、`表紙.jpg`，資料夾中是 `能.jpg`（建立時的名稱是 `ソ\能.jpg`，`\` 是 RAR 4 的資料夾分隔）。名稱沒有亂碼，沒有多出其他資料夾（表、ソ、能的第二個位元組與 `\` 相同，實作時的決定 4） | |
| 4 | 開啟 `其實是 RAR.cbz` | 照常開啟（依檔頭是 RAR5），3 頁：CBZ-1～CBZ-3 | |
| 5 | 只加密內容：開啟 `RAR 加密內容.cbr`、`7z 加密內容.7z`，與 `archives` 中的 `加密.zip` | 列得出頁。加密的頁（ZIP 是 001、002）的錯誤畫面與縮圖的提示：「已加密：不支援加密的 RAR」「已加密：不支援加密的 7z」「已加密：不支援有密碼的 ZIP」（ZIP 的下一行是加密方式 `ZIP (ZipCrypto)`）。錯誤畫面、縮圖與頁面滑桿的縮圖預覽的圖示是琥珀色的禁止符號（M17-02）。在 archives-m17 中，前兩個的封面是系統圖示，提示「無法讀取封面 001.jpg：已加密：…」 | |
| 6 | 連檔名也加密：開啟 `RAR 加密檔名.rar`、`7z 加密檔名.7z` | 與圖片的錯誤畫面相同的版面（M17-01，圖 2）：琥珀色的禁止符號、「無法開啟這個壓縮檔」，下面原因、名稱、路徑各一行：「不支援加密的 RAR」（7z 是「不支援加密的 7z」）、檔名、路徑 | |
| 7 | 開啟 `RAR4 solid.rar` | 同第 6 項的版面與圖示，原因是「不支援 RAR 4 以前的 solid 壓縮檔」；縮圖的提示也是 | |
| 8 | 損毀：開啟 `RAR 損毀.rar`（標頭的 CRC 不對）、`7z 損毀.7z`（只有前半）、`RAR 截斷.cbr`（RAR5 只有前半，像下載到一半） | 前兩個：同第 6 項的版面，圖示是紅色的裂開的圖片；原因「壓縮檔損毀」、名稱、路徑，最後一行是程式庫的訊息（`Header CRC error`、`Seek error`）。RAR 截斷：列出 001～003，第 1、2 頁正常，第 3 頁「壓縮檔中的資料損毀」，004、005 不列出（libarchive 把截斷的地方當作結尾，實作時的決定 7）。都不會當掉 | |
| 9 | `archives` 中對 `簡體中文（GBK）.zip` 按右鍵 →「檔名的編碼」 | 子選單：自動判斷（GBK）、Shift-JIS（日文）、Big5（正體中文）、GBK（簡體中文）、EUC-KR（韓文）、UTF-8；「自動判斷（GBK）」打勾 | |
| 10 | 選「Shift-JIS（日文）」，再開啟這個壓縮檔 | 名稱變成亂碼；在其中的空白處按右鍵 →「檔名的編碼」：「Shift-JIS（日文）」打勾，「自動判斷」的括號中仍是 GBK | |
| 11 | 在其中的空白處按右鍵 →「檔名的編碼」→「自動判斷（GBK）」 | 回到壓縮檔的最上層，名稱恢復 | |
| 12 | 回到 `archives`，對 `簡體中文（GBK）.zip` 再選「Shift-JIS（日文）」；關閉 Tsuzuku 再開啟，開啟這個壓縮檔 | 名稱正常：選的編碼只在程式開著的期間有效，再開啟時回到自動判斷 | |
| 13 | `archives-m17` 中，對 `RAR4 Shift-JIS.rar` 按右鍵；再對 `RAR5.cbr`、`7z solid.cb7` 按右鍵 | RAR4 Shift-JIS：「檔名的編碼」可以選，「自動判斷（Shift-JIS）」打勾。RAR5、7z：「檔名的編碼」是灰色的（名稱都是 Unicode） | |
| 14 | 開啟 `7z 動畫.7z`，看 `01 counter.gif` 與 `03 counter.webp` | 動畫照常播放（數字依序增加） | |
| 15 | Release：開啟 `$env:TEMP\tsuzuku-test\archive-pages.7z`（1,000 頁的 solid 7z），按住 → 連續翻頁 | 翻頁流暢 | |
| 16 | Release：按 End 到最後一頁，再按 Home 回到第一頁，再按 End | 第一次 End 要等約 18 秒（solid 的 7z 要從頭解壓縮到最後；libarchive 以單執行緒解壓縮，待處理清單 M17-R2），等待時左下角有載入中的圖樣。Home 很快。再按 End 又要等約 18 秒：解出的頁面共 1.2 GB，快取（256 MB）放不下，回到第一頁時丟掉了離它最遠的最後面的頁（實作時的決定 3） | |
| 17 | Release：按 D 切換成雙頁，從第一頁連續翻頁 | 翻頁流暢（修正前，雙頁讀頁面尺寸與正在看的頁互相讓對方從頭解壓縮，實作時的決定 14） | |
| 18 | Release：在 `archive-pages.7z` 的第 500 頁附近停 15 秒以上，再按 → | 很快翻到下一頁：正在讀的 solid 壓縮檔閒置 10 分鐘才關閉（修正前閒置 10 秒就關閉，再翻頁要從頭解壓縮約 9 秒；實作時的決定 16） | |
| 19 | （有的話）開啟自己收藏中的 RAR（CBR）與 7z，翻頁、跳到最後一頁 | 照常開啟、翻頁。這台電腦沒有 WinRAR，大型的 RAR 只能在驗收時確認（實作時的決定 14）；RAR 4 以前的 solid 壓縮檔說明不支援 | |
| 20 | 開啟 `$env:TEMP\tsuzuku-test\unicode` | `한국어.gif` 的名稱清楚，與其他名稱的字一樣大小（原本 Qt 取了其他軟體裝的字型，顯示得很亂；M17-03） | |
| 21 | `archives` 中開啟 `韓文（EUC-KR）.zip` | 名稱是亂碼：自動判斷分不出韓文與簡體中文，當作 GBK（實作時的決定 18）。在其中的空白處按右鍵 →「檔名的編碼」→「EUC-KR（韓文）」：回到壓縮檔的最上層，4 頁是 `01 표지.jpg`、`02 제1화.jpg`、`03 제2화.jpg`、`04 후기.jpg`，頁上的標示是 KR-1～KR-4 | |
| 22 | 關閉 Tsuzuku 再開啟；設定 →「進階」→「預設的編碼」選「韓文（EUC-KR）」，關閉設定，再開啟 `韓文（EUC-KR）.zip`；再開啟 `日文（Shift-JIS）.zip`、`中文（Big5）.zip`、`簡體中文（GBK）.zip` | 不用選就是韓文的名稱；其他三個的名稱照常（日文與中文的判斷不受影響）。驗收完把「預設的編碼」改回「日文（Shift-JIS）」 | |

RAR 的限制（libarchive）：不壓縮（stored）的項目不檢查 CRC，資料損毀時照樣交給解碼器（圖片可能有雜訊或無法解碼）；壓縮過的項目、7z 會檢查。這是程式庫的行為（工作項目 7 發現），所以損毀的測試資料改為標頭的 CRC 錯誤與截斷。

## 待確認問題

1. **範圍**：A. 照 roadmap 一個節點：RAR、7z、TAR，加上密碼保護的 ZIP 與以其他編碼重新開啟（M9-R1）；B. 分成兩個節點（**建議**）：M17 是 RAR、7z、TAR（含 solid、動畫的 M12-R5），M17.5 是密碼保護的 ZIP 與以其他編碼重新開啟（M9-R1）。兩部分互不相關，各有要討論的畫面，分開時規劃與驗收都比較集中
2. **加密的 RAR、7z**：libarchive 不能解密，RAR 的解密也沒有開放的程式庫：一律顯示不支援並說明原因；只加密內容時列得出頁，連檔名也加密時整個壓縮檔無法開啟（**建議**；roadmap 原本只寫 RAR，7z 也一樣）
3. **solid 壓縮檔的快取**：A. 只放在記憶體，上限 256 MB（同頁面快取的預設），不加設定（**建議**：一般一本漫畫放得下；跳到很遠的頁時從頭解壓縮，有載入中的圖樣）；B. A 再加上設定（「進階」頁簽）調整上限；C. 記憶體放不下時寫到暫存資料夾（project_plan 原本的寫法；解出的頁面會暫時寫到磁碟，關閉時刪除）
4. **測試用的 RAR 檔**：A. 從 libarchive 原始碼的測試資料取幾個小的 RAR 檔（BSD 授權，放進 `tests/`，註明來源）：RAR4、RAR5、solid、加密、損毀（**建議**）；B. 負責人以 WinRAR 製作測試用的 RAR 檔

負責人（2026-11-25）：1 選 A，但改變需求：不支援有密碼的 ZIP；2–4 照建議。所以本節點包含以其他編碼重新開啟（M9-R1），它的畫面另外確認（待確認問題 5–7）。

5. **在哪裡選檔名的編碼**：A. 縮圖模式的右鍵選單：壓縮檔上是那個壓縮檔，在壓縮檔中時空白處是目前的壓縮檔（**建議**，圖 1：亂碼的檔名是在縮圖模式看到的）；B. 「檢視」選單，對目前的壓縮檔（在壓縮檔外時是灰色的）
6. **記住多久**：A. 程式開著的期間，關閉後回到自動判斷（**建議**，同 M13 決定不依每本書記住設定）；B. 記在設定中，下次開啟同一個壓縮檔時照用
7. **可選的編碼**：自動判斷（括號中是判斷出的編碼）、Shift-JIS（日文）、Big5（正體中文）、GBK（簡體中文）、UTF-8；名稱都是 Unicode 的壓縮檔不需要，子選單是灰色的（**建議**）

負責人（2026-11-25）：5–7 照建議。

實作開始時發現（2026-11-25）：libarchive 不能讀 RAR 4 以前的 solid 壓縮檔（RAR5 的 solid 可以）：從第二個檔案起回報「RAR solid archive support unavailable」。另外更正待確認問題 2 的說明：RAR 的解密沒有「開放原始碼」的程式庫，但 RARLAB 公開了可以免費使用的 UnRAR 原始碼（授權允許在其他軟體中解壓縮 RAR，不能用來做 RAR 的壓縮程式，不是開放原始碼的授權）。

8. **RAR 4 以前的 solid 壓縮檔**：A. 說明不支援（**建議**：不增加相依套件；WinRAR 預設不建立 solid 壓縮檔，RAR5 的 solid 可以讀）；B. 加入 UnRAR 程式庫讀取 RAR（solid 的 RAR4 也能讀；它也能解密，但依不支援密碼的決定不做）

負責人（2026-11-25）：8 選 A，不加 UnRAR。

實作時發現（2026-11-25）：libarchive 讀 7z 時，LZMA、LZMA2 的字典與 PPMd 的記憶體照標頭的宣告配置，沒有上限（libarchive 把 liblzma 的上限設為無限）。把 7-Zip 建立的 7z 改了標頭中的一個位元組，219 位元組的檔案讀取時就配置約 4 GB。實際寫入的記憶體很少，但系統的「認可的記憶體」（commit）增加 4 GB；同時讀幾個這樣的檔案時，可能用完系統的上限，Tsuzuku 或其他程式配置記憶體失敗。壓縮過的 TAR 的 xz、lzma 也一樣（都可以宣告約 4 GB）。這是 M9 的 libzip 同樣的問題，當時負責人同意以 overlay port 把上限設為 256 MiB。其他的有上限：
- ZIP：256 MiB（M9），讀完一頁就釋放
- RAR5：64 MB（libarchive 的上限）；RAR4：256 MB（PPMd，格式本身的上限）；zstd：128 MiB（zstd 的預設）
- RAR、7z、TAR 的解壓縮器在壓縮檔開著時留著（最多同時開著 8 個，閒置 10 秒關閉）。7z 實測：內容 3 MB、改過標頭的 7z 讀完第一頁、壓縮檔還開著時配置 4,105 MB，關閉後釋放。資料夾中都是這樣的檔案時，最多約 32 GB
- 正常的壓縮檔：7-Zip 26.06 的字典是預設 32 MB、最大（Maximum）128 MB、最大壓縮（Ultra）256 MB（內容較小時配合縮小）；xz 最大的預設 64 MiB；WinRAR 預設 32 MB。實測內容 70 MB 的 7z 開著時，預設的配置 33 MB，最大壓縮的 97 MB

另外發現 M9 的既有問題：libzip 的上限是 liblzma 的記憶體上限，比較的是字典加上解壓縮器本身，所以字典剛好 256 MiB 時就超過。7-Zip 26.06 以最大壓縮建立 LZMA 的 ZIP（內容 300 MB）時，Tsuzuku 讀取失敗（「太大」）。漫畫的 ZIP 幾乎都是不壓縮或 Deflate，影響很小。M9 寫的「正常的壓縮檔最多用 64 MiB」是舊版 7-Zip 的數字。

9. **7z、xz 的字典大小的上限**：A. 比照 M9 的 libzip：加上 libarchive 的 overlay port（`vcpkg-ports/libarchive`，以 patch 修改），7z 的 LZMA、LZMA2 的字典與 PPMd 的記憶體、xz 與 lzma 的字典都以 256 MiB 為上限（包含 256 MiB 本身），超過的無法讀取，說明「太大」；M9 的 libzip 的上限也改為容得下 256 MiB 的字典（**建議**：正常的壓縮檔最大是 7-Zip 最大壓縮的 256 MB，都不受影響；要修改相依套件，之後更新 libarchive 時 patch 要跟著維護）；B. 不修改 libarchive，接受這個風險；C. 自己解析 7z 的標頭，先檢查字典大小再交給 libarchive（7z 的標頭通常也壓縮過，要自己解壓縮再解析，等於另寫一個 7z 標頭的解析器；xz 也要另外處理）

負責人（2026-11-25）：9 照建議（A），優先完成 M17 的程式。M17 完成後再討論記憶體的優化；優化時提醒負責人：這部分目前修改了其他套件的程式碼（`vcpkg-ports`），有更好的方案時優先改掉（roadmap 待處理清單 M17-R1）。

## 實作時的決定

1. **工作項目 1、2 一起完成**：libarchive 寫出的 7z 都是 solid，讀取器一開始就要能循序讀 solid 壓縮檔，所以 solid 的循序讀取與快取（工作項目 2）和讀取 RAR、7z、TAR（工作項目 1）一起完成；快取（`ArchiveDataCache`）先單獨 commit，有自己的測試
2. **讀取的方式**（`LibarchiveReader`）：libarchive 只能從頭到尾依序讀。開啟時讀過全部的標頭建立索引；讀取項目時，要讀的在目前的位置之後就接著往後讀，否則從頭開始。不是 solid 的壓縮檔跳過中間的項目（RAR、TAR 以 seek 跳過資料）。判斷 solid：
   - 7z 一律當作 solid：7z 跳過項目時不解壓縮，不是 solid 的也沒有額外的代價
   - RAR5 看主標頭的旗標
   - TAR 有壓縮時（gzip 等是一整個串流）
   - solid 的 RAR5 與壓縮過的 TAR，libarchive 跳過項目時也要解壓縮，所以列出時順便把內容放進快取
3. **快取**（`ArchiveDataCache`，待確認問題 3）：
   - 解出的項目的內容，全部的壓縮檔共用 256 MB；大於上限四分之一（64 MB）的項目不留
   - 超過上限時照定案「先丟掉離目前讀到的位置最遠的」：先丟其他壓縮檔的（最久沒讀的那一個先丟），再丟正在讀的壓縮檔中離目前的位置最遠的
   - 目前的位置是要讀的項目：往後讀時，途中經過的項目以要讀的那一個為準（從第 1 頁跳到第 300 頁時，留下第 300 頁附近的），列出時以第一個項目為準；剛解出的項目就是最遠的時不留
   - 索引也留著（最多 32 個壓縮檔）：閒置 10 秒關閉（`ArchiveBackend`）後再開啟時不用重新列出。以路徑、大小、修改時間區分，檔案改變後不會用到舊的
4. **檔名**：7z、RAR5 的檔名是 Unicode。RAR4 沒有 Unicode 名稱的項目與 TAR 是位元組（libarchive 照原樣給），不是 UTF-8 時同 ZIP 自動判斷 Shift-JIS、Big5、GBK。符號連結、硬連結與裝置不列出（不是頁面）。RAR 4 沒有 Unicode 名稱時，libarchive 把名稱中所有的 `\`（RAR 4 的資料夾分隔）換成 `/`，雙位元組文字的第二個位元組是 0x5C 的也一起換掉（Shift-JIS 的表、ソ、能等，例如「表紙.jpg」變成資料夾）：先換回 `\` 再解碼，解碼後的分隔再換成 `/`（Windows 的檔名中沒有 `/`）。舊版 WinRAR 在日文 Windows 上建立的 RAR 可能沒有 Unicode 名稱
5. **壓縮過的 TAR**：支援 gzip、bzip2、xz、lzma、zstd（libarchive 內建的，不執行外部程式），依檔頭判斷。副檔名照舊是 `.tar`、`.cbt`（project_plan 的支援格式）；`.tar.gz`、`.tgz` 等不是壓縮檔的副檔名，在縮圖模式不顯示為壓縮檔，要支援時另外決定
6. **加密**：只加密內容的項目列得出、讀取時是「已加密」，細節是格式（RAR、7z）；連檔名也加密時無法開啟，也是「已加密」。訊息的文字在工作項目 3。solid 而且連檔名也加密的 RAR 4 說明已加密，不是不支援 solid
7. **損毀**：libarchive 讀 RAR5 時，標頭被截斷的地方有時當作壓縮檔的結尾（列出截斷之前的項目，不是錯誤），有時回報錯誤（整個壓縮檔損毀），從 libarchive 的 API 分辨不出來。
   - 沒有任何項目的 RAR 當作損毀（WinRAR 不會建立沒有項目的 RAR）
   - 截斷在中間時只列出前面的項目，是 libarchive 的限制
   - 標頭中的大小是負數時，當作不知道大小
   - RAR5 的字典大於 64 MB 時，libarchive 拒絕讀取（「Declared dictionary size is not supported」），顯示壓縮檔損毀。WinRAR 預設 32 MB，很少遇到
8. **測試資料**：放在 M9 的 `tests/archives`，測試用的壓縮檔集中在同一個資料夾，說明合併到那裡的 README。
   - RAR 取自 libarchive 的測試資料
   - 另外修改主標頭，做了兩個 solid 的 RAR 4：`rar4-solid-flag.rar`、`rar4-solid-encrypted-names.rar`
   - 7z 以 7-Zip 建立；TAR 以 Python 產生
9. **模糊測試**：比照 M9 的 `fuzz_zip` 加上 `fuzz_libarchive`（RAR、7z、TAR：列出、依序讀取項目），起始語料是 `tests/archives`，CI 的模糊測試工作也執行它。本機執行 3 分鐘（同 CI 的 `-rss_limit_mb=2048`）：247,736 次，沒有當機或記憶體錯誤，最多使用 331 MB。只在記憶體中的壓縮檔不用快取，快取的部分由單元測試確認
10. **解壓縮的記憶體上限**（待確認問題 9 選 A）：
    - `vcpkg-ports/libarchive`：vcpkg 的 libarchive port（baseline 的 3.8.9）加上 `limit-dictionary.patch`。7z 的 LZMA、LZMA2 的字典與 PPMd 的記憶體大於 256 MiB 時拒絕（比較字典本身，256 MiB 可以）；xz、lzma 的記憶體上限由無限改為 257 MiB（liblzma 比較的是整個解壓縮器，比字典多一點）。拒絕時回報 `ENOMEM`
    - `vcpkg-ports/libzip`：`LIMIT_LZMA_WINDOW` 由 256 MiB 改為 257 MiB，容得下 256 MiB 的視窗
    - `LibarchiveReader` 把 libarchive 的 `ENOMEM` 對應為「太大」（`TooLarge`），不是損毀：無法開啟、無法讀取的訊息都是
    - 測試資料是真的壓縮檔，只改宣告的大小（`tests/archives` 的 README）：256 MiB 讀得出來、超過的是「太大」。修改之前執行，超過的 4 個都照樣讀出、libzip 的 256 MiB 讀取失敗，確認測試重現了問題。`dictionary-4gib.7z` 也是模糊測試的起始語料，patch 不見時模糊測試立即失敗（同 M9 的 `lzma-3gb-window.zip`）
11. **加密的訊息**（工作項目 3，圖 2）：
    - 讀取器的 `detail` 以格式開頭：ZIP 是「ZIP（加密方式）」，例如 `ZIP (AES-256)`；RAR、7z 是格式的名稱。訊息依格式選擇：頁面與縮圖是「已加密：不支援有密碼的 ZIP」「已加密：不支援加密的 RAR（7z）」，無法開啟的壓縮檔是「不支援加密的 RAR（7z）」
    - 不知道格式時（例如 libzip 自己回報加密，`detail` 是它的訊息）：「已加密：不支援」「不支援加密的壓縮檔」
    - RAR 4 以前的 solid 壓縮檔：「不支援 RAR 4 以前的 solid 壓縮檔」（待確認問題 8），原本會顯示「不支援的壓縮檔格式（RAR 4 solid）」
    - 無法開啟的加密壓縮檔，縮圖模式不再在下一行附上程式庫的訊息：那是格式，原因已經寫了（同不支援的格式）
    - 頁面與封面也一樣（縮圖的提示、頁面的錯誤畫面、圖片資訊、錯誤清單）：RAR 4 以前的 solid 壓縮檔的提示是「無法開啟：不支援 RAR 4 以前的 solid 壓縮檔」；細節只是格式的名稱（加密的 RAR、7z）或 RAR 4 solid 時不顯示，ZIP 的細節有加密方式（`ZIP (ZipCrypto)`），照舊顯示。工作項目 7 截圖時發現：原本提示是 M9 的「尚未支援」，錯誤畫面的最後一行只有「7z」
12. **以其他編碼重新開啟**（工作項目 4，圖 1）：
    - 選擇記在 `ArchiveBackend`（以壓縮檔的路徑區分），程式開著的期間有效。選了之後關閉那個壓縮檔，以選的編碼重新開啟（不判斷，選的編碼當作預設的編碼）。照舊：UTF-8 的名稱（旗標、Unicode 欄位，或本身是合法的 UTF-8）照原樣，選的編碼用在其他名稱
    - 子選單的資訊（括號中判斷出的編碼、是否灰色）取自最近一次開啟時記下的：建立選單時不開啟壓縮檔，大型 solid 壓縮檔要解壓縮整個才列得出。縮圖模式中看得到的壓縮檔都為了封面開啟過；還沒開啟過的照常可以選，「自動判斷」不加括號
    - 判斷出的編碼取自以設定開啟時，選了其他編碼之後仍然顯示；改變設定中的編碼後重新判斷
    - 選了之後：在那個壓縮檔中時回到它的最上層重新列出；它的封面縮圖重新產生（名稱的順序可能改變，封面可能是另一張圖）
    - 只在圖 1 的兩個位置（壓縮檔上、壓縮檔中的空白處）；壓縮檔中的壓縮檔不開啟，沒有這個子選單
    - solid 壓縮檔解出的內容不用重新解壓縮：快取以項目的位置區分，與名稱無關
13. **動畫**（工作項目 5，M12-R5）：
    - 頁面載入器（`PageLoader`、`ReadingLoader`）讀到動畫（兩格以上）時，把讀到的檔案留在 `LoadedImage::file`；播放器開始播放時從它解碼，不再讀一次，壓縮檔中的也就不再解壓縮一次。只有動畫保留，頁面快取把它算進用量；沒有它時照舊讀檔
    - ICC 描述檔：`AnimationDecoder` 在第一格解析，之後的格子沿用同一個色彩空間（Qt 把轉換表留在其中，也不必每格重建）；某一格的描述檔或宣告的色彩空間不同時才重新解析。`ColorManagement` 分成解析（`ResolveColorSpace()`）與轉換兩步，原本的一步照舊可用
    - 測試的 ICC 動畫：在 `webp/animation.webp` 的 VP8X 之後插入 Display P3 的 ICCP chunk，在測試中產生
14. **效能**（工作項目 6，Release）：以量測程式（不放進 repo）產生 1,000 頁的 JPEG（1200×1700，平均 829 KB，共 809 MB），以 7-Zip 建立 solid（預設）與非 solid 的 7z、TAR、不壓縮的 ZIP，經過 `ArchiveBackend` 量測。修正後：

    | 項目 | solid 7z | 非 solid 7z | TAR | ZIP |
    |------|----------|-------------|-----|-----|
    | 列出 1,000 頁 | 7 ms | 15 ms | 43 ms | 18 ms |
    | 循序翻頁，每頁 | 61 ms | 8.8 ms | 0.9 ms | 1.2 ms |
    | 跳到最後一頁 | 63 秒 | 14 ms（修正前 7 秒） | 34 ms | 1 ms |
    | 回到第一頁 | 14 ms | 11 ms | 1 ms | 0.9 ms |
    | 雙頁讀頁面尺寸與翻頁交錯 30 次 | 3.6 秒（修正前 798 秒） | 0.5 秒（修正前 107 秒） | 30 ms | 33 ms |

    100 個 solid 7z（各 20 頁）的封面：每個 12 ms。修正後量測時電腦的負載較高（沒有修改的 ZIP 也慢了約 1.7 倍），數字以相對的關係為準。
    - 修正一：7z 原本一律當作 solid，非 solid 的 7z 跳頁時把途中的項目都解壓縮放進快取。改為讀第一個以外的項目時判斷是否 solid：開一個新的 pass，看 libarchive 為第一個與最後一個檔案的資料 seek 到哪裡（同一個區塊就是 solid），在解壓縮之前停止，結果隨索引保留。非 solid 的 7z 讀過資料之後，往前跳過項目時重新開始一個 pass，直接 seek 過去（libarchive 讀過資料之後會依序解壓縮途中的每個區塊）
    - 修正二：雙頁的頁面尺寸（`PageSizeScanner` 從第一頁讀起）與正在看的頁共用一個解壓縮的位置，互相讓對方從頭解壓縮。改為兩個 pass 輪流使用，選往後讀時經過最少項目的那一個；兩個都到不了時，重新開始最久沒用的那一個。兩個 pass 共用檔案，各以自己的位置讀取（Windows 以 `OVERLAPPED` 指定位置）。讀頁面的開頭時不改變快取「目前讀到的位置」，不會擠掉正在看的頁附近的內容
    - libarchive 的限制：solid 7z 的解壓縮約 14～16 MB/s（liblzma 單執行緒）。同一個檔案讀完：libarchive 56 秒、7-Zip 單執行緒 34 秒、7-Zip 多執行緒 7 秒。所以大型 solid 7z 跳到很後面的頁要等（790 MB 約 1 分鐘，左下角有載入中的圖樣；一般 100 MB 的一本約 6 秒）。改善要換解壓縮的程式庫，記在待處理清單 M17-R2
    - RAR：這台電腦沒有 WinRAR，無法建立大型的 RAR 量測；驗收時以實際的檔案確認
    - 兩個 pass 的記憶體：solid 壓縮檔的兩個 pass 都在讀時，各有一份解壓縮器（7z 的字典 32～256 MB），記在 M17-R1
15. **手動驗收的測試資料**（工作項目 7，`make-test-folders.ps1` 的 `archives-m17`）：
    - RAR 由腳本寫出（不壓縮）：RAR 4、RAR5、副檔名錯了的、Shift-JIS 名稱的 RAR 4。libarchive 的測試資料中，只加密內容與損毀的 RAR 只有文字檔，不是頁面，畫面上看不到訊息，所以改由腳本寫出：標示為加密的 RAR 4（檔案標頭的加密旗標，內容沒有真的加密；libarchive 依旗標判斷，與真的加密的 RAR 一樣）、標頭的 CRC 錯誤、截斷一半的 RAR5。solid 的 RAR5 與加密檔名的 RAR 仍取自 libarchive（只有 WinRAR 能建立）
    - libarchive 3.8.9 不檢查不壓縮（stored）的 RAR 項目的 CRC：RAR 4 讀完資料就回報結尾，跳過檢查；RAR5 不壓縮的項目不走到檢查。壓縮過的項目與 7z 會檢查。所以資料損毀的 RAR 看不出來（腳本寫出的都不壓縮），不做這種測試資料；交付時說明，建議回報 libarchive（負責人：不需要）
    - 7z 以 7-Zip 建立；TAR 以 Windows 的 tar.exe，以路徑指定（Git 的 GNU tar 排在 PATH 前面時會把 `C:` 當成遠端主機，TAR 沒有寫出）。7-Zip、tar.exe 失敗時腳本停止，不會默默少了測試資料
    - `archive-pages.7z`：1000-images 的 1,000 頁，7-Zip 預設的 solid（一個區塊），232 MB，解出 1.2 GB；驗收大型 solid 7z 的翻頁。Release 量測（工作項目 6 的量測程式）：列出 11 ms，循序每頁 17.5 ms（最多 28 ms），跳到最後一頁 18 秒，回到第一頁 26 ms，再跳到最後一頁 17 秒（快取放不下整本，回到第一頁時丟掉了最後面的頁），雙頁讀頁面尺寸與翻頁交錯 30 次 1.1 秒
16. **程式碼審查的修正**（交付前的 /code-review，工作紀錄有各項的 commit）。行為與設計上的改變：
    - 正在讀的 solid 壓縮檔（最後讀取頁面的那一個，解壓縮到一半）閒置 10 分鐘才關閉，其他照舊 10 秒（M9）：一頁看超過 10 秒時，關閉後再開啟要從頭解壓縮到正在看的頁（`archive-pages.7z` 第 500 頁約 9 秒）。只多留一個解壓縮器（7z 的字典 32～256 MB），記憶體在 M17-R1 一起討論
    - 7z 是否 solid：前兩個或最後兩個檔案在同一個區塊（原本比較第一個與最後一個，幾個區塊的 solid 7z 會判斷錯）
    - 快取：列出時解出的內容（solid 的 RAR 5、壓縮過的 TAR，例如為了封面）不當作「最近讀的」，先丟它們的；閒置關閉後再開啟的讀取器沿用快取中讀到的位置；讀頁面的開頭之後緊接著讀整頁時，沿用讀開頭時解出的內容；資料損毀的項目記住，再讀時直接回報
    - 截斷或損毀：列出時就要解壓縮的 solid 壓縮檔，列出項目之後串流結束時，列出之前的項目（同實作時的決定 7 的不是 solid 的壓縮檔）；只加密內容的項目之後損毀的，說明損毀而不是加密的檔名
    - 名稱：pax 的 TAR 項目是 UTF-8，依項目的格式當作 Unicode；RAR 4 的 Unicode 名稱取得位元組時暫時把執行緒的 locale 設為 UTF-8（Windows 的 C locale 把 Café 的 é 變成一個位元組 E9）；名稱一律 NFC；讀標頭之前清除 errno（libarchive 轉換名稱失敗時，errno 若是之前留下的 `ENOMEM` 就結束程式）
    - lzma 壓縮的 TAR：比照 libarchive 依第一個位元組與字典大小判斷（沒有魔術數字）
    - 介面：「檔名的編碼」的快速鍵由 E 改為 M（與「在檔案總管中顯示」重複）；名稱像壓縮檔的資料夾中沒有這個子選單；選了編碼之後，瀏覽記錄與錯誤清單不留那個壓縮檔的舊路徑（比照設定中的編碼）；錯誤清單中無法列出的位置，訊息不重複原因已有的格式
    - 圖片快取：預載的頁數與動畫可用的記憶體以正在看的頁估計其他頁時，不算動畫的檔案（M12-R5 之後，正在看大的動畫檔時預載變少）
    - 沒有修改：solid 壓縮檔中 CRC 錯誤的頁，讀開頭也失敗（雙頁不知道它的尺寸）。那一頁本身就顯示不了，只影響錯誤頁的配對；只讀開頭要再從頭解壓縮一次，不值得
17. **驗收的調整：錯誤的版面與不支援的圖示**（M17-01、M17-02，負責人提出）：
    - 無法開啟的資料夾與壓縮檔，縮圖模式改用圖片的錯誤畫面（`PageErrorView`）說明：圖示、標題（「無法開啟這個壓縮檔」「無法開啟這個資料夾」）、原因、名稱、路徑各一行，有程式庫或系統的訊息時在最後一行；沒有格式那一行。附不附訊息照舊：找不到、拒絕存取、不是資料夾、不支援、加密時不附（原因已經說明）
    - 「不支援」的範圍（`IsUnsupported()`）：加密的頁與壓縮檔、不支援的壓縮檔（格式、RAR 4 以前的 solid）、不支援的壓縮方式、這個版本不能解碼的圖片格式（HEIC，或解碼器不支援的功能）。其他都是錯誤：找不到、拒絕存取、損毀、太大（設定的上限）、記憶體不足，以及不明的格式（不是圖片或已損毀，分不出來）
    - 不支援的圖示：圓圈加一條斜線（禁止符號），VS Code 淺色主題的警告色 `#BF8803`，深淺主題相同（錯誤圖示也固定是錯誤色 `#F85149`）；在深色與淺色的背景上都清楚，對比與錯誤色相近。不做成「裂開的圖片」的變化：縮圖小時兩個圖示要靠形狀分得出來，壓縮檔也用同一個圖示
    - 用在縮圖、錯誤畫面（預覽、閱讀模式與縮圖模式）、頁面滑桿的縮圖預覽。狀態列的錯誤數與錯誤清單照舊，不支援的也算在錯誤數中
    - 壓縮檔只有封面讀不到時（只加密內容的 RAR、7z），照舊是系統圖示（M9：與資料夾相同），提示說明原因
18. **驗收的調整：韓文**（M17-03，負責人提出）：
    - 顯示：這台電腦上，Qt 為韓文找字型時取到其他軟體裝的「Ami R」，小字顯示很亂。啟動時指定 Windows 的韓文以 Malgun Gothic（Windows 內建）顯示（`ApplyFontFallbacks()`），整個介面都是；macOS、Linux 不指定，由系統的備援字型決定
    - 檔名的編碼加上 EUC-KR：以 code page 949 解碼，含 Windows 的延伸（瀏覽器讀 EUC-KR 也是這樣）；設定的預設編碼（`cp949`）與「檔名的編碼」子選單都可以選
    - 自動判斷：EUC-KR 的韓文字（B0A1–C8FE）與 GBK 的一級漢字是相同的位元組範圍，代價相同，分不出來。分不出來時韓文排在最後（預設的編碼、Big5、GBK、Shift-JIS、EUC-KR），所以韓文的檔名判斷為 GBK，要選 EUC-KR 或把預設的編碼設為韓文。日文與中文的判斷不變；預設的編碼設為韓文時，日文、正體與簡體中文的判斷也不變（測試確認）。要分得出來需要字頻表，等需要時再說

## 驗收說明

**第一次交付（2026-11-25）**：

- **完成**：工作項目 1–7。全部 86 個測試執行檔通過，建置沒有警告，格式檢查與 clang-cl 檢查（192 個檔案）通過
- **CI 沒有執行**：GitHub 的免費額度到 12 月才重置，依負責人的決定不重試，重置後補跑（`v0.3.0`、`v0.4.0`、main 的 M16.5、M16.6，與本節點）。替代：在本機以 CI 的 Windows 設定（`ci-windows`，Release）建置並執行全部測試，86 個全部通過、沒有警告（libarchive、libzip 的 overlay 也以 CI 的 Release triplet 重新建置）；macOS、Linux 只以 clang-cl 檢查過（程式碼審查發現 macOS 的名稱會是 NFD，已修正）
- **建置**：先關閉開著的 Tsuzuku，以 Debug 建置（`scripts\build.cmd build`）；第 15–18 項用 Release（`scripts\build.cmd build dev-release`）。測試資料要重新產生（`powershell -ExecutionPolicy Bypass -File scripts\make-test-folders.ps1`，要先建置；M17 加上 `archives-m17` 與 `archive-pages.7z`，7z 要有安裝 7-Zip；全部約 2.9 GB）
- **要驗收的**：驗收清單第 1–19 項（第 19 項是您收藏中的 RAR、7z，有的話）
- **新的功能**：
  - RAR（RAR 1.5～4、RAR5、CBR）、7z（CB7）、TAR（CBT，也可以是 gzip、bzip2、xz、lzma、zstd 壓縮過的）與 ZIP 一樣可以看：縮圖模式的封面、開啟、翻頁；照舊依檔頭判斷格式
  - solid 壓縮檔：往後翻接著解壓縮，途中解出的頁留在記憶體（全部的壓縮檔共用 256 MB），往回翻不用重新解壓縮；跳到很後面的頁要等
  - 加密：有密碼的 ZIP、加密的 RAR、7z 都說明不支援（不詢問密碼）；連檔名也加密的無法開啟，說明原因
  - 縮圖模式的右鍵選單「檔名的編碼(M)」：針對單一壓縮檔改用其他編碼（M9-R1），程式開著的期間有效
  - 壓縮檔中的動畫，播放時沿用載入頁面時讀到的資料，不再解壓縮一次；ICC 描述檔只解析一次（M12-R5）
- **改了既有的測試**（請確認）：
  - `test_ArchiveFactory`、`test_ArchiveBackend`、`test_DecodeCheck`：原本預期 RAR 不支援，改為讀得出來、損毀，與 RAR 4 以前的 solid 壓縮檔不支援
  - `test_ZipReader` 的 `read_encrypted_isEncrypted`：`detail` 由 `ZipCrypto` 改為 `ZIP (ZipCrypto)`（訊息依格式選擇）
  - `test_ErrorText` 的 `reasonText_readFailure_namesWhyItWasNotRead` 中 `encrypted` 那一列：不知道格式時的文字
  - `test_DecodeCheck` 的 `run_archive_reportsEachImageInIt`：記錄中的 `Encrypted: ZIP (ZipCrypto)`
  - `test_ThumbnailPanel` 的 `itemsReady_archiveCannotBeOpened_saysWhy`：加上「已加密」那一列，以及是否附上程式庫訊息的檢查
- **程式碼審查**：交付前以 `/code-review` 審查整個節點，15 項（重要 13、小問題 2），另有 9 項因數量上限沒有列出的小問題。修正 22 項，各自先寫能重現的測試（修改前失敗）；不修改 1 項（solid 壓縮檔中 CRC 錯誤的頁讀開頭也失敗，理由見實作時的決定 16）；1 項是已 push 的 commit 的問題，無法修正（`7d9c1eb` 改了行為，測試在下一個 commit `5edf2b5`）。比較嚴重的：讀取時可能讀到已釋放的記憶體；errno 留著 `ENOMEM` 時 libarchive 會結束整個程式；Windows 上 Latin-1 範圍的 Unicode 名稱（Café）變成亂碼；macOS 上的名稱是 NFD；正在讀的 solid 壓縮檔閒置 10 秒就關閉，下一次翻頁從頭解壓縮。行為上的改變見實作時的決定 16
- **自我驗證**：截圖確認縮圖與提示、右鍵選單與「檔名的編碼」子選單（RAR 4 的 Shift-JIS、GBK 的 ZIP、灰色的 RAR5 與 7z）、無法開啟的訊息、加密頁的錯誤畫面、7z 中的動畫播放；Release 量測 `archive-pages.7z`（實作時的決定 15）。截圖時發現並修正 RAR 4 solid 的提示（M9 的「尚未支援」）與錯誤畫面多一行格式名稱
- **已知的限制**：
  - libarchive 以單執行緒解壓縮 solid 7z，約 15 MB/s：大型的跳到很後面的頁要等（`archive-pages.7z` 約 18 秒），待處理清單 M17-R2
  - 不支援 RAR 4 以前的 solid 壓縮檔、加密的 RAR 與 7z、有密碼的 ZIP、分割的 RAR、自解壓縮檔
  - libarchive 3.8.9 不檢查不壓縮（stored）的 RAR 項目的 CRC：資料損毀時照樣交給解碼器（實作時的決定 15）
  - 測試資料：「RAR 加密內容.cbr」是腳本寫出、只標示為加密的 RAR 4（內容沒有加密；libarchive 依標示判斷）；solid 的 RAR5 與加密檔名的 RAR 取自 libarchive 的測試資料，只有文字檔。這台電腦沒有 WinRAR，大型 RAR 的速度只能以您收藏的檔案確認（第 19 項）
- **請負責人留意**：
  - **目前修改了其他套件的程式碼**：`vcpkg-ports/libarchive`（patch 把 7z、xz 的字典限制在 256 MiB）與 `vcpkg-ports/libzip`（上限調整，待確認問題 9）。M17 通過後討論記憶體的優化（待處理清單 M17-R1）時，有不必修改套件的方案就優先改掉
  - 正在讀的 solid 壓縮檔閒置 10 分鐘才關閉（審查的修正）：多留一個解壓縮器（7z 的字典 32～256 MB），也在 M17-R1 一起討論
  - commit `9a32fcc` 依您的決定改寫為 `feat(image)`（現在是 `8a6ebcc`），節點分支 force push 過
- **審查時看到的既有問題**（不在本節點的範圍）：macOS、Linux 的縮圖右鍵選單中「剪下」與「移到垃圾桶」的快速鍵都是 T（Windows 沒有重複）；`.gitattributes` 中 `tests/images` 的說明與 manifest 無法 diff（建議 M19）
- **請負責人確認**：改了的既有測試（上面的清單）；要不要把不壓縮的 RAR 項目不檢查 CRC 的問題回報給 libarchive（回報會公開在 GitHub 上）
- **請特別留意**：第 3 項（RAR 4 的 Shift-JIS 名稱）、第 5–8 項（加密與損毀的訊息）、第 9–13 項（檔名的編碼）、第 15–18 項（Release 的速度）、第 19 項（您收藏中的 RAR、7z）

**第二次交付（2026-11-25）**：

- **完成**：驗收紀錄 M17-01～M17-03。全部 87 個測試執行檔通過（多了 `test_PageErrorView`），建置沒有警告，格式檢查與 clang-cl 檢查（193 個檔案）通過；本機的 ci-windows（Release）全部通過、沒有警告。GitHub CI 仍等 12 月額度重置
- **建置與測試資料**：同第一次交付；測試資料要重新產生（`archives` 加上 `韓文（EUC-KR）.zip`）
- **要驗收的**：驗收清單第 1、5–9 項（依修改調整過內容）、新的第 20–22 項（韓文），以及第一次交付還沒有驗收的項目
- **修改**：
  - M17-01：無法開啟的資料夾與壓縮檔，改為圖片的錯誤畫面的版面：圖示、標題，原因、名稱、路徑各一行，程式庫的訊息在最後（圖 2）
  - M17-02：因為不支援而失敗的（加密、不支援的壓縮檔或壓縮方式、這個版本不能解碼的圖片格式）改用琥珀色的禁止符號，錯誤照舊是紅色的裂開的圖片；縮圖、錯誤畫面、頁面滑桿的縮圖預覽都是（實作時的決定 17）
  - M17-03：韓文的名稱以 Malgun Gothic 顯示（壓縮檔以外的也是）；壓縮檔的檔名編碼加上 EUC-KR（韓文），右鍵選單與設定的預設編碼都可以選（實作時的決定 18）
- **改了的既有測試**（請確認）：
  - `test_ThumbnailPanel` 的 `itemsReady_listingFailed_showsReasonAndPath`、`itemsReady_archiveCannotBeOpened_saysWhy`、`setFilterText_noMatch_saysSoInPlaceOfTheList`：無法開啟時的文字由一個標籤（「原因：路徑」）改為錯誤畫面的各行；`itemsReady_archiveCannotBeOpened_saysWhy` 加上圖示的檢查
  - `test_MainWindow` 的 `activate_archive_entersIt`、`openPaths_missingPath_showsError`：標題改由錯誤畫面讀取
  - `test_MainWindow` 的 `contextMenu_archive_hasTheEncodingsOfItsNames`：子選單多了 EUC-KR
- **已知的限制**：自動判斷分不出韓文與簡體中文（相同的位元組），韓文的壓縮檔要選 EUC-KR 或把預設的編碼設為韓文（第 21、22 項）
- **請負責人確認**：不支援的圖示的樣子與顏色；狀態列的錯誤數照舊包含不支援的

## 工作紀錄

### 2026-11-25

- 負責人：M16.6 通過，開始 M17
- 起點：main 的 `6210c28`（M16.6 通過時），全部 84 個測試通過
- 讀 roadmap（M17、待處理清單的 M9-R1、M12-R5）、project_plan（5.1、4 壓縮檔讀取器、4.2 LibarchiveReader、4.3 檔名編碼、4.4 效能與錯誤）與相關的程式（`ArchiveFactory`、`ArchiveReader`、`ZipReader`、`ArchiveBackend`、錯誤的文字）；確認相依套件（libarchive 3.8.9 含 zlib、bzip2、lzma、zstd；libzip 在 Windows 有 AES）與這台電腦的工具（有 7-Zip，沒有 WinRAR）
- 寫出計畫草稿與待確認問題 1–4
- 下一步：等負責人回答待確認問題，定案後開始實作
- 負責人：待確認問題 1 選 A（一個節點），但改變需求：不支援有密碼的 ZIP；2–4 照建議。改名為「RAR、7z、TAR 與檔名的編碼」；以其他編碼重新開啟（M9-R1）的畫面寫成圖 1 與待確認問題 5–7，等負責人回答，其他部分先開始實作。project_plan 更新為 v2.74（不支援有密碼的 ZIP），roadmap 加上 M17 的範圍與驗收重點
- libzip 的 AES 是為了有密碼的 ZIP 加入的，現在用不到；移除要改相依套件，先不動，記在 dev-notes 的待辦
- 負責人：待確認問題 5–7 照建議。畫面定案：project_plan 更新為 v2.75（4.3 第 5 點：以其他編碼重新開啟），roadmap 的 M17 改為實作中
- 實作開始時確認 libarchive 的 RAR 讀取：RAR 4 以前的 solid 壓縮檔不能讀（待確認問題 8）。負責人：8 選 A，說明不支援，不加 UnRAR。project_plan 更新為 v2.76
- 工作項目 1、2 的程式與測試完成：`ArchiveDataCache`（`33dffe3`）、`LibarchiveReader` 與 `ArchiveFactory`（`9f4d660`）、`fuzz_libarchive`（`993e580`）；全部 86 個測試通過，沒有警告
  - 快取的淘汰：寫程式時先做成「最久沒用到的先丟」，對照定案改為「離目前讀到的位置最遠的先丟」（實作時的決定 3）
  - 測試資料改放到 M9 的 `tests/archives`（實作時的決定 8）
  - 修改的既有測試（交付時列出）：`test_ArchiveFactory`、`test_ArchiveBackend`、`test_DecodeCheck` 原本預期 RAR 不支援，改為讀得出來、損毀，與 RAR 4 以前的 solid 壓縮檔不支援（`9f4d660` 的說明）
- 發現：libarchive 讀 7z 的字典大小沒有上限（待確認問題 9）。等負責人決定，修正後才勾選工作項目 1、2（同 M9 的做法）
- 注意（工作項目 6 要量測）：雙頁的頁面尺寸讀取（`PageSizeScanner`，M13）在背景讀每一頁的開頭；solid 壓縮檔中它與正在看的頁共用解壓縮的位置，兩者相距很遠時，可能互相讓對方從頭解壓縮
- 縮圖模式讀封面時，開著的 RAR、7z 在閒置 10 秒關閉之前都留著解壓縮器（正常的 7z 每個 32～256 MB 的先答應的量，最多 8 個）。建議只有正在閱讀的壓縮檔保留，讀完封面就釋放；負責人決定記憶體的優化在 M17 完成後再討論（roadmap 待處理清單 M17-R1）
- 發現的既有問題（不在本節點的範圍）：`.gitattributes` 中 `tests/images/README.md`、`manifest.json` 在 `tests/images/** binary` 之後設為 `text`，但 `binary` 關閉的 `diff` 沒有打開，git diff 仍把它們當成二進位檔；建議在 M19 補上 `diff`。新加的 `tests/archives` 已寫成可以 diff
- 負責人：待確認問題 9 照建議（A），優先完成 M17 的程式；記憶體的優化在 M17 完成後再討論（roadmap 待處理清單 M17-R1，討論時提醒負責人目前修改了其他套件的程式碼，有更好的方案時優先改掉）。project_plan 更新為 v2.77，roadmap v1.79（`5c5084d`）
- 照 A 修正（實作時的決定 10）：新增 `vcpkg-ports/libarchive`，調整 `vcpkg-ports/libzip` 的上限（`7d9c1eb`）；`LibarchiveReader` 把 `ENOMEM` 對應為「太大」。測試先重現了問題（修改之前，超過上限的 4 個照樣讀出，libzip 的 256 MiB 讀取失敗），修改之後全部 86 個測試通過，沒有警告
  - 調查時也發現 M9 的 libzip 上限容不下 7-Zip 26 最大壓縮的 256 MiB 視窗（以最大壓縮建立 LZMA 的 ZIP 讀取失敗），一併修正
- 以修改後的 libarchive 重新建置 `fuzz_libarchive`，起始語料加上字典的測試檔，執行 3 分鐘：172,371 次，沒有當機或記憶體錯誤，最多使用 345 MB。修改之前的建置讀 `dictionary-4gib.7z` 立即記憶體不足失敗，確認這個檔案能在 patch 不見時讓模糊測試失敗
- 勾選工作項目 1、2
- 下一步：工作項目 3（加密的 ZIP、RAR、7z 的訊息）
- 工作項目 3 完成（實作時的決定 11），全部 86 個測試通過，沒有警告。修改的既有測試（交付時列出）：
  - `test_ZipReader` 的 `read_encrypted_isEncrypted`：`detail` 由 `ZipCrypto` 改為 `ZIP (ZipCrypto)`
  - `test_ErrorText` 的 `reasonText_readFailure_namesWhyItWasNotRead` 中 `encrypted` 那一列：不知道格式時的文字
  - `test_DecodeCheck` 的 `run_archive_reportsEachImageInIt`：記錄中的 `Encrypted: ZIP (ZipCrypto)`
  - `test_ThumbnailPanel` 的 `itemsReady_archiveCannotBeOpened_saysWhy`：加上「已加密」那一列，以及是否附上程式庫訊息的檢查
- 下一步：工作項目 4（以其他編碼重新開啟）
- 工作項目 4 完成（實作時的決定 12），全部 86 個測試通過，沒有警告
- 下一步：工作項目 5（動畫，M12-R5）
- 工作項目 5 完成（實作時的決定 13），全部 86 個測試通過，沒有警告。反證：預覽模式不把檔案交給播放器時，動畫的檔案讀了兩次，新的測試失敗
- 下一步：工作項目 6（Release 量測大型壓縮檔）
- 工作項目 6：Release 量測（實作時的決定 14）。發現並修正兩個問題：非 solid 的 7z 跳頁時解壓縮途中的項目，以及雙頁讀頁面尺寸時與正在看的頁互相從頭解壓縮。新增測試：`test_LibarchiveReader` 的 solid 的判斷、非 solid 的 7z 往前跳、兩個 pass；`test_ArchiveDataCache` 的讀開頭不改變目前的位置。全部 86 個測試通過，沒有警告
- commit 標題的類別：工作項目 5 的 commit（`9a32fcc`，改寫後是 `8a6ebcc`）用了 CLAUDE.md 沒有的 perf，應為 feat；已 push，改寫要負責人同意，已詢問
- 下一步：工作項目 7（測試資料、文件與截圖）
- 工作項目 7：
  - `make-test-folders.ps1` 加上 `archives-m17` 與 `archive-pages.7z`（實作時的決定 15）。腳本寫出的 RAR 4、RAR5 以 7-Zip 檢查，CRC 都正確
  - 在 Git Bash 執行腳本時，`tar.exe` 找到 Git 的 GNU tar，把 `C:` 當成遠端主機，TAR 沒有寫出，腳本卻照樣成功結束：改為以路徑指定 Windows 的 tar.exe，7-Zip、tar.exe 都檢查結束代碼
  - 截圖檢查時發現並修正（`bd22611`，實作時的決定 11）：RAR 4 以前的 solid 壓縮檔的封面提示是 M9 的「尚未支援」；加密的 7z 的錯誤畫面最後一行只有「7z」。新增 `test_ErrorText` 的兩個測試，修改前失敗
  - 發現 libarchive 不檢查不壓縮的 RAR 項目的 CRC（實作時的決定 15）：損毀的測試資料改為標頭的 CRC 錯誤與截斷；libarchive 的只加密內容的 RAR 只有文字檔，改為腳本寫出標示為加密的 RAR 4
  - project_plan v2.78：依實作更新支援格式、libarchive 的限制、4、4.1～4.4、圖片快取與預覽模式的動畫（M12-R5）、目錄樹
  - 驗收清單依實作重寫（18 項），以截圖程式（不放進 repo）確認：縮圖與提示、右鍵選單與「檔名的編碼」子選單（RAR 4 的 Shift-JIS、GBK 的 ZIP、灰色的 RAR5 與 7z）、無法開啟的訊息、加密頁的錯誤畫面、7z 中的動畫播放；Release 量測 `archive-pages.7z`（實作時的決定 15）
  - 勾選工作項目 7。下一步：/code-review，之後全部的測試、格式檢查、clang-check、本機 ci-windows，寫驗收說明後交付
- /code-review（整個節點，`6210c28..m17-rar-7z`）：15 項（重要 13、小問題 2），另有 9 項因數量上限沒有列出的小問題，都確認是實際的問題。已修正，各自先寫能重現的測試（修改前失敗）：
  1. 讀取項目時以非 const 的 `operator[]` 複製與索引快取共用的清單，讀到的參照可能指向另一個執行緒釋放的記憶體（`1a41ca2`）
  2. errno 留著 `ENOMEM` 時，libarchive 轉換名稱失敗就結束整個程式（`a10068b`）
  3. Latin-1 範圍的 Unicode 名稱（pax 的 TAR、RAR 4 的 Unicode 名稱）在 Windows 被當成位元組，解碼成亂碼（`277cc05`，測試資料 `rar4-unicode-latin1.rar`）
  4. 名稱一律正規化為 NFC：macOS 的 libarchive 把轉換的名稱分解成 NFD，macOS 的 CI 會失敗（`aeeeb3c`）
  5. 只加密內容的 RAR 損毀時被說成加密的檔名（`ff120c6`）
  6. 有幾個 solid 區塊的 7z 被當成不是 solid（`b1aa255`，測試資料 `several-blocks.7z`）
  7. 再開啟的讀取器讀頁面的開頭時，擠掉快取中正在看的頁附近的內容（`23e2353`）
  8. 列出 solid 的 RAR 5、壓縮過的 TAR 時解出的內容擠掉正在讀的壓縮檔的頁；列出失敗時移除已放進去的內容（`27b942b`）
- 暫停（2026-11-25，負責人要切換 AI 的帳號）。下一步，還沒處理的審查項目（依嚴重程度）：
  - `ArchiveBackend::CloseIdle()` 閒置 10 秒就關閉正在讀的 solid 壓縮檔：一頁看超過 10 秒時，下一次翻頁的預載要從頭解壓縮（`archive-pages.7z` 在第 500 頁約 9 秒）。建議正在讀的 solid 壓縮檔不因閒置關閉；這與記憶體（M17-R1）有關，交付時說明
  - 雙頁讀頁面的開頭之後，`ImageLoader` 因開頭不夠判斷尺寸而改讀整頁時，重新開始另一個 pass，回到 M17 工作項目 6 修正前的互相從頭解壓縮：讀取器記住讀開頭時解出的整個項目，緊接著讀同一個項目時直接使用
  - 損毀的項目每次讀取（預載會重試）都從頭解壓縮：讀取器記住失敗的位置
  - lzma 壓縮的 TAR 認不出來（沒有檔頭的魔術數字，交給 libzip 後說「損毀」）：比照 libarchive 的判斷方式認得，或從文件與 `NewArchive()` 拿掉 lzma
  - `ImageCache::BytesOf()` 加上動畫的檔案（M12-R5）之後，預覽模式與閱讀模式把正在看的頁的大小當作每一頁的估計：預載的頁數與動畫可用的記憶體變少。估計其他頁時不算檔案
  - 在壓縮檔的最上層選了檔名的編碼之後，錯誤清單留著舊路徑的錯誤；在其中的資料夾選了之後，上一頁回到舊的路徑：比照 `ResetPathsInArchives()`
  - 「檔名的編碼(&E)」與「在檔案總管中顯示(&E)」的快速鍵重複，按 E 不再直接開啟檔案總管
  - 沒有列出的小問題：錯誤清單中無法列出的位置那一列仍顯示 `RAR`、`RAR 4 solid` 的細節；RAR 4 的名稱無法解碼時，提示顯示整個路徑的位元組；名稱像 `x.cbz` 的資料夾中也出現「檔名的編碼」；solid 壓縮檔讀開頭時，項目的 CRC 錯誤讓開頭也讀不到；截斷的 solid RAR 5、壓縮過的 TAR 無法開啟（實際試過：截斷三分之一的 solid RAR 5 照樣列出前面的項目，要再確認哪種截斷會失敗）；測試名稱 `clear_dropsEverything`、`readHead_givesTheStart`、`sniffRarHeader_headers` 不是三段；`RefreshThumbnails()` 沒有測試；commit `7d9c1eb` 改了行為，測試在另一個 commit（`5edf2b5`，已 push，交付時說明）
  - 之後：project_plan v2.79（4.2 的 solid 判斷、名稱的取得與正規化、快取的位置與列出時的內容等審查的修改）、全部的測試、format-check、clang-check、本機 ci-windows、驗收說明後交付
  - 仍等負責人回答：commit `9a32fcc` 的類別寫成 perf（應為 feat），已 push，要不要改寫
- 本機的狀態：全部 86 個測試在 `bd22611` 時通過，沒有警告；之後的修正只跑了相關的測試（`test_LibarchiveReader` 53、`test_ArchiveDataCache` 20、`test_ArchiveBackend` 32、`test_ArchiveFactory` 42，都通過），全部的測試在繼續時重跑
- 繼續（2026-11-25，換了 AI 的帳號）。負責人：改寫歷史來更正 commit 的類別。`9a32fcc` 改為 `feat(image)`，成為 `8a6ebcc`，只改訊息、內容相同；之後的 16 個 commit 依序重新接上（內容與改寫前逐位元組相同），都換了雜湊值，本文件引用的已改為新的，節點分支 force push
- 起點：重新建置並執行全部 86 個測試，通過、沒有警告
- 審查其餘的項目都修正，各自先寫重現的測試（修改前失敗）；設計上的改變記在實作時的決定 16：
  9. 正在讀的 solid 壓縮檔閒置 10 秒就關閉，下一次翻頁從頭解壓縮：閒置 10 分鐘才關閉（`8616713`）
  10. lzma 壓縮的 TAR 認不出來（`0ddde02`）
  11. 估計其他頁的記憶體時算進正在看的動畫的檔案，預載變少（`ea69181`）
  12. 「檔名的編碼」與「在檔案總管中顯示」的快速鍵都是 E：改為 M（`62c90ca`）
  13. 選了檔名的編碼之後，上一頁回到舊的路徑、錯誤清單留著舊路徑的錯誤（`d533233`）
  14. 損毀的項目每次讀取都從頭解壓縮（`4a5254b`）
  15. 讀頁面的開頭之後讀整頁時，重新開始正在看的頁的 pass（`0a66784`）
- 數量上限之外的小問題也修正：名稱像壓縮檔的資料夾中有「檔名的編碼」（`f50aa24`）、錯誤清單的訊息重複原因已有的格式（`4162190`）、三個測試名稱不是三段（`a4bec8f`）、`RefreshThumbnails(nodes)` 沒有測試（`4f0e132`）、截斷的 solid RAR 5 與壓縮過的 TAR 無法開啟（`94633b5`；先前試的截斷三分之一，libarchive 在讀第一個標頭時就發現，照舊無法開啟，是正確的）、RAR 4 無法解碼的資料夾名稱顯示整個路徑的位元組（`3ceebd0`）。沒有修改的：solid 壓縮檔中 CRC 錯誤的頁讀開頭也失敗（實作時的決定 16）；commit `7d9c1eb` 改了行為，測試在 `5edf2b5`（已 push，交付時說明）
- 審查時看到的既有問題（不在本節點的範圍）：macOS、Linux 的縮圖右鍵選單中，「剪下」與「移到垃圾桶」的快速鍵都是 T（英文 Cu&t、Move to &Trash；正體中文 剪下(&T)、移到垃圾桶(&T)）。Windows 是「移到資源回收筒(&R)」，沒有重複。交付時說明，建議之後修改介面文字時一起改
- project_plan v2.79（`7028e1d`）；驗收清單加上第 18 項（在大型 solid 7z 中閒置之後翻頁），共 19 項
- 交付前的檢查：全部 86 個測試通過，建置沒有警告；格式檢查、clang-cl 檢查（192 個檔案）通過；本機的 ci-windows（Release）86 個全部通過、沒有警告。GitHub CI 因額度到 12 月才重置沒有執行。寫好驗收說明，交付第一次驗收。下一步：等負責人驗收；M17 通過之後討論記憶體與速度（M17-R1、M17-R2），討論時提醒負責人目前以 `vcpkg-ports` 修改了 libarchive 與 libzip
- 負責人驗收第一次交付：三項調整，記為 M17-01～M17-03（斷行統一、不支援的圖示、韓文）；libarchive 不檢查不壓縮的 RAR 項目的 CRC，不回報（負責人：不需要）
- M17-03：韓文的名稱顯示得很亂，原因是 Qt 為韓文取到這台電腦上其他軟體裝的字型（以小程式列出 Qt 的備援字型確認），指定 Malgun Gothic（`fd33404`）；檔名的編碼加上 EUC-KR（`74ea7d5`）與測試資料（`92ebaec`）
- M17-01、M17-02：無法開啟的資料夾與壓縮檔改用圖片的錯誤畫面，不支援的有自己的圖示（`8165689`）。測試先寫；截圖確認縮圖（不支援 3 個、損毀 2 個）、加密檔名的 7z、損毀的 RAR、RAR 4 solid（淺色）、加密內容的頁
- project_plan v2.80（4.3、4.4、外觀、縮圖、錯誤呈現、設定）；roadmap v1.81（M17 的範圍加上韓文）
- 發現的既有問題（不在範圍內，記下來）：`update_translations` 時 lupdate 把 `archive.svg`、`image-error.svg` 的註解中的英文撇號當成沒有結束的 C++ 字元，印出提示（不影響建置與翻譯）。新的 `unsupported.svg` 的註解避開了撇號
- 交付前的檢查：全部 87 個測試通過（多了 `test_PageErrorView`），建置沒有警告；格式檢查、clang-cl 檢查（193 個檔案）通過；本機的 ci-windows（Release）87 個全部通過、沒有警告。GitHub CI 仍等 12 月額度重置。寫好第二次交付的驗收說明，交付第二次驗收。下一步：等負責人驗收；M17 通過之後討論記憶體與速度（M17-R1、M17-R2），討論時提醒負責人目前以 `vcpkg-ports` 修改了 libarchive 與 libzip

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|
| M17-01 | 調整 | 輕微 | 第 5、6 項（第一次交付）：無法開啟的壓縮檔的訊息與圖片的錯誤畫面斷行不同：前者原因與路徑接在同一行、置中，後者原因、名稱、路徑各一行 | 無法開啟的壓縮檔、資料夾改為圖片的錯誤畫面的版面：圖示、標題，原因、名稱、路徑各一行，程式庫的訊息在最後。見實作時的決定 17；圖 2；驗收清單第 6–8 項。`8165689`。測試：`test_PageErrorView`（新的）的 `setListingError_archive_saysWhyOnLinesOfTheirOwn`、`test_ThumbnailPanel` 的 `itemsReady_listingFailed_showsReasonAndPath`、`itemsReady_archiveCannotBeOpened_saysWhy`（改為檢查各行）；截圖確認深色與淺色 | 已完成 |
| M17-02 | 調整 | 輕微 | 不支援的類型與錯誤共用同一個圖示；進入不支援的壓縮檔時沒有圖示（圖片的錯誤畫面有） | 不支援（加密、不支援的壓縮檔與壓縮方式、不支援的圖片格式）改用另一個圖示（琥珀色的禁止符號），錯誤照舊；無法開啟的壓縮檔、資料夾的訊息也有圖示（M17-01 的版面）。見實作時的決定 17；驗收清單第 1、5–8 項。`8165689`。測試：`test_ErrorText` 的 `isUnsupported_*`、`test_Icons` 的 `themedIcon_failureIcons_haveColoursOfTheirOwn`、`test_ThumbnailModel` 的 `unsupported_failedOnWhatIsNotSupported_isTrue`、`test_ThumbnailDelegate` 的 `paint_failedOnWhatIsNotSupported_drawsTheUnsupportedIcon`、`test_PageSliderPreview` 的 `thumbnailFailed_drawsTheIconOfWhy`、`test_PageErrorView` 的 `setError_failure_drawsTheIconOfWhy`、`setListingError_notSupported_drawsTheUnsupportedIcon`；截圖確認縮圖、錯誤畫面 | 已完成 |
| M17-03 | 錯誤、需求變更 | 一般 | 檔名要支援韓文，壓縮檔以外的也要：`unicode` 資料夾中「한국어.gif」的名稱顯示得很亂；壓縮檔的檔名編碼沒有韓文 | 顯示：這台電腦上 Qt 為韓文選了另一個字型（Ami R），改為 Malgun Gothic（Windows）。壓縮檔：檔名的編碼加上韓文（CP949）；自動判斷分不出韓文與簡體中文，要選 EUC-KR 或設為預設的編碼。見實作時的決定 18；圖 1；驗收清單第 9、20–22 項。`fd33404`（字型）、`74ea7d5`（編碼）、`92ebaec`（測試資料）。測試：`test_Appearance` 的 `applyFontFallbacks_hangul_malgunGothicOnWindows`、`test_FilenameDecoder`（EUC-KR 的解碼與判斷）、`test_Settings`、`test_SettingsDialog`、`test_MainWindow` 的 `contextMenu_archive_hasTheEncodingsOfItsNames`（改為多了 EUC-KR）；截圖確認 `unicode` 中的 한국어 | 已完成 |

## 結果

- 通過日期：
- 延後的項目：
