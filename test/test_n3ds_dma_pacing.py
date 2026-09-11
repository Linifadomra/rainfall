from pathlib import Path
import subprocess,sys,os,shutil,tempfile
root=Path(__file__).resolve().parents[1]
temp=tempfile.TemporaryDirectory()
out=Path(temp.name)
cxx=os.environ.get('CXX') or shutil.which('clang++') or 'c++'
source=Path(sys.argv[1]) if len(sys.argv)>1 else root/'src/rainfall/audio/audio_n3ds.cpp'
s=source.read_text();body=s[s.index('void workerProc('):s.index('bool deviceStartWorker(')]
h='''#include "rainfall/audio/n3ds/audio_core.h"
#include <atomic>
#include <cassert>
#include <cstring>
using namespace rainfall::n3ds;
using u64=uint64_t; using u32=uint32_t; using u8=uint8_t; using s16=int16_t;
using AIDCallback=void(*)();
constexpr unsigned kWaveBufCount=4;
constexpr int NDSP_WBUF_FREE=0,NDSP_WBUF_DONE=1,kNdspChannel=0,kWorkerIdleNs=1;
struct Wave {u8 status=2;void* data_vaddr=nullptr;u32 nsamples=0;bool looping=false;};
using ndspWaveBuf=Wave;
Wave g_wave[4];
s16 samples[4*kAudioBlockSamples];s16* g_linearSamples=samples;
std::atomic<bool> g_workerRunning{true},g_paused{false},g_muted{false};
std::atomic<uint32_t> g_ndspDryPasses{0},g_ndspFreeMax{0},g_workerMicrosMax{0};
struct Life { bool acceptsProduction(){return true;} } g_life;
AiClientState g_ai; AudioBlockQueue g_queue; PcmVoiceBank g_voices;
unsigned requests=0,submits=0,mixes=0;
std::atomic<AIDCallback> g_dmaCallback{+[](){}};
int g_workerWake;
u64 nowMicros(){return 0;}
void raiseMax(std::atomic<uint32_t>& v,u64 x){if(x>v.load())v.store(x);}
void invokeProducer(){++requests;}
void produceVoicesOnly(){assert(false);}
void mixSources(s16*,u32){++mixes;}
void DSP_FlushDataCache(void*,u32){}
void ndspChnWaveBufAdd(int,Wave* w){w->status=2;++submits;}
void LightEvent_WaitTimeout(int*,int){g_workerRunning.store(false);}
'''+body+'''
int main(){
 g_ai.init();g_ai.setDmaEnabled(true);
 g_wave[0].status=NDSP_WBUF_FREE;g_wave[2].status=NDSP_WBUF_DONE;
 s16 block[kAudioBlockSamples];for(auto& v:block)v=321;
 assert(g_queue.push(block,kAudioBlockFrames));
 assert(g_queue.push(block,kAudioBlockFrames));
 workerProc(nullptr);
 assert(requests==2 && "request once per reusable hardware buffer, not queue capacity");
 assert(submits==2 && mixes==2);
 assert(samples[0]==321 && samples[2*kAudioBlockSamples]==321);
 g_workerRunning.store(true);workerProc(nullptr);
 assert(requests==2 && submits==2 && "busy output must not request more producer work");
}
'''
(out/'dma-pacing-test.cpp').write_text(h)
subprocess.run([cxx,'-std=c++17','-I'+str(root/'src'),'-I'+str(root/'include'),str(out/'dma-pacing-test.cpp'),str(root/'src/rainfall/audio/n3ds/audio_core.cpp'),'-o',str(out/'dma-pacing-test')],check=True)
r=subprocess.run([str(out/'dma-pacing-test')],capture_output=True,text=True)
print(r.stderr);print('DMA pacing:', 'PASS' if r.returncode==0 else 'FAIL')
sys.exit(0 if r.returncode==0 else 1)
