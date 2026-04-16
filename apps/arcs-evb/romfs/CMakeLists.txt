# ROMFS镜像生成配置

# 定义源目录和输出文件
set(ROMFS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/image")
set(ROMFS_OUTPUT_DIR "${CMAKE_BINARY_DIR}")
set(ROMFS_IMAGE_FILE "${ROMFS_OUTPUT_DIR}/romfs.bin")
set(ROMFS_PY_TOOL "${PROJECT_TOP_DIR}/tools/romfs.py")

# 检查genromfs工具是否可用
find_program(GENROMFS_EXECUTABLE genromfs)
find_package(Python3 QUIET COMPONENTS Interpreter)

unset(ROMFS_PACK_COMMAND)
unset(ROMFS_PACK_ARGS)
unset(ROMFS_PACKER_NAME)

if(GENROMFS_EXECUTABLE)
    set(ROMFS_PACKER_NAME "genromfs")
    set(ROMFS_PACK_COMMAND ${GENROMFS_EXECUTABLE})
    set(ROMFS_PACK_ARGS
        -f ${ROMFS_IMAGE_FILE}
        -d ${ROMFS_SOURCE_DIR}
        -V arcs-evb
    )
    message(STATUS "Found genromfs: ${GENROMFS_EXECUTABLE}")
elseif(Python3_Interpreter_FOUND AND EXISTS "${ROMFS_PY_TOOL}")
    set(ROMFS_PACKER_NAME "tools/romfs.py")
    set(ROMFS_PACK_COMMAND ${Python3_EXECUTABLE})
    set(ROMFS_PACK_ARGS
        ${ROMFS_PY_TOOL}
        pack
        -i ${ROMFS_SOURCE_DIR}
        -o ${ROMFS_IMAGE_FILE}
        -n arcs-evb
    )
    message(STATUS "genromfs not found, falling back to ${ROMFS_PY_TOOL}")
elseif(CONFIG_APLICATION_PACK_IMAGES)
    message(FATAL_ERROR
        "Neither genromfs nor Python3+tools/romfs.py is available, romfs.bin cannot be generated for image packing"
    )
else()
    message(WARNING
        "Neither genromfs nor Python3+tools/romfs.py is available, romfs.bin will not be generated automatically"
    )
endif()

if(ROMFS_PACK_COMMAND)
    # 添加自定义目标：生成romfs镜像
    add_custom_target(generate_romfs_image ALL
        COMMAND ${CMAKE_COMMAND} -E echo "Generating romfs.bin from ${ROMFS_SOURCE_DIR}"
        COMMAND ${ROMFS_PACK_COMMAND} ${ROMFS_PACK_ARGS}
        BYPRODUCTS ${ROMFS_IMAGE_FILE}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Generating ROMFS image: ${ROMFS_IMAGE_FILE}"
        VERBATIM
    )

    message(STATUS "Using ${ROMFS_PACKER_NAME} to generate romfs.bin")
    message(STATUS "romfs.bin will be generated at: ${ROMFS_IMAGE_FILE}")
endif()
