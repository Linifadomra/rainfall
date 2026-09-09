# =============================================================================
# Rainfall - Input Backend
# =============================================================================

set(RAINFALL_INPUT_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/backend/gyro/gyro_aim.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/backend/input_backend.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/hooks.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/binding.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/input.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/pad.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/local_source.cpp
)

if(NOT RAINFALL_3DS_BUILD)
    list(APPEND RAINFALL_INPUT_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/backend/mouse/input_mouse.cpp)
endif()

set_source_files_properties(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/hooks.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/local_source.cpp
    PROPERTIES COMPILE_DEFINITIONS RAINFALL_PAD_FLOAT_STICKS=1
)

if(RAINFALL_3DS_BUILD)
    list(APPEND RAINFALL_INPUT_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/backend/input_backend_n3ds.cpp)
    set(RAINFALL_PLATFORM_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/window/n3ds_window_events.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/window/window_n3ds.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/platform/platform_n3ds.cpp)
elseif(RAINFALL_SWITCH_BUILD)
    list(APPEND RAINFALL_INPUT_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/backend/input_backend_switch.cpp
    )
    set(RAINFALL_PLATFORM_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/window/window_switch.cpp
    )
else()
    list(APPEND RAINFALL_INPUT_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/backend/touch/touch_overlay.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input/backend/input_backend_sdl.cpp
    )
    set(RAINFALL_PLATFORM_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/window/window_sdl3.cpp
    )
endif()
