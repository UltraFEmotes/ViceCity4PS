#ifdef __PS4__

#include "ps4.h"
#include "ps4_install.h"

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
#include <string>

namespace ps4 {

static int32_t userId = -1;
static int32_t pad = -1;

int8_t gLayout = 0;
int8_t gLightBar = 0;
int8_t gVibration = 1;
int8_t gFrameRate = 0;

const uint16_t *
text(const char *key)
{
	static const struct { const char *key, *text; } table[] = {
		{ "FEO_PS4", "PS4 Settings" },
		{ "FEP_LAY", "Controls layout" },
		{ "FEP_GTV", "GTA V" },
		{ "FEP_CLS", "Classic" },
		{ "FEP_LBR", "Light bar" },
		{ "FEP_LBG", "Wanted level / health" },
		{ "FEP_VIB", "Vibration" },
		{ "FEP_NRM", "Normal" },
		{ "FEP_STR", "Strong" },
		{ "FEP_FPS", "Frame rate" },
		{ "FEP_F30", "30 FPS" },
		{ "FEP_F60", "60 FPS" },
		{ "FEP_FUN", "Unlocked" },
	};
	static uint16_t wide[sizeof(table) / sizeof(table[0])][32];
	for(size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++){
		if(strcmp(table[i].key, key) != 0)
			continue;
		if(wide[i][0] == 0){
			size_t n = 0;
			for(const char *c = table[i].text; *c && n < 31; c++)
				wide[i][n++] = (uint8_t)*c;
			wide[i][n] = 0;
		}
		return wide[i];
	}
	return nullptr;
}

static uint32_t lastLight = 0xFFFFFFFF;

void
lightBar(uint8_t r, uint8_t g, uint8_t b)
{
	uint32_t now = (uint32_t)r << 16 | (uint32_t)g << 8 | b;
	if(pad < 0 || now == lastLight)
		return;
	OrbisPadColor color = { r, g, b, 0 };
	scePadSetLightBar(pad, &color);
	lastLight = now;
}

void
resetLightBar(void)
{
	if(pad < 0 || lastLight == 0xFFFFFFFE)
		return;
	scePadResetLightBar(pad);
	lastLight = 0xFFFFFFFE;
}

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

// the installer's progress: the log for each file, a notification every 20%
static void
installProgress(const char *what, float fraction)
{
	static int lastStep = 0;
	printf("[install] %3d%% %s\n", (int)(fraction * 100.0f), what);
	const int step = (int)(fraction * 5.0f);
	if(step > lastStep && step < 5){
		lastStep = step;
		char text[96];
		snprintf(text, sizeof(text), "Installing GTA Vice City: %d%%", step * 20);
		notify(text);
	}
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

	// the PC game's files: copied over by hand, or installed here from the two disc images (once; the boot splash stays
	// up meanwhile, notifications tell how far it is)
	if(!gameFile("data/gta_vc.dat") || !gameFile("models/gta3.img")){
		notify("Installing GTA Vice City from the disc images (only this once, a few minutes)...");
		// where the images may be: the game folder, the folder packages go to (it takes FTP uploads where /user/data/...
		// paths were refused on a console, 2026-12-01), /data itself, a USB drive's top level or its GTAVC folder
		const std::vector<std::string> imageFolders = { kGameFolder, "/data/pkg", "/data", "/mnt/usb0/GTAVC", "/mnt/usb0",
		                                                "/mnt/usb1/GTAVC", "/mnt/usb1" };
		std::string error = installFromDiscs(kGameFolder, imageFolders, installProgress);
		if(!error.empty()){
			notify((error + " Or copy your PC GTA Vice City folder's contents into /data/GTAVC.").c_str());
			sleep(8);
			exitToHome(2);
		}
		notify("GTA Vice City installed. The two .iso files in /data/GTAVC can be deleted now (1.3 GB).");
	}
	sceSystemServiceHideSplashScreen();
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
