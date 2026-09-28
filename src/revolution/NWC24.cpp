#include "revolution/nwc24.h"
#include <cstring>

extern "C" {

NWC24Err NWC24InitMsgObj(NWC24MsgObj* pMsg, NWC24MsgType type) {
    (void)type;
    if (pMsg) {
        std::memset(pMsg, 0, sizeof(NWC24MsgObj));
    }
    return NWC24_OK;
}

NWC24Err NWC24SetMsgAltName(NWC24MsgObj* pMsg, const u16* pName, u32 len) {
    (void)pMsg;
    (void)pName;
    (void)len;
    return NWC24_OK;
}

NWC24Err NWC24SetMsgTag(NWC24MsgObj* pMsg, u16 tag) {
    (void)pMsg;
    (void)tag;
    return NWC24_OK;
}

NWC24Err NWC24SetMsgMBDelay(NWC24MsgObj* pMsg, u8 delay) {
    (void)pMsg;
    (void)delay;
    return NWC24_OK;
}

NWC24Err NWC24SetMsgText(NWC24MsgObj* pMsg, const char* pText, u32 len, NWC24Charset charset, NWC24Encoding encoding) {
    (void)pMsg;
    (void)pText;
    (void)len;
    (void)charset;
    (void)encoding;
    return NWC24_OK;
}

NWC24Err NWC24SetMsgAttached(NWC24MsgObj* pMsg, const char* data, u32 size, NWC24MIMEType type) {
    (void)pMsg;
    (void)data;
    (void)size;
    (void)type;
    return NWC24_OK;
}

NWC24Err NWC24SetMsgLedPattern(NWC24MsgObj* pMsg, u16 pattern) {
    (void)pMsg;
    (void)pattern;
    return NWC24_OK;
}

NWC24Err NWC24SetMsgMBNoReply(NWC24MsgObj* pMsg, BOOL enable) {
    (void)pMsg;
    (void)enable;
    return NWC24_OK;
}

NWC24Err NWC24CommitMsg(NWC24MsgObj* pMsg) {
    (void)pMsg;
    return NWC24_OK;
}

NWC24Err NWC24GetMsgSize(const NWC24MsgObj* pMsg, u32* size) {
    (void)pMsg;
    if (size) {
        *size = 0;
    }
    return NWC24_OK;
}

NWC24Err NWC24GetMyUserId(NWC24UserId* pUserId) {
    if (pUserId) {
        *pUserId = 0;
    }
    return NWC24_OK;
}

NWC24Err NWC24SetMsgToId(NWC24MsgObj* pMsg, NWC24UserId userId) {
    (void)pMsg;
    (void)userId;
    return NWC24_OK;
}

NWC24Err NWC24OpenLib(void* pWork) {
    (void)pWork;
    return NWC24_OK;
}

s32 NWC24GetErrorCode(void) {
    return 0;
}

NWC24Err NWC24CloseLib(void) {
    return NWC24_OK;
}

}
