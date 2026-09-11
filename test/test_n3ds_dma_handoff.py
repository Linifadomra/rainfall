from pathlib import Path
import subprocess,sys,os,shutil,tempfile
root=Path(__file__).resolve().parents[1]
temp=tempfile.TemporaryDirectory()
out=Path(temp.name)
cxx=os.environ.get('CXX') or shutil.which('clang++') or 'c++'
source=Path(sys.argv[1]) if len(sys.argv)>1 else root/'src/rainfall/audio/audio_n3ds.cpp'
s=source.read_text()
function=s[s.index('void AIInitDMA('):s.index('BOOL AIGetDMAEnableFlag(')]
harness='''#include "rainfall/audio/n3ds/audio_core.h"
#include <atomic>
#include <cassert>
#include <cstring>
#include <thread>
#include <mutex>
using namespace rainfall::n3ds;
using u32=uint32_t; using s16=int16_t;
AiClientState g_ai;
AudioBlockQueue g_queue;
std::atomic<uint32_t> g_lastError{0};
std::atomic<bool> g_muted{false};
bool g_inDmaCallback=false;
s16 g_produceBlock[kAudioBlockSamples];
PcmVoiceBank g_voices;
std::mutex g_dmaSubmitMutex;
void mixSources(s16*,uint32_t) {}
''' + function + '''
int main() {
 alignas(32) s16 input[kAudioBlockSamples];
 for (unsigned i=0;i<kAudioBlockSamples;++i) input[i]=int16_t(i-500);
 g_ai.init();
 AIInitDMA(reinterpret_cast<uintptr_t>(input),sizeof(input));
 assert(g_lastError.load()==0 && "startup register setup must be accepted");
 assert(g_ai.dmaStartAddr()==reinterpret_cast<uintptr_t>(input));
 assert(g_ai.dmaLength()==sizeof(input));
 assert(g_queue.depth()==0 && "disabled DMA must not enqueue samples");
 g_ai.setDmaEnabled(true);
 std::thread jas([&]{AIInitDMA(reinterpret_cast<uintptr_t>(input),sizeof(input));});
 jas.join();
 assert(g_lastError.load()==0 && "delayed producer outside callback must be accepted");
 assert(g_queue.depth()==1);
 s16 received[kAudioBlockSamples];
 assert(g_queue.pop(received,kAudioBlockFrames)==AudioPopResult::Data);
 assert(std::memcmp(received,input,sizeof(input))==0);
 auto address=g_ai.dmaStartAddr(); auto length=g_ai.dmaLength();
 AIInitDMA(0,sizeof(input));
 assert(g_lastError.load()==RF_N3DS_AUDIO_ERROR_BUFFER);
 assert(g_ai.dmaStartAddr()==address && g_ai.dmaLength()==length);
 g_lastError.store(0);
 AIInitDMA(address+1,sizeof(input));
 assert(g_lastError.load()==RF_N3DS_AUDIO_ERROR_BUFFER);
 g_lastError.store(0);
 AIInitDMA(address,0);
 assert(g_lastError.load()==RF_N3DS_AUDIO_ERROR_BUFFER);
 g_lastError.store(0);
 AIInitDMA(address,sizeof(input)+4);
 assert(g_lastError.load()==RF_N3DS_AUDIO_ERROR_UNSUPPORTED);
 assert(g_queue.depth()==0);
 g_lastError.store(0);
 for(unsigned i=0;i<kAudioQueueBlocks;++i) AIInitDMA(address,sizeof(input));
 assert(g_queue.depth()==kAudioQueueBlocks);
 AIInitDMA(address,sizeof(input));
 assert(g_lastError.load()==RF_N3DS_AUDIO_ERROR_BUFFER);
 assert(g_queue.depth()==kAudioQueueBlocks);
}
'''
(out/'dma-handoff-test.cpp').write_text(harness)
subprocess.run([cxx,'-std=c++17','-pthread','-I'+str(root/'src'),'-I'+str(root/'include'),str(out/'dma-handoff-test.cpp'),str(root/'src/rainfall/audio/n3ds/audio_core.cpp'),'-o',str(out/'dma-handoff-test')],check=True)
run=subprocess.run([str(out/'dma-handoff-test')],capture_output=True,text=True)
print(run.stderr)
print('DMA handoff regression:', 'PASS' if run.returncode==0 else 'FAIL')
sys.exit(0 if run.returncode==0 else 1)
