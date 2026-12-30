# ============================================================================
# libVLC Video Receiver Backend
# RTSP/UDP playback through libVLC (the same RTSP stack VLC uses), decoded frames
# delivered as RGBA into the QtMultimedia video sink. Selected at build time by
# QGC_ENABLE_LIBVLC_VIDEOSTREAMING, which turns GStreamer off.
#   -DLIBVLC_ROOT=<dir with include/vlc/vlc.h and lib/libvlc.lib>
# ============================================================================

set(LIBVLC_ROOT "" CACHE PATH "libVLC SDK root (contains include/vlc/vlc.h)")

find_path(LIBVLC_INCLUDE_DIR
    NAMES vlc/vlc.h
    HINTS ${LIBVLC_ROOT}/include ${LIBVLC_ROOT}/sdk/include
)
find_library(LIBVLC_LIBRARY
    NAMES libvlc vlc
    HINTS ${LIBVLC_ROOT}/lib ${LIBVLC_ROOT}/sdk/lib
)

if(NOT LIBVLC_INCLUDE_DIR OR NOT LIBVLC_LIBRARY)
    message(FATAL_ERROR "QGC_ENABLE_LIBVLC_VIDEOSTREAMING is ON but libVLC was not found; set LIBVLC_ROOT")
endif()

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        LibVlcVideoReceiver.cc
        LibVlcVideoReceiver.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${LIBVLC_INCLUDE_DIR})
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ${LIBVLC_LIBRARY})
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_LIBVLC_STREAMING)
