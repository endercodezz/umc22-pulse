#ifdef MIC_TEST
// Output buffers stay silent. Retain only aggregate levels.
static Buf audio[4]={{0,0},{0,1},{1,0},{1,1}};
static long framesPerBlock;
static float peak[2]{};
static unsigned countFrames,blocks;
static void measure(L flip,L){
 for(int ch=0;ch<2;ch++){
  auto samples=static_cast<float*>(audio[2+ch].ptr[flip]);
  for(int j=0;j<framesPerBlock;j++)
   if(std::isfinite(samples[j]))peak[ch]=std::max(peak[ch],fabsf(samples[j]));
 }
 countFrames+=framesPerBlock;blocks++;
}
int main(int argc,char**argv){
 bool installed=argc>1&&!strcmp(argv[1],"installed");
 auto m=LoadLibraryW(installed?L"C:\\Program Files\\UMC22 Pulse\\UMC22Pulse.dll":L"UMC22Pulse.dll");
 if(!m){puts("No driver DLL.");return 1;}
 auto entry=(decltype(&DllGetClassObject))GetProcAddress(m,"DllGetClassObject");
 IClassFactory*f{};Driver*d{};
 if(!entry||entry(id,IID_IClassFactory,(void**)&f)||f->CreateInstance(nullptr,id,(void**)&d))return 2;
 L inputs=0,outputs=0,a,c,g;
 if(!d->init(nullptr)||d->getChannels(&inputs,&outputs))return 3;
 d->getBufferSize(&a,&c,&framesPerBlock,&g);
 printf("Pulse %ld, ASIO inputs %ld, outputs %ld, buffer %ld\n",d->getDriverVersion(),inputs,outputs,framesPerBlock);
 if(inputs!=2){puts("Enable inputs in the driver panel first.");return 4;}
 for(L i=0;i<2;i++){Chan info{i,1};if(d->getChannelInfo(&info)||info.type!=19)return 5;printf("Input %ld: %s\n",i+1,info.name);}
 if(argc>2&&!strcmp(argv[2],"list")){d->Release();f->Release();FreeLibrary(m);return 0;}
 CB cb={measure};
 if(d->createBuffers(audio,4,framesPerBlock,&cb))return 6;
 puts("Speak into the microphone for 5 seconds. No recording or monitoring.");fflush(stdout);
 if(d->start()){char msg[124];d->getErrorMessage(msg);puts(msg);return 7;}
 Sleep(5000);d->stop();unsigned stats[5]{};d->future(0x554d4301,stats);
 unsigned detail[4]{};if(!d->future(0x554d4303,detail))printf("Windows discontinuities %u, FIFO shortages %u, overflows %u, position jumps %u\n",detail[0],detail[1],detail[2],detail[3]);
 printf("Frames %u, blocks %u, input gaps %u, output empty %u, errors %u\n",countFrames,blocks,stats[4],stats[2],stats[3]);
 for(int i=0;i<2;i++)if(peak[i]>0)printf("Input %d peak %.1f dBFS\n",i+1,20*log10(peak[i]));else printf("Input %d: digital silence\n",i+1);
 d->disposeBuffers();d->Release();f->Release();FreeLibrary(m);
 return countFrames<220000||stats[3]||stats[4]||!peak[0]?8:0;
}
#endif


