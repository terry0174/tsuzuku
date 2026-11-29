# 授權的全文

打包時 `tsuzuku-make-notices`（[tools/make-notices](../../tools/make-notices)）產生第三方的授權說明（`THIRD-PARTY-NOTICES.txt`），從這裡取用授權的全文（M20）：

- `LGPL-3.0-only.txt`：Qt 本身的授權，GNU 的 [lgpl-3.0.txt](https://www.gnu.org/licenses/lgpl-3.0.txt)
- 其他：Qt 內含的第三方程式碼（Qt 的 SBOM 列出）用到的授權，檔名是 SPDX 的識別碼。取自 [SPDX License List](https://spdx.org/licenses/) 的資料（[spdx/license-list-data](https://github.com/spdx/license-list-data) 的 `text/`）
- `ICU-73.txt`：Qt 的 Linux 版附帶的 ICU 73 的授權（[unicode-org/icu](https://github.com/unicode-org/icu) 的 `release-73-2` 的 `icu4c/LICENSE`），AppImage 的授權說明用。Qt 換了 ICU 的主版本時，`scripts/package-linux.sh` 找不到對應的檔案就失敗，補上新版本的

vcpkg 的套件不需要這裡的全文：各套件的 `copyright` 檔已經包含授權。

程式本身的授權（GNU GPL 第 3 版，GNU 的 [gpl-3.0.txt](https://www.gnu.org/licenses/gpl-3.0.txt)）在 repo 根目錄的 [LICENSE](../../LICENSE)。

更新 Qt 之後，Qt 的第三方程式碼可能用到新的授權：`test_MakeNotices` 以這次建置的 Qt 與 vcpkg 產生一次，缺少全文時失敗，從 SPDX 的資料補上。檔案照原樣保存（`.gitattributes`），與來源逐位元組相同。
