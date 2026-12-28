
option(RAINFALL_INCLUDE_MOVIE "Include movie playback (THP demuxer + JPEG/ADPCM decode)" OFF)

if(RAINFALL_INCLUDE_MOVIE)
    target_sources(rainfall PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/movie/thp_player.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/dolphin/thp/THP.cpp
    )

    target_include_directories(rainfall PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/external/stb
    )
endif()
