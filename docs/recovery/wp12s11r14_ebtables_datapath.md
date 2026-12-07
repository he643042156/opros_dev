# ebtables 规则下发/数据面根因修复（Wave 4-B1）

- 日期：2026-12-07
- 波次：W4-B1（根因定位 + 最小修复 + QEMU 数据面复验；**无上板、无 git、未动台账**）
- 权限基线：R-01 / S-10（未知行为先 REA，官方二进制为准）
- 生产内核 `$K`：`/home/free/xg-040g-md/fwdfast_rea/ros-kernel/linux-6.18.60-realdev`
  **未改动**（`Image.gz 1d9d8c86…`、`Module.symvers b2d2f7c8…`、`.config 3751ad06…`、`.version=147`）
- 修复对象：#149 scratch 内核树 `work/kernel149/linux-6.18.60-149-src` 的 in-tree `ebtables.c/ebtables.ko`
  （**Image.gz 仍为 5402b2ba…，本修复纯模块级，未重建内核镜像**）
- 判定：**FIXED-GREEN**

一句话结论：官方 7.26beta7 的 `/nova/bin/net` 通过标准 ebtables legacy setsockopt 编程 `filter`/`nat` 表；
其 32 位 ARM 用户态按 AAPCS 使用 0x28 字节的 match/target 兼容头（data[] 偏移 40），而 6.18 上游 compat
按 x86-32 模型使用 0x24 头（偏移 36），导致 `compat_copy_entries()` 在 entry blob 校验时返回 `-EINVAL`，
规则从未进入内核。按官方 5.6.3 `ebtables.ko` 的 REA 证据，将 `compat_ebt_entry_mwt.data[]` 对齐改为
`__alignof__(struct ebt_entry_match)`（8 字节）后，SET 返回 0、内核 `nentries>0`、filter/nat 数据面与
计数器全部按官方语义工作，S-11 CLI 生命周期 28/28 符合预期。

---

## 0. 结论速览

| 项 | 结果 | 关键证据 |
|---|---|---|
| 官方编程路径 REA | **完成** | `work/pseudocode_user/nova__bin__net`（FUN_000a55d8 / 0xa7078 / 0xa73d0 / 0xa77d0 / 0xa6408 / 0xa66e4）、官方 5.6.3 `ebtables.ko` REA（0x103a08 / 0x1037d0 / 0x101480） |
| 断点 | **已定位（syscall 级）** | SET 到达 `compat_do_replace`，`compat_copy_ebt_replace_from_user`=0，`compat_copy_entries`=0xffffffea(-EINVAL)；blob 用 kprobe 内存抓取解码 |
| 根因 | **已证** | 6.18 compat 头 0x24/padsize=4（x86-32 模型） vs RouterOS ARM32 用户态 0x28/padsize=0；官方 5.6.3 二进制实现即 0x28 |
| 修复 | **1 行语义补丁 + 重编 ebtables.ko** | 补丁 `0002-ebtables-compat-arm32-mwt-align.patch` sha256 `807ab4e3…`；新 `ebtables.ko` `1592813b…` |
| #149 Image / Module.symvers | **不变** | `Image.gz 5402b2ba…`、`Module.symvers b2d2f7c8…` |
| QEMU filter 数据面 | **PASS** | kernel truth `nentries=1` verdict=-2；L2/IPv4 丢弃；负例按 in-interface；计数器 2/52 |
| QEMU nat 数据面 | **PASS** | kernel truth `nentries=1` target=`snat`；IPv4 源 MAC 改写；mac-protocol 负例不改写；计数器 1/45、1/66 |
| S-11 CLI 回归 | **PASS（28/28 预期）** | `S11_regress.json`；reset-counters 为纯用户态动作（内核 0 次 ebt 调用） |
| 生产 `$K` / 真板 / git | **零操作** | 收尾复核 `$K` 哈希与基线一致 |

---

## 1. 官方编程路径（REA，权威）

### 1.1 用户态组件与调用链

- 组件：官方 7.26beta7 arm64 NPK 中的 `work/rootfs/nova/bin/net`（ELF32 ARM EABI5，stripped）。
  REA 语料：`work/pseudocode_user/nova__bin__net`（7,669 个函数）。
- 规则对象模型（Ghidra 伪代码地址）：
  - `FUN_000a6408`：filter 表对象，`/nova/store/net/ebt` + `filter`，链
    `input`(hook 1) / `forward`(hook 2) / `output`(hook 3)，policy `EBT_ACCEPT`。
  - `FUN_000a66e4` / `FUN_000a6ad8`：nat 表对象，链 `dstnat`(hook 0) / `srcnat`(hook 4)。
  - 重建函数 `FUN_000a7078` / `FUN_000a73d0` / `FUN_000a77d0`：遍历对象树生成 entry blob，
    最终共同调用 **`FUN_000a55d8`** 下发。
- `FUN_000a55d8`（EBTREPLACE set）：
  - `socket(2,3,2)`（AF_INET/SOCK_RAW，静态复用 fd）；
  - `struct ebt_replace` 长度 **0x50**（name[32] + valid_hooks/nentries/entries_size +
    hook_entry[6] + num_counters + counters + entries）；
  - `getsockopt(fd, 0(SOL_IP), 0x80=EBT_SO_GET_INFO, &repl, len=0x50)`；
  - 填 `hook_entry[i]=entries+chain_off`、`entries` 指针、`entries_size`；
  - `setsockopt(fd, SOL_IP, 0x80=EBT_SO_SET_ENTRIES, &repl, entries_size+0x50)`。
- `FUN_0009f454`（计数器）：`socket(2,3,0xff)`，GET_INFO(0x80) 后
  `getsockopt(0x81=EBT_SO_GET_ENTRIES)` 取 `struct ebt_counter[]`。
- 实测 blob 布局（修复前 kprobe 抓取，见 `w4b1/evidence/pre_fix_break_trace.txt`）：
  replace 0x50；链头 0x30；规则头 0x70；match/target 头 **0x28**，`match_size` 在 +0x20，
  data 在 +0x28；`standard` target_size=8，verdict 在 data[0]。
- 结论：官方使用**标准 ebtables legacy setsockopt**（nf_sockopt，PF_INET，optname 0x80/0x81），
  表名 `filter`/`nat`，不存在 RouterOS 私有 netlink 写表路径。

### 1.2 官方内核对同一 ABI 的实现（二进制 REA）

- 样本：`work/rootfs/lib/modules/5.6.3/kernel/net/bridge/netfilter/ebtables.ko`
  sha256 `623ae8197142f00e366a5349785ffc867daf422b7e9b04b4e6497a155be783d1`（aarch64 模块）。
  REA 语料：`work/pseudocode/lib__modules__5.6.3__kernel__net__bridge__netfilter__ebtables`。
- `compat_do_ebt_set_ctl` @ `0x103a08`（`functions/0x103a08.c`）：cmd 0x80 →
  `FUN_001037d0`（=compat_do_replace，`functions/0x1037d0.c`）→ `FUN_00101480`
  （=compat_copy_entries，`functions/0x101480.c`）→ `FUN_00103218`（=do_replace_finish）。
- `FUN_00101480` 的关键常量：链头 **0x30**、规则头 **0x70**、compat mwt 头 **0x28(40)**、
  `match_size` 读 **+0x20**、数据从 **+0x28** 拷贝，且无额外 compat padding 项。
- 对照 6.18 上游：`struct compat_ebt_entry_mwt` 的 `data[]` 对齐
  `__alignof__(struct compat_ebt_replace)`=4 ⇒ sizeof=36、`ebt_compat_entry_padsize()`=4；
  官方二进制等价于 40/0。即官方 5.6.3 厂商内核把 compat ABI 按 **32 位 ARM AAPCS**
  （`ebt_entry_match/_watcher/_target` 的 `data[]` 8 字节对齐）建模。
- 同一二进制 `FUN_00100fec`（GET_ENTRIES compat 路径）同样使用 0x28 头、数据 +0x28，
  证明 GET/SET 两方向都是该 ARM32 模型。

---

## 2. 我方断点（syscall 级证据）

环境：自有 QEMU（`w4b1/qemu`，端口与 W2-D3 及他人实例隔离），内核 #149
`Image.gz 5402b2ba…`，W2-D3 initrd `e6f4d537…`（修复前 ebtables.ko `332834e5…`），
官方 7.26beta7 用户态；tracefs kprobes（`ebtables` 模块静态符号可由 kallsyms 解析）。

修复前执行官方 CLI：`/interface/bridge/filter/add chain=forward action=drop comment=w4b1-ebt`，
kprobe 结果（原样，完整见 `w4b1/evidence/pre_fix_break_trace.txt`）：

```
net-754  ebt_get_ent:  (do_ebt_get_ctl) cmd=0x80
net-754  ebt_cget_ret: (compat_do_ebt_get_ctl) ret=0x0
net-754  ebt_set_ent:  (do_ebt_set_ctl) cmd=0x80
net-754  ebt_cpyrepl_ret: (compat_copy_ebt_replace_from_user) ret=0x0
net-754  ebt_cpyent_ret:  (compat_copy_entries) ret=0xffffffea   <-- -EINVAL
net-754  ebt_set_ret:     (do_ebt_set_ctl) ret=0xffffffea        <-- -EINVAL
```

即：GET_INFO 成功、replace 结构反序列化成功；断点在 `compat_copy_entries()`——entry blob 的
compat 尺寸校验。用 kprobe 内存抓取（`+off($arg1):x32`）得到 0x130(304) 字节 blob：

- 0x00/0x30/0x60 依次为 `input`/`forward`/`output` 链头（0x30 字节，policy=-1）；
- `forward` 链 nentries=1；规则头 0x70：bitmask=0x3，watchers_offset=0x70，
  target_offset=0x70，next_offset=0xa0；
- target 块 0x28 头：name=`standard`，target_size=8，data@+0x28，verdict=`0xfffffffe`(DROP=-2)。

6.18 失败计算（`net/bridge/netfilter/ebtables.c` 的 `ebt_size_mwt`）：

```
target segment size = next_offset - target_offset = 0x30 (48)
sizeof(struct compat_ebt_entry_mwt) = 36 (上游 x86-32 模型)
ebt_buf_add(36) → size_left=12；pad 4（仅内核侧）
match_size=8 ≤ 12 → size_left=4；buf += 36+8 = 44
while (size_left=4) → 4 < 36 → return -EINVAL
```

官方 5.6.3 二进制用 40 头 + 8 数据 = 48，恰好消耗完；同时其 `standard` verdict 读取位置
（data@+0x28）也与我方 blob 一致。因此根因是：**6.18 上游 compat 模型按 x86-32 建模，
而 RouterOS 7.26 的 32 位 ARM 用户态按 AAPCS 把 data[] 放在 40；这是上游与官方二进制的
compat 尺寸差异，不是用户态 bug，也不是模块装载/编译缺陷。**

---

## 3. 修复（S-1 合规）

### 3.1 补丁

文件：`work/fwdfast_kmod/realdevice_merge/staging/wp12/bridge2_netfilter/patches/0002-ebtables-compat-arm32-mwt-align.patch`
sha256 `807ab4e3a395910ed06dd104d63fa26114a32cb9297cb744af9ebedc25cf2bc9`。

```diff
-	compat_uint_t data[] __aligned(__alignof__(struct compat_ebt_replace));
+	compat_uint_t data[] __aligned(__alignof__(struct ebt_entry_match));
```

效果：`sizeof(struct compat_ebt_entry_mwt)` 36→40，`ebt_compat_entry_padsize()` 4→0；
`ebt_size_mwt()` 对 target segment 变为 40+8=48，与 ARM32 用户态 blob 1:1；
`compat_mtw_from_user()` 的 `mwt->data` 指向 +0x28，`standard` verdict 正确读为 -2。
GET_ENTRIES compat 路径同步生效（`compat_calc_*`/`compat_*_to_user` 共用 padsize）。

- 源文件：原 `ebtables.c` `a8d41d45040e872d194c8c842f840786688af380138f08f55f8772f1efcc633d`
  → 改后 `48cc43522da8db16d56f4392975ba802e200d7b340a9e7b229fb6d63bfef6e2a`。
- 回滚：`cd linux-6.18.60-149-src && patch -p1 -R < …/0002-ebtables-compat-arm32-mwt-align.patch`。
- S-1 说明：ebtables 为**内核树内源码**（W2-D3 已裁定 canonical 源为 6.18 in-tree，
  非 `$R` 冻结模块），故不涉及冻结模块豁免；仍按 S-1 精神提供“证据 + 独立可回滚补丁”。
- `$K` 未改；#149 scratch 树仅此一处源码变更（另 `iptdump2.c` 为自有调试工具，不在内核树）。

### 3.2 重编（canonical 方式，未改 `.config`）

```
export PATH=/home/free/xg-040g-md/src/ponwrt/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.4.0_musl/bin:$PATH
make -C <149-src> O=<build149> ARCH=arm64 CROSS_COMPILE=aarch64-openwrt-linux-musl- -j4 \
  M=<149-src>/net/bridge/netfilter \
  CONFIG_BRIDGE_NF_EBTABLES_LEGACY=m CONFIG_BRIDGE_EBT_T_FILTER=m CONFIG_BRIDGE_EBT_T_NAT=m \
  CONFIG_NF_CONNTRACK_BRIDGE=n \
  KCFLAGS='-DCONFIG_BRIDGE=1 -DCONFIG_BRIDGE_IGMP_SNOOPING=1 -DCONFIG_BRIDGE_VLAN_FILTERING=1' \
  modules
```

结果：

| 产物 | 修复前 | 修复后 |
|---|---|---|
| `ebtables.ko` | `332834e5…` / 327,352 B | **`1592813b52ba7acf0ee114cc038272ff04e37986554760a865c49c6ec833c3cc` / 326,832 B** |
| `ebtable_filter.ko` | `719b5f83…` | `719b5f83…`（不变） |
| `ebtable_nat.ko` | `1da822e6…` | `1da822e6…`（不变） |
| `build149/Module.symvers` | `b2d2f7c8…` | `b2d2f7c8…`（不变，未走“单模块 modpost 改写”路径） |
| `build149/arch/arm64/boot/Image.gz` | `5402b2ba…` | `5402b2ba…`（不变） |

交叉核对（REA 之后的 objdump 对照）：新 `ebtables.ko` 的 `compat_copy_entries` 反汇编出现
`mov w2,#0x28` / `add x1,x19,#0x28`，与官方 REA 常量一致（旧件为 0x24/36 模型）。

### 3.3 QEMU 复验镜像

- initrd：`w4b1/qemu/initrd-w4b1-ebtfix.cpio`，sha256
  `dd32d3f55e5a1d910b885627b099ad39e0abe993c3eb9c3f79422158e5648af7`，116,920,548 B / 1,198 成员。
  基于 W2-D3 initrd `e6f4d537…`，外科式替换 4 处 `ebtables.ko`/`ebt.ko`（ros/、
  ros/lib/modules/6.18.60/{,kernel/}net/bridge/netfilter/）并追加 `ros/iptdump2`。
- 内核 truth 工具：`w4b1/qemu/iptdump2`（aarch64 static，sha256 `14ed1dbb…`；源码
  `6c244b7a…`），按 native 64 位 ABI 正确执行 GET_INFO + GET_ENTRIES，可 dump filter/nat。

---

## 4. QEMU 复验矩阵（数据面 + 计数器 + 负例）

环境：`qemu-system-aarch64 -M virt -cpu cortex-a53 -m 2048 -smp 2`；内核 `5402b2ba…`；
官方用户态；自有实例端口（SSH 22994 / dbgsh 22932 / 测试 socket 22996/22997）。
桥：官方 CLI `br0`，端口 ether1/ether3，`fast-forward=no`、`allow-fast-path=no`。
帧注入：host peer1 → test1 → kernel eth2（RouterOS ether3），peer2 → test2 → kernel eth1（ether1）。

| # | 行 | 断言/动作 | 判定 | 证据（`w4b1/evidence/`） |
|---|---|---|---|---|
| B1 | filter 编程 | `add chain=forward action=drop` 后 SET 返回 0；内核 `filter nentries=1`、`forward` 链 1 条、`standard` verdict=-2 | **PASS** | `trace_filter_rule.txt`（`zz2_set_ret ret=0x0`、`do_replace_finish ret=0x0`、`compat_copy_entries ret=0x130`）、`kernel_filter_rule.txt` |
| B2 | filter 正例 | L2(0x88b5)/IPv4 均被丢弃；CLI 计数 2 包/52 B（字节=帧长-14） | **PASS** | `final_matrix.json`（filter_drop_l2/ipv4 got=false）、`cli_filter_stats.txt` |
| B3 | filter 负例 | 规则 `in-interface=ether1`：内核 `in='eth1'`；ether3 来的帧照常转发（计数 0），ether1 来的帧丢弃（1 包/7 B） | **PASS** | `kernel_filter_neg.txt`、`final_matrix.json`、`cli_filter_neg_stats.txt` |
| B4 | filter 移除 | 删除规则后 L2 帧恢复转发；内核表随模板卸载而消失（GET_INFO ENOENT，见 §6.2） | **PASS** | `kernel_filter_empty.txt`、`final_matrix.json` |
| B5 | nat 编程 | `add chain=srcnat action=src-nat to-src-mac-address=… mac-protocol=ip` 后 SET=0；内核 `nat nentries=1`、`srcnat` 链 target=`snat`、ethproto=0x0800 | **PASS** | `trace_nat_rule.txt`、`kernel_nat_rule.txt` |
| B6 | nat 正例 | IPv4 帧转发且源 MAC 改写为 `02:11:22:33:44:55`；L2(0x88b5) 不匹配 mac-protocol → 不改写；计数 1 包/45 B | **PASS** | `final_matrix.json`（nat_pos_ipv4 recv_src_mac=021122334455；nat_neg_l2 保持 52540012345a）、`cli_nat_stats.txt` |
| B7 | nat 负例/正例 | 规则 `mac-protocol=ipv6`：IPv4 不改写（计数 0）；IPv6 帧改写为 `02:66:77:88:99:aa`（1 包/66 B） | **PASS** | `kernel_nat_neg.txt`（ethproto=0x86dd）、`final_matrix.json`、`cli_nat_neg_stats.txt` |
| B8 | nat 移除 | 删除规则后 IPv4 源 MAC 不再改写 | **PASS** | `final_matrix.json`（nat_after_remove） |
| B9 | S-11 CLI 回归 | 按 `plans_726.py` 原 9-op 序列执行 filter/nat 生命周期 + 负例 + reset-counters：28 项全部符合预期（负例 `nosuchaction` 得到 syntax error，其余无错误） | **PASS** | `S11_regress.json` |
| B10 | 启动健康 | 模块按序装载；`dmesg` 错误扫描 0 命中（`health_errscan.txt` 唯一行是命令自身回显） | **PASS** | `health_modules.txt`、`health_errscan.txt` |

代表性 transcript（原样节选）：

```
# filter SET（修复后）
zz2_set_ent:  (do_ebt_set_ctl)
zz2_cpyent_ret: (compat_copy_entries) ret=0x130
zz2_cpyent_ret: (compat_copy_entries) ret=0x130
zz2_replfin_ret: (do_replace_finish) ret=0x0
zz2_set_ret: (do_ebt_set_ctl) ret=0x0

# kernel truth（修复后）
ebt table=filter nentries=1 entries_size=304 valid_hooks=0xe
  chain 'forward' policy=-1 nentries=1 counter_offset=0
    [0] bitmask=0x3 ... target='standard' tsize=8 verdict=-2

ebt table=nat nentries=1 entries_size=312 valid_hooks=0x19
  chain 'srcnat' policy=-1 nentries=1 counter_offset=0
    [0] bitmask=0x1 ethproto=0x0800 ... target='snat' tsize=16
```

### 4.1 S-11 reset-counters 的说明（非回归）

- `reset-counters [find …]` 与 `numbers=0` 均为**纯用户态**动作：清除 trace 后执行，内核侧
  ebt 调用计数为 **0**（见 §4 记录），因此与本次内核补丁无因果关系。
- 在“命令紧挨着上一条 add/set 连续下发”的回归脚本中，`numbers=0` 偶发返回 RouterOS 内部
  `error - contact MikroTik support … (3)`；以 1–2 s 正常节奏重跑则静默成功。这是 net 守护
  进程异步 rebuild 的时序抖动，S-11 该行类型为 S（soft），且 `[find]` 形式在 S-11 与我方
  复验中均正常；不构成本次修复引入的 CLI 回归。
- 另：`/interface/bridge/filter/print` 在 add 后**立即**打印可能短暂显示 `I`(INVALID)，
  等异步 rebuild（约 0.5 s）后消失，且此时内核表已与 CLI 一致（`final_matrix.json` B1/B3）。

---

## 5. 官方差异与设计边界

- 本质是 **compat ABI 模型差异**，不是 RouterOS 私有表：官方 5.6.3 `ebtables.ko` 的
  `compat_copy_entries`/GET 路径均为 0x28 头（REA），而 6.18 上游按 x86-32 的 0x24 头建模。
- 本补丁让 6.18 compat 与我方唯一的 32 位消费者（官方 RouterOS ARM32 `nova/bin/net`）对齐，
  与官方二进制行为一致；对 native 64 位路径（`do_replace`/`copy_everything_to_user`）
  无影响。
- 副作用边界：若未来在同一内核上用“真正 x86-32 风格”的 32 位 ebtables 用户态，其 compat
  blob 会被按 ARM32 模型解析而失败；XG-040G-MD 场景不存在该消费者。补丁仅存在于 #149
  scratch 树，生产 `$K` 未动。

---

## 6. 晋级/打包交接（仅报告，未改 promotion 配方）

1. **交付集更新（必须）**：ebtables 三件中的 `ebtables.ko` 哈希由 `332834e5…` 变为
   `1592813b52ba7acf0ee114cc038272ff04e37986554760a865c49c6ec833c3cc`（326,832 B）；
   `ebtable_filter.ko 719b5f83…`、`ebtable_nat.ko 1da822e6…` 不变。
   #149 manifest / initrd 替换清单需登记新哈希；本波 initrd 可作参照
   `w4b1/qemu/initrd-w4b1-ebtfix.cpio`（`dd32d3f5…`）。
2. **内核镜像不变**：`build149/arch/arm64/boot/Image.gz` 仍为 `5402b2ba…`，晋级无需因本修复
   重建内核；只需替换 `ebtables.ko`。
3. **模块钉住/按需加载（重要遗留）**：RouterOS 在 ebtables 引用归零后会卸载
   `ebtables`/`ebtable_filter`/`ebtable_nat`/`ebt_snat` 等；若在卸载窗口编程规则，net 的
   GET_INFO 会得到 `ENOPROTOOPT`，规则静默不入内核。W2-D3 §6.2 已记录同类现象。晋级 initrd
   应提供 `modules.dep`/alias 或启动预置并钉住模块；此为打包侧事项，交由 promotion agent
   决策（本报告不编辑其配方）。
4. **NAT target 模块**：`src-nat`/`dst-nat` 需要 `ebt_snat.ko`/`ebt_dnat.ko`（initrd 内已存在，
   但无 modules.dep，手工 `insmod` 可加载）；建议在启动脚本预置或建立 alias。
5. **S-11 台账建议**：现有 `/interface/bridge/filter|nat` 行仅为 CLI 生命周期；建议新增
   “内核 nentries>0 / 数据面丢弃或 MAC 改写 / 计数器增长”的行，以本报告 B1–B8 为验收模板。

---

## 7. 判定

**FIXED-GREEN**：官方编程路径 REA 已闭环；我方断点有 syscall 级证据；修复为与官方二进制一致
的最小 compat ABI 对齐补丁（独立可回滚）；QEMU filter/nat 数据面、负例、计数器、内核 truth 与
S-11 CLI 回归全部通过；`$K`、真板、git、台账均未触碰。

### 待证

- 真板 EN7581 + 生产 initrd 的模块钉住策略（是否能在 net 卸载窗口前保持 ebtables 常驻）——待晋级波在
  真板复核（本波按指令不上板）。
- RouterOS 其它 ebt 扩展（ebt_ip/ebt_vlan/ebt_limit 等 match）走同一 0x28 compat 模型，理论同修；
  本波仅实测 standard target + snat target 与 mac-protocol 内建字段，扩展 match 未逐一验证。

---

## 8. 产物与哈希

| 产物 | 路径 | sha256 |
|---|---|---|
| 修复补丁 | `$S/bridge2_netfilter/patches/0002-ebtables-compat-arm32-mwt-align.patch` | `807ab4e3a395910ed06dd104d63fa26114a32cb9297cb744af9ebedc25cf2bc9` |
| 修补后源码 | `work/kernel149/linux-6.18.60-149-src/net/bridge/netfilter/ebtables.c` | `48cc43522da8db16d56f4392975ba802e200d7b340a9e7b229fb6d63bfef6e2a` |
| 修补前源码 | 同上（已备份于 git 之外的 diff 上下文） | `a8d41d45040e872d194c8c842f840786688af380138f08f55f8772f1efcc633d` |
| 新 `ebtables.ko` | `work/kernel149/linux-6.18.60-149-src/net/bridge/netfilter/ebtables.ko` | `1592813b52ba7acf0ee114cc038272ff04e37986554760a865c49c6ec833c3cc` |
| QEMU initrd | `work/kernel149/w4b1/qemu/initrd-w4b1-ebtfix.cpio` | `dd32d3f55e5a1d910b885627b099ad39e0abe993c3eb9c3f79422158e5648af7` |
| iptdump2（内核 truth 工具） | `work/kernel149/w4b1/qemu/iptdump2` | `14ed1dbb27ac521aba3fd2bc62d82d7e73dae9e9b220ffa26baf5e945f127cf9` |
| iptdump2 源码 | `work/kernel149/w4b1/qemu/iptdump2.c` | `6c244b7ae4f1d06ca9febde96d074f895c9f21f13ae58b50661e7ee78bd20b8d` |
| 修复前断点证据 | `work/kernel149/w4b1/evidence/pre_fix_break_trace.txt` | `f4ce8ea90f89ad43739a7e0baada3ecb16a96fd56c38c167e49abb2a8d02faa5` |
| 官方 REA 证据 | `work/kernel149/w4b1/evidence/rea_official_ebtables.txt` | `0d7382d41a2544a77d364411c9b2ae8c9056916c39daa2e4e8c169463fa9f1f4` |
| 终矩阵 JSON | `work/kernel149/w4b1/evidence/final_matrix.json` | `c85b3219f57d4d602559b88a24fa7321d0b29a34d7dabcce8750d8ff6dafd603` |
| S-11 回归 JSON | `work/kernel149/w4b1/evidence/S11_regress.json` | `8771a09ec6678e24f7049a52e71f9b303abf04de06af689df751a5b328516fd7` |
| filter SET trace | `work/kernel149/w4b1/evidence/trace_filter_rule.txt` | `a2d4abb3ae3dc3c46c3abc98cffa9d31ddf6aa99edb581e98e138b00266e1b2d` |
| nat SET trace | `work/kernel149/w4b1/evidence/trace_nat_rule.txt` | `2df8454f1d9744dd54947cdb542f199453a4389a35fde27af446b437dd2981d3` |
| kernel filter truth | `work/kernel149/w4b1/evidence/kernel_filter_rule.txt` | `a8eff37df63d38b42f9b73551eaf0f798ddb8ae12f9cc7713b365c2968777a56` |
| kernel nat truth | `work/kernel149/w4b1/evidence/kernel_nat_rule.txt` | `9f054338818c973171aad1a47db3e61b3ce9175ffdf83029ee78f0bff901a87f` |

（`$S = /home/free/xg-040g-md/fwdfast_rea/work/fwdfast_kmod/realdevice_merge/staging/wp12`；
上述 evidence 路径均在 `/home/free/xg-040g-md/fwdfast_rea/work/kernel149/w4b1/` 下。）

### 纪律声明

- 未上板、未操作 relay/串口/TFTP/板锁；未触碰永久 AX3 QEMU（PID 1382）与他人实例；
- 无 git 操作；未改官方文件与 S-11 台账；生产 `$K` 四项哈希与基线一致；
- 并发隔离：自有 QEMU 实例、`w4b1/` scratch、自有端口 22994/22932/22996/22997；
- 未触碰 `$R/bridge2` 与 promotion initrd 配方。
