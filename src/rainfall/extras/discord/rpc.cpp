#include <rainfall/extras/discord/rpc.h>

#include <discord_rpc.h>

#include <cstring>

namespace rainfall::discord {

class Client {
public:
    void init(const char* applicationId)
    {
        if (mInitialized) {
            return;
        }

        DiscordEventHandlers handlers;
        std::memset(&handlers, 0, sizeof(handlers));
        Discord_Initialize(applicationId, &handlers, 1, nullptr);
        mInitialized = true;
    }

    void shutdown()
    {
        if (!mInitialized) {
            return;
        }

        Discord_Shutdown();
        mInitialized = false;
    }

    void update()
    {
        if (!mInitialized) {
            return;
        }

        Discord_RunCallbacks();
    }

    void setPresence(const RFDiscordPresence* presence)
    {
        if (!mInitialized || !presence) {
            return;
        }

        DiscordRichPresence rp;
        std::memset(&rp, 0, sizeof(rp));
        rp.state          = presence->state;
        rp.details        = presence->details;
        rp.startTimestamp = presence->startTimestamp;
        rp.endTimestamp   = presence->endTimestamp;
        rp.largeImageKey  = presence->largeImageKey;
        rp.largeImageText = presence->largeImageText;
        rp.smallImageKey  = presence->smallImageKey;
        rp.smallImageText = presence->smallImageText;
        rp.partyId        = presence->partyId;
        rp.partySize      = presence->partySize;
        rp.partyMax       = presence->partyMax;
        rp.instance       = 1;

        Discord_UpdatePresence(&rp);
    }

    void clearPresence()
    {
        if (!mInitialized) {
            return;
        }

        Discord_ClearPresence();
    }

private:
    bool mInitialized = false;
};

Client& instance()
{
    static Client client;
    return client;
}

} // namespace rainfall::discord

using namespace rainfall::discord;

extern "C" {

void rfDiscordRpc_Init(const char* applicationId)
{
    instance().init(applicationId);
}

void rfDiscordRpc_Shutdown(void)
{
    instance().shutdown();
}

void rfDiscordRpc_Update(void)
{
    instance().update();
}

void rfDiscordRpc_SetPresence(const RFDiscordPresence* presence)
{
    instance().setPresence(presence);
}

void rfDiscordRpc_ClearPresence(void)
{
    instance().clearPresence();
}

int rfDiscordRpc_IsAvailable(void)
{
    return 1;
}

} // extern "C"
