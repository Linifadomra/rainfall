if(RAINFALL_SWITCH_BUILD OR APPLE)
    return()
endif()

set(_stratus_dir "${CMAKE_CURRENT_SOURCE_DIR}/external/stratus")
if(NOT EXISTS "${_stratus_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Stratus not found. Run: git submodule update --init --recursive")
endif()

set(STRATUS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(STRATUS_IMGUI OFF CACHE BOOL "" FORCE)
add_subdirectory("${_stratus_dir}" "${CMAKE_BINARY_DIR}/stratus" EXCLUDE_FROM_ALL)

target_link_libraries(rainfall PRIVATE $<BUILD_INTERFACE:stratus::stratus>)
target_compile_definitions(rainfall PUBLIC HAS_STRATUS=1)
