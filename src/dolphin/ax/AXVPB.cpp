#include "dolphin/ax.h"
#include "rainfall/audio/ax/ax_system.h"
#include <cstring>

extern "C" {

u32 AXGetDspCycles(void) {
    return rf::audio::ax::AudioSystem::instance().getDspCycles();
}

u32 AXGetMaxDspCycles(void) {
    return rf::audio::ax::AudioSystem::instance().getMaxDspCycles();
}

void AXSetMaxDspCycles(u32 cycles) {
    rf::audio::ax::AudioSystem::instance().setMaxDspCycles(cycles);
}

void AXSetVoiceAdpcmLoop(AXVPB* voice, AXPBADPCMLOOP* adpcmloop) {
    if (!voice || !adpcmloop) return;
    std::memcpy(&voice->pb.adpcmLoop, adpcmloop, sizeof(AXPBADPCMLOOP));
    voice->sync |= AX_SYNC_FLAG_COPYADPCMLOOP;
}

void AXSetVoiceSrcRatio(AXVPB* voice, f32 ratio) {
    if (!voice) return;
    u32 ratioFixed = (u32)(ratio * 65536.0f);
    voice->pb.src.ratioHi = (u16)(ratioFixed >> 16);
    voice->pb.src.ratioLo = (u16)(ratioFixed & 0xFFFF);
    voice->sync |= AX_SYNC_FLAG_COPYRATIO;
}

void AXSetVoiceSrc(AXVPB* voice, AXPBSRC* src) {
    if (!voice || !src) return;
    std::memcpy(&voice->pb.src, src, sizeof(AXPBSRC));
    voice->sync |= AX_SYNC_FLAG_COPYSRC;
}

void AXSetVoiceAdpcm(AXVPB* voice, AXPBADPCM* adpcm) {
    if (!voice || !adpcm) return;
    std::memcpy(&voice->pb.adpcm, adpcm, sizeof(AXPBADPCM));
    voice->sync |= AX_SYNC_FLAG_COPYADPCM;
}

void AXSetVoiceCurrentAddr(AXVPB* voice, u32 addr) {
    if (!voice) return;
    voice->pb.addr.currentAddressHi = (u16)(addr >> 16);
    voice->pb.addr.currentAddressLo = (u16)(addr & 0xFFFF);
    voice->sync |= AX_SYNC_FLAG_COPYCURADDR;
}

void AXSetVoiceEndAddr(AXVPB* voice, u32 addr) {
    if (!voice) return;
    voice->pb.addr.endAddressHi = (u16)(addr >> 16);
    voice->pb.addr.endAddressLo = (u16)(addr & 0xFFFF);
    voice->sync |= AX_SYNC_FLAG_COPYENDADDR;
}

void AXSetVoiceLoopAddr(AXVPB* voice, u32 addr) {
    if (!voice) return;
    voice->pb.addr.loopAddressHi = (u16)(addr >> 16);
    voice->pb.addr.loopAddressLo = (u16)(addr & 0xFFFF);
    voice->sync |= AX_SYNC_FLAG_COPYLOOPADDR;
}

void AXSetVoiceLoop(AXVPB* voice, u16 loop) {
    if (!voice) return;
    voice->pb.addr.loopFlag = loop;
    voice->sync |= AX_SYNC_FLAG_COPYLOOP;
}

void AXSetVoiceAddr(AXVPB* voice, AXPBADDR* addr) {
    if (!voice || !addr) return;
    std::memcpy(&voice->pb.addr, addr, sizeof(AXPBADDR));
    voice->sync |= AX_SYNC_FLAG_COPYADDR;
}

void AXSetVoiceFir(AXVPB* voice, AXPBFIR* fir) {
    if (!voice || !fir) return;
    std::memcpy(&voice->pb.fir, fir, sizeof(AXPBFIR));
    voice->sync |= AX_SYNC_FLAG_COPYFIR;
}

void AXSetVoiceVeDelta(AXVPB* voice, s16 delta) {
    if (!voice) return;
    voice->pb.ve.currentDelta = delta;
    voice->sync |= AX_SYNC_FLAG_COPYVOL;
}

void AXSetVoiceVe(AXVPB* voice, AXPBVE* ve) {
    if (!voice || !ve) return;
    std::memcpy(&voice->pb.ve, ve, sizeof(AXPBVE));
    voice->sync |= AX_SYNC_FLAG_COPYVOL;
}

void AXSetVoiceDpop(AXVPB* voice, AXPBDPOP* dpop) {
    if (!voice || !dpop) return;
    std::memcpy(&voice->pb.dpop, dpop, sizeof(AXPBDPOP));
    voice->sync |= AX_SYNC_FLAG_COPYDPOP;
}

void AXSetVoiceUpdateWrite(AXVPB* voice, u16 param, u16 data) {
    if (!voice) return;
    if (voice->updateCounter < 128) {
        voice->updateData[voice->updateCounter++] = param;
        voice->updateData[voice->updateCounter++] = data;
    }
}

void AXSetVoiceUpdateIncrement(AXVPB* voice) {
    if (!voice) return;
    voice->updateTotal = voice->updateCounter;
    voice->sync |= AX_SYNC_FLAG_COPYUPDATE;
}

void AXSetVoiceSrcType(AXVPB* voice, u32 type) {
    if (!voice) return;
    voice->pb.srcSelect = (u16)type;
    voice->sync |= AX_SYNC_FLAG_COPYSELECT;
}

void AXSetVoiceState(AXVPB* voice, u16 state) {
    if (!voice) return;
    voice->pb.state = state;
    voice->sync |= AX_SYNC_FLAG_COPYSTATE;
}

void AXSetVoiceType(AXVPB* voice, u16 type) {
    if (!voice) return;
    voice->pb.type = type;
    voice->sync |= AX_SYNC_FLAG_COPYTYPE;
}

void AXSetVoiceMix(AXVPB* voice, AXPBMIX* mix) {
    if (!voice || !mix) return;
    std::memcpy(&voice->pb.mix, mix, sizeof(AXPBMIX));
    voice->sync |= AX_SYNC_FLAG_COPYAXPBMIX;
}

void AXSetVoiceItdOn(AXVPB* voice) {
    if (!voice) return;
    voice->pb.itd.flag = 1;
    voice->sync |= AX_SYNC_FLAG_COPYITD;
}

void AXSetVoiceItdTarget(AXVPB* voice, u16 lShift, u16 rShift) {
    if (!voice) return;
    voice->pb.itd.targetShiftL = lShift;
    voice->pb.itd.targetShiftR = rShift;
    voice->sync |= AX_SYNC_FLAG_COPYTSHIFT;
}

void AXSetVoiceLpf(AXVPB* voice, AXPBLPF* lpf) {
    if (!voice || !lpf) return;
    std::memcpy(&voice->pb.lpf, lpf, sizeof(AXPBLPF));
}

void AXSetVoiceLpfCoefs(AXVPB* voice, u16 a0, u16 b0) {
    if (!voice) return;
    voice->pb.lpf.a0 = a0;
    voice->pb.lpf.b0 = b0;
}

void AXGetLpfCoefs(u16 freq, u16* a0, u16* b0) {
    if (!a0 || !b0) return;
    *a0 = 0;
    *b0 = 0;
}

}
