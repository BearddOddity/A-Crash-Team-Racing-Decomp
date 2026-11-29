#ifndef PLATFORM_NATIVE_HD_SKINS_H
#define PLATFORM_NATIVE_HD_SKINS_H

// HD skins: a racer's model as a modern mesh, far more polygons and full-size textures than a .ctr can hold, read
// from a skin folder's model_hd.glb (glTF 2.0 binary, as Blender exports it). Only the PC port reads it, and only
// with ctr_native.ini's [graphics] hd_skins on; off, or with no such file, the racer is drawn as before.
//
// The file:
//   - every mesh in the scene, with its node's transform, is one model;
//   - positions in the add-on's units: a CTR model unit times `unit` Blender units (mod.ini's hd_unit, 0.01 by
//     default, the CTR-tools add-on's import scale), Blender's +Y up glTF export as it comes;
//   - one morph target (shape key) per game animation frame, named "<anim>|<NNN>" as the add-on names the
//     original's (e.g. "steer|004"); other shape keys are left out. No morph targets: one pose for every frame;
//   - textures: each material's base color image, PNG or JPEG, inside the .glb or a file beside it.
// Nothing here draws (no SDL, no GL): the renderer uploads what this keeps.

#include <stddef.h>
#include <stdint.h>

#define NATIVE_HD_FILE_MAX       (64u * 1024u * 1024u) // the .glb (and each file beside it)
#define NATIVE_HD_VERTICES_MAX   (256u * 1024u)
#define NATIVE_HD_INDICES_MAX    (3u * 512u * 1024u)
#define NATIVE_HD_FRAMES_MAX     1024
#define NATIVE_HD_POSE_BYTES_MAX (96u * 1024u * 1024u) // every frame's positions together
#define NATIVE_HD_IMAGE_SIDE_MAX 4096
#define NATIVE_HD_IMAGE_BYTES_MAX (96u * 1024u * 1024u) // every texture's RGBA together
#define NATIVE_HD_NAME_BYTES     32
#define NATIVE_HD_UNIT_DEFAULT   0.01f

struct NativeHdImage
{
	int width;
	int height;
	unsigned char *rgba; // width * height * 4, top row first
};

enum
{
	NATIVE_HD_ALPHA_OPAQUE,
	NATIVE_HD_ALPHA_MASK,  // drawn where alpha >= alphaCutoff
	NATIVE_HD_ALPHA_BLEND,
};

// A run of triangles with one material.
struct NativeHdDraw
{
	uint32_t firstIndex;
	uint32_t indexCount;
	int image;       // index into images, -1: no texture
	float color[4];  // the material's base color factor, linear RGBA
	int alphaMode;   // NATIVE_HD_ALPHA_*
	float alphaCutoff;
	int doubleSided;
};

struct NativeHdFrame
{
	char anim[NATIVE_HD_NAME_BYTES]; // "" for the rest pose (frame 0)
	int frame;
};

struct NativeHdSkin
{
	uint32_t vertexCount;
	uint32_t indexCount;
	int frameCount;               // 1 + the animation frames the file has
	struct NativeHdFrame *frames; // frameCount
	float *positions;             // frameCount * vertexCount * 3, CTR model units (x, y up, z)
	float *normals;               // vertexCount * 3 (rest pose), or NULL
	float *uvs;                   // vertexCount * 2, glTF's (0, 0) = the image's top left
	float *colors;                // vertexCount * 4, linear RGBA, 1 where the file has none
	uint32_t *indices;            // indexCount, three per triangle
	int drawCount;
	struct NativeHdDraw *draws;
	int imageCount;
	struct NativeHdImage *images;
	float boundsMin[3]; // over every frame
	float boundsMax[3];
};

// Reads `path`. `unit`: Blender units per CTR model unit (<= 0: NATIVE_HD_UNIT_DEFAULT). Files a buffer or image
// names are read only from the .glb's own folder, never by a path. 1 on success; 0 with the reason in `error`, and
// `skin` left empty.
int NativeHdSkin_Load(struct NativeHdSkin *skin, const char *path, float unit, char *error, size_t errorBytes);
void NativeHdSkin_Free(struct NativeHdSkin *skin);
// The frame to draw for animation `anim`'s frame `frame`: that one, else the anim's nearest earlier frame the file
// has, else its first, else the rest pose (0).
int NativeHdSkin_FindFrame(const struct NativeHdSkin *skin, const char *anim, int frame);
// Bytes the skin holds in memory.
size_t NativeHdSkin_Bytes(const struct NativeHdSkin *skin);

#endif
