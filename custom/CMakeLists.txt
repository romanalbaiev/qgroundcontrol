# ============================================================================
# Stab-K GCS: custom QGroundControl build for a GPS-free ArduCopter with the
# Stab-K camera position hold running on a companion Raspberry Pi.
# ============================================================================

message(STATUS "QGC: Adding Stab-K custom plugin")

list(APPEND CUSTOM_RESOURCES ${CMAKE_CURRENT_SOURCE_DIR}/custom.qrc)
set(QGC_RESOURCES ${QGC_RESOURCES} ${CUSTOM_RESOURCES} CACHE STRING "Paths to .qrc Resources" FORCE)
set(QML_IMPORT_PATH ${QML_IMPORT_PATH} "${CMAKE_CURRENT_SOURCE_DIR}/res" CACHE STRING "Extra qml import paths" FORCE)

# QML module with the Stab-K controls: import StabK.Controls
qt_add_library(StabKControlsModule STATIC)

set(STABK_QML
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/StabKPanel.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/StabKSettingsDialog.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/StabKAlert.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/WarningBar.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/PreflightPanel.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/DiagPanel.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/ChoiceRow.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/AttitudePfd.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/HoldButton.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/FlightStrip.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/VideoMarkers.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/MotorsPanel.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/EfficiencyBar.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/MapPickOverlay.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/StabKStyle.js
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/OsdChip.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/OsdValue.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/NumRow.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/UsbVideoView.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/DragMove.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/BatteryDialog.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/MarksDialog.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/MarksMapLayer.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/CompassCalCard.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/CompassQuality.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/ReturnStatus.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/ReturnBanner.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/GripDots.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/Mark.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/Theme.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/SliderRow.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/ColorRow.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/CheckRow.qml
)
set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qgc_set_qt_resource_alias(${STABK_QML})

qt_add_qml_module(StabKControlsModule
    URI StabK.Controls
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES ${STABK_QML}
    NO_PLUGIN
)

# GPU picture adjustments for the USB capture video (UsbVideoView)
find_package(Qt6 REQUIRED COMPONENTS ShaderTools)
qt_add_shaders(StabKControlsModule "stabk_shaders"
    PREFIX "/StabK/shaders"
    BASE ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/shaders
    FILES ${CMAKE_CURRENT_SOURCE_DIR}/res/StabK/Controls/shaders/videoadjust.frag
)

set(CUSTOM_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/CustomPlugin.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/CustomPlugin.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/StabKController.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/StabKController.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FlightEfficiency.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FlightEfficiency.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/CruiseControl.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/CruiseControl.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/StabLandControl.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/StabLandControl.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/NavOverlay.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/NavOverlay.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/PowerLink.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/PowerLink.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/GcsOptions.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/GcsOptions.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FlightHealth.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FlightHealth.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/BatteryBook.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/BatteryBook.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/MarkBook.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/MarkBook.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FcParams.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FcParams.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FcBatterySync.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FcBatterySync.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/CompassCal.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/CompassCal.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/StabReturn.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/StabReturn.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/UsbVideo.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/UsbVideo.h
    CACHE INTERNAL "" FORCE
)

# The Stab-K sources carry Ukrainian UI strings; MSVC reads BOM-less files in
# the system code page unless told otherwise. The sources are compiled into the
# top-level executable target, so the property is set in that directory.
set(_stabk_cxx_sources ${CUSTOM_SOURCES})
list(FILTER _stabk_cxx_sources INCLUDE REGEX "\\.cc$")
set_source_files_properties(${_stabk_cxx_sources}
    DIRECTORY ${CMAKE_SOURCE_DIR}
    PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>"
)

set(_stabk_libraries StabKControlsModule)

# ----------------------------------------------------------------------------
# Android: HDMI/USB capture card read directly with libusb + libuvc (UsbVideo).
# Most Android tablets do not expose external UVC cameras through the camera
# service, so QGC's own video source never lists the card there.
# ----------------------------------------------------------------------------
if(ANDROID)
    CPMAddPackage(NAME stabk_libusb GITHUB_REPOSITORY libusb/libusb GIT_TAG v1.0.29 DOWNLOAD_ONLY YES)
    CPMAddPackage(NAME stabk_libuvc GITHUB_REPOSITORY libuvc/libuvc GIT_TAG v0.0.9 DOWNLOAD_ONLY YES)

    set(_usb ${stabk_libusb_SOURCE_DIR})
    set(_uvc ${stabk_libuvc_SOURCE_DIR})

    add_library(StabKUsbVideo STATIC
        ${_usb}/libusb/core.c
        ${_usb}/libusb/descriptor.c
        ${_usb}/libusb/hotplug.c
        ${_usb}/libusb/io.c
        ${_usb}/libusb/strerror.c
        ${_usb}/libusb/sync.c
        ${_usb}/libusb/os/linux_usbfs.c
        ${_usb}/libusb/os/linux_netlink.c
        ${_usb}/libusb/os/events_posix.c
        ${_usb}/libusb/os/threads_posix.c
        ${_uvc}/src/ctrl.c
        ${_uvc}/src/ctrl-gen.c
        ${_uvc}/src/device.c
        ${_uvc}/src/diag.c
        ${_uvc}/src/frame.c
        ${_uvc}/src/init.c
        ${_uvc}/src/misc.c
        ${_uvc}/src/stream.c
    )

    # libuvc's config header, without JPEG (frames are decoded by Qt)
    set(libuvc_VERSION 0.0.9)
    set(libuvc_VERSION_MAJOR 0)
    set(libuvc_VERSION_MINOR 0)
    set(libuvc_VERSION_PATCH 9)
    configure_file(${_uvc}/include/libuvc/libuvc_config.h.in
                   ${CMAKE_CURRENT_BINARY_DIR}/stabk_uvc/include/libuvc/libuvc_config.h @ONLY)

    target_include_directories(StabKUsbVideo
        PRIVATE
            ${_usb}/android
            ${_usb}/libusb/os
        PUBLIC
            ${_usb}/libusb
            ${_uvc}/include
            ${CMAKE_CURRENT_BINARY_DIR}/stabk_uvc/include
    )
    target_compile_options(StabKUsbVideo PRIVATE -fvisibility=hidden -pthread -w)
    target_link_libraries(StabKUsbVideo PUBLIC log)
    target_compile_definitions(StabKUsbVideo INTERFACE STABK_USB_VIDEO)

    list(APPEND _stabk_libraries StabKUsbVideo)

    # DJI Goggles 2 on the tablet's USB-C (the tablet as DJI Fly's "phone"): protocol + hardware H.264 decoding
    add_library(StabKGoggles STATIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/GogglesLink.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/GogglesLink.h
        ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/GogglesStream.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/GogglesStream.h
    )
    target_include_directories(StabKGoggles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK)
    target_link_libraries(StabKGoggles PUBLIC mediandk android log)
    list(APPEND _stabk_libraries StabKGoggles)
endif()

set(CUSTOM_LIBRARIES ${_stabk_libraries} CACHE INTERNAL "" FORCE)

set(CUSTOM_INCLUDE_DIRECTORIES
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK
    CACHE INTERNAL "" FORCE
)

set(CUSTOM_DEFINITIONS
    QGC_CUSTOM_BUILD
    CUSTOMHEADER="CustomPlugin.h"
    CUSTOMCLASS=CustomPlugin
    CACHE INTERNAL "" FORCE
)

set(CUSTOM_QT_COMPONENTS Core Positioning CACHE INTERNAL "" FORCE)
