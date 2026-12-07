# 内核 #149 构建与 QEMU 冒烟报告（Wave 2-D1）

- 日期：2026-12-07
- 性质：**构建 + QEMU 冒烟**（不实施 bridge2_netfilter、不改冻结模块源码、不开板、不做生产 FIT）
- 编号：**#149**（`$K/.version` 实读 147；构建前确认无任何 #149 占位；见 §1）
- 判定：**K149-READY**（内核 #149 构建成功、配置 delta 完全记账、交付模块全量重建并哈希、QEMU 冒烟 PASS）
- 生产树 `$K`：**构建前后逐字节一致**（§10），生产身份仍为 #147（`Image.gz 1d9d8c86…`）

---

## 0. 结论速览

| 项 | 结果 | 关键哈希 |
|---|---|---|
| 内核 #149 | `make Image.gz modules` RC=0，banner `#149`，耗时 5m42s | `Image.gz 5402b2ba…`、`Image 86f50f84…` |
| 配置 delta | 相对 #147 defconfig **仅 2 行新增**，无其它漂移 | `.config 0e24335f…`、delta `3c4e30e4…` |
| Kconfig 放宽补丁 | 2 处、独立可回滚补丁文件 | `2ac07b9b…`（staging 内） |
| Module.symvers | **与 #147 生产基线逐字节相同**（导出面零变化） | `b2d2f7c8…` |
| skb_ext 槽位 | `SKB_EXT_BRIDGE_NF=0`、`SKB_EXT_SEC_PATH=1`（编译期断言通过） | probe ko `ba662fbb…` |
| 交付模块 | 外部 12 件 + 内核内建 11 件 + ebtables 三件全量重建并登记 | manifest（§7） |
| QEMU 冒烟 | 19 模块按既定顺序装载、0 符号错误、桥转发 4/4 PASS | 日志 `8a6abcd5…`/`18a9fcaa…`/`36b39330…` |
| `$K` 不变 | 关键文件与抽样文件哈希、文件数 104463 全部一致 | §10 |

---

## 1. 编号与基线

- `$K/.version` 构建前为 `147`（4 B，sha256 `5c862790…`）；未发现任何 #149 占位（staging 全量 grep 无命中）。
- 内核编号机制：`scripts/build-version` 在最终链接时读取 `$(objtree)/.version` 并 +1，写入 linux_banner（`#N`）；**uname release 与 vermagic 恒为 `6.18.60`**，编号只体现在 banner/`UTS_VERSION`。
- 故在 scratch O= 目录预置 `.version=148`，构建后自动步进为 **149**：`build149/.version=149`、`include/generated/utsversion.h` = `#149 SMP Mon Dec  7 10:11:46 CST 2026`；`Image` 内 `Linux version 6.18.60 … #149`。未复用 #148（弃用实验记录保持不复用）。

---

## 2. 构建方法（scratch，绝对路径）

- 源码副本：`/home/free/xg-040g-md/fwdfast_rea/work/kernel149/linux-6.18.60-149-src`
  - 由 `$K` 经 `rsync -a` 完整复制（2.9 GB，文件数 104463）；复制后抽样哈希与 `$K` 一致；随后 `make ARCH=arm64 mrproper` 清空 in-tree 产物。
- O= 构建目录：`/home/free/xg-040g-md/fwdfast_rea/work/kernel149/build149`
- 工具链：`/home/free/xg-040g-md/src/ponwrt/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.4.0_musl`（`aarch64-openwrt-linux-musl-`，GCC 14.4.0）
- 命令（单次调用，保证 utsversion 只步进一次）：
  `make O=build149 ARCH=arm64 CROSS_COMPILE=aarch64-openwrt-linux-musl- -j8 Image.gz modules`
- 结果：RC=0；`Image.gz`、`Image`、`vmlinux`、全部 104 个 `=m` 符号（125 个 .ko，与 #147 树内 .ko 数一致）产出。构建日志：`/home/free/xg-040g-md/fwdfast_rea/work/kernel149/build149.log`。

---

## 3. 配置记账（完整 delta，无遗漏）

- 基线 = `git/opros_dev/kernel/config/xg-040g-md-realdev.config`，sha256 `3751ad06…`，与 `$K/.config` **逐字节相同**（即 #147 defconfig）。
- 操作：复制为 `build149/.config` → `scripts/config --enable BRIDGE_NETFILTER --module NETFILTER_XT_MATCH_PHYSDEV` → `olddefconfig`。
- `olddefconfig` 后与基线全量 diff（`config_delta_vs_147.diff`，sha256 `3c4e30e4…`）**仅有 2 行**：

```
+CONFIG_BRIDGE_NETFILTER=y
+CONFIG_NETFILTER_XT_MATCH_PHYSDEV=m
```

- 无任何其它有意/无意 delta；`CONFIG_SKB_EXTENSIONS=y`、`CONFIG_NETFILTER_FAMILY_BRIDGE=y` 基线本已存在，未变。
- 构建后 `build149/.config` sha256 `0e24335f…`（134,188 B；构建期 syncconfig 仅重写注释/排序，与基线 diff 仍为上述 2 行）。
- 说明：`CONFIG_BRIDGE_NETFILTER=y` 时 `net/Makefile` 仍以 `CONFIG_BRIDGE` 为条件进入 `net/bridge/`，而 `CONFIG_BRIDGE=n`，因此**不会构建任何 in-tree br_netfilter 对象**（不会与 bridge2_netfilter 重复/抢先注册），只激活 skb_ext 槽位。已核对 `net/Makefile:25`。

---

## 4. Kconfig 放宽补丁（独立、可回滚）

- 文件：`/home/free/xg-040g-md/fwdfast_rea/work/fwdfast_kmod/realdevice_merge/staging/wp12/bridge2_netfilter/patches/kernel149-kconfig-bridge-netfilter-relax.patch`
- sha256：`2ac07b9b2aefb9a013b54508b19e6a0bbae5768fa1eba3d7291c10552d164485`
- 内容（仅 2 处）：
  1. `net/Kconfig` `BRIDGE_NETFILTER`：删除 `depends on BRIDGE`（保留 `NETFILTER && INET`、`NETFILTER_ADVANCED`、selects）。
  2. `net/netfilter/Kconfig` `NETFILTER_XT_MATCH_PHYSDEV`：`depends on BRIDGE && BRIDGE_NETFILTER` → `depends on BRIDGE_NETFILTER`。
- 应用范围：**仅 scratch 源树**（`linux-6.18.60-149-src`）；$K 的 `net/Kconfig`（`cc831c4a…`）与 `net/netfilter/Kconfig`（`554ada6a…`）与 pristine 原始文件逐字节一致（§10）。
- 回滚：在 scratch 树执行 `patch -p1 -R < 上述补丁`（已在 scratch 树做过 `--dry-run` 校验，两文件均可逆）；或删除 scratch 树重建。
- 验证：`arch/arm64/configs` 无改动；`olddefconfig` RC=0；补丁只影响可见性，不改变任何已选符号语义。

---

## 5. 内核产物哈希与 banner

| 产物 | 大小 (B) | sha256 |
|---|---:|---|
| `build149/arch/arm64/boot/Image.gz` | 17,088,104 | `5402b2baef0a377be21e0d56fc92d52a3ca6ef359882dc9f3978b6ee91f651ea` |
| `build149/arch/arm64/boot/Image` | 41,879,560 | `86f50f847b249020e0c4f90ff3ee27f463531ccb90bca92f963059f3946748e8` |
| `build149/Module.symvers` | 565,219 | `b2d2f7c81da1dc42e8ec57c07081a56504f136dcf1211a874a24f853e3b2754b` |
| `build149/.config` | 134,188 | `0e24335f99e5b4e3c76962b1022ff535640b03cfb6aced24eb2f67d60090bc78` |

- banner：`Linux version 6.18.60 (free@ubuntu) (aarch64-openwrt-linux-musl-gcc … 14.4.0 …) #149 SMP Mon Dec  7 10:11:46 CST 2026`
- **重要**：#149 的 `Module.symvers` 与 #147 生产基线 `b2d2f7c8…` **逐字节相同**。原因：`CONFIG_MODVERSIONS=n`、`CONFIG_BRIDGE=n` 下 net/bridge 不参与构建，导出面未变。即 #149 相对 #147 的外包模块符号解析面零变化；唯一的运行期 ABI 变化是 skb_ext id 位移（§6）。
- 生产文件未被写：`$K/Module.symvers` 仍为 `b2d2f7c8…`。

---

## 6. skb_ext 槽位验证（本波关键门槛）

- 源码枚举：scratch 树 `include/linux/skbuff.h:4936-4953`：
  `#ifdef CONFIG_SKB_EXTENSIONS` → `enum skb_ext_id { #if IS_ENABLED(CONFIG_BRIDGE_NETFILTER) SKB_EXT_BRIDGE_NF, #endif #ifdef CONFIG_XFRM SKB_EXT_SEC_PATH, … }`
- 构建产物：`build149/include/generated/autoconf.h:1027` `#define CONFIG_BRIDGE_NETFILTER 1`；`:284` `#define CONFIG_SKB_EXTENSIONS 1`；`.config` `CONFIG_XFRM=y`。
- **编译期断言证据**：`modsrc/skbext_probe/skbext_probe.c` 含
  `_Static_assert(SKB_EXT_BRIDGE_NF == 0, …); _Static_assert(SKB_EXT_SEC_PATH == 1, …);`
  以 #149 O= 树构建 **RC=0**（`buildmod_skbext_probe.log`），产物 `skbext_probe.ko` sha256 `ba662fbb…`。
- 结论：`SKB_EXT_BRIDGE_NF` 取得 **id 0**；XFRM 的 `SKB_EXT_SEC_PATH` 顺延为 **id 1**，二者各自保有独立槽位；内核内建 XFRM/TC/MPTCP 等与 #149 同步重建，一致。
- 该断言同时证明：按"桥扩展=0"编译的 bridge2_netfilter 装载到 #149 不会落到 XFRM 槽（#147 上会内存破坏的风险已消除）。

---

## 7. 模块重建清单（全量、带哈希）

完整机器可读清单：`.../staging/wp12/bridge2_netfilter/kernel149_module_manifest_20261207.txt`（sha256 `14db6a06…`）。
源码快照：`work/kernel149/modsrc`（140 个 .c/.h/Makefile/Kbuild，`modsrc_SHA256SUMS` sha256 `032886bb…`）；**未改动 $R 任何源码**（bridge2 的 Makefile 链接行补丁仅存在于 scratch 副本，§8）。

### 7.1 外部模块（$R canonical 11 件 + portinfo 1 件 = 12 件）

| 模块 | 大小 (B) | sha256 |
|---|---:|---|
| packet_hook.ko | 1,309,512 | `10d7909bd17cda1fcb313991a52434121c80fc67341ef7b96e1f8aa86d184fd7` |
| phy_helper.ko | 744,856 | `0a2ba9f9ca834a7282ad030a89c15ffb679fc2c23e54f918fcd8789e5cce4a21` |
| switch.ko（switch_work_c6） | 549,736 | `eb1b254aabbe280f2038ec618b2f78c1faacd682a1da6af2d0fc0c9c3c63be2d` |
| bridge2.ko | 3,282,264 | `a1234cfa1ce1325398bca9f8e26b03863e293d165a2167a7eaf89a27cde70753` |
| en7581_fp.ko（en7581_fp_work_lag） | 1,360,416 | `5718d9c4432f1ab9d2e3738d346962ea751f24326173ec2b5592de0d95a52091` |
| xt_misc.ko | 147,168 | `d19049e7d84176912608fad9d9fb7ca5b76f56681e6de15aee1419e01c5646ff` |
| cls_linear.ko | 132,688 | `36a69be9c70e4fc69c1fad305870589290834735724fbb36846398097b93b2e1` |
| cls_fw.ko | 117,696 | `1c089aba74e93b971966364a6d9ebb55196ec8d307c18da34000820e4aa1bba8` |
| imq.ko | 104,304 | `033a58c3d7b473f98373b46b9f50dd1b8daac68cd470099f258800e95d7a3b60` |
| mesh.ko | 321,248 | `10eb30b5501b28f4aa3dcc56909b4f141bfbef83b45235f128f58ebc0f49d80c` |
| ovpn.ko | 511,840 | `32b82f5f3e714bf08ec73218a8c00b0aa056609767b9d66f8c54abad24cecd9e` |
| portinfo（portinfo_eth5.ko，交付名 portinfo.ko） | 101,968 | `ed8b6625526a6894d33ea654ef0260ca6c918a76ddf4d2262a01e79390ed4e4f` |

构建顺序（满足符号依赖）：packet_hook → phy_helper → cls_linear → cls_fw → xt_misc → imq → switch → bridge2 → en7581_fp → mesh → ovpn → portinfo；`KBUILD_EXTRA_SYMBOLS` 按既有 build_all.sh 语义传入（switch: packet_hook+phy_helper；bridge2: switch+packet_hook；en7581_fp: switch+phy_helper+packet_hook；imq: cls_fw+cls_linear；mesh: packet_hook）。全部 modpost 无 `undefined!`/ERROR（`buildmod_*.log`）。

### 7.2 内核内建 `=m` 模块（#149 构建直接产出，11 件）

| 模块 | 大小 (B) | sha256 |
|---|---:|---|
| air_en8811h.ko | 110,720 | `40d6485cf9ab3770391307e538d9865bb9147731cdf87f0793aceb7526145ca7` |
| ipip.ko | 119,296 | `3467c6a54b6e47557ce1463aeab05a259871787cd6ef1939425ac86ea20cc0bf` |
| sit.ko | 268,096 | `c251425e1f92cf5aa112447dc9075186984c48dfdadfd4a3184ac4248bb12a3c` |
| ip6_tunnel.ko | 360,600 | `ab4590b78b2de6598412b43c12f5fdcc8539ba140287b7666172ee13394a1814` |
| ip6_gre.ko | 312,504 | `09f3de3c78b16131c8e876b2dd389ee01d2903792eadb7dbbe0c78301d5457eb` |
| sch_htb.ko | 244,120 | `90b9bd423fd28dca8e81750227ceee4f9b94a1de72472c13bc49ed69ba313f78` |
| macsec.ko | 455,920 | `dac722de03f66112e4feee7ba7d3930fd00319541a105bbde1a27d7cc80ea822` |
| ppp_generic.ko | 558,360 | `912134929a6c73fed4e577dca6b76e984c8896b30109a61d193c7ccc78195bf1` |
| bonding.ko | 1,282,456 | `f063fdd3609403f8dfec722fce2abb61cd216f173ba89b0c858a5689cb27d950` |
| tun.ko（**冒烟脚手架**） | 563,488 | `8f7d2815dea695201f2120999a2076924882dbe3993a6fc7c2959b58929e0564` |
| xt_physdev.ko（后续波配套，已可用） | 52,128 | `ca0ae9f88773e99d072ecea037aa8a2906c67cc0b9f59740dfa146d1d8f02573` |

### 7.3 ebtables 三件（in-tree 源码 + 命令行配置覆盖；`.config` 不变）

| 模块 | 大小 (B) | sha256 |
|---|---:|---|
| ebtables.ko | 327,352 | `332834e5cddbca9022fdee34c7bba35d7ecb40b160a25bf4ee1d38adaf1afa2a` |
| ebtable_filter.ko | 47,768 | `719b5f83c6a00ecb1e0d377f3ed6e456ac4072f431c0aab7de6494e09296be35` |
| ebtable_nat.ko | 47,664 | `1da822e66f03513ec00472e9c07e4b0a8f8d504d62652fd4f2ae8b0c480d3f5d` |

说明：#147 配置已随 bridge2 模块化删除 `CONFIG_BRIDGE`/`CONFIG_BRIDGE_EBT_*`，ebtables 三件在 #149 配置下不可由 Kconfig 选出（交付件为 #142 期预编译）。本波以 `M=$SRC/net/bridge/netfilter` + 命令行覆盖 `CONFIG_BRIDGE_NF_EBTABLES_LEGACY=m CONFIG_BRIDGE_EBT_T_FILTER=m CONFIG_BRIDGE_EBT_T_NAT=m CONFIG_NF_CONNTRACK_BRIDGE=n` + `KCFLAGS=-DCONFIG_BRIDGE=1 …` 重建成功，**不改变 .config**；QEMU 实测三件装载、ebtables 引用计数 2（filter/nat）。其"canonical 构建方式"留待后续波裁定（待证，§13）。

---

## 8. bridge2 构建说明（重要、可回退）

- 本波按指令构建 **当前 bridge2 源码（未含后续 vendor 扩展 D-A/D-B/D-C）**，但 #149 的 `CONFIG_BRIDGE_NETFILTER=y` 使 `br.c`/`br_device.c` 的 `IS_ENABLED` 分支编译出对 `br_nf_core_init()`/`br_netfilter_rtable_init()` 的调用，而 `br_nf_core.o` 不在当前 `bridge2-y` 中 → 链接必然缺符号。
- 处理：仅在 scratch 副本 `modsrc/bridge2/Makefile` 增加一行 `bridge2-y += br_nf_core.o`（+2 行注释）。这是 recon §Q5 明列的 bridge2 冻结豁免最小项，不涉及任何 vendor 行为补丁。
  - 补丁：`work/kernel149/patch_bridge2_makefile_k149.diff`，sha256 `769559276bc747d6c72576446b11cf8fa5169b0c106d91d0e547015f18803245`；改后 Makefile sha256 `750316b909bd850bb41bc467b97b7e31f1e5a12c3d0d76cee029eb8528372c3e`。
- 结果：`bridge2.ko` `a1234cfa…`，导出 21 项不变，`br_nf_core_init`/`br_netfilter_rtable_init` 均为模块内定义；`vermagic=6.18.60`。
- 定稿时（10:33）观察：另一 agent 已在 canonical `$R/bridge2/Makefile` 落盘**等价的条件链接补丁**（`bridge2-$(subst m,y,$(CONFIG_BRIDGE_NETFILTER)) += br_nf_core.o`；该文件 sha256 `4d49966b…`；staging `patches/0001-bridge2-link-br_nf_core-when-CONFIG_BRIDGE_NETFILTER.patch`）。在 #149（`=y`）下与本波 scratch 无条件链接的命令行、目标文件顺序完全等价；**后续波应以 canonical 补丁为准**，本波 scratch diff 仅作回退/对照。
- 载序：官方 bridge2 链接期导入 switch.ko 两个符号（`switch_sched_mc_flood_update`/`per_cpu_xmit_switched`）；我方当前源码该调用仍为 TODO（S1-WP12S11R7-BR2-06），本件不含 switch 导入，但**装载顺序仍保持 packet_hook → phy_helper → switch → bridge2**（§9 实测 /proc/modules 顺序即 LIFO 验证通过）。

---

## 9. QEMU 冒烟（自有实例、自有端口；已停止）

- 环境：`qemu-system-aarch64 -M virt -cpu cortex-a53 -m 2048 -smp 2`；DTB `virt-qemu-2g2c.dtb`（`7c1859f6…`）；官方 7.26beta7 用户态 initrd 变体。
- 启动器：`work/kernel149/qemu/k149_run.sh`（sha256 `a8fe594c…`）；端口 **19980/19981/19983/19984/19922**（与其它 agent 的 18xxx/19xxx 实例不重叠）；MAC `52:54:00:12:34:58`；console/monitor socket 均在自有目录；测试后已 `stop`，未触碰任何他人 QEMU（全程仅永久 AX3 PID 1382 与我方实例）。
- initrd 变体：由 boot52 initrd（`a1e80016…`，109,750,764 B）经**外科式 newc 成员替换**生成（保留设备节点/属主/时间戳；先做全文件 round-trip 逐字节一致自检）：
  - 替换 57 个成员（ros/、ros/lib/modules/6.18.60/、lib/modules 下所有同名交付模块，`*/bndl/*` 除外）；
  - 追加冒烟脚手架成员：`/ros/tun.ko`、`/tun.ko`、`/ros/k149bridge`、`/k149bridge`；
  - 产物：`work/kernel149/qemu/initrd-k149.cpio`，**111,606,068 B，sha256 `06f4bb05…`**；成员数 1183、无尾部残留；关键成员字节哈希与源文件逐一核对一致。
- 启动参数与生产 QEMU 家族一致（banner `#149`），`ros.insmod` 19 件顺序与 Boot #49 既定序列相同。
- 结果（全部 PASS）：
  1. **19 个模块全部装载**，console `compat: insmod` 19 行，顺序 = `/packet_hook → phy_helper → switch → bridge2 → air_en8811h → en7581_fp → xt_misc → cls_linear → cls_fw → ebtables → ebtable_filter → ebtable_nat → portinfo → ipip → sit → ip6_tunnel → ip6_gre → sch_htb → imq`；
  2. `/proc/modules` 共 21 项（19 交付 + `roscompat` + 冒烟 `tun`）；LIFO 复核 **bridge2 位于 switch 之后**；`bridge2` refcnt 0、`switch` 被 `en7581_fp` 引用、`phy_helper` 2 users、`packet_hook` 18 users、`ebtables` 2 users；
  3. dmesg 错误扫描（`Unknown symbol|invalid module|disagrees about version|exported twice|failing symbol_get|Call trace|BUG:|Oops|Kernel panic`）**0 命中**；
  4. `/sys/kernel/fp_bridge_active = 1`（bridge2 的 packet_hook `symbol_get` 全部成功）；
  5. `ebtables.ko / ebtable_filter.ko / ebtable_nat.ko` 装载成功（#149 重建件，非 #142 旧件）；
  6. **桥转发 spot-check 4/4 PASS**（自研 L2 帧级测试 `k149bridge`，`tun.ko` 两个 tap 口 → rtnetlink 建桥（kind "bridge"，由 bridge2 的 `br_link_ops` 提供）→ IFLA_MASTER 从属）：broadcast flood A→B、unknown-unicast flood A→B、FDB 学习后单播 B→A、入口不反射；`BRIDGE_TEST_RC=0`。未测 use-ip-firewall/physdev（后续波）。
- Transcript 索引（均在 `work/kernel149/qemu/`）：

| 文件 | sha256 | 内容 |
|---|---|---|
| `console.log` | `8a6abcd5757e96ab78daac50cc1578c0a69378154cecef73f83be68790b1e533` | 串口全文：banner `#149`、19 行 insmod、userspace 启动 |
| `smoke_dbgsh.log` | `18a9fcaad1a9514d34ce344084b04348c7af3315aef596e9cccf611fda27dea0` | `uname -a`、`/proc/modules`、dmesg 错误扫描、`fp_bridge_active` |
| `smoke_bridge_test.log` | `36b393303cbcaf4a10146b9bd0ddf295fafd6961b37c5dedc1a35e66f5ff7862` | 桥转发 4/4 PASS 原文 |
| `console_boot1_modules.log` | `41099c8df27e83de4aa47415cc56cf33da48ced45944bc694871a04876101e3a` | 补充：修复 initrd 追加成员模式位前的一次启动（模块装载证据相同；initrd 为旧版 `57067780…`，已被 `06f4bb05…` 取代） |

- QEMU-local 打包物（**不上板、不烧写**）：`qemu/fit/xg-md-k149-qemu-local.itb`（128,703,675 B，sha256 `c5873520…`；ITS `6647d467…`；QEMU virt DTB + #149 Image.gz + initrd-k149）。生产 `boot52.itb` 与 `/srv/tftp` **零改动**。

---

## 10. `$K` 不变性证明（构建前 = 构建后）

| 文件 | 构建后 sha256 | 与构建前 |
|---|---|---|
| `$K/.config` | `3751ad06a53c52f20f7953f4f01ff6eab583a14e091d52a9a4b6ff4e4e5a76d1` | 一致 |
| `$K/.version`（内容 `147`） | `5c862790153d23a72dd410bb8b36819d51ac248cbaec4f6742efd8e75f20b175` | 一致 |
| `$K/Makefile` | `54ba1d60884ee7ee45fe8e1042b05b86fa9a5906ff7fdcadddbac7852353c96c` | 一致 |
| `$K/Module.symvers` | `b2d2f7c81da1dc42e8ec57c07081a56504f136dcf1211a874a24f853e3b2754b` | 一致 |
| `$K/arch/arm64/boot/Image.gz` | `1d9d8c86f71ce388c4511e8d8bf58f4e6eda9c73440a627c724d943cc1dc25a5` | 一致 |
| 抽样 `net/Makefile` | `2cfbc84d…` | 一致 |
| 抽样 `net/bridge/Makefile` | `62c0635a…` | 一致 |
| 抽样 `net/Kconfig` | `cc831c4a…`（=pristine） | 一致 |
| 抽样 `net/netfilter/Kconfig` | `554ada6a…`（=pristine） | 一致 |
| 抽样 `drivers/net/phy/air_en8811h.c` | `b81985ea…` | 一致 |
| 抽样 `include/linux/ros_fastpath.h` | `cf96390d…` | 一致 |
| 文件总数 | 104463 | 一致 |

结论：生产树未被写入；生产身份仍为 #147（`Image.gz 1d9d8c86…`）。

---

## 11. 纪律符合性

- 真板全程断电，无 relay/串口/TFTP/板锁操作；无生产 FIT 重建；`/srv/tftp` 未触碰。
- 无 git 操作；官方 `work/rootfs/` 零修改（仅只读）。
- 未修改 `$R` 任何模块源码；bridge2 的 Makefile 链接行补丁只存在于 scratch 副本。未创建 `$R/bridge2_netfilter`（该目录由另一 agent 于 10:16 创建，本波未触碰；本波仅写入 staging `$S/bridge2_netfilter/` 下的报告、补丁与 manifest）。
- 未杀/改任何他人 QEMU；自有实例已停止。
- 本报告与补丁均在 `$S/bridge2_netfilter/`（仅新增本报告、patches/ 文件与 manifest，未改他人文件）。

---

## 12. 后续集成波需要的精确输入（路径 + 哈希）

1. **内核候选 #149**
   - `work/kernel149/build149/arch/arm64/boot/Image.gz` — `5402b2ba…`（banner `#149`）
   - `work/kernel149/build149/arch/arm64/boot/Image` — `86f50f84…`
   - `work/kernel149/build149/Module.symvers` — `b2d2f7c8…`（与 #147 相同）
   - `work/kernel149/build149/.config` — `0e24335f…`；delta `3c4e30e4…`
   - scratch 源树 `work/kernel149/linux-6.18.60-149-src`（已含 Kconfig 补丁；可直接用于后续 `M=` 构建）
2. **Kconfig 补丁**：`$S/bridge2_netfilter/patches/kernel149-kconfig-bridge-netfilter-relax.patch` — `2ac07b9b…`（回滚：`patch -p1 -R`）
3. **bridge2 集成起点**
   - 当前 sources 快照 + `br_nf_core.o` 链接补丁：`work/kernel149/patch_bridge2_makefile_k149.diff` — `76955927…`
   - 本波 `bridge2.ko`（待补 D-A/D-B/D-C 后再定版）— `a1234cfa…`
   - `xt_physdev.ko`（#149 已建，后续波按需入 initrd）— `ca0ae9f8…`
4. **模块集**：`$S/bridge2_netfilter/kernel149_module_manifest_20261207.txt` — `14db6a06…`（全部 .ko 路径 + sha256 + 大小）
5. **QEMU 基座**：initrd `work/kernel149/qemu/initrd-k149.cpio` — `06f4bb05…`；基座原 initrd `a1e80016…`；替换/追加工具 `qemu/mkinitrd_k149.py` + `qemu/addcpio.py` + maps；启动器 `qemu/k149_run.sh` — `a8fe594c…`
6. **skb_ext 证据**：`work/kernel149/modsrc/skbext_probe/`（probe ko `ba662fbb…`、`buildmod_skbext_probe.log`）；`skbuff.h:4936-4953` + `build149/include/generated/autoconf.h:284/1027`
7. **源码快照**：`work/kernel149/modsrc_SHA256SUMS` — `032886bb…`（140 项；用于集成波核对当前源与构建源是否一致）

---

## 13. 待证 / 风险（明确标注）

1. **ebtables 三件的 canonical 构建方式待证**：本波用命令行配置覆盖构建（不改 .config）。后续波需裁定是继续覆盖构建，还是把 `CONFIG_BRIDGE_NF_EBTABLES_LEGACY`/`CONFIG_BRIDGE_EBT_T_*` 正式加入内核配置（后者会扩大配置 delta，需重新记账）。
2. **bridge2 vendor 扩展未实施（本波刻意不做）**：D-A（init_net 跳过 device_event）、D-B（sysctl 写入懒注册）、D-C（pre-routing finish 删除路由查找）不在本件；`bridge2_netfilter` 模块本身未构建/未加装。故 `/proc/sys/net/bridge/*`、use-ip-firewall、physdev 矩阵均未验证，属后续集成波 Q-1..Q-10。
3. **bridge2 的 nf_call_* 面**：`CONFIG_BRIDGE_NETFILTER=y` 后当前源码已条件编译出 `nf_call_iptables/ip6tables/arptables`（sysfs/netlink），但本波未做运行期验证（待证）。
4. **官方 bridge2 的 switch 符号导入**（`switch_sched_mc_flood_update`/`per_cpu_xmit_switched`）在现源码仍为 TODO；载序已保持，功能调用路径待后续波补齐并回归。
5. **QEMU 不可验证项**：EN7581 GSW/offload、真实端口桥转发、硬件卸载路径——按 S-5 留待上板（本波无板上操作）。
6. **冒烟脚手架**：`tun.ko` + `k149bridge` 仅用于 L2 帧级转发验证，不属于交付模块集；`k149bridge` 为静态 aarch64 测试程序（源码 `qemu/k149bridge.c`，二进制 `e8e7acd9…`）。

---

（完）
