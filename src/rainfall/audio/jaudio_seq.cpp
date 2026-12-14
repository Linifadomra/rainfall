#include "rainfall/audio/jaudio_seq.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#define RFJA_SUBFRAME_SAMPLES 80
#define RFJA_MAX_TRACKS       32
#define RFJA_MAX_CHILDREN     16
#define RFJA_STACK_DEPTH      8
#define RFJA_REG_COUNT        32
#define RFJA_MOVE_COUNT       18
#define RFJA_PORT_COUNT       16
#define RFJA_TRACK_VOICES     8
#define RFJA_DEFAULT_VOICES   48
#define RFJA_MAX_VOICES       96
#define RFJA_WAVE_CACHE_MAX   256
#define RFJA_MAX_WAVE_FRAMES  (1 << 22)

#define RFJA_MOVE_VOLUME      0
#define RFJA_MOVE_PITCH       1
#define RFJA_MOVE_FXMIX       2
#define RFJA_MOVE_PAN         3
#define RFJA_MOVE_DOLBY       4
#define RFJA_MOVE_DISTFILT    5
#define RFJA_MOVE_PAUSEVOL    16
#define RFJA_MOVE_PANDELAY    17

#define RFJA_MIXER_LEVEL (12000.0f / 32768.0f)

#if defined(__cplusplus) && __cplusplus >= 201703L
#define RFJA_FALLTHROUGH [[fallthrough]]
#else
#define RFJA_FALLTHROUGH ((void)0)
#endif

#define RFJA_FMT_ADPCM4 0
#define RFJA_FMT_ADPCM2 1
#define RFJA_FMT_PCM8   2

namespace rainfall::jaseq {
static const float kC5BasePitch[128] = {
	0.031250000f, 0.033108000f, 0.035076998f, 0.037161998f, 0.039372000f, 0.041712999f, 0.044194000f, 0.046822000f,
	0.049605999f, 0.052556000f, 0.055681000f, 0.058991998f, 0.062500000f, 0.066215999f, 0.070153996f, 0.074325000f,
	0.078745000f, 0.083426997f, 0.088388000f, 0.093644000f, 0.099212997f, 0.105112000f, 0.111362000f, 0.117984000f,
	0.125000000f, 0.132433000f, 0.140307990f, 0.148651000f, 0.157490000f, 0.166855000f, 0.176777000f, 0.187288000f,
	0.198424990f, 0.210224000f, 0.222725000f, 0.235969000f, 0.250000000f, 0.264865990f, 0.280615990f, 0.297302000f,
	0.314980000f, 0.333710000f, 0.353553000f, 0.374576990f, 0.396849990f, 0.420448000f, 0.445448990f, 0.471937000f,
	0.500000000f, 0.529731990f, 0.561231000f, 0.594604000f, 0.629961000f, 0.667420000f, 0.707107000f, 0.749153970f,
	0.793700990f, 0.840897000f, 0.890899000f, 0.943875000f, 1.000000000f, 1.059463000f, 1.122462000f, 1.189207000f,
	1.259921000f, 1.334840000f, 1.414214000f, 1.498307000f, 1.587401000f, 1.681793000f, 1.781798000f, 1.887749000f,
	2.000000000f, 2.118926000f, 2.244924000f, 2.378413900f, 2.519841900f, 2.669680000f, 2.828428000f, 2.996614900f,
	3.174803000f, 3.363585900f, 3.563596000f, 3.775497900f, 4.000000000f, 4.237853000f, 4.489849000f, 4.756828800f,
	5.039684800f, 5.339360000f, 5.656855000f, 5.993228900f, 6.349606000f, 6.727172900f, 7.127192000f, 7.550995800f,
	8.000000000f, 8.475705000f, 8.979697000f, 9.513657600f, 10.07937000f, 10.67872000f, 11.31371000f, 11.98645900f,
	12.69921100f, 13.45434600f, 14.25438300f, 15.10199300f, 16.00000000f, 16.95141000f, 17.95939400f, 19.02731500f,
	20.15873900f, 21.35744000f, 22.62742000f, 23.97291800f, 25.39842200f, 26.90869100f, 28.50876600f, 30.20398500f,
	32.00000000f, 33.90282000f, 35.91878900f, 38.05463000f, 40.31747800f, 42.71488000f, 45.25484000f, 47.94583500f,
};

static const short kAdpcmFilter[16][2] = {
	{ 0x0000, 0x0000 }, { 0x0800, 0x0000 }, { 0x0000, 0x0800 }, { 0x0400, 0x0400 },
	{ 0x1000, -0x0800 }, { 0x0E00, -0x0600 }, { 0x0C00, -0x0400 }, { 0x1200, -0x0A00 },
	{ 0x1068, -0x08C8 }, { 0x12C0, -0x08FC }, { 0x1400, -0x0C00 }, { 0x0800, -0x0800 },
	{ 0x0400, -0x0400 }, { -0x0400, 0x0400 }, { -0x0400, 0x0000 }, { -0x0800, 0x0000 },
};

static const short kAdpcmNibble[16] = { 0, 1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1 };
static const short kAdpcm2Bit[4]    = { 0, 1, -2, -1 };

static const short kForceReleaseTable[6] = { 0, 5, 0, 15, 0, 0 };
} // namespace rainfall::jaseq


namespace rainfall::ja {
struct ArgSpec {
	unsigned char count;
	unsigned short types;
};
} // namespace rainfall::ja

namespace rainfall::jaseq {
static const rainfall::ja::ArgSpec kArgList[64] = {
	{ 0, 0x0000 }, { 2, 0x0008 }, { 2, 0x0008 }, { 1, 0x0002 }, { 0, 0x0000 }, { 0, 0x0000 }, { 1, 0x0000 },
	{ 1, 0x0002 }, { 0, 0x0000 }, { 1, 0x0001 }, { 0, 0x0000 }, { 2, 0x0000 }, { 2, 0x000c }, { 1, 0x0000 },
	{ 1, 0x0000 }, { 1, 0x0003 }, { 2, 0x0005 }, { 2, 0x000c }, { 2, 0x000c }, { 2, 0x000f }, { 1, 0x0000 },
	{ 1, 0x0000 }, { 1, 0x0000 }, { 2, 0x0008 }, { 5, 0x0155 }, { 1, 0x0000 }, { 1, 0x0000 }, { 1, 0x0000 },
	{ 1, 0x0001 }, { 2, 0x0004 }, { 1, 0x0000 }, { 2, 0x0008 }, { 1, 0x0000 }, { 0, 0x0000 }, { 0, 0x0000 },
	{ 0, 0x0000 }, { 2, 0x0004 }, { 0, 0x0000 }, { 0, 0x0000 }, { 1, 0x0001 }, { 0, 0x0000 }, { 0, 0x0000 },
	{ 1, 0x0002 }, { 5, 0x0000 }, { 4, 0x0055 }, { 1, 0x0002 }, { 1, 0x0002 }, { 3, 0x0000 }, { 1, 0x0000 },
	{ 1, 0x0000 }, { 3, 0x0028 }, { 0, 0x0000 }, { 0, 0x0000 }, { 0, 0x0000 }, { 0, 0x0000 }, { 0, 0x0000 },
	{ 0, 0x0000 }, { 0, 0x0000 }, { 1, 0x0001 }, { 0, 0x0000 }, { 0, 0x0000 }, { 1, 0x0001 }, { 1, 0x0001 },
	{ 0, 0x0000 },
};

static inline unsigned short be16(const unsigned char* p) { return (unsigned short)((p[0] << 8) | p[1]); }

static inline unsigned int be32(const unsigned char* p)
{
	return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) | ((unsigned int)p[2] << 8) | (unsigned int)p[3];
}

static inline int bes16(const unsigned char* p) { return (int)(short)be16(p); }

static inline float bef32(const unsigned char* p)
{
	unsigned int bits = be32(p);
	float value;
	memcpy(&value, &bits, sizeof(value));
	return value;
}
} // namespace rainfall::jaseq


namespace rainfall::ja {
struct WaveInfo {
	unsigned char format;
	unsigned char key;
	float sampleRate;
	int srcOffset;
	int byteLength;
	int loop;
	int loopStart;
	int loopEnd;
	int sampleCount;
	short loopYN1;
	short loopYN2;
	const char* archive;
};
} // namespace rainfall::ja

namespace rainfall::ja {
struct WaveSlot {
	int wsys;
	int waveId;
	const unsigned char* header;
	const char* archive;
};
} // namespace rainfall::ja

namespace rainfall::ja {
struct OscDef {
	unsigned char mode;
	float rate;
	const unsigned char* attack;
	const unsigned char* release;
	float width;
	float vertex;
	bool valid;
};
} // namespace rainfall::ja

namespace rainfall::ja {
struct OscBuf {
	unsigned char state;
	unsigned char curveType;
	unsigned short tableIndex;
	float timeCounter;
	float value;
	float targetValue;
	float deltaRate;
	unsigned short releaseParam;
};
} // namespace rainfall::ja

namespace rainfall::ja {
struct MoveParam {
	float currentValue;
	float targetValue;
	float duration;
	float stepSize;
};
} // namespace rainfall::ja

namespace rainfall::ja {
struct Voice {
	bool active;
	int owner;
	int ownerSlot;
	unsigned int serial;

	const short* pcm;
	int pcmFrames;
	bool loop;
	int loopStart;
	int loopEnd;

	double pos;
	double step;

	float basePitch;
	float currentPitch;
	float targetPitch;
	int pitchSweepSteps;

	float baseVolume;
	float currentVolume;
	float pitchModifier;
	float volumeModifier;

	float panBase;
	float panOsc;

	rainfall::ja::OscDef osc[2];
	rainfall::ja::OscBuf oscBuf[2];
	int oscCount;

	float mgrVolume;
	float mgrPitch;
	float mgrPan;

	float gainL;
	float gainR;
	float prevGainL;
	float prevGainR;

	int note;
	int waveKey;
	bool percussive;
	int velocity;
	int releaseCountdown;
	int releaseReload;
	bool releasing;
	bool finished;
};
} // namespace rainfall::ja

namespace rainfall::ja {
struct Track {
	bool active;
	int parent;
	int children[RFJA_MAX_CHILDREN];

	unsigned int pc;
	unsigned int callStack[RFJA_STACK_DEPTH];
	unsigned short loopCounters[RFJA_STACK_DEPTH];
	int stackDepth;

	int waitTimer;
	unsigned short regs[RFJA_REG_COUNT];
	unsigned int extRegs[4];
	unsigned short ports[RFJA_PORT_COUNT];
	unsigned char portImport[RFJA_PORT_COUNT];
	unsigned char portExport[RFJA_PORT_COUNT];

	rainfall::ja::MoveParam move[RFJA_MOVE_COUNT];

	int voices[RFJA_TRACK_VOICES];
	unsigned int voiceSerial[RFJA_TRACK_VOICES];
	unsigned char activeNotes[RFJA_TRACK_VOICES];

	unsigned char noteFlags;
	unsigned char lastNote;
	unsigned char noteGateTime;
	unsigned char lastVelocity;
	unsigned int noteDuration;
	bool gateMode;
	bool notePlayed;

	signed char transpose;
	unsigned char finalTranspose;
	unsigned char timeRelationMode;
	unsigned char panCalcTypes[3];
	unsigned char parentPanCalcTypes[3];
	unsigned char muted;
	unsigned char paused;
	unsigned char pauseStatus;
	unsigned short childMuteMask;

	unsigned short timeBase;
	unsigned short tempo;
	float tempoFactor;
	float tempoAccumulator;
	bool needsTempoSync;

	unsigned char interruptEnable;
	unsigned char interruptActive;
	unsigned int interruptAddresses[8];
	unsigned int savedPc;
	int savedTimer;
	unsigned int timer;
	unsigned int maxTime;
	unsigned int timerCount;

	float ctrlVolume;
	float ctrlPitch;
	float ctrlPan;

	int trackId;
	int stepBudget;
};
} // namespace rainfall::ja

namespace rainfall::ja {
struct Seq {
	const unsigned char* seq;
	size_t seqSize;
	const unsigned char* bank;
	size_t bankSize;
	rainfall::ja::WaveArchiveFn waveArchive;
	void* user;
	int sampleRate;
	int maxVoices;
	size_t waveCacheBudget;

	const unsigned char* base;
	unsigned int baseLen;

	unsigned int ibnkOffsets[256];
	int ibnkCount;
	unsigned int wsysOffsets[256];
	int wsysCount;
	int bnkVirtToPhys[256];
	int wsysVirtToPhys[256];

	rainfall::ja::WaveSlot* waveSlots;
	int waveSlotCount;

	struct CacheEntry {
		int wsys;
		int waveId;
		const short* pcm;
		int frames;
		int loopStart;
		int loopEnd;
		bool loop;
		unsigned int lastUse;
	};
	CacheEntry cache[RFJA_WAVE_CACHE_MAX];
	int cacheCount;
	size_t cacheBytes;
	unsigned int useClock;

	rainfall::ja::Track tracks[RFJA_MAX_TRACKS];
	rainfall::ja::Voice voices[RFJA_MAX_VOICES];
	unsigned int voiceSerial;

	int rootTrack;
	int bankNumber;
	bool playing;
	float masterVolume;
	float tempoScale;
	int subframeRemaining;
	unsigned int rng;

	int notesPlayed;
	int notesDropped;

	unsigned short pendingPorts[RFJA_PORT_COUNT];
	unsigned char pendingPortSet[RFJA_PORT_COUNT];
};
} // namespace rainfall::ja

namespace rainfall::jaseq {
static inline short clamp16(int v)
{
	if (v > 32767) {
		return 32767;
	}
	if (v < -32768) {
		return -32768;
	}
	return (short)v;
}

static inline short clamp16(float v)
{
	if (v > 32767.0f) {
		return 32767;
	}
	if (v < -32768.0f) {
		return -32768;
	}
	return (short)lrintf(v);
}

static inline float clamp01(float v)
{
	if (v < 0.0f) {
		return 0.0f;
	}
	if (v > 1.0f) {
		return 1.0f;
	}
	return v;
}

static float randomSigned(rainfall::ja::Seq* s)
{
	s->rng = s->rng * 1664525u + 1013904223u;
	return ((float)((s->rng >> 8) & 0xFFFF) / 32768.0f) - 1.0f;
}

static float pitchToCent(float basePitch, float scaleFactor)
{
	float scaled = basePitch * scaleFactor;
	int index    = (int)scaled;
	float frac   = scaled - (float)index;
	if (scaled < 0.0f && frac != 0.0f) {
		frac += 1.0f;
		index -= 1;
	}
	if (frac >= 1.0f) {
		frac -= 1.0f;
		index += 1;
	}
	index += 60;
	if (index < 0) {
		index = 0;
	}
	if (index > 127) {
		index = 127;
	}
	return kC5BasePitch[index] * powf(2.0f, frac / 12.0f);
}

static float senseToOfs(const unsigned char* sense, unsigned char value)
{
	if (sense == nullptr) {
		return 1.0f;
	}
	unsigned char threshold = sense[2];
	float lo                = bef32(sense + 4);
	float hi                = bef32(sense + 8);
	if (threshold == 127 || threshold == 0) {
		return lo + (float)value * (hi - lo) / 127.0f;
	}
	if (value < threshold) {
		return lo + (1.0f - lo) * ((float)value / (float)threshold);
	}
	return 1.0f + (hi - 1.0f) * ((float)(value - threshold) / (float)(127 - threshold));
}
} // namespace rainfall::jaseq


namespace rainfall::ja {
static const unsigned char* bankPtr(Seq* s, size_t offset)
{
	if (offset == 0 || offset > s->bankSize || s->bankSize - offset < 0x40) {
		return nullptr;
	}
	return s->bank + offset;
}

static const unsigned char* bankAt(Seq* s, size_t offset, size_t need)
{
	if (offset > s->bankSize || need > s->bankSize - offset) {
		return nullptr;
	}
	return s->bank + offset;
}

static void buildWaveTable(Seq* s)
{
	int total = 0;
	for (int wi = 0; wi < s->wsysCount; wi++) {
		size_t wo = s->wsysOffsets[wi];
		if (wo == 0) {
			continue;
		}
		const unsigned char* wsys = rainfall::ja::bankAt(s, wo, 0x18);
		if (wsys == nullptr) {
			continue;
		}
		const unsigned char* wbct = rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(wsys + 0x14), 12);
		if (wbct == nullptr) {
			continue;
		}
		unsigned int sceneCount = rainfall::jaseq::be32(wbct + 8);
		if (sceneCount > 64 || rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(wsys + 0x14), 12 + (size_t)sceneCount * 4) == nullptr) {
			continue;
		}
		for (unsigned int sc = 0; sc < sceneCount; sc++) {
			const unsigned char* scene = rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(wbct + 0x0C + sc * 4), 0x18);
			if (scene == nullptr) {
				continue;
			}
			for (int ctrl = 0; ctrl < 2; ctrl++) {
				unsigned int cp = rainfall::jaseq::be32(scene + 0x0C + ctrl * 4);
				if (cp == 0) {
					continue;
				}
				const unsigned char* c = rainfall::ja::bankAt(s, wo + cp, 8);
				if (c == nullptr) {
					continue;
				}
				unsigned int count = rainfall::jaseq::be32(c + 4);
				if (count > 4096 || rainfall::ja::bankAt(s, wo + cp, 8 + (size_t)count * 4) == nullptr) {
					continue;
				}
				total += (int)count;
			}
		}
	}

	if (total <= 0) {
		return;
	}
	s->waveSlots = (WaveSlot*)calloc((size_t)total, sizeof(WaveSlot));
	if (s->waveSlots == nullptr) {
		return;
	}

	int written = 0;
	for (int wi = 0; wi < s->wsysCount; wi++) {
		size_t wo = s->wsysOffsets[wi];
		if (wo == 0) {
			continue;
		}
		const unsigned char* wsys = rainfall::ja::bankAt(s, wo, 0x18);
		if (wsys == nullptr) {
			continue;
		}
		const unsigned char* winf = rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(wsys + 0x10), 8);
		const unsigned char* wbct = rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(wsys + 0x14), 12);
		if (winf == nullptr || wbct == nullptr) {
			continue;
		}

		unsigned int groupCount = rainfall::jaseq::be32(winf + 4);
		unsigned int sceneCount = rainfall::jaseq::be32(wbct + 8);
		if (groupCount > 64 || sceneCount > 64) {
			continue;
		}
		if (rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(wsys + 0x10), 8 + (size_t)groupCount * 4) == nullptr) {
			continue;
		}
		if (rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(wsys + 0x14), 12 + (size_t)sceneCount * 4) == nullptr) {
			continue;
		}

		for (unsigned int sc = 0; sc < sceneCount && sc < groupCount; sc++) {
			const unsigned char* group = rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(winf + 8 + sc * 4), 0x78);
			const unsigned char* scene = rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(wbct + 0x0C + sc * 4), 0x18);
			if (group == nullptr || scene == nullptr) {
				continue;
			}
			const char* archive    = (const char*)group;
			unsigned int waveCount = rainfall::jaseq::be32(group + 0x70);
			if (memchr(group, 0, 0x40) == nullptr) {
				continue;
			}
			if (waveCount > 4096 || rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(winf + 8 + sc * 4), 0x74 + (size_t)waveCount * 4) == nullptr) {
				continue;
			}

			for (int ctrl = 0; ctrl < 2; ctrl++) {
				unsigned int cp = rainfall::jaseq::be32(scene + 0x0C + ctrl * 4);
				if (cp == 0) {
					continue;
				}
				const unsigned char* c = rainfall::ja::bankAt(s, wo + cp, 8);
				if (c == nullptr) {
					continue;
				}
				unsigned int count = rainfall::jaseq::be32(c + 4);
				if (count > 4096 || rainfall::ja::bankAt(s, wo + cp, 8 + (size_t)count * 4) == nullptr) {
					continue;
				}
				for (unsigned int j = 0; j < count && j < waveCount; j++) {
					const unsigned char* wid = rainfall::ja::bankAt(s, wo + rainfall::jaseq::be32(c + 8 + j * 4), 4);
					if (wid == nullptr) {
						continue;
					}
					int waveId = (int)(rainfall::jaseq::be32(wid) & 0xFFFF);

					bool exists = false;
					for (int k = 0; k < written; k++) {
						if (s->waveSlots[k].wsys == wi && s->waveSlots[k].waveId == waveId) {
							exists = true;
							break;
						}
					}
					if (exists || written >= total) {
						continue;
					}

					unsigned int headerOff     = rainfall::jaseq::be32(group + 0x74 + j * 4);
					const unsigned char* whead = headerOff ? rainfall::ja::bankAt(s, wo + headerOff, 0x24) : nullptr;
					if (whead == nullptr) {
						continue;
					}
					s->waveSlots[written].wsys    = wi;
					s->waveSlots[written].waveId  = waveId;
					s->waveSlots[written].header  = whead;
					s->waveSlots[written].archive = archive;
					written++;
				}
			}
		}
	}
	s->waveSlotCount = written;
}

static int resolveWsys(Seq* s, int wsysVirtual, int physBank)
{
	if (wsysVirtual == -1 || wsysVirtual == 0xFFFF) {
		return physBank;
	}
	if (wsysVirtual < 0 || wsysVirtual > 255) {
		return -1;
	}
	return s->wsysVirtToPhys[wsysVirtual];
}

static bool findWave(Seq* s, int phys, int waveId, WaveInfo* out)
{
	if (phys < 0) {
		return false;
	}
	for (int i = 0; i < s->waveSlotCount; i++) {
		if (s->waveSlots[i].wsys != phys || s->waveSlots[i].waveId != waveId) {
			continue;
		}
		const unsigned char* h = s->waveSlots[i].header;
		out->format            = h[1];
		out->key               = h[2];
		out->sampleRate        = rainfall::jaseq::bef32(h + 4);
		out->srcOffset         = (int)rainfall::jaseq::be32(h + 8);
		out->byteLength        = (int)rainfall::jaseq::be32(h + 0x0C);
		out->loop              = (int)rainfall::jaseq::be32(h + 0x10);
		out->loopStart         = (int)rainfall::jaseq::be32(h + 0x14);
		out->loopEnd           = (int)rainfall::jaseq::be32(h + 0x18);
		out->sampleCount       = (int)rainfall::jaseq::be32(h + 0x1C);
		out->loopYN1           = (short)rainfall::jaseq::be16(h + 0x20);
		out->loopYN2           = (short)rainfall::jaseq::be16(h + 0x22);
		out->archive           = s->waveSlots[i].archive;
		return true;
	}
	return false;
}

static short* decodeWave(Seq* s, const WaveInfo& w, int* outFrames)
{
	size_t archiveSize        = 0;
	const unsigned char* data = s->waveArchive ? s->waveArchive(s->user, w.archive, &archiveSize) : nullptr;
	if (data == nullptr || archiveSize == 0) {
		return nullptr;
	}
	if (w.srcOffset < 0 || (size_t)w.srcOffset >= archiveSize || w.byteLength <= 0) {
		return nullptr;
	}
	size_t available = archiveSize - (size_t)w.srcOffset;
	size_t needed    = (size_t)w.byteLength;
	if (needed > available) {
		needed = available;
	}

	unsigned int blockBytes   = 9;
	unsigned int blockSamples = 16;
	if (w.format == RFJA_FMT_ADPCM2) {
		blockBytes = 5;
	} else if (w.format == RFJA_FMT_PCM8) {
		blockBytes   = 1;
		blockSamples = 1;
	} else if (w.format != RFJA_FMT_ADPCM4) {
		return nullptr;
	}

	unsigned int blocks = (unsigned int)(needed / blockBytes);
	if (blocks == 0) {
		return nullptr;
	}
	unsigned int count = blocks * blockSamples;
	if (w.sampleCount > 0 && count > (unsigned int)w.sampleCount) {
		count = (unsigned int)w.sampleCount;
	}
	if (count == 0 || count > RFJA_MAX_WAVE_FRAMES) {
		return nullptr;
	}

	short* pcm = (short*)malloc((size_t)count * sizeof(short));
	if (pcm == nullptr) {
		return nullptr;
	}

	const unsigned char* src = data + w.srcOffset;
	unsigned int written     = 0;

	if (w.format == RFJA_FMT_PCM8) {
		while (written < count) {
			pcm[written] = (short)((int)(signed char)src[written] * 256);
			written++;
		}
	} else {
		int bits    = (w.format == RFJA_FMT_ADPCM4) ? 4 : 2;
		int perByte = 8 / bits;
		int mask    = (1 << bits) - 1;
		int yn1 = 0, yn2 = 0;
		while (written < count) {
			unsigned char header = *src++;
			int scale            = (header >> 4) & 0xF;
			int coef1            = rainfall::jaseq::kAdpcmFilter[header & 0xF][0];
			int coef2            = rainfall::jaseq::kAdpcmFilter[header & 0xF][1];
			for (unsigned int i = 0; i < blockBytes - 1 && written < count; i++) {
				unsigned char byte = *src++;
				for (int part = 0; part < perByte && written < count; part++) {
					int shift = 8 - bits * (part + 1);
					int code  = (byte >> shift) & mask;
					int step  = (bits == 4) ? rainfall::jaseq::kAdpcmNibble[code] : rainfall::jaseq::kAdpcm2Bit[code];
					int amt   = scale + (4 - bits);
					int delta = (step >= 0) ? (step << amt) : -((-step) << amt);
					int value = delta + ((coef1 * yn1 + coef2 * yn2) >> 11);
					short out = rainfall::jaseq::clamp16(value);
					pcm[written++] = out;
					yn2 = yn1;
					yn1 = out;
				}
			}
		}
	}

	*outFrames = (int)written;
	return pcm;
}

static Seq::CacheEntry* getWave(Seq* s, int phys, int waveId, const WaveInfo& w)
{
	for (int i = 0; i < s->cacheCount; i++) {
		if (s->cache[i].wsys == phys && s->cache[i].waveId == waveId) {
			s->cache[i].lastUse = ++s->useClock;
			return &s->cache[i];
		}
	}

	int frames = 0;
	short* pcm = rainfall::ja::decodeWave(s, w, &frames);
	if (pcm == nullptr || frames <= 0) {
		free(pcm);
		return nullptr;
	}

	while (s->cacheCount > 0
	       && (s->cacheCount >= RFJA_WAVE_CACHE_MAX
	           || s->cacheBytes + (size_t)frames * sizeof(short) > s->waveCacheBudget)) {
		int oldest           = 0;
		unsigned int oldUse  = 0xFFFFFFFFu;
		bool foundEvictable  = false;
		for (int i = 0; i < s->cacheCount; i++) {
			bool inUse = false;
			for (int v = 0; v < s->maxVoices; v++) {
				if (s->voices[v].active && s->voices[v].pcm == s->cache[i].pcm) {
					inUse = true;
					break;
				}
			}
			if (inUse) {
				continue;
			}
			if (s->cache[i].lastUse < oldUse) {
				oldUse         = s->cache[i].lastUse;
				oldest         = i;
				foundEvictable = true;
			}
		}
		if (!foundEvictable) {
			break;
		}
		s->cacheBytes -= (size_t)s->cache[oldest].frames * sizeof(short);
		free((void*)s->cache[oldest].pcm);
		memmove(&s->cache[oldest], &s->cache[oldest + 1],
		        sizeof(Seq::CacheEntry) * (size_t)(s->cacheCount - oldest - 1));
		s->cacheCount--;
	}

	if (s->cacheCount >= RFJA_WAVE_CACHE_MAX) {
		free(pcm);
		return nullptr;
	}

	Seq::CacheEntry& e = s->cache[s->cacheCount++];
	e.wsys                 = phys;
	e.waveId               = waveId;
	e.pcm                  = pcm;
	e.frames               = frames;
	e.loop                 = w.loop != 0;
	e.loopStart            = w.loopStart;
	e.loopEnd              = (w.loopEnd > 0 && w.loopEnd <= frames) ? w.loopEnd : frames;
	if (e.loopStart < 0 || e.loopStart >= frames) {
		e.loopStart = 0;
	}
	e.lastUse = ++s->useClock;
	s->cacheBytes += (size_t)frames * sizeof(short);
	return &e;
}

static void loadOsc(Seq* s, unsigned int ibnkBase, unsigned int oscOffset, OscDef* out)
{
	out->valid = false;
	if (oscOffset == 0) {
		return;
	}
	const unsigned char* o = rainfall::ja::bankPtr(s, ibnkBase + oscOffset);
	if (o == nullptr) {
		return;
	}
	out->mode        = o[0];
	out->rate        = rainfall::jaseq::bef32(o + 4);
	unsigned int atk = rainfall::jaseq::be32(o + 8);
	unsigned int rel = rainfall::jaseq::be32(o + 0x0C);
	out->attack      = atk ? rainfall::ja::bankPtr(s, ibnkBase + atk) : nullptr;
	out->release     = rel ? rainfall::ja::bankPtr(s, ibnkBase + rel) : nullptr;
	out->width       = rainfall::jaseq::bef32(o + 0x10);
	out->vertex      = rainfall::jaseq::bef32(o + 0x14);
	out->valid       = true;
}

static float oscToOfs(const OscDef* osc, OscBuf* buf)
{
	if (osc == nullptr || !osc->valid) {
		buf->value = 1.0f;
		return 1.0f;
	}

	if (buf->state == 4) {
		if (osc->attack != osc->release) {
			buf->tableIndex  = 0;
			buf->timeCounter = 0.0f;
			buf->targetValue = buf->value;
		}
		if (osc->release == nullptr && buf->releaseParam == 0) {
			buf->releaseParam = 0x10;
		}
		if (buf->releaseParam) {
			buf->state     = 8;
			buf->curveType = (unsigned char)((buf->releaseParam >> 14) & 3);
			float x        = (float)(buf->releaseParam & 0x3FFF) * (1.0f / 600.0f) * 400.35625f;
			buf->timeCounter = x < 1.0f ? 1.0f : x;
			buf->targetValue = 0.0f;
			buf->deltaRate   = (buf->targetValue - buf->value) / buf->timeCounter;
		} else {
			buf->state = 5;
		}
	}

	if (buf->state == 6) {
		buf->tableIndex  = 0;
		buf->timeCounter = 0.0f;
		buf->targetValue = buf->value;
		buf->state       = 7;
	}

	const unsigned char* table;
	const short* forced = nullptr;
	if (buf->state == 5) {
		table = osc->release;
	} else if (buf->state == 7) {
		table  = nullptr;
		forced = rainfall::jaseq::kForceReleaseTable;
	} else {
		table = osc->attack;
	}

	if (table == nullptr && forced == nullptr && buf->state != 8) {
		buf->value = 1.0f;
		return 1.0f;
	}
	if (buf->state == 0) {
		return 0.0f;
	}
	if (buf->state == 3) {
		return buf->value * osc->width + osc->vertex;
	}

	float sub;
	if (buf->state == 1) {
		buf->state        = 2;
		buf->tableIndex   = 0;
		buf->timeCounter  = 0.0f;
		buf->targetValue  = 0.0f;
		buf->releaseParam = 0;
		sub               = osc->rate;
	} else {
		sub = osc->rate;
	}
	if (buf->state == 7) {
		sub = 1.0f;
	}
	buf->timeCounter -= sub;

	int guard = 0;
	while (buf->timeCounter <= 0.0f && guard++ < 64) {
		buf->value = buf->targetValue;
		if (buf->state == 8) {
			buf->state = 0;
			break;
		}
		int val0, val1, val2;
		if (forced != nullptr) {
			int off = buf->tableIndex * 3;
			if (off + 2 >= 6) {
				buf->state = 0;
				break;
			}
			val0 = forced[off + 0];
			val1 = forced[off + 1];
			val2 = forced[off + 2];
		} else {
			const unsigned char* e = table + (size_t)buf->tableIndex * 6;
			val0                   = rainfall::jaseq::bes16(e + 0);
			val1                   = rainfall::jaseq::bes16(e + 2);
			val2                   = rainfall::jaseq::bes16(e + 4);
		}

		if (val0 == 0x0D) {
			buf->tableIndex = (unsigned short)val2;
			continue;
		}
		if (val0 == 0x0F) {
			buf->state = 0;
			break;
		}
		if (val0 == 0x0E) {
			buf->state = 3;
			return buf->value * osc->width + osc->vertex;
		}
		buf->curveType = (unsigned char)val0;

		if (val1 == 0) {
			buf->targetValue = (float)val2 / 32768.0f;
			buf->tableIndex++;
		} else {
			float x          = (float)(unsigned short)val1 * (1.0f / 600.0f) * 400.35625f;
			buf->timeCounter = x;
			buf->targetValue = (float)val2 / 32768.0f;
			buf->deltaRate   = (buf->targetValue - buf->value) / buf->timeCounter;
			buf->tableIndex++;
		}
	}

	float calc = -(buf->deltaRate * buf->timeCounter - buf->targetValue);
	buf->value = calc;

	if (buf->curveType == 1) {
		calc = (calc > 0.0f) ? calc * calc : -calc * calc;
	} else if (buf->curveType == 2) {
		calc = (calc > 0.0f) ? sqrtf(calc) : -sqrtf(-calc);
	}
	return calc * osc->width + osc->vertex;
}

static void applyEffect(Voice* v, unsigned char id, float value)
{
	switch (id) {
	case 1:
		v->currentVolume *= value;
		break;
	case 2:
		v->currentPitch *= value;
		break;
	case 3:
		v->panOsc = value;
		break;
	default:
		break;
	}
}

static void applyOscEffect(Voice* v, unsigned char id, float value)
{
	switch (id) {
	case 1:
		v->volumeModifier *= value;
		break;
	case 2:
		v->pitchModifier *= value;
		break;
	case 3:
		v->panOsc = value;
		break;
	default:
		break;
	}
}

static int allocVoice(Seq* s)
{
	for (int i = 0; i < s->maxVoices; i++) {
		if (!s->voices[i].active) {
			return i;
		}
	}

	int best      = -1;
	float bestKey = 1e30f;
	for (int i = 0; i < s->maxVoices; i++) {
		Voice& v = s->voices[i];
		float key = v.currentVolume * v.volumeModifier;
		if (v.releasing) {
			key -= 10.0f;
		}
		if (key < bestKey) {
			bestKey = key;
			best    = i;
		}
	}
	if (best >= 0) {
		Voice& v = s->voices[best];
		if (v.owner >= 0 && v.ownerSlot >= 0 && s->tracks[v.owner].voices[v.ownerSlot] == best) {
			s->tracks[v.owner].voices[v.ownerSlot] = -1;
		}
		v.active = false;
	}
	return best;
}

static void voiceRelease(Seq* s, int voiceIndex)
{
	if (voiceIndex < 0 || voiceIndex >= s->maxVoices) {
		return;
	}
	Voice& v = s->voices[voiceIndex];
	if (!v.active) {
		return;
	}
	bool any = false;
	for (int i = 0; i < 2; i++) {
		if (v.osc[i].valid && v.oscBuf[i].state != 6 && v.oscBuf[i].state != 7 && v.oscBuf[i].state != 8) {
			v.oscBuf[i].state = 4;
			any               = true;
		}
	}
	v.releasing        = true;
	v.releaseCountdown = -1;
	v.releaseReload    = -1;
	if (!any) {
		v.active   = false;
		v.finished = true;
		if (v.owner >= 0 && v.ownerSlot >= 0 && s->tracks[v.owner].voices[v.ownerSlot] == voiceIndex) {
			s->tracks[v.owner].voices[v.ownerSlot] = -1;
		}
	}
}

static void trackNoteOff(Seq* s, Track* t, int slot, int releaseTime)
{
	if (slot < 0 || slot >= RFJA_TRACK_VOICES) {
		return;
	}
	int vi = t->voices[slot];
	if (vi < 0) {
		return;
	}
	Voice& v = s->voices[vi];
	if (v.active && v.serial == t->voiceSerial[slot]) {
		if (releaseTime > 0) {
			v.oscBuf[0].releaseParam = (unsigned short)releaseTime;
		}
		rainfall::ja::voiceRelease(s, vi);
	}
	t->voices[slot]      = -1;
	t->voiceSerial[slot] = 0;
}

static bool checkNoteStop(Seq* s, Track* t, int slot)
{
	int vi = t->voices[slot];
	if (vi < 0) {
		return true;
	}
	Voice& v = s->voices[vi];
	if (!v.active || v.serial != t->voiceSerial[slot]) {
		t->voices[slot]      = -1;
		t->voiceSerial[slot] = 0;
		return true;
	}
	return false;
}

static unsigned int readReg(Seq* s, Track* t, unsigned char idx);

static unsigned int readReg32(Seq* s, Track* t, unsigned char idx)
{
	if (idx >= 40 && idx <= 43) {
		int lo = 16 + 2 * (idx - 40);
		return ((unsigned int)t->regs[lo] << 16) | (unsigned int)t->regs[lo + 1];
	}
	if (idx == 35) {
		return (rainfall::ja::readReg(s, t, 4) << 16) | rainfall::ja::readReg(s, t, 5);
	}
	return rainfall::ja::readReg(s, t, idx);
}

static unsigned int readReg(Seq* s, Track* t, unsigned char idx)
{
	unsigned int result;
	switch (idx) {
	case 0x20:
	case 0x21:
		result = t->regs[6];
		break;
	case 0x22:
		result = (rainfall::ja::readReg(s, t, 0) << 8) | rainfall::ja::readReg(s, t, 1);
		break;
	case 0x2C: {
		result = 0;
		for (int i = 15; i >= 0; i--) {
			result <<= 1;
			int c = t->children[i];
			if (c >= 0 && s->tracks[c].active) {
				result |= 1;
			}
		}
		break;
	}
	case 0x2D: {
		result = 0;
		for (int i = 7; i >= 0; i--) {
			result <<= 1;
			result |= rainfall::ja::checkNoteStop(s, t, i) ? 1u : 0u;
		}
		break;
	}
	case 0x30:
		result = (t->stackDepth == 0) ? 0 : t->loopCounters[t->stackDepth - 1];
		break;
	default:
		result = (idx < RFJA_REG_COUNT) ? t->regs[idx] : 0;
		break;
	}
	switch (idx) {
	case 0x00:
	case 0x01:
	case 0x02:
	case 0x21:
		result &= 0xFF;
		break;
	case 0x20:
		result >>= 8;
		break;
	default:
		break;
	}
	return result & 0xFFFF;
}
} // namespace rainfall::ja


namespace rainfall::jaseq {
static unsigned short extend8to16(unsigned short v) { return (v & 0x80) ? (unsigned short)(v + 0xFF00) : v; }
} // namespace rainfall::jaseq


namespace rainfall::ja {
static void writeReg(Seq* s, Track* t, unsigned char idx, unsigned short value)
{
	(void)s;
	switch (idx) {
	case 0:
	case 1:
	case 2:
		value &= 0xFF;
		break;
	case 32:
	case 33:
		return;
	case 34:
		rainfall::ja::writeReg(s, t, 0, (unsigned short)(value >> 8));
		value &= 0xFF;
		idx = 1;
		break;
	default:
		break;
	}
	if (idx < RFJA_REG_COUNT) {
		t->regs[idx] = value;
	}
}

static unsigned int exchangeReg(Seq* s, Track* t, unsigned char reg)
{
	if (reg < 64) {
		return rainfall::ja::readReg32(s, t, reg);
	}
	unsigned char port = (unsigned char)(reg - 64);
	return (port < RFJA_PORT_COUNT) ? t->ports[port] : 0;
}

static unsigned char readByte(Seq* s, Track* t)
{
	if (t->pc >= s->baseLen) {
		t->pc = s->baseLen;
		return 0xFF;
	}
	return s->base[t->pc++];
}

static unsigned short readWord(Seq* s, Track* t)
{
	unsigned short v = (unsigned short)(rainfall::ja::readByte(s, t) << 8);
	v |= rainfall::ja::readByte(s, t);
	return v;
}

static unsigned int read24(Seq* s, Track* t)
{
	unsigned int v = (unsigned int)rainfall::ja::readByte(s, t) << 16;
	v |= (unsigned int)rainfall::ja::readByte(s, t) << 8;
	v |= (unsigned int)rainfall::ja::readByte(s, t);
	return v;
}

static unsigned char readByteAt(Seq* s, unsigned int ofs)
{
	return (ofs < s->baseLen) ? s->base[ofs] : 0;
}

static unsigned int read24At(Seq* s, unsigned int ofs)
{
	return ((unsigned int)rainfall::ja::readByteAt(s, ofs) << 16) | ((unsigned int)rainfall::ja::readByteAt(s, ofs + 1) << 8)
	       | (unsigned int)rainfall::ja::readByteAt(s, ofs + 2);
}

static unsigned int loadTbl(Seq* s, unsigned int ofs, unsigned int idx, unsigned int size)
{
	switch (size) {
	case 4:
		return rainfall::ja::readByteAt(s, ofs + idx);
	case 5:
		return ((unsigned int)rainfall::ja::readByteAt(s, ofs + idx * 2) << 8) | rainfall::ja::readByteAt(s, ofs + idx * 2 + 1);
	case 6:
		return rainfall::ja::read24At(s, ofs + idx * 3);
	case 7:
		idx *= 4;
		RFJA_FALLTHROUGH;
	case 8:
		return ((unsigned int)rainfall::ja::readByteAt(s, ofs + idx) << 24) | ((unsigned int)rainfall::ja::readByteAt(s, ofs + idx + 1) << 16)
		       | ((unsigned int)rainfall::ja::readByteAt(s, ofs + idx + 2) << 8) | rainfall::ja::readByteAt(s, ofs + idx + 3);
	default:
		return 0;
	}
}

static bool conditionCheck(Seq* s, Track* t, unsigned char cond)
{
	unsigned int v = rainfall::ja::readReg(s, t, 3);
	switch (cond & 0x0F) {
	case 0:
		return true;
	case 1:
		return v == 0;
	case 2:
		return v != 0;
	case 3:
		return v == 1;
	case 4:
		return v >= 0x8000;
	case 5:
		return v < 0x8000;
	default:
		return false;
	}
}

static void updateTempo(Seq* s, int trackIndex)
{
	Track& t = s->tracks[trackIndex];
	if (t.parent < 0) {
		float rate  = (float)s->sampleRate;
		t.tempoFactor = (float)t.timeBase * (float)t.tempo * (float)RFJA_SUBFRAME_SAMPLES / (rate * 60.0f);
		t.tempoFactor *= s->tempoScale;
	} else {
		t.tempoFactor = s->tracks[t.parent].tempoFactor;
		t.timeBase    = s->tracks[t.parent].timeBase;
	}
	for (int i = 0; i < RFJA_MAX_CHILDREN; i++) {
		int c = t.children[i];
		if (c >= 0 && s->tracks[c].active) {
			rainfall::ja::updateTempo(s, c);
		}
	}
}

static int seqTimeToDspTime(Track* t, int duration, unsigned char gate)
{
	float dsp = (float)duration * (float)gate / 100.0f;
	if (t->timeRelationMode == 1) {
		if (t->tempoFactor > 0.0f) {
			dsp /= t->tempoFactor;
		}
	} else {
		dsp = dsp * 120.0f / (float)(t->timeBase ? t->timeBase : 120);
	}
	return (int)dsp;
}

static void trackInit(Seq* s, int index, int parent, unsigned int pc, int trackId)
{
	Track& t = s->tracks[index];
	memset(&t, 0, sizeof(t));
	t.active  = true;
	t.parent  = parent;
	t.pc      = pc;
	t.trackId = trackId;

	for (int i = 0; i < RFJA_MAX_CHILDREN; i++) {
		t.children[i] = -1;
	}
	for (int i = 0; i < RFJA_TRACK_VOICES; i++) {
		t.voices[i]      = -1;
		t.activeNotes[i] = 0xFF;
	}
	for (int i = 0; i < RFJA_MOVE_COUNT; i++) {
		t.move[i].currentValue = 1.0f;
		t.move[i].targetValue  = 1.0f;
		t.move[i].duration     = 0.0f;
		t.move[i].stepSize     = 0.0f;
	}
	t.move[RFJA_MOVE_PITCH].currentValue = 0.0f;
	t.move[RFJA_MOVE_PITCH].targetValue  = 0.0f;
	t.move[RFJA_MOVE_PAN].currentValue   = 0.5f;
	t.move[RFJA_MOVE_PAN].targetValue    = 0.5f;
	t.move[RFJA_MOVE_FXMIX].currentValue = 0.0f;
	t.move[RFJA_MOVE_FXMIX].targetValue  = 0.0f;
	t.move[RFJA_MOVE_DOLBY].currentValue = 0.0f;
	t.move[RFJA_MOVE_DOLBY].targetValue  = 0.0f;
	t.move[RFJA_MOVE_PAUSEVOL].currentValue = 0.5f;
	t.move[RFJA_MOVE_PAUSEVOL].targetValue  = 0.5f;
	t.move[RFJA_MOVE_PANDELAY].currentValue = 0.0f;
	t.move[RFJA_MOVE_PANDELAY].targetValue  = 0.0f;

	if (parent >= 0) {
		Track& p = s->tracks[parent];
		t.regs[6]  = p.regs[6];
		t.regs[7]  = p.regs[7];
		t.regs[13] = p.regs[13];
		for (int i = 0; i < 3; i++) {
			t.panCalcTypes[i]       = p.panCalcTypes[i];
			t.parentPanCalcTypes[i] = p.parentPanCalcTypes[i];
		}
		t.timeBase         = p.timeBase;
		t.tempo            = p.tempo;
		t.tempoFactor      = p.tempoFactor;
		t.pauseStatus      = p.pauseStatus;
		t.timeRelationMode = p.timeRelationMode;
	} else {
		t.regs[6]  = 0x00F0;
		t.regs[7]  = 0x000C;
		t.regs[13] = 0x0040;
		for (int i = 0; i < 3; i++) {
			t.panCalcTypes[i]       = 2;
			t.parentPanCalcTypes[i] = 2;
		}
		t.timeBase = 120;
		t.tempo    = 120;
	}

	t.ctrlVolume = 1.0f;
	t.ctrlPitch  = 1.0f;
	t.ctrlPan    = 0.5f;
	t.waitTimer  = 0;
}

static void closeTrack(Seq* s, int index)
{
	if (index < 0 || index >= RFJA_MAX_TRACKS || !s->tracks[index].active) {
		return;
	}
	Track& t = s->tracks[index];
	for (int i = 0; i < RFJA_TRACK_VOICES; i++) {
		rainfall::ja::trackNoteOff(s, &t, i, 0);
	}
	for (int i = 0; i < RFJA_MAX_CHILDREN; i++) {
		if (t.children[i] >= 0) {
			rainfall::ja::closeTrack(s, t.children[i]);
			t.children[i] = -1;
		}
	}
	t.active = false;
}

static int openTrack(Seq* s, int parentIndex, unsigned int slot, unsigned int address)
{
	Track& parent = s->tracks[parentIndex];
	unsigned int childIndex = slot & 0x0F;
	if (parent.children[childIndex] >= 0) {
		rainfall::ja::closeTrack(s, parent.children[childIndex]);
		parent.children[childIndex] = -1;
	}
	for (int i = 0; i < RFJA_MAX_TRACKS; i++) {
		if (!s->tracks[i].active) {
			rainfall::ja::trackInit(s, i, parentIndex, address, (int)childIndex);
			parent.children[childIndex] = i;
			return i;
		}
	}
	return -1;
}

static void writeTimeParam(Seq* s, Track* t, unsigned char control)
{
	int duration          = 0;
	unsigned char pindex  = rainfall::ja::readByte(s, t);
	short target          = 0;

	switch (control & 0x0C) {
	case 0x00: {
		unsigned char r = rainfall::ja::readByte(s, t);
		target          = (short)((r < RFJA_REG_COUNT) ? t->regs[r] : 0);
		break;
	}
	case 0x04:
		target = (short)rainfall::ja::readByte(s, t);
		break;
	case 0x08:
		target = (short)(rainfall::ja::readByte(s, t) << 8);
		break;
	default:
		target = (short)rainfall::ja::readWord(s, t);
		break;
	}

	switch (control & 0x03) {
	case 0:
		duration = -1;
		break;
	case 1: {
		unsigned char r = rainfall::ja::readByte(s, t);
		duration        = (r < RFJA_REG_COUNT) ? t->regs[r] : 0;
		break;
	}
	case 2:
		duration = rainfall::ja::readByte(s, t);
		break;
	default:
		duration = rainfall::ja::readWord(s, t);
		break;
	}

	if (pindex >= RFJA_MOVE_COUNT) {
		return;
	}
	MoveParam& p  = t->move[pindex];
	p.targetValue = (float)target / 32768.0f;
	if (duration >= 0) {
		p.duration = (float)duration;
	}
	if (p.duration <= 0.0f) {
		p.currentValue = p.targetValue;
		p.stepSize     = 0.0f;
		p.duration     = 1.0f;
	} else {
		p.stepSize = (p.targetValue - p.currentValue) / p.duration;
	}
}

static void writeRegParam(Seq* s, Track* t, unsigned char param)
{
	unsigned int r26 = param & 0x0C;
	unsigned int r25 = param & 0x03;
	unsigned int tblSize = 0;
	unsigned int tblBase = 0;

	if ((param & 0x0F) == 0x0B) {
		r26 = 0;
		r25 = 0x0B;
	}
	if ((param & 0x0F) == 0x0A) {
		unsigned char p2 = rainfall::ja::readByte(s, t);
		r26              = p2 & 0x0C;
		r25              = 0x0A;
		tblSize          = (unsigned int)(p2 >> 4) + 4;
	}
	if ((param & 0x0F) == 0x09) {
		unsigned char p2 = rainfall::ja::readByte(s, t);
		r26              = p2 & 0x0C;
		r25              = p2 & 0xF0;
		if (r26 == 8) {
			r26 = 0x10;
		}
	}

	unsigned char dest = rainfall::ja::readByte(s, t);
	if (r25 == 0x0A) {
		tblBase = rainfall::ja::readReg32(s, t, rainfall::ja::readByte(s, t));
	}

	short value = 0;
	switch (r26) {
	case 0:
		value = (short)rainfall::ja::readReg(s, t, rainfall::ja::readByte(s, t));
		break;
	case 4:
		value = (short)rainfall::ja::readByte(s, t);
		break;
	case 8:
		value = (short)(rainfall::ja::readByte(s, t) << 8);
		break;
	case 12:
		value = (short)rainfall::ja::readWord(s, t);
		break;
	default:
		value = -1;
		break;
	}

	short old = (short)rainfall::ja::readReg(s, t, dest);
	switch (r25) {
	case 0x00:
		break;
	case 0x01:
		if (r26 == 4) {
			value = (short)rainfall::jaseq::extend8to16((unsigned short)value);
		}
		value = (short)(old + value);
		break;
	case 0x02:
		rainfall::ja::writeReg(s, t, 4, (unsigned short)(((unsigned int)(old * value)) >> 16));
		rainfall::ja::writeReg(s, t, 5, (unsigned short)(old * value));
		return;
	case 0x03:
		t->regs[3] = (unsigned short)(old - value);
		return;
	case 0x0B:
		value = (short)(old - value);
		break;
	case 0x10:
		if (r26 == 4) {
			value = (short)rainfall::jaseq::extend8to16((unsigned short)value);
		}
		value = (value < 0) ? (short)((unsigned short)old >> -value) : (short)((unsigned short)old << value);
		break;
	case 0x20:
		if (r26 == 4) {
			value = (short)rainfall::jaseq::extend8to16((unsigned short)value);
		}
		value = (value < 0) ? (short)(old >> -value) : (short)(old << value);
		break;
	case 0x30:
		value = (short)(old & value);
		break;
	case 0x40:
		value = (short)(old | value);
		break;
	case 0x50:
		value = (short)(old ^ value);
		break;
	case 0x60:
		value = (short)(-old);
		break;
	case 0x90: {
		s->rng = s->rng * 1664525u + 1013904223u;
		unsigned short m = (unsigned short)value;
		value            = m ? (short)((s->rng >> 8) % m) : 0;
		break;
	}
	case 0x0A:
		value = (short)rainfall::ja::loadTbl(s, tblBase, (unsigned short)value, tblSize);
		break;
	default:
		break;
	}

	switch (dest) {
	case 0x21:
		dest  = 6;
		value = (short)((t->regs[6] & 0xFF00) | ((unsigned short)value & 0x00FF));
		break;
	case 0x20:
		dest  = 6;
		value = (short)((t->regs[6] & 0x00FF) | ((unsigned short)value << 8));
		break;
	case 0x2E:
		dest  = 0x0D;
		value = (short)((t->regs[13] & 0xFF00) | ((unsigned short)value & 0x00FF));
		break;
	case 0x2F:
		dest  = 0x0D;
		value = (short)((t->regs[13] & 0x00FF) | ((unsigned short)value << 8));
		break;
	case 0x22:
		rainfall::ja::writeReg(s, t, 0, (unsigned short)((unsigned short)value >> 8));
		value = (short)((unsigned short)value & 0xFF);
		dest  = 1;
		break;
	case 0x28:
	case 0x29:
	case 0x2A:
	case 0x2B: {
		int lo        = 16 + 2 * (dest - 0x28);
		t->regs[lo]     = (unsigned short)(tblBase >> 16);
		t->regs[lo + 1] = (unsigned short)tblBase;
		return;
	}
	default:
		if (dest <= 2) {
			value = (short)((unsigned short)value & 0xFF);
		}
		break;
	}

	if (dest < RFJA_REG_COUNT) {
		t->regs[dest] = (unsigned short)value;
	}
}

static float voicePan(const Voice* v, const Track* t)
{
	float panL = (float)t->regs[8];
	float panR = (float)t->regs[9];
	float panC = (float)t->regs[10];
	float sum  = panL + panR + panC;
	if (sum <= 0.0f) {
		panL = 0.0f;
		panR = 1.0f;
		panC = 1.0f;
		sum  = 2.0f;
	}
	float pan = v->panBase * (panL / sum) + v->panOsc * (panR / sum) + v->mgrPan * (panC / sum);
	return rainfall::jaseq::clamp01(pan);
}

static int noteOn(Seq* s, int trackIndex, int slot, int key, int velocity, int playFlag);

static void gateOn(Seq* s, Track* t, int slot, int key, int velocity, int playId)
{
	int vi = t->voices[slot];
	if (vi < 0) {
		return;
	}
	Voice& v = s->voices[vi];
	if (!v.active || v.serial != t->voiceSerial[slot]) {
		return;
	}
	if (v.releaseReload != -1) {
		return;
	}
	v.releaseCountdown = playId;
	v.releaseReload    = playId;

	int pitchIndex = key + 60 - v.waveKey;
	if (pitchIndex < 0) {
		pitchIndex = 0;
	}
	if (pitchIndex > 127) {
		pitchIndex = 127;
	}
	v.velocity      = velocity;
	v.note          = key;
	v.currentPitch  = v.percussive ? v.basePitch : v.basePitch * rainfall::jaseq::kC5BasePitch[pitchIndex];
	float vel       = (float)velocity / 127.0f;
	v.currentVolume = vel * vel * v.baseVolume;
}

static unsigned int cmdProcess(Seq* s, int trackIndex, unsigned char cmd, unsigned short extraTypes);

static unsigned int regCmdProcess(Seq* s, int trackIndex, bool fromRegister, unsigned int count)
{
	Track* t = &s->tracks[trackIndex];
	unsigned char cmd = rainfall::ja::readByte(s, t);
	unsigned short types = 0;
	if (fromRegister) {
		cmd = (unsigned char)rainfall::ja::exchangeReg(s, t, cmd);
	}
	if (!fromRegister || count != 0) {
		unsigned char mask = rainfall::ja::readByte(s, t);
		unsigned short bit = 0x3;
		for (unsigned int i = 0; i < count + 1; i++) {
			if (mask & 0x80) {
				types |= bit;
			}
			mask = (unsigned char)(mask << 1);
			bit  = (unsigned short)(bit << 2);
		}
	}
	return rainfall::ja::cmdProcess(s, trackIndex, cmd, types);
}

static unsigned int cmdProcess(Seq* s, int trackIndex, unsigned char cmd, unsigned short extraTypes)
{
	Track* t = &s->tracks[trackIndex];
	if (cmd < 0xC0) {
		return 0;
	}
	int cmdIndex = cmd - 0xC0;
	if (cmdIndex >= 64) {
		return 0x80;
	}

	if (cmdIndex == 4 || cmdIndex == 8) {
		unsigned char flags = rainfall::ja::readByte(s, t);
		unsigned int target = 0;
		if (flags & 0x80) {
			unsigned char r = rainfall::ja::readByte(s, t);
			target          = rainfall::ja::readReg(s, t, r);
			if (flags & 0x40) {
				unsigned int tbl;
				if (flags & 0x20) {
					tbl = rainfall::ja::readReg(s, t, rainfall::ja::readByte(s, t));
				} else {
					tbl = rainfall::ja::read24(s, t);
				}
				target = rainfall::ja::read24At(s, tbl + target * 3);
			}
		} else {
			target = rainfall::ja::read24(s, t);
		}
		if (rainfall::ja::conditionCheck(s, t, (unsigned char)(flags & 0x0F))) {
			if (cmdIndex == 4 && t->stackDepth < RFJA_STACK_DEPTH) {
				t->callStack[t->stackDepth++] = t->pc;
			}
			t->pc = target;
		}
		return 0;
	}

	unsigned int args[8] = { 0 };
	unsigned short types = (unsigned short)(rainfall::jaseq::kArgList[cmdIndex].types | extraTypes);
	for (int i = 0; i < (int)rainfall::jaseq::kArgList[cmdIndex].count && i < 8; i++) {
		switch (types & 3) {
		case 0:
			args[i] = rainfall::ja::readByte(s, t);
			break;
		case 1:
			args[i] = rainfall::ja::readWord(s, t);
			break;
		case 2:
			args[i] = rainfall::ja::read24(s, t);
			break;
		default:
			args[i] = rainfall::ja::exchangeReg(s, t, rainfall::ja::readByte(s, t));
			break;
		}
		types = (unsigned short)(types >> 2);
	}

	switch (cmdIndex) {
	case 1:
		rainfall::ja::openTrack(s, trackIndex, args[0], args[1]);
		return 0;
	case 2:
		if (t->parent >= 0) {
			rainfall::ja::openTrack(s, t->parent, args[0], args[1]);
		}
		return 0;
	case 3:
		if (t->stackDepth < RFJA_STACK_DEPTH) {
			t->callStack[t->stackDepth++] = t->pc;
		}
		t->pc = args[0];
		return 0;
	case 5:
		if (t->stackDepth > 0) {
			t->pc = t->callStack[--t->stackDepth];
		}
		return 0;
	case 6:
		if (rainfall::ja::conditionCheck(s, t, (unsigned char)(args[0] & 0x0F)) && t->stackDepth > 0) {
			t->pc = t->callStack[--t->stackDepth];
		}
		return 0;
	case 7:
		t->pc = args[0];
		return 0;
	case 9:
		if (t->stackDepth < RFJA_STACK_DEPTH) {
			t->callStack[t->stackDepth]      = t->pc;
			t->loopCounters[t->stackDepth++] = (unsigned short)args[0];
		}
		return 0;
	case 10: {
		if (t->stackDepth == 0) {
			return 0x80;
		}
		unsigned short c = t->loopCounters[t->stackDepth - 1];
		if (c != 0) {
			c--;
		}
		if (c == 0) {
			t->stackDepth--;
			return 0;
		}
		t->loopCounters[t->stackDepth - 1] = c;
		t->pc                              = t->callStack[t->stackDepth - 1];
		return 0;
	}
	case 11: {
		unsigned int p = args[0] & 0x0F;
		unsigned short v = t->ports[p];
		t->portImport[p] = 0;
		rainfall::ja::writeReg(s, t, (unsigned char)args[1], v);
		return 0;
	}
	case 12: {
		unsigned int p   = args[0] & 0x0F;
		t->ports[p]      = (unsigned short)args[1];
		t->portExport[p] = 1;
		return 0;
	}
	case 13:
		rainfall::ja::writeReg(s, t, 3, t->portImport[args[0] & 0x0F]);
		return 0;
	case 14:
		rainfall::ja::writeReg(s, t, 3, t->portExport[args[0] & 0x0F]);
		return 0;
	case 15:
		t->waitTimer = (int)args[0];
		return args[0] ? 1u : 0u;
	case 16:
		return 0;
	case 17:
		if (t->parent >= 0) {
			Track& p          = s->tracks[t->parent];
			p.ports[args[0] & 0x0F]      = (unsigned short)args[1];
			p.portImport[args[0] & 0x0F] = 1;
		}
		return 0;
	case 18: {
		int c = t->children[(args[0] >> 4) & 0x0F];
		if (c >= 0 && s->tracks[c].active) {
			Track& ct             = s->tracks[c];
			ct.ports[args[0] & 0x0F]      = (unsigned short)args[1];
			ct.portImport[args[0] & 0x0F] = 1;
		}
		return 0;
	}
	case 20:
		t->lastNote = (unsigned char)(args[0] + t->finalTranspose);
		return 0;
	case 21:
		t->timeRelationMode = (unsigned char)args[0];
		return 0;
	case 25:
		t->transpose = (signed char)args[0];
		t->finalTranspose
		    = (unsigned char)((t->parent >= 0) ? (s->tracks[t->parent].transpose + t->transpose) : t->transpose);
		return 0;
	case 26: {
		int c = t->children[args[0] & 0x0F];
		if (c >= 0) {
			rainfall::ja::closeTrack(s, c);
			t->children[args[0] & 0x0F] = -1;
		}
		return 0;
	}
	case 30:
		t->pauseStatus = (unsigned char)args[0];
		return 0;
	case 31:
		t->interruptEnable |= (unsigned char)(1 << (args[0] & 7));
		t->interruptAddresses[args[0] & 7] = args[1];
		return 0;
	case 32:
		t->interruptEnable &= (unsigned char)~(1 << (args[0] & 7));
		return 0;
	case 33:
		t->interruptActive = 0;
		return 0;
	case 34:
		t->interruptActive = 1;
		return 0;
	case 35:
		t->waitTimer       = t->savedTimer;
		t->interruptActive = 0;
		t->pc              = t->savedPc;
		return 2;
	case 36:
		t->timerCount = args[0];
		t->timer      = args[1];
		t->maxTime    = args[1];
		return 0;
	case 39:
		rainfall::ja::writeReg(s, t, 3, 0xFFFF);
		return 0;
	case 40:
	case 41: {
		for (int i = 0; i < RFJA_TRACK_VOICES; i++) {
			rainfall::ja::trackNoteOff(s, t, i, 0);
		}
		return 0;
	}
	case 42:
		t->waitTimer = (int)args[0];
		return args[0] ? 1u : 0u;
	case 43:
		for (int i = 0; i < 3; i++) {
			t->regs[8 + i] = (unsigned short)args[i];
		}
		for (int i = 3; i < 5; i++) {
			t->regs[8 + i] = (unsigned short)(args[i] * 327.67f);
		}
		return 0;
	case 47: {
		static const unsigned char calcTypes[7]       = { 0, 0, 0, 1, 1, 2, 2 };
		static const unsigned char parentCalcTypes[7] = { 0, 1, 2, 0, 2, 0, 2 };
		for (int i = 0; i < 3; i++) {
			unsigned int sel = (args[i] >> 5) & 7;
			t->panCalcTypes[i]       = calcTypes[sel];
			t->parentPanCalcTypes[i] = parentCalcTypes[sel];
		}
		return 0;
	}
	case 58:
		rainfall::ja::writeReg(s, t, 3, 0);
		return 0;
	case 59: {
		unsigned int fmtCount = 0;
		for (int i = 0; i < 0x80; i++) {
			unsigned char ch = rainfall::ja::readByte(s, t);
			if (ch == 0) {
				break;
			}
			if (ch == '\\') {
				if (rainfall::ja::readByte(s, t) == 0) {
					break;
				}
				continue;
			}
			if (ch == '%') {
				if (rainfall::ja::readByte(s, t) == 0) {
					break;
				}
				fmtCount++;
			}
		}
		for (unsigned int i = 0; i < fmtCount && i < 4; i++) {
			rainfall::ja::readByte(s, t);
		}
		return 0;
	}
	case 60:
		return 0;
	case 61:
		t->tempo = (unsigned short)args[0];
		if (t->parent < 0) {
			rainfall::ja::updateTempo(s, trackIndex);
		} else {
			t->needsTempoSync = true;
		}
		return 0;
	case 62:
		t->timeBase = (unsigned short)args[0];
		if (t->parent < 0) {
			rainfall::ja::updateTempo(s, trackIndex);
		}
		return 0;
	case 63:
		return 3;
	default:
		return 0;
	}
}

static bool tryInterrupt(Seq* s, Track* t)
{
	(void)s;
	(void)t;
	return false;
}

static int trackTick(Seq* s, int trackIndex, unsigned char inheritedMute)
{
	Track* t = &s->tracks[trackIndex];
	if (!t->active) {
		return 0;
	}

	if (t->parent >= 0 && t->needsTempoSync) {
		float ratio = (float)t->tempo / (float)(s->tracks[t->parent].tempo ? s->tracks[t->parent].tempo : 1);
		if (ratio > 1.0f) {
			ratio = 1.0f;
		}
		t->tempoAccumulator += ratio;
		if (t->tempoAccumulator < 1.0f) {
			return 0;
		}
		t->tempoAccumulator -= 1.0f;
	}

	if (t->parent >= 0) {
		t->muted          = inheritedMute;
		t->finalTranspose = (unsigned char)(t->transpose + s->tracks[t->parent].finalTranspose);
	} else {
		t->finalTranspose = (unsigned char)t->transpose;
	}

	if (t->timer != 0) {
		if (--t->timer == 0) {
			if (t->timerCount != 0) {
				if (--t->timerCount != 0) {
					t->timer = t->maxTime;
				}
			} else {
				t->timer = t->maxTime;
			}
		}
	}

	rainfall::ja::tryInterrupt(s, t);

	bool ended = false;

	if (t->waitTimer == -1) {
		bool allStopped = true;
		for (int i = 0; i < RFJA_TRACK_VOICES; i++) {
			if (!rainfall::ja::checkNoteStop(s, t, i)) {
				allStopped = false;
				break;
			}
		}
		if (allStopped) {
			t->waitTimer = 0;
		} else {
			goto timed;
		}
	}

	if (t->waitTimer > 0) {
		t->waitTimer--;
		if (t->waitTimer != 0) {
			goto timed;
		}
		if (t->noteDuration != 0xFFFFFFFFu && t->noteFlags == 0) {
			int count = t->notePlayed ? 1 : 0;
			for (int i = 0; i < count; i++) {
				t->activeNotes[i]  = 0xFF;
				t->voices[i]       = -1;
				t->voiceSerial[i]  = 0;
			}
		}
	}

	t->stepBudget = 4096;
	while (t->stepBudget-- > 0) {
		if (t->pc >= s->baseLen) {
			ended = true;
			break;
		}
		unsigned char opcode = rainfall::ja::readByte(s, t);

		if (!(opcode & 0x80)) {
			unsigned char key = (unsigned char)(opcode + t->finalTranspose);
			unsigned char flags = rainfall::ja::readByte(s, t);
			if (flags & 0x80) {
				key = (unsigned char)(rainfall::ja::exchangeReg(s, t, key) + t->finalTranspose);
			}
			unsigned char bendTarget = key;
			if ((flags >> 5) & 2) {
				bendTarget = key;
				key        = t->lastNote;
			}
			unsigned char velocity = rainfall::ja::readByte(s, t);
			if (velocity >= 0x80) {
				velocity = (unsigned char)rainfall::ja::exchangeReg(s, t, (unsigned char)(velocity - 0x80));
			}

			unsigned int lowBits = flags & 7;
			int slot;
			unsigned char gate;
			int durationTicks;

			if (lowBits == 0) {
				slot = 0;
				gate = rainfall::ja::readByte(s, t);
				if (gate >= 0x80) {
					gate = (unsigned char)rainfall::ja::exchangeReg(s, t, (unsigned char)(gate - 0x80));
				}
				unsigned int dur = 0;
				int n            = (flags >> 3) & 3;
				for (int i = 0; i < n; i++) {
					dur = (dur << 8) | rainfall::ja::readByte(s, t);
				}
				if (n == 1 && dur >= 0x80) {
					dur = rainfall::ja::exchangeReg(s, t, (unsigned char)(dur - 0x80));
				}
				durationTicks = (int)dur;
			} else {
				slot = (int)lowBits;
				if ((flags >> 3) & 3) {
					slot = (int)rainfall::ja::exchangeReg(s, t, (unsigned char)(slot - 1));
					if (slot >= RFJA_TRACK_VOICES) {
						break;
					}
				}
				durationTicks = -1;
				gate          = 100;
			}
			if (slot < 0 || slot >= RFJA_TRACK_VOICES) {
				slot = 0;
			}

			t->noteFlags = (unsigned char)((flags >> 5) & 3);

			bool gateMode = t->gateMode;
			int duration  = durationTicks;
			if (gateMode) {
				if (t->noteFlags & 1) {
					duration = -1;
				}
				if (duration != -1) {
					duration = rainfall::ja::seqTimeToDspTime(t, duration, gate);
				}
				rainfall::ja::gateOn(s, t, slot, key, velocity, duration);
				t->notePlayed = true;
			} else {
				if (duration != -1) {
					duration = rainfall::ja::seqTimeToDspTime(t, duration, gate);
				}
				if (t->noteFlags & 1) {
					duration = -1;
				}
				int result = rainfall::ja::noteOn(s, trackIndex, slot, key, velocity, duration);
				if (result != -1) {
					t->activeNotes[slot] = key;
					t->notePlayed        = true;
				} else {
					t->notePlayed = false;
				}
			}

			t->noteGateTime = gate;
			t->lastVelocity = velocity;
			t->noteDuration = (unsigned int)durationTicks;
			t->gateMode     = (t->noteFlags & 1) != 0;

			if (t->noteFlags & 2) {
				int steps = duration;
				if (steps == -1) {
					steps = rainfall::ja::seqTimeToDspTime(t, durationTicks, t->noteGateTime);
				}
				int vi = t->voices[0];
				if (vi >= 0 && s->voices[vi].active) {
					Voice& v       = s->voices[vi];
					int pitchIndex = bendTarget + t->finalTranspose + 60 - v.waveKey;
					if (pitchIndex < 0) {
						pitchIndex = 0;
					}
					if (pitchIndex > 127) {
						pitchIndex = 127;
					}
					if (steps <= 0) {
						v.currentPitch    = v.basePitch * rainfall::jaseq::kC5BasePitch[pitchIndex];
						v.pitchSweepSteps = 0;
					} else {
						v.targetPitch     = v.basePitch * rainfall::jaseq::kC5BasePitch[pitchIndex];
						v.pitchSweepSteps = steps;
					}
				}
				key = bendTarget;
			}

			t->lastNote = key;

			if (durationTicks != -1) {
				t->waitTimer = durationTicks;
				if (durationTicks == 0) {
					t->waitTimer = -1;
				}
				break;
			}
			continue;
		}

		if ((opcode & 0xF0) == 0x80 || opcode == 0xF9) {
			int waitBytes   = 1;
			int releaseTime = 0;

			if (opcode == 0xF9) {
				unsigned char cmdByte = rainfall::ja::readByte(s, t);
				unsigned int vi       = rainfall::ja::exchangeReg(s, t, (unsigned char)(cmdByte & 7));
				if (vi > 7 || vi == 0) {
					if (cmdByte & 0x80) {
						rainfall::ja::readByte(s, t);
					}
					continue;
				}
				opcode = (unsigned char)(vi + 0x80);
				if (cmdByte & 0x80) {
					opcode = (unsigned char)(opcode + 8);
				}
			}

			int voiceIndex = opcode & 0x0F;
			if (voiceIndex == 8) {
				waitBytes  = 2;
				voiceIndex = 0;
			}
			if (voiceIndex > 8) {
				voiceIndex -= 8;
				releaseTime = rainfall::ja::readByte(s, t);
				if (releaseTime > 100) {
					releaseTime = (releaseTime - 98) * 20;
				}
			}

			if (voiceIndex == 0) {
				t->waitTimer = 0;
				for (int i = 0; i < waitBytes; i++) {
					t->waitTimer = (t->waitTimer << 8) | rainfall::ja::readByte(s, t);
				}
				if (t->waitTimer == 0) {
					continue;
				}
				break;
			}

			rainfall::ja::trackNoteOff(s, t, voiceIndex, releaseTime);
			continue;
		}

		unsigned int result = 0;
		if ((opcode & 0xF0) == 0x90) {
			rainfall::ja::writeTimeParam(s, t, (unsigned char)(opcode & 0x0F));
		} else if ((opcode & 0xF0) == 0xA0) {
			rainfall::ja::writeRegParam(s, t, (unsigned char)(opcode & 0x0F));
		} else if ((opcode & 0xF0) == 0xB0) {
			result = rainfall::ja::regCmdProcess(s, trackIndex, (opcode & 8) != 0, opcode & 7);
		} else {
			result = rainfall::ja::cmdProcess(s, trackIndex, opcode, 0);
		}

		if (result == 0) {
			continue;
		}
		if (result == 1) {
			break;
		}
		if (result == 2) {
			continue;
		}
		ended = true;
		break;
	}

timed:
	for (int i = 0; i < RFJA_MOVE_COUNT; i++) {
		MoveParam& p = t->move[i];
		if (p.duration > 0.0f) {
			p.currentValue += p.stepSize;
			p.duration -= 1.0f;
		}
	}

	for (int i = 0; i < RFJA_MAX_CHILDREN; i++) {
		int c = t->children[i];
		if (c >= 0 && s->tracks[c].active) {
			unsigned char childMute = (unsigned char)(t->muted | ((t->childMuteMask >> i) & 1));
			if (rainfall::ja::trackTick(s, c, childMute) == -1) {
				rainfall::ja::closeTrack(s, c);
				t->children[i] = -1;
			}
		}
	}

	return ended ? -1 : 0;
}

static void updateTrackParams(Seq* s, int trackIndex)
{
	Track& t = s->tracks[trackIndex];
	if (!t.active) {
		return;
	}

	float volume = t.move[RFJA_MOVE_VOLUME].currentValue;
	if (t.muted) {
		volume = 0.0f;
	}
	float pitchScale = (float)t.regs[7];
	if (!(pitchScale > 0.0f) || pitchScale > 256.0f) {
		pitchScale = 12.0f;
	}
	float pitch = rainfall::jaseq::pitchToCent(t.move[RFJA_MOVE_PITCH].currentValue, pitchScale);
	float pan   = t.move[RFJA_MOVE_PAN].currentValue;

	if (t.parent >= 0) {
		Track& p   = s->tracks[t.parent];
		float dist = (float)p.regs[12] / 32767.0f;
		volume     = p.ctrlVolume * volume;
		pitch      = p.ctrlPitch * pitch;
		switch (t.parentPanCalcTypes[0]) {
		case 0:
			break;
		case 1:
			pan = p.ctrlPan;
			break;
		default:
			pan = pan * (1.0f - dist) + p.ctrlPan * dist;
			break;
		}
	}

	t.ctrlVolume = volume;
	t.ctrlPitch  = pitch;
	t.ctrlPan    = pan;

	for (int i = 0; i < RFJA_MAX_CHILDREN; i++) {
		if (t.children[i] >= 0) {
			rainfall::ja::updateTrackParams(s, t.children[i]);
		}
	}
}

static int noteOn(Seq* s, int trackIndex, int slot, int key, int velocity, int playFlag)
{
	Track* t = &s->tracks[trackIndex];
	rainfall::ja::trackNoteOff(s, t, slot, 0);

	unsigned int reg6 = t->regs[6];
	int virtualBank   = (int)((reg6 >> 8) & 0xFF);
	unsigned int prog = reg6 & 0xFF;

	if (prog >= 0xF0) {
		s->notesDropped++;
		return -1;
	}

	int physBank = (virtualBank >= 0 && virtualBank < 256) ? s->bnkVirtToPhys[virtualBank] : -1;
	if (physBank < 0 || physBank >= s->ibnkCount) {
		s->notesDropped++;
		return -1;
	}
	unsigned int ibnkBase = s->ibnkOffsets[physBank];
	if (ibnkBase == 0) {
		s->notesDropped++;
		return -1;
	}

	const unsigned char* bankObj = rainfall::ja::bankPtr(s, ibnkBase + 0x20);
	if (bankObj == nullptr) {
		s->notesDropped++;
		return -1;
	}
	unsigned int objOff = rainfall::jaseq::be32(bankObj + 4 + prog * 4);
	const unsigned char* obj = rainfall::ja::bankPtr(s, ibnkBase + objOff);
	if (obj == nullptr) {
		s->notesDropped++;
		return -1;
	}

	bool percussion = (memcmp(obj, "PER2", 4) == 0) || (memcmp(obj, "PERC", 4) == 0);
	bool melodic    = (memcmp(obj, "INST", 4) == 0);
	if (!percussion && !melodic) {
		s->notesDropped++;
		return -1;
	}
	if (percussion && rainfall::ja::bankAt(s, ibnkBase + objOff, 0x408) == nullptr) {
		s->notesDropped++;
		return -1;
	}

	if (key < 0) {
		key = 0;
	}
	if (key > 127) {
		key = 127;
	}
	if (velocity < 0) {
		velocity = 0;
	}
	if (velocity > 127) {
		velocity = 127;
	}

	const unsigned char* vmap = nullptr;
	const unsigned char* keymap = nullptr;
	float instPitchMul = 1.0f;
	float instVolMul   = 1.0f;
	float percPan      = 0.5f;
	unsigned short percRelease = 0;

	if (melodic) {
		instVolMul   = rainfall::jaseq::bef32(obj + 0x08);
		instPitchMul = rainfall::jaseq::bef32(obj + 0x0C);
		unsigned int regionCount = rainfall::jaseq::be32(obj + 0x28);
		if (regionCount > 128 || rainfall::ja::bankAt(s, ibnkBase + objOff, 0x2C + (size_t)regionCount * 4) == nullptr) {
			s->notesDropped++;
			return -1;
		}
		for (unsigned int r = 0; r < regionCount; r++) {
			unsigned int kp = rainfall::jaseq::be32(obj + 0x2C + r * 4);
			if (kp == 0) {
				continue;
			}
			const unsigned char* km = rainfall::ja::bankPtr(s, ibnkBase + kp);
			if (km == nullptr) {
				continue;
			}
			if (key <= (int)km[0]) {
				keymap = km;
				break;
			}
		}
		if (keymap == nullptr) {
			s->notesDropped++;
			return -1;
		}
		unsigned int velCount = rainfall::jaseq::be32(keymap + 4);
		if (velCount > 128) {
			s->notesDropped++;
			return -1;
		}
		for (unsigned int v = 0; v < velCount; v++) {
			unsigned int vp = rainfall::jaseq::be32(keymap + 8 + v * 4);
			if (vp == 0) {
				continue;
			}
			const unsigned char* vm = rainfall::ja::bankPtr(s, ibnkBase + vp);
			if (vm == nullptr) {
				continue;
			}
			if (velocity <= (int)vm[0]) {
				vmap = vm;
				break;
			}
		}
	} else {
		unsigned int kp = rainfall::jaseq::be32(obj + 0x88 + (unsigned int)key * 4);
		if (kp == 0) {
			s->notesDropped++;
			return -1;
		}
		keymap = rainfall::ja::bankPtr(s, ibnkBase + kp);
		if (keymap == nullptr) {
			s->notesDropped++;
			return -1;
		}
		unsigned int velCount = rainfall::jaseq::be32(keymap + 0x10);
		if (velCount > 128) {
			s->notesDropped++;
			return -1;
		}
		for (unsigned int v = 0; v < velCount; v++) {
			unsigned int vp = rainfall::jaseq::be32(keymap + 0x14 + v * 4);
			if (vp == 0) {
				continue;
			}
			const unsigned char* vm = rainfall::ja::bankPtr(s, ibnkBase + vp);
			if (vm == nullptr) {
				continue;
			}
			if (velocity <= (int)vm[0]) {
				vmap = vm;
				break;
			}
		}
		if (memcmp(obj, "PER2", 4) == 0) {
			percPan     = (float)(signed char)obj[0x288 + key] / 127.0f;
			percRelease = rainfall::jaseq::be16(obj + 0x308 + key * 2);
		} else {
			percRelease = 1000;
		}
	}

	if (vmap == nullptr) {
		s->notesDropped++;
		return -1;
	}

	int wsysId  = rainfall::jaseq::bes16(vmap + 4);
	int waveId  = rainfall::jaseq::bes16(vmap + 6);
	float mapVol   = rainfall::jaseq::bef32(vmap + 8);
	float mapPitch = rainfall::jaseq::bef32(vmap + 0x0C);

	int wsysPhys = rainfall::ja::resolveWsys(s, wsysId, physBank);

	WaveInfo wave;
	if (!rainfall::ja::findWave(s, wsysPhys, waveId, &wave)) {
		s->notesDropped++;
		return -1;
	}

	Seq::CacheEntry* entry = rainfall::ja::getWave(s, wsysPhys, waveId, wave);
	if (entry == nullptr) {
		s->notesDropped++;
		return -1;
	}

	int vi = rainfall::ja::allocVoice(s);
	if (vi < 0) {
		s->notesDropped++;
		return -1;
	}

	Voice& v = s->voices[vi];
	memset(&v, 0, sizeof(v));
	v.active    = true;
	v.owner     = trackIndex;
	v.ownerSlot = slot;
	v.serial    = ++s->voiceSerial;
	v.pcm       = entry->pcm;
	v.pcmFrames = entry->frames;
	v.loop      = entry->loop;
	v.loopStart = entry->loopStart;
	v.loopEnd   = entry->loopEnd;
	v.pos        = 0.0;
	v.note       = key;
	v.waveKey    = (int)wave.key;
	v.percussive = percussion;
	v.velocity   = velocity;
	v.pitchModifier  = 1.0f;
	v.volumeModifier = 1.0f;
	v.panOsc         = 0.5f;
	v.releaseCountdown = (playFlag == 0) ? -1 : playFlag;
	v.releaseReload    = v.releaseCountdown;

	float rateRatio = wave.sampleRate / (float)s->sampleRate;

	if (melodic) {
		int pitchIndex = key + 60 - (int)wave.key;
		if (pitchIndex < 0) {
			pitchIndex = 0;
		}
		if (pitchIndex > 127) {
			pitchIndex = 127;
		}
		v.basePitch    = mapPitch * rateRatio * instPitchMul;
		v.currentPitch = v.basePitch * rainfall::jaseq::kC5BasePitch[pitchIndex];
		v.baseVolume   = mapVol * instVolMul;
		v.panBase      = 0.5f;
	} else {
		float percPitch = rainfall::jaseq::bef32(keymap + 0x00);
		float percVol   = rainfall::jaseq::bef32(keymap + 0x04);
		v.basePitch     = rateRatio * mapPitch * percVol;
		v.currentPitch  = v.basePitch;
		v.baseVolume    = mapVol * percPitch;
		v.panBase       = percPan;
	}

	float vel       = (float)velocity / 127.0f;
	v.currentVolume = vel * vel * v.baseVolume;

	v.oscCount = 0;
	if (melodic) {
		for (int i = 0; i < 2; i++) {
			unsigned int sensorOff = rainfall::jaseq::be32(obj + 0x20 + i * 4);
			if (sensorOff) {
				const unsigned char* sense = rainfall::ja::bankPtr(s, ibnkBase + sensorOff);
				if (sense) {
					unsigned char trigger = (sense[1] == 1) ? (unsigned char)velocity
					                        : (sense[1] == 2) ? (unsigned char)key
					                                          : (unsigned char)0;
					rainfall::ja::applyEffect(&v, sense[0], rainfall::jaseq::senseToOfs(sense, trigger));
				}
			}
			unsigned int randOff = rainfall::jaseq::be32(obj + 0x18 + i * 4);
			if (randOff) {
				const unsigned char* rnd = rainfall::ja::bankPtr(s, ibnkBase + randOff);
				if (rnd) {
					float value = rainfall::jaseq::bef32(rnd + 4) + rainfall::jaseq::bef32(rnd + 8) * rainfall::jaseq::randomSigned(s);
					rainfall::ja::applyEffect(&v, rnd[0], value);
				}
			}
			unsigned int oscOff = rainfall::jaseq::be32(obj + 0x10 + i * 4);
			if (oscOff) {
				rainfall::ja::loadOsc(s, ibnkBase, oscOff, &v.osc[i]);
				if (v.osc[i].valid) {
					v.oscBuf[i].state = 1;
					float ofs         = rainfall::ja::oscToOfs(&v.osc[i], &v.oscBuf[i]);
					rainfall::ja::applyOscEffect(&v, v.osc[i].mode, ofs);
					v.oscCount++;
				}
			}
		}
	} else {
		v.osc[0].valid   = true;
		v.osc[0].mode    = 0;
		v.osc[0].rate    = 1.0f;
		v.osc[0].attack  = nullptr;
		v.osc[0].release = nullptr;
		v.osc[0].width   = 1.0f;
		v.osc[0].vertex  = 0.0f;
		v.oscBuf[0].state = 1;
		rainfall::ja::oscToOfs(&v.osc[0], &v.oscBuf[0]);
		v.oscBuf[0].releaseParam = percRelease;
		v.oscCount               = 1;
	}

	v.panBase = rainfall::jaseq::clamp01(v.panBase);
	v.panOsc  = rainfall::jaseq::clamp01(v.panOsc);

	t->voices[slot]      = vi;
	t->voiceSerial[slot] = v.serial;

	v.mgrVolume = t->ctrlVolume;
	v.mgrPitch  = t->ctrlPitch;
	v.mgrPan    = t->ctrlPan;

	float pan  = rainfall::ja::voicePan(&v, t);
	float gain = rainfall::jaseq::clamp01(v.currentVolume * v.volumeModifier * v.mgrVolume) * RFJA_MIXER_LEVEL;
	v.gainL    = gain * sinf(1.5707963f * (1.0f - pan));
	v.gainR    = gain * sinf(1.5707963f * pan);
	v.prevGainL = v.gainL;
	v.prevGainR = v.gainR;

	float step = v.currentPitch * v.pitchModifier * v.mgrPitch;
	if (step < 0.0f) {
		step = 0.0f;
	}
	if (step > 32.0f) {
		step = 32.0f;
	}
	v.step = step;

	s->notesPlayed++;
	return 0;
}

static void updateVoices(Seq* s)
{
	for (int i = 0; i < s->maxVoices; i++) {
		Voice& v = s->voices[i];
		if (!v.active) {
			continue;
		}

		v.pitchModifier  = 1.0f;
		v.volumeModifier = 1.0f;
		v.panOsc         = 0.5f;

		bool anyOsc  = false;
		bool finished = false;
		for (int o = 0; o < 2; o++) {
			if (!v.osc[o].valid) {
				continue;
			}
			anyOsc     = true;
			float ofs  = rainfall::ja::oscToOfs(&v.osc[o], &v.oscBuf[o]);
			rainfall::ja::applyOscEffect(&v, v.osc[o].mode, ofs);
			if (v.oscBuf[o].state == 0) {
				finished = true;
			}
		}
		if (finished) {
			v.active   = false;
			v.finished = true;
			if (v.owner >= 0 && v.ownerSlot >= 0 && s->tracks[v.owner].voices[v.ownerSlot] == i) {
				s->tracks[v.owner].voices[v.ownerSlot] = -1;
			}
			continue;
		}
		(void)anyOsc;

		if (v.pitchSweepSteps > 0) {
			float d = (v.targetPitch - v.currentPitch) / (float)v.pitchSweepSteps;
			v.currentPitch += d;
			v.pitchSweepSteps--;
		}

		if (v.releaseCountdown > 0) {
			v.releaseCountdown--;
			if (v.releaseCountdown == 0) {
				rainfall::ja::voiceRelease(s, i);
				if (!v.active) {
					continue;
				}
			}
		}

		if (v.owner >= 0 && s->tracks[v.owner].active) {
			Track& t    = s->tracks[v.owner];
			v.mgrVolume = t.ctrlVolume;
			v.mgrPitch  = t.ctrlPitch;
			v.mgrPan    = t.ctrlPan;

			float pan   = rainfall::ja::voicePan(&v, &t);
			float gain  = rainfall::jaseq::clamp01(v.currentVolume * v.volumeModifier * v.mgrVolume) * RFJA_MIXER_LEVEL;
			v.prevGainL = v.gainL;
			v.prevGainR = v.gainR;
			v.gainL     = gain * sinf(1.5707963f * (1.0f - pan));
			v.gainR     = gain * sinf(1.5707963f * pan);
		}

		float step = v.currentPitch * v.pitchModifier * v.mgrPitch;
		if (step < 0.0f) {
			step = 0.0f;
		}
		if (step > 32.0f) {
			step = 32.0f;
		}
		v.step = step;
	}
}

static void mixVoices(Seq* s, float* out, int frames)
{
	for (int i = 0; i < s->maxVoices; i++) {
		Voice& v = s->voices[i];
		if (!v.active || v.pcm == nullptr || v.pcmFrames <= 0) {
			continue;
		}

		float gl   = v.prevGainL;
		float gr   = v.prevGainR;
		float dgl  = (frames > 0) ? (v.gainL - v.prevGainL) / (float)frames : 0.0f;
		float dgr  = (frames > 0) ? (v.gainR - v.prevGainR) / (float)frames : 0.0f;
		double pos = v.pos;
		double stp = v.step;

		for (int f = 0; f < frames; f++) {
			int limit = (v.loop && v.loopEnd > 0 && v.loopEnd <= v.pcmFrames) ? v.loopEnd : v.pcmFrames;
			if (pos >= (double)limit) {
				if (v.loop) {
					int start = (v.loopStart >= 0 && v.loopStart < limit) ? v.loopStart : 0;
					double span = (double)(limit - start);
					if (span <= 0.0) {
						pos = (double)start;
					} else {
						pos = (double)start + fmod(pos - (double)start, span);
					}
				} else {
					v.active   = false;
					v.finished = true;
					if (v.owner >= 0 && v.ownerSlot >= 0 && s->tracks[v.owner].voices[v.ownerSlot] == i) {
						s->tracks[v.owner].voices[v.ownerSlot] = -1;
					}
					break;
				}
			}

			int index  = (int)pos;
			float frac = (float)(pos - (double)index);
			int next   = index + 1;
			if (next >= limit) {
				next = v.loop ? ((v.loopStart >= 0 && v.loopStart < limit) ? v.loopStart : 0) : index;
			}
			float a      = (float)v.pcm[index];
			float b      = (float)v.pcm[next];
			float sample = a + (b - a) * frac;

			out[f * 2] += sample * gl;
			out[f * 2 + 1] += sample * gr;

			gl += dgl;
			gr += dgr;
			pos += stp;
		}

		v.pos       = pos;
		v.prevGainL = v.gainL;
		v.prevGainR = v.gainR;
	}
}

static void rootTick(Seq* s)
{
	if (!s->playing || s->rootTrack < 0) {
		return;
	}
	Track& root = s->tracks[s->rootTrack];
	if (!root.active) {
		s->playing = false;
		return;
	}

	for (int i = 0; i < RFJA_PORT_COUNT; i++) {
		if (s->pendingPortSet[i]) {
			root.ports[i]      = s->pendingPorts[i];
			root.portImport[i] = 1;
			s->pendingPortSet[i] = 0;
		}
	}

	root.tempoAccumulator += root.tempoFactor;
	int guard = 0;
	while (root.tempoAccumulator >= 1.0f && guard++ < 64) {
		root.tempoAccumulator -= 1.0f;
		if (rainfall::ja::trackTick(s, s->rootTrack, 0) == -1) {
			rainfall::ja::closeTrack(s, s->rootTrack);
			s->playing = false;
			return;
		}
	}

	rainfall::ja::updateTrackParams(s, s->rootTrack);
}
} // namespace rainfall::ja


rainfall::ja::Seq* rainfall::jaseq::create(const rainfall::ja::SeqConfig* config)
{
	if (config == nullptr || config->seqData == nullptr || config->bankData == nullptr) {
		return nullptr;
	}
	if (config->bankSize < 16) {
		return nullptr;
	}

	rainfall::ja::Seq* s = (rainfall::ja::Seq*)calloc(1, sizeof(rainfall::ja::Seq));
	if (s == nullptr) {
		return nullptr;
	}

	s->seq         = config->seqData;
	s->seqSize     = config->seqSize;
	s->bank        = config->bankData;
	s->bankSize    = config->bankSize;
	s->waveArchive = config->waveArchive;
	s->user        = config->user;
	s->sampleRate  = config->sampleRate > 0 ? config->sampleRate : 32000;
	s->maxVoices   = config->maxVoices > 0 ? config->maxVoices : RFJA_DEFAULT_VOICES;
	if (s->maxVoices > RFJA_MAX_VOICES) {
		s->maxVoices = RFJA_MAX_VOICES;
	}
	s->waveCacheBudget = config->waveCacheBytes ? config->waveCacheBytes : (size_t)32 * 1024 * 1024;
	s->masterVolume    = 1.0f;
	s->tempoScale      = 1.0f;
	s->rootTrack       = -1;
	s->rng             = 0x2545F491u;

	for (int i = 0; i < 256; i++) {
		s->bnkVirtToPhys[i]  = -1;
		s->wsysVirtToPhys[i] = -1;
	}

	unsigned int wsysTable = be32(s->bank + 0);
	unsigned int wsysCount = be32(s->bank + 4);
	unsigned int ibnkTable = be32(s->bank + 8);
	unsigned int ibnkCount = be32(s->bank + 12);

	if (wsysCount > 256 || ibnkCount > 256) {
		free(s);
		return nullptr;
	}

	for (unsigned int i = 0; i < wsysCount; i++) {
		size_t rec = (size_t)wsysTable + (size_t)i * 8;
		if (rec + 8 > s->bankSize) {
			break;
		}
		unsigned int off  = be32(s->bank + rec);
		unsigned int size = be32(s->bank + rec + 4);
		s->wsysOffsets[i] = (size != 0 && off + 0x18 < s->bankSize) ? off : 0;
		s->wsysCount      = (int)i + 1;
		if (s->wsysOffsets[i]) {
			unsigned int gid = be32(s->bank + off + 8);
			if (gid < 256 && s->wsysVirtToPhys[gid] < 0) {
				s->wsysVirtToPhys[gid] = (int)i;
			}
		}
	}

	for (unsigned int i = 0; i < ibnkCount; i++) {
		size_t rec = (size_t)ibnkTable + (size_t)i * 8;
		if (rec + 8 > s->bankSize) {
			break;
		}
		unsigned int off  = be32(s->bank + rec);
		unsigned int size = be32(s->bank + rec + 4);
		s->ibnkOffsets[i] = (size != 0 && off + 0x24 < s->bankSize) ? off : 0;
		s->ibnkCount      = (int)i + 1;
		if (s->ibnkOffsets[i]) {
			unsigned int gid = be32(s->bank + off + 8);
			if (gid < 256 && s->bnkVirtToPhys[gid] < 0) {
				s->bnkVirtToPhys[gid] = (int)i;
			}
		}
	}

	rainfall::ja::buildWaveTable(s);
	return s;
}

void rainfall::jaseq::destroy(rainfall::ja::Seq* s)
{
	if (s == nullptr) {
		return;
	}
	for (int i = 0; i < s->cacheCount; i++) {
		free((void*)s->cache[i].pcm);
	}
	free(s->waveSlots);
	free(s);
}

int rainfall::jaseq::start(rainfall::ja::Seq* s, unsigned int seqOffset, unsigned int seqLength, int bankNumber)
{
	if (s == nullptr) {
		return 0;
	}
	rainfall::jaseq::stop(s);

	if ((size_t)seqOffset >= s->seqSize) {
		return 0;
	}
	unsigned int available = (unsigned int)(s->seqSize - seqOffset);
	if (seqLength == 0 || seqLength > available) {
		seqLength = available;
	}

	s->base    = s->seq + seqOffset;
	s->baseLen = seqLength;

	for (int i = 0; i < RFJA_MAX_TRACKS; i++) {
		s->tracks[i].active = false;
	}
	for (int i = 0; i < s->maxVoices; i++) {
		s->voices[i].active = false;
	}

	rainfall::ja::trackInit(s, 0, -1, 0, 0);
	s->rootTrack  = 0;
	s->bankNumber = bankNumber;

	rainfall::ja::Track& root = s->tracks[0];
	root.regs[6] = (unsigned short)(((bankNumber & 0xFF) << 8) | 0xF0);
	root.regs[8]  = 0;
	root.regs[9]  = 1;
	root.regs[10] = 1;
	root.regs[11] = 0x7FFF;
	root.regs[12] = 0x4000;
	root.tempoAccumulator = 0.0f;
	rainfall::ja::updateTempo(s, 0);

	s->playing           = true;
	s->subframeRemaining = 0;
	s->notesPlayed       = 0;
	s->notesDropped      = 0;
	memset(s->pendingPortSet, 0, sizeof(s->pendingPortSet));
	return 1;
}

namespace rainfall::ja {
static int prefetchVmap(Seq* s, unsigned int ibnkBase, int physBank, unsigned int vmapOffset)
{
	if (vmapOffset == 0) {
		return 0;
	}
	const unsigned char* vmap = rainfall::ja::bankPtr(s, ibnkBase + vmapOffset);
	if (vmap == nullptr) {
		return 0;
	}
	int wsysId   = rainfall::jaseq::bes16(vmap + 4);
	int waveId   = rainfall::jaseq::bes16(vmap + 6);
	int wsysPhys = rainfall::ja::resolveWsys(s, wsysId, physBank);

	WaveInfo wave;
	if (!rainfall::ja::findWave(s, wsysPhys, waveId, &wave)) {
		return 0;
	}
	return rainfall::ja::getWave(s, wsysPhys, waveId, wave) != nullptr ? 1 : 0;
}
} // namespace rainfall::ja


int rainfall::jaseq::prefetchBank(rainfall::ja::Seq* s, int bankNumber)
{
	if (s == nullptr || bankNumber < 0 || bankNumber > 255) {
		return 0;
	}
	int physBank = s->bnkVirtToPhys[bankNumber];
	if (physBank < 0 || physBank >= s->ibnkCount) {
		return 0;
	}
	unsigned int ibnkBase = s->ibnkOffsets[physBank];
	if (ibnkBase == 0) {
		return 0;
	}
	const unsigned char* bankObj = rainfall::ja::bankPtr(s, ibnkBase + 0x20);
	if (bankObj == nullptr) {
		return 0;
	}

	int cached = 0;
	for (unsigned int prog = 0; prog < 0xF0; prog++) {
		unsigned int objOff = be32(bankObj + 4 + prog * 4);
		if (objOff == 0) {
			continue;
		}
		const unsigned char* obj = rainfall::ja::bankPtr(s, ibnkBase + objOff);
		if (obj == nullptr) {
			continue;
		}

		if (memcmp(obj, "INST", 4) == 0) {
			unsigned int regionCount = be32(obj + 0x28);
			if (regionCount > 128) {
				continue;
			}
			for (unsigned int r = 0; r < regionCount; r++) {
				unsigned int kp = be32(obj + 0x2C + r * 4);
				if (kp == 0) {
					continue;
				}
				const unsigned char* km = rainfall::ja::bankPtr(s, ibnkBase + kp);
				if (km == nullptr) {
					continue;
				}
				unsigned int velCount = be32(km + 4);
				if (velCount > 128) {
					continue;
				}
				for (unsigned int v = 0; v < velCount; v++) {
					cached += rainfall::ja::prefetchVmap(s, ibnkBase, physBank, be32(km + 8 + v * 4));
				}
			}
		} else if (memcmp(obj, "PER2", 4) == 0 || memcmp(obj, "PERC", 4) == 0) {
			for (unsigned int key = 0; key < 128; key++) {
				unsigned int kp = be32(obj + 0x88 + key * 4);
				if (kp == 0) {
					continue;
				}
				const unsigned char* km = rainfall::ja::bankPtr(s, ibnkBase + kp);
				if (km == nullptr) {
					continue;
				}
				unsigned int velCount = be32(km + 0x10);
				if (velCount > 128) {
					continue;
				}
				for (unsigned int v = 0; v < velCount; v++) {
					cached += rainfall::ja::prefetchVmap(s, ibnkBase, physBank, be32(km + 0x14 + v * 4));
				}
			}
		}
	}
	return cached;
}

void rainfall::jaseq::stop(rainfall::ja::Seq* s)
{
	if (s == nullptr) {
		return;
	}
	if (s->rootTrack >= 0) {
		rainfall::ja::closeTrack(s, s->rootTrack);
	}
	for (int i = 0; i < RFJA_MAX_VOICES; i++) {
		s->voices[i].active = false;
	}
	s->rootTrack = -1;
	s->playing   = false;
}

int rainfall::jaseq::isPlaying(const rainfall::ja::Seq* s) { return (s != nullptr && s->playing) ? 1 : 0; }

void rainfall::jaseq::setVolume(rainfall::ja::Seq* s, float volume)
{
	if (s == nullptr) {
		return;
	}
	s->masterVolume = clamp01(volume);
}

void rainfall::jaseq::setTempoScale(rainfall::ja::Seq* s, float scale)
{
	if (s == nullptr || !(scale > 0.05f) || !(scale < 8.0f)) {
		return;
	}
	s->tempoScale = scale;
	if (s->rootTrack >= 0 && s->tracks[s->rootTrack].active) {
		rainfall::ja::updateTempo(s, s->rootTrack);
	}
}

void rainfall::jaseq::writePort(rainfall::ja::Seq* s, int port, unsigned short value)
{
	if (s == nullptr || port < 0 || port >= RFJA_PORT_COUNT) {
		return;
	}
	s->pendingPorts[port]   = value;
	s->pendingPortSet[port] = 1;
}

int rainfall::jaseq::render(rainfall::ja::Seq* s, s16* out, int numStereoFrames)
{
	if (s == nullptr || out == nullptr || numStereoFrames <= 0) {
		return 0;
	}
	if (!s->playing) {
		return 0;
	}

	int done = 0;
	static const int kScratch = 512;
	float scratch[kScratch * 2];

	while (done < numStereoFrames) {
		if (s->subframeRemaining <= 0) {
			rainfall::ja::rootTick(s);
			if (!s->playing) {
				break;
			}
			rainfall::ja::updateVoices(s);
			s->subframeRemaining = RFJA_SUBFRAME_SAMPLES;
		}

		int chunk = numStereoFrames - done;
		if (chunk > s->subframeRemaining) {
			chunk = s->subframeRemaining;
		}
		if (chunk > kScratch) {
			chunk = kScratch;
		}

		memset(scratch, 0, (size_t)chunk * 2 * sizeof(float));
		rainfall::ja::mixVoices(s, scratch, chunk);

		float master = s->masterVolume;
		for (int f = 0; f < chunk; f++) {
			float l = (float)out[(done + f) * 2] + scratch[f * 2] * master;
			float r = (float)out[(done + f) * 2 + 1] + scratch[f * 2 + 1] * master;
			out[(done + f) * 2]     = clamp16(l);
			out[(done + f) * 2 + 1] = clamp16(r);
		}

		s->subframeRemaining -= chunk;
		done += chunk;
	}

	return done;
}

int rainfall::jaseq::activeVoices(const rainfall::ja::Seq* s)
{
	if (s == nullptr) {
		return 0;
	}
	int n = 0;
	for (int i = 0; i < s->maxVoices; i++) {
		if (s->voices[i].active) {
			n++;
		}
	}
	return n;
}

int rainfall::jaseq::notesPlayed(const rainfall::ja::Seq* s) { return s ? s->notesPlayed : 0; }
int rainfall::jaseq::notesDropped(const rainfall::ja::Seq* s) { return s ? s->notesDropped : 0; }
