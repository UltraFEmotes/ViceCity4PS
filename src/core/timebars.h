#ifndef __GTA_TIMEBARS_H__
#define __GTA_TIMEBARS_H__

#ifdef TIMEBARS
void tbInit();
void tbStartTimer(int32, Const char*);
void tbEndTimer(Const char*);
void tbDisplay();
#elif defined(__PS4__)
// the PS4: the stage of the frame the main thread is in, for the watchdog (skel/sdl2/ps4.cpp) to name when it hangs
namespace ps4 { extern const char *volatile gStage; }
#define tbInit()
#define tbStartTimer(a, b) (ps4::gStage = (b))
#define tbEndTimer(a)
#define tbDisplay()
#else
#define tbInit()
#define tbStartTimer(a, b)
#define tbEndTimer(a)
#define tbDisplay()
#endif

#endif // __GTA_TIMEBARS_H__
