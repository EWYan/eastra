#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# eastra top-level CMake build (standalone platform entry).
#
#   Target (bare-metal firmware):
#     cmake -B build/qemu_riscv64 -DBOARD=qemu/riscv64 -GNinja
#     cmake --build build/qemu_riscv64
#
#   Boot under QEMU / edit config / host tests:
#     cmake --build build/qemu_riscv64 --target qemu
#     cmake --build build/qemu_riscv64 --target menuconfig
#     cmake --build build/qemu_riscv64 --target test
#
#   Use -DEAS_TOOLCHAIN=clang to select clang/lld instead of gcc.
#
# Product builds do not enter here: their entry stub lives in the
# external content root and runs the same cmake/bootstrap.cmake +
# project() + cmake/platform.cmake sequence (see AGENTS.md).
#

cmake_minimum_required(VERSION 3.24)

set(EAS_ROOT ${CMAKE_CURRENT_LIST_DIR})
list(APPEND CMAKE_MODULE_PATH ${EAS_ROOT}/cmake)

# Everything that must precede the first project(): the board
# fragment (ARCH) and toolchain selection (CMAKE_TOOLCHAIN_FILE is
# consumed by the first project() call), the external content root
# and apps resolution, and Kconfig (whose CONFIG_* the toolchain
# file's arch flags read).
include(bootstrap)

project(eastra C ASM)

include(platform)
