#
# Copyright (c) 2026 eastra contributors
#
# Convenience wrapper around the CMake + Kconfig build.
#
#   make BOARD=qemu_riscv64                  configure + build eastra.elf (gcc)
#   make BOARD=qemu_riscv64 TOOLCHAIN=clang  ... with clang/lld instead
#   make BOARD=qemu_riscv64 qemu             build and boot under QEMU
#   make BOARD=qemu_riscv64 menuconfig       edit configuration (kconfiglib)
#   make BOARD=qemu_riscv64 clean
#   make test                                host-side unit tests (ctest)
#
# TOOLCHAIN defaults to "gcc"; set to "clang" to use LLVM/Clang + lld.
# Each (BOARD,TOOLCHAIN) pair gets its own build directory so the two
# toolchains can coexist without clobbering each other.
#

BOARD      ?= qemu_riscv64
TOOLCHAIN  ?= gcc
ROOT       := $(CURDIR)

# Build directory includes the toolchain so gcc/clang trees don't mix.
BUILD_DIR  := build/$(BOARD)-$(TOOLCHAIN)

GENERATOR  ?= Ninja
ifeq ($(GENERATOR),Ninja)
  BUILD_TOOL := ninja
else
  BUILD_TOOL := make
endif

CMAKE      := cmake
KCONFIGLIB_CONFIG ?= $(BUILD_DIR)/.config
export KCONFIG_CONFIG := $(abspath $(KCONFIGLIB_CONFIG))
export srctree        := $(ROOT)
export BOARD

# ARCH must be exported for kconfiglib: the root Kconfig expands
# $(ARCH) in its osource line at parse time.  It is derived from the
# board's board.cmake (the same source CMake uses) so the two paths
# never disagree.  (sed is avoided because the ')' in set(...) breaks
# make's $(shell ...).)
EAS_BOARD_ARCH := $(shell awk '/^set.EAS_BOARD_ARCH/ { gsub(/[^a-z0-9_-]/, "", $$2); print $$2 }' \
    $(ROOT)/boards/$(BOARD)/board.cmake 2>/dev/null)
ARCH ?= $(EAS_BOARD_ARCH)
export ARCH

# Forward TOOLCHAIN to CMake as -DEAS_TOOLCHAIN; empty for the default
# (gcc) so plain "cmake -DBOARD=..." stays equivalent.
ifneq ($(TOOLCHAIN),gcc)
  CMAKE_OPTS += -DEAS_TOOLCHAIN=$(TOOLCHAIN)
endif

.PHONY: all qemu menuconfig guiconfig defconfig savedefconfig test clean distclean

all: $(BUILD_DIR)/build.ninja
	@$(CMAKE) --build $(BUILD_DIR)
	@if [ -f $(BUILD_DIR)/compile_commands.json ]; then \
	    cp $(BUILD_DIR)/compile_commands.json $(ROOT)/compile_commands.json; \
	fi

qemu: all
	@$(CMAKE) --build $(BUILD_DIR) --target qemu

$(BUILD_DIR)/build.ninja: CMakeLists.txt Kconfig
	@$(CMAKE) -B $(BUILD_DIR) -DBOARD=$(BOARD) -G $(GENERATOR) $(CMAKE_OPTS)

menuconfig: $(BUILD_DIR)/build.ninja
	@menuconfig $(ROOT)/Kconfig
	@$(CMAKE) --build $(BUILD_DIR)

guiconfig: $(BUILD_DIR)/build.ninja
	@guiconfig $(ROOT)/Kconfig
	@$(CMAKE) --build $(BUILD_DIR)

defconfig: $(BUILD_DIR)/build.ninja
	@defconfig --kconfig $(ROOT)/Kconfig \
	    $(ROOT)/boards/$(BOARD)/$(BOARD)_defconfig
	@$(CMAKE) --build $(BUILD_DIR)

savedefconfig: $(BUILD_DIR)/build.ninja
	@savedefconfig --kconfig $(ROOT)/Kconfig \
	    --out $(BUILD_DIR)/defconfig.out
	@echo "Minimal config saved to $(BUILD_DIR)/defconfig.out"

# Host-side unit tests (native compiler, independent of BOARD).
test:
	@$(CMAKE) -B build_host -S test/host $(CMAKE_OPTS)
	@$(CMAKE) --build build_host
	@ctest --test-dir build_host --output-on-failure

clean:
	@rm -rf $(BUILD_DIR) build_host

distclean:
	@rm -rf build build_host
