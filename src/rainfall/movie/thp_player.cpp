#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO

#include "stb_image.h"
#include "rainfall/movie/thp_player.h"
#include "rainfall/log.h"

#include <rainfall/platform/pc.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <functional>

#define THP_HDR_BYTES        0x30
#define THP_HDR_MAX_BUF      0x08
#define THP_HDR_FPS          0x10
#define THP_HDR_NUM_FRAMES   0x14
#define THP_HDR_FIRST_SIZE   0x18
#define THP_HDR_COMP_OFF     0x20
#define THP_HDR_FIRST_OFF    0x28

#define THP_COMP_INFO_BYTES  20
#define THP_COMP_VIDEO       0x00
#define THP_COMP_AUDIO       0x01
#define THP_VIDEO_INFO_BYTES 12
#define THP_AUDIO_INFO_BYTES 16

#define THP_FRAME_NEXT_SIZE  0x00
#define THP_FRAME_IMAGE_SIZE 0x08
#define THP_FRAME_AUDIO_SIZE 0x0C

#define THP_AUDIO_REC_BYTES  0x50
#define THP_AUDIO_STRIDE     0x00
#define THP_AUDIO_SAMPLES    0x04
#define THP_AUDIO_LCOEF      0x08
#define THP_AUDIO_RCOEF      0x28
#define THP_AUDIO_LYN1       0x48
#define THP_AUDIO_LYN2       0x4A
#define THP_AUDIO_RYN1       0x4C
#define THP_AUDIO_RYN2       0x4E

#define ADPCM_SAMPLES_PER_BLOCK 14
#define ADPCM_BLOCK_BYTES       8

#define AUDIO_RING_FRAMES (1u << 16)

namespace rainfall::movie {
static u16 readU16(const u8* p) {
    u16 val;
    std::memcpy(&val, p, sizeof(val));
    return val;
}

static u32 readU32(const u8* p) {
    u32 val;
    std::memcpy(&val, p, sizeof(val));
    return val;
}

static s16 readS16(const u8* p) {
    s16 val;
    std::memcpy(&val, p, sizeof(val));
    return val;
}

static std::vector<u8> reinflateJpeg(const u8* src, u32 size) {
    std::vector<u8> out;
    if (size < 4) return out;

    u32  sosPos = 0;
    bool sawSos = false;
    for (u32 i = 0; i + 1 < size; ++i) {
        if (src[i] == 0xFF && src[i + 1] == 0xDA) {
            sosPos = i;
            sawSos = true;
            break;
        }
    }
    if (!sawSos) {
        out.assign(src, src + size);
        return out;
    }

    // jpeg sos header is BE, we don't swap it in gcesfa because its apparently the standard for jpeg
    u16 sosLen = (u16)(((u16)src[sosPos + 2] << 8) | src[sosPos + 3]);
    u32 entropyStart = sosPos + 2 + sosLen;
    if (entropyStart >= size) {
        out.assign(src, src + size);
        return out;
    }

    u32 entropyEnd = size;
    for (u32 back = 2; back <= 8 && back <= size - entropyStart; ++back) {
        if (src[size - back] != 0xFF || src[size - back + 1] != 0xD9) continue;
        bool onlyZeros = true;
        for (u32 j = size - back + 2; j < size; ++j) onlyZeros &= (src[j] == 0);
        if (onlyZeros) entropyEnd = size - back;
        break;
    }
    while (entropyEnd == size && entropyEnd > entropyStart + 1 && src[entropyEnd - 1] == 0 &&
           size - entropyEnd < 8)
        --entropyEnd;

    out.reserve(size + (entropyEnd - entropyStart) + 2);
    out.insert(out.end(), src, src + entropyStart);
    for (u32 i = entropyStart; i < entropyEnd; ++i) {
        out.push_back(src[i]);
        if (src[i] == 0xFF) out.push_back(0x00);
    }
    out.push_back(0xFF);
    out.push_back(0xD9);
    return out;
}

static void primeAdpcm(rainfall::AdpcmState* s, const u8* coefBytes, s16 yn1, s16 yn2) {
    for (int i = 0; i < 8; ++i) {
        s->coef[i][0] = readS16(coefBytes + i * 4 + 0);
        s->coef[i][1] = readS16(coefBytes + i * 4 + 2);
    }
    s->yn1 = yn1;
    s->yn2 = yn2;
}

static int decodeAdpcmBlock(rainfall::AdpcmState* s, const u8* block, s16* dst, int maxOut) {
    u8  hdr      = block[0];
    int scaleExp = hdr & 0x0F;
    int predIdx  = (hdr >> 4) & 7;
    s32 scale    = 1 << scaleExp;
    s32 c1       = s->coef[predIdx][0];
    s32 c2       = s->coef[predIdx][1];

    int n = std::min(ADPCM_SAMPLES_PER_BLOCK, maxOut);
    for (int i = 0; i < n; ++i) {
        int nibble = (i & 1) ? (block[1 + (i >> 1)] & 0x0F)
                             : (block[1 + (i >> 1)] >> 4);
        if (nibble & 0x08) nibble -= 0x10;

        s32 hist = (c1 * s->yn1 + c2 * s->yn2 + 1024) >> 11;
        s32 v    = scale * nibble + hist;
        if (v >  32767) v =  32767;
        if (v < -32768) v = -32768;

        dst[i] = (s16)v;
        s->yn2 = s->yn1;
        s->yn1 = (s16)v;
    }
    return n;
}
} // namespace rainfall::movie


rainfall::ThpPlayer::ThpPlayer() : mAudio(AUDIO_RING_FRAMES * 2, 0) {}

rainfall::ThpPlayer::~ThpPlayer() = default;

bool rainfall::ThpPlayer::readContainer() {
    u8 hdr[THP_HDR_BYTES] = {};
    mFile.read((char*)hdr, THP_HDR_BYTES);
    if (!mFile) {
        rainfall::logging::error("movie", "header read failed");
        return false;
    }
    if (std::memcmp(hdr, "THP\0", 4) != 0) {
        rainfall::logging::error("movie", "bad magic");
        return false;
    }

    mMaxBufSize    = rainfall::movie::readU32(hdr + THP_HDR_MAX_BUF);
    mNumFrames     = rainfall::movie::readU32(hdr + THP_HDR_NUM_FRAMES);
    u32 firstSize  = rainfall::movie::readU32(hdr + THP_HDR_FIRST_SIZE);
    u32 compAt     = rainfall::movie::readU32(hdr + THP_HDR_COMP_OFF);
    u32 firstAt    = rainfall::movie::readU32(hdr + THP_HDR_FIRST_OFF);
    u32 fpsRaw     = rainfall::movie::readU32(hdr + THP_HDR_FPS);
    f32 fps;
    memcpy(&fps, &fpsRaw, 4);
    mFps = (fps > 1.0f && fps < 240.0f) ? fps : 29.97f;

    mFile.seekg(compAt);
    u8 compInfo[THP_COMP_INFO_BYTES];
    mFile.read((char*)compInfo, sizeof(compInfo));
    if (!mFile) {
        rainfall::logging::error("movie", "comp info read failed");
        return false;
    }

    u32 numComponents = rainfall::movie::readU32(compInfo);
    if (numComponents == 0 || numComponents > 16) {
        rainfall::logging::error("movie", "bad component count %u", numComponents);
        return false;
    }

    bool sawVideo = false;
    for (u32 i = 0; i < numComponents; ++i) {
        u8 kind = compInfo[4 + i];
        if (kind == THP_COMP_VIDEO) {
            u8 info[THP_VIDEO_INFO_BYTES];
            mFile.read((char*)info, sizeof(info));
            if (!mFile) return false;
            mW = (int)rainfall::movie::readU32(info + 0);
            mH = (int)rainfall::movie::readU32(info + 4);
            sawVideo = true;
        } else if (kind == THP_COMP_AUDIO) {
            u8 info[THP_AUDIO_INFO_BYTES];
            mFile.read((char*)info, sizeof(info));
            if (!mFile) return false;
            mChannels   = rainfall::movie::readU32(info + 0);
            mSampleRate = rainfall::movie::readU32(info + 4);
            mHasAudio   = (mChannels > 0);
        } else {
            rainfall::logging::error("movie", "unknown component kind 0x%02x", kind);
        }
    }

    if (!sawVideo) {
        rainfall::logging::error("movie", "no video component");
        return false;
    }

    mFrameHdrBytes = mHasAudio ? 16 : 12;
    mNextOff       = firstAt;
    mCurSize       = firstSize;
    return true;
}

bool rainfall::ThpPlayer::open(const char* path) {
    close();

    mFile.open(path, std::ios::binary);
    if (!mFile) {
        rainfall::logging::error("movie", "cannot open %s", path);
        mFailed = true;
        return false;
    }

    if (!readContainer()) {
        close();
        mFailed = true;
        return false;
    }
    if (mW <= 0 || mH <= 0 || mW > 4096 || mH > 4096) {
        rainfall::logging::error("movie", "invalid dims %dx%d", mW, mH);
        close();
        mFailed = true;
        return false;
    }

    mPayload.resize(mMaxBufSize > 0 ? mMaxBufSize : (1u << 20));
    mRgba.assign((u32)mW * mH * 4, 0);

    mOpen = true;
    return true;
}

void rainfall::ThpPlayer::close() {
    if (mFile.is_open()) mFile.close();
    mFile.clear();

    std::vector<u8>().swap(mPayload);
    std::vector<u8>().swap(mRgba);
    std::vector<s16>().swap(mLeftScratch);
    std::vector<s16>().swap(mRightScratch);

    mAudioWrite.store(0, std::memory_order_relaxed);
    mAudioRead.store(0, std::memory_order_relaxed);

    mNextOff = 0;
    mPrevSize = 0;
    mBadFrames = 0;
    mCurSize = 0;
    mW = mH = 0;
    mFps = 29.97f;
    mHasAudio = false;
    mChannels = mSampleRate = 0;
    mNumFrames = mFrame = mFrameHdrBytes = mMaxBufSize = 0;
    mOpen = mEof = mFailed = mFrameOk = false;
}

bool rainfall::ThpPlayer::decodeVideo(const u8* src, u32 size) {
    auto jpeg = rainfall::movie::reinflateJpeg(src, size);
    if (jpeg.empty()) {
        rainfall::logging::error("movie", "jpeg reinflate empty");
        return false;
    }

    int w = 0, h = 0, ch = 0;
    u8* rgb = stbi_load_from_memory(jpeg.data(), (int)jpeg.size(), &w, &h, &ch, 3);
    if (!rgb) {
        rainfall::logging::error("movie", "jpeg decode: %s", stbi_failure_reason());
        return false;
    }
    if (w != mW || h != mH) {
        rainfall::logging::error("movie", "frame %dx%d != container %dx%d", w, h, mW, mH);
        stbi_image_free(rgb);
        return false;
    }

    u32 pixels = (u32)w * h;
    for (u32 i = 0; i < pixels; ++i) {
        mRgba[i * 4 + 0] = rgb[i * 3 + 0];
        mRgba[i * 4 + 1] = rgb[i * 3 + 1];
        mRgba[i * 4 + 2] = rgb[i * 3 + 2];
        mRgba[i * 4 + 3] = 0xFF;
    }
    stbi_image_free(rgb);
    mFrameOk = true;
    return true;
}

namespace rainfall::movie {
static bool audioHeaderValid(const u8* src, u32 size, bool stereo) {
    if (size < THP_AUDIO_REC_BYTES) return false;
    u32 stride  = readU32(src + THP_AUDIO_STRIDE);
    u32 samples = readU32(src + THP_AUDIO_SAMPLES);
    if (samples == 0 || samples > AUDIO_RING_FRAMES) return false;
    u64 chanBytes = (u64)((samples + ADPCM_SAMPLES_PER_BLOCK - 1) / ADPCM_SAMPLES_PER_BLOCK) *
                    ADPCM_BLOCK_BYTES;
    u64 avail = size - THP_AUDIO_REC_BYTES;
    if (chanBytes > avail) return false;
    if (stereo && (stride != chanBytes || 2 * chanBytes > avail)) return false;
    return true;
}
} // namespace rainfall::movie


bool rainfall::ThpPlayer::decodeAudio(const u8* src, u32 size) {
    if (!mHasAudio || size == 0) return true;
    if (size < THP_AUDIO_REC_BYTES) {
        rainfall::logging::error("movie", "audio block too small (%u)", size);
        return false;
    }

    u32 stride  = rainfall::movie::readU32(src + THP_AUDIO_STRIDE);
    u32 samples = rainfall::movie::readU32(src + THP_AUDIO_SAMPLES);
    if (samples == 0) return true;

    if (!rainfall::movie::audioHeaderValid(src, size, mChannels >= 2)) {
        rainfall::logging::error("movie", "bad audio block (samples=%u stride=%u size=%u), skipping", samples,
                 stride, size);
        return false;
    }

    rainfall::movie::primeAdpcm(&mLeft,  src + THP_AUDIO_LCOEF,
               rainfall::movie::readS16(src + THP_AUDIO_LYN1), rainfall::movie::readS16(src + THP_AUDIO_LYN2));
    rainfall::movie::primeAdpcm(&mRight, src + THP_AUDIO_RCOEF,
               rainfall::movie::readS16(src + THP_AUDIO_RYN1), rainfall::movie::readS16(src + THP_AUDIO_RYN2));

    bool stereo = (mChannels >= 2);
    const u8* leftData  = src + THP_AUDIO_REC_BYTES;
    const u8* rightData = stereo ? (src + THP_AUDIO_REC_BYTES + stride) : nullptr;
    if (stereo && rightData + stride > src + size) {
        rainfall::logging::error("movie", "audio right past payload");
        return false;
    }

    if (mLeftScratch.size()  < samples) mLeftScratch.resize(samples);
    if (mRightScratch.size() < samples) mRightScratch.resize(samples);

    int produced = 0, blk = 0;
    while (produced < (int)samples) {
        produced += rainfall::movie::decodeAdpcmBlock(&mLeft, leftData + blk * ADPCM_BLOCK_BYTES,
                                     mLeftScratch.data() + produced, (int)samples - produced);
        ++blk;
    }
    if (stereo) {
        produced = 0; blk = 0;
        while (produced < (int)samples) {
            produced += rainfall::movie::decodeAdpcmBlock(&mRight, rightData + blk * ADPCM_BLOCK_BYTES,
                                         mRightScratch.data() + produced, (int)samples - produced);
            ++blk;
        }
    } else {
        std::copy_n(mLeftScratch.begin(), samples, mRightScratch.begin());
    }

    u32 write = mAudioWrite.load(std::memory_order_relaxed);
    u32 read  = mAudioRead.load(std::memory_order_acquire);
    for (u32 i = 0; i < samples; ++i) {
        u32 slot = (write + i) & (AUDIO_RING_FRAMES - 1);
        mAudio[slot * 2 + 0] = mLeftScratch[i];
        mAudio[slot * 2 + 1] = mRightScratch[i];
    }
    write += samples;
    if (write - read > AUDIO_RING_FRAMES) {
        mAudioRead.store(write - AUDIO_RING_FRAMES, std::memory_order_relaxed);
    }
    mAudioWrite.store(write, std::memory_order_release);
    return true;
}

bool rainfall::ThpPlayer::decodeNextFrame() {
    if (!mOpen || mFailed || mEof) return false;
    if (mFrame >= mNumFrames) { mEof = true; return false; }

    u64 frameOff = mNextOff;
    if (mFrame > 0 && mPrevSize != 0) {
        constexpr int kWin = 16;
        u8 probe[kWin * 2 + 16] = {};
        const u64 base = (mNextOff > (u64)kWin) ? mNextOff - kWin : 0;
        const int centre = (int)(mNextOff - base);
        mFile.seekg(base);
        mFile.read((char*)probe, sizeof(probe));
        mFile.clear();
        auto matches = [&](int at) {
            return at >= 0 && at + 16 <= (int)sizeof(probe) && rainfall::movie::readU32(probe + at + 4) == mPrevSize;
        };
        if (!matches(centre)) {
            for (int d = 1; d <= kWin; ++d) {
                if (matches(centre + d)) { frameOff = mNextOff + d; break; }
                if (matches(centre - d)) { frameOff = mNextOff - d; break; }
            }
        }
    }

    mFile.seekg(frameOff);
    u8 hdr[16] = {};
    mFile.read((char*)hdr, mFrameHdrBytes);
    if (!mFile) {
        rainfall::logging::error("movie", "frame header read failed at %u", mFrame);
        mFailed = true;
        return false;
    }

    u32 nextSize  = rainfall::movie::readU32(hdr + THP_FRAME_NEXT_SIZE);
    u32 imageSize = rainfall::movie::readU32(hdr + THP_FRAME_IMAGE_SIZE);
    u32 audioSize = mHasAudio ? rainfall::movie::readU32(hdr + THP_FRAME_AUDIO_SIZE) : 0;

    if (mCurSize == 0 || imageSize == 0) {
        rainfall::logging::error("movie", "zero frame/image size at %u", mFrame);
        mFailed = true;
        return false;
    }

    u32 payload = imageSize + audioSize;
    if (payload > 0x4000000) {
        rainfall::logging::error("movie", "frame %u payload %u too big", mFrame, payload);
        mFailed = true;
        return false;
    }
    constexpr u32 kPadSlack = 16;
    if (payload + kPadSlack > mPayload.size()) mPayload.resize(payload + kPadSlack);

    mFile.read((char*)mPayload.data(), payload + kPadSlack);
    if (mFile.gcount() < (std::streamsize)payload) {
        mFile.setstate(std::ios::failbit);
    } else {
        mFile.clear();
    }
    if (!mFile) {
        rainfall::logging::error("movie", "frame payload read failed at %u", mFrame);
        mFailed = true;
        return false;
    }

    if (!decodeVideo(mPayload.data(), imageSize)) {
        ++mBadFrames;
        if (mBadFrames > 64 && mBadFrames * 4 > mFrame) {
            rainfall::logging::error("movie", "too many undecodable frames (%u of %u), giving up", mBadFrames,
                     mFrame);
            mFailed = true;
            return false;
        }
    }
    if (audioSize > 0) {
        const bool stereo = (mChannels >= 2);
        int pad = -4;
        while (pad <= (int)kPadSlack &&
               !rainfall::movie::audioHeaderValid(mPayload.data() + imageSize + pad, audioSize, stereo))
            ++pad;
        if (pad <= (int)kPadSlack)
            decodeAudio(mPayload.data() + imageSize + pad, audioSize);
        else
            rainfall::logging::error("movie", "frame %u: no valid audio block, skipping", mFrame);
    }

    mPrevSize = mCurSize;

    mNextOff += mCurSize;
    mCurSize = nextSize;
    ++mFrame;
    return true;
}

int rainfall::ThpPlayer::popAudio(s16* dst, int frames) {
    if (frames <= 0) return 0;
    u32 write = mAudioWrite.load(std::memory_order_acquire);
    u32 read  = mAudioRead.load(std::memory_order_relaxed);
    u32 avail = write - read;
    u32 take  = std::min((u32)frames, avail);
    for (u32 i = 0; i < take; ++i) {
        u32 slot = (read + i) & (AUDIO_RING_FRAMES - 1);
        dst[i * 2 + 0] = mAudio[slot * 2 + 0];
        dst[i * 2 + 1] = mAudio[slot * 2 + 1];
    }
    mAudioRead.store(read + take, std::memory_order_release);
    return (int)take;
}

int rainfall::ThpPlayer::audioQueueDepth() const {
    u32 write = mAudioWrite.load(std::memory_order_relaxed);
    u32 read  = mAudioRead.load(std::memory_order_relaxed);
    return (int)(write - read);
}

namespace rainfall::movie {
static void writeI8Tiled(u8* dst, int w, int h, const std::function<u8(int,int)>& sample) {
    int tileW = (w + 7) / 8;
    int tileH = (h + 3) / 4;
    int idx = 0;
    for (int ty = 0; ty < tileH; ++ty) {
        for (int tx = 0; tx < tileW; ++tx) {
            for (int py = 0; py < 4; ++py) {
                for (int px = 0; px < 8; ++px) {
                    int x = tx * 8 + px;
                    int y = ty * 4 + py;
                    dst[idx++] = (x < w && y < h) ? sample(x, y) : 0;
                }
            }
        }
    }
}

static bool decodeJpegYcbcr(const u8* jpeg, u32 size,
                            int& outW, int& outH,
                            std::vector<u8>& Y, std::vector<u8>& Cb, std::vector<u8>& Cr) {
    stbi__context ctx;
    stbi__start_mem(&ctx, jpeg, (int)size);

    stbi__jpeg* j = (stbi__jpeg*)STBI_MALLOC(sizeof(stbi__jpeg));
    if (!j) return false;
    memset(j, 0, sizeof(*j));
    j->s = &ctx;
    stbi__setup_jpeg(j);

    if (!stbi__decode_jpeg_image(j) || j->s->img_n != 3) {
        stbi__cleanup_jpeg(j);
        STBI_FREE(j);
        return false;
    }

    outW = j->img_comp[0].x;
    outH = j->img_comp[0].y;

    auto copyPlane = [](std::vector<u8>& dst, const stbi__jpeg* z, int comp) {
        const int w = z->img_comp[comp].x;
        const int h = z->img_comp[comp].y;
        dst.resize((size_t)w * h);
        const stbi_uc* src = z->img_comp[comp].data;
        const int stride = z->img_comp[comp].w2;
        for (int row = 0; row < h; ++row)
            memcpy(dst.data() + (size_t)row * w, src + (size_t)row * stride, (size_t)w);
    };

    copyPlane(Y, j, 0);
    copyPlane(Cb, j, 1);
    copyPlane(Cr, j, 2);

    stbi__cleanup_jpeg(j);
    STBI_FREE(j);
    return true;
}
} // namespace rainfall::movie


bool rainfall::movie::decodeVideoFrame(const u8* frameData, u32 size,
                            u8* tileY, u8* tileU, u8* tileV,
                            s32& outW, s32& outH) {
    auto jpeg = rainfall::movie::reinflateJpeg(frameData, size);
    if (jpeg.empty()) {
        rainfall::logging::error("movie", "jpeg reinflate empty");
        return false;
    }

    int w = 0, h = 0;
    std::vector<u8> Y, Cb, Cr;
    if (!rainfall::movie::decodeJpegYcbcr(jpeg.data(), (u32)jpeg.size(), w, h, Y, Cb, Cr)) {
        fprintf(stderr, "[thp] jpeg decode: unsupported or corrupt frame\n");
        return false;
    }

    rainfall::movie::writeI8Tiled(tileY, w, h, [&](int x, int y) -> u8 {
        return Y[(size_t)y * w + x];
    });

    int cw = w / 2, chh = h / 2;
    rainfall::movie::writeI8Tiled(tileU, cw, chh, [&](int cx, int cy) -> u8 {
        return Cb[(size_t)cy * cw + cx];
    });
    rainfall::movie::writeI8Tiled(tileV, cw, chh, [&](int cx, int cy) -> u8 {
        return Cr[(size_t)cy * cw + cx];
    });

    outW = w; outH = h;
    return true;
}

u32 rainfall::movie::decodeAudioFrame(s16* audioBuffer, const u8* audioFrame, s32 flag) {
    if (!audioBuffer || !audioFrame) return 0;

    u32 offsetNextChannel = rainfall::movie::readU32(audioFrame + THP_AUDIO_STRIDE);
    u32 samples           = rainfall::movie::readU32(audioFrame + THP_AUDIO_SAMPLES);
    if (samples == 0) return 0;

    const u8* left  = audioFrame + THP_AUDIO_REC_BYTES;
    const u8* right = left + offsetNextChannel;

    s16* decLeftPtr;
    s16* decRightPtr;
    s32  step;
    if (flag == 1) {
        decRightPtr = audioBuffer;
        decLeftPtr  = audioBuffer + samples;
        step = 1;
    } else {
        decRightPtr = audioBuffer;
        decLeftPtr  = audioBuffer + 1;
        step = 2;
    }

    static thread_local std::vector<s16> scratch;
    if (scratch.size() < samples) scratch.resize(samples);

    auto decodeChannel = [&](const u8* channelData, const u8* coefBytes,
                              const u8* yn1Off, const u8* yn2Off) {
        rainfall::AdpcmState st{};
        rainfall::movie::primeAdpcm(&st, coefBytes, rainfall::movie::readS16(yn1Off), rainfall::movie::readS16(yn2Off));
        int produced = 0, blk = 0;
        while (produced < (int)samples) {
            produced += rainfall::movie::decodeAdpcmBlock(&st, channelData + blk * ADPCM_BLOCK_BYTES,
                                          scratch.data() + produced, (int)samples - produced);
            ++blk;
        }
    };

    if (offsetNextChannel == 0) {
        decodeChannel(left, audioFrame + THP_AUDIO_LCOEF,
                      audioFrame + THP_AUDIO_LYN1, audioFrame + THP_AUDIO_LYN2);
        for (u32 i = 0; i < samples; ++i) {
            *decLeftPtr  = scratch[i]; decLeftPtr  += step;
            *decRightPtr = scratch[i]; decRightPtr += step;
        }
    } else {
        decodeChannel(left, audioFrame + THP_AUDIO_LCOEF,
                      audioFrame + THP_AUDIO_LYN1, audioFrame + THP_AUDIO_LYN2);
        for (u32 i = 0; i < samples; ++i) {
            *decLeftPtr = scratch[i]; decLeftPtr += step;
        }
        decodeChannel(right, audioFrame + THP_AUDIO_RCOEF,
                      audioFrame + THP_AUDIO_RYN1, audioFrame + THP_AUDIO_RYN2);
        for (u32 i = 0; i < samples; ++i) {
            *decRightPtr = scratch[i]; decRightPtr += step;
        }
    }

    return samples;
}
