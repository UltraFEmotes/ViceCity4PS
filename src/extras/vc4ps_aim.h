#pragma once

// ViceCity4PS's GTA V-style aiming (VC4PS Settings > Aiming: GTA V): the free-aim camera (core/Cam.cpp,
// Process_FollowPedWithMouse) with aim assist - holding L2 with a gun swings the crosshair onto the nearest target
// near it, and the right stick slows down while the crosshair is over one.
#ifdef __PS4__

class CCam;

namespace vc4ps {

// the right stick's turn of the camera this frame (radians), adjusted
void AimAssist(CCam &cam, float &alphaOffset, float &betaOffset);

}

#endif
