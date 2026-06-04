listenai_psram_library_named(shell_cmds)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

listenai_library_sources(
    kv.c
    # player.c
    sys.c
    # app.c
    heap.c
    id_cmd.c
    # fs.c
    mic_bias.c
    http_speed_test.c
    mp3_test.c
    modemcell.c
)

listenai_library_sources_ifdef(CONFIG_LISA_BLUETOOTH
    ble.c
)

listenai_library_sources_ifdef(CONFIG_WIFI
    wifi.c
)

listenai_library_sources_ifdef(CONFIG_MFG_CLI
    mfg.c
)

listenai_library_sources_ifdef(CONFIG_BT_SHELL
    bt.c
)

listenai_library_sources_ifdef(CONFIG_ACMF
    acmf.c
)

listenai_library_sources_ifdef(CONFIG_SCAN_SERVER
    scan.c
    camera_test.c
)

listenai_library_sources_ifdef(CONFIG_WORDSEG_SHELL
    wordseg.c
)

listenai_library_sources_ifdef(CONFIG_OTA_SHELL
    ota.c
)

listenai_library_sources_ifdef(CONFIG_FILE_SYSTEM
    shell_fs.c
)

listenai_library_sources_ifdef(CONFIG_MIDDLEWARE_MIC_CHECKER
    mic_test.c
)

listenai_library_sources_ifdef(CONFIG_MIDDLEWARE_SLEEP
    sleep_test.c
)

listenai_library_sources_ifdef(CONFIG_PARTITION_SHELL
    partition.c
)

listenai_library_sources_ifdef(CONFIG_SQLITE_SHELL
    sqlite_shell.c
)

listenai_library_sources_ifdef(CONFIG_LISA_HTTP
    http_speed_test.c
)

listenai_library_sources_ifdef(CONFIG_VENDOR_STORAGE_ENABLE
    vendor.c
)
listenai_library_sources_ifdef(CONFIG_LISA_MODEM
    net.c
)
