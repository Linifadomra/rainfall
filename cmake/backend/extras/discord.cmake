include(FetchContent)

FetchContent_Declare(discord_rpc
    GIT_REPOSITORY https://github.com/discordapp/discord-rpc.git
    GIT_TAG        963aa9f3e5ce81a4682c6ca3d136cddda614db33
    SOURCE_SUBDIR  rainfall_no_cmake
)
FetchContent_Declare(rapidjson
    GIT_REPOSITORY https://github.com/Tencent/rapidjson.git
    GIT_TAG        24b5e7a8b27f42fa16b96fc70aade9106cf7102f
    SOURCE_SUBDIR  rainfall_no_cmake
)
FetchContent_MakeAvailable(discord_rpc rapidjson)

set(DISCORD_RPC_PATH "${discord_rpc_SOURCE_DIR}")
set(RAPIDJSON_PATH "${rapidjson_SOURCE_DIR}")

set(DISCORD_RPC_SOURCES
    ${DISCORD_RPC_PATH}/src/discord_rpc.cpp
    ${DISCORD_RPC_PATH}/src/rpc_connection.cpp
    ${DISCORD_RPC_PATH}/src/serialization.cpp
)

if(WIN32)
    list(APPEND DISCORD_RPC_SOURCES
        ${DISCORD_RPC_PATH}/src/connection_win.cpp
        ${DISCORD_RPC_PATH}/src/discord_register_win.cpp
    )
elseif(APPLE)
    list(APPEND DISCORD_RPC_SOURCES
        ${DISCORD_RPC_PATH}/src/connection_unix.cpp
        ${DISCORD_RPC_PATH}/src/discord_register_osx.m
    )
else()
    list(APPEND DISCORD_RPC_SOURCES
        ${DISCORD_RPC_PATH}/src/connection_unix.cpp
        ${DISCORD_RPC_PATH}/src/discord_register_linux.cpp
    )
endif()

add_library(discord-rpc STATIC ${DISCORD_RPC_SOURCES})

target_include_directories(discord-rpc PUBLIC
    ${DISCORD_RPC_PATH}/include
)

target_compile_definitions(discord-rpc PRIVATE
    $<$<PLATFORM_ID:Windows>:DISCORD_WINDOWS>
    $<$<PLATFORM_ID:Darwin>:DISCORD_OSX>
    $<$<PLATFORM_ID:Linux>:DISCORD_LINUX>
)

target_include_directories(discord-rpc PRIVATE ${RAPIDJSON_PATH}/include)

if(WIN32)
    target_link_libraries(discord-rpc PRIVATE psapi advapi32)
elseif(APPLE)
    target_link_libraries(discord-rpc PRIVATE "-framework AppKit")
    find_package(Threads REQUIRED)
    target_link_libraries(discord-rpc PUBLIC Threads::Threads)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(discord-rpc PUBLIC Threads::Threads)
endif()

target_sources(rainfall PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rainfall/extras/discord/rpc.cpp
)

target_link_libraries(rainfall PRIVATE discord-rpc)
