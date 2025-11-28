add_subdirectory(launcher)
add_subdirectory(setting)

# 添加该目录到主库的包含路径
listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)