listenai_include_directories(./)

# Register .mcp_tool linker section for MCP tool registry
listenai_add_linker_section(
    FILE ${CMAKE_CURRENT_SOURCE_DIR}/mcp-sections.ld
    SLOT ROM
    SORT_KEY "50-app"
)

listenai_psram_library_named(lschat_server)

listenai_library_sources(
    pdk_cloud.c
    mcp_tool_play_ctrl.c
    mcp_tool_audio_url.c
    mcp_tool_kuwo_music.c
    mcp_tool_volume.c
    mcp_tool_exit.c
    pdk_img_upload.c
    mcp_tool_version_info.c
)

listenai_library_sources_ifdef(CONFIG_MCP_TOOL_CAMERA_ENABLE pdk_img_upload.c)

listenai_add_subdirectory_ifdef(CONFIG_ACOMP_WAKEUP wakeup)
add_subdirectory(mcp)
