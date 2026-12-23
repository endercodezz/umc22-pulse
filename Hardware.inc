// ASIO uses the driver's CLSID as its interface ID.
struct Hardware: IUnknown {
 virtual L init(void*)=0;
 virtual void name(char*)=0;
 virtual L version()=0;
 virtual void error(char*)=0;
 virtual L start()=0;
 virtual L stop()=0;
 virtual L channels(L*,L*)=0;
 virtual L latency(L*,L*)=0;
 virtual L sizes(L*,L*,L*,L*)=0;
 virtual L canRate(double)=0;
 virtual L rate(double*)=0;
 virtual L setRate(double)=0;
 virtual L clocks(Clock*,L*)=0;
 virtual L clock(L)=0;
 virtual L position(Stamp*,Stamp*)=0;
 virtual L channel(Chan*)=0;
 virtual L create(Buf*,L,L,CB*)=0;
 virtual L dispose()=0;
};
