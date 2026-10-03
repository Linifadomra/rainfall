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
    include(FetchContent)
    set(HAS_SHADERCROSS FALSE)
    set(SHADERCROSS_VENDORED_BUILD FALSE)

    option(RAINFALL_SHADERCROSS_FROM_SOURCE "Build SDL_shadercross from source instead of using the prebuilt" OFF)
    set(RAINFALL_SHADERCROSS_PREBUILT_TAG "shadercross-v1.0.0" CACHE STRING "Release tag of the prebuilt shadercross archives")
    set(RAINFALL_SHADERCROSS_PREBUILT_DIR "" CACHE PATH "Extracted prebuilt prefix to use instead of downloading")
    set(RAINFALL_SHADERCROSS_GIT_TAG "main" CACHE STRING "Git tag/branch for SDL_shadercross when building from source")

    # 1. Provided by parent project / vcpkg / system
    if(NOT TARGET SDL3_shadercross::SDL3_shadercross-static AND NOT TARGET SDL3_shadercross::SDL3_shadercross)
        find_package(SDL3_shadercross CONFIG QUIET)
    endif()

    # 2. Prebuilt release archive
    if(NOT TARGET SDL3_shadercross::SDL3_shadercross-static AND
       NOT TARGET SDL3_shadercross::SDL3_shadercross AND
       NOT RAINFALL_SHADERCROSS_FROM_SOURCE)

        string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _arch)
        set(_sc_asset "")
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND _arch MATCHES "^(x86_64|amd64)$")
            set(_sc_asset "linux-x64")
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND _arch MATCHES "^(x86|i[3-6]86)$")
            set(_sc_asset "linux-x86")
        elseif(APPLE AND NOT IOS AND _arch MATCHES "^(arm64|aarch64)$"
               AND "${CMAKE_OSX_ARCHITECTURES}" MATCHES "^(|arm64)$")
            set(_sc_asset "macos-arm64")
        elseif(WIN32 AND MINGW AND _arch MATCHES "^(amd64|x86_64)$")
            set(_sc_asset "windows-x64")
        elseif(WIN32 AND MINGW AND _arch MATCHES "^(x86|i[3-6]86)$")
            set(_sc_asset "windows-x86")
        endif()

        set(_sc_dir "")
        if(RAINFALL_SHADERCROSS_PREBUILT_DIR)
            set(_sc_dir "${RAINFALL_SHADERCROSS_PREBUILT_DIR}")
        elseif(_sc_asset)
            set(_sc_root "${CMAKE_BINARY_DIR}/_deps/shadercross-prebuilt")
            set(_sc_dir  "${_sc_root}/${RAINFALL_SHADERCROSS_PREBUILT_TAG}-${_sc_asset}")

            if(NOT EXISTS "${_sc_dir}/.extracted")
                # TODO: Don't use GH once Rainfall is public
                set(_sc_asset_name "SDL3_shadercross-${_sc_asset}.tar.gz")
                set(_sc_archive "${_sc_root}/${_sc_asset_name}")
                message(STATUS "SDL_shadercross: downloading ${_sc_asset_name} from ${RAINFALL_SHADERCROSS_PREBUILT_TAG}")
                file(MAKE_DIRECTORY "${_sc_root}")
                execute_process(
                    COMMAND gh release download "${RAINFALL_SHADERCROSS_PREBUILT_TAG}"
                            --repo "Linifadomra/rainfall"
                            --pattern "${_sc_asset_name}"
                            --dir "${_sc_root}"
                            --clobber
                    RESULT_VARIABLE _sc_code
                    OUTPUT_QUIET
                    ERROR_VARIABLE _sc_error
                )
                if(_sc_code EQUAL 0 AND EXISTS "${_sc_archive}")
                    file(MAKE_DIRECTORY "${_sc_dir}")
                    file(ARCHIVE_EXTRACT INPUT "${_sc_archive}" DESTINATION "${_sc_dir}")
                    file(WRITE "${_sc_dir}/.extracted" "")
                else()
                    message(WARNING "SDL_shadercross: prebuilt download failed (${_sc_error}); falling back to source build")
                    file(REMOVE "${_sc_archive}")
                    set(_sc_dir "")
                endif()
            endif()
        endif()

        if(_sc_dir AND EXISTS "${_sc_dir}/lib/cmake/SDL3_shadercross")
            # Prefix (not PATHS) so the config's spirv_cross_* dependencies resolve too
            list(PREPEND CMAKE_PREFIX_PATH "${_sc_dir}")
            find_package(SDL3_shadercross CONFIG QUIET)
            if(TARGET SDL3_shadercross::SDL3_shadercross-static OR TARGET SDL3_shadercross::SDL3_shadercross)
                message(STATUS "SDL_shadercross: using prebuilt (${_sc_dir})")
            endif()
        endif()
    endif()

    if(TARGET SDL3_shadercross::SDL3_shadercross-static OR TARGET SDL3_shadercross::SDL3_shadercross)
        set(HAS_SHADERCROSS TRUE)

    # 3. Fallback: build from source using FetchContent
    else()
        message(STATUS "SDL_shadercross: building from source (${RAINFALL_SHADERCROSS_GIT_TAG})")

        # Fetch DirectXShaderCompiler binaries if supported
        set(_enable_dxc ON)
        if(APPLE)
            set(_enable_dxc OFF)
        elseif(NOT APPLE)
            include("${CMAKE_CURRENT_LIST_DIR}/fetch_dxc.cmake")
            if(NOT DirectXShaderCompiler_ROOT)
                set(_enable_dxc OFF)
            endif()
        endif()

        # Fetch SDL_shadercross (it will fetch SPIRV-Cross as a nested dependency)
        FetchContent_Declare(
            sdl_shadercross
            GIT_REPOSITORY https://github.com/libsdl-org/SDL_shadercross.git
            GIT_TAG ${RAINFALL_SHADERCROSS_GIT_TAG}
            GIT_SHALLOW TRUE
            GIT_SUBMODULES external/SPIRV-Cross
            GIT_SUBMODULES_RECURSE FALSE
        )

        # Configure SPIRV-Cross (will be fetched by SDL_shadercross)
        set(SPIRV_CROSS_SHARED OFF CACHE BOOL "" FORCE)
        set(SPIRV_CROSS_CLI OFF CACHE BOOL "" FORCE)
        set(SPIRV_CROSS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)

        # Configure SDL_shadercross
        set(SDLSHADERCROSS_SHARED OFF CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_STATIC ON CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_SPIRVCROSS_SHARED OFF CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_CLI OFF CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_INSTALL OFF CACHE BOOL "" FORCE)
        set(SDLSHADERCROSS_DXC ${_enable_dxc} CACHE BOOL "" FORCE)

        FetchContent_MakeAvailable(sdl_shadercross)

        if(TARGET SDL3_shadercross::SDL3_shadercross-static OR TARGET SDL3_shadercross::SDL3_shadercross)
            set(HAS_SHADERCROSS TRUE)
            set(SHADERCROSS_VENDORED_BUILD TRUE)
            message(STATUS "SDL_shadercross: built from source successfully")
        else()
            message(FATAL_ERROR "SDL_shadercross: source build failed")
        endif()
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
