#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

add_subdirectory(kernel_test)

# Peripheral-demo shell commands (gpio / i2c / spi): only build for
# the subsystems this board's defconfig enables.
if(CONFIG_GPIO OR CONFIG_I2C OR CONFIG_SPI)
    add_subdirectory(test_periph)
endif()

# The UDP/TCP tests drive the on-target net stack; only build them
# when networking is configured (boards without a NIC, e.g.
# qemu/arm64, link no subsys/net at all).
if(CONFIG_NET)
    add_subdirectory(test_net)
endif()
