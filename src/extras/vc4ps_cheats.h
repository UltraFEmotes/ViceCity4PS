#pragma once

// ViceCity4PS's cheat menu (Options > VC4PS Settings > Cheats, core/MenuScreensCustom.cpp): the game's own cheats
// (core/Pad.cpp) as menu rows, and two that stay on - never wanted, god mode - kept up every frame.
#ifdef __PS4__

namespace vc4ps {

// the rows: each a CCFODynamic's draw (the text on the right) and button press (FEOPTION_ACTION_*)
wchar *NeverWantedDraw(bool *disabled, bool userHovering);
wchar *GodModeDraw(bool *disabled, bool userHovering);
wchar *CheatActionDraw(bool *disabled, bool userHovering);
wchar *VehicleDraw(bool *disabled, bool userHovering);
wchar *WeatherDraw(bool *disabled, bool userHovering);
wchar *WeaponsDraw(bool *disabled, bool userHovering);

void NeverWantedPress(int8 action);
void GodModePress(int8 action);
void HealthPress(int8 action);
void ArmourPress(int8 action);
void WeaponsPress(int8 action);
void MoneyPress(int8 action);
void WantedUpPress(int8 action);
void WantedClearPress(int8 action);
void VehiclePress(int8 action);
void WeatherPress(int8 action);
void FastClockPress(int8 action);
void SlowMotionPress(int8 action);
void PinkCarsPress(int8 action);
void BlackCarsPress(int8 action);
void FlyingCarsPress(int8 action);
void BlowUpCarsPress(int8 action);
void MayhemPress(int8 action);
void EveryoneAttacksPress(int8 action);

// every frame in play (skel/sdl2/sdl2.cpp): the toggles kept up
void UpdateCheats(void);

}

#endif
