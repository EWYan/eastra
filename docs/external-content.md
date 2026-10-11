# External content root -- 产品组装指南

eastra 是纯平台仓库：产品代码（应用、三方库）全部住在仓库外的一个
**外部内容根**里，由 `manifest.yaml` 唯一描述。知道 manifest 在哪，就知道
整个布局。

```
<外部根>/                       例：C:\repos\easproject\
├── manifest.yaml               唯一事实源（格式见下）
├── apps/
│   └── ble_demo\               产品应用（CMakeLists.txt + prj.conf [+ Kconfig]）
├── eastra/                  平台 checkout（manifest 的 platform.path 指向）
└── third_party\                三方库 checkout（repos.py 按 pin 管理）
    ├── fatfs\
    └── mynewt-nimble\
```

## manifest.yaml 格式

```yaml
platform:
  path: eastra             # 平台 checkout 位置（相对本文件；构建时与实际
                              # 运行的 checkout 校验一致，指错即报错）

projects:                     # 三方库：name/url/rev/path
  - name: fatfs               #   name -> EAS_EXT_<NAME>（大写、- 转 _）
    url: https://github.com/abbrev/fatfs
    rev: R0.16                #   pin：tag / branch / commit SHA
    path: third_party/fatfs   #   位置（相对本文件）

  - name: mynewt-nimble
    url: https://github.com/apache/mynewt-nimble.git
    rev: 8510f4e9672e95fb370717209035c6b9ac61f70d
    path: third_party/mynewt-nimble
    # is_eas_module: true     # 可选：该 checkout 同时按模块并入构建
    #                           #（需自带 CMakeLists.txt + prj.conf）

modules:                      # 模块目录（应用/样例，CMakeLists.txt + prj.conf
                              # [+ Kconfig]），自动并入构建：prj.conf 合并、
  - apps/ble_demo             # 自带 Kconfig 入树、eas_library() 注册进镜像
```

两类可以桥接：project 条目加 `is_eas_module: true` 后，其 checkout 在
变量导出（`EAS_EXT_<NAME>`）与 pin 管理之外**同时**按模块并入构建——
须自带 `CMakeLists.txt` + `prj.conf`，缺失时 parse 阶段即报错。

## 环境变量（shell 一次性设置，可进 profile；均可用 -D 覆盖）

```powershell
$env:EAS_BASE     = "C:/repos/easproject/eastra"      # find_package 找平台
$env:EAS_MANIFEST = "C:/repos/easproject/manifest.yaml"  # 三方库/应用集成
```

## 多仓库管理（repos.py）

```powershell
python <eastra>/scripts/external/repos.py manifest.yaml status    # ok/mismatch/dirty/missing
python <eastra>/scripts/external/repos.py manifest.yaml fetch --force  # clone + 对齐 pin
python <eastra>/scripts/external/repos.py manifest.yaml status --only mynewt-nimble
```

构建自身**从不联网**；克隆与对齐只发生在 repos.py。`--force` 会把 HEAD
checkout 到 pin（detached，本地改动被重置——先 status）。

## 构建入口一：产品应用（推荐）

应用目录即构建入口，Zephyr sample 形态。**产品应用目录按双模式编写**（判据就一行 CMake 事实：自己是不是顶层）——作为入口时拉平台、`project()`；被 manifest `modules:` 声明进平台直入构建时只注册库：

```cmake
cmake_minimum_required(VERSION 3.24)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    # 入口模式：环境（或 -D）提供 EAS_BASE / EAS_MANIFEST
    if(NOT EAS_BASE AND NOT DEFINED ENV{EAS_BASE})
        message(FATAL_ERROR "set EAS_BASE (-D or environment)")
    endif()
    find_package(Eas REQUIRED HINTS ${EAS_BASE} $ENV{EAS_BASE})
    project(my_product C ASM)
endif()

# 两种模式共用：注册应用自己的源码（与树内 sample 相同方式）
eas_library(eas_app_my_product SOURCES main.c CONFIG MY_PRODUCT
            DEPENDS eas_kernel WHOLE_ARCHIVE)
```

构建：

```powershell
cmake -S apps/ble_demo -B build/ble_demo -DBOARD=nrf5340dk -GNinja
cmake --build build/ble_demo
```

机制（用户无需关心，见 `eas-config.cmake` 头注释）：find_package 在应用作用域
跑完预 project 流水线（板级片段→工具链→外部内容→modules→Kconfig），应用的字面
`project()` 加载交叉工具链，其末尾经 `CMAKE_PROJECT_INCLUDE` 注入 post-project
主体（镜像、子目录、modules 循环）。

## 构建入口二：平台直入

平台 checkout 自身也能配置，`-DEAS_MANIFEST` 指认 manifest
（`run_board.py --ext <manifest.yaml 或目录>` 等价）：

```powershell
cmake -S eastra -B build/nrf5340dk -DBOARD=nrf5340dk -GNinja `
      -DEAS_MANIFEST=C:/repos/easproject/manifest.yaml -DMODULES="samples/bluetooth/bleprph"
```

## 框架侧构件（eastra 内，供查阅）

| 文件 | 职责 |
|------|------|
| `eas-config.cmake` | find_package(Eas) 包配置：应用并入 MODULES、跑 bootstrap、挂 PROJECT_INCLUDE |
| `cmake/bootstrap.cmake` | 预 project 流水线（两入口共用） |
| `cmake/platform.cmake` | 后 project 主体（两入口共用） |
| `cmake/external.cmake` | manifest 消费：EAS_EXT_* 导出、存在性校验、modules 并入 |
| `scripts/external/parse_manifest.py` | manifest.yaml → CMake 变量片段 |
| `scripts/external/repos.py` | 多仓库管理（status / fetch / --only） |

无任何 module 发现机制：**manifest 没声明的目录对构建不存在**。
