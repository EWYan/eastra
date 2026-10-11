#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# NimBLE host port for eastra (HCI over IPC/RPMsg).
#
# Follows the fatfs integration pattern: third-party sources are
# compiled in place from the external content root
# (-DEAS_EXTERNAL_ROOT; the manifest sets EAS_EXT_MYNEWT_NIMBLE) and
# configured through an own syscfg.h shim (npl/include) that shadows
# -- and then #include_next's -- the NimBLE default one, so the
# upstream checkout stays pristine.
#

if(CONFIG_BLUETOOTH AND NOT EAS_EXT_MYNEWT_NIMBLE)
    message(FATAL_ERROR
        "CONFIG_BLUETOOTH needs the external NimBLE sources.  Configure "
        "with -DEAS_EXTERNAL_ROOT=<dir> whose manifest.yaml provides "
        "EAS_EXT_MYNEWT_NIMBLE to the mynewt-nimble checkout (see "
        "cmake/external.cmake).")
endif()

set(EAS_BT_NIMBLE ${EAS_EXT_MYNEWT_NIMBLE})

# Own glue: NPL kernel adaptation, HCI RPMsg transport, subsystem
# lifecycle.
eas_library(eas_bluetooth
    SOURCES
        bt_eas.c
        npl/npl_os_eas.c
        transport/hci_rpmsg.c
    CONFIG BLUETOOTH
    DEPENDS eas_kernel eas_ipc_rpmsg
)

# NimBLE include paths, shadow order first.  Exported so applications
# consuming the host API (host/ble_*.h) reuse the same list.
set(EAS_BT_NIMBLE_INCLUDE
    ${CMAKE_CURRENT_SOURCE_DIR}/npl/include
    ${EAS_BT_NIMBLE}/porting/nimble/include
    ${EAS_BT_NIMBLE}/nimble/include
    ${EAS_BT_NIMBLE}/nimble/host/include
    ${EAS_BT_NIMBLE}/nimble/host/services/gap/include
    ${EAS_BT_NIMBLE}/nimble/host/util/include
    ${EAS_BT_NIMBLE}/nimble/transport/include
    CACHE INTERNAL "NimBLE include paths for eas_bluetooth consumers")

if(CONFIG_BLUETOOTH)
    # Host-only build: the NimBLE kernel-agnostic OSAL layer
    # (porting/nimble/src) minus the controller-only cputime/timer
    # files, the transport pools, the GAP service and the whole host.
    # ble_sm_alg.c is dropped: pairing is disabled in this port
    # (BLE_SM_LEGACY/BLE_SM_SC stay 0) and it is the only host file
    # dragging in mbedTLS headers.
    file(GLOB EAS_BT_HOST_SRCS ${EAS_BT_NIMBLE}/nimble/host/src/*.c)
    list(REMOVE_ITEM EAS_BT_HOST_SRCS
        ${EAS_BT_NIMBLE}/nimble/host/src/ble_sm_alg.c)

    set(EAS_BT_NIMBLE_SRCS
        ${EAS_BT_NIMBLE}/porting/nimble/src/endian.c
        ${EAS_BT_NIMBLE}/porting/nimble/src/mem.c
        ${EAS_BT_NIMBLE}/porting/nimble/src/nimble_port.c
        ${EAS_BT_NIMBLE}/porting/nimble/src/os_mbuf.c
        ${EAS_BT_NIMBLE}/porting/nimble/src/os_mempool.c
        ${EAS_BT_NIMBLE}/porting/nimble/src/os_msys.c
        ${EAS_BT_NIMBLE}/nimble/transport/src/transport.c
        ${EAS_BT_NIMBLE}/nimble/host/services/gap/src/ble_svc_gap.c
        ${EAS_BT_NIMBLE}/nimble/host/util/src/addr.c
        ${EAS_BT_HOST_SRCS}
    )

    target_sources(eas_bluetooth PRIVATE ${EAS_BT_NIMBLE_SRCS})

    target_include_directories(eas_bluetooth PRIVATE ${EAS_BT_NIMBLE_INCLUDE})

    # Upstream dynamic allocations (GATT registry, mem.c pools) go
    # through malloc/free/realloc: reroute them to the kernel
    # default heap.
    target_compile_definitions(eas_bluetooth PRIVATE
        malloc=eas_malloc
        free=eas_free
        realloc=eas_realloc
        calloc=eas_calloc)

    # Upstream code is not warning-clean under this tree's -Wall
    # -Wextra -Werror; silence warnings for the pristine checkout
    # only (own glue files keep the full checks).
    set_source_files_properties(${EAS_BT_NIMBLE_SRCS} PROPERTIES
        COMPILE_OPTIONS "-w"
    )
endif()
