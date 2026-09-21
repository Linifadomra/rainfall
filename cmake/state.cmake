
option(RAINFALL_INCLUDE_STATE "Include state snapshot / rewind engine" OFF)

if(RAINFALL_INCLUDE_STATE)
    set(RAINFALL_STATE_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/state/rf_gma.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/state/rf_snapshot.cpp
    )

    target_sources(rainfall PRIVATE ${RAINFALL_STATE_SOURCES})
    target_compile_definitions(rainfall PUBLIC RAINFALL_HAS_STATE=1)

    if(NOT CMAKE_GENERATOR STREQUAL "Xcode")
        if(MSVC)
            set_source_files_properties(${RAINFALL_STATE_SOURCES} PROPERTIES
                COMPILE_OPTIONS "$<$<NOT:$<CONFIG:Debug>>:/O2>")
        else()
            set_source_files_properties(${RAINFALL_STATE_SOURCES} PROPERTIES
                COMPILE_OPTIONS "$<$<NOT:$<CONFIG:Debug>>:-O2>")
        endif()
    endif()
endif()
