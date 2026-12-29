# appimage-runtime

Linux 的 AppImage 開頭的小程式（AppImage 的 runtime）的授權。它掛載 AppImage 其餘的部分再啟動 Tsuzuku，靜態連結了下表的函式庫，所以 AppImage 的第三方授權說明（`THIRD-PARTY-NOTICES.txt`）要列出它們（[M31.5](../../docs/milestones/M31.5-ui-platform-fixes.md)，現況 2.12）。runtime 本身不在 repo 中：`scripts/package-linux.sh` 下載並以 SHA-256 檢查，`appimagetool` 把它放在 AppImage 的開頭。

| 項目 | 內容 |
|------|------|
| 來源 | <https://github.com/AppImage/type2-runtime> |
| 版本 | release `20251108`（`scripts/package-linux.sh` 下載的版本） |
| 授權 | 見下表；這裡的檔案都是上游的授權檔，沒有修改（`.gitattributes` 讓它們保留上游的換行，與上游逐位元組相同） |
| 加入 | 2026-12-29，M31.5 |

## 內含的函式庫

依 runtime 那個 release 的建置腳本（`scripts/build-runtime.sh`、`scripts/common/install-dependencies.sh`、`scripts/chroot/build.sh`、`src/runtime/Makefile`）：在 Alpine Linux 3.21 中以 musl 靜態連結。版本是腳本固定的版本，或 release 當時 Alpine 3.21 的套件；zlib 與 squashfuse 的版本也見於 runtime 檔案中的字串。

| 檔案 | 函式庫 | 版本 | 授權 | 來源 |
|------|--------|------|------|------|
| `type2-runtime-LICENSE` | runtime 本身 | 20251108 | MIT | type2-runtime 的 `LICENSE` |
| `libfuse-LGPL2.txt` | libfuse（函式庫的部分） | 3.15.0 | LGPL-2.1-only | libfuse 的 tag `fuse-3.15.0` 的 `LGPL2.txt`（它的 `LICENSE` 說明 `lib/`、`include/` 以 LGPL 2.1 授權） |
| `squashfuse-LICENSE` | squashfuse | 0.5.2 | BSD-2-Clause | squashfuse 的 tag `0.5.2` 的 `LICENSE` |
| `zstd-LICENSE` | zstd | 1.5.6 | BSD-3-Clause | zstd 的 tag `v1.5.6` 的 `LICENSE`（Alpine 3.21 在 2024-03 到 2026-11 之間是 1.5.6） |
| `zlib-LICENSE` | zlib | 1.3.1 | Zlib | zlib 的 tag `v1.3.1` 的 `LICENSE` |
| `mimalloc-LICENSE` | mimalloc | 2.1.7 | MIT | mimalloc 的 tag `v2.1.7` 的 `LICENSE`（Alpine 3.21 的 `mimalloc2`） |
| `musl-COPYRIGHT` | musl（C 函式庫） | 1.2.5 | MIT | musl 1.2.5 的 release 檔（`musl-1.2.5.tar.gz`）中的 `COPYRIGHT` |

`third_party/notices-linux.json` 每一列指向其中一個檔案，`scripts/package-linux.sh` 經由 `tsuzuku-make-notices` 放進 AppImage 的授權說明。

## 更新（`scripts/package-linux.sh` 換了 runtime 的版本時）

1. 看新 release 的建置腳本（上面列的四個檔案），找出靜態連結的函式庫與它們的版本：腳本固定的直接看；Alpine 的套件看那個 Alpine 版本的分支（`gitlab.alpinelinux.org/alpine/aports` 的 `<版本>-stable` 中 `main/<套件>/APKBUILD` 的歷史）在 release 當時的版本；runtime 檔案中有版本字串的（`strings`），以它為準
2. 換成新版本的授權檔（上游 tag 的原檔），增減函式庫時一起改 `third_party/notices-linux.json` 與 `.gitattributes`
3. 更新本檔的版本、表格與日期
4. 建置並執行全部測試（`test_MakeNotices` 讀 `notices-linux.json`）；打包一次 AppImage，看 `usr/share/doc/tsuzuku/THIRD-PARTY-NOTICES.txt`
