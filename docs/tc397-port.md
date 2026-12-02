# TC397 / TriCore port and LVGL demo

This port targets CPU0 of the Infineon KIT_A2G_TC397_5V_TFT (TriCore
TC1.6.2). The LVGL and kernel-test images have run on the kit through TRACE32.
Cold power-on and visual inspection of the LCD remain pending.
Other TC3xx derivatives need their own
memory map, clock setup and board wiring.

## Source baseline

- eastra: `eb1795f1d018dc808140243c4b3bd5b58acc945b`, from
  <https://github.com/EWYan/eastra>.
- Hardware/CSA reference: Zephyr `tc3xx_porting`,
  `46820714cdfd96dadfb46d09402c28223a3cd981`, from
  <https://github.com/EWYan/zephyr/tree/tc3xx_porting>.
- External LVGL: `85aa60d18b3d5e5588d7b247abf90198f07c8a63` (9.5.0),
  pinned in the assembly's `manifest.yaml`.

The workspace contains source snapshots, not Git clones: command-line Git
network transport was unavailable. Zephyr and LVGL were exported from local
Git objects at the stated commits. eastra was obtained through the GitHub
connector and its 631 downloaded files were verified against Git blob hashes.
The documentation image `docs/images/board_overview.jpg` could not be obtained
through that connector; it is not a source or build dependency. The upstream
file manifest and an unmodified baseline tar are retained beside the checkout
so that `scripts/export_eastra_patch.py` can produce a reviewable patch.

## Port layout and contracts

| Path | Responsibility |
| --- | --- |
| `arch/tricore` | Reset, CSA pool, exception tables, syscall/IRQ context switching, IRQ masking and STM tick |
| `soc/tc3xx` | CPU/safety ENDINIT, watchdogs, PLL/dividers, TC397 peripheral addresses |
| `boards/kit_a2g_tc397_5v_tft` | CPU0 DSRAM/PFlash layout, UART and LCD wiring, kernel startup |
| `drivers/serial/uart_tc3xx*` | ASCLIN0 polling console, P14.0 TX / P14.1 RX |
| `drivers/display/display_tc397*` | ILI9341 panel through the TFT kit's serial bridge |
| `samples/application/tc397_lvgl` | LVGL dashboard and independent D107 heartbeat |
| `test/target/kernel_test/test_tricore.c` | CSA reclamation and interrupt-preemption checks |

The reset path initializes a 64-byte-aligned CSA free list before the first
CALL, clears PCXI and installs ISP/BTV/BIV with CPU ENDINIT temporarily released.
The ISP write is protected on warm entry as well as during initial startup.
The vector tables have linker assertions for their alignment-dependent sizes.
Thread `sp` stores an encoded lower-context PCXI, not an ordinary stack pointer.
Each initial context has one lower and one upper CSA; SYSCALL and STM interrupts
save/restore both register classes through the same context-switch tail.
The vectors execute SVLCX before writing any lower-context argument register,
and DSYNC before C accesses saved CSA memory, following sections 4.2 and 4.9
of the [Infineon TC1.6.2 architecture manual, volume 1](https://www.infineon.com/assets/row/public/documents/10/44/infineon-aurix-architecture-vol1-usermanual-en.pdf).
All interrupt handlers run with IE clear, so nested ISR scheduling and SMP are
not supported. Each connected interrupt uses a distinct CPU priority; hardware
IRQ IDs are the SRC register byte offsets divided by four. STM0 SR0 is 192.

Architecture-owned CSA chains are released only after a thread is dormant.
The kernel calls `arch_thread_cleanup()` on deletion, idle reaping and immediate
reuse of an exited static TCB. Creation fails if an initial CSA pair cannot be
allocated. The boot context is released only after the first thread has started.

The clock setup follows the reference branch: 20 MHz crystal, 300 MHz CPU,
100 MHz STM/SPB and 100 MHz ASCLIN fast clock. Reuse requires matching stable
oscillator, SYS/PER PLL and CCU fields, including CPU0's divider; PLL lock alone
does not prove the frequency. Mismatched inherited clocks first switch to the
backup source before PLL power-down, reconfiguration and staged frequency ramp.
UART is 115200 8N1. Linker output
starts at uncached PFlash address `0xa0000000`; CPU0 uses 240 KiB DSRAM at
`0xd0000000`. The pool reserves 512 CSA records (32 KiB) by default. Eight
records remain behind LCX for the context-depletion trap path.

The TFT is **not** a conventional 9-bit SPI ILI9341 connection. Its bridge uses
10-bit commands, 16-bit data, a final dummy data word and a clock pulse after
CS goes high. GPIO-driven transport follows the reference sample's timing.
LCD pins are CS P20.6, SCLK P20.13, MOSI P20.14, backlight P15.0. The demo is
display-only; ADS7843 touch, DMA/QSPI acceleration, SMP, userspace and power
management are not implemented by this port.

## Build

Prerequisites: CMake 3.24+, GNU Make or Ninja, Python 3 with `kconfiglib`, `PyYAML` and
`jinja2`, a working `dtc`, and Infineon/HighTec `tricore-elf-gcc` supporting
`-mcpu=tc39xx` (GCC 11.3.1 is installed on the development machine). All
third-party sources must already exist; CMake never downloads them.

From the assembly root (parent of this checkout):

```powershell
./build_tc397.ps1 -Image lvgl
./build_tc397.ps1 -Image kernel
```

The Windows helper defaults to the tested GNU Make from AURIX Studio and the
workspace's `tools/dtc-source/dtc.exe`. Ninja 1.12.1 and 1.13.2 stalled even on
a minimal rule in this environment, so the successful builds used the
`MinGW Makefiles` generator. The helper accepts `-Python`, `-CrossCompile`
(prefix ending in `tricore-elf-`), `-Make`, optional `-Ninja`, `-Dtc`, `-Jobs`
and `-ConfigureOnly`. Use a fresh build directory when changing generators.
It creates separate build trees, exports Intel HEX, and never flashes or commits.

The local DTC is built from Linux v4.14's bundled DTC 1.4.4 with the shipped
lexer/parser and a small Windows file-I/O shim. Its GPL license, source blob
hashes and `build_dtc.ps1` are in `tools/dtc-source`; rebuild it with a host
MinGW GCC if needed. An independently installed DTC can be selected with `-Dtc`.
Equivalent portable commands (on a host where Ninja works):

```sh
cmake -S eastra -B build/tc397_lvgl -GNinja \
  -DBOARD=kit_a2g_tc397_5v_tft \
  -DMANIFEST="$PWD/manifest.yaml" \
  -DMODULES=samples/application/tc397_lvgl \
  -DCROSS_COMPILE=/path/to/bin/tricore-elf-
cmake --build build/tc397_lvgl

cmake -S eastra -B build/tc397_kernel -GNinja \
  -DBOARD=kit_a2g_tc397_5v_tft \
  -DMODULES=boards/kit_a2g_tc397_5v_tft/test.conf \
  -DCROSS_COMPILE=/path/to/bin/tricore-elf-
cmake --build build/tc397_kernel
```

The sample also works as the CMake source entry:
`-S eastra/samples/application/tc397_lvgl`, with the same BOARD and MANIFEST.
Expected artifacts after a successful build are `eastra.elf` and `eastra.map`;
the PowerShell helper additionally produces `eastra.hex`.

## Validation status and acceptance

Performed in this workspace:

- Source retrieval and upstream eastra blob verification.
- All 62,125 regular files in the Zephyr snapshot and 4,847 regular files in
  the LVGL snapshot match their pinned archives. The first copy check found
  1,029 missing LVGL files; those were restored and verified from the archive.
- Kconfig resolution for both LVGL and kernel-test configurations.
- Full CMake/DTC pipeline for both images: one ASCLIN and one TFT instance,
  early UART and late display initialization, correct DT_CONSOLE/DT_LCD.
- Manifest resolution to the external LVGL source path.
- Target compilation/linking using TriCore GCC 11.3.1; first-party code uses
  `-Wall -Wextra -Werror`. Pristine third-party LVGL retains its existing `-w`.
- All 12 host unit tests passed using MinGW GCC 11.2.0 and CTest, including
  LVGL raw-tick/millisecond wrap, fractional conversion and restart coverage.
  The host
  suite's stale heap source list and missing mutex dependencies were repaired.
  Host fixtures disable the workqueue because their architecture stub changes
  TCB pointers without running thread entries; an idle worker could never
  reach its semaphore wait. The target image includes the real workqueue and
  its target tests, which still require hardware execution.
- ELF32/TC1.6.2 entry `_boot` at `0xa0000000`, vector sizes/alignment, 512 CSA
  records, data/BSS boundaries, load ranges and remaining heap verified.
  Disassembly confirms ISP/BTV/BIV writes fall inside the CPU ENDINIT window,
  CSA initialization precedes the first CALL, and SVLCX precedes D4 use in
  IRQ/SYSCALL vectors. Explicit
  ELF program headers keep every programmed byte within PFlash.
- Both Intel HEX files have valid checksums, match their ELF section contents
  and contain no UCB/BMHD addresses. See `validation/image-checks.json` for hashes.
- Build-helper execution, patch whitespace checks and application to the
  original eastra snapshot with byte-for-byte comparison of changed/new files.
- A host MMIO model exercises the production clock functions in 23 scenarios,
  including cold reset, correct configuration with self-cleared RESLD, inherited
  200 MHz, mismatched PLL/CCU parameters and timeout handling. Restoring the old
  reuse predicate fails the 200 MHz regression. This does not validate hardware
  timing or replace board execution.

| Image | PFlash span (including alignment) | Static RAM incl. CSA/ISR stack | Kernel heap region |
| --- | ---: | ---: | ---: |
| LVGL | 226720 B | 133824 B | 111936 B |
| Kernel tests | 69320 B | 122304 B | 123456 B |

The heap figures are linker-reserved capacity, not runtime free-heap measurements.
User authorization on 2026-12-01 explicitly permitted builds and tests despite
the repository's default AGENTS.md restriction. Logs and machine-readable
results from that host run are retained under `validation/`.

The initial host run had no serial ports. clang-format 18.1.8 and cmakelint
1.4.3 pass for the C/header/CMake files changed by the review fixes. The full-tree
check also found formatting failures in unchanged files (including earlier port
files); all 105 CMake files pass. Unrelated formatting was not changed.

On 2026-12-02, the kit passed `test_tricore` and `test_kernel` at 115200 8N1.
The CSA free count returned to 485 after the reuse and deletion tests. On the
LVGL image, CPU0 read STM0 TIM0 at `0xf0001010`, reached the pixel-write
callback, and returned success for a 3200-pixel transfer. Over 24 seconds the
kernel tick rate measured 999.8 Hz, the uptime label advanced to 24 seconds,
and P13.0 changed state 48 times. All 226648 ELF load bytes matched PFlash.

To repeat the board checks:

1. Load the ELF through the board's normal debugger setup, starting at `_boot`
   so CSA and C runtime initialization are exercised. A reset-only boot also
   requires the board's existing valid BMHD to select this image. This project
   does not generate or alter UCB/BMHD contents.
2. On the kernel image's 115200 8N1 shell, run `test_tricore` and `test_kernel`.
   Save complete output. `test_tricore` checks 1000 immediate reuses of an
   exited TCB, 1000 never-run create/delete cycles, matching free CSA counts,
   and a higher-priority sleeper preempting a busy thread while D4/D8 survive.
3. On the LVGL image, check the full 320x240 dashboard, readable text, RGB565
   colors, changing uptime/CPU load and progress bar, and D107 blinking every
   500 ms. Compare uptime to wall time, not merely to the software tick.
4. Repeat after a cold power cycle and after warm reset. Inspect
   `tc_last_trap_class` / `tc_last_trap_tin` if execution parks in `tc_fatal`.
   Run repeated context tests and check that CSA availability does not drift.

The demo uses 64 KiB of LVGL heap, a 6400-byte draw buffer (320x10xRGB565),
an 8 KiB LVGL stack and an independent main-thread LED heartbeat. It avoids
assuming the external FSMC SRAM of eastra's STM32 board. Shared LVGL code now
converts kernel ticks to milliseconds and explicitly selects RGB565. The clock
accumulates unsigned tick deltas and retains the fractional remainder, so raw
tick wrap remains continuous at non-1000 Hz frequencies and frequent reads do
not lose time. Each LVGL start resets the time origin; the single LVGL thread
must read the clock at least once per complete 32-bit kernel tick cycle.
