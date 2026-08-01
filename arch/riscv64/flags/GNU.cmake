#
# Copyright (c) 2026 eastra contributors
#
# RISC-V64 arch flags for GNU GCC.
#
# Included by arch/riscv64/arch.cmake when CMAKE_C_COMPILER_ID is GNU.
# GCC's own libgcc is found automatically by its driver, so no extra
# link path is needed.

# -mno-relax as a compile flag disables assembler relaxation.
list(APPEND EAS_ARCH_CFLAGS -mno-relax)
list(APPEND EAS_ARCH_LDFLAGS -mno-relax)

target_compile_options(eas_common_compile INTERFACE ${EAS_ARCH_CFLAGS})
target_link_options(eas_common_link INTERFACE ${EAS_ARCH_LDFLAGS})
