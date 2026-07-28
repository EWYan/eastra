#
 # Copyright (c) 2026 eastra contributors
 #
 # Build the eastra kernel for the QEMU virt RISC-V64 board.
 #
 #   make            build kernel.elf
 #   make qemu       boot it under qemu-system-riscv64
 #   make clean
 #

TOP          := $(CURDIR)
ROOT         := $(abspath $(CURDIR)/../..)
BUILD_DIR    := $(ROOT)/build/qemu_riscv64

CROSS_COMPILE ?= riscv64-unknown-elf-
CC            := $(CROSS_COMPILE)gcc
LD            := $(CROSS_COMPILE)ld
OBJCOPY       := $(CROSS_COMPILE)objcopy
OBJDUMP       := $(CROSS_COMPILE)objdump

QEMU          := qemu-system-riscv64

ARCH          := rv64imac_zicsr
ABI           := lp64

CFLAGS  := -march=$(ARCH) -mabi=$(ABI) -mcmodel=medany -mno-relax
CFLAGS  += -ffreestanding -fno-common -ffunction-sections -fdata-sections
CFLAGS  += -fno-omit-frame-pointer -Os -g -Wall -Wextra -Werror
CFLAGS  += -std=c11

# Include paths.
INC  := -I$(ROOT)/include -I$(ROOT)/kernel
INC  += -I$(ROOT)/arch/riscv64 -I$(ROOT)/arch/riscv64/include
INC  += -I$(ROOT)/boards/qemu_riscv64 -I$(ROOT)/boards/qemu_riscv64/include
INC  += -I$(ROOT)/lib/libc/eas/include
CFLAGS += $(INC)

ASFLAGS := $(CFLAGS)

LDFLAGS := -T $(ROOT)/boards/qemu_riscv64/lscript.ld -nostdlib -static
LDFLAGS += -Wl,--gc-sections -Wl,-Map=$(BUILD_DIR)/kernel.map
LDFLAGS += -Wl,--defsym=CONFIG_EAS_ISR_STACK_SIZE=4096
LDLIBS  := -lgcc

# ---- Sources --------------------------------------------------------------

ARCH_SRCS := \
	arch/riscv64/trap_vector.S  \
	arch/riscv64/trap.c         \
	arch/riscv64/clint.c        \
	arch/riscv64/plic.c         \
	arch/riscv64/thread.c       \
	arch/riscv64/irq.c          \
	arch/riscv64/syscall.c      \
	arch/riscv64/cpu_idle.c

KERNEL_SRCS := \
	kernel/init.c              \
	kernel/arch_stub.c         \
	kernel/mm.c                \
	kernel/sched.c             \
	kernel/thread.c            \
	kernel/clock.c             \
	kernel/irq.c              \
	kernel/sem.c              \
	kernel/mutex.c            \
	kernel/event.c            \
	kernel/timer.c

LIBC_SRCS := \
	lib/libc/eas/source/string/mem.c  \
	lib/libc/eas/source/string/str.c

HEAP_SRCS := \
	lib/heap/heap_init.c       \
	lib/heap/heap_malloc.c     \
	lib/heap/heap_free.c       \
	lib/heap/heap_extra.c      \
	lib/heap/heap_info.c

UTILS_SRCS := \
	lib/utils/ringbuf.c        \
	lib/utils/printk.c

SHELL_SRCS := \
	subsys/shell/shell.c

CONSOLE_SRCS := \
	subsys/console/stream.c \
	subsys/console/console.c

TEST_SRCS := \
	test/target/test_thread.c \
	test/target/test_sem.c \
	test/target/test_mm.c \
	test/target/test_sched.c \
	test/target/test_mutex.c \
	test/target/test_event.c

BOARD_SRCS := \
	boards/qemu_riscv64/boot.S        \
	boards/qemu_riscv64/system.c      \
	drivers/serial/uart.c             \
	drivers/serial/uart_16550.c       \
	boards/qemu_riscv64/main.c

SRCS := $(addprefix $(ROOT)/,$(ARCH_SRCS) $(KERNEL_SRCS) $(LIBC_SRCS) $(HEAP_SRCS) $(UTILS_SRCS) $(SHELL_SRCS) $(CONSOLE_SRCS) $(TEST_SRCS) $(BOARD_SRCS))

# Strip the $(ROOT)/ prefix so object files mirror the source tree under
# $(BUILD_DIR)/ rather than nesting from the filesystem root.
RELSRCS := $(patsubst $(ROOT)/%,%,$(SRCS))
OBJS := $(patsubst %.S,$(BUILD_DIR)/%.o,$(patsubst %.c,$(BUILD_DIR)/%.o,$(RELSRCS)))
DEPS := $(OBJS:.o=.d)

# ---- Rules ----------------------------------------------------------------

ELF := $(BUILD_DIR)/kernel.elf

all: $(ELF)

$(ELF): $(OBJS) $(ROOT)/boards/qemu_riscv64/lscript.ld
	@mkdir -p $(dir $@)
	@echo "  LD      $@"
	@$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)
	@$(OBJDUMP) -D $@ > $(BUILD_DIR)/kernel.asm
	@$(OBJDUMP) -t $@ | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $(BUILD_DIR)/kernel.sym

vpath %.c $(ROOT)
vpath %.S $(ROOT)

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	@echo "  CC      $<"
	@$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	@echo "  AS      $<"
	@$(CC) $(ASFLAGS) -MMD -MP -c -o $@ $<

qemu: $(ELF)
	@echo "  QEMU    $<"
	@$(QEMU) -machine virt -bios none -kernel $(ELF) -m 128M -nographic -smp 1

clean:
	@rm -rf $(BUILD_DIR)

-include $(DEPS)

.PHONY: all qemu clean
