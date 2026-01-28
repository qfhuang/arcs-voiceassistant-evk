# ROMFS镜像生成配置

# 定义源目录和输出文件
set(ROMFS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/image")
set(ROMFS_OUTPUT_DIR "${CMAKE_BINARY_DIR}")
set(ROMFS_IMAGE_FILE "${ROMFS_OUTPUT_DIR}/romfs.image")

# 检查genromfs工具是否可用
find_program(GENROMFS_EXECUTABLE genromfs)
if(NOT GENROMFS_EXECUTABLE)
    message(WARNING "genromfs not found in PATH, romfs.image will not be generated automatically")
else()
    message(STATUS "Found genromfs: ${GENROMFS_EXECUTABLE}")

    # 添加自定义目标：生成romfs镜像
    add_custom_target(generate_romfs_image ALL
        COMMAND ${CMAKE_COMMAND} -E echo "Generating romfs.image from ${ROMFS_SOURCE_DIR}"
        COMMAND ${GENROMFS_EXECUTABLE} -f ${ROMFS_IMAGE_FILE} -d ${ROMFS_SOURCE_DIR} -V arcs-evb
        BYPRODUCTS ${ROMFS_IMAGE_FILE}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Generating ROMFS image: ${ROMFS_IMAGE_FILE}"
        VERBATIM
    )

    message(STATUS "romfs.image will be generated at: ${ROMFS_IMAGE_FILE}")
endif()
