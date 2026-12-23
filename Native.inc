 // Behringer's callback only copies samples. Keep plug-ins on the Pulse
 // thread so a full mix block need not finish in one 48-frame USB tick.
 inline static std::atomic<Driver*> owner{nullptr};
 Buf hw[4]{};
 L packet=0;
 HANDLE wake{};
 std::atomic<L> directIn{0},directOut{0};
 std::atomic<unsigned> received{},consumed{},sent{},produced{};
 float incoming[R][2]{},outgoing[R][2]{};
 std::atomic<bool> resetNeeded{},streaming{};
 static L hardwareMessage(L code,L value,void*,double*){
  if(code==1)return value==2||value==3||value==5;
  if(code==2)return 2;
  if(code==3||code==5){
   auto p=owner.load();
   if(p){p->resetNeeded=true;SetEvent(p->wake);}
   return 1;
  }
  return 0;
 }
 static void hardwareSwap(L index,L){
  auto p=owner.load();
  if(p)p->transfer(index);
 }
 void transfer(L index){
  const unsigned n=packet;
  if(!streaming.load()){
   for(int k=0;k<2;k++)memset(hw[k].ptr[index],0,n*sizeof(L));
   SetEvent(wake);return;
  }
  unsigned w=received.load(),r=sent.load();
  unsigned take=std::min(n,produced.load()-r);
  if(take<n)empty++;
  bool space=w-consumed.load()<=R-n;
  for(unsigned j=0;j<n;j++){
   for(int k=0;k<2;k++){
    if(space&&inputs&&(used[0]||used[1]))
     incoming[(w+j)%R][k]=static_cast<L*>(hw[2+k].ptr[index])[j]/2147483648.f;
    float sample=j<take?outgoing[(r+j)%R][k]:0;
    static_cast<L*>(hw[k].ptr[index])[j]=L(sample*2147483648.f);
   }
  }
  sent=r+take;
  if(space)received=w+n;
  else{miss++;overflows++;}
  events++;SetEvent(wake);
 }
 // One block to collect input, then two block periods for the mix
 // on large profiles. Preserve the existing vocal profiles.
 unsigned initialLead()const{
  return N+packet+(N>=512?2*N:std::max(N,192));
 }
 bool mixNative(bool recording){
    unsigned r=consumed.load(),o=produced.load();
    if(o-sent.load()>R-N)return false;
    if(recording){
     for(int j=0;j<N;j++,wr++)for(int k=0;k<2;k++)fifo[wr%R][k]=incoming[(r+j)%R][k];
     primed=true;
    }
    consumed=r+N;
    generate();
    for(int j=0;j<N;j++)for(int k=0;k<2;k++)outgoing[(o+j)%R][k]=block[j][k];
    produced=o+N;
    minPad=std::min(minPad.load(),o-sent.load());
    return true;
 }
 HRESULT nativeEngine(){
  Driver* expected=nullptr;
  if(!owner.compare_exchange_strong(expected,this))return E_FAIL;
  struct Guard{Driver*d;~Guard(){owner=nullptr;if(d->wake)CloseHandle(d->wake);d->wake=nullptr;}} guard{this};
  wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
  if(!wake)return E_FAIL;
  GUID g={0x581abe50,0x4577,0x45c8,{0xb4,0x1f,0xf2,0x02,0xc4,0x5d,0x32,0xae}};
  ComPtr<Hardware> device;
  TRY(CoCreateInstance(g,nullptr,CLSCTX_INPROC_SERVER,g,(void**)device.GetAddressOf()));
  if(!device->init(nullptr))return E_FAIL;
  double rate=0;L a,b,s;
  if(device->rate(&rate)||rate!=48000||device->sizes(&a,&b,&packet,&s)||packet<=0||packet>std::max(N,256))return E_FAIL;
  const bool recording=inputs&&(used[0]||used[1]);
  int count=recording?4:2;
  for(int i=0;i<count;i++){
   Chan info{i%2,i/2};
   if(device->channel(&info)||info.type!=18)return E_FAIL;
   hw[i]={i/2,i%2};
  }
  CB callbacks{hardwareSwap,[](double){hardwareMessage(3,0,nullptr,nullptr);},hardwareMessage};
  resetNeeded=false;streaming=false;
  if(device->create(hw,count,packet,&callbacks))return E_FAIL;
  struct Buffers{Hardware*h;~Buffers(){h->dispose();}} cleanup{device.Get()};
  if(device->latency(&a,&b))return E_FAIL;
  unsigned lead=initialLead();
  received=consumed=sent=0;produced=lead;
  memset(outgoing,0,lead*sizeof(outgoing[0]));
  directIn=a+N;directOut=b+lead-N+Limiter::delay;
  if(device->start()){directIn=directOut=0;return E_FAIL;}
  if(WaitForSingleObject(wake,1500)!=WAIT_OBJECT_0){
   device->stop();directIn=directOut=0;return E_FAIL;
  }
  // The USB driver can burst stale packets at startup. Drain them
  // before exposing a sample clock to the host.
  if(WaitForSingleObject(quit,250)!=WAIT_TIMEOUT||resetNeeded){
   device->stop();directIn=directOut=0;return E_FAIL;
  }
  streaming=true;
  status=S_OK;SetEvent(ready);
  HANDLE waits[]={quit,wake};
  HRESULT result=S_OK;
  for(;;){
   DWORD w=WaitForMultipleObjects(2,waits,FALSE,2000);
   if(w==WAIT_OBJECT_0)break;
   if(w!=WAIT_OBJECT_0+1||resetNeeded){result=E_FAIL;break;}
   while(received.load()-consumed.load()>=unsigned(N)){
    if(!mixNative(recording)){result=E_FAIL;break;}
    if(WaitForSingleObject(quit,0)==WAIT_OBJECT_0)break;
   }
   if(FAILED(result))break;
  }
  streaming=false;
  device->stop();
  return result;
 }




