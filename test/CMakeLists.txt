add_executable(rainfall_host_contract_test host_contract_test.cpp)
target_link_libraries(rainfall_host_contract_test PRIVATE rainfall)
if(NOT RAINFALL_INCLUDE_GX_API)
    target_compile_definitions(rainfall_host_contract_test
        PRIVATE RAINFALL_TEST_HOST_PROVIDES_GX=1)
endif()

add_test(NAME rainfall.host-contract COMMAND rainfall_host_contract_test)
set_tests_properties(rainfall.host-contract PROPERTIES TIMEOUT 30)

add_executable(rainfall_n3ds_audio_core_test
    n3ds_audio_core_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/rainfall/audio/n3ds/audio_core.cpp
)
target_include_directories(rainfall_n3ds_audio_core_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
)
add_test(NAME rainfall.n3ds-audio-core COMMAND rainfall_n3ds_audio_core_test)
set_tests_properties(rainfall.n3ds-audio-core PROPERTIES TIMEOUT 30)

add_executable(rainfall_c3d_texture_lossless_test
    c3d_texture_lossless_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/rainfall/render/c3d/etc1_transcode_c3d.cpp
)
target_include_directories(rainfall_c3d_texture_lossless_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/rainfall/render/c3d
)
add_test(NAME rainfall.c3d-texture-lossless COMMAND rainfall_c3d_texture_lossless_test)
set_tests_properties(rainfall.c3d-texture-lossless PROPERTIES TIMEOUT 30)

add_executable(rainfall_gpu_frame_failure_test
    gpu_frame_failure_test.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/rainfall/render/common/gpu_frame.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/rf_log.cpp
)
target_compile_definitions(rainfall_gpu_frame_failure_test PRIVATE
    RF_GPU_FRAME_TEST_ALLOCATOR=1
)
target_include_directories(rainfall_gpu_frame_failure_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
)
add_test(NAME rainfall.gpu-frame-failure COMMAND rainfall_gpu_frame_failure_test)
set_tests_properties(rainfall.gpu-frame-failure PROPERTIES TIMEOUT 30)

if(NOT CMAKE_CROSSCOMPILING)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    foreach(name IN ITEMS n3ds_dma_handoff n3ds_dma_pacing c3d_vertex_layout)
        add_test(NAME rainfall.${name}
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_${name}.py)
        set_tests_properties(rainfall.${name} PROPERTIES TIMEOUT 30)
    endforeach()
endif()
