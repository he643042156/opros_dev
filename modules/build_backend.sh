#!/bin/bash
# Build the EN7581 platform backend (en7581_fp.ko) from opros_dev.
#
# The backend imports symbols from the generic modules in opros_fwdfast:
#   switch_work_c6/switch.ko, phy_helper.ko, packet_hook.ko
# so those must be built first (opros_fwdfast/modules/build_all.sh).
#
# Usage:
#   KDIR=<patched 6.18.60 kernel tree> \
#   TOOLCHAIN=<PONWRT>/staging_dir/toolchain-aarch64_cortex-a53_gcc-14.4.0_musl \
#   COMMON=<opros_build>/opros_fwdfast/modules \
#   ./modules/build_backend.sh
#
# CHECK_ONLY=1 resolves and validates every path without invoking make
# (used by the multi-repo pathing smoke).
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
K=${KDIR:?KDIR is required}
T=${TOOLCHAIN:?TOOLCHAIN is required}
COMMON=${COMMON:-$HERE/../../opros_fwdfast/modules}
CROSS=${CROSS_COMPILE:-aarch64-openwrt-linux-musl-}
SYMVERS_BASE=b2d2f7c81da1dc42e8ec57c07081a56504f136dcf1211a874a24f853e3b2754b

export PATH=$T/bin:$PATH
export STAGING_DIR=$T

BACKEND=$HERE/en7581_fp
SYMS="$COMMON/switch_work_c6/Module.symvers $COMMON/phy_helper/Module.symvers $COMMON/packet_hook/Module.symvers"

fail=0
for d in "$BACKEND" "$COMMON/switch_work_c6" "$COMMON/phy_helper" "$COMMON/packet_hook"; do
	[ -d "$d" ] || { echo "MISSING dir: $d" >&2; fail=1; }
done
[ -f "$COMMON/switch_work_c6/switch.h" ] || { echo "MISSING $COMMON/switch_work_c6/switch.h" >&2; fail=1; }
[ -f "$COMMON/include/fwdfast.h" ] || { echo "MISSING $COMMON/include/fwdfast.h" >&2; fail=1; }
for s in $SYMS; do
	[ -f "$s" ] || echo "WARN: not built yet: $s" >&2
done

echo "KDIR      : $K"
echo "TOOLCHAIN : $T"
echo "COMMON    : $COMMON"
echo "BACKEND   : $BACKEND"
echo "CROSS     : $CROSS"
[ $fail -eq 0 ] || exit 1

if [ -f "$K/Module.symvers" ]; then
	got=$(sha256sum "$K/Module.symvers" | awk '{print $1}')
	[ "$got" = "$SYMVERS_BASE" ] || \
		echo "WARNING: $K/Module.symvers is $got (baseline $SYMVERS_BASE)" >&2
fi

if [ "${CHECK_ONLY:-0}" = "1" ]; then
	echo "CHECK_ONLY=1: paths OK; make command:"
	echo "  make -C $K M=$BACKEND KBUILD_EXTRA_SYMBOLS=\"$SYMS\" ARCH=arm64 CROSS_COMPILE=$CROSS modules"
	exit 0
fi

make -C "$K" M="$BACKEND" KBUILD_EXTRA_SYMBOLS="$SYMS" ARCH=arm64 \
	CROSS_COMPILE="$CROSS" modules

rc=$?
if [ $rc -eq 0 ] && [ -f "$BACKEND/en7581_fp.ko" ]; then
	echo "en7581_fp.ko: $(stat -c %s "$BACKEND/en7581_fp.ko") B  sha256=$(sha256sum "$BACKEND/en7581_fp.ko" | awk '{print $1}')"
fi
exit $rc
