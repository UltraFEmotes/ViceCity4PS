// The PS4 build's platform pieces for the SDL2 skeleton (ps4/README.md): what SDL can't do there (OpenOrbis's SDL2 has
// no GL video and no game controller mapping for the DualShock 4) and the console's start and end.
#pragma once
#ifdef __PS4__

#include <stdint.h>

namespace ps4 {

// The game's folder: the PC game's files (data/, models/, audio/, ...) copied here, plus reVC.ini, userfiles/ (saves)
// and reVC.log.
constexpr const char *kGameFolder = "/data/GTAVC";

// First thing in main: stdout / stderr into reVC.log, the game folder as the current directory, the user and pad
// services, SDL (events, timer, audio). Without the game's files: a notification and back to the home screen.
void startup(void);
void bootTrace(const char *message);
// the main thread finished a frame (the watchdog's measure)
void frameDone(void);
extern int logFd;
extern const char *volatile gStage, *volatile gGlCall;

// The DualShock 4 in SDL_GameControllerButton order (A B X Y BACK GUIDE START LSTICK RSTICK LSHOULDER RSHOULDER
// DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT) and axes -1..1 (left x, left y, right x, right y) and 0..1 (L2, R2).
// False when no pad is connected.
bool readPad(bool buttons[15], float axes[6]);

// The pad's motors, 0..1 (large, small).
void rumble(float large, float small);

// A system notification on the screen (and the line in reVC.log).
void notify(const char *message);

// Back to the home screen: the way a PS4 app ends (returning from main crashes it).
[[noreturn]] void exitToHome(int code);

// The pause menu's Options > PS4 Settings page (core/MenuScreensCustom.cpp), kept in reVC.ini [PS4].
extern int8_t gLayout;    // controls: 0 GTA V's layout, 1 the classic one (ControllerConfig.cpp)
extern int8_t gLightBar;  // 0 the wanted level (flashing red / blue) and otherwise the health colour, 1 the system's
extern int8_t gVibration; // 0 off, 1 normal, 2 strong
extern int8_t gFrameRate; // 0 30 fps, 1 60 fps, 2 unlocked
extern int8_t gFpsCounter; // 0 off, 1 on: frames a second in a corner
extern int8_t gAiming;     // 0 GTA V (free aim with aim assist, extras/vc4ps_aim.cpp), 1 lock-on (the game's Classic
                           // controls), 2 free aim (the PC's Standard controls, no assist)
float framesPerSecond(void);

// The page's text: keys the game's .gxt files don't have (CText::Get asks here last), or null.
const uint16_t *text(const char *key);

// The DualShock 4's light bar; resetLightBar gives it back to the system.
void lightBar(uint8_t r, uint8_t g, uint8_t b);
void resetLightBar(void);

}

#endif
