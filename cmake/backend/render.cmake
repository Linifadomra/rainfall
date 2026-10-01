set(RAINFALL_COMMON_RENDER_SOURCES
    src/rainfall/render/common/shader_config_hash.cpp
    src/rainfall/render/common/shader_gen_glsl.cpp
    src/rainfall/render/common/shader_gen_hlsl.cpp
    src/rainfall/render/common/efb_dest_table.cpp
    src/rainfall/render/common/gx_state.cpp
    src/rainfall/render/common/gx_draw.cpp
    src/rainfall/render/common/gpu_frame.cpp
    src/rainfall/render/common/gpu_threaded_internal.cpp
    src/rainfall/render/common/texture_cache.cpp
    src/rainfall/render/common/pipeline_cache.cpp
    src/rainfall/render/common/shader_cache_envelope.cpp
    src/rainfall/render/common/texture_convert.cpp
    src/rainfall/render/common/dispatch.cpp
    src/rainfall/render/common/render.cpp
    src/rainfall/render/common/post_process.cpp
    src/rainfall/render/common/cache_io.cpp
    src/rainfall/render/common/phase.cpp
    src/rainfall/render/common/widescreen.cpp
    src/rainfall/render/common/texture_pack.cpp
)

if(RAINFALL_INCLUDE_GX_API)
    list(APPEND RAINFALL_COMMON_RENDER_SOURCES
        src/rainfall/render/common/gx_globals.cpp
        src/rainfall/render/common/gx_display_list.cpp
        src/rainfall/render/common/draw_submit.cpp
        src/rainfall/render/common/gx_state_memo.cpp
        src/rainfall/render/common/gf.cpp
        src/rainfall/render/gx_internal/device.cpp
        src/rainfall/render/gx_internal/api/device_pixel.cpp
        src/rainfall/render/gx_internal/api/device_vtxdesc.cpp
        src/rainfall/render/gx_internal/api/device_transform.cpp
        src/rainfall/render/gx_internal/api/device_lighting.cpp
        src/rainfall/render/gx_internal/api/device_tev.cpp
        src/rainfall/render/gx_internal/api/device_texture.cpp
        src/rainfall/render/gx_internal/api/device_immediate.cpp
        src/rainfall/render/gx_internal/api/device_fifo.cpp
        src/rainfall/render/gx_internal/api/device_submit_state.cpp
        src/rainfall/render/gx_internal/draw/device_pixel.cpp
        src/rainfall/render/gx_internal/draw/device_shader.cpp
        src/rainfall/render/gx_internal/draw/device_frag.cpp
        src/rainfall/render/gx_internal/draw/device_transform.cpp
        src/rainfall/render/gx_internal/draw/device_texture.cpp
    )
endif()

set(RAINFALL_SDLGPU_RENDER_SOURCES
    src/rainfall/render/sdl/backend_sdlgpu.cpp
    src/rainfall/render/sdl/gpu_pipeline_sdl.cpp
    src/rainfall/render/sdl/gpu_shader_sdl.cpp
    src/rainfall/render/sdl/renderer_sdl.cpp
    src/rainfall/render/sdl/splash_sdl.cpp
    src/rainfall/render/sdl/post_process_sdl3.cpp
)

if(APPLE)
    list(APPEND RAINFALL_SDLGPU_RENDER_SOURCES src/rainfall/render/sdl/metalfx.mm)
endif()

set(RAINFALL_GL_RENDER_SOURCES
    src/rainfall/render/gl/backend_gl.cpp
    src/rainfall/render/gl/gpu_pipeline_gl.cpp
    src/rainfall/render/gl/gpu_shader_gl.cpp
    src/rainfall/render/gl/renderer_gl.cpp
    src/rainfall/render/gl/post_process_gl.cpp
)

set(RAINFALL_C3D_RENDER_SOURCES
    src/rainfall/render/c3d/backend_c3d.cpp
    src/rainfall/render/c3d/gpu_pipeline_c3d.cpp
    src/rainfall/render/c3d/rf_renderer_c3d.cpp
    src/rainfall/render/c3d/texture_c3d.cpp
    src/rainfall/render/c3d/texture_fmt_c3d.cpp
    src/rainfall/render/c3d/etc1_transcode_c3d.cpp
    src/rainfall/render/c3d/tex_disk_cache_c3d.cpp
    src/rainfall/render/c3d/tev_translate_c3d.cpp
    src/rainfall/render/c3d/efb_c3d.cpp
    src/rainfall/render/c3d/vshader_c3d.cpp
)

set(RAINFALL_DEKO3D_RENDER_SOURCES
    src/rainfall/render/deko3d/backend_deko3d.cpp
    src/rainfall/render/deko3d/deko3d_context.cpp
    src/rainfall/render/deko3d/gpu_pipeline_deko3d.cpp
    src/rainfall/render/deko3d/gpu_shader_deko3d.cpp
    src/rainfall/render/deko3d/renderer_deko3d.cpp
)

if(RAINFALL_3DS_BUILD)
    set(RAINFALL_RENDER_SOURCES
        ${RAINFALL_COMMON_RENDER_SOURCES}
        ${RAINFALL_C3D_RENDER_SOURCES}
    )
elseif(RAINFALL_SWITCH_BUILD)
    set(RAINFALL_RENDER_SOURCES
        ${RAINFALL_COMMON_RENDER_SOURCES}
        ${RAINFALL_DEKO3D_RENDER_SOURCES}
    )
elseif(NOT RAINFALL_USE_SDL3_GPU)
    set(RAINFALL_RENDER_SOURCES
        ${RAINFALL_COMMON_RENDER_SOURCES}
        ${RAINFALL_GL_RENDER_SOURCES}
    )
else()
    set(RAINFALL_RENDER_SOURCES
        ${RAINFALL_COMMON_RENDER_SOURCES}
        ${RAINFALL_SDLGPU_RENDER_SOURCES}
    )
    if(HAS_OPENGL)
        list(APPEND RAINFALL_RENDER_SOURCES ${RAINFALL_GL_RENDER_SOURCES})
    endif()
endif()
