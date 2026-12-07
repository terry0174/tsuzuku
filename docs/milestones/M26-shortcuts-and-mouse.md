# M26 快速鍵與滑鼠（1.1.0）

- 狀態：完成（2026-12-07 通過，第三次交付之後；驗收時的 M26-01～M26-10，tag `v1.1.0`）。2026-12-06 開始，同日計畫定案；2026-12-07 第一～三次交付
- 分支：`m26-shortcuts-and-mouse`
- 對應的工作項目：project_plan.md「1.0 之後的維護」的 5（v1 的後續）；核心需求 7 的「滑鼠操作可自訂」

## 目標

一個動作可以有多組按鍵：程式中寫死的按鍵（Esc、PageDown、PageUp、數字鍵盤的 Enter）收進快速鍵的表中，可以改、可以取消；補上常用的按鍵（Ctrl＋數字鍵盤的 +、不按 Ctrl 的 +／-、Alt+Enter）。滑鼠的點擊、雙擊、中鍵、右鍵、側鍵可以自訂，預設中鍵切換全螢幕、滾輪左右傾斜與觸控板左右滑動翻頁（驗收時拿掉，M26-08）；滑鼠的設定獨立成一頁。雙頁時點擊翻頁以兩頁的接縫為界。發布 1.1.0。

## 範圍

- 包含：
  - 多組按鍵（現況 1，設計重點 1）：每個動作最多三組（待確認問題 4）；settings.json 與快速鍵檔的格式（1.0 的照常讀）；衝突以每一組判斷；存讀的來回測試
  - 寫死的按鍵收進表中、新的預設按鍵（設計重點 2，表 1）
  - 滑鼠的自訂（現況 2，設計重點 3）：預覽模式、閱讀模式的雙擊、中鍵、右鍵、兩個側鍵各選一個動作；預覽模式的點擊方式（設計重點 4）
  - 預設的滑鼠動作：中鍵切換全螢幕；預覽模式的滾輪左右傾斜與觸控板左右滑動翻頁（設計重點 5；驗收時拿掉，回到 1.0，M26-08）
  - 雙頁時點擊翻頁以兩頁的接縫為界（現況 3，設計重點 4.2）
  - 設定對話框：滑鼠的設定獨立成一頁，快速鍵頁簽可以編輯多組（設計重點 6，圖 1、圖 2）
  - 發布流程：Dependabot 的 PR #1（現況 5，設計重點 7）
  - 工具列的提示加上快速鍵（設計重點 8）
  - 文件：project_plan、使用手冊（英文、正體中文）、翻譯；`CHANGELOG.md` 的 1.1.0；通過後 tag `v1.1.0` 發布
- 不包含：
  - 滑鼠與鍵盤同一張表、任何動作都能綁滑鼠（待確認問題 1 的 B）
  - 滑鼠加修飾鍵（例如 Ctrl+中鍵）、滑鼠手勢、長按；觸控的手勢
  - 點擊與左右滾動依閱讀方向改變：照舊不受閱讀方向影響（M7-02）。驗收時點擊改為依閱讀方向（M26-05），左右滾動照舊；之後左右滾動不翻頁（M26-08）
  - 縮圖模式的滑鼠：側鍵照舊是返回、前進
  - 閱讀模式的點擊翻頁、左右滾動翻頁：閱讀模式的拖曳、滾輪照舊是捲動
  - M20-R1（libarchive、libzip 上游的修正）：規劃前查過，兩者都還沒有新版

## 現況

規劃前的檢查（development_process「發布之後」，2026-12-06）：GitHub 上沒有 issue 與安全回報；PR 有一個，是 Dependabot 開的 #1（現況 5）。處理不受信任資料的函式庫都是上游的最新版（libarchive 3.8.11、libzip 1.12.1、libjpeg-turbo 3.2.1、libpng 1.6.59、libwebp 1.6.0、libavif 1.4.2、dav1d 1.5.5、libjxl 0.13.0），沒有新的安全公告；Qt 6.12.1 也是最新（6.12.2 預定 2027 年 1 月）。起點 `7a31741`（1.0.5 發布之後，版本號已改回 1.1.0）：建置沒有警告，110 個測試通過。

1. **快速鍵**（`core/KeyboardShortcutManager`、`ui/ShortcutsPage`）：
   1. 每個（情境, 動作）一組按鍵，以 `QAction::setShortcut()` 設定；預設 100 個（情境, 動作），其中 8 個沒有按鍵。全域的在整個視窗有效，模式的只在它的檢視區
   2. 規則：同一個情境中一組按鍵只給一個動作；模式的按鍵不能也是全域的（兩個都有效時 Qt 兩個都不觸發）；不同模式之間可以共用
   3. settings.json 的 `keyboard_shortcuts` 只記改過的動作，值是一個字串（空字串是取消），不是字串的略過、保留預設。讀的時候，改過的按鍵是另一個沒改的動作的預設時，那個動作改為沒有按鍵（M9.5-R3）；兩個改過的動作同一組按鍵時，一個回到預設
   4. 快速鍵檔（M15 的匯入、匯出）：`format`、`version`（1）與 `keyboard_shortcuts`（同 settings.json）；讀的時候不檢查格式與版本
   5. 寫死的按鍵，不在表中（不能改、不能取消，衝突的檢查也看不到）：
      - 預覽模式：Esc 離開（全螢幕時先離開全螢幕，否則回到縮圖模式）、PageDown 下一頁、PageUp 上一頁（`PreviewPanel::keyPressEvent()`）
      - 閱讀模式：Esc 同上；PageDown、PageUp 捲動一個畫面（`ReadingPanel::keyPressEvent()`）
      - 縮圖模式：數字鍵盤的 Enter 開啟（`ThumbnailPanel`）；全螢幕時，沒有被接走的 Esc 離開全螢幕（`MainWindow::keyPressEvent()`）
      - Ctrl＋數字鍵盤的 +（M23）：Qt 找不到數字鍵盤的按鍵時，去掉「數字鍵盤」再找一次，所以數字鍵盤的 - 符合 Ctrl+-，+ 卻是 Ctrl++、不是放大的 Ctrl+=。M23 在三個模式另外處理（`KeyboardShortcutManager::TriggerKeypadPlus()`）
   6. 全螢幕只有 F11（沒有 Alt+Enter）；縮放都要按 Ctrl（沒有單獨的 +、-）
   7. 快速鍵頁簽（M15 的圖 2）：搜尋框、動作的清單（動作、快速鍵兩欄）、選取的動作的一個錄製框與「清除」「重設」、衝突時的說明與「取代」、「匯入…」「匯出…」「全部重設」
2. **滑鼠**：
   1. 預覽模式（`PreviewPanel`）只處理左鍵：點擊畫面的右半是下一頁、左半是上一頁（可以關閉），以檢視區的正中間為界，不受閱讀方向影響；頁面比視窗大時拖曳平移。雙擊：點擊翻頁開著時是第二次點擊（共翻兩頁），關閉時切換全螢幕
   2. 閱讀模式（`ReadingPanel`）：拖曳捲動，沒有點擊的動作；雙擊切換全螢幕
   3. 右鍵是右鍵選單；中鍵沒有作用
   4. 側鍵（`MainWindow::eventFilter()`，整個視窗都有效）：預覽、閱讀模式中「返回」鍵回到縮圖模式（同 Alt+←），「前進」鍵沒有作用；縮圖模式中是返回、前進
   5. 滾輪（預覽模式）：翻頁或縮放（設定），按住 Ctrl 時為另一種；頁面比視窗大時先捲動，到底再翻頁；觸控板一次滑動只翻一頁（M23）。只看上下的量，滾輪的左右傾斜、觸控板的左右滑動沒有作用。閱讀模式的左右的量，在頁面比視窗寬時左右捲動
   6. 設定只有「預覽模式」頁簽的「滑鼠」組的兩項：滾輪（`mouse.preview_wheel`）、點擊（`mouse.preview_click_to_turn`）。核心需求 7 的「滑鼠操作可自訂」只做到這裡
   7. 預設的設定下，滑鼠沒有切換全螢幕的方法（點擊翻頁開著時，雙擊是翻兩頁）
3. **雙頁的點擊**：同一組的兩頁縮放成相同的高度、緊貼並排、整組置中。兩頁寬度不同時，接縫不在檢視區的正中間：例如檢視區 1,000 像素寬、左頁 300、右頁 500，接縫在 400，正中間在 500，點右頁的 400～500 之間是「上一頁」。每一頁的位置已經算好（`PageGeometry` 的 `GetSlotRect()`；旋轉 90 度時兩頁上下排列）
4. **設定對話框**：9 個頁簽，全部顯示、不用箭頭；系統的字體時，對話框的寬度由頁簽決定（725 × 587 像素）；螢幕不夠寬時（32 點的字體）頁簽列以箭頭捲動（M18.5-07）。預覽模式頁簽有顯示、滑鼠、控制列三組。修改前的截圖（系統的字體、32 點，每一頁）存在 `build/scratch/m26-before`
5. **Dependabot 的 PR #1**：`release.yml` 的 `actions/download-artifact` 7 → 8，兩處：24.04 上試開 AppImage 的工作以名稱下載一個，「Draft release」以 `merge-multiple` 下載全部。8 的改變：下載的雜湊不符時改為錯誤（原本是警告）、不是 zip 的檔案不解開、改為 ESM 模組。「Draft release」只在 `v*` 的 tag 執行，以 `test-release-*` 試跑時不執行；`v*` 的 tag 不能移動（M25 的 repo 設定），這個工作因為流程本身失敗時，不能修正後以同一個 tag 重跑

## 設計重點

1. **多組按鍵**：
   1. 每個（情境, 動作）是按鍵的清單，最多三組（待確認問題 4），以 `QAction::setShortcuts()` 設定；第一組是 Qt 的主要快速鍵，選單中顯示它
   2. 規則照舊，以每一組判斷：同一個情境中一組只給一個動作；模式的不能也是全域的
   3. 讀設定時的衝突照舊，以每一組判斷：改過的按鍵是另一個沒改的動作的預設時，那個動作只少那一組（例如把 PageDown 給「向下捲動一個畫面」，「下一頁」還有 →）
   4. settings.json 照舊只記改過的動作：沒有按鍵寫空字串、一組寫字串（與 1.0 相同）、兩組以上寫陣列（`"next_image": ["Right", "PgDown", "N"]`，PageDown 的文字是 `PgDown`）；讀的時候兩種都認。1.0.x 讀到陣列時，那個動作用預設（記錄檔有警告），不會出錯
   5. 快速鍵檔的版本改為 2（值可以是陣列）；讀 1 與 2（1 就是只有字串的 2）。1.0.x 匯入 2 的檔時，陣列的動作略過，匯入後的訊息會列出
   6. 存讀的來回測試：全部的動作、各種按鍵（修飾鍵、數字鍵盤、`,` `.` `[` `]` `\` `=` `-` `+`、Space、F 鍵），沒有、一組、多組；settings.json 與快速鍵檔都驗證「寫出 → 讀回 → 相同」與「讀 → 寫出 → 相同」：只驗證一個方向時，讀寫的格式不一致找不出來
2. **寫死的按鍵收進表中、新的預設**（表 1）：
   1. 新的動作「離開全螢幕或預覽模式」「離開全螢幕或閱讀模式」，預設 Esc，同現在的 Esc
   2. PageDown、PageUp、數字鍵盤的 Enter 加到對應的動作；拿掉面板中的固定鍵
   3. 放大加 Ctrl++（Ctrl＋數字鍵盤的 +），拿掉 M23 的另外處理；縮小的 Ctrl+- 本來就包含數字鍵盤的 -
   4. 單獨的 +、-：預覽模式的放大、縮小，閱讀模式的頁面寬度（同 Ctrl+=、Ctrl+-）。縮圖模式不加：在縮圖的清單打字會跳到那個字開頭的名稱，+、- 也是名稱的字元
   5. Alt+Enter：全域的「切換全螢幕」，與 F11 並列
   6. 縮圖模式全螢幕時的 Esc 照舊寫死（只離開全螢幕）：縮圖模式的搜尋列、改名的編輯框也用 Esc
   7. 1.0 改過按鍵的動作照舊用改過的，不加上新的預設（例如把「下一頁」改成 N 的，升級後只有 N，PageDown 要自己加），`CHANGELOG.md` 寫明。新的預設與改過的按鍵相同時，照 1.3 讓給改過的
   8. 美式鍵盤的「+」要按 Shift：Shift+= 符不符合「+」、Ctrl+Shift+= 符不符合「Ctrl++」，由 Qt 在 Windows 依鍵盤配置比對；自動測試送的按鍵沒有鍵盤配置，以實機確認（工作項目 3）
3. **滑鼠的設定**（待確認問題 1 的 A：固定的位置各選一個動作）：
   1. 預覽模式、閱讀模式各一組（表 2，圖 2）。每一項從動作的清單選一個：「無」、那個模式的動作、全域的動作（以分隔線分開，順序同快速鍵頁簽）；右鍵多一個「右鍵選單」
   2. 點擊翻頁時，雙擊照舊是第二次點擊：要分辨單擊與雙擊，每次點擊翻頁都要等雙擊的間隔（Windows 預設半秒）。設定頁上，點擊翻頁時雙擊停用並說明；點擊不翻頁時照設定
   3. 右鍵指定動作時，放開時執行（右鍵選單也是放開時出現）；按住 Shift 按右鍵開啟右鍵選單，鍵盤的選單鍵、Shift+F10 照舊（待確認問題 5）
   4. 雙擊、中鍵、右鍵只在頁面的區域（例如 Linux 在輸入框以中鍵貼上，不能拿走）；側鍵照舊在整個視窗都有效。中鍵、側鍵按下時執行（同現在的側鍵）
   5. 動作當時不能用時（例如選單中停用）不做事，同按鍵
   6. 設定存在 `mouse` 之下，值是動作的名稱（同 `keyboard_shortcuts`）；舊的 `mouse.preview_click_to_turn` 照常讀（關閉＝不翻頁）也照常寫，1.0.x 讀到的點擊翻頁開關不變。名稱實作時定，寫進 project_plan 的 settings.json
4. **點擊翻頁**（待確認問題 3）：
   1. 版型：右半下一頁、左半上一頁（預設，同現在）；左半下一頁、右半上一頁；整個畫面下一頁（右鍵可以設成上一頁）；不翻頁。照舊不受閱讀方向影響。驗收時改為三種：依閱讀方向（預設；由右至左時左半下一頁）、整個畫面下一頁、不翻頁（M26-05，實作時的決定 37）
   2. 左右兩半的界線：雙頁、兩頁左右並排、接縫在檢視區中時，以接縫為界；其他時候照舊以檢視區的正中間為界：單頁、只有一頁的一組、旋轉 90 度（上下排列）、放大到接縫在畫面外
5. **左右滾動**（預覽模式；驗收時拿掉，回到 1.0：左右的量不翻頁也不捲動，M26-08）：
   1. 往右（滾輪向右傾斜）是下一頁、往左是上一頁，同 →、←；觸控板的手指往哪邊算往右，照系統的設定
   2. 頁面比視窗寬時先左右捲動，到邊再翻頁，同上下的滾輪；觸控板一次滑動只翻一頁（同 M23）
   3. 一個事件同時有上下與左右的量時（觸控板斜著滑），只算量大的方向：上下捲動時不會誤翻頁
   4. 設定可以選「無」
6. **設定對話框**（待確認問題 2 的 A）：
   1. 「快速鍵」之後加「滑鼠」頁簽（圖 2）；預覽模式頁簽的「滑鼠」組（滾輪、點擊）移過去
   2. 頁簽多一個，系統的字體時對話框約寬 65 像素（「動畫」頁簽的寬度）；螢幕不夠寬時照舊以箭頭捲動。頁簽的字母實作時選，不與其他頁簽、各頁的字母重複
   3. 快速鍵頁簽（圖 1）：清單的「快速鍵」欄列出全部的組，以「、」分隔（英文介面以逗號）；搜尋比對每一組；下方三個錄製框，各有「清除」；「重設」把這個動作的全部回到預設；衝突時說明是哪一組、哪個動作，「取代」只拿走那個動作的那一組
   4. 截圖確認系統的字體、32 點的字體、英文的介面；量對話框與每一頁的大小，與修改前的截圖比較
7. **Dependabot 的 PR #1**（待確認問題 6 的 A）：
   1. 在這個節點的分支更新到 8
   2. 「Draft release」在 `test-release-*` 的 tag 也執行：版本取 `CMakeLists.txt` 的（不比對 tag）、產生說明與 SHA256SUMS，不建立 Release，把它們上傳成這次執行的 artifact；`v*` 的 tag 照舊。以試跑確認 8 的 `merge-multiple`
   3. PR 本身不合併：節點合併到 main 之後，Dependabot 會自己關閉它
8. **工具列的提示加上快速鍵**（計畫定案時負責人加入）：工具列按鈕的提示是「名稱（第一組按鍵）」，例如「返回（Alt+←）」；沒有按鍵時只有名稱。縮放的按鈕依目前的模式（縮圖模式是放大、縮小縮圖）；改了快速鍵、切換模式時跟著更新。下拉的按鈕（顯示方式、頁面寬度、播放速度）照舊只有名稱

## 畫面

### 圖 1：「快速鍵」頁簽

```
+------------------------------------------------------------------+
| [1]                                                              |
+------------------------------------------------------------------+
| [搜尋動作或按鍵                                                ] |
| +--------------------------------------------------------------+ |
| | 動作                         快速鍵                           | |
| | ▾ 預覽模式                                                    | |
| |     下一頁                   [2]                              | |
| |     上一頁                   ←、PageUp                        | |
| |     放大                     Ctrl+=、Ctrl++、+                | |
| |     離開全螢幕或預覽模式      Esc                              | |
| +--------------------------------------------------------------+ |
| [3]                                                              |
| [4                                         ] [5]                 |
| [4                                         ] [5]                 |
| [4                                         ] [5]       [6]       |
| [7]                                                    [8]       |
| [9]      [10]                                          [11]      |
+------------------------------------------------------------------+
```

1. 頁簽：「快速鍵」之後是新的「滑鼠」（圖 2）
2. 全部的組，以「、」分隔，例如「→、PageDown」（按鍵的名稱照現在的寫法，例如 → 顯示為「右鍵」）
3. 選取的動作（例如「預覽模式：下一頁」），或「選擇一個動作，再按下新的快速鍵。」（不變）
4. 錄製框，三個（原本一個）；第一個是選單中顯示的那組
5. 清除，每個錄製框一個（原本一個）
6. 重設：這個動作的全部回到預設（不變）
7. 衝突的說明（不變，說的是錄製的那一組）；8. 取代：只拿走那個動作的那一組
9. 匯入…；10. 匯出…；11. 全部重設（不變）

### 圖 2：「滑鼠」頁簽（新）

```
+--------------------------------------------------------------------+
| 通用 縮圖模式 預覽模式 閱讀模式 動畫 檔案操作 快速鍵 [滑鼠] 記憶體 進階 |
+--------------------------------------------------------------------+
|                 預覽模式                    閱讀模式                 |
|  點擊：         [依閱讀方向             ▼]                            |
|  雙擊：         [切換全螢幕             ▼]  [切換全螢幕           ▼] |
|                 點擊翻頁時，連點兩下是翻兩頁                          |
|  中鍵：         [切換全螢幕             ▼]  [切換全螢幕           ▼] |
|  右鍵：         [右鍵選單               ▼]  [右鍵選單             ▼] |
|                 指定動作時，按住 Shift 按右鍵開啟右鍵選單               |
|  側鍵（返回）： [返回                   ▼]  [返回                 ▼] |
|  側鍵（前進）： [無                     ▼]  [無                   ▼] |
|  滾輪：         [翻頁                   ▼]                           |
|                 按住 Ctrl 時為另一種。                                |
|  左右滾動：     [翻頁                   ▼]                           |
|                 滾輪左右傾斜、觸控板左右滑動；往右是下一頁              |
|                                                                    |
|                 縮圖模式的側鍵是返回、前進。                           |
|                                                    [還原預設值(U)]  |
+--------------------------------------------------------------------+
```

1. 新的頁簽，在「快速鍵」之後（待確認問題 2 的 A）；預覽模式頁簽的「滑鼠」組移到這裡
2. 兩欄：預覽模式、閱讀模式。閱讀模式沒有的項目空白（點擊、滾輪、左右滾動：閱讀模式的拖曳、滾輪是捲動）
3. 下拉選單：「無」、這個模式的動作、全域的動作，以分隔線分開，順序同快速鍵頁簽；右鍵的第一項是「右鍵選單」，沒有「無」
4. 點擊：表 2 的版型（待確認問題 3）；點擊翻頁時雙擊停用（灰色），下面的說明一直顯示
5. 說明（灰色小字）在它說明的那一項正下方，同其他頁簽
6. 還原預設值：這一頁的全部
7. 也可以一欄，分「預覽模式」「閱讀模式」兩組（同其他頁簽的寫法），但多 5 列與一個組的標題，頁會比現在的對話框高，對話框跟著變高；建議兩欄
8. 「左右滾動」一列與它的說明在驗收時拿掉（M26-08）

### 表 1：新的預設按鍵

Ctrl+-、- 也包含數字鍵盤的 -，Ctrl++、+ 也包含數字鍵盤的 +（Qt 去掉「數字鍵盤」再找）。

| 情境 | 動作 | 1.0 | 1.1 |
|------|------|-----|-----|
| 全域 | 切換全螢幕 | F11 | F11、Alt+Enter |
| 縮圖模式 | 開啟 | Return（數字鍵盤的 Enter 寫死） | Return，兩個 Enter 鍵都是（M26-01；原定 Return、Enter（數字鍵盤）） |
| 縮圖模式 | 放大縮圖 | Ctrl+=（Ctrl＋數字鍵盤的 + 另外處理） | Ctrl+=、Ctrl++ |
| 預覽模式 | 下一頁 | →（PageDown 寫死） | →、PageDown |
| 預覽模式 | 上一頁 | ←（PageUp 寫死） | ←、PageUp |
| 預覽模式 | 放大 | Ctrl+=（另外處理） | Ctrl+=、Ctrl++、+ |
| 預覽模式 | 縮小 | Ctrl+- | Ctrl+-、- |
| 預覽模式 | 離開全螢幕或預覽模式（新） | （Esc 寫死） | Esc |
| 閱讀模式 | 向下捲動一個畫面（M26-06 改名） | Space（PageDown 寫死） | Space、PageDown |
| 閱讀模式 | 向上捲動一個畫面（M26-06 改名） | Shift+Space（PageUp 寫死） | Shift+Space、PageUp |
| 閱讀模式 | 放大（頁面寬度） | Ctrl+=（另外處理） | Ctrl+=、Ctrl++、+ |
| 閱讀模式 | 縮小（頁面寬度） | Ctrl+- | Ctrl+-、- |
| 閱讀模式 | 離開全螢幕或閱讀模式（新） | （Esc 寫死） | Esc |

### 表 2：滑鼠的項目與預設

粗體是新的預設，其他同 1.0。

| 項目 | 預覽模式 | 閱讀模式 | 可以選 |
|------|----------|----------|--------|
| 點擊 | 依閱讀方向（M26-05；原定右半下一頁、左半上一頁） | —（拖曳捲動） | 版型（設計重點 4.1） |
| 雙擊 | 切換全螢幕；點擊翻頁時停用（連點兩下是翻兩頁） | 切換全螢幕 | 無、動作 |
| 中鍵 | **切換全螢幕** | **切換全螢幕** | 無、動作 |
| 右鍵 | 右鍵選單 | 右鍵選單 | 右鍵選單、動作 |
| 側鍵（返回） | 返回（回到縮圖模式） | 返回 | 無、動作 |
| 側鍵（前進） | 無 | 無 | 無、動作 |
| 滾輪 | 翻頁 | —（捲動；Ctrl 改頁面寬度） | 翻頁、縮放（照舊） |
| 左右滾動 | **翻頁**（驗收時拿掉，同 1.0 沒有作用，M26-08） | —（頁面比視窗寬時左右捲動） | 翻頁、無 |

## 工作項目

每一項：先寫測試 → 實作 → 建置沒有警告 → 全部測試通過 → 格式化 → commit。

- [x] 1. 多組按鍵的資料（設計重點 1.1～1.3）：`KeyboardShortcutManager` 每個動作一個清單、`setShortcuts()`，衝突與讀設定的兩個階段以每一組判斷；用到單一按鍵的地方（說明文字中的按鍵等）改用第一組。要加的測試：`test_KeyboardShortcutManager`：兩組、三組都觸發；第四組被拒；衝突以每一組；改過的按鍵拿走沒改的動作的預設時只少那一組；全域與模式的規則以每一組
- [x] 2. settings.json 與快速鍵檔的格式（1.4～1.6）。要加的測試：`test_KeyboardShortcutManager`、`test_ShortcutFile`：存讀的來回（全部的動作、各種按鍵，沒有、一組、多組）；1.0 的設定與快速鍵檔照常讀；陣列中不是按鍵的值略過、其他組保留；超過三組
- [x] 3. 寫死的按鍵收進表中、新的預設（設計重點 2，表 1）：先以小程式在 Windows 實機確認 2.8 的比對。要加的測試：`test_PreviewPanel`、`test_ReadingPanel`、`test_ThumbnailPanel`、`test_MainWindow`：表 1 的每一組有效（數字鍵盤的按鍵加上 `KeypadModifier` 送）；取消之後沒有作用（原本取消不了）；Esc 先離開全螢幕；預設之間沒有衝突
- [x] 4. 快速鍵頁簽（設計重點 6.3，圖 1）。要加的測試：`test_SettingsDialog`：清單顯示全部的組、搜尋比對每一組、三個錄製框、清除一組、重設、衝突與取代只拿走那一組、匯入匯出多組
- [x] 5. 滑鼠的設定（3.6）：`Settings` 的新項目。要加的測試：`test_Settings`：預設、存讀、1.0 的 `preview_click_to_turn`、不認得的動作名稱用預設
- [x] 6. 滑鼠的動作（3.1～3.5）：雙擊、中鍵、右鍵、側鍵照設定；右鍵指定動作時，Shift+右鍵開啟右鍵選單。要加的測試：`test_PreviewPanel`、`test_ReadingPanel`、`test_MainWindow`：每一項照設定觸發動作；中鍵預設切換全螢幕；右鍵指定動作時不出現右鍵選單、Shift+右鍵出現；點擊翻頁時雙擊照舊翻兩頁；縮圖模式的側鍵照舊
- [x] 7. 點擊翻頁的版型與接縫（4）。要加的測試：`test_PreviewPanel`：四種版型；雙頁兩頁寬度不同時，點右頁靠接縫的地方是下一頁（修改前是上一頁）；單頁、旋轉 90 度、接縫在畫面外時以正中間為界
- [x] 8. 左右滾動（5；驗收時拿掉，M26-08）。要加的測試：`test_PreviewPanel`：往右下一頁、往左上一頁；頁面比視窗寬時先捲動；觸控板一次滑動只翻一頁；斜著滑、上下的量較大時不翻頁；設成「無」時不翻頁
- [x] 9. 設定對話框的「滑鼠」頁簽（6.1、6.2，圖 2）。要加的測試：`test_SettingsDialog`：頁簽的順序與內容；每一項存到設定；點擊翻頁時雙擊停用；還原預設值的範圍；預覽模式頁簽沒有滑鼠組；字母不重複。截圖與量測（6.4）
- [x] 10. 工具列的提示加上快速鍵（8）。要加的測試：`test_MainWindow`：工具列按鈕的提示有第一組按鍵；改了快速鍵、切換模式時跟著更新；沒有按鍵時只有名稱
- [x] 11. 文件：project_plan（快速鍵管理系統、滑鼠操作、設定對話框、settings.json）、使用手冊（英文、正體中文）、翻譯
- [x] 12. 發布流程（7，待確認問題 6）
- [x] 13. `CHANGELOG.md` 的 1.1.0；交付前的檢查：程式碼審查、clang-check、WSL 的 Debug 與 Release、CI、以發布流程試跑做出 1.1.0

### 既有的測試

一個動作一組按鍵的介面改成清單、寫死的按鍵改由快速鍵觸發、滑鼠的設定換到新的頁簽，`test_KeyboardShortcutManager`、`test_ShortcutFile`、`test_SettingsDialog` 與各面板的測試中檢查這些的部分會跟著改（改成檢查新的寫法，不放寬）。交付時列出。

## 驗收清單

| # | 操作 | 預期結果 | 結果 |
|---|------|----------|------|
| 1 | 執行 1.1.0 的安裝檔（升級 1.0.5） | 「關於 Tsuzuku」是 1.1.0；之前改過的快速鍵、滾輪與點擊的設定還在 | 通過 |
| 2 | 預覽模式：PageDown、PageUp；全螢幕時按兩次 Esc；Alt+Enter；Ctrl＋數字鍵盤的 +、-；不按 Ctrl 的 +、-（主鍵盤與數字鍵盤） | 照表 1；Esc 先離開全螢幕，再回到縮圖模式 | 數字鍵盤的 Alt+Enter 見 M26-01，其他通過 |
| 3 | 閱讀模式：同 2 | 照表 1：PageDown、PageUp 捲動一個畫面，+、- 改頁面寬度 | 通過 |
| 4 | 縮圖模式：數字鍵盤的 Enter；Ctrl＋數字鍵盤的 + | 開啟；縮圖放大 | 通過 |
| 5 | 快速鍵頁簽：預覽模式的「下一頁」第三組錄 N；在預覽模式按 N | 翻到下一頁 | 通過 |
| 6 | 把 PageDown 錄給預覽模式的「向下捲動一頁」，按「取代」；在預覽模式按 PageDown、→ | 「下一頁」剩 →、N；PageDown 捲動一個畫面，→ 照舊翻頁 | 通過 |
| 7 | 重新啟動；再匯出…，全部重設，匯入剛才的檔 | 重新啟動後照 6；匯入後回到匯出時的按鍵（含多組） | 通過 |
| 8 | 預覽模式、閱讀模式按中鍵 | 切換全螢幕 | 通過 |
| 9 | 滑鼠頁簽：預覽模式的點擊設成「整個畫面下一頁」，右鍵設成「上一頁」；在預覽模式按左鍵、右鍵、Shift+右鍵 | 左鍵下一頁、右鍵上一頁、Shift+右鍵出現右鍵選單 | 通過 |
| 10 | 側鍵（返回）設成「上一頁」、側鍵（前進）設成「下一頁」；在預覽模式、縮圖模式按側鍵 | 預覽模式照設定；縮圖模式照舊返回、前進 | 跳過（沒有側鍵的滑鼠；自動測試有） |
| 11 | 點擊設成「不翻頁」，雙擊頁面；再改回「右半下一頁、左半上一頁」，雙擊 | 不翻頁時雙擊切換全螢幕；改回後雙擊翻兩頁，設定頁的雙擊是灰色的 | 通過 |
| 12 | 雙頁，兩頁寬度不同的一組（驗收的測試資料），點寬的那頁靠接縫的地方 | 點右頁是下一頁、左頁是上一頁（以接縫為界） | 通過 |
| 13 | （有的話）滾輪左右傾斜、觸控板左右滑動；觸控板上下捲動放大的頁 | 往右下一頁、往左上一頁，一次滑動一頁；上下捲動時不翻頁 | 未通過（M26-02、M26-03；滾輪不能傾斜，沒有試） |
| 14 | 設定對話框的「快速鍵」「滑鼠」頁簽（系統的字體、32 點、英文的介面） | 照圖 1、圖 2；「預覽模式」頁簽沒有滑鼠組 | 通過 |
| 15 | 滑鼠停在工具列的按鈕上（返回、前進、上一層、重新整理、縮小、放大、全螢幕）；在快速鍵頁簽改「返回」的按鍵，再看一次；在縮圖模式與預覽模式看縮放的按鈕 | 提示有目前的快速鍵（例如「返回（Alt+左鍵）」），改了之後跟著變；縮放的按鈕依模式 | 通過 |
| 16 | 執行第二次交付的安裝檔（裝在第一次驗收的 1.1.0 上） | 「關於 Tsuzuku」是 1.1.0；設定照舊，第一次驗收時設的「右半下一頁、左半上一頁」「左半下一頁、右半上一頁」變成「依閱讀方向」 | 通過 |
| 17 | 預覽模式、閱讀模式：主鍵盤與數字鍵盤的 Alt+Enter；縮圖模式：主鍵盤與數字鍵盤的 Enter | 都切換全螢幕；縮圖模式都開啟（M26-01） | 通過 |
| 18 | 快速鍵頁簽：在「切換全螢幕」空的錄製框按數字鍵盤的 Alt+Enter；在預覽模式「下一頁」空的錄製框按數字鍵盤的 Ctrl+Enter，再在預覽模式按主鍵盤與數字鍵盤的 Ctrl+Enter | 前者顯示 Alt+Return 已用於這個動作（不加）；後者錄成 Ctrl+Return，兩個 Ctrl+Enter 都翻到下一頁（M26-01） | 通過 |
| 19 | 預覽模式（閱讀方向由右至左，預設）：點畫面的左半、右半；閱讀方向改為由左至右，再點；雙頁、寬度不同的一組（測試資料）點接縫的兩邊 | 由右至左時左半下一頁、右半上一頁，由左至右時相反；雙頁以接縫為界（M26-05） | 通過 |
| 20 | 「設定 → 滑鼠」的「點擊」（系統的字體、32 點、英文的介面） | 三項：依閱讀方向（預設）、整個畫面下一頁、不翻頁；文字完整（M26-05） | 通過 |
| 21 | 觸控板，頁面整個在視窗中：照平常的速度左右各滑 20 次、上下 10 次（M26-08 之後由第 27 項取代） | 每次滑動翻一頁，不往回翻、不多翻；上一次的慣性還沒停就滑時可能不翻（M26-02） | 未通過（M26-09） |
| 22 | 放大的頁面（比視窗高、寬）：觸控板上下滑動捲到底，再滑一次；左右滑到邊，再滑一次（左右的部分 M26-08 拿掉，不必試）。滑鼠滾輪捲到底，再轉一格 | 觸控板：捲到底（到邊）的那一次停住，再滑一次才翻頁；滾輪：到底之後的下一格翻頁（照舊，M26-03） | 通過 |
| 23 | 快速鍵頁簽（中文、英文的介面）：預覽、閱讀模式中 Space、↓ 的動作 | 中文「向下捲動一個畫面」「向上捲動一個畫面」與「向下捲動」「向上捲動」；英文 Page Down、Page Up 與 Scroll Down、Scroll Up（M26-06） | 通過 |
| 24 | 執行第三次交付的安裝檔（裝在第二次驗收的 1.1.0 上） | 「關於 Tsuzuku」是 1.1.0；設定照舊。settings.json 中之前的交付寫入的 `mouse.preview_horizontal_wheel` 留著，沒有作用（實作時的決定 40） | 通過 |
| 25 | 快速鍵頁簽（中文、英文的介面）：預覽模式、閱讀模式的清單；滑鼠頁簽的下拉選單 | 依類別排列：翻頁、資料夾、捲動、縮放、雙頁（預覽模式）、其他、動畫。例如「下一頁」「上一頁」「第一頁」「最後一頁」相連，「向下捲動」「向上捲動」「向下捲動一個畫面」「向上捲動一個畫面」相連；滑鼠頁簽的下拉選單同樣的順序（M26-07） | 通過 |
| 26 | 預覽模式：觸控板左右滑動，滾輪左右傾斜或 Alt+滾輪；頁面整個在視窗中、放大的頁各試 | 都不翻頁、不捲動，同 1.0（M26-08） | 通過 |
| 27 | 觸控板，頁面整個在視窗中：照平常的速度上下各滑 10 次（取代第 21 項） | 每次滑動翻一頁，不往回翻、不多翻；上一次的慣性還沒停就滑時可能不翻（上下滑動較少發生，M26-02、M26-09） | 通過 |
| 28 | 「設定 → 滑鼠」（系統的字體、32 點、英文的介面） | 沒有「左右滾動」，最後一列是「滾輪」；文字完整（M26-08） | 通過 |

## 待確認問題

1. **滑鼠自訂的做法**（設計重點 3）：
   - A. 固定的幾個位置各選一個動作：預覽、閱讀模式的雙擊、中鍵、右鍵、兩個側鍵，加上點擊的版型與左右滾動（表 2）；鍵盤照舊在快速鍵頁簽，兩者分開（**建議**：需要的都做得到，改動集中在滑鼠的處理與一個新的頁簽）
   - B. 滑鼠與鍵盤同一張表：滑鼠的按鍵（可以加修飾鍵，例如 Ctrl+中鍵）、雙擊、滾輪的方向和鍵盤的按鍵一樣是「一組按鍵」，在快速鍵頁簽中錄製，任何動作都能綁滑鼠，衝突在同一張表中檢查。成本約多一個節點：錄製框要能錄滑鼠（點錄製框本身也是按滑鼠）、點擊的版型與滾輪不容易寫成「一組按鍵」、settings.json 與快速鍵檔要能寫滑鼠
2. **頁簽的結構**（設計重點 6）：
   - A. 新增「滑鼠」頁簽，在「快速鍵」之後（圖 2；**建議**：容易找到，與其他頁簽一樣只有一層；系統的字體時對話框寬約 65 像素）
   - B. 「快速鍵」改為「鍵盤與滑鼠」，頁的最上面再以兩個按鈕切換鍵盤、滑鼠：頁簽不增加，但頁簽中又有一層切換，滑鼠的設定較難找到，快速鍵的清單也少一列的高度
3. **點擊的版型**（設計重點 4.1）：
   - A. 四種：右半下一頁、左半上一頁（預設）；左半下一頁、右半上一頁；整個畫面下一頁；不翻頁（**建議**）
   - B. A 的第一、二、四種（不要「整個畫面下一頁」）
   - C. A 再加左中右三等分：上一頁、顯示或隱藏控制列、下一頁
4. **一個動作最多幾組按鍵**（設計重點 1.1）：
   - A. 三組（**建議**：表 1 的放大要三組；編輯介面固定三個錄製框，最簡單）
   - B. 不限：編輯介面改成按鍵的清單加「新增」「移除」
5. **右鍵指定動作時，右鍵選單怎麼開**（設計重點 3.3）：
   - A. 按住 Shift 按右鍵；鍵盤的選單鍵、Shift+F10 照舊（**建議**）
   - B. 長按右鍵（約半秒）：右鍵的動作要等放開才知道是不是長按
   - C. 右鍵不能指定動作，固定是右鍵選單
6. **Dependabot 的 PR #1**（現況 5，設計重點 7）：
   - A. 在這個節點更新到 8，「Draft release」在 `test-release-*` 的 tag 也試跑到建立 Release 之前（**建議**：發布 1.1.0 之前就確認過 8 的 `merge-multiple`）
   - B. 在這個節點更新到 8，發布流程不改：8 的 `merge-multiple` 在發布 1.1.0 時才第一次執行
   - C. 這個節點不更新，關閉 PR：7 照常可以用，之後有新的版本 Dependabot 會再開

負責人（2026-12-06）：1～6 照建議（1 選 A：固定的位置各選一個動作；2 選 A：新增「滑鼠」頁簽；3 選 A：四種版型；4 選 A：最多三組；5 選 A：Shift+右鍵；6 選 A：在這個節點更新，「Draft release」在 `test-release-*` 的 tag 也試跑）。畫面照圖 1、圖 2。另外加入工具列的提示加上快速鍵（設計重點 8，工作項目 10）。

## 實作時的決定

1. **工作項目 1、2 的分界**：settings.json 的陣列（1.4）在工作項目 1 就讀寫：讀設定的兩個階段以每一組判斷，要有多組的設定才測得到。工作項目 2 是快速鍵檔的版本 2、存讀的來回與 1.0 的相容
2. **「改過的按鍵拿走沒改的動作的預設時只少那一組」的測試移到工作項目 3**：現在的預設每個動作只有一組，表 1 的預設有多組之後才測得到。工作項目 1 測的是改過的動作有多組時，拿走每一組被占用的預設（`load_changeWithSeveralKeys_takesEachDefaultItHas`）
3. **兩個改過的動作共用一組按鍵**（讀設定的第一階段）：其中一個整個回到預設（預設的全部按鍵），不是只少那一組：改過的是使用者寫的整個清單，只留下一部分會是使用者沒寫過的組合。與 1.0 相同，匯入的說明照舊是「%3維持預設」
4. **陣列中的值**：不是按鍵的（不是字串、空字串、無法解析）略過，其他組照用；與前面某一組相同或開頭相同的略過（Qt 兩組都不會觸發）；有效的超過三組時用前三組，其餘略過。匯入時分別說明「不是按鍵」「重複」「超過 3 組按鍵」。陣列中沒有一個有效時維持預設，空的陣列是沒有按鍵（同空字串）
5. **讀設定時被拿走預設的說明**：「%1 用於%2，%3改為沒有快速鍵」改為「%1 用於%2，從%3移除」：那個動作可能還有其他組
6. **快速鍵頁簽的清單在工作項目 1 就顯示全部的組**（設計重點 6.3 的一部分）：以「、」連接，與預設不同時粗體，搜尋比對每一組；否則設定中的多組只看得到第一組。錄製框到工作項目 4 之前仍是一個：錄的按鍵成為唯一的一組，「清除」移除全部，「重設」用預設的第一組（現在的預設都只有一組）
7. **2.8 的實機確認**（Windows 10，美式鍵盤配置；以小程式列出 Qt 為每個按鍵找的候選與比對的結果）：Shift+= 符合「+」，Ctrl+Shift+= 符合「Ctrl++」；數字鍵盤的 +、-、Enter 在 Qt 去掉「數字鍵盤」再找時符合「+」「-」「Enter」，加 Ctrl 時符合「Ctrl++」「Ctrl+-」；Shift+- 是「_」，不符合「-」。表 1 照原定
8. **數字鍵盤的 Enter 寫成 `Enter`**（Qt 的 Return 是主鍵盤的 Enter，Enter 是數字鍵盤的）：不寫成 `Num+Enter`，Qt 去掉「數字鍵盤」再找時就符合，與 +、- 一致。驗收時改為兩個 Enter 是同一個鍵，只寫 `Return`（M26-01，實作時的決定 36）
9. **全螢幕的 Alt+Enter 是主鍵盤的 Enter**（`Alt+Return`）：數字鍵盤的 Alt+Enter 在 Qt 是另一組（`Alt+Enter`），不符合。預設不加（「切換全螢幕」已有兩組），要的話可以自己加成第三組。驗收時改為兩個 Enter 是同一個鍵，`Alt+Return` 兩個都有效（M26-01）
10. **「離開」的 Esc 取消之後**：全螢幕時 Esc 照舊離開全螢幕（視窗中固定的 Esc，同縮圖模式，設計重點 2.6），但不再回到縮圖模式；不在全螢幕時沒有作用。全螢幕時總有離開的按鍵
11. **右鍵選單的「回到縮圖模式」**顯示那個模式「離開」的第一組按鍵（原本固定顯示 Esc）；沒有按鍵時只有名稱
12. **「離開」在快速鍵清單中的位置**：預覽、閱讀模式都在「顯示或隱藏控制列」之後
13. **錄製框錄到的按鍵**（Windows 10 實機，美式鍵盤配置，以小程式確認）：Shift+= 錄成「+」；數字鍵盤的按鍵不帶「數字鍵盤」：+、-、Enter、3 錄成「+」「-」「Enter」「3」，Num Lock 關閉時的 PageDown 錄成「PgDown」，Ctrl＋數字鍵盤的 + 是「Ctrl++」，Alt＋數字鍵盤的 Enter 是「Alt+Enter」（可以這樣加成「切換全螢幕」的第三組，實作時的決定 9；驗收時改為錄成主鍵盤的「Alt+Return」，M26-01）。與表 1 的預設一致，錄的按鍵兩個鍵盤都有效。例外是 Ctrl+Shift+=：錄成「Ctrl+Shift+=」，在美式鍵盤上與預設的「Ctrl++」是同一個鍵，衝突的檢查比對寫出的按鍵看不出來，兩個都有效時按了都不觸發（Qt 視為不明確）。只發生在自己錄 Ctrl+Shift+= 給縮圖、預覽、閱讀模式或全域的動作時；不處理，交付時說明
14. **錄在空的錄製框**：接在已有的按鍵之後（例如只有一組時錄在第三個，成為第二組），按鍵之間沒有空位，第一組一直是選單中顯示的那組。清除一組時，後面的往前移
15. **錄的按鍵是這個動作另一組已有的**（或開頭相同，Qt 分不出來）：不改，說明「%1 已用於這個動作。」，沒有「取代」。錄在同一個框、與原本相同時不說明
16. **三個「清除」沒有字母**：同一頁一個字母只用一次（M15），三個按鈕不能共用 C。原本的 Alt+C 沒有了，以 Tab 移到「清除」
17. **重設時預設的某一組已給了其他動作**：同錄製時的衝突，每一組說明一行（哪個動作），「取代」只從那些動作拿走那幾組；錄製框先顯示預設，取代之後才套用
18. **等「取代」時按「清除」或錄另一組**：放棄等待的那組（同 1.0）；「清除」照常清除那一框原本的按鍵
19. **滑鼠的設定在 settings.json 的名稱**（設計重點 3.6）：`mouse.<模式>_<位置>`，模式是 `preview`、`reading`，位置是 `double_click`、`middle_click`、`right_click`、`back_button`、`forward_button`；值是動作的名稱，「無」是 `"none"`，右鍵的「右鍵選單」是 `"context_menu"`（右鍵沒有「無」）。左右滾動 `preview_horizontal_wheel`（`"turn_page"`、`"none"`；M26-08 拿掉）。寫進 project_plan 的 settings.json（v3.40）
20. **點擊翻頁的版型與 1.0 的開關**：版型存在 `preview_click_layout`，只有翻頁的三種；「不翻頁」是 `preview_click_to_turn` 為 false，版型不變。1.0.x 讀到的開關不變，關掉再打開時本版回到原本的版型；不必判斷兩個值矛盾的情況
21. **滑鼠可以選的動作**：那個模式與全域的，以快速鍵的表判斷（`KeyboardShortcutManager::HasAction()`，同快速鍵頁簽列出的）。其他模式的動作、不認得的名稱用預設並寫入記錄檔（同其他設定）；程式設定其他模式的動作時也存成預設
22. **滑鼠的動作怎麼執行**：預覽、閱讀模式的面板只說是哪個位置（`MouseActionRequested`），主視窗照設定找那個動作的 `QAction`（模式的或全域的），能用時 `trigger()`，同按快速鍵；不能用（停用）時不做事。原本面板的 `FullScreenRequested` 拿掉，雙擊的預設是「切換全螢幕」，結果同 1.0
23. **快速連按兩下**：第二下在 Qt 是雙擊的事件。中鍵、側鍵每按一下都執行（例如中鍵快速按兩下是進入又離開全螢幕）；右鍵每放開一次。側鍵原本只認按下的事件，快速的第二下沒有作用；改為兩下都執行，縮圖模式也是（快速按兩下返回是返回兩次，同瀏覽器），交付時說明
24. **右鍵指定動作時的右鍵選單**：放開時執行動作；系統的右鍵選單事件（Windows 在放開之後、Linux 在按下時）不開選單，按住 Shift 時才開；鍵盤的選單鍵、Shift+F10 照常開
25. **點擊的界線**（設計重點 4.2）：兩頁左右並排、接縫在檢視區之內（不含兩邊的邊緣）時以接縫為界。空白頁照一頁算：它的位置照一頁留著，畫面上一邊是頁、一邊是空白，未放大時接縫就在正中間；讀不出來的頁也照一頁算（它的位置同另一頁）。點在界線上算右半（同 1.0 的正中間）
26. **預覽面板只認版型**：`PreviewPanel` 的 `SetClickToTurn()` 改為 `SetClickLayout()`，「不翻頁」是 `ClickLayout::None`；主視窗照 `Settings::GetPreviewClickLayout()` 設定（1.0 的開關關閉時是「不翻頁」）
27. **左右滾動的細節**（設計重點 5；M26-08 拿掉，見實作時的決定 40）：左右的量大於上下的量時才算左右，相等時算上下；設成「無」時同 1.0，只看上下的量（斜著滑時上下的部分照常）。左右不縮放，不看 Ctrl 與滾輪的設定。上下、縮放、左右各自累積觸控板的小量，用了一種時其他的餘量清掉（同 M23 的上下與縮放）；同一次滑動翻過頁之後，上下與左右都不再翻頁，停一下再滑才翻
28. **Windows 的 Alt+滾輪**：Qt 在 Windows 把 Alt+滾輪轉成左右滾動（往下是往右；Qt 6.12.1 的 `qwindowspointerhandler.cpp`），所以 Alt+滾輪往下是下一頁、往上是上一頁；1.0 沒有作用。交付時說明（M26-08 之後同 1.0，沒有作用）
29. **「滑鼠」頁簽的字母**（設計重點 6.2）：Mouse 的五個字母都已用在其他頁簽或各頁（M 記憶體頁簽，O、S、E 多頁的設定，U 每一頁的「還原預設值」）。M 給「滑鼠」，「記憶體」頁簽改為 Y（`Memor&y`）；Y 原本在閱讀模式頁的「方式」與記憶體頁的「solid 壓縮檔快取的記憶體」，分別改為 E、S。原本 Alt+M 是記憶體頁簽，現在是滑鼠頁簽，交付時說明
30. **兩欄的寬度**：每一列的左右兩半各占一半（不看內容），各列的欄因此對齊；列的寬度是較寬的一邊的兩倍，兩欄之間空兩個字元的寬度。下拉選單有空間時照最長的一項，受螢幕限制時（最大的字體）最少約 10 個字元：照最長的一項時，英文 32 點的滑鼠頁最少要 2195 像素，對話框比螢幕寬；最少 10 個字元時與其他頁需要的寬度相當（量測見工作紀錄）。英文 32 點時「Right Half Next, Left Half Previous」的結尾被切掉（展開的清單有全部的文字）；M26-05 之後沒有這一項，「By Reading Direction」完整顯示
31. **縮圖模式的側鍵的說明**放在「側鍵（前進）」之下（圖 2 在頁的最下面）：說明在它說明的項目正下方（圖 2 的 5）；放在頁的最下面要另外空一行，與左右滾動的說明分開
32. **點擊翻頁時「雙擊」的字母**（Alt+L）到閱讀模式的雙擊：預覽模式的停用時不能取得焦點。欄的標題（預覽模式、閱讀模式）是粗體，同組的標題
33. **記錄檔中的點擊**：照 settings.json 寫 `preview_click_to_turn` 與 `preview_click_layout` 兩行；「不翻頁」只寫 `preview_click_to_turn`（版型不變，實作時的決定 20）。一次改變只發一次 `SettingsChanged()`
34. **工具列的提示的寫法**（設計重點 8）：返回、前進、上一層、重新整理、全螢幕是選單的名稱（去掉字母，同 1.0）；縮放的按鈕在預覽、閱讀模式是那個模式的「放大」「縮小」，縮圖模式是快速鍵頁簽的「放大縮圖」「縮小縮圖」（選單中是「縮圖大小」之下的「放大」「縮小」）。中文的括號是全形，同動畫的按鈕（M12）；網址列的星號原本是半形的「 (Ctrl+D)」，改為同一個寫法。按鍵的寫法同選單，由 Qt 翻譯：中文介面是「Alt+左鍵」（設計重點 8 的「Alt+←」是示意；project_plan 在工作項目 11 改為實際的寫法）。星號的括號交付時說明
35. **`test-release-*` 的試跑**（設計重點 7.2）：同一個工作（「Draft release」）以步驟的條件分開，說明與 `SHA256SUMS.txt` 的做法兩者相同，只有最後一步不同（`v*` 建立草稿，`test-release-*` 上傳成 artifact `draft-release`）。artifact 只有說明與 `SHA256SUMS.txt`：檔案本來就是那次執行的 artifact，不重複上傳。工作的權限照舊（contents: write），試跑不用到。development_process 的「發布」、BUILD.md、project_plan 跟著改
36. **兩個 Enter 鍵是同一個鍵的做法**（M26-01）：按鍵一律記成 `Return`（`KeyboardShortcutManager::Normalized()`：數字鍵盤的 `Enter` 換成 `Return`，去掉「數字鍵盤」），讀設定與快速鍵檔、`SetShortcuts()`、錄製、比對衝突與找動作時都換；動作的 `QAction` 另外加上把 `Return` 換成 `Enter` 的各組，排在動作自己的按鍵之後（選單照舊顯示第一組），組合鍵中有幾個 `Return` 就加上每一種按法。介面照 Qt 的名稱顯示為 Return（選單中的按鍵是 Qt 畫的）。陣列中 `Enter` 與 `Return` 都有時，後面的照「重複」略過；1.0 錄的數字鍵盤的 `Alt+Enter` 讀成 `Alt+Return`。在文字框打字時，主視窗比對檔案操作的按鍵也先換（否則數字鍵盤的 Enter 在打字時會觸發檔案操作）
37. **點擊翻頁依閱讀方向的做法**（M26-05）：版型的值改為 `by_reading_direction`（預設）與 `anywhere_next`；M26 開發中的 `right_half_next`、`left_half_next` 沒有發布過，不再認得（記錄檔有警告，用預設）。1.0 的開關打開時是依閱讀方向：預設的由右至左時與 1.0 相反（負責人決定，寫進 `CHANGELOG.md`）。兩半的界線照舊（設計重點 4.2）。設定頁的項目是「依閱讀方向」（英文 By Reading Direction），不另加說明，使用手冊有
38. **觸控板的規則**（M26-02、M26-03）：只在預覽模式，滑鼠滾輪的每一格照舊。停 0.1 秒算是下一次滑動（`kWheelPauseMs`，M23 是 0.25 秒）：記錄中同一次滑動的事件間隔最多 47 毫秒，不用 60 毫秒，離 47 太近。一次滑動捲動過或翻過頁之後（`wheel_moved_`），到停頓之前都不翻頁，哪個方向都一樣：取代 M23 的「往反方向就重新算」（手指離開時的反方向事件因此往回翻）；捲動照舊。整格的量（120 的倍數）只在同一次滑動的每個事件都是整格時當成滾輪（`wheel_whole_`），一格一頁。M26-02 的方案二（Windows 的 raw input 以觸控板回報的手指分辨每一次滑動）沒有採用。閱讀模式的滾輪是捲動，不變；Ctrl+滾輪的縮放不變
39. **「向下捲動一個畫面」的英文**（M26-06）：照舊是 Page Down、Page Up（同按鍵的名稱，英文中沒有「一頁」與「一個畫面」的混淆）；只改正體中文的翻譯
40. **左右滾動拿掉的做法**（M26-08）：預覽模式的滾輪只看上下的量（`angleDelta().y()`），同 1.0：只有左右的量的事件不算，也不算進滑動的停頓；斜著滑時上下的部分照常（翻頁、捲動，按住 Ctrl 時縮放）。上下照第二次交付的規則（實作時的決定 38）。開發中的版本寫入的 `mouse.preview_horizontal_wheel` 沒有發布過，不特別處理：同其他不認得的項目原樣保留，沒有作用。閱讀模式照舊（頁面比視窗寬時左右捲動）

## 驗收說明

**第一次交付（2026-12-07）**：

- **完成**：工作項目 1～13：
  - 多組按鍵：每個動作最多三組（快速鍵頁簽的三個錄製框，圖 1）；原本寫死的按鍵（Esc、PageDown、PageUp、數字鍵盤的 Enter、Ctrl＋數字鍵盤的 +）收進快速鍵的表，可以改或移除；新的預設（表 1）；快速鍵檔的版本 2
  - 滑鼠：新的「滑鼠」頁簽（圖 2）；預覽、閱讀模式的雙擊、中鍵、右鍵、側鍵照設定，中鍵預設切換全螢幕，右鍵指定動作時 Shift+右鍵開啟右鍵選單；點擊翻頁的四種版型，雙頁時以接縫為界；左右滾動翻頁
  - 工具列的提示有快速鍵
  - 發布流程：`actions/download-artifact` 8（Dependabot 的 PR #1）；`test-release-*` 的 tag 也做出說明與 `SHA256SUMS.txt`
  - 文件：project_plan（v3.37～v3.42）、使用手冊與 README（英文、正體中文）、development_process（v1.13）、BUILD.md；`CHANGELOG.md` 的 1.1.0
  - 測試與檢查（`f43970e`）：Windows 全部 110 個測試通過（每個工作項目與修正各跑一次），建置沒有警告，格式與 clang-check（250 個檔案）通過；WSL 的 Debug、Release 建置沒有警告、109 個測試全部通過；CI（https://github.com/terry0174/tsuzuku/actions/runs/47673366554 ）全部通過（第一次在 macOS 差 1 像素，已修正，見工作紀錄 2026-12-07）；發布流程的試跑（https://github.com/terry0174/tsuzuku/actions/runs/47673373663 ，`test-release-m26-2`）
- **要驗收的檔案**：發布流程做出的 1.1.0（https://github.com/terry0174/tsuzuku/actions/runs/47673373663 ，`f43970e` 的程式）。在那次執行的頁面下載 `windows` artifact（安裝檔與可攜版）；同一頁的 `draft-release` 是發布時 Release 的說明與 `SHA256SUMS.txt`（供參考）；本機的 `build\dev-release\tsuzuku.exe` 也是這次的程式
- **測試資料**：第 12 項用 `build\scratch\m26-acceptance\pairs`（6 頁；第一頁單獨，002 與 003、004 與 005 兩組並排，寬度不同，頁上有大的頁碼）
- **要驗收的**：驗收清單第 1～15 項。第 13 項沒有能左右傾斜的滾輪或觸控板時，可以用 Windows 的 Alt+滾輪試左右滾動（實作時的決定 28）
- **改了與移除的既有測試**：各工作項目的工作紀錄列出（改成檢查新的寫法，不放寬）；移除的只有 `test_KeyboardShortcutManager` 的 `triggerKeypadPlus_withModifiers_triggersTheActionOfEqualsAsThem`（被測的函式依設計重點 2.3 拿掉，Ctrl＋數字鍵盤的 + 改由三個面板的測試檢查）
- **程式碼審查**：2 項，都不修改程式：1 項不成立（加上測試確認），1 項同實作時的決定 18；見工作紀錄
- **請負責人確認**：實作時的決定 1～35，特別是：
  - 13：自己錄 Ctrl+Shift+= 時，與預設的 Ctrl++ 是同一個鍵，衝突的檢查看不出來，兩個都不觸發；不處理
  - 23：側鍵快速按兩下執行兩次（縮圖模式也是：返回兩次）
  - 28：Windows 的 Alt+滾輪會翻頁（1.0 沒有作用）
  - 29：Alt+M 改為「滑鼠」頁簽，「記憶體」頁簽改為 Alt+Y
  - 30：英文、32 點時點擊版型的文字結尾被切掉（展開的清單有全部的文字）
  - 31：縮圖模式的側鍵的說明放在「側鍵（前進）」之下（圖 2 在頁的最下面）
  - 34：網址列星號的提示改為全形括號
  - 35 與 development_process v1.13：試跑的做法
- **建議加入待處理清單**（M26-R1）：`test_MainWindow` 的 `hideCursorIfIdle_pointerOverAnotherWindowOfTheProgram_staysAndComesBack` 先設自發再以 `sendEvent()` 送，實際送的不是自發的事件；測試通過，是否影響它的檢查未確認（工作項目 3 的工作紀錄）。放到哪個節點由負責人決定
- **通過後**：合併到 main（ff）並 push；tag `v1.1.0` 並 push，發布流程建立 Release 的草稿，由負責人發布；Dependabot 的 PR #1 在 main 更新之後，下一次檢查時自動關閉；版本號改為 1.2.0；roadmap 的 M26 改為通過

**第二次交付（2026-12-07）**：

- **完成**：第一次交付的回饋 M26-01～M26-03、M26-05、M26-06（M26-04 另開節點）：
  - M26-01：快速鍵中主鍵盤與數字鍵盤的 Enter 是同一個鍵（實作時的決定 36）
  - M26-05：點擊翻頁依閱讀方向，版型剩三種：依閱讀方向（預設）、整個畫面下一頁、不翻頁。預設的由右至左時點左半是下一頁，與 1.0 相反，寫進 `CHANGELOG.md`（實作時的決定 37）
  - M26-02、M26-03：觸控板的規則（實作時的決定 38）：停 0.1 秒算是下一次滑動；翻頁之後同一次滑動不再翻頁，哪個方向都一樣；整格的量只在整次滑動都是整格時當成滾輪；捲動過頁面的那一次滑動到底時停住，再滑一次才翻頁。以實際的程式重播第一次驗收時的記錄（51 次滑動）：剛好翻一頁的由 27 次變成 48 次，另外 3 次沒翻（上一次的慣性還沒停就滑），沒有多翻或往回翻
  - M26-06：「向下捲動一頁」「向上捲動一頁」改名為「向下捲動一個畫面」「向上捲動一個畫面」，英文照舊（實作時的決定 39）
  - 文件：project_plan v3.43、使用手冊（英文、正體中文）、`CHANGELOG.md` 的 1.1.0
  - 測試與檢查（`f9e2048`）：Windows 全部 110 個測試通過（每項修正各跑一次），建置沒有警告，格式與 clang-check（250 個檔案）通過；WSL 的 Debug、Release 建置沒有警告、109 個測試全部通過；CI（https://github.com/terry0174/tsuzuku/actions/runs/47768892011 ）全部通過；發布流程的試跑（tag `test-release-m26-3`，https://github.com/terry0174/tsuzuku/actions/runs/47768453885 ）做出 windows、linux 與 draft-release，tag 已刪除
- **要驗收的檔案**：發布流程做出的 1.1.0（https://github.com/terry0174/tsuzuku/actions/runs/47768453885 ，`f9e2048` 的程式），同第一次交付：在那次執行的頁面下載 `windows` artifact；本機的 `build\dev-release\tsuzuku.exe` 也是這次的程式
- **測試資料**：第 19 項用 `build\scratch\m26-acceptance\pairs`（同第 12 項）
- **要驗收的**：驗收清單第 16～23 項。觸控板（第 21、22 項）不如預期時，可以再以 `build\scratch\m26-wheel\wheel_record.cmd` 記錄，視窗中的翻頁次數已改用新的規則
- **因需求改變而改的既有測試**（改成檢查新的規則，不放寬；各項見驗收紀錄的處理）：
  - M26-01：`test_ThumbnailPanel` 的 `enterKeyOfKeypad_takenOffOpening_doesNothing`（只取消數字鍵盤的 Enter，新的規則下做不到）改為 `enterKeys_openingOnCtrlReturn_openOnlyWithCtrl`；預設按鍵的測試中「開啟」只有 `Return`；各種按鍵的來回中的 `Num+Enter` 現在與 `Return` 是同一個鍵，改為 `Num+9`
  - M26-05：點擊翻頁的測試照新的規則（由右至左時左半下一頁）：`test_PreviewPanel` 6 個、`test_Settings` 的預設與各版型的讀寫、`test_SettingsDialog` 的滑鼠頁簽 2 個、`test_MainWindow` 2 個
  - M26-03：`test_PreviewPanel` 的 `wheel_touchpadSwipeOverATallPage_scrollsOnButTurnsOnce`（同一次滑動捲到底就翻頁，M23 的規則）改為 `wheel_touchpadSwipeOverATallPage_stopsAtItsEndAndTheNextTurns`
- **請負責人確認**：實作時的決定 36～39
- **通過後**：同第一次交付；另外 M26-04（三個模式中相同的動作合併）與 M26-R1 加進 roadmap 的待處理清單

**第三次交付（2026-12-07）**：

- **完成**：第二次交付的回饋 M26-07～M26-09（M26-10 與 M26-04 放在同一個節點）：
  - M26-07：快速鍵頁簽中預覽、閱讀模式的動作依類別排列：翻頁 → 資料夾 → 捲動 → 縮放 → 雙頁 → 其他 → 動畫，類別之內的順序不變；滑鼠頁簽的下拉選單跟著改
  - M26-08：預覽模式的滾輪只看上下的量，同 1.0：滾輪左右傾斜、觸控板左右滑動（Windows 的 Alt+滾輪也是）不翻頁也不捲動，斜著滑時上下的部分照常；上下照第二次交付的規則（實作時的決定 38）。滑鼠頁簽的「左右滾動」與 settings.json 的 `mouse.preview_horizontal_wheel` 拿掉（實作時的決定 40）；閱讀模式照舊
  - M26-09：隨 M26-08 解決。上下滑動較慢、慣性短，記錄的 11 次在第二次交付的規則下都正確
  - 文件：project_plan v3.43、使用手冊（英文、正體中文）、`CHANGELOG.md` 的 1.1.0
  - 測試與檢查（`175116a`）：Windows 全部 110 個測試通過（每項修正各跑一次），建置沒有警告，格式與 clang-check（250 個檔案）通過；WSL 的 Debug、Release 建置沒有警告、109 個測試全部通過；CI（https://github.com/terry0174/tsuzuku/actions/runs/47835140506 ）全部通過；發布流程的試跑（tag `test-release-m26-4`，https://github.com/terry0174/tsuzuku/actions/runs/47835155074 ）做出 windows、linux 與 draft-release，tag 已刪除
- **要驗收的檔案**：發布流程做出的 1.1.0（https://github.com/terry0174/tsuzuku/actions/runs/47835155074 ，`175116a` 的程式），同之前：在那次執行的頁面下載 `windows` artifact；本機的 `build\dev-release\tsuzuku.exe` 也是這次的程式
- **要驗收的**：驗收清單第 24～28 項，與第二次交付還沒有結果的第 16～20、22（只有上下的部分）、23 項；第 21 項由第 27 項取代。已裝過第二次交付的，第 16 項看「設定 → 滑鼠」的點擊即可（之後沒改過時是「依閱讀方向」）。觸控板（第 22、27 項）不如預期時，可以再以 `build\scratch\m26-wheel\wheel_record.cmd` 記錄，視窗中的翻頁次數已改為這次的規則（只看上下）
- **因需求改變而改的既有測試**（不放寬；各項見驗收紀錄的處理）：
  - M26-07：`test_SettingsDialog` 的 `shortcuts_list_hasTheActionsThatWorkNow`、`shortcuts_readingMode_listedWithItsKeys` 改為新的順序（修正前失敗）
  - M26-08，拿掉左右翻頁的：`test_PreviewPanel` 的 `wheel_acrossRightAndLeft_turnToTheNextAndThePreviousPage`、`wheel_acrossAWidePage_scrollsThenTurns`、`wheel_touchpadSwipeAcross_turnsOnePage`、`wheel_swipedAcrossAndALittleUp_turnsAsAcross`；`wheel_acrossTurnedOff_onlyDownAndUpCount`（設成「無」時左右沒有作用）改為 `wheel_across_neitherTurnsNorScrolls`（左右一律沒有作用，修正前失敗）
  - M26-08，觸控板規則（M26-02、M26-03）的 5 個改以上下滑動測，規則相同：`wheel_touchpadSwipesATenthOfASecondApart_turnAPageEach`、`wheel_touchpadLiftedTheOtherWay_turnsNoMore`、`wheel_touchpadWholeStepsInASwipe_areNotTheWheels`、`wheel_touchpadSwipesRecorded_turnAPageEach`（記錄的左右滑動當成往下，比上下滑動難）；`wheel_touchpadSwipeAcrossAWidePage_stopsAtItsEdge` 改為 `wheel_touchpadSwipeAlongAWidePage_stopsAtItsEdgeAndTheNextTurns`（頁面只比視窗寬時往下滑，到邊停住）
  - M26-08，拿掉這個設定的部分：`test_Settings` 4 個（其中不認得的值的警告 12 個改為 11 個，settings.json 的 `mouse` 的項目 14 個改為 13 個）、`test_SettingsDialog` 7 個（其中滑鼠頁簽的下拉選單 13 個改為 12 個，改變的次數少 1）、`test_MainWindow` 1 個
- **請負責人確認**：
  - 實作時的決定 40
  - 驗收紀錄 M26-10 的記錄（在 M26-04 的節點做），特別是 (4)：負責人回覆「按建議」，照討論時的建議記成名稱維持「向左翻頁」「向右翻頁」（快速鍵頁簽在名稱旁邊顯示 ←、→），不改為「往左一頁」「往右一頁」
- **通過後**：同第一次交付；另外 M26-04、M26-10（同一個節點）與 M26-R1 加進 roadmap 的待處理清單

## 工作紀錄

### 2026-12-06

- 規劃前的檢查（現況的開頭）
- 現況逐項對照程式：快速鍵（`KeyboardShortcutManager`、各面板的 `keyPressEvent()`）、滑鼠（`PreviewPanel`、`ReadingPanel`、`MainWindow::eventFilter()`）、雙頁的位置（`PageGeometry`）、設定對話框（頁簽與寬度）。修改前的設定對話框截圖存在 `build/scratch/m26-before`
- 計畫草稿：設計重點、圖 1、圖 2、表 1、表 2、待確認問題 1～6
- 停在：等負責人決定待確認問題、討論畫面；定案之前不寫程式
- 計畫定案（負責人：照建議，見待確認問題的最後）；工具列的提示加上快速鍵加入範圍（設計重點 8，工作項目 10，驗收清單 15）。接著是工作項目 1
- project_plan 的鍵盤部分（v3.37）：多組按鍵、settings.json 的陣列、快速鍵檔的版本 2、表 1 的預設與新的動作、快速鍵頁簽的錄製框、工具列的提示。滑鼠的部分在工作項目 5 之前更新
- 工作項目 1 完成：`KeyboardShortcutManager` 每個動作一個清單，最多三組（`SetShortcuts()`、`RemoveShortcut()`、`GetShortcuts()`；`BindShortcut()`、`UnbindShortcut()` 移除），衝突與讀設定的兩個階段以每一組判斷，settings.json 兩組以上寫陣列；說明文字中的按鍵用第一組。實作時的決定 1～6
- 改了的既有測試（交付時列出）：`test_KeyboardShortcutManager` 的 `bindShortcut_*`、`unbindShortcut_*`、`getAction_boundSequence_findsAction`、`getDefaultShortcut_afterAChange_isStillTheDefault` 改為多組的版本（`setShortcuts_*`、`getAction_anyOfTheKeys_findsTheAction`、`getDefaultShortcuts_afterAChange_areStillTheDefaults`）；`defaults_everyContext_haveNoConflicts` 改以每一組檢查；`loadFromSettings_wrongTypes_areReported` 的種類改名（`NotAStringOrArray`）；`createAction_*`、`saveToSettings_loadedAgain_*` 加上多組。`test_MainWindow`、`test_PreviewPanel`、`test_ReadingPanel`、`test_SettingsDialog`、`test_ThumbnailPanel` 改用 `SetShortcuts()`（一組或沒有），檢查的內容不變
- 工作項目 2 完成：快速鍵檔的版本改為 2（讀的時候照舊不檢查版本）。存讀的來回測試：`tests/core/ShortcutKeys.h` 產生各種按鍵，全部的動作依序是沒有、一組、兩組、三組；settings.json（`test_KeyboardShortcutManager`）與快速鍵檔（`test_ShortcutFile`）都驗證兩個方向。1.0 的設定與快速鍵檔照常讀，寫回時相同（快速鍵檔是版本 2）。陣列中不是按鍵的值、超過三組的測試在工作項目 1（實作時的決定 1）
- 改了的既有測試：`test_ShortcutFile` 的 `writeShortcutFile_shortcuts_withTheFormatAndVersion` 改為版本 2
- project_plan 的 settings.json 範例中 PageDown、PageUp 改為 `PgDown`、`PgUp`（v3.38）：Qt 的文字是這兩個，寫成 PageDown 讀不到
- 工作項目 3 完成：表 1 的預設；新的動作「離開全螢幕或預覽模式」「離開全螢幕或閱讀模式」（`LeaveMode`，settings.json 的 `leave_mode`）；拿掉面板中的固定鍵（`PreviewPanel`、`ReadingPanel` 的 `keyPressEvent()`，`ThumbnailPanel` 的數字鍵盤 Enter）與 M23 的 `TriggerKeypadPlus()`；右鍵選單的「回到縮圖模式」顯示「離開」的按鍵。2.8 先以小程式在 Windows 實機確認（`build/scratch/keymatch`）。實作時的決定 7～12
- 新的測試：`test_KeyboardShortcutManager` 的 `defaults_keysFormerlyFixedAndNew_followTableOne`（表 1 的每一組；縮圖模式沒有單獨的 +、-，也沒有「離開」）、`load_changeWithOneOfSeveralDefaults_theActionKeepsItsOthers`（實作時的決定 2）；`test_PreviewPanel`、`test_ReadingPanel` 的單獨的 +、-（主鍵盤與數字鍵盤）、固定過的按鍵取消之後沒有作用；`test_ThumbnailPanel` 的數字鍵盤 Enter 取消之後沒有作用、Ctrl++；`test_MainWindow` 的 Alt+Enter、Esc 取消之後只離開全螢幕、右鍵選單顯示「離開」的按鍵
- 改了與移除的既有測試（交付時列出）：
  - `test_KeyboardShortcutManager`：移除 `triggerKeypadPlus_withModifiers_triggersTheActionOfEqualsAsThem`，被測的函式依設計重點 2.3 拿掉；Ctrl＋數字鍵盤的 + 照舊由三個面板的測試檢查（現在經由預設的 Ctrl++）。`defaults_noSettings_followProjectPlan` 的預覽、閱讀模式各多一個動作
  - `test_PreviewPanel` 的 `escape_asksToLeave`、`pageDownAndUp_turnWhateverTheDirection`、`pageDownAndUp_keypad_turnToo`，`test_ReadingPanel` 的 `pageDownKey_aScreenDownAndPageUpBack`：按鍵改由快速鍵觸發，先設定快速鍵、把焦點給面板，檢查的內容不變
  - `test_MainWindow`：`previewMode_leavingAPageInAnArchive_selectsIt` 先顯示視窗、等它成為作用中、焦點在頁面，再按 Esc。`previewMode_otherWindowWhileDraggingTheSlider_endsTheDrag` 送給另一個視窗的 Esc 改為系統送的方式（先 ShortcutOverride，沒有快速鍵接走時再送自發的按鍵）：`QTest::keyClick()` 以作用中的視窗（主視窗）找快速鍵，Esc 成了預覽模式的快速鍵；另外檢查仍在預覽模式
  - `test_SettingsDialog` 的 `shortcuts_list_hasTheActionsThatWorkNow`、`shortcuts_readingMode_listedWithItsKeys`：清單多了「離開…」，按鍵照表 1
- 遇到的問題：`QApplication::sendEvent()` 會把事件改為非自發的，`QSpontaneKeyEvent::setSpontaneous()` 之後要以 `notify()` 送（同 `test_SettingsDialog` 的滾輪）。`test_MainWindow` 的 `hideCursorIfIdle_pointerOverAnotherWindowOfTheProgram_staysAndComesBack` 也是先設自發再 `sendEvent()`，實際送的不是自發的；測試通過，是否影響它的檢查未確認，不在這個節點的範圍，記下來
- 工作項目 4 之前的暫時狀態：快速鍵頁簽的錄製框仍是一個，「重設」只回到預設的第一組（實作時的決定 6）；表 1 的預設有多組之後，在頁簽上重設這些動作只剩第一組。工作項目 4 改為全部
- 下一步：工作項目 4（快速鍵頁簽的三個錄製框；先確認錄製框錄到的數字鍵盤按鍵）
- 工作項目 4 完成：快速鍵頁簽三個錄製框，各有「清除」；錄在有按鍵的框取代那一組，錄在空的框接在後面；「重設」回到全部的預設；衝突時說明每一組與哪個動作，「取代」只拿走那幾組。`KeyboardShortcutManager::Overlaps()` 改為公開，頁簽以同一條規則檢查同一個動作的其他組。錄製框錄到的按鍵先以小程式在 Windows 實機確認（`build/scratch/keymatch/keyrecord`）。實作時的決定 13～18
- 截圖（`build/scratch/m26-item4`：系統的字體、32 點、英文的介面）：對話框的大小與修改前相同（系統的字體 725 × 587、32 點 1920 × 1016；英文 909 × 587），清單變矮（系統的字體約少 60 像素）讓出兩列錄製框；「重設」在第三列的右邊，與「取代」「全部重設」靠右對齊（圖 1）
- 新的測試（`test_SettingsDialog`）：三個錄製框依序顯示、沒有按鍵的框不能清除；錄在空的框接在後面；錄在有按鍵的框只取代那一組；錄這個動作已有的按鍵不改；清除一組；重設回到全部的預設；衝突與重設時「取代」只拿走那一組；等「取代」時錄另一組；匯出匯入多組；數字鍵盤的按鍵錄成不帶「數字鍵盤」的；只按修飾鍵時空的框不加按鍵。`test_KeyboardShortcutManager` 的 `overlaps_equalOrTheBeginning_only`
- 改了的既有測試（`test_SettingsDialog`）：`shortcuts_tab_fromTheTopDown` 的 Tab 順序多了錄製框（沒有按鍵的框的「清除」停用，Tab 跳過）；`shortcuts_searchHidesTheSelected_noneSelected` 檢查三個錄製框；錄製框與「清除」的物件名稱改為 `shortcutEdit1`～`3`、`shortcutClear1`～`3`，`shortcuts_clearAndReset_removeAndRestore`、`shortcuts_onlyAModifierPressed_keepsTheShortcut`、`shortcuts_focusLeftAfterAModifier_keepsTheShortcut`、`shortcuts_chordImported_keptWhenItsFieldIsLeft`、`notes_overlayKeyChangedOnItsTab_sayTheNewKey` 用第一個，檢查的內容不變
- 下一步：project_plan 的 `ShortcutsPage` 草圖跟著實作更新；滑鼠的部分（工作項目 5 之前）；工作項目 5
- project_plan v3.39（快速鍵頁簽的草圖照實作）、v3.40（滑鼠的設定、點擊翻頁的版型與左右滾動；settings.json 的名稱，實作時的決定 19、20）
- 工作項目 5 完成：`Settings` 的滑鼠項目（`core/MouseInput.h` 的 `MouseInput`、`ClickLayout`）：點擊翻頁的版型、左右滾動、預覽與閱讀模式各五個位置的動作。實作時的決定 19～21。`KnownKey` 的檢查改為 `std::function`，滑鼠的十項以同一張表產生
- 新的測試：`test_Settings`：預設（寫出的名稱同 project_plan）；存讀；四種版型與 1.0 的開關；1.0 的檔案與 1.0.x 改過開關的檔案；其他模式的動作、不認得的名稱、右鍵的 `"none"`、其他位置的 `"context_menu"` 用預設並說明；設定其他模式的動作時存成預設。`test_KeyboardShortcutManager` 的 `hasAction_theActionsOfTheContext_withOrWithoutAKey`
- 下一步：工作項目 6（滑鼠的動作）。project_plan 的目錄結構加上 `core/MouseInput.h`（工作項目 11）
- 工作項目 6 完成：雙擊、中鍵、右鍵、側鍵照設定執行動作（實作時的決定 22～24）；右鍵指定動作時 Shift+右鍵開啟右鍵選單
- 新的測試：`test_PreviewPanel`、`test_ReadingPanel`：中鍵按下時要求它的動作（快速的第二下也是）；右鍵指定動作時放開時要求、不開選單，Shift+右鍵與選單鍵開選單；沒有指定時只開選單。`test_MainWindow`：中鍵預設切換全螢幕（只在頁面上）；預覽、閱讀模式各位置照設定執行，「無」與不能用的動作不做事；側鍵快速按兩下執行兩次（縮圖模式的返回也是）
- 改了的既有測試：`test_PreviewPanel` 的 `click_turningOff_doesNotTurnAndDoubleClickAsksForFullScreen` 改名為 `click_turningOff_doesNotTurnAndDoubleClickAsksForItsAction`、`doubleClick_clickToTurn_turnsTwoPages`，`test_ReadingPanel` 的 `doubleClick_left_asksForFullScreen` 改名為 `doubleClick_left_asksForItsAction`：面板不再要求全螢幕，改為檢查要求雙擊的動作（`MouseActionRequested`），檢查的情況不變；主視窗中雙擊切換全螢幕的測試（`readingMode_doubleClick_togglesFullScreen`、`fullScreen_doubleClickWithoutClickToTurn_togglesIt`）不變
- 下一步：工作項目 7（點擊翻頁的版型與接縫）
- 工作項目 7 完成：點擊翻頁的四種版型；雙頁兩頁左右並排時以接縫為界（實作時的決定 25、26）
- 新的測試：`test_PreviewPanel`：四種版型各點左半、右半；兩頁寬度不同時，點接縫兩邊照它在哪一邊翻頁（兩種閱讀方向，接縫在正中間的左邊與右邊；「左半下一頁」）；旋轉 90 度、放大到接縫在畫面外時以正中間為界
- 改了的既有測試：`test_PreviewPanel` 的 `click_turningOff_doesNotTurnAndDoubleClickAsksForItsAction`、`test_MainWindow` 的 `fullScreen_doubleClickWithoutClickToTurn_togglesIt` 以 `SetClickLayout(ClickLayout::None)` 關閉點擊翻頁（原本是 `SetClickToTurn(false)`）；`test_PreviewPanel` 的 `doubleClick_clickToTurn_turnsTwoPages` 加上資料，三種翻頁的版型都檢查（原本的情況是第一列）；`test_MainWindow` 的 `previewSettings_areAppliedToThePageAndAtOnce` 改為檢查版型：1.0 的開關關閉時是「不翻頁」，設定的「左半下一頁」套用到預覽面板（原本檢查開關）
- 下一步：工作項目 8（左右滾動）
- 工作項目 8 完成：預覽模式的左右滾動，往右下一頁、往左上一頁，頁面比視窗寬時先左右捲動；可以設成「無」（實作時的決定 27、28）。左右的正負號以本機的 Qt 文件確認（`QWheelEvent::inverted()` 的說明：往左是正值），Alt+滾輪以 Qt 6.12.1 的原始碼確認
- 新的測試：`test_PreviewPanel`：往右下一頁、往左上一頁（兩種閱讀方向、滾輪設成縮放、按住 Ctrl）；頁面比視窗寬時先捲動到邊再翻頁；觸控板一次滑動只翻一頁；往下斜著滑不翻頁、往右斜著滑照左右；設成「無」時只看上下的量
- 改了的既有測試：`test_MainWindow` 的 `previewSettings_areAppliedToThePageAndAtOnce` 加上左右滾動的設定套用到預覽面板
- 下一步：工作項目 9（設定對話框的「滑鼠」頁簽）
- 工作項目 9 完成：設定對話框的「滑鼠」頁簽（圖 2），預覽模式頁簽的「滑鼠」組移過去；動作的清單照快速鍵頁簽（`ShortcutsPage::ListedActions()` 改為公開）。實作時的決定 29～33
- 截圖與量測（設計重點 6.4；`build/scratch/m26-item9`，與 `m26-before` 比較）：系統的字體時對話框 725 × 587 → 788 × 587（多「滑鼠」頁簽，寬 63 像素，高不變），英文 909 × 587 → 972 × 587；32 點時中英文都是螢幕的寬（1920 × 1016），與修改前相同。每一頁最少的寬度：滑鼠頁 368、378（系統的字體，中文、英文），1142、1181（32 點）；其他頁最多 389、510，1185、1623。滑鼠頁的高度在系統的字體時不比其他頁高；32 點時照舊捲動
- 新的測試（`test_SettingsDialog`）：`mouse_tab_afterTheShortcutsWithTheModesSideBySide`（兩欄、各列的順序與字、閱讀模式沒有的半邊空著、預覽模式頁簽沒有滑鼠組）、`mouse_actionLists_noneThenTheModesThenTheGlobalActions`（與快速鍵頁簽的清單比對文字與動作）、`mouse_changes_areWrittenAndSignalled`、`mouse_clicksTurnPages_doubleClickGreyedOutWithItsNote`
- 改了的既有測試（`test_SettingsDialog`）：
  - `construct_withShortcuts_hasTheShortcutsTabBeforeAdvanced`、`construct_tabs_areGeneralThumbnailsFileOperationsAndAdvanced`：多了「滑鼠」頁簽，「記憶體」頁簽的字母改為 Y（實作時的決定 29）；其他用到記憶體頁簽的測試改用新的名稱
  - `groups_eachTab_theSettingsOfTable1InOrder`：預覽模式頁簽沒有「滑鼠」組；`dependents_eachTab_indentedUnderWhatTheyBelongTo` 拿掉點擊翻頁的勾選框那一行（勾選框與清單對齊的檢查照舊由雙頁的勾選框）；`checkBoxes_eachTab_inARowWithALabel` 的勾選框少一個（至少 15，Windows 16）
  - `preview_changes_areWrittenAndSignalled`：滾輪與點擊移到滑鼠的測試，訊號 13 次改為 11 次
  - `tabs_eachSettingIsOnTheTabOfWhatItIsFor`、`controls_showTheSettings`、`changes_eachSetting_loggedInTheWordsOfTheSettingsFile`、`restoreAll_confirmed_everyTabAndTheShortcutsAtTheirDefaults`、`restoreDefaults_eachTab_resetsOnlyItsSettings`：加上滑鼠的設定；預覽模式的「還原預設值」不再還原滾輪與點擊
- 下一步：工作項目 10（工具列的提示加上快速鍵）
- 工作項目 10 完成：工具列按鈕的提示有第一組按鍵（`MainWindow::UpdateToolBarTips()`），改了快速鍵、切換模式時更新；網址列的星號用同一個寫法。實作時的決定 34
- 新的測試（`test_MainWindow`）：`toolBar_tooltips_theNamesWithTheirFirstKeys`（各按鈕；下拉的按鈕只有名稱）、`toolBar_tooltips_shortcutChanged_sayTheNewFirstKey`（兩組時是第一組、沒有按鍵時只有名稱、全部還原時跟著變）、`toolBar_zoomTooltips_followTheMode`（縮圖、預覽、閱讀模式各自的按鍵與名稱）
- 改了的既有測試（`test_MainWindow`）：`translation_showsChineseMenus`：返回、前進、放大、全螢幕的提示加上按鍵（全形括號），放大在縮圖模式是「放大縮圖」；另外檢查顯示方式的按鈕只有名稱、星號的提示是全形括號
- 下一步：工作項目 11（文件）
- 工作項目 11 完成：
  - project_plan：快速鍵管理系統、滑鼠操作、設定對話框、settings.json 在 v3.37～v3.40 已更新；v3.41 依實作補上工具列的提示的例子（「返回（Alt+左鍵）」）、「滑鼠」頁簽的字母、目錄樹（`core/MouseInput.h`、`tests/core/ShortcutKeys.h`、設定對話框的頁簽）
  - 使用手冊（英文、正體中文）：新的一節「滑鼠」（預設與「設定 → 滑鼠」能改的）；預覽模式的翻頁、全螢幕、縮放與閱讀模式的頁面寬度補上新的預設（左右滾動、Alt+Enter、中鍵、Esc、單獨的 +、-）；快速鍵一個動作最多三組、工具列的提示有按鍵；設定加上「滑鼠」頁簽。英文的「左右滾動」照設定頁的 Horizontal scrolling
  - README（英文、正體中文）：功能加上可以自訂的滑鼠按鍵
  - 翻譯：各工作項目已補上（`test_Translations` 通過）
- 下一步：工作項目 12（發布流程）
- 工作項目 12 完成：發布流程的 `actions/download-artifact` 更新到 8（兩處，同 PR #1）；「Draft release」在 `test-release-*` 的 tag 也執行，版本照 `CMakeLists.txt`，說明與 `SHA256SUMS.txt` 存成 artifact。實作時的決定 35。YAML 以 WSL 的 Python 讀過（工作與步驟的條件）；試跑在工作項目 13 做出 1.1.0 時（`CHANGELOG.md` 要先有 1.1.0 的段落），同時確認 8 的 `merge-multiple`
- 下一步：工作項目 13（`CHANGELOG.md` 的 1.1.0 與交付前的檢查）
- `CHANGELOG.md` 的 1.1.0（英文、正體中文）：包括 1.0 改過按鍵的動作不加上新的預設（設計重點 2.7）、回到 1.0.x 時多組按鍵的動作用預設（1.4、1.5）、側鍵連按（實作時的決定 23）、Windows 的 Alt+滾輪（28）、頁簽的字母（29）。發布流程取出說明的 awk 在本機試過（53 行）
- 程式碼審查（`/code-review`）2 項：
  - (1) 預覽、閱讀模式中拖曳書籤時按 Esc，會離開全螢幕或模式而不是取消拖曳（Esc 改為快速鍵之後）：不成立。書籤列拖曳時接受全部的 ShortcutOverride（`BookmarkBar::OnDragEvent()`），Esc 照舊只取消拖曳。加上測試 `bookmarksBar_escWhileDraggingInThePreviewMode_cancelsTheDragOnly`：暫時拿掉那段處理時失敗，確認測得到
  - (2) 等「取代」時按「清除」，清掉的是那一框原本的按鍵，不是畫面上等待的按鍵：不修改，同實作時的決定 18（同 1.0：放棄等待的那組，清除那一框原本的按鍵）
- clang-check：250 個檔案沒有問題
- 驗收的測試資料：`build\scratch\m26-acceptance\pairs`（第 12 項：6 頁，002 與 003、004 與 005 寬度不同，頁上有大的頁碼）

### 2026-12-07

- 交付前的檢查（3857666）：Windows 110 個測試通過；WSL 的 Linux（Debug、Release）0 個警告、109 個測試通過；發布流程的試跑（tag `test-release-m26-1`，https://github.com/terry0174/tsuzuku/actions/runs/47667861569 ）做出 windows、linux 與 draft-release（說明 53 行、`SHA256SUMS.txt` 有 5 個檔案），沒有建立草稿，tag 已刪除
- CI（https://github.com/terry0174/tsuzuku/actions/runs/47667837216 ）：macOS 的 `test_SettingsDialog` 失敗，其他通過。`mouse_tab_afterTheShortcutsWithTheModesSideBySide` 中閱讀模式的清單比預覽模式的窄 1 像素（309、310）。原因：滑鼠頁簽一列的兩半各占一半，扣掉間距是奇數時，`QHBoxLayout` 把多的 1 像素給第一個；Windows、Linux 的寬度剛好是偶數
- 修正：兩半一樣寬，多的 1 像素留在列尾（`SettingsDialog.cpp` 的 `HalvesLayout`）。新的測試 `mouse_tab_oddOrEvenWidth_listsAsWide`：對話框加寬 1 像素再比一次，在 Windows 也重現（修正前失敗）
- 修正之後的檢查（`f43970e`）：Windows 110 個測試通過，建置沒有警告，格式與 clang-check（250 個檔案）通過；WSL 的 Linux（Debug、Release）0 個警告、109 個測試通過；CI（https://github.com/terry0174/tsuzuku/actions/runs/47673366554 ）全部通過；發布流程的試跑（`test-release-m26-2`，https://github.com/terry0174/tsuzuku/actions/runs/47673373663 ）同上一次，tag 已刪除；本機的 `build\dev-release` 也建置了這次的程式
- 停在：交付驗收（驗收說明）
- 負責人驗收的回饋：第 2 項（M26-01）、第 13 項（M26-02、M26-03）；另外提出 M26-04、M26-05，以及預覽模式的「下一頁」與「向下捲動一頁」有什麼差別（已回答：「向下捲動一頁」在頁面比視窗大時先捲動一個畫面，到底才翻頁；頁面整個在視窗中時與「下一頁」相同）
- 觸控板的記錄工具（M26-02）：`build\scratch\m26-wheel\wheel_record.cmd`。記下每個滾動事件（時間、上下與左右的量）與精確式觸控板每次回報的手指數（raw input），並以目前的規則（頁面沒有放大時）算出翻頁的次數，視窗中即時顯示；記錄寫在同一個資料夾的 `wheel-<日期>-<時間>.csv`。以 offscreen 自我測試確認規則的模擬（`wheel_record.cmd selftest`）
- 停在：等負責人決定 M26-01、M26-03～05，以及以記錄工具取得觸控板的事件（M26-02）
- 負責人（2026-12-07）：M26-01 選 A1；M26-04 選 C1（另開節點）；M26-05 同意；「向下捲動一頁」「向上捲動一頁」改名（M26-06，名稱與 ↓、↑ 的重複，再請負責人選）；驗收清單第 10 項沒有側鍵的滑鼠，跳過；第 1、3～9、11、12、14、15 項通過；觸控板（M26-03）要先討論是否要求太多功能
- 觸控板的記錄（負責人執行，`wheel-20261207-125713.csv`：左右各 20 次、上下 11 次）：觸控板每次回報的手指數分出 51 次滑動，以目前的規則重播與幾種改法的模擬見 M26-02。左右滑每次手指接觸約 0.1 秒、放開後慣性 0.4～0.75 秒，約每 0.8 秒滑一次；同一次滑動中事件的間隔最多 47 毫秒。分析的小程式在暫存資料夾，記錄留在 `build\scratch\m26-wheel`
- 停在：等負責人決定觸控板的做法（M26-02、M26-03）與 M26-06 的名稱；M26-01、M26-05 照決定修正
- 負責人（2026-12-07）：觸控板照建議（M26-02 的方案一，加上 M26-03 的建議）；M26-06 問兩組名稱有什麼差別（不是選擇，見下面的更正）
- M26-01 修正：兩個 Enter 鍵是同一個鍵（實作時的決定 36）。`test_KeyboardShortcutManager`、`test_ShortcutFile`、`test_SettingsDialog` 全部，`test_MainWindow`、`test_ThumbnailPanel` 相關的測試通過
- M26-01 的檢查（e58341f）：Windows 110 個測試通過，格式通過
- M26-05 修正：點擊翻頁依閱讀方向（實作時的決定 37）。截圖與量測（`build/scratch/m2605`，修改前後）：對話框與滑鼠頁的大小不變（系統的字體 788 × 587、英文 972 × 587，32 點 1920 × 1016；滑鼠頁最少的寬度 368、378、1142、1181，由其他的清單決定）；英文 32 點時點擊的清單完整顯示
- M26-05 的檢查（5b536da）：Windows 110 個測試通過，格式通過。第一次全部的測試中 `test_MainWindow` 的 `previewMode_goToPage_clickOnThePage_onlyCancels` 失敗（點右半要翻到下一頁），改為點左半（驗收紀錄 M26-05）
- M26-02、M26-03 修正：觸控板的規則（實作時的決定 38）。新的測試在修正前都失敗；以實際的程式重播記錄的 51 次滑動（2001 個事件；暫時的測試，沒有 commit）：修正前 27 次剛好翻一頁、17 次沒翻、7 次多翻或往回翻（與模擬相同），修正後 48 次剛好翻一頁、3 次沒翻（都是上一次的慣性還沒停就滑）、沒有多翻。觸控板的記錄工具（`build\scratch\m26-wheel`）視窗中的翻頁次數改用新的規則
- M26-02、M26-03 的檢查（f2654cf）：Windows 110 個測試通過，格式通過
- M26-06 修正：Space 的動作改名為「向下捲動一個畫面」「向上捲動一個畫面」（實作時的決定 39）。截圖（`build/scratch/m2606`，系統的字體、32 點）：快速鍵頁簽的清單與下面的標籤完整顯示，對話框與頁的大小不變
- 交付前的檢查（`f9e2048`）：Windows 110 個測試通過，clang-check（250 個檔案）通過；WSL 的 Linux（Debug、Release）0 個警告、109 個測試通過；CI（https://github.com/terry0174/tsuzuku/actions/runs/47768892011 ）全部通過；發布流程的試跑（tag `test-release-m26-3`，https://github.com/terry0174/tsuzuku/actions/runs/47768453885 ）做出 windows、linux 與 draft-release，tag 已刪除；本機的 `build\dev-release` 也建置了這次的程式
- 停在：第二次交付驗收（驗收說明的「第二次交付」，驗收清單第 16～23 項）
- 更正：M26-06 負責人的回覆是問兩組名稱的差別，被當成選了前者，負責人決定之前就改名並交付（上面的「M26-06 修正」）。向負責人說明：分成一小段與一個畫面兩種捲動是常見的做法，與一般的捲軸相同（方向鍵一小步、PageDown 一個畫面）；預覽模式中 Space 捲到底就翻頁、↓ 不翻頁，頁面只比視窗寬時 Space 往閱讀方向捲動、↓ 不動；閱讀模式中只有距離不同。建議不合併，名稱照交付的
- 負責人（2026-12-07）：維持交付的名稱，兩種捲動不合併
- 停在：第二次交付驗收（驗收清單第 16～23 項；第 23 項照交付的名稱）
- 負責人第二次驗收的回饋：快速鍵頁簽的項目依類別排在一起（M26-07）；左右滑動也依閱讀方向（M26-08）；第 21 項，翻頁的停頓感比之前重（M26-09）。另外提出方向鍵翻頁依閱讀方向的做法（M26-10）
- M26-09 的分析：以第一次驗收的記錄（51 次滑動）重播兩次交付的規則與幾種改法（暫存資料夾的小程式）：見驗收紀錄 M26-09。以滑動的量分辨新的一次滑動（新的滑動的第一個事件 330～400，慣性的結尾 40 以下）也試過：同一次滑動中量也會突然變大，最好的參數仍有 2 次多翻一頁，不建議
- 負責人（2026-12-07）：M26-07、M26-08 照建議；M26-09 是連續滑時有的滑動沒翻、要停一下再滑才翻。之後改為左右滑動不翻頁，回到 1.0（M26-08；M26-09 隨之不做 raw input）。M26-10 的做法決定（見驗收紀錄），放到 M26-04 的節點
- 停在：M26-07、M26-08 的修正
- M26-07 修正：預覽模式只移動「向下（上）捲動一個畫面」；閱讀模式的翻頁、資料夾移到捲動之前，「切換內插演算法」移到縮放之後。類別之內的順序不變。project_plan 的文件版本補為 3.43（M26-01 加上 v3.43 的說明時漏改）
- M26-08 修正：預覽模式的滾輪只看上下的量，同 1.0（實作時的決定 40）；滑鼠頁簽拿掉「左右滾動」，翻譯少兩項。截圖與量測（`build/scratch/m2608`，系統的字體、32 點、英文）：對話框的大小不變（系統的字體 788×587，英文 972×587，32 點是螢幕的大小）；滑鼠頁需要的高度少一列（系統的字體 337 → 290 像素；32 點 947 → 810，照舊要捲動），英文的滑鼠頁最小寬度 378 → 356（最長的標籤是「Horizontal scrolling:」），對話框的寬度由其他頁決定
- 觸控板的記錄工具（`build\scratch\m26-wheel`）改為這次的規則：只看上下的量，說明改為上下各滑 10 次；自我測試改以上下滑動測，加上左右的滑動不翻頁
- 交付前的檢查（`175116a`）：Windows 110 個測試通過，clang-check（250 個檔案）通過；WSL 的 Linux（Debug、Release）0 個警告、109 個測試通過；CI（https://github.com/terry0174/tsuzuku/actions/runs/47835140506 ）全部通過；發布流程的試跑（tag `test-release-m26-4`，https://github.com/terry0174/tsuzuku/actions/runs/47835155074 ）做出 windows、linux 與 draft-release（說明 55 行、`SHA256SUMS.txt` 有 5 個檔案），沒有建立草稿，tag 已刪除；本機的 `build\dev-release` 也建置了這次的程式
- 停在：第三次交付驗收（驗收說明的「第三次交付」，驗收清單第 24～28 項與第 16～20、22、23 項）
- 負責人（2026-12-07）：驗收通過（第 16～20、22～28 項）；實作時的決定 40 與驗收紀錄 M26-10 的 (4)（名稱照「向左翻頁」「向右翻頁」）照記錄

## 驗收紀錄

| 編號 | 類型 | 程度 | 說明 | 處理 | 狀態 |
|------|------|------|------|------|------|
| M26-01 | 需求變更 | 一般 | 驗收清單第 2 項：主鍵盤的 Alt+Enter 切換全螢幕，數字鍵盤的 Alt+Enter 沒有反應；快速鍵頁簽中是「Alt+Return」，自己加上數字鍵盤的（顯示為「Alt+Enter」）才有效。負責人問兩個分開是否正常。Qt 中主鍵盤的 Enter 是 Return、數字鍵盤的是 Enter，兩個不同的鍵（數字鍵盤的 +、-、數字比對時會當成主鍵盤的，Enter 例外）；實作時的決定 9 預設只放主鍵盤的 | 負責人選 A1（2026-12-07）：快速鍵中兩個 Enter 當成同一個鍵：設一個，兩個 Enter 都有效，錄製時不分。按鍵一律記成 `Return`，動作另外加上數字鍵盤的（實作時的決定 36）；縮圖模式的「開啟」的預設只有 `Return`；在文字框打字時，檔案操作的按鍵也把兩個 Enter 當成一個。實作時的決定 8、9、13 與表 1 加註。project_plan v3.43；`CHANGELOG.md` 的 1.1.0。測試：`test_KeyboardShortcutManager` 5 個、`test_MainWindow` 2 個、`test_SettingsDialog` 1 個（修正前都失敗，以 stub 編譯）；`test_ThumbnailPanel` 的 `enterKeyOfKeypad_takenOffOpening_doesNothing`（只取消數字鍵盤的 Enter，新的規則下做不到）改為 `enterKeys_openingOnCtrlReturn_openOnlyWithCtrl`（修正前失敗）；各種按鍵的來回（`tests/core/ShortcutKeys.h`）中的 `Num+Enter` 現在與 `Return` 是同一個鍵，改為 `Num+9` | 已修正 |
| M26-02 | 錯誤 | 一般 | 驗收清單第 13 項：觸控板左右滑動，約五次有一次不翻頁。記錄（負責人，左右各 20 次、上下 11 次）以目前的規則重播：51 次滑動 27 次剛好翻一頁、17 次沒翻、7 次多翻或往回翻。原因：(1) 快速滑動放開後，系統繼續送 0.4～0.75 秒的慣性捲動，慣性結束到下一次滑動常不到 0.25 秒，被當成同一次；(2) 手指離開的那一刻有一個反方向的事件，規則以為方向變了，往回翻再往前；(3) 觸控板偶爾送出剛好是 120 倍數的量，被當成滾輪的一格，多翻一頁。上下滑較慢、慣性短，11 次都正確 | 以同一份資料模擬：方案一，停頓改為 0.1 秒、翻頁後同一次滑動不再翻頁、觸控板的量不當成滾輪的一格：48 次正確、3 次沒翻（都是上一次的慣性還沒停就滑）、沒有多翻；方案二，Windows 的精確式觸控板以觸控板回報的手指分辨每一次滑動：51 次都正確，要加 Windows 專用的程式。負責人選方案一（2026-12-07），與 M26-03 一起：實作時的決定 38。project_plan v3.43（滑鼠操作的滾輪）；使用手冊；`CHANGELOG.md` 的 1.1.0。新的測試（修正前都失敗）：`test_PreviewPanel` 的 `wheel_touchpadSwipesATenthOfASecondApart_turnAPageEach`、`wheel_touchpadLiftedTheOtherWay_turnsNoMore`、`wheel_touchpadWholeStepsInASwipe_areNotTheWheels`，與 `wheel_touchpadSwipesRecorded_turnAPageEach`（記錄中第 6～9 次滑動的 153 個事件，修正前翻 3、2、0、0 頁） | 已修正 |
| M26-03 | 需求變更 | — | 驗收清單第 13 項：放大後以觸控板上下滑動，捲到底時同一次滑動就翻頁。這是 M23 起的規則（一次滑動翻一頁，捲到底的那次也算）；驗收清單的「上下捲動時不翻頁」指斜著滑時不因左右的量誤翻頁（設計重點 5.3），寫得不清楚 | 建議：觸控板的一次滑動捲到底（左右捲動時到邊）時停住，再滑一次才翻頁；滑鼠滾輪照舊。負責人照建議（2026-12-07）：實作時的決定 38。測試：`test_PreviewPanel` 的 `wheel_touchpadSwipeOverATallPage_scrollsOnButTurnsOnce`（同一次滑動捲到底後翻頁，M23 的規則）因需求改變改為 `wheel_touchpadSwipeOverATallPage_stopsAtItsEndAndTheNextTurns`；新的 `wheel_touchpadSwipeAcrossAWidePage_stopsAtItsEdge`（兩個修正前都失敗） | 已修正 |
| M26-04 | 需求變更 | — | 三個模式中功能相同的動作合併為共用的一個（例如上一個、下一個資料夾、放大、縮小、動畫播放），按鍵只設一次 | 負責人選 C1（2026-12-07）：M26 不做，另開節點，規劃時先討論合併的規則與畫面；M26 通過時加進 roadmap 的待處理清單 | 延後 |
| M26-05 | 需求變更 | — | 點擊翻頁的「右半下一頁、左半上一頁」「左半下一頁、右半上一頁」合併為「依閱讀方向」 | 負責人同意（2026-12-07）：三種，依閱讀方向（由右至左時點左半下一頁、右半上一頁，由左至右時相反）、整個畫面下一頁、不翻頁。改變 M7-02 中點擊的部分；預設的閱讀方向由右至左，預設變成點左半下一頁（與 1.0 相反，寫進 `CHANGELOG.md`）；鍵盤的 ←、→ 與左右滾動照舊固定；雙頁照舊以接縫為界。實作時的決定 37；範圍、設計重點 4.1、圖 2、表 2 與實作時的決定 30 加註。project_plan v3.43（翻頁的方向、滑鼠操作、settings.json）；使用手冊；`CHANGELOG.md` 的 1.1.0。測試：因需求改變而改的既有測試，`test_PreviewPanel` 的 `click_halves_rightIsTheNextPage`（改為 `click_halves_theNextPageAsTheReadingGoes`）、`click_eachLayout_turnsAsItSays`、`click_twoPagesOfDifferentWidths_theSpineIsTheBorder`、`click_twoPagesTurnedOrSpineOutOfView_theMiddleIsTheBorder`、`doubleClick_clickToTurn_turnsTwoPages`、`brokenPage_pagesStillTurn`（點在錯誤畫面的右半，由右至左是上一頁），`test_Settings` 的預設與各版型的讀寫，`test_SettingsDialog` 的滑鼠頁簽兩個，`test_MainWindow` 的 `previewMode_goToPage_clickOnThePage_onlyCancels`（點下一頁的那一半，由右至左是左半）；`test_MainWindow` 的 `previewSettings_areAppliedToThePageAndAtOnce` 只換版型的值。修正前（以 stub 編譯）新的規則的測試失敗：`test_Settings` 2 個、`test_PreviewPanel` 6 個資料列、`test_SettingsDialog` 1 個 | 已修正 |
| M26-06 | 調整 | 輕微 | 負責人提出：預覽、閱讀模式的「向下捲動一頁」「向上捲動一頁」改名為「向下捲動」「向上捲動」（「一頁」其實是一個畫面）。但「向下捲動」「向上捲動」已是 ↓、↑ 的動作（捲動一小段）的名稱 | 待負責人選：Space 的改為「向下捲動一個畫面」「向上捲動一個畫面」，或 Space 的改為「向下捲動」「向上捲動」、↓ ↑ 的改為「向下捲動一點」「向上捲動一點」。負責人問兩組名稱的差別，被當成選了前者而先改名（工作紀錄 2026-12-07 的更正）；說明兩種捲動的差別與是否合併之後，負責人決定維持（2026-12-07）：Space 的「向下捲動一個畫面」「向上捲動一個畫面」與 ↓、↑ 的「向下捲動」「向上捲動」，兩種捲動不合併；英文照舊（實作時的決定 39）。表 1 加註；project_plan v3.43（讀設定時的衝突的例子）；`CHANGELOG.md` 的 1.1.0（正體中文）。測試：`test_SettingsDialog` 的 `shortcuts_namesInChinese_aScreenAndALittleApart`（修正前失敗） | 已修正 |
| M26-07 | 調整 | 輕微 | 負責人提出：快速鍵頁簽的項目，類似的應該排在一起，例如「下一頁」「上一頁」與「第一頁」「最後一頁」，「向下捲動」「向上捲動」與「向下捲動一個畫面」「向上捲動一個畫面」。預覽模式的順序是 M7 定的：「向下（上）捲動一個畫面」當成翻頁的一種，排在「下一頁」「上一頁」之後，「向下捲動」「向上捲動」在資料夾之後 | 建議：預覽、閱讀模式依同樣的類別次序：翻頁 → 資料夾 → 捲動 → 縮放 → 雙頁 → 其他 → 動畫。預覽模式只移動「向下（上）捲動一個畫面」到「向上捲動」之後；閱讀模式的翻頁、資料夾移到捲動之前，「切換內插演算法」移到縮放之後；全域（照選單的順序）、縮圖模式（已分組）不變。只改順序，不加小標題；滑鼠頁簽的下拉選單照快速鍵頁簽的順序，跟著改。負責人照建議（2026-12-07）。project_plan v3.43（8 的設定介面）；`CHANGELOG.md` 的 1.1.0。測試：`test_SettingsDialog` 的 `shortcuts_list_hasTheActionsThatWorkNow`、`shortcuts_readingMode_listedWithItsKeys` 改為新的順序（修正前失敗）；滑鼠頁簽的下拉選單以快速鍵頁簽比對（`mouse_actionLists_noneThenTheModesThenTheGlobalActions`），不必改 | 已修正 |
| M26-08 | 需求變更 | — | 負責人提出：左右滑動也依閱讀方向（由右至左時，下一頁是手指由左往右滑）；不依閱讀方向的只有鍵盤與頁面滑桿。現在左右滾動固定往右捲是下一頁（設計重點 5.1）；由右至左、頁面比視窗寬時，往閱讀方向（往左）捲過整頁，到邊反而翻到上一頁 | 建議依閱讀方向：往閱讀方向捲是下一頁，同點擊（M26-05）。負責人同意；討論 M26-09 之後改為（2026-12-07）：滾輪左右傾斜、觸控板左右滑動不翻頁，回到 1.0（預覽模式只看上下的量，左右的量不翻頁也不捲動）；滑鼠頁簽的「左右滾動」與 settings.json 的 `mouse.preview_horizontal_wheel` 拿掉。上下照第二次交付的規則（M26-02、M26-03，實作時的決定 38）。實作時的決定 40；範圍、設計重點 5、圖 2、表 2、工作項目 8、驗收清單第 22 項與實作時的決定 19、27、28 加註。project_plan v3.43（翻頁的方向、預覽模式的功能、滑鼠操作、settings.json、設定介面）；使用手冊；`CHANGELOG.md` 的 1.1.0。測試：因需求改變而拿掉的，`test_PreviewPanel` 的 `wheel_acrossRightAndLeft_turnToTheNextAndThePreviousPage`、`wheel_acrossAWidePage_scrollsThenTurns`、`wheel_touchpadSwipeAcross_turnsOnePage`、`wheel_swipedAcrossAndALittleUp_turnsAsAcross`；改為上下滑動的，`wheel_touchpadSwipesATenthOfASecondApart_turnAPageEach`、`wheel_touchpadLiftedTheOtherWay_turnsNoMore`、`wheel_touchpadWholeStepsInASwipe_areNotTheWheels`、`wheel_touchpadSwipesRecorded_turnAPageEach`（記錄的左右滑動當成往下）、`wheel_touchpadSwipeAcrossAWidePage_stopsAtItsEdge`（改為頁面只比視窗寬時往下滑，`wheel_touchpadSwipeAlongAWidePage_stopsAtItsEdgeAndTheNextTurns`）；`wheel_acrossTurnedOff_onlyDownAndUpCount` 改為 `wheel_across_neitherTurnsNorScrolls`。`test_Settings`、`test_SettingsDialog`、`test_MainWindow` 拿掉這個設定，`test_Settings` 的 `setMouseAction_actionOfAnotherMode_setsTheDefault` 的項目數 14 改為 13。修正前失敗：`wheel_across_neitherTurnsNorScrolls`、`test_Settings` 的 `mouse_defaults_asThePlanHasThem`、`test_SettingsDialog` 的 `mouse_tab_afterTheShortcutsWithTheModesSideBySide`、`mouse_tab_oddOrEvenWidth_listsAsWide` | 已修正 |
| M26-09 | 錯誤 | 一般 | 驗收清單第 21 項：翻頁的停頓感比第一次交付重。負責人確認是連續滑時有的滑動沒翻，要停一下再滑才翻。以第一次驗收的記錄重播：第二次交付的規則 51 次中 48 次剛好翻一頁（第一次交付 27 次），手指碰到觸控板到翻頁的中位數 47 毫秒（第一次交付 78）；沒翻的 3 次都是下一次滑動在上一次的慣性還沒停（或停了不到 0.1 秒）時開始，事件沒有中斷，被當成同一次。左右滑得快、慣性長（0.4～0.75 秒），滑得越快越常發生 | 建議以觸控板回報的手指分辨每一次滑動（M26-02 的方案二：Windows 的精確式觸控板，raw input；記錄的 51 次全部正確）。負責人決定左右滑動不翻頁（M26-08，2026-12-07），不做。上下滑動較慢、慣性短，記錄的 11 次在兩次交付的規則下都正確 | 已修正（隨 M26-08） |
| M26-10 | 需求變更 | — | 負責人提出：方向鍵翻頁可以依閱讀方向。M7-02 把 → 固定為下一頁，是因為「上一頁」依閱讀方向會變成下一頁，名稱不對；改以方向命名就沒有這個問題 | 負責人決定（2026-12-07）：(1) 新的動作「向左翻頁」「向右翻頁」（←、→）；「下一頁」「上一頁」保留給 PageDown、PageUp、選單（前往、右鍵選單）與滑鼠的動作，不受設定影響，Home、End 不變。選單的「下一頁」因此顯示 PgDown；閱讀模式的「下一頁」沒有預設按鍵（PageDown 是捲動一個畫面）(2) 資料夾改為 Ctrl+↓ 下一個、Ctrl+↑ 上一個，三個模式都是；預設拿掉 Ctrl+←、Ctrl+→（`CHANGELOG.md` 寫明）(3) 預覽模式頁簽的「閱讀方向」之下加「方向鍵翻頁」：向右是下一頁（預設，同 1.0）、向左是下一頁、依閱讀方向；預覽、閱讀模式都適用，只管鍵盤（點擊照舊依閱讀方向）(4) 名稱照「向左翻頁」「向右翻頁」（快速鍵頁簽在旁邊顯示 ←、→；負責人確認，2026-12-07）(5) M26 不做，與 M26-04 放在同一個節點：兩者都改快速鍵的清單與 settings.json 的動作名稱，設定只轉換一次；M26 通過時一起加進 roadmap 的待處理清單。1.0 改過「下一頁」等按鍵的設定要照舊有效 | 延後 |

## 結果

- 通過日期：2026-12-07（第三次交付之後；驗收時的回饋 M26-01～M26-10）
- 驗收清單：第 10 項跳過（沒有側鍵的滑鼠；自動測試有）；第 13、21 項未通過的部分由驗收時的修正處理（M26-02、M26-03、M26-08、M26-09），改以第 22、26、27 項驗收；其他通過
- 延後的項目：M26-04（三個模式中相同的動作合併）與 M26-10（方向鍵翻頁依設定）另開同一個節點；M26-R1（`test_MainWindow` 的游標測試送的不是自發的事件，工作項目 3）。都加進 roadmap 的待處理清單
- 負責人確認：實作時的決定 40 與驗收紀錄 M26-10 的 (4)（2026-12-07）；其他實作時的決定照現在的做法
- CI：`175116a`（47835140506）7 個工作全部通過；給驗收的 1.1.0 是發布流程 `175116a`（47835155074）做的，之後的 commit 只有文件；發布的檔案在 tag `v1.1.0` 時由發布流程重新建置
- Dependabot 的 PR #1：`actions/download-artifact` 8 隨這個節點合併到 main（工作項目 12）
