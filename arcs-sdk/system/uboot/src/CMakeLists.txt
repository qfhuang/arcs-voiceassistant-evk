enable_language(ASM)

listenai_library_named(boot_app)

listenai_library_compile_options(
    PRIVATE
    -Oz
    -fomit-frame-pointer
    -foptimize-sibling-calls
    -fno-unwind-tables
    -fno-asynchronous-unwind-tables
)

set(BOOT_HAL_BASE ${ARCS_SDK_BASE}/soc/arcs/hal)
set(BOOT_HAL_CHIP_BASE ${BOOT_HAL_BASE}/chip/arcs)

listenai_compile_definitions(
    CHIP=4
    IC_BOARD=1
    PSRAM_LOG_CHECK=0
    IC_HAL_DCACHE_SIZE=32
    CONFIG_EXT_RAM
    IC_HAL_DCACHE_IS_COHERENT=0
    BOOT_HARTID=0
    MBX_AP_WORK=1
    CFG_RTOS=1
    IC_USE_RTOS=1
    BOARD_BOOTCLOCKRUN_SPI0_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_UART0_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_SPI1_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_UART1_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_SPI2_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_UART2_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_GPT_T0_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_GPT_S_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_GPADC_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_IR_TX_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_RGB_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_SDIO_H_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_QSPI0_CLK_DEF=0
    BOARD_BOOTCLOCKRUN_QSPI1_CLK_DEF=0
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/xzdec/include
    ${BOOT_HAL_CHIP_BASE}/driver/debug
    ${ARCS_SDK_BASE}/system/init
    ${ARCS_SDK_BASE}/system/log
    ${ARCS_SDK_BASE}/system/os/inc
    ${ARCS_SDK_BASE}/modules/letter-shell/src
)

if(CONFIG_BOOT_SECOND_STAGE)
    listenai_library_sources(
        start.S
        boot.c
        scatload.c
        syslog.c
        stdio_shim.c
    )
else()
    listenai_library_sources(
        start.S
        boot.c
        scatload.c
        cache.c
        runtime_globals.c
    )
endif()

listenai_library_sources_ifdef(CONFIG_BOOT_SECOND_STAGE
    main.c
    boot_default_app.c
    boot_flash.c
    boot_config.c
    boot_reset_cause.c
    boot_ota_handoff.c
    boot_stage_gate.c
    boot_recovery_adb_gate.c
    boot_mem_chunk.c
    boot_watchdog.c
    backtrace.c
    cache_ap.c
    system.c
    sysheap.c
    freertos_hook.c
    trng.c
    ${ARCS_SDK_BASE}/system/os/lisa_mem.c
    ${ARCS_SDK_BASE}/system/os/lisa_mutex.c
    ${ARCS_SDK_BASE}/system/os/lisa_time.c
)

listenai_library_sources_ifdef(CONFIG_BOOT_ADB
    boot_adb_runtime.c
    boot_adb_usb_descriptors.c
    boot_tusb_appclass_link.c
)

listenai_library_sources_ifdef(CONFIG_BOOT_ADB_SYNC
    boot_adb_storage.c
)

listenai_library_sources_ifdef(CONFIG_BOOT_ADB_SHELL
    ${ARCS_SDK_BASE}/system/log/lisa_log.c
    boot_lisa_log_backend.c
    boot_recovery_shell_cmds.c
    boot_sys_time.c
    boot_sha256.c
)

if(DEFINED CONFIG_BOOT_ADB_SHELL AND DEFINED CONFIG_SDK_MODULE_EASYLOGGER)
    listenai_library_sources(
        ${ARCS_SDK_BASE}/system/log/lisa_log_frontend_easylog.c
    )
endif()

listenai_library_sources_ifdef(CONFIG_BOOT_ADB_SYNC
    boot_adb_disk_policy.c
)

set(BOOT_USES_SD_STORAGE OFF)
if(CONFIG_BOOT_ADB_SYNC OR CONFIG_BOOT_OTA_SOURCE_TF)
    set(BOOT_USES_SD_STORAGE ON)
endif()

if(CONFIG_BOOT_SECOND_STAGE AND
   BOOT_USES_SD_STORAGE AND
   NOT CONFIG_LISA_SDMMC_DEVICE)
    listenai_library_sources(
        sdmmc_init.c
    )
endif()

listenai_library_sources_ifdef(CONFIG_BOOT_OTA_PACKAGE
    boot_md5.c
    boot_nvs.c
    boot_partab.c
    boot_env.c
    boot_ota_manifest.c
    boot_ota_source.c
    boot_ota_lifecycle.c
    boot_ota_request.c
    boot_remap.c
    boot_crc32.c
    boot_ota.c
    ${ARCS_SDK_BASE}/modules/cjson/cJSON.c
    xzdec/xz_crc32.c
    xzdec/xz_dec_stream.c
    xzdec/xz_dec_lzma2.c
    xzdec/xz_dec_bcj.c
)

if(DEFINED CONFIG_BOOT_OTA_PACKAGE AND DEFINED CONFIG_BOOT_CONTROL_STORE_FLASH)
    listenai_library_sources(
        boot_control_store_flash.c
    )
endif()

if(DEFINED CONFIG_BOOT_OTA_PACKAGE AND DEFINED CONFIG_BOOT_CONTROL_STORE_NONE)
    listenai_library_sources(
        boot_control_store_none.c
    )
endif()

if(DEFINED CONFIG_BOOT_OTA_PACKAGE AND DEFINED CONFIG_BOOT_CONTROL_STORE_TEST)
    listenai_library_sources(
        boot_control_store_test.c
    )
endif()

target_link_libraries(boot_app PUBLIC arcs-hal freertos heap)

if(BOOT_USES_SD_STORAGE)
    target_link_libraries(boot_app PUBLIC lsfs)
endif()

if(BOOT_USES_SD_STORAGE)
    target_link_libraries(boot_app PUBLIC disk)
endif()

if(DEFINED CONFIG_BOOT_ADB_SHELL)
    target_link_libraries(boot_app PUBLIC letter-shell)
endif()

if(DEFINED CONFIG_SDK_MODULE_EASYLOGGER)
    target_link_libraries(boot_app PUBLIC easylogger)
endif()

if(DEFINED CONFIG_BOOT_OTA_PACKAGE)
    listenai_include_directories(
        ${ARCS_SDK_BASE}/modules/cjson
    )
    target_link_libraries(boot_app PUBLIC m)
endif()
