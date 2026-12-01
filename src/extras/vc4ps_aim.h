#pragma once

// ViceCity4PS's GTA V-style aiming (VC4PS Settings > Aiming: GTA V): the free-aim camera (core/Cam.cpp,
// Process_FollowPedWithMouse) with aim assist - holding L2 with a gun swings the crosshair onto the nearest target
// near it, and the right stick slows down while the crosshair is over one.
#ifdef __PS4__

class CCam;

namespace vc4ps {

// the right stick's turn of the camera this frame (radians), adjusted; also the shot's kick
void AimAssist(CCam &cam, float &alphaOffset, float &betaOffset);

// 0 (not aiming) to 1 (aiming), eased: the free-aim camera's zoom and over-the-shoulder offset (core/Cam.cpp)
float AimBlend(void);

// the crosshair (renderer/Hud.cpp): red over a target; the hit marker after a shot lands
CRGBA CrosshairColour(void);
void DrawHitMarker(float x, float y);

// a ped hurt by the player's gun (peds/PedFight.cpp, CPed::InflictDamage), and whether it kills
void PlayerHit(bool kill);

}

#endif
