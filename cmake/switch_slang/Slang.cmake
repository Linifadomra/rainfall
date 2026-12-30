include_guard(GLOBAL)

set(_stratus_cmake "${CMAKE_CURRENT_LIST_DIR}/../../external/stratus/cmake")
include("${_stratus_cmake}/Slang.cmake")
include("${_stratus_cmake}/SlangSource.cmake")

set(RAINFALL_SLANG_SWITCH_LIBRARIES
    lib/libslang-compiler.a
    lib/libcompiler-core.a
    lib/libcore.a
    lib/libminiz.a
    lib/liblz4.a
    lib/libcmark-gfm.a)

function(rainfall_build_slang_switch out)
    set(cache "${CPM_SOURCE_CACHE}")
    if(NOT cache)
        set(cache "${CMAKE_BINARY_DIR}")
    endif()
    set(root "${cache}/slang-source/${STRATUS_SLANG_VERSION}-switch")
    set(package "${root}/package")
    set(${out} "${package}" PARENT_SCOPE)

    file(MAKE_DIRECTORY "${root}")
    file(LOCK "${root}" DIRECTORY GUARD FUNCTION)
    if(EXISTS "${package}/complete")
        return()
    endif()

    find_package(Git REQUIRED)
    set(source "${root}/source")
    set(built "${source}/build-switch")
    message(STATUS "Rainfall: building Slang ${STRATUS_SLANG_VERSION} for Switch. "
                   "This runs once and takes several minutes. Logs are in ${root}")
    file(REMOVE_RECURSE "${source}" "${package}")

    _stratus_slang_step("${root}/clone.log" "${root}"
        "${GIT_EXECUTABLE}" clone --depth 1 --branch "v${STRATUS_SLANG_VERSION}"
        --recurse-submodules --shallow-submodules https://github.com/shader-slang/slang source)
    _stratus_slang_step("${root}/generators-configure.log" "${source}"
        "${CMAKE_COMMAND}" --preset generators -DSLANG_ENABLE_DXIL=OFF)
    _stratus_slang_step("${root}/generators-build.log" "${source}"
        "${CMAKE_COMMAND}" --build --preset generators --parallel ${STRATUS_SLANG_BUILD_JOBS})
    _stratus_slang_step("${root}/generators-install.log" "${source}"
        "${CMAKE_COMMAND}" --install build --config Release --prefix "${source}/generators-out"
        --component generators)
    _stratus_slang_step("${root}/patch.log" "${source}"
        "${GIT_EXECUTABLE}" apply "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/slang.patch")
    file(COPY "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/overlay/" DESTINATION "${source}")
    _stratus_slang_step("${root}/configure.log" "${source}"
        "${CMAKE_COMMAND}" -S . -B "${built}" -G Ninja
        "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
        -DCMAKE_BUILD_TYPE=Release
        "-DSLANG_GENERATORS_PATH=${source}/generators-out/bin"
        -DSLANG_LIB_TYPE=STATIC
        -DSLANG_ENABLE_DXIL=OFF -DSLANG_ENABLE_SLANGC=OFF -DSLANG_ENABLE_SLANGI=OFF
        -DSLANG_ENABLE_SLANGRT=OFF -DSLANG_ENABLE_SLANG_GLSLANG=OFF
        -DSLANG_ENABLE_SPLIT_DEBUG_INFO=OFF -DSLANG_ENABLE_GFX=OFF -DSLANG_ENABLE_SLANG_RHI=OFF
        -DSLANG_ENABLE_TESTS=OFF -DSLANG_ENABLE_SLANGD=OFF -DSLANG_ENABLE_REPLAYER=OFF
        -DSLANG_SLANG_LLVM_FLAVOR=DISABLE -DSLANG_ENABLE_EXAMPLES=OFF -DSLANG_ENABLE_XLIB=OFF)
    _stratus_slang_step("${root}/build.log" "${source}"
        "${CMAKE_COMMAND}" --build "${built}" --parallel ${STRATUS_SLANG_BUILD_JOBS} --target slang)

    file(GLOB headers "${source}/include/*.h")
    file(GLOB_RECURSE version_header "${built}/*slang-tag-version.h")
    file(COPY ${headers} ${version_header} DESTINATION "${package}/include")
    file(COPY "${source}/LICENSE" DESTINATION "${package}")
    file(COPY
        "${built}/Release/lib/libslang-compiler.a"
        "${built}/Release/lib/libcompiler-core.a"
        "${built}/Release/lib/libcore.a"
        "${built}/external/miniz/libminiz.a"
        "${built}/external/lz4/build/cmake/liblz4.a"
        "${built}/external/cmark/src/libcmark-gfm.a"
        DESTINATION "${package}/lib")
    file(TOUCH "${package}/complete")
    file(REMOVE_RECURSE "${source}")
endfunction()

function(rainfall_add_slang_switch target)
    set(slang_dir "${STRATUS_SLANG_DIR}")
    if(NOT slang_dir)
        rainfall_build_slang_switch(slang_dir)
    endif()
    set(libraries "")
    foreach(library ${RAINFALL_SLANG_SWITCH_LIBRARIES})
        list(APPEND libraries "${slang_dir}/${library}")
    endforeach()
    add_library(${target} INTERFACE IMPORTED GLOBAL)
    set_target_properties(${target} PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${slang_dir}/include"
        INTERFACE_COMPILE_DEFINITIONS SLANG_STATIC
        INTERFACE_LINK_LIBRARIES "-Wl,--start-group;${libraries};-Wl,--end-group")
endfunction()
