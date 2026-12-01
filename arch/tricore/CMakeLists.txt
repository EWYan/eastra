# SPDX-License-Identifier: Apache-2.0
eas_library(eas_arch
    SOURCES head.S vectors.S boot.c context.c irq.c syscall.c timer.c
    CONFIG ARCH_TRICORE
    WHOLE_ARCHIVE
)
target_include_directories(eas_arch PRIVATE ${EAS_ROOT}/kernel)
