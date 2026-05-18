# Partition-derived Kconfig values must exist before listenai-cmake triggers
# the app's Kconfig merge/parse.
set(_evb_flash_xip_base 0x30000000)
set(_evb_stage_dir ${CMAKE_CURRENT_LIST_DIR}/res/${ARCS_EVB_VARIANT})
set(_evb_partitions_yaml ${_evb_stage_dir}/partitions.yaml)
set(_evb_partitions_out ${CMAKE_BINARY_DIR}/partitions)
set(_evb_partitions_gen_cmake ${_evb_partitions_out}/partitions_gen.cmake)
set(_evb_partitions_auto_conf ${_evb_partitions_out}/partitions_auto.conf)

execute_process(
    COMMAND python3 ${PROJECT_TOP_DIR}/script/partition_gen/partition_gen.py
            --input      ${_evb_partitions_yaml}
            --outdir     ${_evb_partitions_out}
            --flash-base ${_evb_flash_xip_base}
            --build-dir  ${CMAKE_BINARY_DIR}
            --stage-dir  ${_evb_stage_dir}
    RESULT_VARIABLE _evb_partitions_rc
)
if(NOT _evb_partitions_rc EQUAL 0)
    message(FATAL_ERROR "partition_gen.py failed (rc=${_evb_partitions_rc})")
endif()

include(${_evb_partitions_gen_cmake})

if(NOT DEFINED PARTITION_EASYFLASH_OFFSET)
    message(FATAL_ERROR
        "easyflash partition offset is required in apps/arcs-evb/res/${ARCS_EVB_VARIANT}/partitions.yaml"
    )
endif()
if(NOT DEFINED PARTITION_EASYFLASH_SIZE)
    message(FATAL_ERROR
        "easyflash partition size is required in apps/arcs-evb/res/${ARCS_EVB_VARIANT}/partitions.yaml"
    )
endif()

function(_evb_require_partition_file_resource part_name addr_var length_var)
    string(TOUPPER "${part_name}" _part_upper)
    set(_offset_var "PARTITION_${_part_upper}_OFFSET")
    set(_filesize_var "PARTITION_${_part_upper}_FILESIZE")
    if(NOT DEFINED ${_offset_var})
        message(FATAL_ERROR
            "${part_name} partition offset is required in apps/arcs-evb/res/${ARCS_EVB_VARIANT}/partitions.yaml"
        )
    endif()
    if(NOT DEFINED ${_filesize_var})
        message(FATAL_ERROR
            "${part_name} partition filesize is required in apps/arcs-evb/res/${ARCS_EVB_VARIANT}/partitions.yaml"
        )
    endif()

    math(EXPR _resource_addr
        "${_evb_flash_xip_base} + ${${_offset_var}}"
        OUTPUT_FORMAT HEXADECIMAL
    )
    math(EXPR _resource_length
        "${${_filesize_var}}"
        OUTPUT_FORMAT DECIMAL
    )
    set(${addr_var} "${_resource_addr}" PARENT_SCOPE)
    set(${length_var} "${_resource_length}" PARENT_SCOPE)
endfunction()

math(EXPR _evb_mem_flash_base
    "${_evb_flash_xip_base} + ${PARTITION_CP_OFFSET}"
    OUTPUT_FORMAT HEXADECIMAL
)
math(EXPR _evb_mem_ap_flash_base
    "${_evb_flash_xip_base} + ${PARTITION_AP_OFFSET}"
    OUTPUT_FORMAT HEXADECIMAL
)
math(EXPR _evb_easyflash_start_addr
    "${_evb_flash_xip_base} + ${PARTITION_EASYFLASH_OFFSET}"
    OUTPUT_FORMAT HEXADECIMAL
)
math(EXPR _evb_easyflash_env_area_size
    "${PARTITION_EASYFLASH_SIZE}"
    OUTPUT_FORMAT DECIMAL
)

set(_evb_romfs_conf
    "CONFIG_ROMFS_IMAGE_ADDR=0x0\nCONFIG_ROMFS_IMAGE_SIZE=0x0\n"
)
if(DEFINED PARTITION_ROMFS_OFFSET AND DEFINED PARTITION_ROMFS_SIZE)
    math(EXPR _evb_romfs_image_addr
        "${_evb_flash_xip_base} + ${PARTITION_ROMFS_OFFSET}"
        OUTPUT_FORMAT HEXADECIMAL
    )
    math(EXPR _evb_romfs_image_size
        "${PARTITION_ROMFS_SIZE}"
        OUTPUT_FORMAT HEXADECIMAL
    )
    set(_evb_romfs_conf
        "CONFIG_ROMFS_IMAGE_ADDR=${_evb_romfs_image_addr}\nCONFIG_ROMFS_IMAGE_SIZE=${_evb_romfs_image_size}\n"
    )
endif()

set(_evb_tone_conf
    "CONFIG_TONE_ACTIVE_ADDR=0x0\nCONFIG_TONE_ACTIVE_SIZE=0x0\n"
)
if(DEFINED PARTITION_TONE_OFFSET AND DEFINED PARTITION_TONE_SIZE)
    math(EXPR _evb_tone_active_addr
        "${_evb_flash_xip_base} + ${PARTITION_TONE_OFFSET}"
        OUTPUT_FORMAT HEXADECIMAL
    )
    math(EXPR _evb_tone_active_size
        "${PARTITION_TONE_SIZE}"
        OUTPUT_FORMAT HEXADECIMAL
    )
    set(_evb_tone_conf
        "CONFIG_TONE_ACTIVE_ADDR=${_evb_tone_active_addr}\nCONFIG_TONE_ACTIVE_SIZE=${_evb_tone_active_size}\n"
    )
endif()

set(_evb_algo_resource_conf "")
if(DEFINED PARTITION_ALGO_MODEL_OFFSET AND DEFINED PARTITION_ALGO_WRAP_OFFSET)
    _evb_require_partition_file_resource(
        "algo_model"
        _evb_wakeup_algo_addr
        _evb_wakeup_algo_length
    )
    _evb_require_partition_file_resource(
        "algo_wrap"
        _evb_wakeup_wrap_addr
        _evb_wakeup_wrap_length
    )
    string(APPEND _evb_algo_resource_conf
        "CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_ADDRESS=${_evb_wakeup_algo_addr}\n"
        "CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_LENGTH=${_evb_wakeup_algo_length}\n"
        "CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_ADDRESS=${_evb_wakeup_wrap_addr}\n"
        "CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_LENGTH=${_evb_wakeup_wrap_length}\n"
    )
endif()

file(WRITE ${_evb_partitions_auto_conf}
    "# Auto-generated from apps/arcs-evb/res/${ARCS_EVB_VARIANT}/partitions.yaml. Do not edit.\n"
    "CONFIG_MEM_FLASH_BASE=${_evb_mem_flash_base}\n"
    "CONFIG_MEM_FLASH_SIZE=${PARTITION_CP_SIZE}\n"
    "CONFIG_MEM_AP_FLASH_BASE=${_evb_mem_ap_flash_base}\n"
    "CONFIG_MEM_AP_FLASH_SIZE=${PARTITION_AP_SIZE}\n"
    "${_evb_romfs_conf}"
    "${_evb_tone_conf}"
    "${_evb_algo_resource_conf}"
    "CONFIG_LS_EF_START_ADDR=${_evb_easyflash_start_addr}\n"
    "CONFIG_LS_EF_ENV_AREA_SIZE=${_evb_easyflash_env_area_size}\n"
)

# Keep prj.conf values for readability during migration, but let the
# partition-derived fragment win by appending it last.
list(APPEND CONFIG_FILES ${_evb_partitions_auto_conf})

function(_evb_add_partition_pack_targets build_target output_prefix)
    set(_pm_pack_all_deps)
    foreach(_pm_storage IN LISTS PARTITION_PACKED_STORAGES)
        set(_pm_cfg ${_evb_partitions_out}/pack_config_${_pm_storage}.json)
        set(_pm_out ${CMAKE_BINARY_DIR}/${output_prefix}-${_pm_storage}-all.bin)
        set(_pm_tgt ${output_prefix}-pack-${_pm_storage})
        add_custom_target(${_pm_tgt}
            COMMAND python3 ${PROJECT_TOP_DIR}/script/bin_packer.py ${_pm_cfg} -o ${_pm_out}
            DEPENDS ${build_target} ${_pm_cfg}
            BYPRODUCTS ${_pm_out}
            COMMENT "Packing ${_pm_storage} image -> ${output_prefix}-${_pm_storage}-all.bin"
            VERBATIM
        )
        list(APPEND _pm_pack_all_deps ${_pm_tgt})
    endforeach()
    if(_pm_pack_all_deps)
        add_custom_target(${output_prefix}-pack DEPENDS ${_pm_pack_all_deps})
    endif()
endfunction()
