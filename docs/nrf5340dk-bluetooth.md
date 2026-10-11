# nRF5340DK 双核编译烧录指南（eastra + NimBLE 蓝牙）

本文档描述如何在 nRF5340DK 上搭建完整的双核蓝牙开发环境：

```
┌─ Application Core (Cortex-M33) ─────────────┐   ┌─ Network Core ───────────────┐
│ eastra + NimBLE Host (bleprph 示例)       │   │ NCS hci_ipc 固件              │
│                                             │   │ (SoftDevice Controller)      │
│  subsys/bluetooth/nimble/                   │   │                              │
│    npl/npl_os_eas.c    NPL OS 适配层          │◄──┤ RPMsg static vrings (openamp)│
│    transport/hci_rpmsg.c RPMsg HCI 传输 ─────┼─IPC─► endpoint "nrf_bt_hci"     │
│                                             │ch0 │                              │
│  共享内存 0x20070000–0x2007FFFF (64 KB)      │ch1 │ HCI 帧 = H4 格式            │
└─────────────────────────────────────────────┘   └──────────────────────────────┘
```

- App core 跑 **eastra + NimBLE Host**（Bluetooth 子系统，`subsys/bluetooth/`）
- Net core 跑 **Nordic 官方 hci_ipc 固件**（BLE Controller，来自 nRF Connect SDK）
- 两核通过 IPC 外设（16 通道门铃）+ 共享 RAM（RPMsg static vrings）交换 HCI 包
- eastra 板级初始化（`boards/nrf5340dk/system.c`）负责启动共享时钟（LFCLK
  SYNTH / 32 MHz 晶振）并将 net core 的总线访问标记为 Secure（SPU EXTDOMAIN），
  这些是 net core 固件正常运行的前提；释放 net core（`RESET.NET.FORCEOFF`）
  由通用 RPMsg 子系统（`subsys/ipc`）在链路建立时经 `mailbox_release_peer()`
  执行，保证 net core 启动时
  共享内存已清零并重新发布

---

## 1. 环境要求

| 工具 | 用途 | 本机参考 |
|------|------|----------|
| Arm GNU Toolchain (`arm-none-eabi-gcc`) | app core 编译 | 13.x+，需在 PATH |
| CMake + Ninja | app core 构建 | 3.24+ |
| Python 3 + kconfiglib + jinja2 + pyyaml + pyserial | eastra 构建 / 串口 | `pip install kconfiglib jinja2 pyyaml pyserial` |
| dtc（device tree compiler） | eastra 设备树 | 需在 PATH |
| nRF Connect SDK v3.4.1 | net core（hci_ipc）源码 | `C:\repos\ncs\v3.4.1`（west workspace） |
| NCS 工具链 | west build 编译环境 | `C:\ncs\toolchains\...`，见下文激活方式 |
| SEGGER JLink（≥ V8） | 烧录（板载 JLink OB） | `C:\Program Files\SEGGER\JLink_V924a\JLink.exe` |
| USB 线 × 1 | 连接 DK 的 **debug 口**（JLink OB + 双 VCOM 串口） | — |

### 1.1 eastra 外部内容根（external content root）

```
C:\repos\easproject\           ← 外部根 = manifest 所在目录
├── manifest.yaml              ← 唯一事实源：platform/projects(name/url/rev/path)/apps
├── apps\
│   └── ble_demo\              ← 演示产品应用（manifest 的 apps 列表声明）
├── eastra\                 ← 平台仓库（构建入口，platform.path 指向它）
└── third_party\
    ├── fatfs\
    └── mynewt-nimble/         ← NimBLE 源码（repos.py 按 manifest 钉定的 rev 管理）
```

多仓库管理（clone / 状态 / 对齐 pin）：

```powershell
python C:\repos\easproject\eastra\scripts\external\repos.py `
        C:\repos\easproject\manifest.yaml status    # 每仓库: ok/mismatch/dirty/missing
python C:\repos\easproject\eastra\scripts\external\repos.py `
        C:\repos\easproject\manifest.yaml fetch --force  # clone 缺失 + 对齐 pin（重置本地改动）
```

**构建从平台 checkout 进入，用 `-DEAS_MANIFEST` 指认 manifest**（manifest 的 apps 自动并入，无需为产品写任何 CMake）：

```powershell
cmake -S C:\repos\easproject\eastra -B C:\repos\easproject\build\nrf5340dk `
      -DBOARD=nrf5340dk -GNinja -DEAS_MANIFEST=C:\repos\easproject\manifest.yaml `
      -DMODULES="samples/bluetooth/bleprph"
cmake --build C:\repos\easproject\build\nrf5340dk
```

> 蓝牙子系统（`CONFIG_BLUETOOTH`）需要 manifest 指向的克隆存在；
> 缺失时 CMake 会直接报错并提示用 repos.py 管理。
> （在 eastra 仓库内用 `run_board.py` 直构时传 `--ext C:\repos\easproject\manifest.yaml`。）

### 1.2 NCS 环境激活（net core 构建用）

NCS workspace（`C:\repos\ncs\v3.4.1`）根部有 `activate.ps1`：

```powershell
cd C:\repos\ncs\v3.4.1
. .\activate.ps1               # dot-source，环境变量在当前会话生效
```

---

## 2. Application Core：eastra 构建与烧录

### 2.1 配置 + 编译

```powershell
cd C:\repos\easproject
cmake -B build/nrf5340dk -DBOARD=nrf5340dk -GNinja -DMODULES="samples/bluetooth/bleprph"
cmake --build build/nrf5340dk
```

产物：`build/nrf5340dk/eastra.elf`

要点：

- `-DMODULES="samples/bluetooth/bleprph"` 引入蓝牙外设示例（`bt` shell 命令；
  示例的 `prj.conf` 会自动打开 `CONFIG_BLUETOOTH=y`）
- 打开蓝牙后链接脚本自动把内核 RAM 收缩到 `0x20070000`（共享内存下方），
  不开蓝牙则恢复完整 512 KB —— 无需手工调整
- 关键配置（`menuconfig` 中 `Bluetooth` 菜单）：共享内存基址/大小
  （`BT_HCI_IPC_SHM_BASE/SIZE`，默认 `0x20070000/0x10000`，须与 net core
  固件一致）、线程栈/优先级等。RPMsg 缓冲大小与 IPC 通道号是对端固件
  决定的线协议常量（`hci_rpmsg.c` 中的 `BT_RPMSG_*`：通道号与缓冲大小），
  不再是配置项

### 2.2 烧录（app core）

```powershell
cmake --build build/nrf5340dk --target flash
```

flash 目标按 **nrfjprog → JLink → pyocd** 优先级自动选择工具，设备名
`nrf5340_xxaa_app`。本机走 JLink（`C:\Program Files\SEGGER\JLink*`），
等效手工命令：

```powershell
& "C:\Program Files\SEGGER\JLink_V924a\JLink.exe" `
    -device nrf5340_xxaa_app -If swd -Speed 4000 -NoGui 1 `
    -CommandFile flash_app.jlink     # loadfile eastra.elf; r; g; qc
```

---

## 3. Network Core：hci_ipc 固件构建与烧录

### 3.1 构建（NCS workspace 内）

```powershell
cd C:\repos\ncs\v3.4.1
. .\activate.ps1

# 默认 = SoftDevice Controller（推荐，预编译协议栈）
west build -b nrf5340dk/nrf5340/cpunet `
    -d build-hciipc zephyr\samples\bluetooth\hci_ipc --pristine=always
```

产物：`build-hciipc\hci_ipc\zephyr\zephyr.hex`（及 `.elf`）

可选项：

```powershell
# 换 Zephyr 开源链路层（不用 SDC 预编译库）
west build -b nrf5340dk/nrf5340/cpunet -S bt-ll-sw-split `
    -d build-hciipc-sw zephyr\samples\bluetooth\hci_ipc --pristine=always

# 调试版：net core 控制台日志走 VCOM1（需要加大栈，prj.conf 默认 512B 会溢出）
#   dbg-console.conf 需包含：CONFIG_SERIAL/UART_CONSOLE/LOG_MODE_IMMEDIATE
#   + CONFIG_MAIN_STACK_SIZE=2048 + CONFIG_SYSTEM_WORKQUEUE_STACK_SIZE=1536
west build -b nrf5340dk/nrf5340/cpunet -S bt-ll-sw-split `
    -d build-hciipc-dbg zephyr\samples\bluetooth\hci_ipc --pristine=always `
    -- -DEXTRA_CONF_FILE="C:\path\to\dbg-console.conf"
```

### 3.2 烧录（net core）

```powershell
west flash -d build-hciipc
```

west flash 走 nrfutil（设备 `nrf5340_xxaa_net`），烧完自动复位 net core。

**若报 readback protection（AP-Protect）错误**：

```powershell
west flash --recover -d build-hciipc
```

> ⚠️ **`--recover` 会擦除两个核的全部 flash**（含 app core 固件），
> 之后必须重新烧写 app core（见 2.2）。

### 3.3 JLink 手工烧录（net core，可选）

net core 掉电（app core 复位会拉高 `RESET.NET.FORCEOFF`）时其 SWD 访问端口
关闭，JLink 直接连不上。顺序：先经 app core 释放 FORCEOFF，再烧 net core：

`release.jlink`：
```
si swd
speed 1000
device nrf5340_xxaa_app
connect
w4 0x50005614 0        # RESET.NET.FORCEOFF = 0（上电 net core）
qc
```

`flash_net.jlink`：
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

## 4. 推荐烧录顺序（完整双核刷新）

```powershell
# ① 烧 net core（注意：west flash 会顺带复位整块板子）
cd C:\repos\ncs\v3.4.1
. .\activate.ps1
west flash -d build-hciipc            # 若需 --recover，之后必须回到 ②

# ② 烧 app core（app core 复位后 net core 被 force-off，`bt init` 时由传输层释放）
cd C:\repos\easproject\eastra
cmake --build build/nrf5340dk --target flash
```

要点：

- 两个核的烧录顺序不严格（app core 的 `bt init` 负责释放并冷启动 net core），
  但**每台目标板的最终状态**都应该是"app core 最后烧"或"最后复位"，
  保证共享内存初始化流程干净
- app core 每次复位都会重新 force-off net core；这是设计行为
  （`RESET.NET.FORCEOFF` 复位值为 1），`bt init` 时释放

---

## 5. 运行与验证

### 5.1 串口

DK 的 debug USB 口枚举出两个 CDC 串口（本机为 COM6/COM7，设备管理器中以
"JLink CDC UART Port" 识别）：

| 端口 | 接到 | 用途 |
|------|------|------|
| VCOM0（本机 COM7） | app core UARTE0（P0.20/P0.22） | eastra console/shell，**115200 8N1** |
| VCOM1（本机 COM6） | net core UARTE0（P1.01/P1.00） | 仅 dbg 版 hci_ipc 有输出 |

> 若两个口都收不到数据：确认插的是 **debug 口**（JLink OB），且波特率 115200。

### 5.2 启动蓝牙（app core shell）

```
$ bt init
[bt] network core released
[bt] NimBLE host initialized
[bt] host started, waiting for controller sync...
$ [rpmsg] endpoint 'nrf_bt_hci' bound (addr 0x400)  ← RPMsg 握手成功
[bt] synced, addr c9:7a:09:a1:fb:e6                  ← 与 controller 同步成功
[bt] advertising as 'eastra'                       ← 开始广播

$ bt info
[bt] initialized=1 synced=1 advertising=1 name='eastra'
```

命令一览：

| 命令 | 作用 |
|------|------|
| `bt init` | 启动 host + 释放 net core + 建立链路（只需一次，自动同步并广播） |
| `bt adv on` / `bt adv off` | 手动启停广播 |
| `bt info` | 查看 init/sync/adv 状态与设备名 |

### 5.3 手机验证

手机安装 **nRF Connect for Mobile**（或 LightBlue）→ 扫描 → 找到
**`eastra`** → 可连接（连接后 shell 打印 connect 日志；断开后自动重新广播）。

> 当前配置未开配对加密（NimBLE SM 需要 mbedTLS，本树未引入），广播、
> 连接、GATT 发现均正常，连接不加密。

---

## 6. 故障排查（实战经验）

### 6.1 host 反复 `host reset: 19`

`19 = BLE_HS_ETIMEOUT_HCI`：HCI 命令无响应。按序检查：

1. **net core 固件是否在跑**：`bt init` 打出 "network core released" 后，
   若始终没有 "endpoint bound"，多半是 net core 没起来或 vring 不通
2. **共享时钟（最常见）**：eastra 的 `clocks_shared_init()` 是否执行
   ——nRF5340 的 LF/HF 时钟源与 SPU 安全域归 app core 管，缺失时 net core
   固件会永久卡在自身时钟初始化（表象：net core idle 但 `z_main_thread`
   全零、不碰共享内存）
3. **net core AP-Protect**：`west flash` 报 readback protection → 用
   `--recover` 并重烧两个核
4. **JLink 观察手段**（net core 需带电才能连，FORCEOFF=0）：
   - 共享内存快照：`savebin shm.bin 0x20070000 0x10000`（app core 侧），
     RX vring used 索引（0x2007824C）恒为 0 = net core 从未发送
   - net core 现场：halt 后 `regs` + 对照 `zephyr.map`/`addr2line` 定位

### 6.2 板子行为速查表

| 症状 | 原因 |
|------|------|
| net core SWD 连不上（JLink 超时/AP closed） | net core 被 force-off；先写 `0x50005614=0` 再连 |
| JLink halt 过的 net core 不跑了 | `qc` 前先 `g`（或 FORCEOFF 1→0 电源循环） |
| west flash 后 app core "消失" | flash 尾部复位了 app core / `--recover` 擦了 flash → 重烧 app core |
| 串口两个口都无输出 | JLink 会话占用期间 CDC 被压制；先退出 JLink 再开串口，且系统要重新触发输出 |

### 6.3 双核内存契约（固件必须一致）

| 参数 | 值 | 说明 |
|------|-----|------|
| 共享内存 | `0x20070000`, 64 KB | app core RAM 顶部；eastra 开 `CONFIG_BLUETOOTH` 后链接脚本自动保留 |
| RPMsg 缓冲 | 512 B × 64 | 与 open-amp `RPMSG_BUFFER_SIZE` 一致 |
| vring 布局 | `status(4) | RX bufs | TX bufs | vq[0]@tx_addr | vq[1]@rx_addr` | 两核独立按同一公式计算；注意 **vq[0] 绑定 tx_addr、vq[1] 绑定 rx_addr**（Zephyr `ipc_static_vrings.vq_setup`） |
| IPC 通道 | app→net kick = ch0；net→app kick = ch1 | DT mbox-names 决定 |

---

## 7. 关键源码索引

| 文件 | 职责 |
|------|------|
| `subsys/ipc/ipc.c` | 通用 RPMsg static-vrings 链路层（vring/NS 握手/缓冲池/RX 线程，共享内存就绪后经 `mailbox_release_peer()` 放出 net core） |
| `subsys/bluetooth/nimble/transport/hci_rpmsg.c` | HCI 胶水：H4 组包 + 端点 `nrf_bt_hci` + `ble_transport_*`（基于通用 RPMsg 子系统） |
| `subsys/bluetooth/nimble/npl/npl_os_eas.c` | NimBLE NPL → eastra 内核适配（eventq/callout/信号量/临界区） |
| `subsys/bluetooth/nimble/npl/include/syscfg/syscfg.h` | Kconfig → `MYNEWT_VAL_*` 桥（`#include_next` 上游默认值） |
| `subsys/bluetooth/nimble/bt_eas.c` | 生命周期：`nimble_port_init/run` |
| `boards/nrf5340dk/system.c` | 共享时钟（LFCLK SYNTH + 32M 晶振）+ SPU EXTDOMAIN（net core 运行前提） |
| `drivers/mailbox/mailbox_nrf5340.c` | nRF5340 IPC 门铃驱动（DT 节点 `nordic,nrf-ipc`，实现通用 mailbox API）+ `mailbox_release_peer()` 释放 net core |
| `samples/bluetooth/bleprph/` | 蓝牙外设示例（`bt` shell 命令，自动广播） |
| NCS: `zephyr/samples/bluetooth/hci_ipc` | net core controller 固件 |
