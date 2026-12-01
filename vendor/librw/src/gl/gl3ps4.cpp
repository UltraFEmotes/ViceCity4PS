// The PS4's OpenGL ES 2.0 context (Piglet + EGL) for the gl3 driver's LIBRW_PS4 path (gl3device.cpp): the window and
// the GL context SDL can't make there (OpenOrbis's SDL2 has only a framebuffer video driver).
//
// The module loading, the Piglet memory configurations and the EGL setup follow Ship of Harkinian's PS4 port
// (libultraship, src/ship/port/ps4/Ps4Platform.cpp, MIT licence, Copyright (c) the libultraship contributors), which
// found on hardware what works: retail firmware has Piglet but not its runtime GLSL compiler, so the matched pair
// libScePigletv2VSH.sprx + libSceShaccVSH.sprx is loaded from /data/self/system/common/lib (or the package's
// assets/misc); scePigletSetConfigurationVSH accepts almost anything and a bad configuration only fails in
// eglGetDisplay, so a list is tried; eglSwapInterval(1) after eglMakeCurrent hangs the first swap, so the interval is
// set once, before the surface.
#ifdef LIBRW_PS4

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <orbis/VideoOut.h>
#include <string>
#include <algorithm>
#include <vector>

#define __PIGLET__ 1 // OpenOrbis's EGL platform types (OrbisPglWindow)
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <orbis/libkernel.h>
#include <orbis/SystemService.h>
#include <orbis/Pigletv2VSH.h>

namespace ps4 { void bootTrace(const char *); void frameDone(void); extern const char *volatile gGlCall, *volatile gStage; }

namespace rw {
namespace gl3 {
namespace ps4 {

static const char *kUserModuleDir = "/data/self/system/common/lib";
static const char *kBundledModuleDir = "/app0/assets/misc";

static int32_t pigletModule = -1;
static int32_t shaderCompilerModule = -1;
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLSurface surface = EGL_NO_SURFACE;
static EGLContext context = EGL_NO_CONTEXT;

static int32_t
loadModule(const std::string &path)
{
	int startResult = 0;
	::ps4::bootTrace((std::string("graphics: load module ") + path + "\n").c_str());
	int32_t handle = (int32_t)sceKernelLoadStartModule(path.c_str(), 0, nullptr, 0, nullptr, &startResult);
	::ps4::bootTrace(handle < 0 ? "graphics: module load failed\n" : "graphics: module loaded\n");
	if(handle < 0)
		printf("[ps4] module %s: failed 0x%08X\n", path.c_str(), (unsigned)handle);
	else
		printf("[ps4] module %s: loaded (handle %d, start %d)\n", path.c_str(), handle, startResult);
	return handle;
}

bool displayOption(const char *word);

static bool
loadModules(void)
{
	if(pigletModule >= 0)
		return true;
	const char *word = sceKernelGetFsSandboxRandomWord();
	const std::string systemDir = std::string("/") + (word ? word : "system") + "/common/lib";

	// system-piglet (reVC-display.txt): the firmware's own Piglet and no shader compiler - enough for the test pattern
	// (glClear only), not for the game's shaders
	if(displayOption("system-piglet")){
		pigletModule = loadModule(systemDir + "/libScePigletv2VSH.sprx");
		return pigletModule >= 0;
	}

	// the pair has to come from one place
	const char *dir = kUserModuleDir;
	if(access((std::string(kBundledModuleDir) + "/libScePigletv2VSH.sprx").c_str(), F_OK) == 0){
		pigletModule = loadModule(std::string(kBundledModuleDir) + "/libScePigletv2VSH.sprx");
		if(pigletModule >= 0)
			dir = kBundledModuleDir;
	}
	if(pigletModule < 0)
		pigletModule = loadModule(std::string(kUserModuleDir) + "/libScePigletv2VSH.sprx");
	if(pigletModule < 0){
		printf("[ps4] no Piglet in %s: the system's (its shaders won't compile)\n", kUserModuleDir);
		pigletModule = loadModule(systemDir + "/libScePigletv2VSH.sprx");
	}
	if(pigletModule < 0)
		return false;
	shaderCompilerModule = loadModule(std::string(dir) + "/libSceShaccVSH.sprx");
	if(shaderCompilerModule < 0)
		printf("[ps4] NO SHADER COMPILER: copy libScePigletv2VSH.sprx and libSceShaccVSH.sprx to %s/\n", kUserModuleDir);
	return true;
}

bool displayOption(const char *word);

struct PigletSizes
{
	uint64_t systemShared, videoShared, flexible;
	uint32_t commandBuffer, lcueBuffer;
};
// Tried in this order until eglGetDisplay succeeds. The PS4 gives this kind of application 768 MiB of direct memory
// and ~255 MiB of flexible memory; Piglet takes its shared memory from the former and textures / render targets from
// the latter. The last entries are the ones Ship of Harkinian verified with the C heap in flexible memory too.
static const PigletSizes candidates[] = {
	{ 128ull << 20, 512ull << 20, 236ull << 20, 4u << 20, 4u << 20 },
	{ 128ull << 20, 512ull << 20, 208ull << 20, 4u << 20, 4u << 20 },
	{ 128ull << 20, 512ull << 20, 208ull << 20, 1u << 20, 1u << 20 },
	{ 64ull << 20, 128ull << 20, 208ull << 20, 1u << 20, 1u << 20 },
	{ 64ull << 20, 128ull << 20, 176ull << 20, 1u << 20, 1u << 20 },
	{ 64ull << 20, 128ull << 20, 64ull << 20, 1u << 20, 1u << 20 },
};

// The default: Piglet's textures and buffers in its own video memory (direct memory), none in flexible memory. An
// application (category gde, which Piglet needs) gets 768 MiB of direct memory and ~400 MiB of flexible; the game's own
// heap is ~60 MiB, and Piglet's textures in flexible memory used up the rest within three minutes of play: frame rate
// down to 5, the picture breaking up (2026-12-01). If Piglet refuses these, the candidates below. pgl-flexible
// (reVC-display.txt): the candidates only, as before.
// (draw command and LCUE buffers of 16 MiB, as RetroArch's LCUE: the game died in Piglet's draw call in the first
// mission with 4 MiB each, 2026-12-01)
static const PigletSizes videoSizes[] = {
	{ 128ull << 20, 512ull << 20, 0, 16u << 20, 16u << 20 },
	{ 128ull << 20, 512ull << 20, 0, 4u << 20, 4u << 20 },
	{ 64ull << 20, 512ull << 20, 0, 4u << 20, 4u << 20 },
};
// (OpenOrbis's libkernel.h has this one's outputs by value)
extern "C" int32_t ps4AvailableDirect(off_t start, off_t end, size_t align, off_t *phys, size_t *size)
	__asm__("sceKernelAvailableDirectMemorySize");

// Other memory setups, picked with a word in reVC-display.txt (displayOption):
//   pgl-retroarch  RetroArch's PS4 context (gfx/drivers_context/orbis_ctx.c): 16 MiB system, 48 MiB video, flexible
//                  memory unbounded - pictures reach the TV there
//   pgl-sample     OpenOrbis's Piglet sample: 250 / 512 / 170 MiB
static const PigletSizes retroarchSizes[] = { { 16ull << 20, 48ull << 20, 0xFFFFFFFFull, 1u << 20, 16u << 20 } };
static const PigletSizes sampleSizes[] = { { 250ull << 20, 512ull << 20, 170ull << 20, 1u << 20, 1u << 20 } };

static bool
configure(int width, int height, const PigletSizes &s)
{
	OrbisPglConfig config;
	memset(&config, 0, sizeof(config));
	config.size = sizeof(config);
	// no-composite (reVC-display.txt): without the composite extension flag
	config.flags = (displayOption("no-composite") ? 0 : ORBIS_PGL_FLAGS_USE_COMPOSITE_EXT) | 0x60;
	if(s.flexible)
		config.flags |= ORBIS_PGL_FLAGS_USE_FLEXIBLE_MEMORY;
	config.processOrder = 1;
	config.systemSharedMemorySize = s.systemShared;
	config.videoSharedMemorySize = s.videoShared;
	config.maxMappedFlexibleMemory = s.flexible;
	config.drawCommandBufferSize = s.commandBuffer;
	config.lcueResourceBufferSize = s.lcueBuffer;
	config.dbgPosCmd_0x40 = width;
	config.dbgPosCmd_0x44 = height;
	config.dbgPosCmd_0x48 = 0;
	config.dbgPosCmd_0x4C = 0;
	config.unk_0x5C = 2;
	printf("[ps4] Piglet: video %llu MiB, system %llu MiB, flexible %llu MiB\n", (unsigned long long)(s.videoShared >> 20),
	       (unsigned long long)(s.systemShared >> 20), (unsigned long long)(s.flexible >> 20));
	return scePigletSetConfigurationVSH(&config);
}

static bool
chooseConfig(EGLConfig *config)
{
	static const EGLint depthStencil[][2] = { { 24, 8 }, { 24, 0 }, { 16, 0 } };
	static const EGLint none[][2] = { { 0, 0 } };
	// depth0 (reVC-display.txt): no depth / stencil, as OpenOrbis's Piglet sample (only for the test pattern: the game
	// needs a depth buffer)
	const bool depth0 = displayOption("depth0");
	const EGLint (*choices)[2] = depth0 ? none : depthStencil;
	const int count = depth0 ? 1 : 3;
	for(int i = 0; i < count; i++){
		const EGLint *ds = choices[i];
		const EGLint attribs[] = {
			EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
			EGL_DEPTH_SIZE, ds[0], EGL_STENCIL_SIZE, ds[1],
			EGL_SAMPLE_BUFFERS, 0, EGL_SAMPLES, 0,
			EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
			EGL_NONE,
		};
		EGLint n = 0;
		if(eglChooseConfig(display, attribs, config, 1, &n) && n >= 1){
			printf("[ps4] EGL config: depth %d, stencil %d\n", ds[0], ds[1]);
			return true;
		}
	}
	return false;
}

static int renderWidth, renderHeight, displayScale;
static bool splashHidden;

// the kinds deleteLater takes - the same numbers as rwgl3.h's (this file has Piglet's own GL headers, not glad's)
enum { DELETE_TEXTURES, DELETE_BUFFERS, DELETE_FRAMEBUFFERS, DELETE_RENDERBUFFERS };
static void flushDeletes(void);

// How the picture reaches the TV, while that is being found out on hardware: words in /data/GTAVC/reVC-display.txt
// (set over FTP, read once at start), else the defaults below.
//   alpha        before each swap, the back buffer's alpha set to 1 (colour untouched): Piglet's composite output may
//                blend the window by its alpha, and the game leaves alpha < 1 (2026-12-01: frames swapped, sound
//                playing, the TV black)
//   early-splash the boot splash hidden before Piglet starts, as OpenOrbis's Piglet sample does, not after a swap
//   1080         a 1920x1080 window instead of 1280x720
//   pgl-retroarch, pgl-sample, no-composite: Piglet's setup (above configure)
//   test-pattern, system-piglet: whether Piglet's picture reaches the TV at all (testPattern, loadModules)
//   read-bgra: read-back in BGRA order; map-probe, map-read: texture descriptors (probeTextureResource)
//   no-defer: GL deletions at once instead of after the GPU is done (deleteLater)
//   draw-timing: every 5 s, one frame's draws timed on the GPU (timedDraw)
//   skin-white, skin-normals: the skinned characters' colour as white / their normals (gl3shader.cpp)
//   no-rim: reVC's rim lights off (src/extras/custompipes_gl.cpp)
//   gsemu: the PS2 alpha-test emulation's two draws (gl3render.cpp; off on the PS4: Piglet crashed in them)
//   readback     each frame read back from the GPU and enlarged on the CPU into VideoOut buffers of our own: shows a
//                picture where Piglet's swap doesn't, but glReadPixels takes ~80 ms a frame even at 320x180.
//                readback-640 / readback-1280: drawn at 640x360 (enlarged 2x) / 1280x720. swap-too: Piglet's swap too.
//                On firmware 13.50 Piglet's own swap shows nothing, not even a cleared screen (test-pattern with either
//                Piglet, 2026-12-01): there read-back is the only output.
static const char *kDefaultDisplay = "alpha early-splash";

bool
displayOption(const char *word)
{
	static std::string words;
	static bool read;
	if(!read){
		read = true;
		words = kDefaultDisplay;
		if(FILE *f = fopen("/data/GTAVC/reVC-display.txt", "r")){
			char buf[256];
			size_t n = fread(buf, 1, sizeof(buf) - 1, f);
			fclose(f);
			buf[n] = '\0';
			words = buf;
		}
		for(char &c : words)
			if(c == '\n' || c == '\r' || c == '\t' || c == ',')
				c = ' ';
		::ps4::bootTrace(("graphics: display options: " + words + "\n").c_str());
		words = " " + words + " ";
	}
	return words.find(std::string(" ") + word + " ") != std::string::npos;
}

bool
readbackMode(void)
{
	return displayOption("readback") || displayOption("readback-640") || displayOption("readback-1280");
}

// a GPU-side measure, once every 5 s: how long glFinish waits for the frame's drawing (the real GPU time of a frame
// while swaps return at once)
static uint64_t
gpuWait(void)
{
	const uint64_t t = sceKernelGetProcessTime();
	::ps4::gGlCall = "glFinish (perf)";
	glFinish();
	::ps4::gGlCall = nullptr;
	return sceKernelGetProcessTime() - t;
}

// the back buffer's alpha to 1 without touching its colour (displayOption "alpha")
static void
opaqueAlpha(void)
{
	GLfloat clear[4];
	GLboolean mask[4];
	glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
	glGetBooleanv(GL_COLOR_WRITEMASK, mask);
	const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
	glDisable(GL_SCISSOR_TEST);
	glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glClearColor(clear[0], clear[1], clear[2], clear[3]);
	glColorMask(mask[0], mask[1], mask[2], mask[3]);
	if(scissor)
		glEnable(GL_SCISSOR_TEST);
}

// map-probe (reVC-display.txt): the descriptor Piglet keeps for a texture that has been drawn into
// (GL_SCE_texture_resource's glMapTextureResourceSCE, signature from the Vita's Piglet headers), and the first words at
// the address it holds: the format, tiling and address a copy-free output to VideoOut would build on
static void
probeTextureResource(int w, int h)
{
	typedef void (*MapFn)(GLenum, GLvoid*, GLsizei*);
	typedef void (*UnmapFn)(GLenum);
	MapFn map = (MapFn)eglGetProcAddress("glMapTextureResourceSCE");
	UnmapFn unmap = (UnmapFn)eglGetProcAddress("glUnmapTextureResourceSCE");
	char line[256];
	snprintf(line, sizeof(line), "probe: %dx%d, map %p unmap %p\n", w, h, (void*)map, (void*)unmap);
	::ps4::bootTrace(line);
	if(!map)
		return;
	GLuint tex = 0, fbo = 0;
	glGenTextures(1, &tex);
	glBindTexture(GL_TEXTURE_2D, tex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	glViewport(0, 0, w, h);
	glClearColor(1.0f, 0.5f, 0.25f, 1.0f); // bytes ff 80 40 ff
	glClear(GL_COLOR_BUFFER_BIT);
	glFinish();
	uint32_t desc[64];
	memset(desc, 0, sizeof(desc));
	GLsizei size = sizeof(desc);
	map(GL_TEXTURE_2D, desc, &size);
	snprintf(line, sizeof(line), "probe: fbo status %x, map size %d, GL error %x\n", status, (int)size, glGetError());
	::ps4::bootTrace(line);
	for(int i = 0; i < size / 4 && i < 64; i += 8){
		snprintf(line, sizeof(line), "probe:   [%2d] %08x %08x %08x %08x %08x %08x %08x %08x\n", i, desc[i], desc[i+1],
		         desc[i+2], desc[i+3], desc[i+4], desc[i+5], desc[i+6], desc[i+7]);
		::ps4::bootTrace(line);
	}
	if(unmap)
		unmap(GL_TEXTURE_2D);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glBindTexture(GL_TEXTURE_2D, 0);
	// a GCN texture descriptor (T#) holds the address >> 8 in its first 40 bits; the first words there, if mapped for
	// the CPU (a fault here ends the run - the crash handler logs it)
	const uint64_t address = (((uint64_t)(desc[1] & 0xFF) << 32) | desc[0]) << 8;
	snprintf(line, sizeof(line), "probe: address %#llx (if the descriptor is a T#)\n", (unsigned long long)address);
	::ps4::bootTrace(line);
	if(address >= 0x100000000ull && displayOption("map-read")){
		const volatile uint32_t *words = (const volatile uint32_t*)address;
		snprintf(line, sizeof(line), "probe: at address: %08x %08x %08x %08x\n", words[0], words[1], words[2], words[3]);
		::ps4::bootTrace(line);
	}
	glDeleteFramebuffers(1, &fbo);
	glDeleteTextures(1, &tex);
}

// test-pattern (reVC-display.txt): before the game, 10 s of full-screen red, green and blue (a second each) through
// glClear and eglSwapBuffers alone, as OpenOrbis's Piglet sample does - whether Piglet's picture reaches the TV at all
static void
testPattern(void)
{
	static const GLfloat colours[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	char line[128];
	for(int i = 0; i < 600; i++){
		const GLfloat *c = colours[(i / 60) % 3];
		glViewport(0, 0, renderWidth * displayScale, renderHeight * displayScale);
		glClearColor(c[0], c[1], c[2], 1.0f);
		glClear(GL_COLOR_BUFFER_BIT);
		const uint64_t t = sceKernelGetProcessTime();
		const EGLBoolean ok = eglSwapBuffers(display, surface);
		if(i < 3 || i % 120 == 0 || !ok){
			snprintf(line, sizeof(line), "test pattern: frame %d swap %s (EGL %x), %llu us, GL error %x\n", i,
			         ok ? "ok" : "FAILED", eglGetError(), (unsigned long long)(sceKernelGetProcessTime() - t), glGetError());
			::ps4::bootTrace(line);
		}
		if(i == 0)
			sceSystemServiceHideSplashScreen();
		sceKernelUsleep(16000);
	}
	::ps4::bootTrace("test pattern: done\n");
}

bool
createContext(int renderW, int renderH, int scale)
{
	renderWidth = renderW;
	renderHeight = renderH;
	displayScale = scale;
	const int width = renderW * scale, height = renderH * scale;
	::ps4::bootTrace("graphics: create context\n");
	if(context != EGL_NO_CONTEXT)
		return true;
	if(displayOption("early-splash")){
		char line[64];
		snprintf(line, sizeof(line), "graphics: early hide splash returned %x\n", (unsigned)sceSystemServiceHideSplashScreen());
		::ps4::bootTrace(line);
		splashHidden = true;
	}
	if(!loadModules())
		return false;
	::ps4::bootTrace("graphics: modules loaded; configure\n");
	const PigletSizes *first = candidates, *last = candidates + sizeof(candidates) / sizeof(candidates[0]);
	std::vector<PigletSizes> tries;
	if(!displayOption("pgl-flexible") && !displayOption("pgl-retroarch") && !displayOption("pgl-sample")){
		tries.assign(videoSizes, videoSizes + sizeof(videoSizes) / sizeof(videoSizes[0]));
		tries.insert(tries.end(), first, last);
		first = tries.data();
		last = first + tries.size();
	}
	if(displayOption("pgl-retroarch")){
		first = retroarchSizes;
		last = first + 1;
	}else if(displayOption("pgl-sample")){
		first = sampleSizes;
		last = first + 1;
	}
	{
		// what the PS4 gives this app: why Piglet takes one memory set-up and refuses another
		off_t phys = 0;
		size_t direct = 0, flexible = 0;
		ps4AvailableDirect(0, (off_t)sceKernelGetDirectMemorySize(), 0, &phys, &direct);
		((int32_t (*)(size_t*))&sceKernelAvailableFlexibleMemorySize)(&flexible);
		char line[160];
		snprintf(line, sizeof(line), "graphics: direct memory %llu MiB, largest free block %zu MiB; flexible free %zu MiB\n",
		         (unsigned long long)(sceKernelGetDirectMemorySize() >> 20), direct >> 20, flexible >> 20);
		::ps4::bootTrace(line);
	}
	for(const PigletSizes *p = first; p != last; p++){
		const PigletSizes &s = *p;
		char line[160];
		snprintf(line, sizeof(line), "graphics: Piglet set-up: system %llu MiB, video %llu MiB, flexible %llu MiB: ",
		         (unsigned long long)(s.systemShared >> 20), (unsigned long long)(s.videoShared >> 20),
		         (unsigned long long)(s.flexible >> 20));
		if(!configure(width, height, s)){
			::ps4::bootTrace((std::string(line) + "configuration refused\n").c_str());
			continue;
		}
		display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
		::ps4::bootTrace((std::string(line) + (display != EGL_NO_DISPLAY ? "taken\n" : "eglGetDisplay refused it\n")).c_str());
		if(display != EGL_NO_DISPLAY)
			break;
		printf("[ps4] eglGetDisplay failed with that configuration\n");
	}
	if(display == EGL_NO_DISPLAY)
		return false;
	::ps4::bootTrace("graphics: display obtained; before eglInitialize\n");
	EGLint major = 0, minor = 0;
	if(!eglInitialize(display, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API)){
		printf("[ps4] eglInitialize / eglBindAPI failed: 0x%04X\n", eglGetError());
		return false;
	}
	// before the surface (after eglMakeCurrent an interval of 1 hangs the first swap); frames are paced by the game
	::ps4::bootTrace("graphics: EGL initialized\n");
	eglSwapInterval(display, 0);
	EGLConfig config;
	if(!chooseConfig(&config)){
		printf("[ps4] no EGL configuration\n");
		return false;
	}
	::ps4::bootTrace("graphics: EGL config chosen\n");
	OrbisPglWindow window;
	memset(&window, 0, sizeof(window));
	window.uID = 0;
	window.uWidth = (uint32_t)width;
	window.uHeight = (uint32_t)height;
	const EGLint windowAttribs[] = { EGL_RENDER_BUFFER, EGL_BACK_BUFFER, EGL_NONE };
	surface = eglCreateWindowSurface(display, config, &window, windowAttribs);
	::ps4::bootTrace("graphics: surface creation returned\n");
	const EGLint contextAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	if(surface != EGL_NO_SURFACE)
		context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
	if(context == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, context)){
		printf("[ps4] EGL surface / context failed: 0x%04X\n", eglGetError());
		return false;
	}
	printf("[ps4] EGL %d.%d, %s, %s\n", major, minor, (const char*)glGetString(GL_VERSION),
	       (const char*)glGetString(GL_RENDERER));
	::ps4::bootTrace("graphics: context ready\n");
	// what Piglet offers beyond GLES 2: an extension that puts a texture / surface in memory of our own would let the
	// picture go to VideoOut without being read back
	const char *glExtensions = (const char*)glGetString(GL_EXTENSIONS);
	const char *eglExtensions = eglQueryString(display, EGL_EXTENSIONS);
	::ps4::bootTrace((std::string("graphics: GL extensions: ") + (glExtensions ? glExtensions : "-") + "\n").c_str());
	::ps4::bootTrace((std::string("graphics: EGL extensions: ") + (eglExtensions ? eglExtensions : "-") + "\n").c_str());
	if(displayOption("test-pattern"))
		testPattern();
	if(displayOption("map-probe")){
		probeTextureResource(256, 256);
		probeTextureResource(1280, 720);
	}
	return true;
}

// Mirror the Piglet back buffer onto the main VideoOut bus in a linear RGBA buffer.
static int video = -1, videoWidth, videoHeight, nextBuffer;
static void *videoMapping;
static off_t videoOffset;
static size_t videoBytes, bufferStride;
static uint32_t *rgba, *scaledRow;
static unsigned flips;
static int64_t lastFlip;
static unsigned frame;
static bool reportedFailure;

static void
closeVideo(void)
{
	if(video >= 0)
		sceVideoOutClose(video);
	video = -1;
	if(videoMapping)
		sceKernelMunmap(videoMapping, videoBytes);
	if(videoBytes)
		sceKernelReleaseDirectMemory(videoOffset, videoBytes);
	free(scaledRow);
	scaledRow = nullptr;
	flips = 0;
	free(rgba);
	rgba = nullptr;
	videoMapping = nullptr;
	videoBytes = 0;
	lastFlip = 0;
	nextBuffer = 0;
}

static void
openVideo(void)
{
	eglQuerySurface(display, surface, EGL_WIDTH, &videoWidth);
	eglQuerySurface(display, surface, EGL_HEIGHT, &videoHeight);
	if(videoWidth != renderWidth * displayScale || videoHeight != renderHeight * displayScale)
		return;
	const size_t bytes = (size_t)videoWidth * videoHeight * 4;
	rgba = (uint32_t*)malloc((size_t)renderWidth * renderHeight * sizeof(*rgba));
	scaledRow = (uint32_t*)malloc((size_t)videoWidth * sizeof(*scaledRow));
	if(!rgba || !scaledRow){
		closeVideo();
		return;
	}
	video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, nullptr);
	int result = video;
	const size_t alignment = 0x200000;
	bufferStride = (bytes + alignment - 1) & ~(alignment - 1);
	if(result >= 0){
		result = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), bufferStride * 2,
		                                      alignment, 3, &videoOffset);
		if(result == 0){
			videoBytes = bufferStride * 2;
			result = sceKernelMapDirectMemory(&videoMapping, videoBytes, 0x33, 0, videoOffset, alignment);
		}
	}
	if(result >= 0){
		void *buffers[] = { videoMapping, (uint8_t*)videoMapping + bufferStride };
		OrbisVideoOutBufferAttribute attr = {};
		// (0x80000000: A8R8G8B8_SRGB, which OpenOrbis's header lacks - the byte order of a BGRA read)
		sceVideoOutSetBufferAttribute(&attr, displayOption("read-bgra") ? 0x80000000u : ORBIS_VIDEO_OUT_PIXEL_FORMAT_A8B8G8R8_SRGB,
		                              ORBIS_VIDEO_OUT_TILING_MODE_LINEAR, ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9,
		                              videoWidth, videoHeight, videoWidth);
		result = sceVideoOutRegisterBuffers(video, 0, buffers, 2, &attr);
	}
	char line[96];
	snprintf(line, sizeof(line), "graphics: native video setup %x handle %x\n", (unsigned)result, (unsigned)video);
	::ps4::bootTrace(line);
	if(result < 0)
		closeVideo();
}

static void
presentVideo(unsigned frame)
{
	if(video < 0)
		return;
	const size_t pitch = (size_t)videoWidth * 4;
	OrbisVideoOutFlipStatus status = {};
	int result = sceVideoOutGetFlipStatus(video, &status);
	if(result == 0 && lastFlip && status.flipArg != lastFlip)
		return;
	if(result == 0){
		// the wait for the GPU apart from the read itself (glReadPixels does both)
		const uint64_t beforeFinish = sceKernelGetProcessTime();
		glFinish();
		const uint64_t beforeRead = sceKernelGetProcessTime();
		// read-bgra (reVC-display.txt): the GPU's own byte order (GL_EXT_read_format_bgra), shown as A8R8G8B8
		glReadPixels(0, 0, renderWidth, renderHeight, displayOption("read-bgra") ? 0x80E1 /* GL_BGRA_EXT */ : GL_RGBA,
		             GL_UNSIGNED_BYTE, rgba);
		const uint64_t beforeCopy = sceKernelGetProcessTime();
		uint8_t *dst = (uint8_t*)videoMapping + nextBuffer * bufferStride;
		for(int y = 0; y < renderHeight; ++y){
			const uint32_t *src = rgba + (renderHeight - 1 - y) * renderWidth;
			for(int x = 0; x < renderWidth; ++x)
				for(int dx = 0; dx < displayScale; ++dx)
					scaledRow[x * displayScale + dx] = src[x];
			for(int dy = 0; dy < displayScale; ++dy){
				memcpy(dst, scaledRow, pitch);
				dst += pitch;
			}
		}
		if(++flips <= 3 || flips % 60 == 0){
			char timing[192];
			snprintf(timing, sizeof(timing), "graphics: %dx%d to %dx%d flip %u frame %u GPU wait %llu us, read %llu us, "
			         "upscale %llu us\n", renderWidth, renderHeight, videoWidth, videoHeight, flips, frame,
			         (unsigned long long)(beforeRead - beforeFinish), (unsigned long long)(beforeCopy - beforeRead),
			         (unsigned long long)(sceKernelGetProcessTime() - beforeCopy));
			::ps4::bootTrace(timing);
		}
		result = sceVideoOutSubmitFlip(video, nextBuffer, ORBIS_VIDEO_OUT_FLIP_VSYNC, frame);
	}
	if(result < 0 || frame == 1 || frame == 60){
		char line[100];
		snprintf(line, sizeof(line), "graphics: native flip %u result %x previous %lld\n", frame,
		         (unsigned)result, (long long)status.flipArg);
		::ps4::bootTrace(line);
	}
	if(result < 0){
		closeVideo();
		return;
	}
	lastFlip = frame;
	nextBuffer ^= 1;
}

void
destroyContext(void)
{
	if(display == EGL_NO_DISPLAY)
		return;
	flushDeletes();
	closeVideo();
	frame = 0;
	splashHidden = false;
	reportedFailure = false;
	eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	if(surface != EGL_NO_SURFACE)
		eglDestroySurface(display, surface);
	if(context != EGL_NO_CONTEXT)
		eglDestroyContext(display, context);
	eglTerminate(display);
	surface = EGL_NO_SURFACE;
	context = EGL_NO_CONTEXT;
	display = EGL_NO_DISPLAY;
}

// Deletions held until the GPU is done (rwgl3.h): queued during a frame; after the frame's swap, if any are queued,
// one glFinish and then the real deletes. no-defer (reVC-display.txt): delete at once, as before.
static std::vector<GLuint> pendingDeletes[4];
static unsigned deletedNames, deleteWaits;

void
deleteLater(int kind, GLsizei n, const GLuint *names)
{
	if(displayOption("no-defer")){
		switch(kind){
		case DELETE_TEXTURES: glDeleteTextures(n, names); break;
		case DELETE_BUFFERS: glDeleteBuffers(n, names); break;
		case DELETE_FRAMEBUFFERS: glDeleteFramebuffers(n, names); break;
		case DELETE_RENDERBUFFERS: glDeleteRenderbuffers(n, names); break;
		}
		return;
	}
	pendingDeletes[kind].insert(pendingDeletes[kind].end(), names, names + n);
}

static void
flushDeletes(void)
{
	bool any = false;
	for(const auto &names : pendingDeletes)
		any |= !names.empty();
	if(!any)
		return;
	::ps4::gGlCall = "glFinish before deletions";
	glFinish();
	::ps4::gGlCall = nullptr;
	deleteWaits++;
	// no vertex array left enabled pointing into a buffer about to go (a later draw would read through it)
	for(GLuint i = 0; i < 8; i++)
		glDisableVertexAttribArray(i);
	for(int kind = 0; kind < 4; kind++){
		std::vector<GLuint> &names = pendingDeletes[kind];
		if(names.empty())
			continue;
		const GLsizei n = (GLsizei)names.size();
		switch(kind){
		case DELETE_TEXTURES: glDeleteTextures(n, names.data()); break;
		case DELETE_BUFFERS: glDeleteBuffers(n, names.data()); break;
		case DELETE_FRAMEBUFFERS: glDeleteFramebuffers(n, names.data()); break;
		case DELETE_RENDERBUFFERS: glDeleteRenderbuffers(n, names.data()); break;
		}
		deletedNames += n;
		names.clear();
	}
}

// what frames ask of Piglet (rwgl3.h's macros count it in the glad-using files)
struct GlCounts { unsigned draws, bufferDatas, bufferSubDatas, textures; size_t bufferDataBytes, bufferSubDataBytes, textureBytes; };
GlCounts glCounts;

// A texture upload Piglet refused (a texture it refuses samples as black), the first 20 into the boot trace
void
textureUploaded(const char *call, GLint internalFormat, GLenum format, GLsizei width, GLsizei height)
{
	static int reported;
	const GLenum error = glGetError();
	if(error == GL_NO_ERROR || reported >= 20)
		return;
	reported++;
	char line[160];
	snprintf(line, sizeof(line), "texture: %s %dx%d internal format %#x format %#x: GL error %#x\n", call, (int)width,
	         (int)height, (unsigned)internalFormat, (unsigned)format, (unsigned)error);
	::ps4::bootTrace(line);
}

// One frame in every 5 s has each draw timed on the GPU (a glFinish before and after it); its slowest draws go to the
// boot trace with their program (shader: lines name the programs' sources) - 180 draws took ~2.7 s of GPU time a frame
// in the game (2026-12-01)
struct DrawTime { uint64_t us; GLint program; GLenum mode; GLsizei count; };
static bool sampling;
static std::vector<DrawTime> drawTimes;

// Every 5 s, the lighting values of the first skinned (character) draw, read back from the GPU: the cutscenes'
// characters came out black, lit right in play (2026-12-01)
// (since the cutscenes' characters and objects came out blue: every program drawn in the frame, up to 8, lit ones
// first seen - the rim-light pipelines' values with them)
static bool probeSkin;
static GLint probedPrograms[8];
static int numProbed;

static void
logSkinUniforms(void)
{
	GLint program = 0;
	glGetIntegerv(GL_CURRENT_PROGRAM, &program);
	if(program == 0 || glGetUniformLocation(program, "u_ambLight") < 0)
		return;
	for(int i = 0; i < numProbed; i++)
		if(probedPrograms[i] == program)
			return;
	if(numProbed == 8){
		probeSkin = false;
		return;
	}
	probedPrograms[numProbed++] = program;
	struct { const char *name; } vec4s[] = { { "u_ambLight" }, { "u_matColor" }, { "u_surfProps" }, { "u_lightParams[0]" },
		{ "u_lightColor[0]" }, { "u_lightDirection[0]" }, { "u_lightParams[1]" }, { "u_lightColor[1]" }, { "u_fogData" },
		{ "u_fogColor" }, { "u_rimData" }, { "u_rampStart" }, { "u_rampEnd" }, { "u_viewVec" } };
	char line[192];
	GLfloat colour[4] = { -1, -1, -1, -1 };
	GLint colourArray = 0;
	glGetVertexAttribfv(2 /* ATTRIB_COLOR, rwgl3.h */, GL_CURRENT_VERTEX_ATTRIB, colour);
	glGetVertexAttribiv(2, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &colourArray);
	snprintf(line, sizeof(line), "skin uniforms: program %d, colour array %d, constant colour %.2f %.2f %.2f %.2f\n",
	         (int)program, (int)colourArray, colour[0], colour[1], colour[2], colour[3]);
	::ps4::bootTrace(line);
	for(const auto &u : vec4s){
		const GLint loc = glGetUniformLocation(program, u.name);
		GLfloat v[4] = { 0, 0, 0, 0 };
		if(loc >= 0)
			glGetUniformfv(program, loc, v);
		snprintf(line, sizeof(line), "skin uniforms:   %-20s loc %3d  %.3f %.3f %.3f %.3f\n", u.name, (int)loc, v[0], v[1], v[2], v[3]);
		::ps4::bootTrace(line);
	}
}

// A draw whose vertex or index buffer has no storage is skipped: Piglet reads such a buffer's offsets as addresses
// and the game died in a car's wheels (matfxRenderCB, reading 0xc310, 2026-12-01) - a buffer deleted while a model
// still used it, or one whose glBufferData failed. Desktop GL draws nothing there. The first skips go to the boot trace.
static bool
buffersValid(bool indexed)
{
	GLint array = 0, size = 0;
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array);
	if(array == 0)
		return false;
	glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &size);
	if(size <= 0)
		return false;
	if(indexed){
		GLint element = 0;
		glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &element);
		if(element == 0)
			return false;
		glGetBufferParameteriv(GL_ELEMENT_ARRAY_BUFFER, GL_BUFFER_SIZE, &size);
		if(size <= 0)
			return false;
	}
	return true;
}

static void
reportSkip(bool indexed)
{
	static int skips;
	if(++skips > 20)
		return;
	GLint array = 0, element = 0;
	glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array);
	glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &element);
	char line[160];
	snprintf(line, sizeof(line), "draw skipped: %s, vertex buffer %d, index buffer %d, stage %s\n",
	         indexed ? "indexed" : "arrays", (int)array, (int)element, ::ps4::gStage ? ::ps4::gStage : "-");
	::ps4::bootTrace(line);
}

// a glBufferData that failed (out of memory: the buffer stays without storage), the first 20 into the boot trace
void
bufferUploaded(GLsizeiptr size)
{
	static int reported;
	const GLenum error = glGetError();
	if(error == GL_NO_ERROR || reported >= 20)
		return;
	reported++;
	char line[128];
	snprintf(line, sizeof(line), "buffer: glBufferData of %ld bytes: GL error %#x\n", (long)size, (unsigned)error);
	::ps4::bootTrace(line);
}

template<class Draw> static void
timedDraw(GLenum mode, GLsizei count, Draw draw, bool indexed)
{
	glCounts.draws++;
	if(!buffersValid(indexed)){
		reportSkip(indexed);
		return;
	}
	if(probeSkin)
		logSkinUniforms();
	if(!sampling){
		draw();
		return;
	}
	glFinish();
	const uint64_t t = sceKernelGetProcessTime();
	draw();
	glFinish();
	DrawTime d = { sceKernelGetProcessTime() - t, 0, mode, count };
	glGetIntegerv(GL_CURRENT_PROGRAM, &d.program);
	drawTimes.push_back(d);
}

void
drawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
	timedDraw(mode, count, [&]{ glDrawElements(mode, count, type, indices); }, true);
}

void
drawArrays(GLenum mode, GLint first, GLsizei count)
{
	timedDraw(mode, count, [&]{ glDrawArrays(mode, first, count); }, false);
}

static void
reportDrawTimes(void)
{
	if(!sampling)
		return;
	sampling = false;
	uint64_t total = 0;
	for(const DrawTime &d : drawTimes)
		total += d.us;
	char line[160];
	snprintf(line, sizeof(line), "draws: %zu timed, %.1f ms on the GPU in all\n", drawTimes.size(), total / 1000.0);
	::ps4::bootTrace(line);
	// the slowest 10, and the time per program
	std::vector<DrawTime> sorted = drawTimes;
	std::sort(sorted.begin(), sorted.end(), [](const DrawTime &a, const DrawTime &b){ return a.us > b.us; });
	for(size_t i = 0; i < sorted.size() && i < 10; i++){
		snprintf(line, sizeof(line), "draws:   %.2f ms program %d mode %u count %d\n", sorted[i].us / 1000.0,
		         (int)sorted[i].program, (unsigned)sorted[i].mode, (int)sorted[i].count);
		::ps4::bootTrace(line);
	}
	std::vector<std::pair<GLint, uint64_t>> perProgram;
	for(const DrawTime &d : drawTimes){
		auto it = std::find_if(perProgram.begin(), perProgram.end(), [&](const std::pair<GLint, uint64_t> &p){ return p.first == d.program; });
		if(it == perProgram.end())
			perProgram.push_back({ d.program, d.us });
		else
			it->second += d.us;
	}
	for(const auto &p : perProgram){
		snprintf(line, sizeof(line), "draws:   program %d: %.1f ms\n", (int)p.first, p.second / 1000.0);
		::ps4::bootTrace(line);
	}
	drawTimes.clear();
}

// Frame times into the boot trace every 5 s: how long a frame takes, how much of it is the swap (waiting for the GPU)
static void
timeFrame(uint64_t swapStart, uint64_t end)
{
	static uint64_t windowStart, lastEnd, swapTotal, worst;
	static unsigned frames;
	if(lastEnd == 0){
		windowStart = lastEnd = end;
		return;
	}
	const uint64_t frameTime = end - lastEnd;
	lastEnd = end;
	swapTotal += end - swapStart;
	if(frameTime > worst)
		worst = frameTime;
	++frames;
	if(end - windowStart < 5000000)
		return;
	const uint64_t gpu = gpuWait();
	size_t flexible = 0;
	// (OpenOrbis's header declares it taking a size_t; it takes a pointer)
	((int32_t (*)(size_t*))&sceKernelAvailableFlexibleMemorySize)(&flexible);
	char line[256];
	snprintf(line, sizeof(line), "perf: %.1f fps, frame %.1f ms (swap %.1f ms, worst %.1f ms, GPU wait %.1f ms), %s %dx%d, "
	         "flexible free %zu MiB, deleted %u after %u waits\n",
	         frames * 1e6 / (double)(end - windowStart), (end - windowStart) / 1000.0 / frames,
	         swapTotal / 1000.0 / frames, worst / 1000.0, gpu / 1000.0, video >= 0 ? "read-back" : "direct",
	         renderWidth * displayScale, renderHeight * displayScale, flexible >> 20, deletedNames, deleteWaits);
	::ps4::bootTrace(line);
	deletedNames = deleteWaits = 0;
	// per frame
	snprintf(line, sizeof(line), "perf:   per frame: %u draws, %u glBufferData (%.0f KiB), %u glBufferSubData (%.0f KiB), "
	         "%.1f textures (%.0f KiB)\n", glCounts.draws / frames, glCounts.bufferDatas / frames,
	         glCounts.bufferDataBytes / 1024.0 / frames, glCounts.bufferSubDatas / frames,
	         glCounts.bufferSubDataBytes / 1024.0 / frames, (double)glCounts.textures / frames,
	         glCounts.textureBytes / 1024.0 / frames);
	::ps4::bootTrace(line);
	memset(&glCounts, 0, sizeof(glCounts));
	// draw-timing (reVC-display.txt): the next frame's draws timed - each waits for a vblank (Piglet's glFinish), so
	// it costs seconds and is off by default
	sampling = displayOption("draw-timing");
	probeSkin = true;
	numProbed = 0;
	windowStart = end;
	swapTotal = worst = 0;
	frames = 0;
}

void
swap(void)
{
	++frame;
	const bool sample = frame == 1 || frame == 60;
	char line[128];
	const uint64_t start = sceKernelGetProcessTime();
	if(frame == 1 && readbackMode())
		openVideo();
	presentVideo(frame);
	// swap-too (reVC-display.txt): Piglet's swap as well in read-back mode (its picture goes nowhere on 13.50, but its
	// frame pipeline may need the swap to move on)
	if(video >= 0 && displayOption("swap-too"))
		eglSwapBuffers(display, surface);
	if(video < 0 && displayOption("alpha"))
		opaqueAlpha();
	::ps4::gGlCall = "eglSwapBuffers";
	const bool swapped = video >= 0 || eglSwapBuffers(display, surface);
	::ps4::gGlCall = nullptr;
	reportDrawTimes();
	flushDeletes();
	::ps4::frameDone();
	timeFrame(start, sceKernelGetProcessTime());
	if(!swapped){
		if(!reportedFailure){
			snprintf(line, sizeof(line), "graphics: frame %u swap failed EGL %x\n", frame, eglGetError());
			::ps4::bootTrace(line);
			reportedFailure = true;
		}
	}else{
		if(!splashHidden){
			int result = sceSystemServiceHideSplashScreen();
			if(sample){
				snprintf(line, sizeof(line), "graphics: hide splash returned %x\n", (unsigned)result);
				::ps4::bootTrace(line);
			}
			splashHidden = result >= 0;
		}
		if(!sample)
			return;
		snprintf(line, sizeof(line), "graphics: frame %u output %s\n", frame, video >= 0 ? "VideoOut" : "EGL");
		::ps4::bootTrace(line);
	}
}

struct Proc { const char *name; void *fn; };
static const Proc procs[] = {
#define PROC(f) { #f, (void*)&f },
#include "gl3ps4_procs.inc"
#undef PROC
};

void*
getProcAddress(const char *name)
{
	for(const Proc &p : procs)
		if(strcmp(p.name, name) == 0)
			return p.fn;
	return (void*)eglGetProcAddress(name); // extensions
}

}
}
}

#endif
