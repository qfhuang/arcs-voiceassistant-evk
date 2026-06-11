listenai_psram_library_named(app-mcp-tools)
listenai_library_sources(
    mcp_tool_brightness.c
    mcp_tool_volume.c
    mcp_tool_led.c
)

listenai_library_sources_ifdef(CONFIG_MCP_TOOL_CAMERA_ENABLE mcp_tool_camera.c)

if(CONFIG_MIDDLEWARE_ALARM)
    listenai_library_sources(mcp_tool_alarm.c)
endif()

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)
