#pragma once
#include <stdint.h>
enum Button : unsigned {Gas=1,Brake=2,Left=4,Right=8,Hand=16,Start=32,Pause=64,Map=128,Reset=256,Use=512,CityMap=1024,TimeKey=2048,Action=4096,NextWeapon=8192,PrevWeapon=16384,SaveGame=32768,Collect=65536};
bool typeKey(int index);
constexpr unsigned Horn=1u<<17,Job=1u<<18,Jump=1u<<19,Reload=1u<<20;
constexpr unsigned Duck=1u<<21,Kick=1u<<22;
constexpr unsigned DoorKey=1u<<23;
constexpr unsigned CameraKey=1u<<24;
constexpr unsigned AimKey=1u<<25;
// A release and a new press can both be queued during a single LCD frame.
constexpr unsigned WTap=1u<<26,WPair=1u<<27,RunKey=1u<<28;
constexpr unsigned LookLeft=1u<<29,LookRight=1u<<30;
extern uint16_t screen[135][240];
void tick(unsigned keys,float dt);
void loading(int percent);
void bootError(const char* reason);
const char* gameStatus();
bool beginBenchmark();
bool rotateBenchmark(int frame);
#ifdef SA_WITH_AUDIO
void flushDisplay(int keep=0);
int effectSamples(const int16_t*,int);
void progress(int percent);
bool playSamples(const int16_t* stereo,int count);
void voiceEvent(int page);
#else
inline void flushDisplay(int keep=0){(void)keep;}
inline int effectSamples(const int16_t*,int n){return n;}
inline void progress(int){}
inline bool playSamples(const int16_t*,int){return true;}
inline void voiceEvent(int){}
#endif
