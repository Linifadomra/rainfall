# =============================================================================
# Rainfall - CMake Build Configuration
# =============================================================================

cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{VCPKG_COURAGE_REBORN}
       AND EXISTS "$ENV{VCPKG_COURAGE_REBORN}/scripts/buildsystems/vcpkg.cmake")
        set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_COURAGE_REBORN}/scripts/buildsystems/vcpkg.cmake"
            CACHE FILEPATH "vcpkg toolchain (from VCPKG_COURAGE_REBORN env)")
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../pc/vcpkg/scripts/buildsystems/vcpkg.cmake")
        set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../../pc/vcpkg/scripts/buildsystems/vcpkg.cmake"
            CACHE FILEPATH "vcpkg toolchain (CR pc/vcpkg fallback)")
    endif()
endif()

project(rainfall VERSION 0.1.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJCXX)
endif()
set(RAINFALL_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR} CACHE INTERNAL "")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_C_STANDARD 11)
if(APPLE)
    set(CMAKE_OBJCXX_STANDARD 20)
endif()

option(RAINFALL_BUILD_TESTS "Build test suite" OFF)
option(RAINFALL_DEV_MODE "Enable development mode (validation, debug overlay, capture, crash dumps)" OFF)
option(RAINFALL_DEV_IMGUI "Enable development mode ImGUI (REQUIRES DEV_MODE TO TAKE EFFECT)" OFF)
option(RAINFALL_INCLUDE_GX_API "Include GX API implementations (disable if host provides them)" ON)
option(RAINFALL_SHARED "Build rainfall as a shared library (.dll/.so)" OFF)
option(RAINFALL_OBJECT "Build rainfall as an object library (.obj/.o)" OFF)
option(RAINFALL_3DS_BUILD "Build for New Nintendo 3DS (citro3d backend, requires devkitARM toolchain)" OFF)
option(RAINFALL_POST_PROCESSING "Enable post-processing for Rainfall" OFF)
option(RAINFALL_USE_INICPP "Use vendored INI-cpp from Rainfall" OFF)
option(RAINFALL_USE_TRACY "Enable Tracy profiler instrumentation (host must provide Tracy::TracyClient)" OFF)
option(RAINFALL_USE_SDL3_GPU "Enable the SDL3GPU renderer pipeline / subsystem. Requires SDL Shadercross" ON)
option(RAINFALL_HOST_USES_SSYSTEM "Host uses the SSystem library" OFF)
option(RAINFALL_HOST_USES_JSYSTEM "Host uses the JSystem library" OFF)
option(RAINFALL_SWITCH_BUILD "Build for Nintendo Switch (deko3d, no SDL3)" OFF)
option(RAINFALL_INSTALL "Generate install() and export() rules for packaging" OFF)

set(RAINFALL_OS_BUILD_VERSION "20011217" CACHE STRING "Dolphin SDK OS build date (YYYYMMDD)")

if(RAINFALL_3DS_BUILD)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/n3ds.cmake)
else()
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/dependencies.cmake)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/render.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/input.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/dolphin.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/memory.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/module.cmake)

set(RAINFALL_SOURCES
    src/rf_log.cpp
    ${RAINFALL_RENDER_SOURCES}
    ${RAINFALL_INPUT_SOURCES}
    ${RAINFALL_PLATFORM_SOURCES}
    ${RAINFALL_DOLPHIN_SOURCES}
    ${RAINFALL_MEMORY_SOURCES}
    ${RAINFALL_MODULE_SOURCES}
)

if(RAINFALL_SHARED)
    add_library(rainfall SHARED ${RAINFALL_SOURCES})
    target_compile_definitions(rainfall PRIVATE RAINFALL_BUILD_SHARED=1)
    set_target_properties(rainfall PROPERTIES
        C_VISIBILITY_PRESET   hidden
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
    )
elseif(RAINFALL_OBJECT)
    add_library(rainfall OBJECT ${RAINFALL_SOURCES})
else()
    add_library(rainfall STATIC ${RAINFALL_SOURCES})
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 4)
    target_compile_definitions(rainfall PUBLIC TARGET_ARCHITECTURE=0)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
    target_compile_definitions(rainfall PUBLIC TARGET_ARCHITECTURE=1)
else()
    message(FATAL_ERROR
        "Unsupported pointer size: ${CMAKE_SIZEOF_VOID_P}"
    )
endif()

target_include_directories(rainfall PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_include_directories(rainfall PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render/sdl
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render/gl
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render/c3d
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render/deko3d
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input
    ${CMAKE_CURRENT_SOURCE_DIR}/external/stb
    ${CMAKE_CURRENT_SOURCE_DIR}/external/xxhash
)

target_compile_definitions(rainfall PUBLIC PLATFORM_PC=1)
target_compile_definitions(rainfall PUBLIC "OS_BUILD_VERSION=${RAINFALL_OS_BUILD_VERSION}L")

if(RAINFALL_SHARED OR RAINFALL_OBJECT)
    target_compile_definitions(rainfall PRIVATE GXLIB_BUILDING=1)
    target_compile_definitions(rainfall INTERFACE RAINFALL_USE_SHARED=1)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/dev.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/audio.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/movie.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/extras.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/state.cmake)

if(RAINFALL_SWITCH_BUILD)
    target_compile_definitions(rainfall PUBLIC
        HAS_SDL3=0
        HAS_SDL3_GPU=0
        RAINFALL_SWITCH_BUILD=1
    )
elseif(RAINFALL_3DS_BUILD)
    target_compile_definitions(rainfall PUBLIC
        HAS_SDL3=0
        HAS_SDL3_GPU=0
        RAINFALL_3DS_BUILD=1
        HAS_C3D_BACKEND=1
    )
elseif(NOT RAINFALL_USE_SDL3_GPU)
    target_compile_definitions(rainfall PUBLIC
        HAS_SDL3=1
        HAS_SDL3_GPU=0
    )
else()
    target_compile_definitions(rainfall PUBLIC
        HAS_SDL3=1
        HAS_SDL3_GPU=1
    )
endif()

if(RAINFALL_HOST_USES_SSYSTEM)
    target_compile_definitions(rainfall PUBLIC HOST_USES_SSYSTEM=1)
endif()

if(RAINFALL_HOST_USES_JSYSTEM)
    target_compile_definitions(rainfall PUBLIC HOST_USES_JSYSTEM=1)
endif()

if(HAS_OPENGL)
    target_compile_definitions(rainfall PUBLIC HAS_OPENGL_BACKEND=1)
endif()

if(HAS_DEKO3D)
    target_compile_definitions(rainfall PUBLIC HAS_DEKO3D_BACKEND=1)
endif()

if(APPLE AND NOT RAINFALL_SWITCH_BUILD AND NOT RAINFALL_3DS_BUILD)
    target_link_libraries(rainfall PUBLIC
        "-framework Metal"
        "-framework Foundation"
        "-framework QuartzCore"
        "-weak_framework MetalFX"
    )
    set_source_files_properties(src/rainfall/render/sdl/metalfx.mm PROPERTIES
        COMPILE_FLAGS "-fobjc-arc"
    )
endif()

if(RAINFALL_3DS_BUILD)
    enable_language(ASM)
    target_compile_options(rainfall PRIVATE -fno-short-enums)
    target_link_libraries(rainfall PUBLIC rainfall_ctr_sdk)

    set(RAINFALL_C3D_SHADER_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render/c3d/shaders)
    set(RAINFALL_C3D_SHADER_BIN_DIR ${CMAKE_CURRENT_BINARY_DIR}/c3d_shaders)
    file(MAKE_DIRECTORY ${RAINFALL_C3D_SHADER_BIN_DIR})

    foreach(RAINFALL_C3D_SHADER vshader_basic vshader_basic_l0 vshader_basic_l2 vshader_basic_l4 vshader_skinned vshader_efb_blit)
        add_custom_command(
            OUTPUT ${RAINFALL_C3D_SHADER_BIN_DIR}/${RAINFALL_C3D_SHADER}.shbin
            COMMAND ${RAINFALL_PICASSO_EXE}
                -o ${RAINFALL_C3D_SHADER_BIN_DIR}/${RAINFALL_C3D_SHADER}.shbin
                ${RAINFALL_C3D_SHADER_SRC_DIR}/${RAINFALL_C3D_SHADER}.v.pica
            DEPENDS ${RAINFALL_C3D_SHADER_SRC_DIR}/${RAINFALL_C3D_SHADER}.v.pica
            VERBATIM
        )
        add_custom_command(
            OUTPUT ${RAINFALL_C3D_SHADER_BIN_DIR}/${RAINFALL_C3D_SHADER}.shbin.s
            COMMAND sh -c
                "'${RAINFALL_BIN2S_EXE}' -a 4 '${RAINFALL_C3D_SHADER}.shbin' > '${RAINFALL_C3D_SHADER}.shbin.s'"
            DEPENDS ${RAINFALL_C3D_SHADER_BIN_DIR}/${RAINFALL_C3D_SHADER}.shbin
            WORKING_DIRECTORY ${RAINFALL_C3D_SHADER_BIN_DIR}
            VERBATIM
        )
        target_sources(rainfall PRIVATE
            ${RAINFALL_C3D_SHADER_BIN_DIR}/${RAINFALL_C3D_SHADER}.shbin.s)
    endforeach()
endif()

if(HAS_SHADERCROSS)
    target_include_directories(rainfall PRIVATE
        "${SHADERCROSS_PATH}/include"
    )
    if(SHADERCROSS_VENDORED_BUILD)
        target_include_directories(rainfall PRIVATE
            "${SHADERCROSS_PATH}/external/SPIRV-Cross"
        )
    endif()
    if(TARGET SDL3_shadercross::SDL3_shadercross-static)
        target_link_libraries(rainfall PUBLIC SDL3_shadercross::SDL3_shadercross-static)
    elseif(TARGET SDL3_shadercross::SDL3_shadercross)
        target_link_libraries(rainfall PUBLIC SDL3_shadercross::SDL3_shadercross)
    endif()
    if(TARGET spirv-cross-glsl)
        target_link_libraries(rainfall PUBLIC spirv-cross-glsl spirv-cross-core)
    endif()
    target_compile_definitions(rainfall PUBLIC HAS_SHADERCROSS=1)
endif()

if(HAS_DEKO3D)
    if(DEFINED NX_DEKO3D_ROOT)
        target_link_directories(rainfall PRIVATE ${NX_DEKO3D_ROOT}/lib)
        target_include_directories(rainfall SYSTEM PRIVATE ${NX_DEKO3D_ROOT}/include)
    endif()

    target_link_libraries(rainfall PRIVATE deko3d uam-nx)
endif()

if(NOT RAINFALL_SWITCH_BUILD AND NOT RAINFALL_3DS_BUILD)
    target_link_libraries(rainfall PUBLIC SDL3::SDL3)
endif()

if(HAS_OPENGL)
    target_link_libraries(rainfall PRIVATE OpenGL::GL glad)
endif()

if(RAINFALL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()

if(RAINFALL_USE_INICPP)
    target_compile_definitions(rainfall PUBLIC RAINFALL_USE_INICPP=1)
endif()

if(RAINFALL_POST_PROCESSING)
    target_compile_definitions(rainfall PUBLIC RF_POST_PROCESSING=1)
endif()

if(RAINFALL_USE_TRACY)
    if(NOT TARGET Tracy::TracyClient)
        message(FATAL_ERROR "RAINFALL_USE_TRACY=ON but Tracy::TracyClient target is not available. Host must add Tracy before rainfall.")
    endif()
    target_link_libraries(rainfall PUBLIC Tracy::TracyClient)
    target_compile_definitions(rainfall PUBLIC RAINFALL_USE_TRACY=1)
endif()

if(HAS_SHADERCROSS AND RAINFALL_USE_SDL3_GPU)
    function(RAINFALL_COPY_TOOLS TARGET_EXE)

        if(TARGET dxcompiler)
            add_custom_command(TARGET ${TARGET_EXE} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:dxcompiler>" "$<TARGET_FILE_DIR:${TARGET_EXE}>"
            )
        endif()
        if(TARGET dxildll)
            add_custom_command(TARGET ${TARGET_EXE} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:dxildll>" "$<TARGET_FILE_DIR:${TARGET_EXE}>"
            )
        endif()

        if(NOT TARGET dxcompiler AND TARGET DirectXShaderCompiler::dxcompiler)
            add_custom_command(TARGET ${TARGET_EXE} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:DirectXShaderCompiler::dxcompiler>" "$<TARGET_FILE_DIR:${TARGET_EXE}>"
            )
        endif()
        if(NOT TARGET dxildll AND TARGET DirectXShaderCompiler::dxil)
            add_custom_command(TARGET ${TARGET_EXE} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:DirectXShaderCompiler::dxil>" "$<TARGET_FILE_DIR:${TARGET_EXE}>"
            )
        endif()
    endfunction()
endif()

if(NOT TARGET rainfall::rainfall)
    add_library(rainfall::rainfall ALIAS rainfall)
endif()

if(RAINFALL_INSTALL)
    if(RAINFALL_OBJECT)
        message(FATAL_ERROR "RAINFALL_INSTALL is not supported with RAINFALL_OBJECT")
    endif()

    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    set(RAINFALL_EXPORT_TARGETS rainfall)
    if(TARGET glad)
        list(APPEND RAINFALL_EXPORT_TARGETS glad)
    endif()

    install(TARGETS ${RAINFALL_EXPORT_TARGETS}
        EXPORT rainfallTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        FILES_MATCHING
            PATTERN "*.h"
            PATTERN "*.hpp"
    )

    if(TARGET glad)
        install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/external/glad/include/
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
            FILES_MATCHING PATTERN "*.h"
        )
    endif()

    install(EXPORT rainfallTargets
        FILE rainfallTargets.cmake
        NAMESPACE rainfall::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rainfall
    )

    configure_package_config_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/rainfallConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/rainfallConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rainfall
    )

    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/rainfallConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMinorVersion
    )

    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/rainfallConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/rainfallConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rainfall
    )
endif()
