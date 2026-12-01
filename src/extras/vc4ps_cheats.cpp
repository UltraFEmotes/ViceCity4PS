#ifdef __PS4__

#include "common.h"
#include "vc4ps_cheats.h"
#include "Frontend.h"
#include "Font.h"
#include "ModelIndices.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Vehicle.h"
#include "Wanted.h"
#include "World.h"
#include "Automobile.h"
#include "Bike.h"
#include "General.h"
#include "Pools.h"
#include "Timer.h"

// the game's cheats (core/Pad.cpp), as its button codes run them
void WeaponCheat1();
void WeaponCheat2();
void WeaponCheat3();
void HealthCheat();
void ArmourCheat();
void MoneyCheat();
void WantedLevelUpCheat();
void WantedLevelDownCheat();
void VehicleCheat(int model);
void SunnyWeatherCheat();
void ExtraSunnyWeatherCheat();
void CloudyWeatherCheat();
void RainyWeatherCheat();
void FoggyWeatherCheat();
void FastTimeCheat();
void SlowTimeCheat();
void PinkCarsCheat();
void BlackCarsCheat();
void AllCarsHeliCheat();
void BlowUpCarsCheat();
void MayhemCheat();
void EverybodyAttacksPlayerCheat();

namespace vc4ps {

static bool neverWanted, godMode;
static int vehicle, weather, weapons;

static const struct { int model; const char *name; } vehicles[] = {
	{ MI_RHINO, "Rhino" }, { MI_INFERNUS, "Infernus" }, { MI_CHEETAH, "Cheetah" }, { MI_BANSHEE, "Banshee" },
	{ MI_DELUXO, "Deluxo" }, { MI_SABRETUR, "Sabre Turbo" }, { MI_HOTRING, "Hotring Racer" },
	{ MI_BLOODRA, "Bloodring Banger" }, { MI_ROMERO, "Romero's Hearse" }, { MI_LOVEFIST, "Love Fist" },
	{ MI_TRASH, "Trashmaster" }, { MI_CADDY, "Caddy" }, { MI_PCJ600, "PCJ-600" }, { MI_SANCHEZ, "Sanchez" },
	{ MI_FAGGIO, "Faggio" }, { MI_MAVERICK, "Maverick" }, { MI_SPARROW, "Sparrow" }, { MI_HUNTER, "Hunter" },
};
static const struct { void (*apply)(void); const char *name; } weathers[] = {
	{ SunnyWeatherCheat, "Sunny" }, { ExtraSunnyWeatherCheat, "Extra sunny" }, { CloudyWeatherCheat, "Cloudy" },
	{ RainyWeatherCheat, "Rainy" }, { FoggyWeatherCheat, "Foggy" },
};
static const struct { void (*apply)(void); const char *name; } weaponSets[] = {
	{ WeaponCheat1, "Thug's tools" }, { WeaponCheat2, "Professional" }, { WeaponCheat3, "Nutter" },
};

// a cheat only once a game is loaded: from the title screen there is no player to give it to
static bool
inGame(void)
{
	return !FrontEndMenuManager.m_bGameNotLoaded && FindPlayerPed() != nil;
}

static wchar *
text(const char *s)
{
	static wchar wide[64];
	AsciiToUnicode(s, wide);
	return wide;
}

static wchar *
onOff(bool on, bool *disabled)
{
	*disabled = !inGame();
	return text(on ? "ON" : "OFF");
}

wchar *NeverWantedDraw(bool *disabled, bool) { return onOff(neverWanted, disabled); }
wchar *GodModeDraw(bool *disabled, bool) { return onOff(godMode, disabled); }

wchar *
CheatActionDraw(bool *disabled, bool)
{
	*disabled = !inGame();
	return text(inGame() ? "" : "IN GAME ONLY");
}

// the rows with a choice: left / right pick, cross applies
static wchar *
choice(const char *name, bool *disabled)
{
	*disabled = !inGame();
	static char s[64];
	snprintf(s, sizeof(s), "< %s >", name);
	return text(s);
}

wchar *VehicleDraw(bool *disabled, bool) { return choice(vehicles[vehicle].name, disabled); }
wchar *WeatherDraw(bool *disabled, bool) { return choice(weathers[weather].name, disabled); }
wchar *WeaponsDraw(bool *disabled, bool) { return choice(weaponSets[weapons].name, disabled); }

static void
step(int *index, int count, int8 action)
{
	if(action == FEOPTION_ACTION_LEFT)
		*index = (*index + count - 1) % count;
	else if(action == FEOPTION_ACTION_RIGHT)
		*index = (*index + 1) % count;
}

// a plain cheat: on cross, in a game
#define CHEAT_ROW(press, cheat) \
	void press(int8 action) { if(action == FEOPTION_ACTION_SELECT && inGame()) cheat(); }

CHEAT_ROW(HealthPress, HealthCheat)
CHEAT_ROW(ArmourPress, ArmourCheat)
CHEAT_ROW(MoneyPress, MoneyCheat)
CHEAT_ROW(WantedUpPress, WantedLevelUpCheat)
CHEAT_ROW(WantedClearPress, WantedLevelDownCheat)
CHEAT_ROW(FastClockPress, FastTimeCheat)
CHEAT_ROW(SlowMotionPress, SlowTimeCheat)
CHEAT_ROW(PinkCarsPress, PinkCarsCheat)
CHEAT_ROW(BlackCarsPress, BlackCarsCheat)
CHEAT_ROW(FlyingCarsPress, AllCarsHeliCheat)
CHEAT_ROW(BlowUpCarsPress, BlowUpCarsCheat)
CHEAT_ROW(MayhemPress, MayhemCheat)
CHEAT_ROW(EveryoneAttacksPress, EverybodyAttacksPlayerCheat)

void
NeverWantedPress(int8 action)
{
	if(action == FEOPTION_ACTION_SELECT || action == FEOPTION_ACTION_LEFT || action == FEOPTION_ACTION_RIGHT)
		if(inGame())
			neverWanted = !neverWanted;
}

void
GodModePress(int8 action)
{
	if(action == FEOPTION_ACTION_SELECT || action == FEOPTION_ACTION_LEFT || action == FEOPTION_ACTION_RIGHT)
		if(inGame())
			godMode = !godMode;
}

void
WeaponsPress(int8 action)
{
	step(&weapons, ARRAY_SIZE(weaponSets), action);
	if(action == FEOPTION_ACTION_SELECT && inGame())
		weaponSets[weapons].apply();
}

void
VehiclePress(int8 action)
{
	step(&vehicle, ARRAY_SIZE(vehicles), action);
	if(action == FEOPTION_ACTION_SELECT && inGame())
		VehicleCheat(vehicles[vehicle].model);
}

void
WeatherPress(int8 action)
{
	step(&weather, ARRAY_SIZE(weathers), action);
	if(action == FEOPTION_ACTION_SELECT && inGame())
		weathers[weather].apply();
}

// --- the car the player drives

static bool flyingCar, waterCar, nitroCar, indestructible, ram;

static CVehicle *
playerCar(void)
{
	return inGame() ? FindPlayerVehicle() : nil;
}

bool CarFlies(CVehicle *vehicle) { return flyingCar && vehicle == playerCar(); }
bool CarHovers(CVehicle *vehicle) { return waterCar && vehicle == playerCar(); }
bool CarNitro(CVehicle *vehicle) { return nitroCar && vehicle == playerCar(); }

static wchar *
carToggle(bool on, bool *disabled)
{
	*disabled = playerCar() == nil;
	return text(*disabled ? "IN A CAR ONLY" : on ? "ON" : "OFF");
}

wchar *FlyingCarDraw(bool *disabled, bool) { return carToggle(flyingCar, disabled); }
wchar *WaterCarDraw(bool *disabled, bool) { return carToggle(waterCar, disabled); }
wchar *NitroCarDraw(bool *disabled, bool) { return carToggle(nitroCar, disabled); }
wchar *IndestructibleDraw(bool *disabled, bool) { return carToggle(indestructible, disabled); }
wchar *RamDraw(bool *disabled, bool) { return carToggle(ram, disabled); }

wchar *
CarActionDraw(bool *disabled, bool)
{
	*disabled = playerCar() == nil;
	return text(*disabled ? "IN A CAR ONLY" : "");
}

static void
toggle(bool *on, int8 action)
{
	if((action == FEOPTION_ACTION_SELECT || action == FEOPTION_ACTION_LEFT || action == FEOPTION_ACTION_RIGHT) &&
	   playerCar() != nil)
		*on = !*on;
}

void FlyingCarPress(int8 action) { toggle(&flyingCar, action); }
void WaterCarPress(int8 action) { toggle(&waterCar, action); }
void NitroCarPress(int8 action) { toggle(&nitroCar, action); }
void IndestructiblePress(int8 action) { toggle(&indestructible, action); }
void RamPress(int8 action) { toggle(&ram, action); }

void
RepairPress(int8 action)
{
	CVehicle *car = playerCar();
	if(action != FEOPTION_ACTION_SELECT || car == nil)
		return;
	if(car->IsCar())
		((CAutomobile*)car)->Fix();
	else if(car->IsBike())
		((CBike*)car)->Fix();
	car->m_fHealth = 1000.0f;
}

void
FlipPress(int8 action)
{
	CVehicle *car = playerCar();
	if(action != FEOPTION_ACTION_SELECT || car == nil)
		return;
	// upright, facing the way it faced, a little above where it was
	const CVector pos = car->GetPosition() + CVector(0.0f, 0.0f, 1.0f);
	const float heading = car->GetForward().Heading();
	car->SetHeading(heading);
	car->SetPosition(pos);
	car->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
	car->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
	car->GetMatrix().UpdateRW();
	car->UpdateRwFrame();
}

void
BoostPress(int8 action)
{
	CVehicle *car = playerCar();
	if(action != FEOPTION_ACTION_SELECT || car == nil)
		return;
	// forward, about 100 km/h more
	car->m_vecMoveSpeed += car->GetForward() * 0.55f;
}

void
PaintPress(int8 action)
{
	CVehicle *car = playerCar();
	if(action != FEOPTION_ACTION_SELECT || car == nil)
		return;
	car->m_currentColour1 = CGeneral::GetRandomNumber() % 95;
	car->m_currentColour2 = CGeneral::GetRandomNumber() % 95;
}

// indestructible and the battering ram change the car itself: what they changed is put back when they go off or the
// player gets out (if the car still exists)
static struct {
	CVehicle *car;
	bool bullet, fire, explosion, collision, melee;
	float mass, turnMass;
} changed;

static bool
vehicleExists(CVehicle *vehicle)
{
	CVehiclePool *pool = CPools::GetVehiclePool();
	for(int i = 0; i < pool->GetSize(); i++)
		if(pool->GetSlot(i) == vehicle)
			return true;
	return false;
}

static void
restoreCar(void)
{
	if(changed.car != nil && vehicleExists(changed.car)){
		changed.car->bBulletProof = changed.bullet;
		changed.car->bFireProof = changed.fire;
		changed.car->bExplosionProof = changed.explosion;
		changed.car->bCollisionProof = changed.collision;
		changed.car->bMeleeProof = changed.melee;
		changed.car->m_fMass = changed.mass;
		changed.car->m_fTurnMass = changed.turnMass;
	}
	changed.car = nil;
}

static void
updateCar(void)
{
	CVehicle *car = playerCar();
	if(car != changed.car || !(indestructible || ram)){
		restoreCar();
		if(car == nil || !(indestructible || ram))
			return;
		changed.car = car;
		changed.bullet = car->bBulletProof;
		changed.fire = car->bFireProof;
		changed.explosion = car->bExplosionProof;
		changed.collision = car->bCollisionProof;
		changed.melee = car->bMeleeProof;
		changed.mass = car->m_fMass;
		changed.turnMass = car->m_fTurnMass;
	}
	if(indestructible){
		car->bBulletProof = car->bFireProof = car->bExplosionProof = car->bCollisionProof = car->bMeleeProof = true;
		car->m_fHealth = Max(car->m_fHealth, 1000.0f);
	}else{
		car->bBulletProof = changed.bullet;
		car->bFireProof = changed.fire;
		car->bExplosionProof = changed.explosion;
		car->bCollisionProof = changed.collision;
		car->bMeleeProof = changed.melee;
	}
	// the ram: ten times heavier, so what it hits gives way and it keeps its speed (walls still stop it)
	car->m_fMass = changed.mass * (ram ? 10.0f : 1.0f);
	car->m_fTurnMass = changed.turnMass * (ram ? 10.0f : 1.0f);
}

void
UpdateCheats(void)
{
	if(!inGame())
		return;
	updateCar();
	CPlayerPed *player = FindPlayerPed();
	if(neverWanted && player->m_pWanted->GetWantedLevel() > 0)
		player->m_pWanted->SetWantedLevel(0);
	if(godMode){
		player->m_fHealth = Max(player->m_fHealth, 100.0f);
		if(CVehicle *car = FindPlayerVehicle())
			car->m_fHealth = Max(car->m_fHealth, 1000.0f);
	}
}

}

#endif
