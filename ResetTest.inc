#include <cassert>
// Integration host for the built DLL. Isolate HKCU inside this test process.
static L resets=0,changes=0,wanted=0;
static int mode=0,button=0;
static UINT_PTR timer;
static DWORD began;
static void CALLBACK clickTestButton(HWND,UINT,UINT_PTR,DWORD){
 HWND h=GetActiveWindow();
 if(GetTickCount()-began>4000)ExitProcess(33);
 if(!h||!GetDlgItem(h,201)||!GetDlgItem(h,209))return;
 KillTimer(nullptr,timer);
 if(button>=0){
  CheckRadioButton(h,201,205,201+(button&7));
  CheckDlgButton(h,209,(button&8)?BST_CHECKED:BST_UNCHECKED);
 }
 PostMessageW(h,WM_COMMAND,button<0?IDCANCEL:IDOK,0);
}
static void applyTest(Driver*d,int i){
 button=i;began=GetTickCount();timer=SetTimer(nullptr,0,30,clickTestButton);
 assert(timer&&d->controlPanel()==0);
}
static L sizeOfBlock(Driver*d){
 L lo,hi,p,g;assert(!d->getBufferSize(&lo,&hi,&p,&g));assert(lo==hi&&hi==p&&!g);return p;
}
int main(){
 HKEY root=nullptr,p=nullptr;
 wchar_t name[100];swprintf_s(name,L"Software\\Pulse_Test_%lu_%llu",GetCurrentProcessId(),GetTickCount64());
 DWORD disp=0;
 assert(!RegCreateKeyExW(HKEY_CURRENT_USER,name,0,nullptr,REG_OPTION_VOLATILE,KEY_ALL_ACCESS,nullptr,&root,&disp)&&disp==REG_CREATED_NEW_KEY);
 assert(!RegCreateKeyExW(root,L"Software\\UMC22 Pulse",0,nullptr,REG_OPTION_VOLATILE,KEY_ALL_ACCESS,nullptr,&p,nullptr));
 RegCloseKey(p);assert(!RegOverridePredefKey(HKEY_CURRENT_USER,root));
 auto m=LoadLibraryW(L"UMC22Pulse.dll");assert(m);
 auto entry=(decltype(&DllGetClassObject))GetProcAddress(m,"DllGetClassObject");
 IClassFactory*f{};Driver*d{};
 assert(entry&&!entry(id,IID_IClassFactory,(void**)&f)&&!f->CreateInstance(nullptr,id,(void**)&d));
 assert(d->init(nullptr)&&sizeOfBlock(d)==512);
 Buf b[2]={{0,0},{0,1}};
 CB cb={[](L,L){},nullptr,[](L s,L v,void*,double*)->L{
  if(s==3){resets++;return mode==0;}
  if(s==4){changes++;wanted=v;return 1;}return 0;
 }};
 assert(!d->createBuffers(b,2,512,&cb));
 applyTest(d,-1);applyTest(d,10);assert(!resets&&!changes);
 for(int i:{1,0,4,3,2,1}){
  auto count=resets;
  applyTest(d,i|8);
  assert(resets==count+1&&sizeOfBlock(d)==(128<<i));
  assert(!d->disposeBuffers()&&!d->createBuffers(b,2,sizeOfBlock(d),&cb));
  L inLatency,outLatency;
  assert(!d->getLatencies(&inLatency,&outLatency));
  assert(inLatency==sizeOfBlock(d)+960+(i>=2?sizeOfBlock(d):0));
  printf("Reset OK %ld\n",sizeOfBlock(d));
 }
 mode=1;applyTest(d,10);assert(changes==1&&wanted==512);
 assert(!d->disposeBuffers()&&!d->createBuffers(b,2,512,&cb));
 mode=0;applyTest(d,2);assert(resets==8&&changes==1);
 d->disposeBuffers();L ins,outs;d->getChannels(&ins,&outs);assert(ins==0);
 assert(!d->createBuffers(b,2,512,&cb));applyTest(d,9);assert(resets==9);
 assert(!d->disposeBuffers());L a,z;d->getChannels(&a,&z);assert(a==2&&z==2&&sizeOfBlock(d)==256);
 d->Release();f->Release();FreeLibrary(m);
 RegOverridePredefKey(HKEY_CURRENT_USER,nullptr);RegCloseKey(root);RegDeleteTreeW(HKEY_CURRENT_USER,name);
 puts("Apply, Cancel, unchanged, reset, fallback and inputs PASS");
}



