if(RAINFALL_SWITCH_BUILD)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/switch.cmake)
    return()
endif()

if(NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG QUIET)
    if(NOT TARGET SDL3::SDL3)
        message(FATAL_ERROR
            "SDL3 not found. Options:\n"
            "  1. Build rainfall as a subdirectory of a project that provides SDL3\n"
            "  2. Install SDL3 via vcpkg (see vcpkg.json)\n"
            "  3. Set SDL3_DIR or CMAKE_PREFIX_PATH to an SDL3 install\n"
            "  4. Set VCPKG_COURAGE_REBORN env var to a vcpkg checkout"
        )
    endif()
endif()

if(RAINFALL_USE_SDL3_GPU)
    set(SHADERCROSS_PATH "${CMAKE_CURRENT_SOURCE_DIR}/external/SDL_shadercross")
    if(NOT TARGET SDL3_shadercross::SDL3_shadercross-static AND NOT TARGET SDL3_shadercross::SDL3_shadercross)
        find_package(SDL3_shadercross CONFIG QUIET)
    endif()

    if(TARGET SDL3_shadercross::SDL3_shadercross-static OR TARGET SDL3_shadercross::SDL3_shadercross)
        set(HAS_SHADERCROSS TRUE)
        set(SHADERCROSS_VENDORED_BUILD FALSE)
        message(STATUS "SDL_shadercross: using pre-built (parent or find_package)")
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

        option(RAINFALL_DXC_FORCE_OPTIMIZED "Build vendored DXC with optimizations in Debug builds" ON)
        set(_rf_saved_c_debug "${CMAKE_C_FLAGS_DEBUG}")
        set(_rf_saved_cxx_debug "${CMAKE_CXX_FLAGS_DEBUG}")
        if(RAINFALL_DXC_FORCE_OPTIMIZED AND NOT MSVC AND NOT RAINFALL_DXC_ASSET)
            set(CMAKE_C_FLAGS_DEBUG "-O2 -g0")
            set(CMAKE_CXX_FLAGS_DEBUG "-O2 -g0")
            set(LLVM_ENABLE_ASSERTIONS OFF CACHE BOOL "" FORCE)
        endif()

        add_subdirectory("${SHADERCROSS_PATH}" "${CMAKE_BINARY_DIR}/SDL_shadercross" EXCLUDE_FROM_ALL)

        set(CMAKE_C_FLAGS_DEBUG "${_rf_saved_c_debug}")
        set(CMAKE_CXX_FLAGS_DEBUG "${_rf_saved_cxx_debug}")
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

find_package(OpenGL QUIET)
set(HAS_OPENGL FALSE)

if(OpenGL_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/glad/src/glad.c")
    if(NOT TARGET glad)
        add_library(glad STATIC external/glad/src/glad.c)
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
