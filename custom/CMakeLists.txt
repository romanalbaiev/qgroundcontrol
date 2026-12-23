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
)
qgc_set_qt_resource_alias(${STABK_QML})

qt_add_qml_module(StabKControlsModule
    URI StabK.Controls
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES ${STABK_QML}
    NO_PLUGIN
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
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/NavOverlay.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/NavOverlay.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/PowerLink.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/PowerLink.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/GcsOptions.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/GcsOptions.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FlightHealth.cc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/StabK/FlightHealth.h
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

set(CUSTOM_LIBRARIES StabKControlsModule CACHE INTERNAL "" FORCE)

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
