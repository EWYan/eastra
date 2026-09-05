#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

add_subdirectory(kernel_test)

# The UDP/TCP tests drive the on-target net stack; only build them
# when networking is configured (boards without a NIC, e.g.
# qemu_arm64, link no subsys/net at all).
if(CONFIG_NET)
    add_subdirectory(test_net)
endif()
