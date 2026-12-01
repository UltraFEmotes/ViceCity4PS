#ifdef __PS4__

#include "common.h"
#include "vc4ps_aim.h"
#include "ps4.h"
#include "Camera.h"
#include "General.h"
#include "Pad.h"
#include "PlayerInfo.h"
#include "PlayerPed.h"
#include "Pools.h"
#include "Timer.h"
#include "WeaponInfo.h"
#include "World.h"
#include "Sprite2d.h"
#include "Draw.h"

namespace vc4ps {

static const float kSnapCone = DEGTORAD(25.0f);   // L2 pressed: a target this close to the crosshair is locked onto
static const float kHoldCone = DEGTORAD(45.0f);   // the lock kept while the target stays this close (it moves, you turn)
static const float kFrictionCone = DEGTORAD(5.0f); // the crosshair this close to a target: the stick slowed
static const float kFriction = 0.45f;              // ... to this much
static const float kRange = 60.0f;                 // targets within (metres)
static const float kSnapRate = 0.2f;               // the first swing: the angle left after one 50 Hz step
static const float kSnapMs = 150.0f;               // ... for this long
static const float kTrackRate = 0.55f;             // tracking a locked target afterwards
static const int kBreakStick = 80;                 // a right stick pushed this far (of 128) breaks the lock

static float
wrap(float angle)
{
	while(angle >= PI) angle -= 2*PI;
	while(angle < -PI) angle += 2*PI;
	return angle;
}

// a gun drawn and L2 held, in the GTA V aiming mode
static bool
aiming(CPlayerPed *player)
{
	if(ps4::gAiming != 0 || !CPad::GetPad(0)->GetTarget())
		return false;
	CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(player->GetWeapon()->m_eWeaponType);
	return info->m_eWeaponFire != WEAPON_FIRE_MELEE;
}

static CVector
chest(CPed *ped)
{
	return ped->GetPosition() + CVector(0.0f, 0.0f, 0.35f);
}

// the camera's angles (CCam's Alpha / Beta) that look along a direction
static void
anglesOf(const CVector &dir, float &alpha, float &beta)
{
	alpha = Asin(Clamp(dir.z, -1.0f, 1.0f));
	beta = Atan2(-dir.y, -dir.x);
}

static float blend;          // AimBlend
static bool onTarget;        // the crosshair over a target (CrosshairColour)
static uint32 hitTime;       // the last hit (DrawHitMarker)
static bool hitKilled;
static float kickAlpha, kickBeta; // the shot's kick still to come, applied over a few frames

float AimBlend(void) { return blend; }

CRGBA
CrosshairColour(void)
{
	return onTarget ? CRGBA(255, 60, 60, 255) : CRGBA(255, 255, 255, 255);
}

void
PlayerHit(bool kill)
{
	hitTime = CTimer::GetTimeInMilliseconds();
	hitKilled = kill;
}

// four short strokes around the crosshair for 150 ms (250 ms, red and wider, for a kill)
void
DrawHitMarker(float x, float y)
{
	const uint32 age = CTimer::GetTimeInMilliseconds() - hitTime;
	const uint32 life = hitKilled ? 250 : 150;
	if(hitTime == 0 || age > life)
		return;
	const float fade = 1.0f - (float)age / life;
	const CRGBA colour = hitKilled ? CRGBA(255, 40, 40, 255 * fade) : CRGBA(255, 255, 255, 255 * fade);
	const float gap = SCREEN_SCALE_X(hitKilled ? 9.0f : 7.0f), len = SCREEN_SCALE_X(hitKilled ? 7.0f : 5.0f);
	const float w = SCREEN_SCALE_X(2.0f);
	// a stroke a little away from the centre on each diagonal, drawn as a short row of squares
	for(int dx = -1; dx <= 1; dx += 2)
		for(int dy = -1; dy <= 1; dy += 2)
			for(float t = 0.0f; t <= len; t += w * 0.5f){
				const float px = x + dx * (gap + t) * 0.7071f, py = y + dy * (gap + t) * 0.7071f;
				CSprite2d::DrawRect(CRect(px - w / 2, py - w / 2, px + w / 2, py + w / 2), colour);
			}
}

// a shot: the clip's count went down (any gun, however it fires) - the camera kicked up and a little aside, by the
// weapon's damage, and the pad shaken
static void
detectShot(CPlayerPed *player)
{
	static int32 lastClip = -1;
	static eWeaponType lastWeapon;
	CWeapon *weapon = player->GetWeapon();
	if(weapon->m_eWeaponType == lastWeapon && weapon->m_nAmmoInClip < lastClip){
		CWeaponInfo *info = CWeaponInfo::GetWeaponInfo(weapon->m_eWeaponType);
		const float kick = DEGTORAD(Clamp(info->m_nDamage * 0.04f, 0.4f, 3.0f));
		kickAlpha += kick;
		kickBeta += kick * 0.25f * ((CGeneral::GetRandomNumber() & 1) ? 1.0f : -1.0f);
		CPad::GetPad(0)->StartShake(80, (uint8)Clamp(90 + info->m_nDamage * 2, 0, 255));
	}
	lastClip = weapon->m_nAmmoInClip;
	lastWeapon = weapon->m_eWeaponType;
}

// once every 2 s while aiming, what the assist sees (the boot trace): whether it runs at all, and its target
static void
report(int calls, bool aimingNow, CPed *target, float angle)
{
	static uint32 last;
	const uint32 now = CTimer::GetTimeInMilliseconds();
	if(now - last < 2000)
		return;
	last = now;
	char line[128];
	snprintf(line, sizeof(line), "aim: %d calls, aiming %d, target %p at %.1f degrees\n", calls, (int)aimingNow,
	         (void*)target, RADTODEG(angle));
	ps4::bootTrace(line);
}

// the target nearest the crosshair's ray within a cone, in sight (the locked one found again, if it still is)
static CPed *
findTarget(CPlayerPed *player, const CVector &source, const CVector &aim, float cone, CPed *locked, bool *lockedSeen,
           float *bestAngle)
{
	CPed *best = nil;
	*bestAngle = cone;
	*lockedSeen = false;
	CPedPool *pool = CPools::GetPedPool();
	for(int i = 0; i < pool->GetSize(); i++){
		CPed *ped = pool->GetSlot(i);
		if(ped == nil || ped == player || ped->DyingOrDead() || ped->bInVehicle)
			continue;
		CVector to = chest(ped) - source;
		const float dist = to.Magnitude();
		if(dist > kRange || dist < 0.5f)
			continue;
		to /= dist;
		const float angle = Acos(Clamp(DotProduct(to, aim), -1.0f, 1.0f));
		if(angle > kHoldCone)
			continue;
		if(!CWorld::GetIsLineOfSightClear(source, chest(ped), true, true, false, true, false, false))
			continue;
		if(ped == locked)
			*lockedSeen = true;
		if(angle < *bestAngle){
			*bestAngle = angle;
			best = ped;
		}
	}
	return best;
}

void
AimAssist(CCam &cam, float &alphaOffset, float &betaOffset)
{
	static int calls;
	static bool wasAiming, broken;
	static CPed *locked;
	static float sinceLock;
	calls++;

	CPlayerPed *player = FindPlayerPed();
	const bool aimingNow = player != nil && aiming(player);
	blend += ((aimingNow ? 1.0f : 0.0f) - blend) * (1.0f - Pow(0.6f, CTimer::GetTimeStep()));
	onTarget = false;

	// the kick: a third of what is left each 50 Hz step
	if(kickAlpha != 0.0f || kickBeta != 0.0f){
		const float k = 1.0f - Pow(0.66f, CTimer::GetTimeStep());
		alphaOffset += kickAlpha * k;
		betaOffset += kickBeta * k;
		kickAlpha -= kickAlpha * k;
		kickBeta -= kickBeta * k;
		if(Abs(kickAlpha) < 1e-4f && Abs(kickBeta) < 1e-4f)
			kickAlpha = kickBeta = 0.0f;
	}

	if(!aimingNow){
		report(calls, false, nil, 0.0f);
		wasAiming = broken = false;
		locked = nil;
		return;
	}
	detectShot(player);

	// the crosshair's ray (it sits off the screen's centre) and its angles against the camera's
	CVector source, target;
	TheCamera.Find3rdPersonCamTargetVector(100.0f, player->GetPosition(), source, target);
	CVector aim = target - source;
	aim.Normalise();
	float aimAlpha, aimBeta;
	anglesOf(aim, aimAlpha, aimBeta);
	const float crossAlpha = aimAlpha - cam.Alpha, crossBeta = wrap(aimBeta - cam.Beta);

	bool lockedSeen;
	float bestAngle;
	CPed *best = findTarget(player, source, aim, kSnapCone, locked, &lockedSeen, &bestAngle);

	// L2 just pressed: lock onto the best target; a target lost (dead, out of sight): the next one
	if(!wasAiming){
		wasAiming = true;
		broken = false;
		locked = best;
		sinceLock = 0.0f;
	}else if(locked != nil && !lockedSeen){
		locked = broken ? nil : best;
		sinceLock = 0.0f;
	}

	// the right stick pushed hard: the lock let go until L2 is pressed again
	CPad *pad = CPad::GetPad(0);
	if(Abs(pad->LookAroundLeftRight()) > kBreakStick || Abs(pad->LookAroundUpDown()) > kBreakStick){
		broken = true;
		locked = nil;
	}

	// friction: over a target, the stick slower
	if(best != nil && bestAngle < kFrictionCone){
		alphaOffset *= kFriction;
		betaOffset *= kFriction;
		onTarget = true;
	}

	// the lock: the camera's angles eased so the crosshair's ray meets the target's chest - fast at first, then
	// following it as it moves
	if(locked != nil){
		CVector to = chest(locked) - source;
		to.Normalise();
		float wantAlpha, wantBeta;
		anglesOf(to, wantAlpha, wantBeta);
		wantAlpha -= crossAlpha;
		wantBeta -= crossBeta;
		const float rate = sinceLock < kSnapMs ? kSnapRate : kTrackRate;
		const float k = 1.0f - Pow(rate, CTimer::GetTimeStep());
		alphaOffset += (wantAlpha - cam.Alpha) * k;
		betaOffset += wrap(wantBeta - cam.Beta) * k;
		sinceLock += CTimer::GetTimeStepInMilliseconds();
	}
	report(calls, true, locked, bestAngle);
}

}

#endif
