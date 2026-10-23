set(RAINFALL_IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/imgui")

target_sources(rainfall PRIVATE
    ${RAINFALL_IMGUI_DIR}/imgui.cpp
    ${RAINFALL_IMGUI_DIR}/imgui_draw.cpp
    ${RAINFALL_IMGUI_DIR}/imgui_tables.cpp
    ${RAINFALL_IMGUI_DIR}/imgui_widgets.cpp
    ${RAINFALL_IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${RAINFALL_IMGUI_DIR}/backends/imgui_impl_sdlgpu3.cpp
)

if(HAS_OPENGL AND NOT RAINFALL_SWITCH_BUILD AND NOT RAINFALL_VITA_BUILD)
    set(RAINFALL_IMGUI_OPENGL3_PC_SRC ${RAINFALL_IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
    target_sources(rainfall PRIVATE ${RAINFALL_IMGUI_OPENGL3_PC_SRC})

    if(MSVC)
        if(RAINFALL_USE_GLES3)
            set_source_files_properties(${RAINFALL_IMGUI_OPENGL3_PC_SRC} PROPERTIES
                COMPILE_DEFINITIONS "IMGUI_IMPL_OPENGL_LOADER_CUSTOM=1 IMGUI_IMPL_OPENGL_ES3=1"
                COMPILE_OPTIONS "/FIglad/glad.h"
            )
        else()
            set_source_files_properties(${RAINFALL_IMGUI_OPENGL3_PC_SRC} PROPERTIES
                COMPILE_DEFINITIONS "IMGUI_IMPL_OPENGL_LOADER_CUSTOM=1"
                COMPILE_OPTIONS "/FIglad/glad.h"
            )
        endif()
    else()
        if(RAINFALL_USE_GLES3)
            set_source_files_properties(${RAINFALL_IMGUI_OPENGL3_PC_SRC} PROPERTIES
                COMPILE_DEFINITIONS "IMGUI_IMPL_OPENGL_LOADER_CUSTOM=1 IMGUI_IMPL_OPENGL_ES3=1"
                COMPILE_OPTIONS "-include;glad/glad.h"
            )
        else()
            set_source_files_properties(${RAINFALL_IMGUI_OPENGL3_PC_SRC} PROPERTIES
                COMPILE_DEFINITIONS "IMGUI_IMPL_OPENGL_LOADER_CUSTOM=1"
                COMPILE_OPTIONS "-include;glad/glad.h"
            )
        endif()
    endif()
endif()
target_include_directories(rainfall PUBLIC
    $<BUILD_INTERFACE:${RAINFALL_IMGUI_DIR}>
    $<BUILD_INTERFACE:${RAINFALL_IMGUI_DIR}/backends>
    $<INSTALL_INTERFACE:include>
)