#ifndef RAINFALL_MOVIE_THP_PLAYER_H
#define RAINFALL_MOVIE_THP_PLAYER_H

#include "dolphin/types.h"

#include <atomic>
#include <fstream>
#include <vector>

namespace rainfall {
struct AdpcmState {
    s16 coef[8][2];
    s16 yn1, yn2;
};
} // namespace rainfall

namespace rainfall {
class ThpPlayer {
public:
    ThpPlayer();
    ~ThpPlayer();
    ThpPlayer(const rainfall::ThpPlayer&) = delete;
    rainfall::ThpPlayer& operator=(const rainfall::ThpPlayer&) = delete;

    bool open(const char* path);
    void close();
    bool decodeNextFrame();

    const u8* rgba() const { return mFrameOk ? mRgba.data() : nullptr; }
    int popAudio(s16* dst, int frames);
    int audioQueueDepth() const;

    int  width() const           { return mW; }
    int  height() const          { return mH; }
    int  audioSampleRate() const { return (int)mSampleRate; }
    f32  frameRate() const       { return mFps; }
    bool hasAudio() const        { return mHasAudio; }
    bool isOpen() const          { return mOpen; }
    bool eof() const             { return mEof; }
    bool failed() const          { return mFailed; }
    u32  numFrames() const       { return mNumFrames; }

private:
    bool readContainer();
    bool decodeVideo(const u8* src, u32 size);
    bool decodeAudio(const u8* src, u32 size);

    std::ifstream mFile;
    u64 mNextOff = 0;
    u32 mCurSize = 0;
    u32 mPrevSize = 0;
    u32 mBadFrames = 0;

    int mW = 0;
    int mH = 0;
    f32 mFps = 29.97f;
    bool mHasAudio = false;
    u32  mChannels = 0;
    u32  mSampleRate = 0;

    u32 mNumFrames = 0;
    u32 mFrame = 0;
    u32 mFrameHdrBytes = 0;
    u32 mMaxBufSize = 0;

    bool mOpen = false;
    bool mEof = false;
    bool mFailed = false;
    bool mFrameOk = false;

    std::vector<u8> mPayload;
    std::vector<u8> mRgba;

    rainfall::AdpcmState mLeft{};
    rainfall::AdpcmState mRight{};
    std::vector<s16> mLeftScratch;
    std::vector<s16> mRightScratch;

    std::vector<s16>       mAudio;
    std::atomic<u32>       mAudioWrite{0};
    std::atomic<u32>       mAudioRead{0};
};
} // namespace rainfall

namespace rainfall::movie {
bool decodeVideoFrame(const u8* frameData, u32 size,
                      u8* tileY, u8* tileU, u8* tileV,
                      s32& outW, s32& outH);

u32 decodeAudioFrame(s16* audioBuffer, const u8* audioFrame, s32 flag);
} // namespace rainfall::movie

#endif
