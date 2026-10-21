# eastra

A small, teachable, preemptive real-time OS for bare-metal 32/64-bit
machines -- from context switch to shell to a TCP/IP stack.  It boots
on QEMU (`virt` machines) and on real hardware (ALIENTEK STM32F407ZG
Explorer), with an arch/board split meant to make porting
straightforward.

## Layout

| Directory   | Contents                                                       |
| ----------- | -------------------------------------------------------------- |
| `arch/`     | Architecture ports: `riscv` (M-mode, CLINT/PLIC), `arm` (Armv7-M: SysTick/NVIC/PendSV), `arm64` (GIC) |
| `kernel/`   | Scheduler, threads, semaphores, mutexes, events, message queues, tick timers, heap, IRQ dispatch |
| `drivers/`  | Driver framework + drivers (see below)                          |
| `subsys/`   | Console, shell, network stack (`net/`), input event bus (`input/`) |
| `samples/`  | Runnable examples: `blink`, `audio`, `button`, `ping`           |
| `lib/`      | Minimal libc, printk, utils                                     |
| `boards/`   | Board support (defconfig + devicetree + bring-up)               |
| `soc/`      | SoC glue (QEMU `virt`)                                          |
| `cmake/`    | Build helpers: `eas_library()`, Kconfig integration, toolchains |
| `scripts/`  | Devicetree generator, Kconfig driver, style checkers, PC-side test helpers |
| `test/`     | `host/` unit tests (CTest); `target/` on-device test suites     |

## Kernel

- Priority-preemptive round-robin scheduler; on Cortex-M the deferred
  context switch runs at lowest exception priority (tail-chaining
  aware) and survives spurious PendSV wakes.
- Threads with static or heap stacks, naming, and sleep/yield;
  suspend/resume and exit/delete are available, a thread whose entry
  returns terminates itself, and the idle thread reclaims heap-backed
  threads that exited.
- IPC: counting semaphores, recursive mutexes with priority
  inheritance, event groups, message queues.
- One-shot tick timers (`eas_timer`) with IRQ-safe ordered insert,
  start/stop from any context; monotonic clock with wrap-safe
  expiry comparisons (`CLOCK_EXPIRED`).
- Runtime IRQ registration (`eas_irq_connect`) over a fixed vector
  table, per-arch nesting policy.
- Bounded heap (`eas_malloc`/`calloc`/`free`) with alignment.

## Architecture ports and boards

The porting surface is `<eas/arch.h>`: context switch, IRQ
lock/restore, timer tick, CPU idle.  Three ports are in tree:

| Arch     | Core machinery                                             | Boards                                            |
| -------- | ---------------------------------------------------------- | ------------------------------------------------- |
| `riscv`  | M-mode trap vector, CLINT timer, PLIC interrupts           | `qemu/riscv64`, `qemu/riscv32` (QEMU `virt`)      |
| `arm`    | Armv7-M: vector table, PendSV switch, SysTick, NVIC         | `stm32f407zg-explorer` (real HW), `qemu/b-l475`   |
| `arm64`  | EL1 exceptions, GIC interrupts, generic timer               | `qemu/arm64` (QEMU `virt`)                        |

A Raspberry Pi 4B port (`raspi4b`, BCM2711) is in tree with its
GPIO/I2C/SPI/PL011 drivers.

The actively developed hardware target is **boards/stm32f407zg-explorer**
(ALIENTEK Explorer, STM32F407ZGT6 clone @ 168 MHz): all on-board
peripherals are brought up and exercised on target -- see the driver
table below.

## Devicetree and the driver framework

Drivers hang off a shared `struct device` (name / api / config / data /
init triple) declared per instance from the devicetree.  Boards carry
a `board.dts`; `scripts/dt/gen_dt.py` renders per-driver Jinja2
templates into `generated/dt_devices.h`, giving each instance a
`DT_<label>` device pointer and `DT_<label>_INIT()` hook.  Nodes may
group per-entry tuples as child nodes (used by `gpio-keys`).  Drivers
register via `eas_library()` with `WHOLE_ARCHIVE` and are gated by
Kconfig so an image composes to exactly what the board enables.

| Subsystem | Drivers                                                              |
| --------- | -------------------------------------------------------------------- |
| Serial    | `uart_16550` (RISC-V `virt`), `uart_pl011` (ARM), `uart_stm32` (USART) |
| GPIO      | `gpio_stm32`, `bcm2711_gpio`                                          |
| I2C       | `i2c_stm32` (hardware), `i2c_soft_stm32` (bit-bang), `bcm2711_i2c`     |
| SPI       | `bcm2711_spi`                                                          |
| I2S       | `i2s_stm32` -- double-buffered DMA playback + I2Sxext slave capture    |
| Audio     | ES8388 codec behind a generic codec class (routes, DAI, gain/ALC, volume) |
| SRAM      | `fsmc_sram_stm32` -- external SRAM on the FSMC bus (1 MB @ 0x68000000) |
| Ethernet  | `e1000` (QEMU virt NIC), `eth_stm32` (MAC + DMA, YT8512C RMII PHY)     |
| Input     | `gpio-keys` polling buttons with two-sample debounce over the input event bus |

## TCP/IP stack

`subsys/net` is a single-threaded lwIP-style stack: drivers post
received frames to a mailbox from ISR context; a net thread owns all
protocol state under one recursive core lock; periodic timers (ARP
aging, TCP retransmit) run from the same thread.

- **Buffers**: flat contiguous `nbuf`s with headroom push/pull and
  refcounts; the buffer pool set is described in the devicetree
  (`eas,nbuf-pools`: block classes from small control packets to full
  frames), served smallest-fit first without the heap or its lock in
  the RX interrupt, with the heap as overflow.  Fixed `memp` pools
  back TCP segments and bookkeeping structures.
- **Ethernet / ARP**: framing, broadcast tagging; ARP cache with
  pending queues (packets park until resolution) and aging.
- **IPv4**: routing/next-hop selection, header checksums, DF set on
  output (no fragment reassembly).
- **ICMP**: answers echo requests in place, mirroring the requester's
  payload; minimal ping client (the `ping` sample) with a 32-byte
  Windows-style payload.
- **UDP**: sockets with recv callbacks; RX checksum verification and
  length sanity.
- **TCP**: three-way handshake (active and passive, listener backlog
  with accept callbacks, simultaneous open), RFC 6298 RTT estimation
  with RTO backoff, fast retransmit on bare duplicate ACKs,
  out-of-order receive queue with in-order delivery, peer-window flow
  control with segment splitting and zero-window persist probes,
  graceful close through FIN_WAIT/TIME_WAIT (including half-close
  reception), and a receive window bounded by the out-of-order
  capacity.

Throughput on the Explorer board over 100 Mbit Ethernet: ~60 Mbit/s
UDP TX, ~40 Mbit/s UDP RX (flood), zero-corruption delivery.

## Samples and tests

- `samples/application/`: application samples -- each overrides
  the board's weak `main()` (eas/app.h) and self-starts at boot:
  `log_demo` (logging sequence), `lvgl_demo` (UI), `lvgl_studio` (full studio),
  `bleprph` (BLE peripheral advertising).
  At most ONE may be linked into an image (a second one fails the
  link with a duplicate main): build one standalone
  (`cmake -S samples/application/log_demo -B build/log_demo
  -DBOARD=<board>`) or select it with
  `-DMODULES=samples/application/log_demo` -- never group-expand
  this directory.
- `samples/commands/`: command-driven system demos (`blink`,
  `adc`, `audio`, `button`, `ping`, `pwm`, ...) -- modules only:
  `-DMODULES=samples/commands` takes the whole group, and a
  single one rides along from an application entry the same way;
  configuring one as a build entry is a configure-time error.
- `test/host/`: kernel data-structure unit tests under CTest, no
  toolchain or QEMU needed.
- `test/target/`: on-device suites -- `test_kernel` (scheduler/IPC),
  `test_net` (nbuf/routing unit tests + `test_udp`/`test_tcp`
  on-wire runs + `socktcp`/`sockudp`/`sockpoll` socket-layer runs +
  `netstress` UDP tx/rx/echo) and `test_periph`
  (gpio/i2c/spi).  PC-side peers live in `scripts/`:
  `test_net_helper.py` (`--board-ip` for real hardware),
  `netstress_helper.py`.

## Boot-time initialization (EAS_SYS_INIT)

Non-driver code registers into the boot sequence with
`EAS_SYS_INIT(fn, level, prio)` (include/eas/init.h): a linker-section
entry, gathered per level and run at the fixed points -- EARLY
(eas_boot, after the board, no services), PRE_SCHED (kernel objects
up, scheduler not yet), SYSTEM (main thread, once the console and
scheduler are up: subsystems needing thread context self-register
here -- logging drain 5, shell 10, the net chain 30/40/50/60 =
stack / board NIC facts / late DT phase / deployment config) and
APP (right before `main()` -- module auto-starts; N entries may
coexist).  Driver instances keep the
devicetree-generated bring-up (dt_init_early/dt_init_late, phandle
dependency order).  The application entry is `int main(void)`
(eas/app.h): the board's main thread calls it last, a linked app
overrides the weak default (WHOLE_ARCHIVE library required).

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

### 2. Build and flash the STM32F407ZG Explorer

Board defconfigs carry hardware facts only (RAM, IRQs, drivers);
which samples ship in the image is app config, selected with
`-DMODULES=<sample dir>`:

```
cmake -B build/stm32f407zg-explorer -DBOARD=stm32f407zg-explorer ^
      -DMODULES="samples/commands/audio;samples/commands/button" -GNinja
cmake --build build/stm32f407zg-explorer
cmake --build build/stm32f407zg-explorer --target flash   # OpenOCD + ST-Link
```

Each entry's `prj.conf` merges over the board defconfig (later
entries win); a `.config` fragment file works as an entry too.
Samples live under `samples/<name>/` -- Kconfig, CMakeLists.txt and
a self-enabling prj.conf -- and are discovered automatically; write
your own app directory to combine them or tune knobs.  The `flash`
target programs the ELF, verifies it, and resumes at the reset
vector.  With the audio sample in, on the shell try `audio play` /
`audio rec`; with blink, `blink on`.  PC-side peer for the ping and
net samples: `python scripts/test_net_helper.py --board-ip <board-ip>
--bind-ip <pc-eth-ip>`, ...

### 3. Edit the configuration

```
cmake --build build/qemu_riscv64 --target menuconfig
cmake --build build/qemu_riscv64
```

Common knobs: `CONFIG_TICKS_PER_SEC`, `CONFIG_MAIN_STACK_SIZE`,
`CONFIG_NET_*` (mailbox, thread, nbuf pool), `CONFIG_TCP_*` (MSS,
RTOs, segment pool, ooo queue), `CONFIG_ARP_*`, ...

`MODULES` fragments re-apply on every regeneration, so symbols they
set are pinned over menuconfig edits -- change the fragment, not the
`.config`.

### 4. Run host-side unit tests

```
cmake -B build_host -S test/host -GNinja
cmake --build build_host
ctest --test-dir build_host --output-on-failure
```

### 5. Use clang/lld instead of GCC

```
cmake -B build/qemu_riscv64-clang -DBOARD=qemu/riscv64 -DEAS_TOOLCHAIN=clang -GNinja
cmake --build build/qemu_riscv64-clang
cmake --build build/qemu_riscv64-clang --target qemu
```

### 6. Check code style

```
python scripts/check_style.py           # C + CMake, report only
python scripts/check_style.py --fix-c   # rewrite C/C++ files in place
```

### 7. Speed up rebuilds with a compiler cache

```
cmake -B build/qemu_riscv64 -DBOARD=qemu/riscv64 -DEAS_USE_CCACHE=ON -GNinja
```

`EAS_USE_CCACHE=ON` fronts the cross compiler with `ccache` from
`PATH`; pass a program name instead (e.g. `-DEAS_USE_CCACHE=sccache`)
to use another launcher.

## Licensing

All rights reserved.
