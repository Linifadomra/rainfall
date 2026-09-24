# =============================================================================
# Rainfall - Window / Platform
# =============================================================================

if(RAINFALL_SWITCH_BUILD)
    list(APPEND RAINFALL_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/window/window_switch.cpp
    )
else()
    list(APPEND RAINFALL_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/window/sdl.cpp
    )
endif()
