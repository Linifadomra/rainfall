if(RAINFALL_SWITCH_BUILD)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/switch.cmake)
    return()
endif()

if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG QUIET)
    if(NOT TARGET SDL3::SDL3)
        if(NOT RAINFALL_FETCH_SDL3)
            message(FATAL_ERROR
                "SDL3 not found, and RAINFALL_FETCH_SDL3 is OFF. Options:\n"
                "  1. Build rainfall as a subdirectory of a project that provides SDL3\n"
                "  2. Install SDL3 via vcpkg (see vcpkg.json)\n"
                "  3. Set SDL3_DIR or CMAKE_PREFIX_PATH to an SDL3 install\n"
                "  4. Set RAINFALL_FETCH_SDL3=ON to let rainfall download it"
            )
        endif()
        message(STATUS "SDL3 not found, fetching it")
        include(FetchContent)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(SDL3
            GIT_REPOSITORY https://github.com/libsdl-org/SDL
            GIT_TAG        release-3.4.16
            GIT_SHALLOW    TRUE)
        FetchContent_MakeAvailable(SDL3)
    endif()
endif()
