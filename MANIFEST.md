# MANIFEST — opros_dev

- 仓库角色：XG-040G-MD（Airoha EN7581）RouterOS 内核后端与平台补丁。
- Provenance：从 `opros_fwdfast` @ `f4effb48cfad41d19df95ddbe3e22346037aa5bc`
  拆分（2026-12-06）；完整历史保留在原仓。
- 设计：`wp12s11r6_split_design.md`（sha `cafb2db4…`）；重算见 `SPLIT.md`。
- 子模块 pin：`ponwrt` = `f6977f2947eb355b106470354feae3d14868fbdd`
  （`https://github.com/pbs05/ponwrt.git`）。

## 内容统计

| 目录 | 文件数 |
|---|---:|
| `modules/`（`en7581_fp/` 29 + `build_backend.sh`） | 30 |
| `reference/ipq9574/`（alder_eth 36 + dts 1） | 37 |
| `kernel/`（PATCHES 1 + config 3 + dts 7 + patches 15 + tools 1） | 27 |
| `upstream/ponwrt/` | 6 |
| `tests/wp12merge_gate/` | 33 |
| `docs/`（notes 52 + recovery 1） | 53 |
| 顶层（README/MANIFEST/SPLIT/.gitignore/SHA256SUMS） | 5 |
| **合计（tracked 内容 + SHA256SUMS，不含子模块工作树）** | **191** |

- 从单仓迁入的 tracked 内容：**180** 文件。
- 拆分支持新增：**10** 文件（三个仓 README/MANIFEST/SPLIT/.gitignore 的本仓部分、
  `modules/build_backend.sh`、`kernel/patches/0001-dryrun-reduced.log`、
  `kernel/patches/history/README.md`、reduced 主补丁与清单的两个副本、
  规范化 0004）；内容文件 190，再加 `SHA256SUMS` = 191。
- 内容字节数（190 个内容文件，不含 `.git`、`.gitmodules`、`SHA256SUMS` 与 `ponwrt/` 子模块）：**6,486,545 B**。

## 校验

- `SHA256SUMS` 覆盖本仓全部 tracked 内容文件（`ponwrt` gitlink 除外）。
- 内核补丁 dry-run：
  - reduced `0001`：98/98，rc=0（`kernel/patches/0001-dryrun-reduced.log`）；
  - PONWRT 补丁：`git apply --check` 14/14（证据在 `upstream/ponwrt/evidence/`）。
- credscan（2026-12-06）：**PASS** —— 高信号模式（glpat/私钥/SSH 公钥/ROS_PASSWORD/SSHPASS）与赋值型 secret 扫描 0 命中；本仓无硬编码凭据。

## 关键基线（#147）

| 项 | 值 |
|---|---|
| defconfig | `3751ad06a53c52f20f7953f4f01ff6eab583a14e091d52a9a4b6ff4e4e5a76d1` |
| `Module.symvers` | `b2d2f7c81da1dc42e8ec57c07081a56504f136dcf1211a874a24f853e3b2754b` |
| `Image.gz` | `1d9d8c86f71ce388c4511e8d8bf58f4e6eda9c73440a627c724d943cc1dc25a5` |
| K1 `ppp_generic.ko` | `6f9851ace2f1bc3a6c1c304cbcb1c8f1e8c4cd65a20e991859981829695420cb` |
| `en7581_fp.ko` | `9b87d899dc4f8bf8e383cb7db14ea0dd5f8aa4edf1cc3c73599b973f1eaa6450` |

## 拆分落点摘要

| 来源 | 本仓落点 | 文件数 |
|---|---|---:|
| `modules/en7581_fp_work_lag/` | `modules/en7581_fp/`（D4 更名） | 29 |
| `modules/alder_eth/` | `reference/ipq9574/alder_eth/`（默认不构建） | 36 |
| `modules/kernel/`（平台部分） | `kernel/tools/legacy/`、`kernel/dts/`、`reference/ipq9574/dts/` | 6 |
| `kernel/`（PATCHES/config/dts/patches） | `kernel/` | 17 |
| `ponwrt/` | `upstream/ponwrt/` | 6 |
| `harness/gate/` | `tests/wp12merge_gate/`（D5） | 33 |
| `docs/notes/`（平台部分） | `docs/notes/` | 52 |
| `docs/recovery/wp12s11r9_macsec_impl.md` | `docs/recovery/` | 1 |
