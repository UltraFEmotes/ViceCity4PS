#pragma once

// ViceCity4PS's cheat menu (Options > VC4PS Settings > Cheats, core/MenuScreensCustom.cpp): the game's own cheats
// (core/Pad.cpp) as menu rows, and two that stay on - never wanted, god mode - kept up every frame.
#ifdef __PS4__

class CVehicle;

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

// the car the player drives (Cheats > Vehicle): toggles that follow the player into any car, and one-off actions
wchar *FlyingCarDraw(bool *disabled, bool userHovering);
wchar *WaterCarDraw(bool *disabled, bool userHovering);
wchar *NitroCarDraw(bool *disabled, bool userHovering);
wchar *IndestructibleDraw(bool *disabled, bool userHovering);
wchar *RamDraw(bool *disabled, bool userHovering);
wchar *CarActionDraw(bool *disabled, bool userHovering);
void FlyingCarPress(int8 action);
void WaterCarPress(int8 action);
void NitroCarPress(int8 action);
void IndestructiblePress(int8 action);
void RamPress(int8 action);
void RepairPress(int8 action);
void FlipPress(int8 action);
void BoostPress(int8 action);
void PaintPress(int8 action);

// asked by the car's physics (vehicles/Automobile.cpp): this car flies as a helicopter / drives on water / has nitro
// and jumps on the horn - the player's, with the toggle on
bool CarFlies(CVehicle *vehicle);
bool CarHovers(CVehicle *vehicle);
bool CarNitro(CVehicle *vehicle);

// asked by collisions (entities/Physical.cpp, ApplyCollision): how many times heavier an object counts - the player's
// car with the battering ram on, so what it hits flies off and it keeps its line (its handling unchanged)
float CollisionMassFactor(const void *physical);

// every frame in play (skel/sdl2/sdl2.cpp): the toggles kept up
void UpdateCheats(void);

}

#endif
