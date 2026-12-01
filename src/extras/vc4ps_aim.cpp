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

namespace vc4ps {

static const float kSnapCone = DEGTORAD(25.0f);   // L2 pressed: a target this close to the crosshair is locked onto
static const float kHoldCone = DEGTORAD(45.0f);   // the lock kept while the target stays this close (it moves, you turn)
static const float kFrictionCone = DEGTORAD(5.0f); // the crosshair this close to a target: the stick slowed
static const float kFriction = 0.45f;              // ... to this much
static const float kRange = 60.0f;                 // targets within (metres)
static const float kSnapRate = 0.55f;              // the first swing: the angle left after one 50 Hz step
static const float kTrackRate = 0.75f;             // tracking a locked target afterwards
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
	if(!aimingNow){
		report(calls, false, nil, 0.0f);
		wasAiming = broken = false;
		locked = nil;
		return;
	}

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
		const float rate = sinceLock < 350.0f ? kSnapRate : kTrackRate;
		const float k = 1.0f - Pow(rate, CTimer::GetTimeStep());
		alphaOffset += (wantAlpha - cam.Alpha) * k;
		betaOffset += wrap(wantBeta - cam.Beta) * k;
		sinceLock += CTimer::GetTimeStepInMilliseconds();
	}
	report(calls, true, locked, bestAngle);
}

}

#endif
