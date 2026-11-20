# stb_image_resize2

預覽模式的雙三次與 Lanczos 縮放所使用的函式庫（[M11](../../docs/milestones/M11-interpolation.md)）。

| 項目 | 內容 |
|------|------|
| 來源 | <https://github.com/nothings/stb_image_resize>（2026 年 10 月從 <https://github.com/nothings/stb> 搬出的獨立 repo；vcpkg 的 stb 仍是舊版） |
| 版本 | 2.51（2026-11-17） |
| commit | `a4f303e34a92d1410d510cbe85a1781ce4b8c9fd` |
| 授權 | MIT 或 public domain 任選（`LICENSE`；標頭檔的結尾也有全文） |
| 加入 | 2026-11-20，M11（負責人同意） |

## 檔案

- `stb_image_resize2.h`：上游的標頭檔，沒有修改。`.gitattributes` 讓它保留上游的換行（CRLF），與上游逐位元組相同
- `LICENSE`：上游的授權檔，同樣沒有修改
- `CMakeLists.txt`：CMake 的介面目標 `stb_image_resize2`。標頭檔所在的資料夾是 system include 資料夾：與 vcpkg 的函式庫相同，第三方程式碼的警告不算在專案的警告中。版本從標頭檔的第一行讀出，列在「關於」與記錄檔的環境資訊

實作只在 `src/image/StbImageResize.cpp` 編譯一次（`STB_IMAGE_RESIZE_IMPLEMENTATION`），給 `src/image/Resampler` 使用。

## 更新

1. 看上游 repo 的 commit，以及標頭檔開頭的 REVISIONS，留意不相容的改變（例如 2.50 的結果與之前的版本不完全相同）與安全相關的修正。上游的 README 說明安全相關的錯誤在 GitHub Issues 公開討論
2. 下載該 commit 的 `stb_image_resize2.h` 與 `LICENSE`，確認與上游相同：`git hash-object --no-filters <檔案>` 要等於上游該 commit 中的 blob（`gh api repos/nothings/stb_image_resize/git/trees/<commit>`）
3. 更新本檔的版本、commit 與日期，以及 `docs/project_plan.md` 的「必要」函式庫表格
4. 建置並執行全部測試；以解碼檢查工具的 `--interpolation` 比較各演算法的結果與耗時（`docs/BUILD.md`）
