
option(RAINFALL_INCLUDE_MOVIE "Include movie playback (THP demuxer + JPEG/ADPCM decode)" OFF)

if(RAINFALL_INCLUDE_MOVIE)
    list(APPEND RAINFALL_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/movie/thp_player.cpp
    )

    list(APPEND RAINFALL_INCLUDES
        ${CMAKE_CURRENT_SOURCE_DIR}/external/stb
    )
endif()
