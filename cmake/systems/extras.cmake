option(RAINFALL_EXTRAS_DISCORD_RPC "Enable Discord Rich Presence support" OFF)

if(RAINFALL_EXTRAS_DISCORD_RPC)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/systems/extras/discord.cmake)
endif()
