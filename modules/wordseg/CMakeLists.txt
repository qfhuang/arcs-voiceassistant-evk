set(WORDSEG_MODULE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(WORDSEG_EXPORT_INCLUDE_DIR ${WORDSEG_MODULE_DIR}/include)
set(WORDSEG_EXPORT_LIB_FILE ${WORDSEG_MODULE_DIR}/libwordseg.a)
set(WORDSEG_UPSTREAM_REPO_URL "https://cloud.listenai.com/CSKG836746/arcs-sdk/wordseg.git")
set(WORDSEG_SOURCE_CACHE_DIR ${WORDSEG_MODULE_DIR}/source)

set(WORDSEG_BUILD_FROM_SOURCE OFF)
set(WORDSEG_ACTIVE_INCLUDE_DIRS ${WORDSEG_EXPORT_INCLUDE_DIR})
set(WORDSEG_ACTIVE_SOURCE_FILES)
set(WORDSEG_SYNC_INCLUDE_DIR ${WORDSEG_EXPORT_INCLUDE_DIR})

if(DEFINED CONFIG_WORDSEG_BUILD_SOURCE AND CONFIG_WORDSEG_BUILD_SOURCE)
    set(WORDSEG_BUILD_FROM_SOURCE ON)
    find_package(Git QUIET)
    if(NOT GIT_FOUND)
        message(FATAL_ERROR "CONFIG_WORDSEG_BUILD_SOURCE requires git, but git was not found.")
    endif()

    if(NOT EXISTS "${WORDSEG_SOURCE_CACHE_DIR}/.git")
        if(EXISTS "${WORDSEG_SOURCE_CACHE_DIR}")
            file(GLOB WORDSEG_SOURCE_CACHE_CONTENTS RELATIVE
                "${WORDSEG_SOURCE_CACHE_DIR}"
                "${WORDSEG_SOURCE_CACHE_DIR}/*"
            )
            if(WORDSEG_SOURCE_CACHE_CONTENTS)
                message(FATAL_ERROR
                    "Expected cached wordseg repo at ${WORDSEG_SOURCE_CACHE_DIR}, but the directory exists "
                    "and is not a git repository. Remove it and retry."
                )
            endif()
        endif()

        message(STATUS "Cloning wordseg source to ${WORDSEG_SOURCE_CACHE_DIR}")
        execute_process(
            COMMAND ${GIT_EXECUTABLE} clone ${WORDSEG_UPSTREAM_REPO_URL} ${WORDSEG_SOURCE_CACHE_DIR}
            WORKING_DIRECTORY ${WORDSEG_MODULE_DIR}
            RESULT_VARIABLE WORDSEG_CLONE_RESULT
            OUTPUT_VARIABLE WORDSEG_CLONE_STDOUT
            ERROR_VARIABLE WORDSEG_CLONE_STDERR
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_STRIP_TRAILING_WHITESPACE
        )
        if(NOT WORDSEG_CLONE_RESULT EQUAL 0)
            message(FATAL_ERROR
                "Failed to clone wordseg source from ${WORDSEG_UPSTREAM_REPO_URL}\n"
                "stdout:\n${WORDSEG_CLONE_STDOUT}\n"
                "stderr:\n${WORDSEG_CLONE_STDERR}"
            )
        endif()
    endif()

    # Patch the current upstream cache so source builds stay reproducible.
    set(WORDSEG_ENGINE_FIX_FILE ${WORDSEG_SOURCE_CACHE_DIR}/source/wordseg_engine.c)
    if(EXISTS "${WORDSEG_ENGINE_FIX_FILE}")
        file(READ "${WORDSEG_ENGINE_FIX_FILE}" WORDSEG_ENGINE_FILE_CONTENT)
        set(WORDSEG_ENGINE_FILE_CONTENT_FIXED "${WORDSEG_ENGINE_FILE_CONTENT}")

        string(REPLACE
            "ivAssert(nLen < (pTmpBuf->szPinyinLst[nPinyinNum]));"
            "ivAssert(nLen < sizeof(pTmpBuf->szPinyinLst[nPinyinNum]));"
            WORDSEG_ENGINE_FILE_CONTENT_FIXED
            "${WORDSEG_ENGINE_FILE_CONTENT_FIXED}"
        )

        if(NOT WORDSEG_ENGINE_FILE_CONTENT_FIXED MATCHES "pTmpBuf->szPinyinLst\\[nPinyinNum\\]\\[nLen\\] = 0;")
            string(REPLACE
                "strncpy(pTmpBuf->szPinyinLst[nPinyinNum], pOrgWord + nOrgWordOffset, nLen);"
                "strncpy(pTmpBuf->szPinyinLst[nPinyinNum], pOrgWord + nOrgWordOffset, nLen);\n                pTmpBuf->szPinyinLst[nPinyinNum][nLen] = 0;"
                WORDSEG_ENGINE_FILE_CONTENT_FIXED
                "${WORDSEG_ENGINE_FILE_CONTENT_FIXED}"
            )
        endif()

        if(NOT WORDSEG_ENGINE_FILE_CONTENT_FIXED STREQUAL WORDSEG_ENGINE_FILE_CONTENT)
            file(WRITE "${WORDSEG_ENGINE_FIX_FILE}" "${WORDSEG_ENGINE_FILE_CONTENT_FIXED}")
        endif()
    endif()

    set(WORDSEG_ACTIVE_INCLUDE_DIRS
        ${WORDSEG_SOURCE_CACHE_DIR}/include
        ${WORDSEG_SOURCE_CACHE_DIR}/source
    )
    file(GLOB WORDSEG_ACTIVE_SOURCE_FILES "${WORDSEG_SOURCE_CACHE_DIR}/source/*.c")
    list(SORT WORDSEG_ACTIVE_SOURCE_FILES)
    set(WORDSEG_SYNC_INCLUDE_DIR ${WORDSEG_SOURCE_CACHE_DIR}/include)

    if(NOT WORDSEG_ACTIVE_SOURCE_FILES)
        message(FATAL_ERROR "No wordseg source files found in ${WORDSEG_SOURCE_CACHE_DIR}/source.")
    endif()
endif()

listenai_include_directories(
    ${WORDSEG_ACTIVE_INCLUDE_DIRS}
)

if(WORDSEG_BUILD_FROM_SOURCE)
    add_library(wordseg STATIC "")
    target_link_libraries(wordseg PUBLIC listenai_interface)
    target_sources(wordseg PRIVATE
        ${WORDSEG_ACTIVE_SOURCE_FILES}
    )

    add_custom_command(TARGET wordseg POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:wordseg>
            ${WORDSEG_EXPORT_LIB_FILE}
        COMMENT "Updating libwordseg.a from source build"
    )

    add_custom_command(TARGET wordseg POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E remove_directory ${WORDSEG_EXPORT_INCLUDE_DIR}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${WORDSEG_EXPORT_INCLUDE_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${WORDSEG_SYNC_INCLUDE_DIR}
            ${WORDSEG_EXPORT_INCLUDE_DIR}
        COMMENT "Updating exported wordseg headers from source build"
    )
endif()

listenai_library_named(wordseg_plat)

listenai_library_sources(
    plat_os.c
)

target_link_libraries(wordseg_plat PUBLIC
    ${WORDSEG_EXPORT_LIB_FILE}
)

if(WORDSEG_BUILD_FROM_SOURCE)
    add_dependencies(wordseg_plat wordseg)
endif()
