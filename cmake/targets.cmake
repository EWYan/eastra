#
# Copyright (c) 2026 eastra contributors
#
# Kconfig convenience targets.
#
# Included by the top-level CMakeLists.txt after kconfig.cmake (which
# defines EAS_KCONFIG_SCRIPT, EAS_DOTCONFIG, EAS_DEFCONFIG, etc.) and
# after project() (add_custom_target requires a configured project).
#
# Each target runs the corresponding kconfiglib tool against the root
# Kconfig, writing results to the build tree's .config, then rebuilds
# so autoconf.h is regenerated and stale objects are recompiled.
#
# The Makefile wraps these with 'make menuconfig' / 'make defconfig' /
# etc.; they can also be invoked directly via
#   cmake --build build/<board>-<tc> --target menuconfig

# Environment shared by all kconfiglib tools.
set(EAS_KCONFIG_ENV
    "srctree=${EAS_ROOT}"
    "BOARD=${BOARD}"
    "ARCH=${ARCH}"
    "KCONFIG_CONFIG=${EAS_DOTCONFIG}"
)

# menuconfig: interactive curses-based configuration editor.
add_custom_target(menuconfig
    COMMAND ${CMAKE_COMMAND} -E env ${EAS_KCONFIG_ENV}
            menuconfig ${EAS_ROOT}/Kconfig
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR}
    USES_TERMINAL
    COMMENT "menuconfig"
)

# guiconfig: graphical (Tk) configuration editor.
add_custom_target(guiconfig
    COMMAND ${CMAKE_COMMAND} -E env ${EAS_KCONFIG_ENV}
            guiconfig ${EAS_ROOT}/Kconfig
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR}
    USES_TERMINAL
    COMMENT "guiconfig"
)

# defconfig: reset .config to the board's <board>_defconfig.
add_custom_target(defconfig
    COMMAND ${CMAKE_COMMAND} -E env ${EAS_KCONFIG_ENV}
            defconfig --kconfig ${EAS_ROOT}/Kconfig ${EAS_DEFCONFIG}
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR}
    USES_TERMINAL
    COMMENT "defconfig"
)

# savedefconfig: write a minimal .config to defconfig.out.
add_custom_target(savedefconfig
    COMMAND ${CMAKE_COMMAND} -E env ${EAS_KCONFIG_ENV}
            savedefconfig --kconfig ${EAS_ROOT}/Kconfig
            --out ${CMAKE_BINARY_DIR}/defconfig.out
    COMMENT "savedefconfig"
)
