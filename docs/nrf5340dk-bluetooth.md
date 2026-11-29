# nRF5340DK dual-core build & flash guide (eastra + NimBLE Bluetooth)

This document describes how to bring up a complete dual-core
Bluetooth development environment on the nRF5340DK:

```
┌─ Application Core (Cortex-M33) ─────────────┐   ┌─ Network Core ───────────────┐
│ eastra + NimBLE Host (bleprph sample)       │   │ NCS hci_ipc firmware         │
│                                             │   │ (SoftDevice Controller)      │
│  subsys/bluetooth/nimble/                   │   │                              │
│    npl/npl_os_eas.c    NPL OS adaptation    │◄──┤ RPMsg static vrings (openamp)│
│    transport/hci_rpmsg.c RPMsg HCI transport┼─IPC─► endpoint "nrf_bt_hci"      │
│                                             │ch0 │                              │
│  shared RAM 0x20070000–0x2007FFFF (64 KB)   │ch1 │ HCI frames = H4 format       │
└─────────────────────────────────────────────┘   └──────────────────────────────┘
```

- The app core runs **eastra + NimBLE Host** (the Bluetooth
  subsystem, `subsys/bluetooth/`)
- The net core runs **Nordic's stock hci_ipc firmware** (BLE
  Controller, from the nRF Connect SDK)
- The cores exchange HCI packets over the IPC peripheral
  (16-channel doorbells) + shared RAM (RPMsg static vrings)
- eastra's board bring-up (`boards/nrf5340dk/system.c`) starts the
  shared clocks (LFCLK SYNTH / 32 MHz crystal) and marks the net
  core's bus access as Secure (SPU EXTDOMAIN) -- prerequisites for
  the net core firmware to run at all.  Releasing the net core
  (`RESET.NET.FORCEOFF`) is done by the generic RPMsg subsystem
  (`subsys/ipc`) via `mailbox_release_peer()` when the link comes
  up, guaranteeing the net core starts with the shared memory
  zeroed and republished

---

## 1. Requirements

| Tool | Purpose | Reference on this machine |
|------|---------|--------------------------|
| Arm GNU Toolchain (`arm-none-eabi-gcc`) | app core build | 13.x+, on PATH |
| CMake + Ninja | app core build | 3.24+ |
| Python 3 + kconfiglib + jinja2 + pyyaml + pyserial | eastra build / serial | `pip install kconfiglib jinja2 pyyaml pyserial` |
| dtc (device tree compiler) | eastra devicetree | on PATH |
| nRF Connect SDK v3.4.1 | net core (hci_ipc) sources | `C:\repos\ncs\v3.4.1` (west workspace) |
| NCS toolchain | west build environment | `C:\ncs\toolchains\...`, see activation below |
| SEGGER JLink (>= V8) | flashing (on-board JLink OB) | `C:\Program Files\SEGGER\JLink_V924a\JLink.exe` |
| USB cable x 1 | to the DK **debug port** (JLink OB + dual VCOM serial) | - |

### 1.1 eastra external content root

```
C:\repos\easproject\           <- external root = manifest directory
├── manifest.yaml              <- single source of truth: platform/projects(name/url/rev/path)/apps
├── apps\
│   └── ble_demo\              <- demo product app (declared in the manifest)
├── eastra\                    <- platform checkout (build entry, platform.path)
└── third_party\
    ├── fatfs\
    └── mynewt-nimble/         <- NimBLE sources (managed by repos.py at the pinned rev)
```

Multi-repository management (clone / status / align pins):

```powershell
python C:\repos\easproject\eastra\scripts\external\repos.py `
        C:\repos\easproject\manifest.yaml status    # per repo: ok/mismatch/dirty/missing
python C:\repos\easproject\eastra\scripts\external\repos.py `
        C:\repos\easproject\manifest.yaml fetch --force  # clone missing + align pins (resets local changes)
```

**Build from the platform checkout, pointing at the manifest with
`-DMANIFEST`** (the manifest's apps merge in automatically; no
product CMake needed):

```powershell
cmake -S C:\repos\easproject\eastra -B C:\repos\easproject\build\nrf5340dk `
      -DBOARD=nrf5340dk -GNinja -DMANIFEST=C:\repos\easproject\manifest.yaml `
      -DMODULES="samples/application/bleprph"
cmake --build C:\repos\easproject\build\nrf5340dk
```

> The Bluetooth subsystem (`CONFIG_BLUETOOTH`) requires the clone
> the manifest points at; when missing, CMake fails with a hint to
> manage it via repos.py.  (When building inside the eastra repo
> with `build.py`, pass `--ext C:\repos\easproject\manifest.yaml`.)

### 1.2 NCS environment activation (for net core builds)

The NCS workspace root (`C:\repos\ncs\v3.4.1`) carries an
`activate.ps1`:

```powershell
cd C:\repos\ncs\v3.4.1
. .\activate.ps1               # dot-source; the variables live in this session
```

---

## 2. Application core: eastra build & flash

### 2.1 Configure + build

```powershell
cd C:\repos\easproject
cmake -B build/nrf5340dk -DBOARD=nrf5340dk -GNinja -DMODULES="samples/application/bleprph"
cmake --build build/nrf5340dk
```

Artifact: `build/nrf5340dk/eastra.elf`

Notes:

- `-DMODULES="samples/application/bleprph"` pulls in the Bluetooth
  peripheral sample (the `bt` shell command; the sample's
  `prj.conf` enables `CONFIG_BLUETOOTH=y`)
- With Bluetooth on, the linker script automatically shrinks kernel
  RAM to `0x20070000` (below the shared memory); with it off, the
  full 512 KB returns -- no manual adjustment
- Key settings (the `Bluetooth` menu in menuconfig): shared memory
  base/size (`BT_HCI_IPC_SHM_BASE/SIZE`, default
  `0x20070000/0x10000`, must match the net core firmware), thread
  stacks/priorities.  The RPMsg buffer size and IPC channel numbers
  are wire-protocol constants fixed by the peer firmware
  (`BT_RPMSG_*` in `hci_rpmsg.c`), not configuration

### 2.2 Flash (app core)

```powershell
cmake --build build/nrf5340dk --target flash
```

The flash target picks the tool by priority **nrfjprog -> JLink ->
pyocd**, device `nrf5340_xxaa_app`.  This machine uses JLink
(`C:\Program Files\SEGGER\JLink*`); the equivalent manual command:

```powershell
& "C:\Program Files\SEGGER\JLink_V924a\JLink.exe" `
    -device nrf5340_xxaa_app -If swd -Speed 4000 -NoGui 1 `
    -CommandFile flash_app.jlink     # loadfile eastra.elf; r; g; qc
```

---

## 3. Network core: hci_ipc firmware build & flash

### 3.1 Build (inside the NCS workspace)

```powershell
cd C:\repos\ncs\v3.4.1
. .\activate.ps1

# default = SoftDevice Controller (recommended, prebuilt stack)
west build -b nrf5340dk/nrf5340/cpunet `
    -d build-hciipc zephyr\samples\bluetooth\hci_ipc --pristine=always
```

Artifact: `build-hciipc\hci_ipc\zephyr\zephyr.hex` (and `.elf`)

Optional variants:

```powershell
# Zephyr open-source link layer instead of the prebuilt SDC
west build -b nrf5340dk/nrf5340/cpunet -S bt-ll-sw-split `
    -d build-hciipc-sw zephyr\samples\bluetooth\hci_ipc --pristine=always

# Debug build: net core console logging on VCOM1 (needs bigger
# stacks; the default 512B overflows).  dbg-console.conf needs
# CONFIG_SERIAL/UART_CONSOLE/LOG_MODE_IMMEDIATE +
# CONFIG_MAIN_STACK_SIZE=2048 + CONFIG_SYSTEM_WORKQUEUE_STACK_SIZE=1536
west build -b nrf5340dk/nrf5340/cpunet -S bt-ll-sw-split `
    -d build-hciipc-dbg zephyr\samples\bluetooth\hci_ipc --pristine=always `
    -- -DEXTRA_CONF_FILE="C:\path\to\dbg-console.conf"
```

### 3.2 Flash (net core)

```powershell
west flash -d build-hciipc
```

west flash goes through nrfutil (device `nrf5340_xxaa_net`) and
resets the net core when done.

**On readback-protection (AP-Protect) errors**:

```powershell
west flash --recover -d build-hciipc
```

> WARNING: **`--recover` erases both cores' flash entirely**
> (including the app core firmware) -- reflash the app core
> afterwards (see 2.2).

### 3.3 Manual JLink flashing (net core, optional)

A powered-down net core (an app core reset re-asserts
`RESET.NET.FORCEOFF`) has its SWD access port closed -- JLink
cannot connect directly.  Order: release FORCEOFF via the app
core, then flash the net core:

`release.jlink`:
```
si swd
speed 1000
device nrf5340_xxaa_app
connect
w4 0x50005614 0        # RESET.NET.FORCEOFF = 0 (power the net core)
qc
```

`flash_net.jlink`:
```
si swd
speed 1000
device nrf5340_xxaa_net
autoconnect 1
loadfile C:/repos/ncs/v3.4.1/build-hciipc/hci_ipc/zephyr/zephyr.elf
qc
```

```powershell
& "C:\Program Files\SEGGER\JLink_V924a\JLink.exe" -If swd -Speed 1000 -NoGui 1 -CommandFile release.jlink
Start-Sleep 1
& "C:\Program Files\SEGGER\JLink_V924a\JLink.exe" -If swd -Speed 1000 -NoGui 1 -CommandFile flash_net.jlink
```

---

## 4. Recommended flash order (full dual-core refresh)

```powershell
# (1) flash the net core (note: west flash also resets the whole board)
cd C:\repos\ncs\v3.4.1
. .\activate.ps1
west flash -d build-hciipc            # if --recover was needed, continue to (2)

# (2) flash the app core (its reset force-offs the net core; the
#     transport releases it at `bt init`)
cd C:\repos\easproject\eastra
cmake --build build/nrf5340dk --target flash
```

Notes:

- The per-core order is not strict (`bt init` on the app core
  releases and cold-boots the net core), but the board's **final
  state** should always be "app core flashed or reset last", so the
  shared-memory initialization flow is clean
- Every app core reset re-force-offs the net core; that is by
  design (`RESET.NET.FORCEOFF` resets to 1), released at `bt init`

---

## 5. Running and verification

### 5.1 Serial

The DK's debug USB port enumerates two CDC serial ports (COM6/COM7
here; identified as "JLink CDC UART Port" in Device Manager):

| Port | Wired to | Purpose |
|------|----------|---------|
| VCOM0 (here COM7) | app core UARTE0 (P0.20/P0.22) | eastra console/shell, **115200 8N1** |
| VCOM1 (here COM6) | net core UARTE0 (P1.01/P1.00) | only the dbg hci_ipc build logs here |

> If neither port shows data: confirm the cable is on the **debug
> port** (JLink OB) and the baud rate is 115200.

### 5.2 Starting Bluetooth (app core shell)

```
$ bt init
[bt] network core released
[bt] NimBLE host initialized
[bt] host started, waiting for controller sync...
$ [rpmsg] endpoint 'nrf_bt_hci' bound (addr 0x400)  <- RPMsg handshake done
[bt] synced, addr c9:7a:09:a1:fb:e6                  <- controller sync
[bt] advertising as 'eastra'                         <- advertising

$ bt info
[bt] initialized=1 synced=1 advertising=1 name='eastra'
```

Command overview:

| Command | Effect |
|---------|--------|
| `bt init` | start host + release net core + establish the link (once; syncs and advertises automatically) |
| `bt adv on` / `bt adv off` | manual advertising control |
| `bt info` | show init/sync/adv state and the device name |

### 5.3 Phone verification

Install **nRF Connect for Mobile** (or LightBlue) -> scan -> find
**`eastra`** -> connect (the shell logs the connection; advertising
restarts automatically after disconnect).

> The current configuration has no pairing/encryption (NimBLE SM
> needs mbedTLS, not vendored in this tree): advertising,
> connection and GATT discovery all work; connections are
> unencrypted.

---

## 6. Troubleshooting (field-tested)

### 6.1 host repeatedly logs `host reset: 19`

`19 = BLE_HS_ETIMEOUT_HCI`: HCI commands go unanswered.  Check in
order:

1. **Is the net core firmware running?** After `bt init` prints
   "network core released", a missing "endpoint bound" usually
   means the net core did not come up or the vrings are dead
2. **Shared clocks (the most common cause)**: did eastra's
   `clocks_shared_init()` run -- the nRF5340's LF/HF clock sources
   and the SPU security domains belong to the app core; without
   them the net core firmware hangs forever in its own clock init
   (symptom: net core idles, `z_main_thread` all zeros, never
   touches the shared memory)
3. **Net core AP-Protect**: `west flash` reports readback
   protection -> `--recover` and reflash both cores
4. **JLink observation** (the net core must be powered, FORCEOFF=0,
   to connect):
   - Shared memory snapshot: `savebin shm.bin 0x20070000 0x10000`
     (from the app core side); the RX vring used index
     (0x2007824C) stuck at 0 = the net core never sent
   - Net core live debugging: halt, `regs`, and resolve against
     `zephyr.map`/`addr2line`

### 6.2 Board behavior quick reference

| Symptom | Cause |
|---------|-------|
| Net core SWD unreachable (JLink timeout / AP closed) | net core force-off; write `0x50005614=0` first, then connect |
| Net core halted by JLink does not resume | `g` before `qc` (or power-cycle FORCEOFF 1->0) |
| App core "gone" after west flash | the flash tail reset the app core / `--recover` erased it -> reflash the app core |
| Neither serial port outputs | JLink sessions suppress the CDC ports; exit JLink first, then re-open the port (and retrigger output) |
| Console dead after a J-Link flash/reset: no banner, no `$ ` even for `help` (J-Link `halt` shows PC in `wait_reg_set` <- `clocks_shared_init`) | warm reset: the LFCLK SYNTH kept running from the previous image, `TASKS_LFCLKSTART` is a no-op and `EVENTS_LFCLKSTARTED` never comes (and `LFCLKSTAT` reads NotRunning either way -- an RTC started meanwhile counts a true 32768 Hz). `clocks_shared_init()` used to wait forever in front of the console; the wait is now bounded (~0.1 s). A power cycle recovers an old image |
| J-Link flash prints `Device will be unsecured now` (InitTarget ~17 s) | an NCS image left AP-Protect on; J-Link erase-all + unlock before programming, then flashes normally -- nothing to do |

### 6.3 Dual-core memory contract (firmware on both sides must agree)

| Parameter | Value | Notes |
|-----------|-------|-------|
| Shared memory | `0x20070000`, 64 KB | top of app core RAM; the eastra linker script reserves it automatically with `CONFIG_BLUETOOTH` on |
| RPMsg buffers | 512 B x 64 | matches open-amp `RPMSG_BUFFER_SIZE` |
| vring layout | `status(4) \| RX bufs \| TX bufs \| vq[0]@tx_addr \| vq[1]@rx_addr` | both cores compute the same layout independently; note **vq[0] binds tx_addr, vq[1] binds rx_addr** (Zephyr `ipc_static_vrings.vq_setup`) |
| IPC channels | app->net kick = ch0; net->app kick = ch1 | from the DT mbox-names |

---

## 7. Source index

| File | Responsibility |
|------|----------------|
| `subsys/ipc/ipc.c` | generic RPMsg static-vrings link layer (vrings / NS handshake / buffer pools / RX thread; releases the net core via `mailbox_release_peer()` once the shared memory is ready) |
| `subsys/bluetooth/nimble/transport/hci_rpmsg.c` | HCI glue: H4 framing + endpoint `nrf_bt_hci` + `ble_transport_*` (on the generic RPMsg subsystem) |
| `subsys/bluetooth/nimble/npl/npl_os_eas.c` | NimBLE NPL -> eastra kernel adaptation (eventq / callout / semaphores / critical sections) |
| `subsys/bluetooth/nimble/npl/include/syscfg/syscfg.h` | Kconfig -> `MYNEWT_VAL_*` bridge (`#include_next` over upstream defaults) |
| `subsys/bluetooth/nimble/bt_eas.c` | lifecycle: `nimble_port_init/run` |
| `boards/nrf5340dk/system.c` | shared clocks (LFCLK SYNTH + 32M crystal) + SPU EXTDOMAIN (net core prerequisites) |
| `drivers/mailbox/mailbox_nrf5340.c` | nRF5340 IPC doorbell driver (DT node `nordic,nrf-ipc`, implements the generic mailbox API) + `mailbox_release_peer()` releasing the net core |
| `samples/application/bleprph/` | Bluetooth peripheral sample (`bt` shell command, auto-advertising) |
| NCS: `zephyr/samples/bluetooth/hci_ipc` | the net core controller firmware |
