# SPLIT — opros_dev 拆分记录

- 拆分日期：2026-12-06（服务器 `ax3lab`）
- 源仓库：`opros_fwdfast` @ `f4effb48cfad41d19df95ddbe3e22346037aa5bc`（2278 tracked files）
- 设计：`wp12s11r6_split_design.md`（sha `cafb2db4…`，912 行）
- 重算说明：设计按 `e37eceb`（1115 files）编制；本仓按 **当前 HEAD `f4effb4`** 重新应用
  设计规则（R-S1..R-S9），并纳入设计后新增内容（bridge2/mesh/ovpn 模块树、macsec
  配置、Boot #49–#51 证据、compat/FIT/initrd 工具、`0004` Kconfig 补丁）。设计中的
  §2.9 配平已在本波按新内容重算，见 `opros_build/MANIFEST.md` 的总表。

## 1. 归属规则（本仓相关）

| 规则 | 内容 |
|---|---|
| R-S2 | 平台硬件事实归 dev：EN7581 GSW/QDMA/FE 寄存器、DTS、板级 silicon 证据、`en7581_fp` 后端、板级内核配置/内核分支补丁 |
| R-S7 | build-time 补丁跟随被修改对象：bonding 对齐补丁归 dev，只在构建 `bonding.ko` 时临时应用并回滚 |
| R-S1 | 代码与解释代码的笔记同仓：内核/平台笔记与补丁同仓 |

## 2. 迁入清单（从 monolith @ f4effb4）

| 源路径 | 目标路径 | 文件数 | 说明 |
|---|---|---:|---|
| `modules/en7581_fp_work_lag/` | `modules/en7581_fp/` | 29 | 设计 D4 更名（新仓无旧 `en7581_fp/` 历史树） |
| `modules/alder_eth/` | `reference/ipq9574/alder_eth/` | 36 | IPQ9574 参考，默认不构建 |
| `modules/kernel/apply_kernel_support.py` | `kernel/tools/legacy/` | 1 | 历史脚本，存档 |
| `modules/kernel/dts/{apply_dts.py,DTS_NOTES*,en7581-...staged.dts}` | `kernel/dts/` | 5 | staged DTS 加 `.staged` 后缀区分 |
| `modules/kernel/dts/ipq9574-xg-040g-md.dts` | `reference/ipq9574/dts/` | 1 | IPQ9574 参考 |
| `kernel/PATCHES.md` | `kernel/PATCHES.md` | 1 | 按拆分后现实重写 |
| `kernel/bridge2-source/` | **`opros_fwdfast/modules/bridge2/baseline/`** | 27 | R-S6：bridge2 随 fwdfast；本仓不承接 |
| `kernel/config/` | `kernel/config/` | 3 | 含 #147 defconfig、#146 快照、bridge_n diff |
| `kernel/dts/` | `kernel/dts/` | 3 | 权威 DTS/airoha dtsi/Makefile |
| `kernel/patches/` | `kernel/patches/` | 10 | 见下节；`0003` 除外（随 bridge2 归 fwdfast） |
| `ponwrt/` | `upstream/ponwrt/` | 6 | PONWRT 树改动补丁 + 证据 |
| `harness/gate/` | `tests/wp12merge_gate/` | 33 | 设计 D5：门禁源码归 dev；build 留薄封装 |
| `docs/notes/`（dev 部分） | `docs/notes/` | 52 | kernel 12、airoha_binding 4、gsw 2、switch 28、根 6 |
| `docs/recovery/wp12s11r9_macsec_impl.md` | `docs/recovery/` | 1 | MACsec 配置启用/验收（#147 defconfig 依据） |

### 2.1 内核补丁的目标落点

| 源文件 | 落点 | 裁定 |
|---|---|---|
| `0001-xg040g-md-realdev-vs-ponwrt.patch` | `kernel/patches/`，**reduced（98 文件）** | bridge2 模块化后移除 net/bridge 18 条；full-116 进 `patches/history/` |
| `0001-files.txt` | `kernel/patches/`，**reduced 清单** | 与 reduced 补丁一一对应；full-116 清单进 history |
| `0001-ros-compact-link-notify.patch` | `kernel/patches/` | 平台内核分支 |
| `0002-ros-ppp-siocgpppstats-44b.patch` | `kernel/patches/` | **D1 裁定（2026-12-05 主代理）：K1 → opros_dev** |
| `0003-…sentinel.patch` | **`opros_fwdfast/modules/bridge2/patches/`** | **D2 裁定：sentinel 随 bridge2 → opros_fwdfast** |
| `0004-kconfig-bridge2-module-deps.patch` | `kernel/patches/` | 设计后新增（Boot #49） |
| `wp12c19r/t_bond*.patch`、dryrun log | `kernel/patches/` | R-S7 build-time |
| `rsync-raw-delta-list.txt`、0001 dryrun 日志 | `kernel/patches/` | 审计证据 |

## 3. 设计后新增内容的归属（重算说明）

| 新内容（设计时不存在） | 本仓处置 | 依据 |
|---|---|---|
| `kernel/config/xg-040g-md-realdev-bridge2-module.config`（#146 快照） | 保留在 `kernel/config/`（历史对照） | 平台内核配置 |
| `kernel/config/wp12s11r7_bridge_n.diff` | 保留在 `kernel/config/` | 平台内核配置证据 |
| `kernel/patches/0004-kconfig-bridge2-module-deps.patch` | 保留在 `kernel/patches/` | 平台内核补丁 |
| `docs/recovery/wp12s11r9_macsec_impl.md` | 保留在 `docs/recovery/` | 平台内核配置（`CONFIG_MACSEC=m`）与验收 |
| `modules/bridge2/`（43 文件） | **不迁入**；归 `opros_fwdfast` | R-S6 / D2 |
| `modules/mesh/`、`modules/ovpn/`（各 10 文件） | **不迁入**；归 `opros_fwdfast` | R-S3 通用协议模块 |

## 4. 配平（本仓）

| 来源 | 文件数 |
|---|---:|
| modules（en7581_fp 29 + alder 36 + modules/kernel 6） | 71 |
| kernel（PATCHES 1 + config 3 + dts 3 + patches 10） | 17 |
| ponwrt（upstream/ponwrt） | 6 |
| harness/gate → tests/wp12merge_gate | 33 |
| docs/notes | 52 |
| docs/recovery | 1 |
| **合计** | **180** |

与设计 §2.7 的 176 差异：`+2` 配置（#146 快照、bridge_n diff）、`+1` `0004` 补丁、
`+1` K1 从 fwdfast 移入、`−1` sentinel 移到 fwdfast、`+1` macsec 恢复文档
（176 + 4 = 180）。

## 5. 未迁入本仓的内容（指针）

- 构建环境/FIT/initrd/memtool/portinfo/QEMU/punt harness、项目级文档与板级证据 →
  `opros_build`；
- 通用模块（packet_hook/phy_helper/switch_work_c6/协议模块/bridge2/mesh/ovpn）与其
  笔记 → `opros_fwdfast`（含 `kernel/bridge2-source/` 历史基线）。
