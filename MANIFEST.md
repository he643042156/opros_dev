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
| `kernel/`（PATCHES 1 + config 4 + dts 7 + patches 17 + tools 1） | 30 |
| `upstream/ponwrt/` | 6 |
| `tests/wp12merge_gate/` | 33 |
| `docs/`（notes 53 + recovery 2） | 55 |
| 顶层（README/MANIFEST/SPLIT/.gitignore/SHA256SUMS） | 5 |
| **合计（tracked 内容 + SHA256SUMS，不含子模块工作树）** | **196** |

- 从单仓迁入的 tracked 内容：**180** 文件。
- 拆分支持新增：**10** 文件（三个仓 README/MANIFEST/SPLIT/.gitignore 的本仓部分、
  `modules/build_backend.sh`、`kernel/patches/0001-dryrun-reduced.log`、
  `kernel/patches/history/README.md`、reduced 主补丁与清单的两个副本、
  规范化 0004）；内容文件 190，再加 `SHA256SUMS` = 191。
- 内容字节数（195 个内容文件，不含 `.git`、`.gitmodules`、`SHA256SUMS` 与 `ponwrt/` 子模块）：**6,672,366 B**。

## 最近变更（2026-12-07 wp12s11r14 / 内核 #149 晋级）

- **内核 #149 晋级**：`config/xg-040g-md-realdev-k149.config`（`0e24335f…`，相对 #147 仅 +2 行）；
  `Image.gz 5402b2ba…`/17,088,104 B；`Module.symvers` 维持 `b2d2f7c8…`（导出面零变化）。
- **补丁 0005**（`2ac07b9b…`）：`net/Kconfig` 的 `BRIDGE_NETFILTER` 去掉 `depends on BRIDGE`；
  `net/netfilter/Kconfig` 的 `NETFILTER_XT_MATCH_PHYSDEV` 改为 `depends on BRIDGE_NETFILTER`。
- **补丁 0006**（`807ab4e3…`）：`ebtables.c` compat `data[]` 按 ARM AAPCS `ebt_entry_match`
  对齐（官方 5.6.3 REA 0x28/0x20），vendor ebtables blob 1:1 转换。
- **验收**：Boot #55（kernel #149 `5402b2ba…`）真机 PASS（G1 28/28、数据面 56/56、
  spot 13/13、ovpn 18/18）；证据在 `opros_build/docs/board/reports/board36_wp12s11r14_wave5b/`。
- **报告**：`docs/notes/kernel/wp12s11r14_kernel149_build.md`（`79935bbf…`）、
  `docs/recovery/wp12s11r14_ebtables_datapath.md`（`09045821…`）。

## 校验

- `SHA256SUMS` 覆盖本仓全部 tracked 内容文件（`ponwrt` gitlink 除外）。
- 内核补丁 dry-run：
  - reduced `0001`：98/98，rc=0（`kernel/patches/0001-dryrun-reduced.log`）；
  - PONWRT 补丁：`git apply --check` 14/14（证据在 `upstream/ponwrt/evidence/`）。
- credscan（2026-12-06）：**PASS** —— 高信号模式（glpat/私钥/SSH 公钥/ROS_PASSWORD/SSHPASS）与赋值型 secret 扫描 0 命中；本仓无硬编码凭据。

## 关键基线（#149 晋级，Boot #55 PASS）

| 项 | 值 |
|---|---|
| defconfig #149 | `0e24335f99e5b4e3c76962b1022ff535640b03cfb6aced24eb2f67d60090bc78` |
| `Module.symvers`（未变） | `b2d2f7c81da1dc42e8ec57c07081a56504f136dcf1211a874a24f853e3b2754b` |
| `Image.gz` #149 | `5402b2baef0a377be21e0d56fc92d52a3ca6ef359882dc9f3978b6ee91f651ea` / 17,088,104 B |
| 补丁 0005 | `2ac07b9b2aefb9a013b54508b19e6a0bbae5768fa1eba3d7291c10552d164485` |
| 补丁 0006 | `807ab4e3a395910ed06dd104d63fa26114a32cb9297cb744af9ebedc25cf2bc9` |
| K1 `ppp_generic.ko` #149 | `912134929a6c73fed4e577dca6b76e984c8896b30109a61d193c7ccc78195bf1` / 558,360 B |
| `en7581_fp.ko` #149 | `5718d9c4432f1ab9d2e3738d346962ea751f24326173ec2b5592de0d95a52091` / 1,360,416 B |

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

## 最近变更（2026-12-09 PON Phase B 源码入库）

- **PON Phase B 内核契约**（canonical `$R/en7581_fp_work_lag` 逐字节同步）：
  `modules/en7581_fp/en7581_pon.c`（新增；provider 7 函数契约、flow 表、RCU 发布）、
  `en7581_qdma.c/h`（QDMA1）、`en7581_txrx.c`、`en7581_dp.c`、`en7581_main.c`、
  `en7581_fp.h`；`Makefile` 增加 `en7581_pon.o` 与 `-I$(src)/../pon_provider`（多仓布局
  仍用 `COMMON=opros_fwdfast/modules`）。
- **共享契约头**：`modules/pon_provider/airoha-pon-provider.h`
  （`en7581_pon_provider_ops`，与树外 `airoha-xpon` 共享）。
- **验收**：内核 #149 固定；PON 数据面经 `en7581_fp` provider 在 Boot #59–#67 逐步
  PASS（DT-parity、官方 CLI 路径、WinBox 呈现层 W10–W14）。板级证据归档于
  `opros_build/docs/board/reports/board37..board49_*`；campaign 报告、provider 源与
  JG 资产归档于 `opros_build/docs/campaign/pon_campaign_20261207/`。
- **凭据纪律（PON R10）**：本次入库前对全部新内容与未推送历史区间做凭据扫描；
  opros_build 未推送历史中 `cdfd328` 的两份测试 PKI 导入 JSON 已通过历史重写清除
  （本地备份 ref 仅存于服务器，永不推送）。
