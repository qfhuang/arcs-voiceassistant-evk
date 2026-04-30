if(CONFIG_PARTITION_MANAGER)

listenai_psram_library_named(partition_manager)

listenai_library_sources(
    partition_manager.c
    ${CMAKE_BINARY_DIR}/partitions/partitions_gen.c
    storage_ops.c
)

listenai_library_sources_ifdef(CONFIG_PARTITION_MANAGER_FLASH
    storage_flash.c
)

listenai_library_sources_ifdef(CONFIG_PARTITION_MANAGER_EMMC
    storage_emmc.c
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_BINARY_DIR}/partitions
)

endif()
