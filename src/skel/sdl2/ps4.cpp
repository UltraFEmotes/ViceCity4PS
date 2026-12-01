#ifdef __PS4__

#include "ps4.h"
#include "ps4_install.h"

#include <SDL.h>

#include <orbis/Pad.h>
#include <orbis/Sysmodule.h>
#include <orbis/SystemService.h>
#include <orbis/VideoOut.h>
#include <orbis/UserService.h>
#include <orbis/libkernel.h>

#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>

namespace ps4 {

void
bootTrace(const char *message)
{
	int fd = open("/data/GTAVC/reVC-boot-trace.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
	if(fd >= 0){
		write(fd, message, strlen(message));
		close(fd);
	}
}

// A crash into the boot trace: the signal, the faulting address, the registers and the return addresses up the frame
// pointer chain (-fno-omit-frame-pointer, ps4/ps4-openorbis.cmake). The PS4 kernel is FreeBSD's, so siginfo / ucontext
// have FreeBSD's layout, not that of OpenOrbis's musl headers: read as raw words (FreeBSD amd64: si_addr at byte 24;
// mcontext 16 bytes into the ucontext, rbp its word 9, rip 20, rsp 23). `startup` is logged at start so addresses can
// be matched against the ELF (llvm-symbolizer, the address minus the base).
static void
dumpStack(const char *what, int signal, siginfo_t *info, void *context)
{
	char line[160];
	const uint64_t *mc = (const uint64_t*)((const char*)context + 16);
	snprintf(line, sizeof(line), "%s: signal %d at rip %#llx, address %#llx, rsp %#llx, rbp %#llx\n", what, signal,
	         (unsigned long long)mc[20], (unsigned long long)*(void* const*)((const char*)info + 24),
	         (unsigned long long)mc[23], (unsigned long long)mc[9]);
	bootTrace(line);
	uint64_t rbp = mc[9];
	for(int i = 0; i < 32 && rbp != 0 && (rbp & 7) == 0; i++){
		const uint64_t *frame = (const uint64_t*)rbp;
		snprintf(line, sizeof(line), "%s:   #%d %#llx\n", what, i, (unsigned long long)frame[1]);
		bootTrace(line);
		if(frame[0] <= rbp)
			break;
		rbp = frame[0];
	}
	snprintf(line, sizeof(line), "%s: end\n", what);
	bootTrace(line);
}

static void
crashHandler(int signal, siginfo_t *info, void *context)
{
	static volatile int inside;
	if(inside++)
		_exit(3);
	dumpStack("crash", signal, info, context);
	_exit(3);
}

// SIGUSR1 from the watchdog: where the main thread is, and on
static void
stuckHandler(int signal, siginfo_t *info, void *context)
{
	dumpStack("stuck", signal, info, context);
}

// The watchdog: every 5 s; when the main thread has finished no frame for 15 s (a hang, or loading that long), its
// stack into the boot trace once. Every 30 s a line that the game is alive and how much flexible memory is free.
static volatile uint64_t lastFrame;
static float smoothedFps; // frames a second, smoothed (framesPerSecond)
static pthread_t mainThread;
// where the main thread is: the frame's stage (tbStartTimer, core/timebars.h) and, while it waits in one, the GL call
// (librw's gl3ps4.cpp)
const char *volatile gStage = "start";
const char *volatile gGlCall = nullptr;

void
frameDone(void)
{
	const uint64_t now = sceKernelGetProcessTime();
	if(lastFrame != 0 && now > lastFrame){
		const float fps = 1e6f / (float)(now - lastFrame);
		smoothedFps = smoothedFps == 0.0f ? fps : smoothedFps * 0.95f + fps * 0.05f;
	}
	lastFrame = now;
}

static void *
watchdog(void *)
{
	bool dumped = false;
	for(unsigned tick = 1;; tick++){
		sceKernelUsleep(5000000);
		const uint64_t now = sceKernelGetProcessTime();
		const uint64_t idle = lastFrame ? (now - lastFrame) / 1000000 : 0;
		char line[256];
		if(tick % 6 == 0 || idle >= 15){
			size_t flexible = 0;
			((int32_t (*)(size_t*))&sceKernelAvailableFlexibleMemorySize)(&flexible); // (the header has it wrong)
			snprintf(line, sizeof(line), "watchdog: %u s up, last frame %llu s ago, flexible free %zu MiB, stage %s, in %s\n",
			         tick * 5, (unsigned long long)idle, flexible >> 20, gStage, gGlCall ? gGlCall : "-");
			bootTrace(line);
		}
		// (no SIGUSR1 to the main thread for its stack any more: without the handler, installCrashHandler, it would end
		// the game; the stage and GL call in the line above say where it waits)
		(void)dumped;
	}
	return nullptr;
}

static void
installCrashHandler(void)
{
	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.__sa_handler.__sa_sigaction = crashHandler; // (OpenOrbis's sa_sigaction macro names a member that isn't there)
	action.sa_flags = SA_SIGINFO;
	// No handler for fatal signals: on the console it was called with other arguments than FreeBSD's (1, 1, 0), faulted
	// itself and hid the real crash (2026-12-01). The kernel's report (GoldHEN's klog, port 3232) has the faulting
	// thread's registers and backtrace. crashHandler stays for reference.
	(void)crashHandler;
	(void)stuckHandler;
	mainThread = pthread_self();
	pthread_t thread;
	pthread_create(&thread, nullptr, watchdog, nullptr);
	char line[96];
	snprintf(line, sizeof(line), "startup: base check - ps4::startup at %p\n", (void*)&startup);
	bootTrace(line);
}

static int32_t userId = -1;
static int32_t pad = -1;
int logFd = -1;

int8_t gLayout = 0;
int8_t gLightBar = 0;
int8_t gVibration = 1;
int8_t gFrameRate = 0;
int8_t gFpsCounter = 0;
int8_t gAiming = 0;

// frames a second, smoothed by frameDone (the FPS counter, core/main.cpp)
float
framesPerSecond(void)
{
	return smoothedFps;
}

const uint16_t *
text(const char *key)
{
	static const struct { const char *key, *text; } table[] = {
		{ "FEO_PS4", "VC4PS Settings" },
		{ "FEP_BIC", "Button icons" },
		{ "FEP_BI2", "PS2" },
		{ "FEP_BI3", "PS3" },
		{ "FEP_BI4", "PS4" },
		{ "FEP_BIX", "Xbox 360" },
		{ "FEP_BIO", "Xbox One / Series" },
		{ "FEP_CAM", "Vehicle camera (right stick)" },
		{ "FEP_AIM", "Aiming" },
		{ "FEP_AGV", "GTA V" },
		{ "FEP_ALO", "Lock-on (classic)" },
		{ "FEP_AFR", "Free aim" },
		{ "FEP_CHT", "Cheats" },
		{ "FEP_CHE", "Health" },
		{ "FEP_CAR", "Armour" },
		{ "FEP_CWE", "Weapons" },
		{ "FEP_CMO", "Money" },
		{ "FEP_CWU", "Raise wanted level" },
		{ "FEP_CWC", "Clear wanted level" },
		{ "FEP_CNW", "Never wanted" },
		{ "FEP_CGM", "God mode" },
		{ "FEP_CMR", "World and vehicles" },
		{ "FEP_CVE", "Spawn vehicle" },
		{ "FEP_CWT", "Weather" },
		{ "FEP_CFC", "Fast clock" },
		{ "FEP_CSM", "Slow motion" },
		{ "FEP_CPK", "Pink traffic" },
		{ "FEP_CBK", "Black traffic" },
		{ "FEP_CFL", "Flying cars" },
		{ "FEP_CBU", "Blow up all cars" },
		{ "FEP_CMY", "Mayhem" },
		{ "FEP_CEA", "Everyone attacks me" },
		{ "FEP_CVH", "Your vehicle" },
		{ "FEP_VFL", "Flying car" },
		{ "FEP_VWA", "Drive on water" },
		{ "FEP_VNI", "Nitro (horn jumps)" },
		{ "FEP_VIN", "Indestructible" },
		{ "FEP_VRA", "Battering ram" },
		{ "FEP_VRE", "Repair" },
		{ "FEP_VUP", "Flip upright" },
		{ "FEP_VBO", "Speed boost" },
		{ "FEP_VPA", "New paint job" },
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
		{ "FEP_FPC", "FPS counter" },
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
	mkdir(to, 0777);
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
	// writable for everyone: the folder is filled over FTP too, and GoldHEN's FTP server couldn't write into a 0755
	// folder this app had made (550 on every upload, 2026-12-01)
	mkdir(kGameFolder, 0777);
	chmod(kGameFolder, 0777);
	// the last run's trace kept as reVC-boot-trace-previous.log (a crash report survives one more start)
	rename("/data/GTAVC/reVC-boot-trace.log", "/data/GTAVC/reVC-boot-trace-previous.log");
	bootTrace("startup: build 2026-12-01 direct-swap\n");
	installCrashHandler();
	// the system modules loaded up front, as Spyro's PS4 port does (its Piglet picture shows on firmware 13.04; the
	// PS4 doesn't load them for the eboot)
	static const struct { OrbisSysModuleInternal id; const char *name; } modules[] = {
		{ ORBIS_SYSMODULE_INTERNAL_USER_SERVICE, "UserService" }, { ORBIS_SYSMODULE_INTERNAL_VIDEO_OUT, "VideoOut" },
		{ ORBIS_SYSMODULE_INTERNAL_PAD, "Pad" }, { ORBIS_SYSMODULE_INTERNAL_AUDIOOUT, "AudioOut" },
		{ ORBIS_SYSMODULE_INTERNAL_SYSTEM_SERVICE, "SystemService" },
	};
	for(const auto &m : modules){
		char line[96];
		snprintf(line, sizeof(line), "startup: module %s %x\n", m.name, (unsigned)sceSysmoduleLoadModuleInternal(m.id));
		bootTrace(line);
	}
	// the game's printf / stdout / stderr into reVC.log (the __wrap_ functions below): neither freopen nor dup2 got
	// anything into the file on the console (2026-12-01)
	char log[256];
	snprintf(log, sizeof(log), "%s/reVC.log", kGameFolder);
	logFd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0666);
	printf("[ps4] reVC - game folder %s\n", kGameFolder);
	bootTrace("startup: log initialized\n");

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
	bootTrace("startup: game files found\n");
	installGameFiles("/app0/gamefiles", kGameFolder);
	bootTrace("startup: bundled files installed\n");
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

	// Diagnostic switch: isolate OpenAL's output backend without changing the normal audio configuration.
	if(gameFile("reVC-null-audio")){
		setenv("ALSOFT_DRIVERS", "null", 1);
		bootTrace("startup: diagnostic null audio enabled\n");
	}

	// no SDL video (librw draws through Piglet); audio for OpenAL Soft's SDL2 backend, events for the main loop
	if(SDL_Init(SDL_INIT_TIMER | SDL_INIT_EVENTS | SDL_INIT_AUDIO) != 0)
		printf("[ps4] SDL_Init: %s\n", SDL_GetError());
	bootTrace("startup: complete\n");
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

// printf and writes to stdout / stderr straight into reVC.log (-Wl,--wrap, src/CMakeLists.txt); before startup opens it,
// and for other streams, the C library's own
extern "C" {
int __real_vfprintf(FILE *stream, const char *format, va_list args);
int __real_fputs(const char *text, FILE *stream);

static bool
toLog(FILE *stream)
{
	return ps4::logFd >= 0 && (stream == stdout || stream == stderr);
}

static int
logText(const char *text, size_t n)
{
	return (int)write(ps4::logFd, text, n);
}

int
__wrap_vfprintf(FILE *stream, const char *format, va_list args)
{
	if(!toLog(stream))
		return __real_vfprintf(stream, format, args);
	char buf[2048];
	int n = vsnprintf(buf, sizeof(buf), format, args);
	return n < 0 ? n : logText(buf, (size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1);
}

int
__wrap_fprintf(FILE *stream, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	int n = __wrap_vfprintf(stream, format, args);
	va_end(args);
	return n;
}

int
__wrap_vprintf(const char *format, va_list args)
{
	return __wrap_vfprintf(stdout, format, args);
}

int
__wrap_printf(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	int n = __wrap_vfprintf(stdout, format, args);
	va_end(args);
	return n;
}

int
__wrap_fputs(const char *text, FILE *stream)
{
	return toLog(stream) ? logText(text, strlen(text)) : __real_fputs(text, stream);
}

int
__wrap_puts(const char *text)
{
	if(ps4::logFd < 0)
		return 0;
	logText(text, strlen(text));
	return logText("\n", 1);
}
}

// Who opens the TV output and flips to it (-Wl,--wrap, src/CMakeLists.txt): on firmware 13.50 Piglet's picture never
// shows (2026-12-01) while Spyro's PS4 port, without SDL, shows its own on 13.04 - OpenOrbis's SDL2 has a VideoOut
// driver of its own. The caller's address goes to the boot trace (match it against the ELF).
extern "C" {
int32_t __real_sceVideoOutOpen(OrbisUserServiceUserId user, int32_t bus, int32_t index, const void *param);
int32_t __real_sceVideoOutSubmitFlip(int32_t handle, int32_t buffer, uint32_t mode, int64_t arg);

int32_t
__wrap_sceVideoOutOpen(OrbisUserServiceUserId user, int32_t bus, int32_t index, const void *param)
{
	const int32_t result = __real_sceVideoOutOpen(user, bus, index, param);
	char line[128];
	snprintf(line, sizeof(line), "videoout: open user %d bus %d index %d -> %x, from %p\n", (int)user, (int)bus,
	         (int)index, (unsigned)result, __builtin_return_address(0));
	ps4::bootTrace(line);
	return result;
}

int32_t
__wrap_sceVideoOutSubmitFlip(int32_t handle, int32_t buffer, uint32_t mode, int64_t arg)
{
	static unsigned calls;
	const int32_t result = __real_sceVideoOutSubmitFlip(handle, buffer, mode, arg);
	if(++calls <= 3 || result < 0){
		char line[128];
		snprintf(line, sizeof(line), "videoout: flip handle %x buffer %d -> %x, from %p\n", (unsigned)handle,
		         (int)buffer, (unsigned)result, __builtin_return_address(0));
		ps4::bootTrace(line);
	}
	return result;
}
}

#endif
