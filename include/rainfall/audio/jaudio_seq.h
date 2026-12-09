#pragma once

#include <cstddef>

#include "dolphin/types.h"

namespace rainfall::ja {
struct Seq;
} // namespace rainfall::ja

namespace rainfall::ja {
using WaveArchiveFn = const unsigned char* (*)(void* user, const char* name, size_t* outSize);
} // namespace rainfall::ja

namespace rainfall::ja {
struct SeqConfig {
	const unsigned char* seqData;
	size_t seqSize;
	const unsigned char* bankData;
	size_t bankSize;
	rainfall::ja::WaveArchiveFn waveArchive;
	void* user;
	int sampleRate;
	int maxVoices;
	size_t waveCacheBytes;
};
} // namespace rainfall::ja

namespace rainfall::jaseq {

ja::Seq* create(const ja::SeqConfig* config);
void destroy(ja::Seq* seq);

int start(ja::Seq* seq, unsigned int seqOffset, unsigned int seqLength, int bankNumber);

int prefetchBank(ja::Seq* seq, int bankNumber);
void stop(ja::Seq* seq);
int isPlaying(const ja::Seq* seq);

void setVolume(ja::Seq* seq, float volume);
void setTempoScale(ja::Seq* seq, float scale);
void writePort(ja::Seq* seq, int port, unsigned short value);

int render(ja::Seq* seq, s16* out, int numStereoFrames);

int activeVoices(const ja::Seq* seq);
int notesPlayed(const ja::Seq* seq);
int notesDropped(const ja::Seq* seq);

} // namespace rainfall::jaseq

