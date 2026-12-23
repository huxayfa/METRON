# METRON build system
#
# Host simulator (default):
#   make            build the host kernel library and all host tests
#   make test       run host unit/integration/failure tests + Python tests
#   make bench      build and run host-side benchmarks
#
# RISC-V target (requires clang/lld with the riscv32 target):
#   make target     build target kernel tests into build/riscv32/
#   make qemu-test  run them under qemu-system-riscv32 (QEMU_RISCV32=...)
#
# `make experiments` reruns the experiment suite (see docs/benchmark-methodology.md).

BUILD ?= build
EXTRA_CFLAGS ?=
HOST_CC ?= cc
CLANG ?= clang
PYTHON ?= python3
QEMU_RISCV32 ?= qemu-system-riscv32

HOST_CFLAGS := -std=c11 -O2 -g -Wall -Wextra -Wpedantic -Wshadow \
	-Wstrict-prototypes -Wmissing-prototypes -Wvla -Wformat=2 \
	-MMD -MP -Iinclude -Isrc/kernel -Isimulator -Itests $(EXTRA_CFLAGS)
HOST_LDFLAGS :=

RISCV_CFLAGS := --target=riscv32-unknown-elf -march=rv32imac -mabi=ilp32 \
	-ffreestanding -nostdlib -O2 -g -Wall -Wextra -Wshadow \
	-MMD -MP -Iinclude -Isrc/kernel -Isrc/arch/riscv32_virt/include $(EXTRA_CFLAGS)
RISCV_LDFLAGS := -fuse-ld=lld -nostdlib -Wl,--gc-sections \
	-Wl,-T,src/arch/riscv32_virt/linker.ld

KERNEL_SRCS := \
	src/kernel/kernel.c \
	src/scheduler/sched.c \
	src/task/task.c \
	src/timer/timer.c \
	src/interrupt/irq.c \
	src/interrupt/deferred.c \
	src/sync/mutex.c \
	src/sync/semaphore.c \
	src/sync/event.c \
	src/memory/pool.c \
	src/memory/stack.c \
	src/trace/trace.c

HOST_ARCH_SRCS := src/arch/posix_sim/sim_arch.c
RISCV_ARCH_SRCS := \
	src/arch/riscv32_virt/boot.S \
	src/arch/riscv32_virt/trap.S \
	src/arch/riscv32_virt/arch.c \
	src/arch/riscv32_virt/uart.c \
	src/arch/riscv32_virt/clint.c \
	src/kernel/string.c

HOST_KERNEL_OBJS := $(patsubst %.c,$(BUILD)/host/obj/%.o,$(KERNEL_SRCS) $(HOST_ARCH_SRCS))
HOST_TEST_SRCS := $(sort $(wildcard tests/unit/*.c tests/integration/*.c tests/failure/*.c))
HOST_TESTS := $(patsubst tests/%.c,$(BUILD)/host/tests/%,$(HOST_TEST_SRCS))
HOST_ALL_TESTS := $(HOST_TESTS)
HOST_BENCH_SRCS := $(sort $(wildcard benchmarks/host/*.c))
HOST_BENCHES := $(patsubst benchmarks/host/%.c,$(BUILD)/host/benchmarks/%,$(HOST_BENCH_SRCS))

RISCV_TEST_SRCS := $(sort $(wildcard tests/target/*.c))
RISCV_BENCH_SRCS := $(sort $(wildcard benchmarks/target/*.c))
RISCV_TESTS := $(patsubst tests/target/%.c,$(BUILD)/riscv32/tests/%,$(RISCV_TEST_SRCS))
RISCV_BENCHES := $(patsubst benchmarks/target/%.c,$(BUILD)/riscv32/benchmarks/%,$(RISCV_BENCH_SRCS))
RISCV_KERNEL_OBJS := $(patsubst %.c,$(BUILD)/riscv32/obj/%.o,$(KERNEL_SRCS)) \
	$(patsubst %.S,$(BUILD)/riscv32/obj/%.o,$(filter %.S,$(RISCV_ARCH_SRCS))) \
	$(patsubst %.c,$(BUILD)/riscv32/obj/%.o,$(filter %.c,$(RISCV_ARCH_SRCS)))

.PHONY: all host target test qemu-test bench qemu-bench experiments clean format-check

all: host

host: $(HOST_TESTS)

target: $(RISCV_TESTS)

$(BUILD)/host/obj/%.o: %.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) -c $< -o $@

$(BUILD)/host/tests/%: tests/%.c $(HOST_KERNEL_OBJS)
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) $< $(HOST_KERNEL_OBJS) $(HOST_LDFLAGS) -o $@

$(BUILD)/host/benchmarks/%: benchmarks/host/%.c $(HOST_KERNEL_OBJS)
	@mkdir -p $(dir $@)
	$(HOST_CC) $(HOST_CFLAGS) $< $(HOST_KERNEL_OBJS) $(HOST_LDFLAGS) -o $@

$(BUILD)/riscv32/obj/%.o: %.c
	@mkdir -p $(dir $@)
	$(CLANG) $(RISCV_CFLAGS) -c $< -o $@

$(BUILD)/riscv32/obj/%.o: %.S
	@mkdir -p $(dir $@)
	$(CLANG) $(RISCV_CFLAGS) -c $< -o $@

$(BUILD)/riscv32/tests/%: tests/target/%.c $(RISCV_KERNEL_OBJS)
	@mkdir -p $(dir $@)
	$(CLANG) $(RISCV_CFLAGS) $< $(RISCV_KERNEL_OBJS) $(RISCV_LDFLAGS) -o $@

$(BUILD)/riscv32/benchmarks/%: benchmarks/target/%.c $(RISCV_KERNEL_OBJS)
	@mkdir -p $(dir $@)
	$(CLANG) $(RISCV_CFLAGS) $< $(RISCV_KERNEL_OBJS) $(RISCV_LDFLAGS) -o $@

test: host
	@set -e; for t in $(HOST_ALL_TESTS); do \
		echo "== $$t"; ./$$t; \
	done
	@echo "== python tests"
	$(PYTHON) -m pytest -q tests/python

qemu-test: target
	@set -e; for t in $(RISCV_TESTS); do \
		echo "== $$t"; scripts/run-qemu.sh $$t; \
	done

qemu-bench: $(RISCV_BENCHES)
	@for b in $(RISCV_BENCHES); do \
		echo "== $$b"; scripts/run-qemu.sh $$b 60 || exit 1; \
	done

bench: $(HOST_BENCHES)
	@set -e; for b in $(HOST_BENCHES); do \
		echo "== $$b"; ./$$b; \
	done

experiments:
	$(PYTHON) tools/run_experiments.py --out experiments/results

format-check:
	@scripts/check-format.sh

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
