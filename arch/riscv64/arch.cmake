#
# Copyright (c) 2026 eastra contributors
#
# RISC-V64 compiler / linker flags.
#
# Included from arch/CMakeLists.txt once CONFIG_* is available.  The
# -march/-mabi values come from Kconfig (CONFIG_ARCH_RISCV64_MARCH /
# _MABI) so they are user-tunable via menuconfig; -mcmodel=medany and
# -mno-relax are fixed for the RV64 M-mode port.
#
# Flags are appended to EAS_ARCH_CFLAGS / EAS_ARCH_LDFLAGS (defined by
# cmake/compiler.cmake) and to the eas_common_compile / eas_common_link
# interface targets, so every eas_library() and the kernel image pick
# them up uniformly without the top-level CMakeLists.txt needing any
# arch knowledge.

# march/mabi must appear on the link line too: the linker uses them to
# select the correct multilib variant of libgcc (e.g. the soft-float
# lp64 libgcc that provides __floatsidf / __subdf3). -mcmodel=medany
# and -mno-relax are fixed for the RV64 M-mode port.
list(APPEND EAS_ARCH_CFLAGS
    -march=${CONFIG_ARCH_RISCV64_MARCH}
    -mabi=${CONFIG_ARCH_RISCV64_MABI}
    -mcmodel=medany
    -mno-relax
)
list(APPEND EAS_ARCH_LDFLAGS
    -march=${CONFIG_ARCH_RISCV64_MARCH}
    -mabi=${CONFIG_ARCH_RISCV64_MABI}
    -mcmodel=medany
    -mno-relax
)

target_compile_options(eas_common_compile INTERFACE ${EAS_ARCH_CFLAGS})
target_link_options(eas_common_link INTERFACE ${EAS_ARCH_LDFLAGS})
