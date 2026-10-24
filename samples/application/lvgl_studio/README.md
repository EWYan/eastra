# LVGL Studio

A rich touch application for the ALIENTEK Explorer (STM32F407ZG,
800x480 TFT + GT9xxx capacitive touch).  It demonstrates the
application-sample shape: the directory overrides the board's weak
`main()` (see `include/eas/app.h`) and boots straight into the UI --
no shell command needed.

## Pages

Three pages, switched by the top button row:

### Clock

- Big 48 px clock face (HH:MM:SS) with a seconds progress ring
- Date + weekday label, recomputed from the epoch
- **POT** arc gauge: the board potentiometer (RP1, PA5 / ADC1_IN5),
  read live by the worker thread every 100 ms
- **LOAD** arc gauge: real CPU load from `eas_cpu_load_pct()`
  (kernel tick accounting, see `kernel/sched.c`)
- **NTP** status label in the header: shows sync state and server

### Recorder

- Red circular **REC** button: tap to start recording from the
  on-board electret mic (ES8388 codec, I2S2ext capture path),
  tap again to stop.  Up to 5 s at 16 kHz mono (160 KB in the
  external FSMC SRAM, `.ext_ram` section).
- Live **VU level bar**: each capture DMA drain ISR publishes the
  buffer peak; the UI paints it with a smooth decay.
- **PLAY** button: echoes the recording out of the speaker
  (audio playback reuses the same card, mono duplicated to L/R).

### Controls

- **LED0 (PF9)** and **LED1 (PF10)** switches -- the two user
  LEDs, active low, wired straight through the GPIO API.
- **DAC1_OUT1 (PA4)** slider -- drives the DAC output from
  0 to 3300 mV; verify with a multimeter on the DAC pin.

## SNTP clock sync

The board has no battery-backed RTC: the clock starts at
12:00:00 and syncs to the PC over the direct Ethernet cable
using SNTP (RFC 4330, UDP).

**Accuracy**: the display is anchored to the kernel tick
(`eas_tick_get()`), which is crystal-driven; SNTP just moves
the anchor.  Between syncs the clock stays exact -- it does not
count callbacks.

### PC-side SNTP server

```powershell
python samples/application/lvgl_studio/sntp_server.py
```

Listens on `udp/8123` by default (the Windows Time service owns
`udp/123`, and taking it would need admin rights).  The port and
server address are Kconfig options (see below).

## Configuration

| Symbol | Default | Meaning |
|---|---|---|
| `SAMPLE_LVGL_STUDIO` | n | Gate the sample (self-enabled by prj.conf) |
| `SAMPLE_LVGL_STUDIO_SNTP` | y | Enable SNTP sync |
| `SAMPLE_LVGL_STUDIO_SNTP_SERVER` | `"192.168.10.1"` | Pi's address on the direct cable |
| `SAMPLE_LVGL_STUDIO_SNTP_PORT` | `123` | SNTP server port (NTP standard, served by the Pi's chronyd) |
| `SAMPLE_LVGL_STUDIO_SNTP_TZ_HOURS` | `8` | UTC to local offset |

## Build and flash

Needs `-DMANIFEST` for the LVGL third-party checkout.

```powershell
# From the platform checkout (eastra/):
python run_board.py --app samples/application/lvgl_studio --stm32 --full --ext ..\manifest.yaml

# Or as a module on top of a platform build:
cmake -B build/stm32 -DBOARD=stm32f407zg-explorer ^
      -DMODULES=samples/application/lvgl_studio ^
      -DMANIFEST=..\manifest.yaml -GNinja
cmake --build build/stm32
cmake --build build/stm32 --target flash
```

## Running the application

### 1. Prerequisites

- **Hardware**: ALIENTEK Explorer STM32F407ZG, powered via USB.
- **ST-Link**: USB cable to the on-board ST-Link (SWD).
- **Serial**: the on-board CH340 USB-serial on **COM4** @ 115200
  8N1 (for boot logs and `studio: clock synced` diagnostics).
- **Ethernet**: a direct cable from the board's RJ45 to the lab
  Raspberry Pi's wired NIC.  The board is `192.168.10.10`; the
  Pi's NIC on the direct link should be `192.168.10.1` (adjust
  the Kconfig if yours differs).
- **Third-party**: `python ..\scripts\external\repos.py ..\manifest.yaml fetch`
  to clone the pinned LVGL checkout into `third_party/lvgl/`.

### 2. Serve time from the Pi (one-time)

The lab Pi answers SNTP on the standard udp/123 through its
system chronyd -- no script to keep running:

```sh
sudo apt install -y chrony
echo 'allow 192.168.10.0/24' | sudo tee -a /etc/chrony/chrony.conf
sudo systemctl restart chrony
```

(A Windows-PC peer has no LAN NTP server: run sntp_server.py there
on an unprivileged port, e.g. 8123, and pair it with
CONFIG_SAMPLE_LVGL_STUDIO_SNTP_PORT.)

### 3. Build and flash the board

```powershell
python run_board.py --app samples/application/lvgl_studio --stm32 --full --run --ext ..\manifest.yaml
```

`--run` flashes via OpenOCD and boots.  The serial console shows
the boot banner, then `eth: link up`, `net: eth0 up`, and about
5 seconds later `studio: clock synced via SNTP`.

### 4. Interact with the panel

- The **Clock** page is the landing page.  The time should show
  the Pi's local time (UTC + 8 by default).  Turn the blue
  potentiometer knob -- the green POT arc follows.
- Tap **Recorder**: tap the red circle, speak into the mic, tap
  again to stop.  The VU bar dances while recording.  Tap PLAY
  to hear it from the speaker.
- Tap **Controls**: toggle the two switches -- the user LEDs
  light.  Drag the slider -- the DAC pin voltage changes.

### 5. (Optional) Shell commands

The serial shell (`$` prompt on COM4) still works alongside the
UI -- `help` lists the commands.  Try `test_kernel` while
watching the LOAD gauge climb.

## Verification checklist

| Step | Expected |
|---|---|
| Boot | Boot banner on serial; UI appears on the panel |
| Clock page | Time shows PC time after SNTP sync; seconds ring rotates |
| POT gauge | Turn the potentiometer: arc follows live |
| LOAD gauge | Run `test_kernel` from the shell: LOAD jumps |
| Recorder | Tap REC, speak; VU bar dances.  Tap PLAY: recording plays |
| LED switches | Toggle: the physical LEDs light |
| DAC slider | Drag: multimeter on PA4 reads the set voltage |
| Serial log | `studio: clock synced via SNTP` after ~5 s |

## Architecture

```
main.c              UI build (LVGL widgets) + worker thread + entry
  ├─ LVGL thread    lvgl_port_start() drives the display; a 100 ms
  │                 lv_timer paints shared state (clock, gauges, VU)
  ├─ studio worker  100 ms loop: ADC sample, SNTP retry, audio
  │                 lifecycle; talks to the UI only through volatiles
  └─ audio ISRs     capture drain / playback refill in IRQ context

(subsys/net/lib      SNTP client: sntp_query(), one UDP query,
 net_sntp)           3 s timeout -- platform library, CONFIG_SNTP
sntp_server.py      fallback peer for a Windows-PC host (python)
```

Thread-safety by design: the worker and ISRs write small volatile
fields; only the LVGL timer reads them (single reader); UI events
set request flags consumed by the worker.
