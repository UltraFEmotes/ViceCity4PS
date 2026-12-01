#ifdef RW_GL3
#include "glad/glad.h"
#ifdef LIBRW_PS4
// The PS4: textures, buffers and framebuffers deleted only once the GPU is done with the frames that used them
// (gl3ps4.cpp). Piglet frees their memory at once while the CPU runs frames ahead of the GPU, and the GPU reading
// freed memory ends the process with no signal - the game vanished on Start Game, which deletes the menu's textures
// (2026-12-01).
namespace rw { namespace gl3 { namespace ps4 {
enum { DELETE_TEXTURES, DELETE_BUFFERS, DELETE_FRAMEBUFFERS, DELETE_RENDERBUFFERS };
void deleteLater(int kind, GLsizei n, const GLuint *names);
}}}
#undef glDeleteTextures
#undef glDeleteBuffers
#undef glDeleteFramebuffers
#undef glDeleteRenderbuffers
#define glDeleteTextures(n, names) rw::gl3::ps4::deleteLater(rw::gl3::ps4::DELETE_TEXTURES, n, names)
#define glDeleteBuffers(n, names) rw::gl3::ps4::deleteLater(rw::gl3::ps4::DELETE_BUFFERS, n, names)
#define glDeleteFramebuffers(n, names) rw::gl3::ps4::deleteLater(rw::gl3::ps4::DELETE_FRAMEBUFFERS, n, names)
#define glDeleteRenderbuffers(n, names) rw::gl3::ps4::deleteLater(rw::gl3::ps4::DELETE_RENDERBUFFERS, n, names)
// what a frame asks of Piglet, counted for the boot trace's perf lines (gl3ps4.cpp): draws, buffer (re)allocations and
// uploads, texture uploads - the game ran at 1-2 fps with seconds of GPU time a frame (2026-12-01)
namespace rw { namespace gl3 { namespace ps4 {
struct GlCounts { unsigned draws, bufferDatas, bufferSubDatas, textures; size_t bufferDataBytes, bufferSubDataBytes, textureBytes; };
extern GlCounts glCounts;
void drawElements(GLenum mode, GLsizei count, GLenum type, const void *indices);
void textureUploaded(const char *call, GLint internalFormat, GLenum format, GLsizei width, GLsizei height);
void bufferUploaded(GLsizeiptr size);
void drawArrays(GLenum mode, GLint first, GLsizei count);
}}}
#undef glDrawElements
#undef glDrawArrays
#undef glBufferData
#undef glBufferSubData
#undef glTexImage2D
#undef glCompressedTexImage2D
#define glDrawElements(m, n, t, i) rw::gl3::ps4::drawElements(m, n, t, i)
#define glDrawArrays(m, f, n) rw::gl3::ps4::drawArrays(m, f, n)
#define glBufferData(t, size, p, u) (rw::gl3::ps4::glCounts.bufferDatas++, \
	rw::gl3::ps4::glCounts.bufferDataBytes += (size_t)(size), glad_glBufferData(t, size, p, u))
#define glBufferSubData(t, o, size, p) (rw::gl3::ps4::glCounts.bufferSubDatas++, \
	rw::gl3::ps4::glCounts.bufferSubDataBytes += (size_t)(size), glad_glBufferSubData(t, o, size, p))
// (the internal format is the format: OpenGL ES 2 has no sized ones - Piglet refused GL_RGBA8 and the texture kept
// whatever its memory held, the characters' textures coloured noise, 2026-12-01)
#define glTexImage2D(t, l, i, w, h, b, f, ty, p) (rw::gl3::ps4::glCounts.textures++, \
	rw::gl3::ps4::glCounts.textureBytes += (size_t)(w) * (h) * 4, glad_glTexImage2D(t, l, (GLint)(f), w, h, b, f, ty, p), \
	rw::gl3::ps4::textureUploaded("glTexImage2D", i, f, w, h))
#define glCompressedTexImage2D(t, l, f, w, h, b, size, p) (rw::gl3::ps4::glCounts.textures++, \
	rw::gl3::ps4::glCounts.textureBytes += (size_t)(size), glad_glCompressedTexImage2D(t, l, f, w, h, b, size, p), \
	rw::gl3::ps4::textureUploaded("glCompressedTexImage2D", f, f, w, h))
#endif
#ifdef LIBRW_SDL2
#include <SDL.h>
#else
#include <GLFW/glfw3.h>
#endif
#endif

namespace rw {

#ifdef RW_GL3
struct EngineOpenParams
{
#ifdef LIBRW_SDL2
	SDL_Window **window;
	bool32 fullscreen;
#else
	GLFWwindow **window;
#endif
	int width, height;
	const char *windowtitle;
};
#endif

namespace gl3 {

void registerPlatformPlugins(void);

extern Device renderdevice;

// arguments to glVertexAttribPointer basically
struct AttribDesc
{
	uint32 index;
	int32  type;
	bool32 normalized;
	int32  size;
	uint32 stride;
	uint32 offset;
};

enum AttribIndices
{
	ATTRIB_POS = 0,
	ATTRIB_NORMAL,
	ATTRIB_COLOR,
	ATTRIB_WEIGHTS,
	ATTRIB_INDICES,
	ATTRIB_TEXCOORDS0,
	ATTRIB_TEXCOORDS1,
	ATTRIB_TEXCOORDS2,
	ATTRIB_TEXCOORDS3,
	ATTRIB_TEXCOORDS4,
	ATTRIB_TEXCOORDS5,
	ATTRIB_TEXCOORDS6,
	ATTRIB_TEXCOORDS7,
};

// default uniform indices
extern int32 u_matColor;
extern int32 u_surfProps;

struct InstanceData
{
	uint32    numIndex;
	uint32    minVert;	// not used for rendering
	int32     numVertices;	//
	Material *material;
	bool32    vertexAlpha;
	uint32    program;
	uint32    offset;
};

struct InstanceDataHeader : rw::InstanceDataHeader
{
	uint32      serialNumber;
	uint32      numMeshes;
	uint16     *indexBuffer;
	uint32      primType;
	uint8      *vertexBuffer;
	int32       numAttribs;
	AttribDesc *attribDesc;
	uint32      totalNumIndex;
	uint32      totalNumVertex;

	uint32      ibo;
	uint32      vbo;		// or 2?
#ifdef RW_GL_USE_VAOS
	uint32      vao;
#endif

	InstanceData *inst;
};

#ifdef RW_GL3

struct Shader;

extern Shader *defaultShader, *defaultShader_noAT;
extern Shader *defaultShader_fullLight, *defaultShader_fullLight_noAT;

struct Im3DVertex
{
	V3d     position;
	V3d     normal;		// librw extension
	uint8   r, g, b, a;
	float32 u, v;

	void setX(float32 x) { this->position.x = x; }
	void setY(float32 y) { this->position.y = y; }
	void setZ(float32 z) { this->position.z = z; }
	void setNormalX(float32 x) { this->normal.x = x; }
	void setNormalY(float32 y) { this->normal.y = y; }
	void setNormalZ(float32 z) { this->normal.z = z; }
	void setColor(uint8 r, uint8 g, uint8 b, uint8 a) {
		this->r = r; this->g = g; this->b = b; this->a = a; }
	void setU(float32 u) { this->u = u; }
	void setV(float32 v) { this->v = v; }

	float getX(void) { return this->position.x; }
	float getY(void) { return this->position.y; }
	float getZ(void) { return this->position.z; }
	float getNormalX(void) { return this->normal.x; }
	float getNormalY(void) { return this->normal.y; }
	float getNormalZ(void) { return this->normal.z; }
	RGBA getColor(void) { return makeRGBA(this->r, this->g, this->b, this->a); }
	float getU(void) { return this->u; }
	float getV(void) { return this->v; }
};
extern RGBA im3dMaterialColor;
extern SurfaceProperties im3dSurfaceProps;

struct Im2DVertex
{
	float32 x, y, z, w;
	uint8   r, g, b, a;
	float32 u, v;

	void setScreenX(float32 x) { this->x = x; }
	void setScreenY(float32 y) { this->y = y; }
	void setScreenZ(float32 z) { this->z = z; }
	// This is a bit unefficient but we have to counteract GL's divide, so multiply
	void setCameraZ(float32 z) { this->w = z; }
	void setRecipCameraZ(float32 recipz) { this->w = 1.0f/recipz; }
	void setColor(uint8 r, uint8 g, uint8 b, uint8 a) {
		this->r = r; this->g = g; this->b = b; this->a = a; }
	void setU(float32 u, float recipz) { this->u = u; }
	void setV(float32 v, float recipz) { this->v = v; }

	float getScreenX(void) { return this->x; }
	float getScreenY(void) { return this->y; }
	float getScreenZ(void) { return this->z; }
	float getCameraZ(void) { return this->w; }
	float getRecipCameraZ(void) { return 1.0f/this->w; }
	RGBA getColor(void) { return makeRGBA(this->r, this->g, this->b, this->a); }
	float getU(void) { return this->u; }
	float getV(void) { return this->v; }
};

void setAttribPointers(AttribDesc *attribDescs, int32 numAttribs);
void disableAttribPointers(AttribDesc *attribDescs, int32 numAttribs);
void setupVertexInput(InstanceDataHeader *header);
void teardownVertexInput(InstanceDataHeader *header);

// Render state

// Vertex shader bits
enum
{
	// These should be low so they could be used as indices
	VSLIGHT_DIRECT	= 1,
	VSLIGHT_POINT	= 2,
	VSLIGHT_SPOT	= 4,
	VSLIGHT_MASK	= 7,	// all the above
	// less critical
	VSLIGHT_AMBIENT = 8,
};

extern const char *shaderDecl;	// #version stuff
extern const char *header_vert_src;
extern const char *header_frag_src;

extern Shader *im2dOverrideShader;

// per Scene
void setProjectionMatrix(float32*);
void setViewMatrix(float32*);

// per Object
void setWorldMatrix(Matrix*);
int32 setLights(WorldLights *lightData);

// per Mesh
void setTexture(int32 n, Texture *tex);
void setMaterial(const RGBA &color, const SurfaceProperties &surfaceprops, float extraSurfProp = 0.0f);
inline void setMaterial(uint32 flags, const RGBA &color, const SurfaceProperties &surfaceprops, float extraSurfProp = 0.0f)
{
	static RGBA white = { 255, 255, 255, 255 };
	if(flags & Geometry::MODULATE)
		setMaterial(color, surfaceprops, extraSurfProp);
	else
		setMaterial(white, surfaceprops, extraSurfProp);
}

void setAlphaBlend(bool32 enable);
bool32 getAlphaBlend(void);

bool32 getAlphaTest(void);

void bindFramebuffer(uint32 fbo);
uint32 bindTexture(uint32 texid);

void flushCache(void);

#endif

class ObjPipeline : public rw::ObjPipeline
{
public:
	void init(void);
	static ObjPipeline *create(void);

	void (*instanceCB)(Geometry *geo, InstanceDataHeader *header, bool32 reinstance);
	void (*uninstanceCB)(Geometry *geo, InstanceDataHeader *header);
	void (*renderCB)(Atomic *atomic, InstanceDataHeader *header);
};

void defaultInstanceCB(Geometry *geo, InstanceDataHeader *header, bool32 reinstance);
void defaultUninstanceCB(Geometry *geo, InstanceDataHeader *header);
void defaultRenderCB(Atomic *atomic, InstanceDataHeader *header);
int32 lightingCB(Atomic *atomic);
int32 lightingCB(void);

void drawInst_simple(InstanceDataHeader *header, InstanceData *inst);
// Emulate PS2 GS alpha test FB_ONLY case: failed alpha writes to frame- but not to depth buffer
void drawInst_GSemu(InstanceDataHeader *header, InstanceData *inst);
// This one switches between the above two depending on render state;
void drawInst(InstanceDataHeader *header, InstanceData *inst);


void *destroyNativeData(void *object, int32, int32);

ObjPipeline *makeDefaultPipeline(void);

// Native Texture and Raster

struct Gl3Raster
{
	// arguments to glTexImage2D
	int32 internalFormat;
	int32 type;
	int32 format;
	int32 bpp;	// bytes per pixel
	// texture object
	uint32 texid;

	bool isCompressed;
	bool hasAlpha;
	bool autogenMipmap;
	int8 numLevels;
	// cached filtermode and addressing
	uint8 filterMode;
	uint8 addressU;
	uint8 addressV;
	int32 maxAnisotropy;

	uint32 fbo;		// used for camera texture only!
	Raster *fboMate;	// color or zbuffer raster mate of this one
	RasterLevels *backingStore;	// if we can't read back GPU memory but have to
};

struct Gl3Caps
{
	int gles;
	int glversion;
	bool dxtSupported;
	bool astcSupported;	// not used yet
	float maxAnisotropy;
};
extern Gl3Caps gl3Caps;
// GLES can't read back textures very nicely.
// In most cases that's not an issue, but when it is,
// this has to be set before the texture is filled:
extern bool32 needToReadBackTextures;

void allocateDXT(Raster *raster, int32 dxt, int32 numLevels, bool32 hasAlpha);

Texture *readNativeTexture(Stream *stream);
void writeNativeTexture(Texture *tex, Stream *stream);
uint32 getSizeNativeTexture(Texture *tex);

extern int32 nativeRasterOffset;
void registerNativeRaster(void);
#define GETGL3RASTEREXT(raster) PLUGINOFFSET(Gl3Raster, raster, rw::gl3::nativeRasterOffset)

}
}
