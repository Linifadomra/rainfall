option(RAINFALL_INCLUDE_AUDIO "Include audio system (SDL3 + software ADPCM mixer)" OFF)
option(RAINFALL_INCLUDE_AUDIO_SINK_ONLY "Include the standalone SDL3 audio output sink" OFF)

if(RAINFALL_INCLUDE_AUDIO_SINK_ONLY AND NOT RAINFALL_SWITCH_BUILD AND NOT RAINFALL_INCLUDE_AUDIO)
    target_sources(rainfall PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/audio_sdl_device.cpp
    )
endif()

if(RAINFALL_INCLUDE_AUDIO)
    if(RAINFALL_3DS_BUILD)
        set(RAINFALL_AUDIO_SOURCES
            ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/n3ds/audio_core.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/audio_n3ds.cpp
        )
    elseif(RAINFALL_SWITCH_BUILD)
        set(RAINFALL_AUDIO_SOURCES
            ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/audio.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/audio_nx.cpp
        )
    else()
        set(RAINFALL_AUDIO_SOURCES
            ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/audio.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/audio_sdl_device.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/audio_pc.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/audio/jaudio_seq.cpp
        )
    endif()

    list(APPEND RAINFALL_AUDIO_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/src/dolphin/dsp/dsp.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/dolphin/ax/AX.cpp
    )

    target_sources(rainfall PRIVATE ${RAINFALL_AUDIO_SOURCES})

    if(WIN32)
        target_link_libraries(rainfall PUBLIC winmm)
    endif()
endif()
