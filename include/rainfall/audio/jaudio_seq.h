#pragma once

#include <stddef.h>

#include "dolphin/types.h"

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

namespace rainfall::jaseq {

RFJASeq* create(const RFJASeqConfig* config);
void destroy(RFJASeq* seq);

int start(RFJASeq* seq, unsigned int seqOffset, unsigned int seqLength, int bankNumber);

int prefetchBank(RFJASeq* seq, int bankNumber);
void stop(RFJASeq* seq);
int isPlaying(const RFJASeq* seq);

void setVolume(RFJASeq* seq, float volume);
void setTempoScale(RFJASeq* seq, float scale);
void writePort(RFJASeq* seq, int port, unsigned short value);

int render(RFJASeq* seq, s16* out, int numStereoFrames);

int activeVoices(const RFJASeq* seq);
int notesPlayed(const RFJASeq* seq);
int notesDropped(const RFJASeq* seq);

} // namespace rainfall::jaseq

