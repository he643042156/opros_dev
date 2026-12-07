# opros_dev — XG-040G-MD（Airoha EN7581）RouterOS 内核后端与平台补丁

> **角色**：维护“每平台设备”的 RouterOS 内核后端实现差异——EN7581 平台后端
> （`en7581_fp`）、内核树补丁/配置/板级 DTS、`airoha_binding` 证据，以及对应上游
> OpenWrt/PONWRT 仓的**子模块 pin**。
>
> **Provenance**：2026-12-06 从 `opros_fwdfast` @
> `f4effb48cfad41d19df95ddbe3e22346037aa5bc` 拆分；完整战役历史保留在原仓
> `opros_fwdfast`（单仓时代）。拆分设计：
> `wp12s11r6_split_design.md`（sha `cafb2db4…`，§2 清单/§3 子模块/§5 runbook）。

## 1. 三仓关系

| 仓 | 职责 | 与本仓关系 |
|---|---|---|
| `opros_build` | 镜像构建环境（FIT/initrd/memtool/harness/文档），不含具体源码 | **顶层**；本仓是它的子模块 |
| `opros_dev`（本仓） | 平台后端 + 内核补丁 + defconfig/DTS + PONWRT 子模块 | — |
| `opros_fwdfast` | RouterOS 内核**通用**模块（packet_hook/phy_helper/switch/协议模块/bridge2/mesh/ovpn） | 本仓后端构建时消费其头文件与 `Module.symvers` |

推荐从 `opros_build` 以 `git clone --recursive` 获取三仓；本仓也可独立克隆，但
`en7581_fp` / merge gate 的构建需要 `COMMON=<opros_fwdfast>/modules`。

## 2. 目录

```
modules/en7581_fp/              # EN7581 后端最终树（29 文件，含 patches/）
  patches/wp12c19u_bond_del_reprogram.patch
  patches/wp12s11r4_b02_pvc_acc_frm.patch
reference/ipq9574/alder_eth/    # IPQ9574 参考驱动（36 文件；EN7581 板不构建）
reference/ipq9574/dts/          # IPQ9574 参考 DTS
kernel/patches/                 # 内核树补丁（reduced 0001 + compact + K1 + 0004/0005/0006 + bonding）
kernel/patches/history/         # full-116 主补丁历史件（审计/回退）
kernel/config/                  # #149 晋级 defconfig + #147 历史 + #146 快照 + bridge_n diff
kernel/dts/                     # 板级 DTS、DTS 说明、apply_dts.py、staged 版
kernel/tools/legacy/            # 历史 apply_kernel_support.py（存档）
kernel/PATCHES.md               # 补丁/配置权威说明（先读）
upstream/ponwrt/                # PONWRT 树改动补丁 + 证据（不是子模块工作树）
tests/wp12merge_gate/           # wp12merge_gate.ko 源码（C1–C5/C19/P4/Q1 门禁）
docs/notes/                     # 平台内核/GSW/switch 后端/airoha_binding 笔记（52）
docs/recovery/wp12s11r9_macsec_impl.md  # MACsec 配置启用与验收
ponwrt/                         # PONWRT 子模块工作树（pin；不入 git 跟踪）
```

## 3. 子模块 pin

| 子模块 | URL | 固定提交 |
|---|---|---|
| `ponwrt` | `https://github.com/pbs05/ponwrt.git` | `f6977f2947eb355b106470354feae3d14868fbdd` |

设计评估为“情形 (a)”：PONWRT 远端可取、本地无独有提交、干净 pin。PONWRT 工作树的
14 项目标改动**不提交进子模块**，而是由本仓
`upstream/ponwrt/patches/0001-xg040g-md-ponwrt-target-changes.patch`（14 diff，
588 KB）在构建时 `git apply`。

```bash
git submodule update --init --recursive      # 生产：只用 pin，禁用 --remote
```

## 4. 构建流（与 opros_build runbook 相同）

### 4.1 前置

- Linux x86_64 构建机；PONWRT 工具链
  `staging_dir/toolchain-aarch64_cortex-a53_gcc-14.4.0_musl`；
- `patch`（GNU patch 2.7.6）、`mkimage`、`dtc`、`qemu-system-aarch64`、Python 3；
- 官方 RouterOS 7.26beta7 材料（用户自备，本仓不提供）。

### 4.2 内核补丁顺序（关键）

```bash
D=<opros_build>/opros_dev
F=<opros_build>/opros_fwdfast
P=$D/ponwrt
K=$P/build_dir/target-aarch64_cortex-a53_musl/linux-airoha_an7581/linux-6.18.60

# 1) PONWRT 树补丁（子模块工作树内，不提交）
cd "$P"
git apply --check "$D/upstream/ponwrt/patches/0001-xg040g-md-ponwrt-target-changes.patch"
git apply         "$D/upstream/ponwrt/patches/0001-xg040g-md-ponwrt-target-changes.patch"

# 2) PONWRT 构建，产生 build_dir 内核树
make -j"$(nproc)"

# 3) 平台内核 delta（reduced 0001 不含 net/bridge；bridge2 是模块）
cd "$K"
patch -p1 -E < "$D/kernel/patches/0001-xg040g-md-realdev-vs-ponwrt.patch"
patch -p1    < "$D/kernel/patches/0001-ros-compact-link-notify.patch"
patch -p1    < "$D/kernel/patches/0002-ros-ppp-siocgpppstats-44b.patch"   # K1
patch -p1    < "$D/kernel/patches/0004-kconfig-bridge2-module-deps.patch"
patch -p1    < "$D/kernel/patches/0005-kconfig-bridge-netfilter-without-bridge.patch"
patch -p1    < "$D/kernel/patches/0006-ebtables-compat-arm32-mwt-align.patch"
cp "$D/kernel/config/xg-040g-md-realdev-k149.config" .config

# 4) 构建内核（#149 晋级态；交付 ident 见 kernel/PATCHES.md §0）
make ARCH=arm64 CROSS_COMPILE=aarch64-openwrt-linux-musl- -j"$(nproc)" Image.gz modules
```

> **不要再应用 sentinel `0003`**：它已随 bridge2 模块化，语义折叠进
> `opros_fwdfast/modules/bridge2/`（`BR_NOSWITCH=0xffff`、`u16 switch_group`）。

### 4.3 后端模块

```bash
export KDIR=$K
export TOOLCHAIN=<PONWRT>/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.4.0_musl
export COMMON=<opros_fwdfast>/modules
./modules/build_backend.sh
# 产物 modules/en7581_fp/en7581_fp.ko
# 基线 sha256 9b87d899dc4f8bf8e383cb7db14ea0dd5f8aa4edf1cc3c73599b973f1eaa6450 / 1,359,848 B
```

`en7581_fp` 导入 `switch_work_c6`、`phy_helper`、`packet_hook` 的符号，必须先构建
通用模块（`opros_fwdfast/modules/build_all.sh`）。`alder_eth` 仅作 IPQ9574 参考，
默认不构建。

### 4.4 bonding.ko（build-time）

按 `kernel/PATCHES.md` §6：备份 `Module.symvers`（#147 基线 `b2d2f7c8…`）→ 应用
C19R/C19T → 构建 → 反应用 → 恢复 symvers。产物
`f684d450bb3f2853adb200fbb96e25c0836951f2f418972beafa527fbd372dac`/1,280,216 B。

## 5. merge gate

`tests/wp12merge_gate/` 是 `wp12merge_gate.ko` 的源码（含 20 份 `en7581_*.c` 后端
副本；与 `modules/en7581_fp` 的同源去重是后续 D5 遗留项）。构建：

```bash
make -C "$K" M="$D/tests/wp12merge_gate" \
     COMMON="$F/modules" ARCH=arm64 \
     CROSS_COMPILE=aarch64-openwrt-linux-musl- modules
```

`COMMON` 指向 `opros_fwdfast/modules`（`switch_work_c6/switch.h`、`include/` 与三个
provider 的 `Module.symvers`）。`opros_build/harness/gate/run_gate.sh` 是薄封装。

## 6. 关键事实（#149 晋级，Boot #55 PASS）

| 项 | 值 |
|---|---|
| defconfig | `0e24335f…`（#147 + `CONFIG_BRIDGE_NETFILTER=y`/`NETFILTER_XT_MATCH_PHYSDEV=y`） |
| `Module.symvers` | `b2d2f7c8…` / 565,219 B（#149 未变；构建后必须恢复并复核） |
| `Image.gz` #149 | `5402b2ba…` / 17,088,104 B |
| bridge2 | `opros_fwdfast/modules/bridge2/`；`bridge2.ko=adfb1157…`；导出面 21/21 对齐官方 `e492c37e…` |
| bridge2_netfilter | `opros_fwdfast/modules/bridge2_netfilter/`；`bridge2_netfilter.ko=630e0878…`/250,736 B |
| macsec | `CONFIG_MACSEC=m`；`macsec.ko=dac722de…`/455,920 B |
| PPP K1 | `0002-…`；`ppp_generic.ko=91213492…`/558,360 B |

## 7. 外部输入（不包含）

官方 RouterOS bundle/rootfs/`.mem`、由 rootfs 转制的 initrd、FIT/ITB 成品、许可证/
身份/密钥、构建产物（`.o/.ko/.cmd/Module.symvers` 等）。本仓只含源码、补丁、配置、
DTS、脚本与文本记录。

## 8. 校验

- `SHA256SUMS`：本仓全部 tracked 文件（子模块 gitlink 除外），`sha256sum -c` 可验。
- 补丁 dry-run：reduced 0001 `98/98 rc=0`；PONWRT 补丁 `git apply --check` 14/14。
- credscan：交付前扫描凭据模式；结果记录在 `MANIFEST.md`。

## 9. 迁移指针

拆分时从本仓移出的内容（构建环境/项目文档）见 `opros_build`；通用模块与
bridge2/mesh/ovpn 源码见 `opros_fwdfast`。逐路径映射见 `SPLIT.md`。
