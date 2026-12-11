# kernel/ — EN7581 realdev 内核补丁与配置（opros_dev 权威件）

- 拆分来源：`opros_fwdfast` @ `f4effb48cfad41d19df95ddbe3e22346037aa5bc`（2026-12-06）。
- 设计依据：`wp12s11r6_split_design.md`（sha `cafb2db4…`）§2.2、§5.2、§5.3；本文件按
  **拆分后当前现实**重写（bridge2 已是独立模块，主补丁已移除 net/bridge 集成）。
- 当前内核口径：**6.18.60 `#149`**（Boot #55 真机晋级 PASS，2026-12-07；
  `CONFIG_BRIDGE=n`、`CONFIG_BRIDGE_NETFILTER=y`、`CONFIG_MACSEC=m`）。
  `#149` = `#147` 内核源码 + `config/xg-040g-md-realdev-k149.config` + 补丁 `0005`/`0006`；
  `#147` 保留为历史基线。

## 0. 当前基线身份（2026-12-07，#149 晋级）

| 项 | 值 |
|---|---|
| 内核版本（当前） | 6.18.60，banner `#149 SMP Mon Dec  7 10:11:46 CST 2026`（`.version=149`） |
| `Image.gz` #149 | sha256 `5402b2baef0a377be21e0d56fc92d52a3ca6ef359882dc9f3978b6ee91f651ea` / 17,088,104 B |
| `.config` #149（= 晋级 defconfig） | sha256 `0e24335f99e5b4e3c76962b1022ff535640b03cfb6aced24eb2f67d60090bc78` / `config/xg-040g-md-realdev-k149.config`（相对 #147 仅 +2 行） |
| 内核版本（历史 `#147`） | 6.18.60，banner `#147 SMP Sat Dec  5 23:41:18 CST 2026`（`.version=147`） |
| `Image.gz` #147 | sha256 `1d9d8c86f71ce388c4511e8d8bf58f4e6eda9c73440a627c724d943cc1dc25a5` / 17,089,243 B |
| `System.map` | sha256 `1e99dc1cca91ec4af6937c58974658c887a4116867d94e4394c6cec2de279d56` / 2,970,103 B |
| `.config` #147（历史 defconfig） | sha256 `3751ad06a53c52f20f7953f4f01ff6eab583a14e091d52a9a4b6ff4e4e5a76d1` / 134,126 B |
| `Module.symvers`（#149 未变） | sha256 `b2d2f7c81da1dc42e8ec57c07081a56504f136dcf1211a874a24f853e3b2754b` / 565,219 B |
| 上一内核 `#146` | `Image.gz` `b73a1054b89991d22531066a2ed8c62d068a704830e765525d7b52f78ea2c8b3` / 17,088,750 B；symvers `00124fcfb2ab4d3896b38c84c1b10723ad74e3ba3fd2828a9a6f2a677a4b6c2a` |
| 更早 `#142` | `Image.gz` `44b7a4143a546c7077d7716609a51577f5a9fb7f89d8b3edf6553070e424c74e` / 17,210,099 B |
| 可回退 `#141` | `Image.gz` `6b8e4630bafb55866d84892e691b968b6c369879eb8eee0c320da38231cae007` / 17,210,142 B |
| 可回退 `#140` | `Image.gz` `14d272659463982a4a84d2da1a46055e3d69b9bcdd88dd1bd61848d057e92e73` / 17,210,138 B |

> 哈希按“同工具链、同配置、同源码、同构建路径”复现；不同 GCC/binutils 或路径不保证
> 逐字节一致。以上为实验服务器（ax3lab）验收基线。

## 1. 文件清单

| 文件 | 说明 |
|---|---|
| `patches/0001-xg040g-md-realdev-vs-ponwrt.patch` | **主补丁（reduced，98 文件）**：PONWRT 侧内核树 → realdev 的源码 delta；**不含 net/bridge 集成**（bridge2 已模块化） |
| `patches/0001-files.txt` | reduced 主补丁逐文件清单（2 A / 51 D / 45 M） |
| `patches/0001-dryrun-reduced.log` | reduced 主补丁对 PONWRT 参考树 dry-run 证据（98/98 rc=0） |
| `patches/0001-dryrun-ponwrt-builddir.log` | 拆分前 full-116 主补丁 dry-run 证据（116/116 rc=0；历史） |
| `patches/history/0001-xg040g-md-realdev-vs-ponwrt-full-116.patch` | 拆分前 full-116 主补丁原件（含 net/bridge 集成；仅供审计/回退） |
| `patches/history/0001-files-full-116.txt` | full-116 逐文件清单（5 A / 51 D / 60 M） |
| `patches/history/0004-kconfig-bridge2-module-deps.orig.patch` | 0004 原始交付件（`80ac502a…`；`/tmp/...` 旧路径头，无法用 -p0/-p1 应用；仅 provenance） |
| `patches/history/README.md` | 历史件说明（为何保留、何时退役） |
| `patches/0001-ros-compact-link-notify.patch` | IT-BR-02 S-1：RTM_NEWLINK/DELLINK compact link 通知（#141） |
| `patches/0002-ros-ppp-siocgpppstats-44b.patch` | **K1 PPP ABI**：`SIOCGPPPSTATS` 44 B（Boot #43） |
| `patches/0004-kconfig-bridge2-module-deps.patch` | `CONFIG_BRIDGE=n` 后 `LLC`/`STP`/`NETFILTER_FAMILY_BRIDGE` 可见化（Boot #49；**头已规范化为 a/b**，原交付件见 history） |
| `patches/0005-kconfig-bridge-netfilter-without-bridge.patch` | `CONFIG_BRIDGE=n` 下构建 `BRIDGE_NETFILTER`/`xt_physdev`（#149；`2ac07b9b…`） |
| `patches/0006-ebtables-compat-arm32-mwt-align.patch` | ebtables 32 位 ARM（AAPCS）compat `data[]` 对齐修复（#149；`807ab4e3…`） |
| `patches/wp12c19r_bond_enslave_align.patch` | **build-time**：`bond_enslave` IFF_UP→`dev_close` 对齐官方 5.6.3 |
| `patches/wp12c19t_bond_release_reopen_align.patch` | **build-time**：`__bond_release_one` 恢复从设备 IFF_UP（D-3） |
| `patches/wp12c19r-bond-dryrun.log` | bonding 补丁 dry-run 证据 |
| `patches/rsync-raw-delta-list.txt` | full-116 生成前的 rsync 差异原始清单（审计） |
| `config/xg-040g-md-realdev-k149.config` | **#149 晋级 defconfig**（`0e24335f…`；#147 + 2 行） |
| `config/xg-040g-md-realdev.config` | #147 有效 `.config` / 历史 defconfig（`3751ad06…`） |
| `config/xg-040g-md-realdev-bridge2-module.config` | Boot #49 `#146` 有效 `.config` 快照（`25e57caa…`；历史） |
| `config/wp12s11r7_bridge_n.diff` | `CONFIG_BRIDGE=n` 的 34 行级联 diff（证据） |
| `dts/en7581-xg-040g-md-fp.dts` | 2026-12-04 权威板级 DTS（`7dca6713…`，与 realdev 树逐字节一致） |
| `dts/en7581.dtsi` / `dts/Makefile.airoha` | airoha DTS 公共文件与 Makefile 快照 |
| `dts/apply_dts.py`、`dts/DTS_NOTES*.md`、`dts/en7581-xg-040g-md-fp.staged.dts` | 板级 DTS 安装器、说明与历史 staged 版（`dc88b65f…`） |
| `tools/legacy/apply_kernel_support.py` | 历史 hook 准备脚本（已被主补丁取代；存档，不进构建路径） |

## 2. 主补丁（reduced，98 文件）

### 2.1 为什么是 reduced

2026-12-05 用户追加裁定：`bridge2` 做成 `opros_fwdfast/modules/bridge2/` 独立模块，
对齐官方 RouterOS 5.6.3 `bridge2.ko`（`e492c37e…`）。Boot #49 已把标准桥配置为
`CONFIG_BRIDGE=n` 并从模块树构建 `bridge2.ko`（`1937f186…`/3,241,824 B），导出面
21/21 对齐官方。因此内核主补丁不再需要 `net/bridge/` 集成：原 116 文件中的
**18 条 net/bridge 条目（3 A + 15 M）**已移除，语义折叠进模块源码。

- reduced patch sha256：`c41804be339b2f4525375b6a1ceb5ec4c0e65580f59f4c029b0e463c059e15a7`
- 统计：**98 文件 = 2 A / 51 D / 45 M**；约 755 KB。
- dry-run：对 PONWRT 侧参考树
  `patch -p1 --dry-run --batch --forward -E` → **rc=0，98/98，0 FAILED**
  （`patches/0001-dryrun-reduced.log`）。

被移除的 18 条（现属 `opros_fwdfast/modules/bridge2/`）：

```
A net/bridge/fast_path.c
A net/bridge/ctl.h
A net/bridge/br_dhcp_snooping.c
M net/bridge/Makefile
M net/bridge/br.c
M net/bridge/br_device.c
M net/bridge/br_fdb.c
M net/bridge/br_forward.c
M net/bridge/br_if.c
M net/bridge/br_input.c
M net/bridge/br_ioctl.c
M net/bridge/br_mrp.c
M net/bridge/br_multicast.c
M net/bridge/br_netlink.c
M net/bridge/br_private.h
M net/bridge/br_stp_if.c
M net/bridge/br_vlan.c
M net/bridge/netfilter/nft_reject_bridge.c
```

> **行尾纪律**：full/reduced 主补丁中有 5 个文件块携带 CRLF（`mt7530-mmio.c`、
> `fwdfast_abi.c`、`fwdfast_hooks.c`、`fwdfast_tunnel.c`、`ros_fastpath.h`）。
> GNU patch 2.7.6 依靠补丁中的 CRLF 触发“忽略 CR”启发式；**不得对补丁做换行归一化**，
> 否则 dry-run 会在上述文件上误报 reversed。

### 2.2 生成方法与审计

full-116 由两棵树的校验和级对比产生（`rsync -rcn --delete` + 逐文件 `diff -u`），
生成脚本与排除项见 `patches/rsync-raw-delta-list.txt`。reduced 由 full 按路径过滤
得到（删除 `net/bridge/*` 18 块，其余字节不变）。full-116 与清单保存在
`patches/history/`，供审计与“过渡 fallback”回退；生产构建只使用 reduced。

### 2.3 应用

```bash
cd <PONWRT>/build_dir/target-aarch64_cortex-a53_musl/linux-airoha_an7581/linux-6.18.60
patch -p1 -E < <repo>/kernel/patches/0001-xg040g-md-realdev-vs-ponwrt.patch
```

`-E` 显式删除被补丁清空的文件（主补丁含 51 个删除项）。

## 3. K1：PPP `SIOCGPPPSTATS` 44 B（`patches/0002-…`）

- patch sha256：`422700654356c0bc25c5c376f1a7eae51019f1db308c537254232ae11054b153`
- 变更：`drivers/net/ppp/ppp_generic.c` 的 `ppp_net_siocdevprivate()`
  `SIOCGPPPSTATS` 分支把 `copy_to_user` 长度由 76 B 改为 44 B
  （`sizeof(struct pppstat)`）；局部仍为 76 B，`ppp_get_stats()` 仍写满 76 B。
- 官方证据：官方 7.26beta7 `ppp_generic.ko`（`970e0d34…`/44,440 B）在
  `ppp_net_ioctl@0x2ff8` 执行 `mov x2,#0x2c`；76 B 写穿覆盖用户态保存的
  `r4/r5/r6/LR` → PC=0 → SIGSEGV（见 `docs/exemptions/` 的 K1 条目）。
- **归属裁定（2026-12-05 主代理，D1）**：K1 是 RouterOS 通用 PPP ABI，但按本波
  裁定**归 `opros_dev`**，与其它内核补丁同处；构建顺序固定为“平台补丁先、K1 后”。
- 应用（在 reduced 0001 与 compact 之后）：

```bash
patch -p1 < <repo>/kernel/patches/0002-ros-ppp-siocgpppstats-44b.patch
```

两条补丁都触及 `ppp_generic.c` 的不同 hunk；先 `--dry-run` 确认顺序。

## 4. Kconfig / 兼容补丁：`0004`/`0005`/`0006`

### `0004`：bridge2 模块化 Kconfig 依赖

- patch sha256（规范件）：`c6daef5b3084f046bb8014d5ad041eff02aa3b7bd39e44ca9b1af97971053e79`
- 原始交付件：`80ac502ab83c8ba443be7f2b6e039ae8eaec1bbe3118e37aa81d29bc159a2dc4`（保留在 `patches/history/0004-...orig.patch`）
- 变更：`net/llc/Kconfig`、`net/802/Kconfig`、`net/netfilter/Kconfig` 各加 1 行
  prompt，使 `LLC=y`、`STP=y`、`NETFILTER_FAMILY_BRIDGE=y` 在 `CONFIG_BRIDGE=n`
  后仍可设。`bridge2.ko` 链接期需要 `llc_mac_hdr_init`、`stp_proto_register/unregister`，
  且 ebtables 需要 `NFPROTO_BRIDGE` hook family。
- 头规范化：原交付件的文件头为 `--- /tmp/llc_Kconfig.orig` / `+++ net/llc/Kconfig`（混合前缀），
  GNU patch 的 `-p0`/`-p1` 均无法定位；本仓将三个文件块的头规范化为 `--- a/<path>` /
  `+++ b/<path>`，hunk 内容逐字节不变。规范件 `-p1` dry-run 3/3 rc=0。
- 应用：在 0001 之后、构建配置之前（`patch -p1`）。

### `0005`：`CONFIG_BRIDGE=n` 下构建 BRIDGE_NETFILTER 与 xt_physdev

- patch sha256：`2ac07b9b2aefb9a013b54508b19e6a0bbae5768fa1eba3d7291c10552d164485`
- 变更：`net/Kconfig` 删除 `config BRIDGE_NETFILTER` 的 `depends on BRIDGE`；
  `net/netfilter/Kconfig` 把 `NETFILTER_XT_MATCH_PHYSDEV` 的 `depends on BRIDGE &&
  BRIDGE_NETFILTER` 改为 `depends on BRIDGE_NETFILTER`。共 2 处，无其它 hunk。
- 理由：官方把桥实现作为 `bridge2.ko`（`CONFIG_BRIDGE=n`），br_netfilter 钩子作为独立
  `bridge2_netfilter.ko`；`net/Makefile` 仅在 `CONFIG_BRIDGE` 设置时进入 `net/bridge`，
  故 `CONFIG_BRIDGE_NETFILTER=y` 不会拉入内建 br_netfilter。
- 回滚：`patch -p1 -R < this file`（或恢复两个 Kconfig 文件）。
- 验证：#149 全量构建 rc=0；`bridge2_netfilter.ko` 依赖解析 41/41；Boot #55 真机 PASS。

### `0006`：ebtables 32 位 ARM compat 对齐

- patch sha256：`807ab4e3a395910ed06dd104d63fa26114a32cb9297cb744af9ebedc25cf2bc9`
- 变更：`net/bridge/netfilter/ebtables.c` 的 `compat_copy_entries()` 局部结构
  `data[]` 由 `__aligned(__alignof__(struct compat_ebt_replace))` 改为
  `__aligned(__alignof__(struct ebt_entry_match))`。
- 理由：RouterOS 7.26 arm64 携带 32 位 ARM（AAPCS）用户态，其 `ebt_entry_match`
  头部为 0x28 B、`match_size` 在 +0x20，而通用 x86-32 compat 模型为 0x24；
  官方 5.6.3 `ebtables.ko` 的 `compat_do_ebt_set_ctl`/`compat_copy_entries` REA 确认 0x28/0x20。
  对齐后 `ebt_compat_entry_padsize()` 为 0，vendor 规则 1:1 转换。
- 验证：Boot #55 数据面 ebtables filter/nat 56/56 PASS；ebtables.ko 钉为
  `1592813b52ba7acf0ee114cc038272ff04e37986554760a865c49c6ec833c3cc`/326,832 B。
- 回滚：`patch -p1 -R < this file`。

## 5. IT-BR-02：compact link 通知（`patches/0001-ros-compact-link-notify.patch`）

- patch sha256：`603e548e42a5baa91a085892b548e3dde3c7a514daa84dda9935280736a8be38`
- 变更：`net/core/rtnetlink.c:rtmsg_ifinfo_build_skb()` 的 `ext_filter_mask`
  由 `0` 改为 `0x80000000u`，使 RTM_NEWLINK/RTM_DELLINK 通知与官方 5.6.3 一样
  发送 compact link 记录（156 B 私有布局）。
- 证据与影响面：见设计文档 §2.2.0；QEMU V0/V1/V2×5/V4/V5 与 Boot #42 板级 PASS。
- 应用：在 0001 之后。

## 6. bonding 对齐（build-time，非树内）

`wp12c19r_bond_enslave_align.patch`（`177dfc0a…`）把 stock 6.18 的
`bond_enslave` IFF_UP→`-EPERM` 改为官方 5.6.3 的 `dev_close(slave_dev)`。
`wp12c19t_bond_release_reopen_align.patch`（`3d7718bc…`）在
`__bond_release_one()` 中快照并在释放后恢复从设备 IFF_UP（D-3）。

两个补丁**不进入内核树**，只在构建 patched `bonding.ko` 时临时应用并回滚：

```bash
cp $K/Module.symvers /tmp/Module.symvers.bak      # 保护基线 b2d2f7c8…
cd $K
patch -p1 < <repo>/kernel/patches/wp12c19r_bond_enslave_align.patch
patch -p1 < <repo>/kernel/patches/wp12c19t_bond_release_reopen_align.patch
make -C $K M=$K/drivers/net/bonding ARCH=arm64 \
     CROSS_COMPILE=aarch64-openwrt-linux-musl- modules
# drivers/net/bonding/bonding.ko
# sha256 f684d450bb3f2853adb200fbb96e25c0836951f2f418972beafa527fbd372dac / 1,280,216 B
patch -R -p1 < <repo>/kernel/patches/wp12c19t_bond_release_reopen_align.patch
patch -R -p1 < <repo>/kernel/patches/wp12c19r_bond_enslave_align.patch
cp /tmp/Module.symvers.bak $K/Module.symvers
```

> 单模块 / in-tree modpost 必须“先备份、后恢复” `Module.symvers`，构建后复核
> `b2d2f7c8…`。旧基线 `8d6da9db…` 与 `#146` 基线 `00124fcf…` 仅作历史对照。

## 7. bridge2 sentinel 补丁的去向

原 `patches/0003-ros-bridge2-switch-group-16bit-sentinel.patch`（`0defc0b7…`，
改 `net/bridge/ctl.h`/`br_private.h`）已按 2026-12-05 主代理裁定**随 bridge2 迁至
`opros_fwdfast/modules/bridge2/patches/`**，且语义已折叠进模块源码：

- `modules/bridge2/ctl.h`：`#define BR_NOSWITCH 0xffff`
- `modules/bridge2/br_private.h`：`u16 switch_group;`

内核树在 `CONFIG_BRIDGE=n` 下不再编译 `net/bridge`，该补丁不再需要应用；保留原件
仅作 provenance。bridge2 的 6.18 源码基线与 vendor 增量见
`opros_fwdfast/modules/bridge2/`（及 `baseline/` 历史基线）。

## 8. 配置

| 文件 | 用途 |
|---|---|
| `config/xg-040g-md-realdev-k149.config` | **权威 defconfig = #149 晋级态**（`0e24335f…`）：#147 + `CONFIG_BRIDGE_NETFILTER=y`/`NETFILTER_XT_MATCH_PHYSDEV=y` 两行 |
| `config/xg-040g-md-realdev.config` | #147 历史 defconfig（`3751ad06…`）：`CONFIG_BRIDGE=n`、`CONFIG_MACSEC=m` |
| `config/xg-040g-md-realdev-bridge2-module.config` | #146 快照（`25e57caa…`；MACSEC 未开，仅历史对照） |
| `config/wp12s11r7_bridge_n.diff` | `CONFIG_BRIDGE=n` 的 34 行级联变更证据 |

应用：

```bash
cp <repo>/kernel/config/xg-040g-md-realdev-k149.config .config
```

`#149` 相对 `#147` 的配置差异仅 2 行（`CONFIG_BRIDGE_NETFILTER=y`、
`NETFILTER_XT_MATCH_PHYSDEV=y`），配合 `0005` 在 `CONFIG_BRIDGE=n` 下构建
`bridge2_netfilter.ko`/`xt_physdev.ko`。`#147` 相对 `#146` 的唯一差异是
`CONFIG_MACSEC=m`（标准 MKA 互通所需；`macsec.ko` #149 = `dac722de…`/455,920 B）。
`CONFIG_BRIDGE=n` 的级联关闭与 Kconfig 可见化（0004/0005）必须成对使用。

## 9. 应用顺序（与 opros_build runbook 一致）

```bash
# 1) PONWRT 树补丁（opros_dev/upstream/ponwrt/patches/0001-…）
cd <PONWRT> && git apply --check ... && git apply ...
# 2) PONWRT 构建 → build_dir 内核树 K
# 3) 平台内核 delta
cd $K
patch -p1 -E < <repo>/kernel/patches/0001-xg040g-md-realdev-vs-ponwrt.patch   # reduced
patch -p1    < <repo>/kernel/patches/0001-ros-compact-link-notify.patch
patch -p1    < <repo>/kernel/patches/0002-ros-ppp-siocgpppstats-44b.patch     # K1
patch -p1    < <repo>/kernel/patches/0004-kconfig-bridge2-module-deps.patch
patch -p1    < <repo>/kernel/patches/0005-kconfig-bridge-netfilter-without-bridge.patch
patch -p1    < <repo>/kernel/patches/0006-ebtables-compat-arm32-mwt-align.patch
cp <repo>/kernel/config/xg-040g-md-realdev-k149.config .config   # #149 晋级态
# 4) make ARCH=arm64 CROSS_COMPILE=aarch64-openwrt-linux-musl- Image.gz modules
# 5) bonding.ko build-time（§6）
```

> 不再应用 `0003` sentinel：它已随 bridge2 模块化（§7）。

## 10. 待证 / 遗留

1. reduced 主补丁的功能等价性以“`CONFIG_BRIDGE=n` 下 net/bridge 不参与编译”为论证；
   本波只做 dry-run，未做整内核重建比对。
2. `#149`/`#147` 的逐字节复现受 `.version`（构建计数器自增）与 UTS 时间戳影响；生产验收以
   保存的 artifact 为准。
3. `bridge2.ko` 的 `version=2.3`/`intree=Y` modinfo 缺失、3 个 MikroTik 私有 helper
   的精确 ABI 等 S-1 偏差见 `opros_fwdfast/docs/campaign/bridge2_fidelity/`。
4. `bridge2_netfilter` 已在 wp12s11r14 移植到 `opros_fwdfast/modules/bridge2_netfilter/`；
   #149 Boot #55 真机数据面 56/56 PASS（含桥 iptables/xt_physdev/ebtables），
   证据见 `opros_build/docs/board/reports/board36_wp12s11r14_wave5b/`。
5. `#147` 的 3 条 macsec 新导出（`macsec_get_real_dev` 等）已登记在 symvers 基线，
   不影响既有模块 CRC。

## 6. 内核 #150（2026-12-10 W-INTEG GAP-FIX 集成）

- 口径：**#150 = #149 源码 + 补丁 0007–0010 + `config/xg-040g-md-realdev-k150.config`**；
  工具链 `toolchain-15f71509c9`（与 #149 现行 `.config` 的 `CONFIG_CC_VERSION_TEXT` 一致）。
- 补丁：
  - `0007-roscompat-arpn-pneigh.patch`：G17 `/proc/net/arpn` pneigh（0x80）行修复（roscompat 源树，S-1 程序）。
  - `0008-rhlp-auto-helper-assign.patch`：按 tuple 自动 conntrack helper 分配（官方 7.26beta7 默认 1）。
  - `0009-appmark-destroy-conntrack-hook.patch`：appmark conntrack 销毁钩子（connlimit → appmark → trafflow 次序）。
  - `0010-acct-default-official-parity.patch`：`nf_ct_acct` 默认 true。依据：官方 vmlinux `Image726.elf`
    （sha256 `2c79f464…`）REA 反编译 `nf_conntrack_init_net` 调用链（入口 `0x666b28`，evidence
    `ev_5b926e72…`）定位 `nf_conntrack_acct_pernet_init` `0x66dec0`：`ldrb w1,[x1,#3092]`
    （VA `0xa0ec14` = **0x01**）、`str w1,[x0,#3272]`（`net->ct.sysctl_acct`，net+0xcc8）。
    上游 5.6.3 GPL 源为 false、官方二进制为 true，按 R-01 取二进制。
- 身份（ax3lab，同工具链/配置/路径复现）：
  - `Image.gz` sha256 `d1c0de6a76169e263e39bed5274f6f51be3a19871992af4b5c14b2c79d61e8cf` / 17,088,567 B
  - `Image` sha256 `eee8c020a5d9aa096f816a8cc9304d413c59ec7082d2a34f62c3c5c90d9301e8`
  - `vmlinux` sha256 `45e452510eb390582361a34f8532122ea3b7745e07273ffca06c7e540fe45c32`
  - `System.map` sha256 `da7f6ac4b791efc4d8339ca5ee625094ad7eaf5bd70e4c672a3f4f3d0eca2fd8`
  - `Module.symvers` sha256 `d2af9a22e33ced2d2ba1e5b3e7fd20851feff35819e6df5268ed16b4cd196530`（#150 全量构建后与 acct 重链均未变）
  - `.config` sha256 `ebc22197ec9d3fd758ae716f1cdf6891e3db7d5b366e6c28d8d7af78daaacd66`；相对 #149 仅 R-02 必要并集（14 直写 + 9 隐含）。
  - banner `#150 SMP Thu Dec 10 18:27:02 CST 2026`（构建时 `KBUILD_BUILD_VERSION=150`）。
- **ABI 重要事实**：`CONFIG_NF_CONNTRACK_PPTP=m` select `CONFIG_NF_CT_PROTO_GRE=y`，后者在
  `struct nf_ip_net`（`struct netns_ct` 内）新增 `struct nf_gre_net gre`，使 `sizeof(struct netns_ct)`
  128→152 B、`offsetof(struct net, gen)` 3032→3056（`net_generic` 受影响）。因此 **#149 时代构建的
  所有 OOT 模块必须按 #150 重建**（W-INTEG 已全量重建 34 个 OOT + 17 ebtables + 4 PON）。
  RHLP 报告“struct net 布局不变”的结论仅对 RHLP 补丁本身成立；W-NF 配置并集引入了该 24 B 偏移，
  已由 DWARF（build149/build150 vmlinux `struct net` 成员偏移）与 QEMU 早期崩溃（旧 ebtables）双向证实。

## 7. 内核 #151（2026-12-10 IFACE-STATUS-FIX：ethtool 5.6.3 方言兼容）

- 口径：**#151 = #150 源码 + 补丁 `0011-ethtool-56-link-ksettings-compat.patch`**；配置与 #150
  逐字节相同（`ebc22197…`，无 config delta）；工具链 `toolchain-15f71509c9`。
- 背景（R-01/REA）：官方 RouterOS 7.26beta7 `net` 按 Linux v5.6.3 方言单次调用
  `ETHTOOL_GLINKSETTINGS`，`link_mode_masks_nwords` 硬编码 **3**（REA net `FUN_00041dd0@0x41dd0`
  L425-427、`FUN_00043d08@0x43d08` L129-135；解析 `FUN_0003fe14@0x3fe14` L39/49/55-62/132/134，
  supported=+0x30、advertising=+0x3c、lp_advertising=+0x48）。v5.6.3 `__ETHTOOL_LINK_MODE_MASK_NBITS=74`
  → NU32=3，应答 = 0x30 基座 + 3×3 字掩码 = **0x54 B**（`/home/free/ros-work/linux-5.6.3` 源码核对）。
  6.18 NBITS=121 → NU32=4，在调用驱动前拒绝，回 `nwords=-4` + 清零基座，net 读 speed=0 后丢弃
  Rate/Full Duplex（6 口全部受影响）。
- 补丁行为：仅 `nwords==3` 时进入 5.6.3 兼容分支——调用驱动、回 0x30 基座 + 三组 3 字掩码，
  第三字按 v5.6.3 位宽 74 清尾（bit 74..95 置零）；`nwords==4` 现代路径零改动，其他 nwords 仍走
  现代负值握手。`compiletime_assert(sizeof(ethtool_link_usettings_56)==0x54)` 固化布局。
  独立 patch sha256 `44cb636145dc7ee152ec03498664ef5db10c1d45282e130fda22d5ecc7433613`，
  正/反 `patch -p1` 均逐字节还原（可回退）。
- 身份（ax3lab，同工具链/配置/路径复现）：
  - `Image.gz` sha256 `f2bfb3954bd9143f6417cc95068a4f6119e0d91b3dbaa6fb2a98cd2fd41c3063` / 17,089,046 B
  - `Image` sha256 `66794e7d8dac657978dc341e3b3ce5be374e295803ef1b783315502d9a3b29ed`
  - `vmlinux` sha256 `db1e498fe70364ad4745dfaf440bfa32a56e0902553a3c12dee83e85d87a1bba`
  - `System.map` sha256 `2d360e848a0cb8c982adaba0c722fb23e260b02429cbd935271ca9093355d87a`
  - `Module.symvers` sha256 `d2af9a22e33ced2d2ba1e5b3e7fd20851feff35819e6df5268ed16b4cd196530`
    （与 #150 逐字节相同；F1 不改变任何导出符号）
  - `.config` sha256 `ebc22197ec9d3fd758ae716f1cdf6891e3db7d5b366e6c28d8d7af78daaacd66`（= #150）
  - banner `#151 SMP Thu Dec 10 23:32:22 CST 2026`（`build151/.version` 由 #150 的 150 自增）。
- 验证：QEMU（S-5）正/负对照通过（#151：nwords=3→3/speed=10000/duplex=1/bit74 清零/0x54 哨兵干净，
  nwords=0→-4，nwords=4→4；#150：nwords=3→-4/零基座/掩码区未触碰）；Boot #82 官方 CLI 显示
  ether2 10Gbps/full、ether3/lan2/lan3/lan4 1Gbps/full。详见
  `opros_build/docs/campaign/iface_status_fix_20261210/`。

## 8. 内核 #153（2026-12-11 NETFIX-MECH 配置并集）

- 口径：**#153 = #152 源码 + 补丁 `0015-netfix-config-union.patch` + `config/xg-040g-md-realdev-k153.config`**；
  本波为纯配置并集，内核源码零改动（模块侧改动见 `opros_dev/modules/en7581_fp/en7581_dp.c` 的 GDM pause ethtool）。
- 背景（S-15；seed REA `XG040G-NET-SEED-REA`）：官方 net 模块表 T2（`0x1d2cb0`）按名请求
  `kernel/net/sched/sch_codel.ko`、`kernel/net/netfilter/xt_tcpmss.ko`、`xt_helper.ko`、
  `xt_realm.ko`、`kernel/net/ipv6/netfilter/ip6t_NPT.ko`；我方对应符号均为 n。
- 配置并集（5 项，均 `=m`）：`NET_SCH_CODEL`、`NETFILTER_XT_MATCH_TCPMSS`、
  `NETFILTER_XT_MATCH_HELPER`、`NETFILTER_XT_MATCH_REALM`、`IP6_NF_TARGET_NPT`。
  `NET_SCH_FQ_CODEL=y`、`NET_SCH_CAKE=m` 保持不变（无 delta）。
- 补丁 0015（`17f01c7dd9beb9af21a593dd7166efd0d0d8ade17b1fa24f34561ec270d3e3f5`）：
  k150 → k153 的 5 符号统一 diff；应用到 k150 副本逐字节得到 k153 配置（`8f29086d…`），
  可 `patch -p1 -R` 回退。
- 身份（ax3lab，同工具链/路径复现）：
  - `Image.gz` sha256 `c898f2708ffc36f0dbc771f2bbb960f26c48ba77b712b3fa48f087ba4c5f3821` / 17,092,557 B
  - `Image` sha256 `25eb3e1223b5d15b8b924a19a29674096c3f3146e114ff760b92ca62eb927ae1`
  - `vmlinux` sha256 `f2bc4e15e0c06a518f43b16f3b0a9e3056ba9964ad8277efe1991179a4be4f55`
  - `System.map` sha256 `43d5d9669072f63ecfb7597b718e6fbc1e053cb1774ef3f87de77a4b26ee2fb0`
  - `Module.symvers` sha256 `d2af9a22e33ced2d2ba1e5b3e7fd20851feff35819e6df5268ed16b4cd196530`（零变化，OOT 集兼容）
  - `.config` sha256 `8f29086d060c9d344bd19fc7f9e16294963c2e05920036fd2570cdb86c1a9150`
  - banner `#153 SMP Fri Dec 11 17:02:02 CST 2026`（`KBUILD_BUILD_VERSION=153`）
- 依据：`opros_build/docs/campaign/netfix_mech_20261211/`（报告、QEMU 证据、可复现 initrd 装配脚本）。

## 9. 内核 #154（2026-12-11 IPsec xfrm 官方属性 ABI 修复）

- 口径：**#154 = NETFIX #153 配置 + 补丁 0016-xfrm-official-attr-abi.patch**；源码基
  linux-6.18.60-151-src（#152 源码，NETFIX 未改内核源码），配置
  config/xg-040g-md-realdev-k153.config（8f29086d，与 #153 逐字节相同）；工具链
  aarch64-openwrt-linux-musl-gcc 14.4.0 toolchain-15f71509c9。
- 依据（R-01/S-10）：官方 5.6.3-mtk GPL 树 include/uapi/linux/xfrm.h 将
  xfrm_address_t 标 packed、xfrm_usersa_info/xfrm_userpolicy_info 标 aligned(8)；
  32 位 ipsec 守护进程实测报文 XFRMA_TMPL 的 saddr 在偏移 26（mainline 28），
  XFRMA_ENCAP 载荷 22 B（mainline 24）。官方内核即以该布局收发。
- 补丁行为（net/xfrm/xfrm_user.c）：compat(32 位) 发送者的 XFRMA_TMPL 就地规范化
  saddr 26->28（64 B/条，长度不变）；XFRMA_ENCAP 双布局接受（22 vendor / 24 mainline）
  并在消费侧转换；compat 发送者的 GETPOLICY/DELPOLICY 在 nlmsg_len >= 184 时以
  sizeof(xfrm_userpolicy_info)(168) 为 hdrlen 解析，消除 104 B 误解析告警（handler
  读取的前 64 字节语义不变）。
- 身份（ax3lab，同工具链/配置）：Image.gz d3c4a55c…（17,094,604 B）、Image b16d9089…、
  vmlinux 9627be28…、System.map 34e7801a…、.config 8f29086d…；banner
  "#154 SMP Fri Dec 11 17:34:23 CST 2026"；独立 patch sha256 33d80035…。
- 验证：QEMU 双实例（S-5）隧道双向 ping 0% 丢包、双向 ESP SA SEEN-TRAFFIC
  （336 B/6 包，两端一致）、内核 0 条 netlink leftover；transport 策略回归 216 B/6 包、
  0% 丢包；负对照（#152 源码+诊断 #900）100% 丢包、单向计数、3x104 B leftover。
  报告 docs/campaign/ipsec_xfrm_20261211/ipsec_xfrm_20261211.md。
- 应用/回退：patch -p1 < 0016-…（dry-run rc=0）；patch -p1 -R 回退。
