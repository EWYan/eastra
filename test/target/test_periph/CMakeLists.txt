#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Target-side peripheral-demo shell commands (gpio / i2c / spi).
#
# Each command file exercises one driver framework; every source is
# gated by its subsystem Kconfig so the library composes to whatever
# the board actually enables.  WHOLE_ARCHIVE is required because the
# commands register via a linker section with no symbol reference
# pointing at these objects (same rationale as kernel_test).
#
# Sources include generated/dt_devices.h, which rides the shared
# generated include dir exported by eas_include_flags.

set(EAS_TEST_PERIPH_SOURCES)
if(CONFIG_GPIO)
    list(APPEND EAS_TEST_PERIPH_SOURCES test_gpio.c)
endif()
if(CONFIG_I2C)
    list(APPEND EAS_TEST_PERIPH_SOURCES test_i2c.c)
endif()
if(CONFIG_SPI)
    list(APPEND EAS_TEST_PERIPH_SOURCES test_spi.c)
endif()
if(CONFIG_I2S)
    list(APPEND EAS_TEST_PERIPH_SOURCES audio_test.c)
endif()
if(CONFIG_GPIO_KEYS)
    list(APPEND EAS_TEST_PERIPH_SOURCES button_test.c)
endif()

if(EAS_TEST_PERIPH_SOURCES)
    eas_library(eas_test_periph
        SOURCES
            ${EAS_TEST_PERIPH_SOURCES}
        CONFIG TEST
        DEPENDS eas_shell
        WHOLE_ARCHIVE
    )
endif()
