#pragma once

#include <rainfall/extras/discord/rpc.h>

namespace rainfall::discord {

using Presence = RFDiscordPresence;

inline void Init(const char* applicationId)
{
    rfDiscordRpc_Init(applicationId);
}

inline void Shutdown()
{
    rfDiscordRpc_Shutdown();
}

inline void Update()
{
    rfDiscordRpc_Update();
}

inline void SetPresence(const Presence& presence)
{
    rfDiscordRpc_SetPresence(&presence);
}

inline void ClearPresence()
{
    rfDiscordRpc_ClearPresence();
}

inline bool IsAvailable()
{
    return rfDiscordRpc_IsAvailable() != 0;
}

} // namespace rainfall::discord
