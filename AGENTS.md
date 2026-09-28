# Agent Workflow Notes

## Workspace layout (west)

The repository is a west "manifest repository": builds work as a
plain standalone clone, but inside a west workspace it gains the
third-party repositories declared in `west.yml` at the repo root,
grouped under `third_party/`.  Layout:

    <workspace>/            any directory holding .west/
        eastra/          this repository (the manifest repo)
        third_party/        west-managed third-party (west update)
            fatfs/

Bootstrap a fresh clone (from the repository checkout):

    pip install --user west
    python -m west init -l .
    python -m west update      # clones west.yml projects under third_party/

`cmake/west.cmake` walks up from the source tree looking for
`.west/` and exports `EAS_WEST_TOPDIR` (empty when built
standalone).  Configs that compile third-party sources
(CONFIG_FS_FATFS) require the workspace; everything else ignores
west.

## Configuration (defconfig + APPS)

Board defconfigs under `boards/<board>/defconfig` carry hardware
facts only (RAM, IRQ lines, which drivers the board wires up).
What ships on top -- samples, business features -- is app config:

    cmake -B build/stm32f407zg-explorer -DBOARD=stm32f407zg-explorer \
        -DAPPS="samples/audio;samples/blink"

Each APPS entry is a directory (its prj.conf merges over the seed)
or a .config fragment file; later entries win.  Samples live in
`samples/<name>/` (Kconfig + CMakeLists.txt + a self-enabling
prj.conf) and are picked up automatically: the directory name maps
to the gating symbol `CONFIG_SAMPLE_<NAME>` and samples/Kconfig
osources `samples/*/Kconfig`.  Fragments re-apply on every
regeneration and pin their symbols over menuconfig edits -- change
the fragment, not the .config.

## Commit policy

- **Never commit automatically.** After finishing a change, stop and report;
  wait for the user's explicit confirmation, then commit.
- Commit messages follow the repo style: `<subsystem>: <summary>`
  (e.g. `kernel: ...`, `net/tcp: ...`), with a body explaining the change.
- Always include the sign-off trailer, i.e. use `git commit -s`:
  `Signed-off-by: Chengdong Wang <wangcd91@gmail.com>`

## Build verification

- Style check (run before committing C/C++/CMake changes):
  - While iterating, check only the uncommitted work (fast):
    `python scripts/check_style.py --diff`
    (`--fix-c --diff` reformats those C/C++ files in place;
    `--diff <rev>` / `--diff A..B` check a commit or range).
  - `python scripts/check_style.py` (whole tree) must report all
    files clean before a release or a push.
- Target builds and host unit tests: **do not run them yourself.**  After
  committing, remind the user to run:
  - `cmake -B build/qemu_riscv64 -DBOARD=qemu/riscv64 && cmake --build build/qemu_riscv64`
  - `cmake -B build/qemu_riscv32 -DBOARD=qemu/riscv32 && cmake --build build/qemu_riscv32`
  - `cmake -B build_host -S test/host && cmake --build build_host`
    (note: several test files have pre-existing -Werror unused-variable failures;
    only regressions in files actually touched matter).

## stm32f407zg-explorer on-hardware debug loop

Board ↔ PC wiring (ALIENTEK Explorer V3, STM32F407-compatible part):

- ST-Link (USB): SWD flash/debug via OpenOCD.
- USB-serial (onboard CH340): console/shell on **COM4, 115200 8N1**.
- Ethernet: direct cable to the PC (net stack demos, `ping`/`tcp` tests).

Flash + boot (build first with `python run_board.py --build
stm32f407zg-explorer`, then from `build/stm32f407zg-explorer/`):

    openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
        -c "program eastra.elf verify" \
        -c "reset halt" \
        -c "resume [expr [mrw 0x08000004] & ~1]" \
        -c "shutdown"

Gotchas learned on this board:

- **`reset run` bricks the boot**: the part vectors into the system
  bootloader on every warm reset regardless of BOOT0.  Always `reset
  halt` then `resume` at the flash reset vector (read live from
  0x08000004, Thumb bit masked) -- see board CMakeLists `flash` target.
- OpenOCD config files resolve relative to the CWD: run it from the
  build directory (or pass absolute paths).  Its banner and `mdw`
  output go to **stderr** -- scripts must read stderr.
- Live register peeks work while the target runs (`-c init -c "mdw
  <addr>"` without halting): useful for IDR pin sampling and
  verifying what the driver actually wrote.  Each OpenOCD session
  costs ~0.5 s; per-sample wall-clock timing is coarse.
- `gpio get <pin>` re-muxes the pin as GPIO input and breaks any
  peripheral AF using it (PWM, capture) until the next reboot.

Serial shell interaction (pyserial, `pip install pyserial` present):

- The shell prints `$ ` prompts, echoes input, accepts `\r` or `\n`.
  Send a command, then read until the next `$ ` to sync -- command
  output may be delayed (e.g. `timer 3` sleeps before printing).
- Useful verification commands: `help`, `timer [sec]` (update-interrupt
  count), `timer cap [sec]` / `timer count [sec]` (pulse measurement on
  PA0/WK_UP -- press the button or jumper a PWM line over), `pwm [pct]
  [hz]` (TIM14_CH1/PF9, LED0 brightness = duty), `adc watch`, `button`.
- Coordinating button presses with a scripted window is flaky: prefer
  driving a known PWM into the capture pin over a jumper, or have the
  user press while a long window runs.
