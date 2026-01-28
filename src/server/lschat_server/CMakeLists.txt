listenai_include_directories(./)

listenai_library_named(lschat_server)

listenai_library_sources(
    voice_cloud.c
    mcp_tool_play_ctrl.c
    mcp_tool_audio_url.c
    mcp_tool_kuwo_music.c
    mcp_tool_volume.c
    mcp_tool_exit.c
    mcp_tool_show_qrcode.c
    mcp_tool_version_info.c
    mcp_tool_model_persona_update.c
    voice_img_upload.c
)

listenai_library_sources_ifdef(CONFIG_MCP_TOOL_EMOJI_ENABLE mcp_tool_emoji.c)
listenai_library_sources_ifdef(CONFIG_MCP_TOOL_CAMERA_ENABLE voice_img_upload.c)

add_subdirectory(wakeup)
add_subdirectory(mcp)
