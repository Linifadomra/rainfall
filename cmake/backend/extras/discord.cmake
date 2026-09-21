set(DISCORD_RPC_PATH "${CMAKE_CURRENT_SOURCE_DIR}/external/discord-rpc")
set(RAPIDJSON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/external/rapidjson")

if(NOT EXISTS "${DISCORD_RPC_PATH}/CMakeLists.txt")
    message(FATAL_ERROR
        "external/discord-rpc submodule not found. Initialize it with:\n"
        "  git submodule update --init --recursive"
    )
endif()

if(NOT EXISTS "${RAPIDJSON_PATH}/include/rapidjson/rapidjson.h")
    message(FATAL_ERROR
        "external/rapidjson submodule not found. Initialize it with:\n"
        "  git submodule update --init --recursive"
    )
endif()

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
