/**
 * @file dolphin/thp.h
 *
 * THP is the Dolphin SDK's video format,
 * and the name of the subsystem that interprets,
 * decodes, and displays the format. On PC,
 * it uses stb_image to decode the image data.
 */
#ifndef _DOLPHIN_THP_H_
#define _DOLPHIN_THP_H_

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef u8 THPSample;
typedef s16 THPCoeff;
typedef f32 THPQuantTab[64];

typedef struct THPAudioRecordHeader {
    u32 offsetNextChannel;
    u32 sampleSize;
    s16 lCoef[8][2];
    s16 rCoef[8][2];
    s16 lYn1;
    s16 lYn2;
    s16 rYn1;
    s16 rYn2;
} THPAudioRecordHeader;

typedef struct THPAudioDecodeInfo {
    u8* encodeData;
    u32 offsetNibbles;
    u8 predictor;
    u8 scale;
    s16 yn1;
    s16 yn2;
} THPAudioDecodeInfo;

typedef struct THPTextureSet {
    u8* ytexture;
    u8* utexture;
    u8* vtexture;
    s32 frameNumber;
} THPTextureSet;

typedef struct THPAudioBuffer {
    s16* buffer;
    s16* curPtr;
    u32 validSample;
} THPAudioBuffer;

typedef struct THPVideoInfo {
    u32 xSize;
    u32 ySize;
    u32 videoType;
} THPVideoInfo;

typedef struct THPAudioInfo {
    u32 sndChannels;
    u32 sndFrequency;
    u32 sndNumSamples;
    u32 sndNumTracks;
} THPAudioInfo;

typedef struct THPFrameCompInfo {
    u32 numComponents;
    u8 frameComp[16];
} THPFrameCompInfo;

typedef struct THPHeader {
    /* 0x00 */ char magic[4];
    /* 0x04 */ u32 version;
    /* 0x08 */ u32 bufsize;
    /* 0x0C */ u32 audioMaxSamples;
    /* 0x10 */ f32 frameRate;
    /* 0x14 */ u32 numFrames;
    /* 0x18 */ u32 firstFrameSize;
    /* 0x1C */ u32 movieDataSize;
    /* 0x20 */ u32 compInfoDataOffsets;
    /* 0x24 */ u32 offsetDataOffsets;
    /* 0x28 */ u32 movieDataOffsets;
    /* 0x2C */ u32 finalFrameDataOffsets;
} THPHeader;

#define THP_AUDIO_BUFFER_COUNT 3
#define THP_READ_BUFFER_COUNT  10
#define THP_TEXTURE_SET_COUNT  3

/**
 * @brief Decodes a THP video file.
 *
 * @param file   Pointer to the THP video file.
 * @param tileY  Pointer to the output tile for Y component.
 * @param tileU  Pointer to the output tile for U component.
 * @param tileV  Pointer to the output tile for V component.
 * @param work   Pointer to the work area.
 * @return       Error code indicating the success or failure of the decoding
 * process.
 */
s32 THPVideoDecode(void* file, void* tileY, void* tileU, void* tileV, void* work);

/**
 * @brief Initializes the THP subsystem.
 *
 * @return TRUE, unconditionally
 */
BOOL THPInit(void);

/**
 * @brief Decodes THP audio
 *
 * @param audioBuffer A pointer to the audio buffer
 * @param audioFrame A pointer to the raw, compressed audio chunk
 * @param flag Controls the output sample layout
 * @return The number of decoded samples per-channel
 */
u32 THPAudioDecode(s16* audioBuffer, u8* audioFrame, s32 flag);

#ifdef __cplusplus
}
#endif

#endif // _DOLPHIN_THP_H_