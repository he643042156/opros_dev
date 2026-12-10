# pon_provider/userspace — nova provider 与 trace.so（W16-B fix13）

本目录是 PON 用户态 nova provider 与 RAM 表补丁 trace.so 的规范源码；
与 `../airoha-pon-provider.h`（内核 en7581_fp ↔ airoha-xpon 共享契约）同仓。
官方 RouterOS ELF/库/console DB 零修改；两者都只作为 initrd 成员在 RAM 中运行
（PON R2/R4）。

## 文件

| 文件 | 说明 |
|---|---|
| `provider_fix13.c` | provider 源（cumulative fix12 + bool 槽）。sha256 `e884a21b5a4655dd2e784a34e1f29ed1950cd9f50c8721c55ec021dac3cd1de1` |
| `start.S` | 最小 ARM EABI 启动（`__libc_start_main`）。sha256 `1ebcc3a84db931b5878d34f8f145a79bb052a3b733257c87da6eee4f1575fb81` |
| `trace_fix13.c` | loader/mproxy/parser 的 PRinf/HDinf RAM 表补丁（HDinf 1→4）。sha256 见发布 SHA256SUMS |

## fix13 相对 fix12 的增量

1. GET：`0x1802`（Disable Enhanced Security）经 `message::insert<bool_id>` 回包；
2. SET：接受 4 字节 bool 槽 `[id u24][0|1]`（`has/get<bool_id>` + `flat_find_bool`），
   fix12 的 `flat_find_small` 只认 0x09/0x25，复选框写入此前不落盘；
3. 四菜单 `/interface ethernet pon/{mode,omci,oam,status}` 共用 program `0x6c` /
   handler 0 / object 0（`0x40000108`）；0xfe0003/0xfe0004/0xfe000d/0xfe000e 与
   fix12 一致，逻辑与菜单名无关。

## 构建

```bash
# provider（ARM32 EABI5；INTERP /lib/libc.so；NEEDED libumsg/libuc++/libc）
arm-linux-gnueabihf-gcc -marm -O2 -fPIC -no-pie -fno-stack-protector \
  -fno-asynchronous-unwind-tables -nostdlib -nostartfiles -nodefaultlibs \
  -Wl,--dynamic-linker=/lib/libc.so -Wl,-e,_start \
  -o pon-provider-fix13 start.S provider_fix13.c \
  -L<rootfs>/lib -lumsg -luc++ -lc

# trace.so（生产 HDINF_N=4；A/B 变体 -DHDINF_N=0|1、-DHDINF_OLDID=1）
arm-linux-gnueabihf-gcc -marm -O2 -fPIC -shared -nostdlib -fno-stack-protector \
  -o trace-4hd.so trace_fix13.c -DHDINF_N=4
```

## HDinf 槽位（S-1 增补 RUNTIME-PATCH-SCOPE-20261207-SUPP-W16B）

PRinf[126] 不变（`pon-provider` pid 0x6c）。HDinf 复用死槽 70/279/280/282 →
`/interface/ethernet/pon/{mode,oam,omci,status}`，id `0x6d010000`
（`((program+1)<<8|(object+1))<<16`）。QEMU A/B 证明 CLI 派发由 `.mem` marker
`0xffff006c` 决定、路径项非必需；按用户 2026-12-10 裁定保留四条。

## 证据

- `opros_build/docs/board/reports/board71_winboxcli_20261210/`（Boot #71/#72、QEMU/板级门）
- `opros_build/docs/campaign/pon_campaign_20261207/reports/winbox_impl_20261210.md`
- `opros_build/docs/campaign/pon_campaign_20261207/reports/winbox_impl_20261210_exemptions.yaml`
