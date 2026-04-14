# Smart Door Lock category
listenai_library_sources(
    smart_door_lock_init.c
    door_lock_event.c
    door_lock_core.c
    camera_mgr.c
    algo_mgr.c
    display_mgr.c
    cloud_stream_mgr.c
)

listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR})
