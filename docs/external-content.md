# External content root -- assembly guide

eastra is a pure platform tree: product code (applications,
third-party libraries) lives outside it, in an **external content
root** of your choosing.  The `manifest.yaml` is the single source
of truth for the assembly's *data* -- where the platform checkout
is, which third-party repositories exist, and their pins.  What to
*build* on top is an invocation concern, not a manifest concern:
modules are selected with `-DMODULES` or by the app entry.  Knowing
where the manifest is means knowing the layout.

```
<external root>/            e.g. C:\repos\easproject\
├── manifest.yaml           the assembly manifest (data + pins)
├── apps/
│   └── ble_demo/           product apps (CMakeLists.txt + prj.conf [+ Kconfig])
├── eastra/                 the platform checkout (manifest platform.path)
└── third_party/            third-party checkouts (managed by repos.py)
    ├── fatfs/
    └── mynewt-nimble/
```

## manifest.yaml format

```yaml
platform:
  path: eastra             # platform checkout location (relative to
                             # this file; validated against the running
                             # checkout at configure time)

projects:                  # third-party repos: name/url/rev/path
  - name: fatfs            #   name -> EAS_EXT_<NAME> (upper case, - to _)
    url: https://github.com/abbrev/fatfs
    rev: R0.16             #   pin: tag / branch / commit SHA
    path: third_party/fatfs    #   location (relative to this file)

  - name: mynewt-nimble
    url: https://github.com/apache/mynewt-nimble.git
    rev: 8510f4e9672e95fb370717209035c6b9ac61f70d
    path: third_party/mynewt-nimble
    # is_eas_module: true  # optional: this checkout also joins the
    #                     # MODULES resolution (must carry its own
    #                     # CMakeLists.txt + prj.conf)
```

The manifest has exactly two keys: `platform` and `projects`.  The
bridge: a project with `is_eas_module: true` is, beyond the variable
export (`EAS_EXT_<NAME>`) and pin management, **also** merged into
the build as a module -- it must carry its own `CMakeLists.txt` and
`prj.conf`; the parse stage fails loudly when they are missing.

## Environment variables (set once per shell or in your profile;
   either can be overridden with -D)

```powershell
$env:EAS_BASE     = "C:/repos/easproject/eastra"      # find_package locates the platform
$env:MANIFEST = "C:/repos/easproject/manifest.yaml"  # third-party/app integration
```

## Multi-repository management (repos.py)

```powershell
python <eastra>/scripts/external/repos.py manifest.yaml status    # ok/mismatch/dirty/missing
python <eastra>/scripts/external/repos.py manifest.yaml fetch --force  # clone + align pins
python <eastra>/scripts/external/repos.py manifest.yaml status --only mynewt-nimble
```

The build itself **never goes online**; cloning and alignment happen
only in repos.py.  `--force` checks out the pin (detached HEAD,
local changes reset -- run `status` first).

## Build entry 1: product app (recommended)

The app directory is the build entry, Zephyr-sample style.  Write
product app directories **dual-mode** (the discriminator is one
CMake fact: am I the top level?) -- as the entry they pull in the
platform and run `project()`; when selected into a platform build
via `-DMODULES` (or the project's `is_eas_module`) they only
register a library:

```cmake
cmake_minimum_required(VERSION 3.24)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    # Entry mode: the environment (or -D) provides EAS_BASE; when
    # missing, find_package(REQUIRED) fails naturally
    find_package(Eas REQUIRED HINTS ${EAS_BASE} $ENV{EAS_BASE})
    project(my_product C ASM)
endif()

# Shared by both modes: register the app's own sources (same shape
# as an in-tree sample)
eas_library(eas_app_my_product SOURCES main.c CONFIG MY_PRODUCT
            DEPENDS eas_kernel WHOLE_ARCHIVE)
```

Build:

```powershell
cmake -S apps/ble_demo -B build/ble_demo -DBOARD=nrf5340dk -GNinja
cmake --build build/ble_demo
```

Mechanics (nothing the user needs to do; see the `eas-config.cmake`
header comment): find_package runs the pre-project pipeline in the
app's scope (board fragments -> toolchain -> external content ->
modules -> Kconfig), the app's literal `project()` loads the cross
toolchain, and its tail injects the post-project body (image,
subdirectories, the modules loop) through `CMAKE_PROJECT_INCLUDE`.

## Build entry 2: platform checkout directly

The platform checkout can be configured on its own, with
`-DMANIFEST` naming the manifest (`build.py --ext <manifest.yaml
or dir>` is equivalent):

```powershell
cmake -S eastra -B build/nrf5340dk -DBOARD=nrf5340dk -GNinja `
      -DMANIFEST=C:/repos/easproject/manifest.yaml -DMODULES="samples/application/bleprph"
```

## Framework-side pieces (inside eastra, for reference)

| File | Responsibility |
|------|----------------|
| `eas-config.cmake` | find_package(Eas) package config: merges the app into MODULES, runs bootstrap, hooks PROJECT_INCLUDE |
| `cmake/bootstrap.cmake` | pre-project pipeline (shared by both entries) |
| `cmake/platform.cmake` | post-project body (shared by both entries) |
| `cmake/external.cmake` | manifest consumption: EAS_EXT_* export, existence validation, is_eas_module projects joining MODULES |
| `scripts/external/parse_manifest.py` | manifest.yaml -> CMake variable fragment |
| `scripts/external/repos.py` | multi-repo management (status / fetch / --only) |

There is deliberately NO module/discovery mechanism: directories
not named in the manifest do not exist to the build.
