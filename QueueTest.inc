#include <cassert>
// Advance the USB clock inside the host callback. This reproduces a late
// mix deterministically without opening the real device or sleeping.
struct QueueTest{
 Driver d;
 L io[4][2048]{};
 unsigned clock=0,blocks=0,lead=0,worker=0;
 inline static QueueTest* current=nullptr;
 static L sample(unsigned frame){return (int(frame%4096)-2048)*65536;}
 void tick(){
  for(int j=0;j<d.packet;j++){
   io[2][j]=sample(clock+j);
   io[3][j]=-io[2][j];
  }
  d.transfer(0);
  for(int j=0;j<d.packet;j++){
   unsigned delay=lead+Limiter::delay;
   L expected=clock+j<delay?0:sample(clock+j-delay);
   assert(io[0][j]==expected&&io[1][j]==-expected);
  }
  clock+=d.packet;
 }
 void mix(L flip){
  for(int k=0;k<2;k++)for(int j=0;j<d.N;j++){
   float x=d.capture[k][flip][j];
   assert(x==(k?-1:1)*sample(blocks*d.N+j)/2147483648.f);
   d.data[k][flip][j]=x;
  }
  // One 175% spike every eight blocks, 75% otherwise.
  unsigned work=(d.N>=512&&blocks%8==2)?7:3;
  worker=std::max(worker,clock)+d.N*work/4;
  while(clock+d.packet<=worker)tick();
  blocks++;
 }
 void run(int size,int packet){
  current=this;
  d.N=size;d.packet=packet;d.inputs=d.used[0]=d.used[1]=true;
  d.wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);assert(d.wake);
  d.cb.swap=[](L i,L){current->mix(i);};
  for(int k=0;k<4;k++)d.hw[k].ptr[0]=io[k];
  d.minPad=UINT_MAX;
  d.streaming=true;
  lead=d.initialLead();
  if(size<=256)assert(lead==size+std::max(size,192)+packet);
  d.produced=lead;
  while(blocks<256){
   while(d.received.load()-d.consumed.load()<unsigned(size))tick();
   assert(d.mixNative(true));
  }
  assert(!d.empty&&!d.miss&&!d.overflows&&!d.shortage);
  printf("Queue PASS block %d packet %d min remaining %u frames\n",size,packet,d.minPad.load());
  CloseHandle(d.wake);d.wake=nullptr;
 }
};
int main(){
 for(int n:{128,256,512,1024,2048})for(int p:{48,96,192,n}){

  auto test=new QueueTest;
  test->run(n,p);delete test;
 }
}

