target_sources(rainfall PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/extras/bloom_blur/bloom_blur.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/extras/bloom_blur/bloom_blur_sdl3.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/extras/bloom_blur/bloom_blur_gl.cpp
)

target_compile_definitions(rainfall PUBLIC RF_EXTRAS_BLOOM_BLUR=1)
