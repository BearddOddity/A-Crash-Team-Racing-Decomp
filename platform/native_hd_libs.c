// The two libraries HD skins read files with (platform/native_hd_skins.c), built once here with their own warnings
// left as their authors keep them: cgltf (MIT, externals/cgltf) and stb_image (public domain / MIT, externals/stb).

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wall"
#pragma clang diagnostic ignored "-Wextra"
#pragma clang diagnostic ignored "-Wenum-conversion"
#pragma clang diagnostic ignored "-Wswitch-enum"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#pragma clang diagnostic ignored "-Wc23-extensions"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wswitch-enum"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#define CGLTF_IMPLEMENTATION
#include "../externals/cgltf/cgltf.h"
#undef CGLTF_IMPLEMENTATION // main.c builds every platform file as one: the next include is declarations only

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 4096
#include "../externals/stb/stb_image.h"
#undef STB_IMAGE_IMPLEMENTATION

// native_hd_skins.c decodes through this, so only this file needs stb_image.h.
unsigned char *NativeHd_DecodeImage(const unsigned char *bytes, int size, int *width, int *height)
{
	int channels = 0;
	return stbi_load_from_memory(bytes, size, width, height, &channels, 4);
}

void NativeHd_FreeImage(unsigned char *rgba)
{
	stbi_image_free(rgba);
}

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif
