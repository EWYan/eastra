#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Convenience targets for the eastra build.
#
# Included by the top-level CMakeLists.txt after kconfig.cmake (which
# defines EAS_KCONFIG_SCRIPT, EAS_DOTCONFIG, EAS_DEFCONFIG, etc.) and
# after project() (add_custom_target requires a configured project).
#
# Kconfig targets run the corresponding kconfiglib tool against the
# root Kconfig, write results to the build tree's .config, then rebuild
# so autoconf.h is regenerated and stale objects are recompiled.
#
# Invoke directly via:
#   cmake --build build/<board>-<tc> --target menuconfig
#   cmake --build build/<board>-<tc> --target test
#   cmake --build build/<board>-<tc> --target distclean

# ---- Kconfig targets ------------------------------------------------------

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

# ---- Host test / clean targets -------------------------------------------
#
# Note: CMake's built-in "clean" target removes build artifacts but
# leaves the build directory; "distclean" here removes it entirely.

# Host-side unit tests (native compiler, independent of BOARD).
# Configures a separate build tree under build_host and runs ctest.
find_package(Python3 COMPONENTS Interpreter)
add_custom_target(test
    COMMAND ${CMAKE_COMMAND}
            -B ${EAS_ROOT}/build_host -S ${EAS_ROOT}/test/host
    COMMAND ${CMAKE_COMMAND} --build ${EAS_ROOT}/build_host
    COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${EAS_ROOT}/build_host
            --output-on-failure
    WORKING_DIRECTORY ${EAS_ROOT}
    COMMENT "Host-side unit tests"
    VERBATIM
)

# Remove the current board's build tree and the host test tree.
add_custom_target(distclean
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_BINARY_DIR} ${EAS_ROOT}/build_host
    COMMENT "Removing ${CMAKE_BINARY_DIR} and build_host"
)
