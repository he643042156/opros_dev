# kernel/patches/history — 拆分前主补丁历史件

本目录保存拆分前（单仓 `opros_fwdfast` 时代）的主补丁 full-116 版本：

| 文件 | sha256 | 说明 |
|---|---|---|
| `0001-xg040g-md-realdev-vs-ponwrt-full-116.patch` | `57acfd07726617f9cb59c3672546bdb1d3180e97196dc0bd4dab1b1ed6d46802`（854,306 B） | 116 文件 delta（5 A / 51 D / 60 M），**含 net/bridge 集成** |
| `0001-files-full-116.txt` | — | full-116 逐文件清单 |
| `0004-kconfig-bridge2-module-deps.orig.patch` | `80ac502ab83c8ba443be7f2b6e039ae8eaec1bbe3118e37aa81d29bc159a2dc4`（894 B） | 0004 原始交付件（`/tmp/...` 旧路径头；无法用 -p0/-p1 应用）。规范件 `-p1` 3/3 rc=0，位于上级目录 |

## 为什么保留

1. **审计**：`kernel/patches/0001-dryrun-ponwrt-builddir.log`（116/116 rc=0）与
   `rsync-raw-delta-list.txt` 描述的是 full-116 的生成与验证；保留原件使证据链完整。
2. **过渡回退**：若 bridge2 模块化路径在某个实验分支不可用，可按设计 §5.8 的
   “过渡 fallback”使用 full-116 + 内建 bridge2；仅用于调试，**不产出验收件**。
3. **行尾纪律**：full-116 中有 5 个文件块含 CRLF；GNU patch 依赖这些 CRLF 触发
   “忽略 CR”启发式。reduced 补丁由本文件按路径过滤（仅删 `net/bridge/*` 18 块）
   生成，字节级保留其余内容。

## 生产口径

生产构建只用上级目录的 **reduced** 主补丁（98 文件；sha256
`c41804be339b2f4525375b6a1ceb5ec4c0e65580f59f4c029b0e463c059e15a7`）与**规范化 0004**
（`c6daef5b…`）。本目录文件不参与构建。
