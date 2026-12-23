set(RAINFALL_IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui")

set(_imgui_core_sources
    ${RAINFALL_IMGUI_DIR}/imgui.cpp
    ${RAINFALL_IMGUI_DIR}/imgui_draw.cpp
    ${RAINFALL_IMGUI_DIR}/imgui_tables.cpp
    ${RAINFALL_IMGUI_DIR}/imgui_widgets.cpp
)

if(RAINFALL_STRATUS_RENDERER)
    add_library(rainfall_imgui_core STATIC ${_imgui_core_sources})
    target_include_directories(rainfall_imgui_core PUBLIC ${RAINFALL_IMGUI_DIR})
    target_link_libraries(rainfall PUBLIC $<BUILD_INTERFACE:rainfall_imgui_core>)
else()
    target_sources(rainfall PRIVATE ${_imgui_core_sources})
endif()

target_sources(rainfall PRIVATE
    ${RAINFALL_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${RAINFALL_IMGUI_DIR}/backends/imgui_impl_sdlgpu3.cpp
)

target_include_directories(rainfall PUBLIC
    $<BUILD_INTERFACE:${RAINFALL_IMGUI_DIR}>
    $<BUILD_INTERFACE:${RAINFALL_IMGUI_DIR}/backends>
    $<INSTALL_INTERFACE:include>
)