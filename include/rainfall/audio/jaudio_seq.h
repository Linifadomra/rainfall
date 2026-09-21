#pragma once

#include <stddef.h>

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RFJASeq RFJASeq;

typedef const unsigned char* (*RFJAWaveArchiveFn)(void* user, const char* name, size_t* outSize);

typedef struct RFJASeqConfig {
	const unsigned char* seqData;
	size_t seqSize;
	const unsigned char* bankData;
	size_t bankSize;
	RFJAWaveArchiveFn waveArchive;
	void* user;
	int sampleRate;
	int maxVoices;
	size_t waveCacheBytes;
} RFJASeqConfig;

RFJASeq* rfJASeqCreate(const RFJASeqConfig* config);
void rfJASeqDestroy(RFJASeq* seq);

int rfJASeqStart(RFJASeq* seq, unsigned int seqOffset, unsigned int seqLength, int bankNumber);

int rfJASeqPrefetchBank(RFJASeq* seq, int bankNumber);
void rfJASeqStop(RFJASeq* seq);
int rfJASeqIsPlaying(const RFJASeq* seq);

void rfJASeqSetVolume(RFJASeq* seq, float volume);
void rfJASeqSetTempoScale(RFJASeq* seq, float scale);
void rfJASeqWritePort(RFJASeq* seq, int port, unsigned short value);

int rfJASeqRender(RFJASeq* seq, s16* out, int numStereoFrames);

int rfJASeqActiveVoices(const RFJASeq* seq);
int rfJASeqNotesPlayed(const RFJASeq* seq);
int rfJASeqNotesDropped(const RFJASeq* seq);

#ifdef __cplusplus
}
#endif
