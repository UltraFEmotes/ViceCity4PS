// The PS4 build's installer (ps4/README.md): GTA Vice City installed from the two PC disc images on the console itself, so
// only two files have to be copied over. Disc 1's InstallShield cabinets (data1.hdr / data1.cab / data2.cab) hold the
// game - the "App Executables" file group is the game folder -, disc 2's Audio/ the radio stations and cutscene audio.
// Portable C++ (no PS4 calls): ps4/tools/install_test.cpp runs it on the build machine against unshield's own output.
#pragma once

#include <string>
#include <vector>

namespace ps4 {

// The game's files are there (data/gta_vc.dat, models/gta3.img and the radio).
bool gameInstalled(const char *folder);

// The PC discs among the .iso files in `imageFolders` (in that order; disc 1: data1.hdr at the root, disc 2: Audio/),
// installed into `folder`. `progress` (may be null) is told what is being done and how far, 0..1. "" on success, else
// what went wrong, for the player.
using InstallProgress = void (*)(const char *what, float fraction);
std::string installFromDiscs(const char *folder, const std::vector<std::string> &imageFolders, InstallProgress progress);

}
