#
# Copyright (c) 2026 eastra contributors
#
# RISC-V64 arch flags for GNU GCC.
#
# Included by cmake/flags.cmake after Kconfig has populated CONFIG_*
# (so -march/-mabi are available) and after the GCC common flags.
#
# -march/-mabi/-mcmodel are shared with the Clang port but live here
# per-compiler for self-containment; -mno-relax is GCC-specific (it is
# accepted as both a compile and link flag, unlike Clang).  GCC's own
# libgcc is found automatically by its driver, so no extra link path
# is needed.

# march/mabi must appear on the link line too: the linker uses them to
# select the correct multilib variant of libgcc (e.g. the soft-float
# lp64 libgcc that provides __floatsidf / __subdf3).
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
