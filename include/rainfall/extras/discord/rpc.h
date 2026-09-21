#pragma once
#ifndef RAINFALL_EXTRAS_DISCORD_H
#define RAINFALL_EXTRAS_DISCORD_H

#include <stdint.h>
#include <rainfall/rf_export.h>

#ifdef __cplusplus
extern "C" {
#endif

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

RF_EXPORT void rfDiscordRpc_Init(const char* applicationId);
RF_EXPORT void rfDiscordRpc_Shutdown(void);
RF_EXPORT void rfDiscordRpc_Update(void);
RF_EXPORT void rfDiscordRpc_SetPresence(const RFDiscordPresence* presence);
RF_EXPORT void rfDiscordRpc_ClearPresence(void);
RF_EXPORT int  rfDiscordRpc_IsAvailable(void);

#ifdef __cplusplus
}
#endif

#endif
