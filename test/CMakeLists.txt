#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(target)

# eas_test_target registers shell commands via linker sections; it must
# be whole-archived, so it is wrapped in $<LINK_LIBRARY> here.
list(APPEND EAS_KERNEL_LIBS $<LINK_LIBRARY:WHOLE_ARCHIVE,eas_test_target>)
set(EAS_KERNEL_LIBS ${EAS_KERNEL_LIBS} PARENT_SCOPE)
