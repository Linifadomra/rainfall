if(RAINFALL_DEV_MODE)
    set(RAINFALL_DEV_SOURCES
        src/rainfall/dev/core.cpp
        src/rainfall/dev/validate.cpp
        src/rainfall/dev/stats.cpp
        src/rainfall/dev/gpu_tracker.cpp
        src/rainfall/dev/cpu_tracker.cpp
        src/rainfall/dev/capture.cpp
        src/rainfall/dev/crash.cpp
        src/rainfall/dev/tweaker.cpp
        src/rainfall/dev/snapshot.cpp
        src/rainfall/dev/overlay.cpp
        src/rainfall/dev/console.cpp
        src/rainfall/dev/shader_scan.cpp
    )
    target_sources(rainfall PRIVATE ${RAINFALL_DEV_SOURCES})
    target_compile_definitions(rainfall PUBLIC RAINFALL_DEV_MODE=1)

    if(WIN32)
        target_link_libraries(rainfall PRIVATE dbghelp)
    endif()

    if (RAINFALL_DEV_IMGUI)
        include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/imgui.cmake)
        target_compile_definitions(rainfall PUBLIC RAINFALL_HAS_IMGUI=1)
    endif()
endif()
