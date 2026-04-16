if(CONFIG_MIDDLEWARE_MIC_CHECKER)

listenai_library_named(mic_checker)

listenai_library_sources(
    MICChecker.c
    pcm_analysis.c
    kiss_fft/kiss_fft.c
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(mic_checker PRIVATE m)

endif()
