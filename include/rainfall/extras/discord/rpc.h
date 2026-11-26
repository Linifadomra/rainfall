#pragma once
#ifndef RAINFALL_EXTRAS_DISCORD_H
#define RAINFALL_EXTRAS_DISCORD_H

#include <stdint.h>
#include <rainfall/rf_export.h>

typedef struct RFDiscordPresence {
    const char* state;
    const char* details;
    int64_t     startTimestamp;
    int64_t     endTimestamp;
    const char* largeImageKey;
    const char* largeImageText;
    const char* smallImageKey;
    const char* smallImageText;
    const char* partyId;
    int         partySize;
    int         partyMax;
} RFDiscordPresence;

namespace rainfall::discord {
RF_EXPORT void init(const char* applicationId);
RF_EXPORT void shutdown(void);
RF_EXPORT void update(void);
RF_EXPORT void setPresence(const RFDiscordPresence* presence);
RF_EXPORT void clearPresence(void);
RF_EXPORT int  isAvailable(void);
} // namespace rainfall::discord

#endif
