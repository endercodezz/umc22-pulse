#define NOMINMAX
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#define TRY(expr) do{HRESULT hr_=(expr);if(FAILED(hr_))return hr_;}while(false)
#include <cmath>
#include <algorithm>
#include <limits>
#include <cstdlib>
#pragma comment(lib,"advapi32")
extern "C" IMAGE_DOS_HEADER __ImageBase;
struct Limiter {
 static constexpr int delay=96;
 static constexpr float ceiling=0.89125094f;
 float ring[delay+1][2]{},gain=1;
 int pos=0; float limits[delay+1]{}; Limiter(){std::fill_n(limits,delay+1,1.f);}
 void process(float a,float b,float*dst){
  if(!std::isfinite(a))a=0;if(!std::isfinite(b))b=0;
  ring[pos][0]=a;ring[pos][1]=b;pos=(pos+1)%(delay+1);
  float peak=std::max(fabsf(a),fabsf(b));
  float target=peak>ceiling?ceiling/peak:1;
  limits[(pos+delay)%(delay+1)]=target;
  float goal=gain+(1-gain)*0.00026f;
  for(int j=0;j<=delay;j++){
   float cap=limits[(pos+j)%(delay+1)];
   goal=std::min(goal,cap+(1-cap)*(float(j)/delay));
  }
  gain=goal;
  for(int k=0;k<2;k++){
   float x=std::clamp(ring[pos][k]*gain,-ceiling,ceiling);
   dst[k]=x;
  }
 }
};
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#define TRY(expr) do{HRESULT hr_=(expr);if(FAILED(hr_))return hr_;}while(false)
#include <mmsystem.h>
#include <avrt.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#pragma comment(lib,"winmm")
#pragma comment(lib,"avrt")
#pragma comment(lib,"ole32")
#pragma comment(lib,"uuid")
const GUID id={0x8dd397ee,0x6801,0x4ca3,{0x95,0xb7,0x96,0x53,0xab,0x71,0xef,0x19}};
using L=long;

constexpr L bad=-997, invalid=-998, fail=-1000;
#pragma pack(push,4)
struct Buf {L input,ch;void* ptr[2];};
struct Chan {L ch,input,active,group,type;char name[32];};
struct Clock {L index,channel,group,current;char name[32];};
struct Stamp {DWORD hi,lo;};
struct CB {void (*swap)(L,L);void(*rate)(double);L(*msg)(L,L,void*,double*);void*(*time)(void*,L,L);};
#pragma pack(pop)
std::atomic<long> objects=0;
#include "Hardware.inc"
class Driver:public IUnknown {
 std::atomic<ULONG> refs{1};
 static constexpr int M=2048, R=16384;
 int N=512;
 bool inputs=false,used[2]{},configured=false;
 HANDLE quit{},ready{},thread{};
 std::atomic<L> status{0};
 float data[2][2][M]{},capture[2][2][M]{};
 float fifo[R][2]{},block[M][2]{};
 unsigned rd=0,wr=0;int left=0;
 bool primed=false;
 std::atomic<unsigned> discontinuities{},shortage{},overflows{},positionGaps{};
 CB cb{}; bool active[2]{}; int flip{};
 std::atomic<unsigned long long> frames{},ns{};
 Limiter lim{};
 std::atomic<unsigned> empty{},miss{},limited{},errors{},events{},minPad{};
 std::atomic<int> extra{0};
 int inputReserve()const{return 960;}
 int target()const{return N<=512?960+extra.load():(N==1024?1920:2880);}
 static constexpr auto key=L"Software\\UMC22 Pulse";
 static DWORD config(){
  DWORD v=10,len=sizeof v;
  if(RegGetValueW(HKEY_CURRENT_USER,key,L"Profile",RRF_RT_REG_DWORD,nullptr,&v,&len))return 10;
  return (v&7)>4?10:v&15;
 }
 // Active memory belongs to the host until disposeBuffers. Only publish
 // the new preferred size here, even if a reset is handled synchronously.
 std::atomic<DWORD> preferred{2};
 static constexpr L resetRequest=3,bufferSizeChange=4;
 void prepare(DWORD v){
  preferred.store(v);
  if(!configured){N=128<<(v&7);inputs=(v&8)!=0;}
 }
 bool requestProfile(DWORD v){
  prepare(v);
  const L wanted=128<<(v&7);
  const bool channels=inputs!=bool(v&8);
  if(!configured||(!channels&&N==wanted))return true;
  auto notify=cb.msg;
  if(!notify)return false;
  // A full reset also lets hosts re-query latency and the channel list.
  if(notify(resetRequest,0,nullptr,nullptr)==1)return true;
  return !channels&&notify(bufferSizeChange,wanted,nullptr,nullptr)==1;
 }
 static INT_PTR CALLBACK panel(HWND h,UINT m,WPARAM w,LPARAM l){
  auto d=(Driver*)GetWindowLongPtrW(h,DWLP_USER);
  if(m==WM_INITDIALOG){
   auto instance=(Driver*)l;
   if(!instance->configured){SetDlgItemTextW(h,IDOK,L"Save");SetDlgItemTextW(h,206,L"Offline settings. Use Show ASIO panel inside FL Studio to apply changes to a running session.");}
   SetWindowLongPtrW(h,DWLP_USER,l);DWORD v=config();
   CheckRadioButton(h,201,205,201+(v&7));CheckDlgButton(h,209,(v&8)?BST_CHECKED:BST_UNCHECKED);
   SetTimer(h,1,250,nullptr);return TRUE;
  }
  if(m==WM_TIMER&&d&&d->configured){
   wchar_t s[200];swprintf_s(s,L"%s  |  %d  |  Empty: %u  |  Gaps: %u\nLimited blocks: %u   |   I/O errors: %u",d->directOut?L"BEHRINGER ASIO":L"WASAPI shared",d->N,d->empty.load(),d->miss.load(),d->limited.load(),d->errors.load());
   SetDlgItemTextW(h,206,s);return TRUE;
  }
  if(m==WM_COMMAND&&LOWORD(w)==IDOK){
   DWORD v=IsDlgButtonChecked(h,209)?8:0;
   for(int i=0;i<5;i++)if(IsDlgButtonChecked(h,201+i))v|=i;
   if(RegSetKeyValueW(HKEY_CURRENT_USER,key,L"Profile",REG_DWORD,&v,sizeof v)){
    MessageBoxW(h,L"Cannot save profile.",L"UMC22",MB_OK);return TRUE;}
   EndDialog(h,100+v);return TRUE;
  }
  if(m==WM_CLOSE||(m==WM_COMMAND&&LOWORD(w)==IDCANCEL)){EndDialog(h,IDCANCEL);return TRUE;}
  return FALSE;
 }
 void generate(){
  LARGE_INTEGER t,f;QueryPerformanceFrequency(&f);QueryPerformanceCounter(&t);
  ns=(unsigned long long)(double(t.QuadPart)*1e9/f.QuadPart);
  if(inputs&&(used[0]||used[1])){
   if(!primed && wr-rd>=unsigned(N+inputReserve()))primed=true;
   bool valid=primed && wr-rd>=unsigned(N);
   for(int k=0;k<2;k++)for(int j=0;j<N;j++)capture[k][flip][j]=valid?fifo[(rd+j)%R][k]:0;
   if(valid)rd+=N;
   else if(primed){miss++;shortage++;primed=false;}
  }
  for(auto& c:data)std::fill_n(c[flip],N,0.f);
  cb.swap(flip,1);
  bool reduced=false;
  for(int j=0;j<N;j++){
   lim.process(data[0][flip][j],data[1][flip][j],block[j]);
   reduced|=lim.gain<0.999f;
  }
  if(reduced)limited++;
  frames+=N;flip^=1;left=N;
 }
#include "Native.inc"
 HRESULT engine(){
  ComPtr<IMMDeviceEnumerator> enumerator;
  TRY(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&enumerator)));
  ComPtr<IAudioClient> out,in;
  ComPtr<IAudioRenderClient> sink;
  ComPtr<IAudioCaptureClient> src;
  struct Handle{HANDLE h=CreateEventW(nullptr,FALSE,FALSE,nullptr);~Handle(){if(h)CloseHandle(h);}} tick,captureTick;
  if(!tick.h||!captureTick.h)return E_FAIL;
  auto open=[&](bool input,ComPtr<IAudioClient>&client)->HRESULT{
   ComPtr<IMMDevice> dev;
   TRY(enumerator->GetDevice(input?L"{0.0.1.00000000}.{520c7908-c9bd-49f3-a9b5-27f19858a0ee}":L"{0.0.0.00000000}.{1b3f8ef4-6f97-489d-8ad6-33306823cc13}",&dev));
   TRY(dev->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,(void**)client.GetAddressOf()));
   WAVEFORMATEX*fmt=nullptr;TRY(client->GetMixFormat(&fmt));
   bool ok=fmt->nSamplesPerSec==48000&&fmt->nChannels==2&&fmt->wBitsPerSample==32&&
    (fmt->wFormatTag==3||(fmt->wFormatTag==WAVE_FORMAT_EXTENSIBLE&&fmt->cbSize>=22&&((WAVEFORMATEXTENSIBLE*)fmt)->SubFormat.Data1==3));
   HRESULT hr=ok?client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_EVENTCALLBACK,input?1000000:std::max(1440,target())*10000000LL/48000,0,fmt,nullptr):AUDCLNT_E_UNSUPPORTED_FORMAT;
   CoTaskMemFree(fmt);return hr;
  };
  TRY(open(false,out));TRY(out->SetEventHandle(tick.h));
  TRY(out->GetService(IID_PPV_ARGS(&sink)));
  if(inputs&&(used[0]||used[1])){
   TRY(open(true,in));TRY(in->SetEventHandle(captureTick.h));TRY(in->GetService(IID_PPV_ARGS(&src)));TRY(in->Start());
  }
  UINT capacity=0;TRY(out->GetBufferSize(&capacity));
  UINT goal=std::min(capacity,UINT(target()));
  if(N<=512&&capacity>=1440)goal=1440;
  BYTE*bytes=nullptr;TRY(sink->GetBuffer(goal,&bytes));
  TRY(sink->ReleaseBuffer(goal,AUDCLNT_BUFFERFLAGS_SILENT));
  TRY(out->Start());status=S_OK;SetEvent(ready);
  UINT64 nextPosition=0;
  HANDLE waits[]={quit,tick.h,captureTick.h};
  while(true){
   DWORD w=WaitForMultipleObjects(src?3:2,waits,FALSE,2000);
   if(w==WAIT_OBJECT_0)break;
   if(w!=WAIT_OBJECT_0+1&&w!=WAIT_OBJECT_0+2)return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
   if(src){
    for(int p=0;p<16;p++){
     UINT n;DWORD flags;BYTE* b;
     TRY(src->GetNextPacketSize(&n));if(!n)break;
     UINT64 position=0;
     TRY(src->GetBuffer(&b,&n,&flags,&position,nullptr));
     if(nextPosition&&position!=nextPosition)positionGaps++;
     nextPosition=position+n;
     if((flags&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)&&wr){miss++;discontinuities++;}
     for(UINT j=0;j<n;j++){
      if(wr-rd>=R){rd+=N;miss++;overflows++;}
      for(int k=0;k<2;k++)fifo[wr%R][k]=(flags&AUDCLNT_BUFFERFLAGS_SILENT)?0:((float*)b)[2*j+k];
      wr++;
     }
     TRY(src->ReleaseBuffer(n));
    }
   }
   if(w==WAIT_OBJECT_0+2)continue;
   UINT pad;TRY(out->GetCurrentPadding(&pad));if(N<=512&&capacity>=1440){
    // Start with an extra period. Release it after a clean warm-up.
    if(pad<960&&events.load()<24)extra=480;
    if(events.load()>=24&&!extra.load()){
     if(!pad)extra=480;
     goal=UINT(target());
    }
   }
   if(pad>=goal)continue;
   UINT count=goal-pad;
   float staging[2880][2];
   for(UINT off=0;off<count;){
    if(!left)generate();
    int n=std::min(left,int(count-off));
    memcpy(staging+off,block+N-left,n*sizeof(block[0]));
    left-=n;off+=n;
   }
   TRY(out->GetCurrentPadding(&pad));if(!pad){empty++;if(N<=512&&capacity>=1440){extra=480;goal=1440;}}
   minPad=std::min(minPad.load(),pad);events++;
   TRY(sink->GetBuffer(count,&bytes));
   memcpy(bytes,staging,count*sizeof(staging[0]));TRY(sink->ReleaseBuffer(count,0));
  }
  out->Stop();if(in)in->Stop();return S_OK;
 }
 static DWORD WINAPI run(void* arg){
  auto d=(Driver*)arg;DWORD idx=0;
  auto task=AvSetMmThreadCharacteristicsW(L"Pro Audio",&idx);
  HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
  if(SUCCEEDED(hr)){hr=d->N<=256?d->nativeEngine():E_FAIL;
   if(FAILED(hr)&&d->status==E_PENDING)hr=d->engine();
   CoUninitialize();}
  if(FAILED(hr)){
   bool running=d->status==S_OK;
   d->errors++;d->status=hr;SetEvent(d->ready);
   if(running&&d->directOut&&d->cb.msg)d->cb.msg(resetRequest,0,nullptr,nullptr);
  }
  if(task)AvRevertMmThreadCharacteristics(task);return 0;
 }
public:
 Driver(){objects++;prepare(config());}
 ~Driver(){disposeBuffers();objects--;}
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r,void**p) override{if(!p)return E_POINTER;*p=nullptr;if(r!=id && r!=IID_IUnknown)return E_NOINTERFACE;*p=this;AddRef();return S_OK;}
 ULONG STDMETHODCALLTYPE AddRef() override{return ++refs;}
 ULONG STDMETHODCALLTYPE Release() override{auto n=--refs;if(!n)delete this;return n;}
 virtual L init(void*){return 1;}
 virtual void getDriverName(char*p){strcpy_s(p,32,"UMC22 Pulse");}
 virtual L getDriverVersion(){return 34;}
 virtual void getErrorMessage(char*p){sprintf_s(p,124,"UMC22 WASAPI %08lx. Check 48 kHz stereo, USB and Windows microphone access for desktop apps.",status.load());}
 virtual L start(){
  if(!configured||thread)return invalid;
  quit=CreateEventW(nullptr,TRUE,FALSE,nullptr);ready=CreateEventW(nullptr,TRUE,FALSE,nullptr);
  directIn=directOut=0;extra=0;frames=ns=0;rd=wr=left=flip=0;primed=false;lim={};status=E_PENDING;
  positionGaps=discontinuities=shortage=overflows=0;empty=miss=limited=errors=events=0;minPad=UINT_MAX;
  if(quit&&ready)thread=CreateThread(nullptr,0,run,this,0,nullptr);
  if(!thread||WaitForSingleObject(ready,5000)!=WAIT_OBJECT_0||FAILED(status.load())){stop();return fail;}
  if(directOut&&cb.msg&&cb.msg(1,6,nullptr,nullptr))cb.msg(6,0,nullptr,nullptr);
  return 0;
 }
 virtual L stop(){
  if(thread){SetEvent(quit);WaitForSingleObject(thread,INFINITE);CloseHandle(thread);thread=nullptr;}
  if(ready)CloseHandle(ready);if(quit)CloseHandle(quit);ready=quit=nullptr;return 0;
 }
 virtual L getChannels(L*a,L*b){*a=inputs?2:0;*b=2;return 0;}
 virtual L getLatencies(L*a,L*b){*a=inputs?(directIn?directIn.load():N+inputReserve()):0;*b=directOut?directOut.load():target()+Limiter::delay+N/2;return 0;}
 virtual L getBufferSize(L*a,L*b,L*c,L*d){*a=*b=*c=128<<(preferred.load()&7);*d=0;return 0;}
 virtual L canSampleRate(double r){return r==48000?0:-995;}
 virtual L getSampleRate(double*r){*r=48000;return 0;}
 virtual L setSampleRate(double r){return canSampleRate(r);}
 virtual L getClockSources(Clock*c,L*n){if(*n<1)return bad;*n=1;*c={0,-1,-1,1,"Internal"};return 0;}
 virtual L setClockSource(L i){return i?bad:0;}
 virtual L getSamplePosition(Stamp*p,Stamp*t){auto a=frames.load(),b=ns.load();*p={DWORD(a>>32),DWORD(a)};*t={DWORD(b>>32),DWORD(b)};return 0;}
 virtual L getChannelInfo(Chan*c){if((c->input&&!inputs)||unsigned(c->ch)>1)return bad;
  c->active=c->input?used[c->ch]:active[c->ch];c->group=0;c->type=19;
  strcpy_s(c->name,c->input?(c->ch?"Instrument 2 - INST":"Vocal 1 - MIC LINE"):(c->ch?"UMC22 R":"UMC22 L"));return 0;}
 virtual L createBuffers(Buf*b,L count,L size,CB* callbacks){
  if(configured||!callbacks||!callbacks->swap||!b||size<128||size>2048||(size&(size-1))||count<1||count>4)return bad;
  for(int i=0;i<count;i++)if((b[i].input&&!inputs)||unsigned(b[i].ch)>1)return bad;
  used[0]=used[1]=false;
  for(int i=0;i<count;i++)if(b[i].input)used[b[i].ch]=true;
  configured=true;N=size;
  memset(data,0,sizeof data);cb=*callbacks;
  for(int i=0;i<count;i++){if(!b[i].input)active[b[i].ch]=true;for(int j=0;j<2;j++)b[i].ptr[j]=(b[i].input?capture:data)[b[i].ch][j];}
  return 0;
 }
 virtual L disposeBuffers(){
  stop();
  directIn=directOut=0;configured=false;cb={};prepare(preferred.load());used[0]=used[1]=false;active[0]=active[1]=false;return 0;
 }
 virtual L controlPanel(){
  AddRef();
  const INT_PTR result=DialogBoxParamW((HINSTANCE)&__ImageBase,MAKEINTRESOURCEW(101),GetActiveWindow(),panel,(LPARAM)this);
  if(result>=100&&result<=115&&!requestProfile(DWORD(result-100)))
   MessageBoxW(GetActiveWindow(),L"Settings saved. The host declined the ASIO reset. Reopen this driver to apply.",L"UMC22 Pulse 3.4",MB_OK|MB_ICONINFORMATION);
  Release();return result==-1?fail:0;
 }
 virtual L future(L s,void*p){if(s==0x554d4303&&p){auto v=(unsigned*)p;v[0]=discontinuities;v[1]=shortage;v[2]=overflows;v[3]=positionGaps;return 0;}if(s!=0x554d4301||!p)return -1001;auto v=(unsigned*)p;v[0]=events;v[1]=minPad;v[2]=empty;v[3]=errors;v[4]=miss;return 0;}
 virtual L outputReady(){return -1001;}
};
class Factory:public IClassFactory{
 std::atomic<ULONG> refs{1};
public:
 Factory(){objects++;}
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r,void**p) override{if(!p)return E_POINTER;*p=nullptr;if(r!=IID_IClassFactory&&r!=IID_IUnknown)return E_NOINTERFACE;*p=this;AddRef();return S_OK;}
 ULONG STDMETHODCALLTYPE AddRef() override{return ++refs;}
 ULONG STDMETHODCALLTYPE Release() override{auto n=--refs;if(!n){objects--;delete this;}return n;}
 HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown*o,REFIID r,void**p) override{if(o)return CLASS_E_NOAGGREGATION;auto d=new Driver;auto hr=d->QueryInterface(r,p);d->Release();return hr;}
 HRESULT STDMETHODCALLTYPE LockServer(BOOL b) override{objects+=b?1:-1;return S_OK;}
};
#pragma comment(linker,"/export:DllGetClassObject")
#pragma comment(linker,"/export:DllCanUnloadNow")
STDAPI DllGetClassObject(REFCLSID c,REFIID r,void**p){if(c!=id)return CLASS_E_CLASSNOTAVAILABLE;auto f=new Factory;auto hr=f->QueryInterface(r,p);f->Release();return hr;}
STDAPI DllCanUnloadNow(){return objects?S_FALSE:S_OK;}
#ifdef RESET_TEST
#include "ResetTest.inc"
#endif
#ifdef TEST
std::atomic<int> calls=0;
long long busyTicks=0;
LARGE_INTEGER firstCall,lastCall;
int main(int argc,char**argv){
 Limiter lim;float x[2];float peak=0;
 for(int j=0;j<96000;j++){
  float a=j==0?4.f:float(sin(j*.07)*2);
  lim.process(a,a*.5f,x);
  if(j<96&&x[0])return 10;
  if(fabs(x[0])>0.89126f||fabs(x[0]-2*x[1])>1e-6)return 11;
  peak=std::max(peak,fabsf(x[0]));
 }
 if(peak<0.89)return 12;
 printf("Stereo limiter PASS %f\n",peak);
 auto m=LoadLibraryW(L"UMC22Pulse.dll");if(!m)return 1;
 auto entry=(decltype(&DllGetClassObject))GetProcAddress(m,"DllGetClassObject");
 int result=0;
 bool load=argc>1&&!strcmp(argv[1],"load");
 bool smallInputs=argc>1&&!strcmp(argv[1],"small-inputs");
 bool profiles=load||argc>1&&!strcmp(argv[1],"profiles");
 for(int i=0;i<(smallInputs?2:load?3:profiles?5:1);i++){
 IClassFactory*f{};Driver*d{};
 if(!entry||entry(id,IID_IClassFactory,(void**)&f)||f->CreateInstance(nullptr,id,(void**)&d))return 2;
 L N,a,c,g;d->getBufferSize(&a,&c,&N,&g);
 if(argc>1&&!strcmp(argv[1],"panel")){d->controlPanel();d->Release();f->Release();return 0;}
 bool duplex=smallInputs||argc>1&&!strcmp(argv[1],"input");
 if(profiles||smallInputs)N=128<<i;
 Buf b[4]={{0,0},{0,1},{1,0},{1,1}};LARGE_INTEGER freq;QueryPerformanceFrequency(&freq);
 busyTicks=(load||smallInputs)?freq.QuadPart*N*3/480000:0;
 CB cb={[](L,L){
  QueryPerformanceCounter(&lastCall);
  if(!calls++)firstCall=lastCall;
  if(busyTicks){LARGE_INTEGER t,u;QueryPerformanceCounter(&t);do{YieldProcessor();QueryPerformanceCounter(&u);}while(u.QuadPart-t.QuadPart<busyTicks);}
 }};
 if(!d->init(nullptr)||d->createBuffers(b,duplex?4:2,N,&cb))return 3;
 for(int j=0;j<2;j++){
  calls=0;if(d->start()){char msg[124];d->getErrorMessage(msg);puts(msg);return 4;}
  auto begin=GetTickCount64();Sleep(4000);auto ms=GetTickCount64()-begin;d->stop();
  unsigned stats[5]{};d->future(0x554d4301,stats);
  if(duplex){
   unsigned detail[4]{};
   d->future(0x554d4303,detail);
   printf("Discontinuities %u, FIFO shortages %u, overflows %u, position jumps %u\n",detail[0],detail[1],detail[2],detail[3]);
  }
  L il,ol;d->getLatencies(&il,&ol);printf("latency %ld + %ld\n",il,ol);
  double elapsed=double(lastCall.QuadPart-firstCall.QuadPart)/freq.QuadPart;
  int delta=int((calls.load()-1)*N-elapsed*48000);
  printf("Callback interval %.4f seconds\n",elapsed);
  if(elapsed<3.7||elapsed>4.5)result=5;
  printf("%ld frames / %llu ms: calls %d, events %u, min padding %u, empty %u, errors %u, input gaps %u, delta %d\n",N,ms,calls.load(),stats[0],stats[1],stats[2],stats[3],stats[4],delta);fflush(stdout);
  if(abs(delta)>N+1440||stats[2]||stats[3]||stats[4])result=5;
 }
 d->disposeBuffers();d->Release();f->Release();}
 FreeLibrary(m);return result;
}
#endif




#include "MicTest.inc"







