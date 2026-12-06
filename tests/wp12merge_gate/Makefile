# SPDX-License-Identifier: GPL-2.0
# wp12merge_gate: unified regression gates (C1-C5/C19/P4/Q1) for the
# EN7581 backend, built as an external module.
#
# Repository-adapted Makefile.  The lab original
# (Makefile.lab-original) points at /home/free/... absolute paths.
#
# Build from the opros_build root:
#   make -C <patched kernel> M=$PWD/opros_dev/tests/wp12merge_gate \
#        COMMON=$PWD/opros_fwdfast/modules ARCH=arm64 \
#        CROSS_COMPILE=aarch64-openwrt-linux-musl- modules
#
# COMMON/MODROOT/SWITCHDIR may also be passed as environment variables.

# opros_build layout: this dir = opros_build/opros_dev/tests/wp12merge_gate
# COMMON = opros_build/opros_fwdfast/modules (switch_work_c6 + include + symvers)
COMMON ?= $(src)/../../../opros_fwdfast/modules
MODROOT ?= $(COMMON)
SWITCHDIR ?= $(COMMON)/switch_work_c6

obj-m := wp12merge_gate.o
wp12merge_gate-y := src/en7581_main.o src/en7581_dts.o src/en7581_hw.o \
	src/en7581_abi_check.o src/en7581_qdma.o src/en7581_ring.o \
	src/en7581_txrx.o src/en7581_stats.o src/en7581_gsw.o \
	src/en7581_switch_ops.o src/en7581_dp.o src/en7581_phy.o \
	src/merge_gate_core.o src/merge_gate_c1.o src/merge_gate_c2.o \
	src/merge_gate_c3.o src/merge_gate_c4.o src/merge_gate_c5.o \
	src/merge_gate_p4.o src/merge_gate_q1.o src/merge_gate_c19.o \
	src/merge_gate_main.o

ccflags-y := -I$(src)/src -I$(SWITCHDIR) -I$(COMMON)/include

KBUILD_EXTRA_SYMBOLS := $(SWITCHDIR)/Module.symvers \
	$(COMMON)/packet_hook/Module.symvers \
	$(COMMON)/phy_helper/Module.symvers
export KBUILD_EXTRA_SYMBOLS
