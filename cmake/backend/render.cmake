set(RAINFALL_COMMON_RENDER_SOURCES
    src/rainfall/render/common/shader_config_hash.cpp
    src/rainfall/render/common/shader_gen_common.cpp
    src/rainfall/render/common/shader_gen_dialect.cpp
    src/rainfall/render/common/shader_gen_hlsl.cpp
    src/rainfall/render/common/efb_dest_table.cpp
    src/rainfall/render/common/efb_poke_z.cpp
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
        src/rainfall/render/common/wide_prim.cpp
        src/rainfall/render/common/draw_submit.cpp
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
        src/rainfall/render/gx_internal/draw/device_pixel.cpp
        src/rainfall/render/gx_internal/draw/device_shader.cpp
        src/rainfall/render/gx_internal/draw/device_frag.cpp
        src/rainfall/render/gx_internal/draw/device_transform.cpp
        src/rainfall/render/gx_internal/draw/device_texture.cpp
    )
endif()

set(RAINFALL_STRATUS_RENDER_SOURCES
    src/rainfall/render/stratus/backend_stratus.cpp
    src/rainfall/render/stratus/pipelines_stratus.cpp
    src/rainfall/render/stratus/post_process_stratus.cpp
    src/rainfall/render/stratus/resources_stratus.cpp
)

if(RAINFALL_DEV_MODE)
    list(APPEND RAINFALL_STRATUS_RENDER_SOURCES src/rainfall/render/stratus/frame_archive.cpp)
endif()

set(RAINFALL_DEKO3D_RENDER_SOURCES
    src/rainfall/render/stratus/deko3d/deko_commands.cpp
    src/rainfall/render/stratus/deko3d/deko_device.cpp
    src/rainfall/render/stratus/deko3d/deko_memory.cpp
    src/rainfall/render/stratus/deko3d/deko_shader.cpp
)

if(RAINFALL_SWITCH_BUILD)
    set(RAINFALL_RENDER_SOURCES
        ${RAINFALL_COMMON_RENDER_SOURCES}
        ${RAINFALL_STRATUS_RENDER_SOURCES}
        ${RAINFALL_DEKO3D_RENDER_SOURCES}
    )
else()
    set(RAINFALL_RENDER_SOURCES
        ${RAINFALL_COMMON_RENDER_SOURCES}
        ${RAINFALL_STRATUS_RENDER_SOURCES}
    )
endif()
