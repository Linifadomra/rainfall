# =============================================================================
# Rainfall - CMake Build Configuration
# =============================================================================

cmake_minimum_required(VERSION 3.20)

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

option(RAINFALL_BUILD_PLUVIOMETER "Build the comparison suite" OFF)
option(RAINFALL_DEV_MODE "Enable development mode (validation, debug overlay, capture, crash dumps)" OFF)
option(RAINFALL_DEV_IMGUI "Enable development mode ImGUI (REQUIRES DEV_MODE TO TAKE EFFECT)" OFF)
option(RAINFALL_INCLUDE_GX_API "Include GX API implementations (disable if host provides them)" ON)
option(RAINFALL_SHARED "Build rainfall as a shared library (.dll/.so)" OFF)
option(RAINFALL_OBJECT "Build rainfall as an object library (.obj/.o)" OFF)
option(RAINFALL_POST_PROCESSING "Enable post-processing for Rainfall" OFF)
option(RAINFALL_USE_INICPP "Use vendored INI-cpp from Rainfall" OFF)
option(RAINFALL_USE_TRACY "Enable Tracy profiler instrumentation (host must provide Tracy::TracyClient)" OFF)
option(RAINFALL_FETCH_SDL3 "Download SDL3 when it is not found" ON)
option(RAINFALL_USE_SDL3_GPU "Enable the SDL3GPU renderer pipeline / subsystem. Requires SDL Shadercross" ON)
option(RAINFALL_USE_GLES3 "Utilize OpenGL ES 3.2 instead of OpenGL 3.3 Core" OFF)
option(RAINFALL_HOST_USES_SSYSTEM "Host uses the SSystem library" OFF)
option(RAINFALL_HOST_USES_JSYSTEM "Host uses the JSystem library" OFF)
option(RAINFALL_SWITCH_BUILD "Build for Nintendo Switch (deko3d, no SDL3)" OFF)
option(RAINFALL_INSTALL "Generate install() and export() rules for packaging" OFF)

set(RAINFALL_OS_BUILD_VERSION "20011217" CACHE STRING "Dolphin SDK OS build date (YYYYMMDD)")

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/dependencies.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/render.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/input.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/dolphin.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/revolution.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/memory.cmake)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/backend/module.cmake)

set(RAINFALL_SOURCES
    src/rf_log.cpp
    ${RAINFALL_RENDER_SOURCES}
    ${RAINFALL_INPUT_SOURCES}
    ${RAINFALL_PLATFORM_SOURCES}
    ${RAINFALL_DOLPHIN_SOURCES}
    ${RAINFALL_REVOLUTION_SOURCES}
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
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/revolution>
    $<INSTALL_INTERFACE:include>
)
target_include_directories(rainfall PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render/sdl
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render/gl
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render/deko3d
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/input
    ${CMAKE_CURRENT_SOURCE_DIR}/external/bcdec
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

include(CheckIPOSupported)
check_ipo_supported(RESULT RAINFALL_USE_IPO)
if(ANDROID AND ANDROID_PLATFORM_LEVEL LESS 29)
    set(RAINFALL_USE_IPO OFF)
endif()

set(RAINFALL_IPO_LINK_OPTIONS "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    find_program(RAINFALL_LLD ld.lld REQUIRED)
    set(RAINFALL_IPO_LINK_OPTIONS -fuse-ld=lld)
endif()

foreach(target rainfall)
    if(NOT MSVC)
        target_compile_options(${target} PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O3>)
    endif()
    if(RAINFALL_USE_IPO)
        set_target_properties(${target} PROPERTIES
            INTERPROCEDURAL_OPTIMIZATION_RELEASE ON
            INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON
            INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL ON
        )
        target_link_options(${target} INTERFACE ${RAINFALL_IPO_LINK_OPTIONS})
    endif()
endforeach()

if(RAINFALL_SWITCH_BUILD)
    target_compile_definitions(rainfall PUBLIC
        HAS_SDL3=0
        HAS_SDL3_GPU=0
        RAINFALL_SWITCH_BUILD=1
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

if(RAINFALL_USE_GLES3)
    target_compile_definitions(rainfall PUBLIC
        RAINFALL_USE_GLES3=1
    )
else()
    target_compile_definitions(rainfall PUBLIC
        RAINFALL_USE_GLES3=0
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

if(APPLE AND NOT RAINFALL_SWITCH_BUILD)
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

if(NOT RAINFALL_SWITCH_BUILD)
    target_link_libraries(rainfall PUBLIC SDL3::SDL3)
endif()

if(HAS_OPENGL AND RAINFALL_USE_GLES3)
    target_link_libraries(rainfall PRIVATE glad)
elseif(HAS_OPENGL)
    target_link_libraries(rainfall PRIVATE OpenGL::GL glad)
endif()

if(RAINFALL_BUILD_PLUVIOMETER)
    enable_testing()
    add_subdirectory(pluviometer pluviometer-obj)
endif()

if(RAINFALL_USE_INICPP)
    target_compile_definitions(rainfall PUBLIC RAINFALL_USE_INICPP=1)
    target_sources(rainfall PRIVATE src/rainfall/config/ini_io.cpp)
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

        if(NOT TARGET dxcompiler AND NOT TARGET DirectXShaderCompiler::dxcompiler AND TARGET SDL3_shadercross::vendored::dxcompiler)
            add_custom_command(TARGET ${TARGET_EXE} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:SDL3_shadercross::vendored::dxcompiler>" "$<TARGET_FILE_DIR:${TARGET_EXE}>"
            )
        endif()
        if(NOT TARGET dxildll AND NOT TARGET DirectXShaderCompiler::dxil AND TARGET SDL3_shadercross::vendored::dxildll)
            add_custom_command(TARGET ${TARGET_EXE} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:SDL3_shadercross::vendored::dxildll>" "$<TARGET_FILE_DIR:${TARGET_EXE}>"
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
