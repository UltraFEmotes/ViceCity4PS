// The PS4 installer (src/skel/sdl2/ps4_install.cpp) on the build machine: install_test FOLDER installs from the .iso
// files in FOLDER into FOLDER, as the console does with /data/GTAVC. Built and run by hand (ps4/README.md):
//   c++ -std=c++17 -DPS4_INSTALL_HOST_TEST -I<unshield include> ps4/tools/install_test.cpp \
//       src/skel/sdl2/ps4_install.cpp -L<unshield lib> -lunshield -o build/install_test
#include "../../src/skel/sdl2/ps4_install.h"
#include <stdio.h>

static void progress(const char *what, float fraction)
{
	static int last = -1;
	int pct = (int)(fraction * 100.0f);
	if(pct / 5 != last / 5){
		printf("[install] %3d%% %s\n", pct, what);
		last = pct;
	}
}

int main(int argc, char **argv)
{
	if(argc != 2){
		fprintf(stderr, "usage: install_test FOLDER\n");
		return 2;
	}
	std::string error = ps4::installFromDiscs(argv[1], {argv[1]}, progress);
	if(!error.empty()){
		fprintf(stderr, "failed: %s\n", error.c_str());
		return 1;
	}
	printf("installed: %s\n", ps4::gameInstalled(argv[1]) ? "yes" : "no");
	return 0;
}
