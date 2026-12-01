// The PS4 build's platform pieces for the SDL2 skeleton (ps4/README.md): what SDL can't do there (OpenOrbis's SDL2 has
// no GL video and no game controller mapping for the DualShock 4) and the console's start and end.
#pragma once
#ifdef __PS4__

namespace ps4 {

// The game's folder: the PC game's files (data/, models/, audio/, ...) copied here, plus reVC.ini, userfiles/ (saves)
// and reVC.log.
constexpr const char *kGameFolder = "/data/GTAVC";

// First thing in main: stdout / stderr into reVC.log, the game folder as the current directory, the user and pad
// services, SDL (events, timer, audio). Without the game's files: a notification and back to the home screen.
void startup(void);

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

}

#endif
