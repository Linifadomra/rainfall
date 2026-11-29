#pragma once

#include <rainfall/extras/discord/rpc.h>

namespace rainfall::discord {

using Presence = rainfall::DiscordPresence;

inline void Init(const char* applicationId)
{
    rainfall::discord::init(applicationId);
}

inline void Shutdown()
{
    rainfall::discord::shutdown();
}

inline void Update()
{
    rainfall::discord::update();
}

inline void SetPresence(const Presence& presence)
{
    rainfall::discord::setPresence(&presence);
}

inline void ClearPresence()
{
    rainfall::discord::clearPresence();
}

inline bool IsAvailable()
{
    return rainfall::discord::isAvailable() != 0;
}

} // namespace rainfall::discord
