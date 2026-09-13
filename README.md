# eastra

A small, preemptive real-time kernel for bare-metal 32/64-bit RISC-V
(RISC-V M-mode), built for learning how an RTOS works from the CLINT
timer up to a shell.  It boots on QEMU's `virt` machine today; the
arch/board split is meant to make porting to real silicon straightforward.

## What's here

| Directory  | Contents                                                   |
| ---------- | --------------------------------------------------------- |
| `arch/`    | RISC-V port: trap entry, context switch, CLINT/PLIC, CSR  |
| `kernel/`  | Scheduler, threads, mutex/sem/event, timers, heap, IRQ    |
| `drivers/` | Serial (UART 16550)                                       |
| `subsys/`  | Console, shell                                            |
| `lib/`     | Minimal libc, utils (printk), heap implementation         |
| `boards/`  | Board support: `qemu/riscv32`, `qemu/riscv64`             |
| `soc/`     | SoC support: `qemu_virt_riscv`                             |
| `cmake/`   | Build helpers: eas_library(), Kconfig, flags, targets     |
| `scripts/` | Kconfig driver, style checkers                            |
| `test/`    | `host/` unit tests; `target/` on-device kernel tests      |

## Features

- Priority-preemptive scheduler with `eas_sched_lock()`/`unlock()`
- Threads, semaphores, mutexes (with priority inheritance), event groups
- Software timers driven by the kernel tick
- Kconfig-based configuration (`menuconfig`, defconfigs per board)
- Architecture abstraction via `<eas/arch.h>` porting interface, with arch/boards/soc split
- Compiler abstraction via `cmake/toolchains/` per-compiler/arch flag layers (GCC and Clang)
- Driver abstraction via `<eas/device.h>` api/config/data triple, with shared `struct device` layout
- Shell with linker-collected command table
- Host-side unit tests plus target-side tests (run on QEMU via `test_kernel`)

## Prerequisites

On Ubuntu 24.04:

```
sudo apt install cmake ninja-build gcc-riscv64-unknown-elf qemu-system-misc \
                 python3 python3-pip clang-format
pip install kconfiglib
```

For the CMake style checker (optional): `pip install cmakelint`

Use `clang/lld` instead of GCC if you prefer (see `-DEAS_TOOLCHAIN`
below).

## Getting started

### 1. Build and boot on QEMU (RISC-V 64-bit)

```
cmake -B build/qemu_riscv64 -DBOARD=qemu/riscv64 -GNinja
cmake --build build/qemu_riscv64
cmake --build build/qemu_riscv64 --target qemu
```

You should see the boot banner and a shell prompt:

```
[eastra] qemu_riscv64 boot

[eastra] main_entry...
$
```

Type `help` to list shell commands, or `test_kernel` to run the
on-target kernel test suite.

### 2. Edit the configuration

```
cmake --build build/qemu_riscv64 --target menuconfig
cmake --build build/qemu_riscv64
```

Common knobs: `CONFIG_TICKS_PER_SEC`, `CONFIG_NR_IRQS`,
`CONFIG_THREAD_NAME_SIZE`, `CONFIG_MAIN_STACK_SIZE`, ...

### 3. Run host-side unit tests

The host tests compile parts of the kernel against a native compiler
and run under CTest -- no cross toolchain or QEMU needed:

```
cmake -B build_host -S test/host -GNinja
cmake --build build_host
ctest --test-dir build_host --output-on-failure
```

### 4. Use clang/lld instead of GCC

```
cmake -B build/qemu_riscv64-clang -DBOARD=qemu/riscv64 -DEAS_TOOLCHAIN=clang -GNinja
cmake --build build/qemu_riscv64-clang
cmake --build build/qemu_riscv64-clang --target qemu
```

### 5. Check code style

```
python scripts/check_style.py           # C + CMake, report only
python scripts/check_style.py --fix-c   # rewrite C/C++ files in place
```

## Licensing

All rights reserved.
