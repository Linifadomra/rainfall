set(RAINFALL_RENDERDOC_VERSION "1.46" CACHE STRING "RenderDoc version to bundle")

if(RAINFALL_DEV_MODE AND NOT RAINFALL_SWITCH_BUILD AND NOT APPLE AND (WIN32 OR UNIX))
    include(FetchContent)
    if(WIN32)
        set(_rd_url  "https://renderdoc.org/stable/${RAINFALL_RENDERDOC_VERSION}/RenderDoc_${RAINFALL_RENDERDOC_VERSION}_64.zip")
        set(_rd_hash "9ca4d09ecaba2cc791168660d6fc2a7e3d70fe67146e87ec05c5f8dea70772f7")
    else()
        set(_rd_url  "https://renderdoc.org/stable/${RAINFALL_RENDERDOC_VERSION}/renderdoc_${RAINFALL_RENDERDOC_VERSION}.tar.gz")
        set(_rd_hash "6fedf15eab1288d9a81889ba8a4452dca53f5c10de8162be32a0f8972f62dc09")
    endif()
    FetchContent_Declare(renderdoc
            URL ${_rd_url}
            URL_HASH SHA256=${_rd_hash}
            SOURCE_DIR ${CMAKE_BINARY_DIR}/renderdoc)
    FetchContent_MakeAvailable(renderdoc)
    set(RAINFALL_RENDERDOC_DIR "${CMAKE_BINARY_DIR}/renderdoc" CACHE INTERNAL "")
endif()

function(RAINFALL_COPY_RENDERDOC TARGET_EXE)
    if(RAINFALL_RENDERDOC_DIR)
        add_custom_command(TARGET ${TARGET_EXE} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${RAINFALL_RENDERDOC_DIR}" "$<TARGET_FILE_DIR:${TARGET_EXE}>/renderdoc")
    endif()
endfunction()
