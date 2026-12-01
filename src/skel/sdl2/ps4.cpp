#ifdef __PS4__

#include "ps4.h"

#include <SDL.h>

#include <orbis/Pad.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/libkernel.h>

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ps4 {

static int32_t userId = -1;
static int32_t pad = -1;

void
notify(const char *message)
{
	printf("[ps4] %s\n", message);
	OrbisNotificationRequest request;
	memset(&request, 0, sizeof(request));
	request.type = NotificationRequest;
	request.targetId = -1;
	snprintf(request.message, sizeof(request.message), "GTA: Vice City\n%s", message);
	sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

void
exitToHome(int code)
{
	printf("[ps4] exit %d\n", code);
	fflush(stdout);
	sceSystemServiceLoadExec("exit", nullptr);
	_Exit(code); // (LoadExec returns only when it failed)
}

static bool
gameFile(const char *rel)
{
	char path[512];
	snprintf(path, sizeof(path), "%s/%s", kGameFolder, rel);
	struct stat st;
	return stat(path, &st) == 0;
}

// reVC's own files (gamefiles/ in the repository: updated text, fonts, the DualShock 4 button textures), carried in
// the package as /app0/gamefiles: copied into the game folder where missing or of another size.
static void
installGameFiles(const char *from, const char *to)
{
	DIR *dir = opendir(from);
	if(dir == nullptr)
		return;
	mkdir(to, 0755);
	while(struct dirent *e = readdir(dir)){
		if(e->d_name[0] == '.')
			continue;
		char src[512], dst[512];
		snprintf(src, sizeof(src), "%s/%s", from, e->d_name);
		snprintf(dst, sizeof(dst), "%s/%s", to, e->d_name);
		struct stat ss, ds;
		if(stat(src, &ss) != 0)
			continue;
		if(S_ISDIR(ss.st_mode)){
			installGameFiles(src, dst);
			continue;
		}
		if(stat(dst, &ds) == 0 && ds.st_size == ss.st_size)
			continue;
		FILE *in = fopen(src, "rb"), *out = in ? fopen(dst, "wb") : nullptr;
		if(in && out){
			char buf[65536];
			size_t n;
			while((n = fread(buf, 1, sizeof(buf), in)) > 0)
				fwrite(buf, 1, n, out);
			printf("[ps4] installed %s\n", dst);
		}
		if(in) fclose(in);
		if(out) fclose(out);
	}
	closedir(dir);
}

void
startup(void)
{
	mkdir(kGameFolder, 0755);
	char log[256];
	snprintf(log, sizeof(log), "%s/reVC.log", kGameFolder);
	freopen(log, "w", stdout);
	freopen(log, "a", stderr);
	setvbuf(stdout, nullptr, _IOLBF, 0);
	setvbuf(stderr, nullptr, _IONBF, 0);
	printf("[ps4] reVC - game folder %s\n", kGameFolder);
	sceSystemServiceHideSplashScreen();

	// the PC game's files: without them nothing can start
	if(!gameFile("data/gta_vc.dat") || !gameFile("models/gta3.img")){
		notify("Game files not found. Copy your PC GTA Vice City folder's contents (data, models, audio, ...) "
		       "into /data/GTAVC on the PS4.");
		sleep(6);
		exitToHome(2);
	}
	installGameFiles("/app0/gamefiles", kGameFolder);
	chdir(kGameFolder); // ps4/compat/ps4_paths.c: the current directory relative paths start from

	OrbisUserServiceInitializeParams param;
	memset(&param, 0, sizeof(param));
	param.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
	sceUserServiceInitialize(&param);
	if(sceUserServiceGetInitialUser(&userId) != 0)
		printf("[ps4] no initial user\n");
	if(scePadInit() == 0)
		pad = scePadOpen(userId, 0, 0, nullptr);
	printf("[ps4] pad handle %d\n", pad);

	// no SDL video (librw draws through Piglet); audio for OpenAL Soft's SDL2 backend, events for the main loop
	if(SDL_Init(SDL_INIT_TIMER | SDL_INIT_EVENTS | SDL_INIT_AUDIO) != 0)
		printf("[ps4] SDL_Init: %s\n", SDL_GetError());
}

static float
stick(uint8_t v)
{
	return v < 128 ? (v - 128) / 128.0f : (v - 128) / 127.0f;
}

bool
readPad(bool buttons[15], float axes[6])
{
	OrbisPadData data;
	memset(&data, 0, sizeof(data));
	if(pad < 0 || scePadReadState(pad, &data) != 0 || !data.connected)
		return false;
	static const uint32_t order[15] = {
		ORBIS_PAD_BUTTON_CROSS, ORBIS_PAD_BUTTON_CIRCLE, ORBIS_PAD_BUTTON_SQUARE, ORBIS_PAD_BUTTON_TRIANGLE,
		ORBIS_PAD_BUTTON_TOUCH_PAD, 0, ORBIS_PAD_BUTTON_OPTIONS, ORBIS_PAD_BUTTON_L3, ORBIS_PAD_BUTTON_R3,
		ORBIS_PAD_BUTTON_L1, ORBIS_PAD_BUTTON_R1, ORBIS_PAD_BUTTON_UP, ORBIS_PAD_BUTTON_DOWN, ORBIS_PAD_BUTTON_LEFT,
		ORBIS_PAD_BUTTON_RIGHT,
	};
	for(int i = 0; i < 15; i++)
		buttons[i] = order[i] && (data.buttons & order[i]) != 0;
	axes[0] = stick(data.leftStick.x);
	axes[1] = stick(data.leftStick.y);
	axes[2] = stick(data.rightStick.x);
	axes[3] = stick(data.rightStick.y);
	axes[4] = data.analogButtons.l2 / 255.0f;
	axes[5] = data.analogButtons.r2 / 255.0f;
	return true;
}

void
rumble(float large, float small)
{
	static uint16_t last = 0xFFFF;
	if(pad < 0)
		return;
	OrbisPadVibeParam vibe;
	vibe.lgMotor = (uint8_t)(large < 0 ? 0 : large > 1 ? 255 : large * 255.0f);
	vibe.smMotor = (uint8_t)(small < 0 ? 0 : small > 1 ? 255 : small * 255.0f);
	uint16_t now = (uint16_t)(vibe.lgMotor << 8 | vibe.smMotor);
	if(now != last){
		scePadSetVibration(pad, &vibe);
		last = now;
	}
}

}

#endif
