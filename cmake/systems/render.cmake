set(RAINFALL_RENDERER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/render" CACHE INTERNAL "")

set(RAINFALL_COMMON_RENDER_SOURCES
    ${RAINFALL_RENDERER_DIR}/common/shader_config_hash.cpp
    ${RAINFALL_RENDERER_DIR}/common/shader_gen_glsl.cpp
    ${RAINFALL_RENDERER_DIR}/common/shader_gen_hlsl.cpp
    ${RAINFALL_RENDERER_DIR}/common/efb_dest_table.cpp
    ${RAINFALL_RENDERER_DIR}/common/gx_state.cpp
    ${RAINFALL_RENDERER_DIR}/common/gx_draw.cpp
    ${RAINFALL_RENDERER_DIR}/common/gpu_frame.cpp
    ${RAINFALL_RENDERER_DIR}/common/gpu_threaded_internal.cpp
    ${RAINFALL_RENDERER_DIR}/common/texture_cache.cpp
    ${RAINFALL_RENDERER_DIR}/common/pipeline_cache.cpp
    ${RAINFALL_RENDERER_DIR}/common/shader_cache_envelope.cpp
    ${RAINFALL_RENDERER_DIR}/common/texture_convert.cpp
    ${RAINFALL_RENDERER_DIR}/common/dispatch.cpp
    ${RAINFALL_RENDERER_DIR}/common/render.cpp
    ${RAINFALL_RENDERER_DIR}/common/post_process.cpp
    ${RAINFALL_RENDERER_DIR}/common/cache_io.cpp
    ${RAINFALL_RENDERER_DIR}/common/phase.cpp
    ${RAINFALL_RENDERER_DIR}/common/widescreen.cpp
    ${RAINFALL_RENDERER_DIR}/common/texture_pack.cpp
)

list(APPEND RAINFALL_COMMON_RENDER_SOURCES
    ${RAINFALL_RENDERER_DIR}/common/gx_globals.cpp
    ${RAINFALL_RENDERER_DIR}/common/gx_display_list.cpp
    ${RAINFALL_RENDERER_DIR}/common/draw_submit.cpp
    ${RAINFALL_RENDERER_DIR}/common/gf.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/device.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/api/device_pixel.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/api/device_vtxdesc.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/api/device_transform.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/api/device_lighting.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/api/device_tev.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/api/device_texture.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/api/device_immediate.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/api/device_fifo.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/draw/device_pixel.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/draw/device_shader.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/draw/device_frag.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/draw/device_transform.cpp
    ${RAINFALL_RENDERER_DIR}/gx_internal/draw/device_texture.cpp
)

set(RAINFALL_SDLGPU_RENDER_SOURCES
    ${RAINFALL_RENDERER_DIR}/sdl/backend_sdlgpu.cpp
    ${RAINFALL_RENDERER_DIR}/sdl/gpu_pipeline_sdl.cpp
    ${RAINFALL_RENDERER_DIR}/sdl/gpu_shader_sdl.cpp
    ${RAINFALL_RENDERER_DIR}/sdl/renderer_sdl.cpp
    ${RAINFALL_RENDERER_DIR}/sdl/splash_sdl.cpp
    ${RAINFALL_RENDERER_DIR}/sdl/post_process_sdl3.cpp
)

if(APPLE)
    list(APPEND RAINFALL_SDLGPU_RENDER_SOURCES ${RAINFALL_RENDERER_DIR}/sdl/metalfx.mm)
endif()

set(RAINFALL_GL_RENDER_SOURCES
    ${RAINFALL_RENDERER_DIR}/gl/backend_gl.cpp
    ${RAINFALL_RENDERER_DIR}/gl/gpu_pipeline_gl.cpp
    ${RAINFALL_RENDERER_DIR}/gl/gpu_shader_gl.cpp
    ${RAINFALL_RENDERER_DIR}/gl/renderer_gl.cpp
    ${RAINFALL_RENDERER_DIR}/gl/post_process_gl.cpp
)

set(RAINFALL_DEKO3D_RENDER_SOURCES
    ${RAINFALL_RENDERER_DIR}/deko3d/backend_deko3d.cpp
    ${RAINFALL_RENDERER_DIR}/deko3d/deko3d_context.cpp
    ${RAINFALL_RENDERER_DIR}/deko3d/gpu_pipeline_deko3d.cpp
    ${RAINFALL_RENDERER_DIR}/deko3d/gpu_shader_deko3d.cpp
    ${RAINFALL_RENDERER_DIR}/deko3d/renderer_deko3d.cpp
)

list(APPEND RAINFALL_SOURCES ${RAINFALL_COMMON_RENDER_SOURCES})

if(RAINFALL_SWITCH_BUILD)
    list(APPEND RAINFALL_SOURCES ${RAINFALL_DEKO3D_RENDER_SOURCES})
elseif(NOT RAINFALL_USE_SDL3_GPU)
    list(APPEND RAINFALL_SOURCES ${RAINFALL_GL_RENDER_SOURCES})
else()
    list(APPEND RAINFALL_SOURCES ${RAINFALL_SDLGPU_RENDER_SOURCES})
    if(HAS_OPENGL)
        list(APPEND RAINFALL_SOURCES ${RAINFALL_GL_RENDER_SOURCES})
    endif()
endif()
