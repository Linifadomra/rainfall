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

if(RAINFALL_USE_SDL3_GPU)
    option(RAINFALL_ENABLE_SHADERCROSS "Enable ShaderCross" ON)
    if(NOT RAINFALL_ENABLE_SHADERCROSS)
        set(HAS_SHADERCROSS FALSE)
    else()
    set(SHADERCROSS_PATH "${CMAKE_CURRENT_SOURCE_DIR}/external/SDL_shadercross")
    if(NOT TARGET SDL3_shadercross::SDL3_shadercross-static AND NOT TARGET SDL3_shadercross::SDL3_shadercross)
        find_package(SDL3_shadercross CONFIG QUIET)
    endif()

    option(RAINFALL_SHADERCROSS_CLI "Also build shadercross CLI" OFF)
    option(RAINFALL_SHADERCROSS_FROM_SOURCE "Build SDL_shadercross from the submodule instead of using the prebuilt release" OFF)
    if(NOT TARGET SDL3_shadercross::SDL3_shadercross-static AND NOT TARGET SDL3_shadercross::SDL3_shadercross AND NOT RAINFALL_SHADERCROSS_FROM_SOURCE)
        include("${CMAKE_CURRENT_LIST_DIR}/fetch_shadercross.cmake")
    endif()

    if(TARGET SDL3_shadercross::SDL3_shadercross-static OR TARGET SDL3_shadercross::SDL3_shadercross)
        set(HAS_SHADERCROSS TRUE)
        set(SHADERCROSS_VENDORED_BUILD FALSE)
        message(STATUS "SDL_shadercross: using pre-built (parent, find_package or release)")
    elseif(EXISTS "${SHADERCROSS_PATH}/CMakeLists.txt")
        message(STATUS "SDL_shadercross: building from submodule")

        if(NOT TARGET SDL3::Headers)
            add_library(SDL3::Headers IMPORTED INTERFACE)
            set_target_properties(SDL3::Headers PROPERTIES
                INTERFACE_INCLUDE_DIRECTORIES "${SDL3_INCLUDE_DIRS}")
        endif()

        option(RAINFALL_SHADERCROSS_CLI "Also build shadercross CLI" OFF)

        set(SDLSHADERCROSS_SHARED OFF CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_STATIC ON CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_SPIRVCROSS_SHARED OFF CACHE BOOL "" FORCE)
        if(RAINFALL_SHADERCROSS_CLI AND NOT CMAKE_CROSSCOMPILING)
            set(SDLSHADERCROSS_CLI ON CACHE BOOL "" FORCE)
        else()
            set(SDLSHADERCROSS_CLI OFF CACHE BOOL "" FORCE)
        endif()
        set(SDLSHADERCROSS_TESTS OFF CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_INSTALL OFF CACHE BOOL "" FORCE)
        if(NOT DEFINED SDLSHADERCROSS_DXC)
            set(SDLSHADERCROSS_DXC ON CACHE BOOL "" FORCE)
        endif()
        set(SDLSHADERCROSS_WERROR OFF CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_VENDORED ON CACHE BOOL "" FORCE)

        include("${CMAKE_CURRENT_LIST_DIR}/fetch_dxc.cmake")
        if(RAINFALL_DXC_ASSET)
            set(SDLSHADERCROSS_DXC_VENDORED OFF CACHE BOOL "" FORCE)
        endif()

        add_subdirectory("${SHADERCROSS_PATH}" "${CMAKE_BINARY_DIR}/SDL_shadercross" EXCLUDE_FROM_ALL)
        set(HAS_SHADERCROSS TRUE)
        set(SHADERCROSS_VENDORED_BUILD TRUE)

        if(APPLE AND TARGET shadercross)
            set(_dxc_rpath "")
            if(TARGET DirectXShaderCompiler::dxcompiler)
                get_target_property(_dxc_loc DirectXShaderCompiler::dxcompiler IMPORTED_LOCATION)
                if(_dxc_loc)
                    get_filename_component(_dxc_rpath "${_dxc_loc}" DIRECTORY)
                endif()
            endif()
            if(NOT _dxc_rpath AND DirectXShaderCompiler_dxcompiler_LIBRARY)
                get_filename_component(_dxc_rpath "${DirectXShaderCompiler_dxcompiler_LIBRARY}" DIRECTORY)
            endif()
            if(_dxc_rpath)
                set_property(TARGET shadercross APPEND PROPERTY BUILD_RPATH "${_dxc_rpath}")
            endif()
        endif()
    else()
        set(HAS_SHADERCROSS FALSE)
        set(SHADERCROSS_VENDORED_BUILD FALSE)
        message(STATUS
            "SDL_shadercross not found. Install via vcpkg, or initialize submodules:\n"
            "  git submodule update --init --recursive"
        )
    endif()
    endif()
endif()

find_package(OpenGL QUIET)
set(HAS_OPENGL FALSE)

if(RAINFALL_SWITCH_BUILD)
    message(STATUS "OpenGL disabled for Switch builds")
elseif(RAINFALL_USE_GLES3 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/glad/src/gles2.c")
    if(NOT TARGET glad)
        add_library(glad STATIC external/glad/src/gles2.c external/glad/src/egl.c)
        target_include_directories(glad PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/external/glad/include>
            $<INSTALL_INTERFACE:include>)
    endif()
    set(HAS_OPENGL TRUE)
elseif(NOT RAINFALL_USE_GLES3 AND OpenGL_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/glad/src/gl.c")
    if(NOT TARGET glad)
        add_library(glad STATIC external/glad/src/gl.c)
        target_include_directories(glad PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/external/glad/include>
            $<INSTALL_INTERFACE:include>)
    endif()
    set(HAS_OPENGL TRUE)
elseif(OpenGL_FOUND)
    message(STATUS "OpenGL found but GLAD not available")
else()
    message(STATUS "OpenGL not found")
endif()
