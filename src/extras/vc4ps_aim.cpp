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

static const float kSnapCone = DEGTORAD(25.0f);   // L2 pressed: a target this close to the crosshair is swung onto
static const float kFrictionCone = DEGTORAD(5.0f); // the crosshair this close to a target: the stick slowed
static const float kFriction = 0.45f;              // ... to this much
static const float kRange = 60.0f;                 // targets within (metres)
static const float kSnapMs = 350.0f;               // how long the swing goes on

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

void
AimAssist(CCam &cam, float &alphaOffset, float &betaOffset)
{
	static bool wasAiming;
	static CPed *snapTarget;
	static float snapMs;

	CPlayerPed *player = FindPlayerPed();
	if(player == nil || !aiming(player)){
		wasAiming = false;
		snapTarget = nil;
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

	// the target nearest the crosshair, in sight
	CPed *best = nil;
	float bestAngle = kSnapCone;
	bool snapStillThere = false;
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
		if(angle > kSnapCone)
			continue;
		if(!CWorld::GetIsLineOfSightClear(source, chest(ped), true, true, false, true, false, false))
			continue;
		if(ped == snapTarget)
			snapStillThere = true;
		if(angle < bestAngle){
			bestAngle = angle;
			best = ped;
		}
	}

	// L2 just pressed: swing onto the best target for a moment
	if(!wasAiming){
		wasAiming = true;
		snapTarget = best;
		snapMs = kSnapMs;
	}
	if(!snapStillThere)
		snapTarget = nil;

	// friction: over a target, the stick slower
	if(best != nil && bestAngle < kFrictionCone){
		alphaOffset *= kFriction;
		betaOffset *= kFriction;
	}

	// the swing: the camera's angles eased so the crosshair's ray meets the target's chest
	if(snapTarget != nil && snapMs > 0.0f){
		CVector to = chest(snapTarget) - source;
		to.Normalise();
		float wantAlpha, wantBeta;
		anglesOf(to, wantAlpha, wantBeta);
		wantAlpha -= crossAlpha;
		wantBeta -= crossBeta;
		const float k = 1.0f - Pow(0.7f, CTimer::GetTimeStep());
		alphaOffset += (wantAlpha - cam.Alpha) * k;
		betaOffset += wrap(wantBeta - cam.Beta) * k;
		snapMs -= CTimer::GetTimeStepInMilliseconds();
	}
}

}

#endif
