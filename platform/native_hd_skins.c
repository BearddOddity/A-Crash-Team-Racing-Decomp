#include "platform/native_hd_skins.h"

#include "../externals/cgltf/cgltf.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: kept free of SDL, GL and game headers so tests can build it alone (see native_hd_skins.h).

unsigned char *NativeHd_DecodeImage(const unsigned char *bytes, int size, int *width, int *height);
void NativeHd_FreeImage(unsigned char *rgba);

static void NativeHd_Error(char *error, size_t errorBytes, const char *fmt, ...)
{
	va_list args;
	if ((error == NULL) || (errorBytes == 0))
	{
		return;
	}
	va_start(args, fmt);
	vsnprintf(error, errorBytes, fmt, args);
	va_end(args);
}

// A file named by the .glb: a bare name in the .glb's own folder, never a path or a URL.
static int NativeHd_BareName(const char *name)
{
	return (name != NULL) && (name[0] != '\0') && (strchr(name, '/') == NULL) && (strchr(name, '\\') == NULL) &&
		   (strchr(name, ':') == NULL) && (strstr(name, "..") == NULL) && (strchr(name, '%') == NULL);
}

static void NativeHd_Folder(char *out, size_t outBytes, const char *path)
{
	const char *slash = strrchr(path, '/');
	const char *back = strrchr(path, '\\');
	size_t n;
	if ((back != NULL) && ((slash == NULL) || (back > slash)))
	{
		slash = back;
	}
	n = (slash == NULL) ? 0 : (size_t)(slash - path) + 1;
	if (n >= outBytes)
	{
		n = 0;
	}
	memcpy(out, path, n);
	out[n] = '\0';
}

static unsigned char *NativeHd_ReadFile(const char *path, size_t *size)
{
	FILE *file = fopen(path, "rb");
	unsigned char *bytes = NULL;
	long length;

	if (file == NULL)
	{
		return NULL;
	}
	if ((fseek(file, 0, SEEK_END) == 0) && ((length = ftell(file)) > 0) && ((unsigned long)length <= NATIVE_HD_FILE_MAX) &&
		(fseek(file, 0, SEEK_SET) == 0))
	{
		bytes = (unsigned char *)malloc((size_t)length);
		if ((bytes != NULL) && (fread(bytes, 1, (size_t)length, file) != (size_t)length))
		{
			free(bytes);
			bytes = NULL;
		}
		*size = (size_t)length;
	}
	fclose(file);
	return bytes;
}

// "steer|004" -> anim "steer", frame 4. 0 for a shape key that is no game frame.
static int NativeHd_ParseFrameName(const char *name, struct NativeHdFrame *out)
{
	const char *bar = (name != NULL) ? strrchr(name, '|') : NULL;
	size_t animBytes;
	char *end;
	long frame;

	if ((bar == NULL) || (bar == name) || (bar[1] == '\0'))
	{
		return 0;
	}
	animBytes = (size_t)(bar - name);
	if (animBytes >= sizeof(out->anim))
	{
		return 0;
	}
	frame = strtol(bar + 1, &end, 10);
	if ((*end != '\0') || (frame < 0) || (frame > 0xffff))
	{
		return 0;
	}
	memcpy(out->anim, name, animBytes);
	out->anim[animBytes] = '\0';
	out->frame = (int)frame;
	return 1;
}

static int NativeHd_FindNamed(const struct NativeHdFrame *frames, int count, const struct NativeHdFrame *f)
{
	for (int i = 1; i < count; i++)
	{
		if ((frames[i].frame == f->frame) && (strcmp(frames[i].anim, f->anim) == 0))
		{
			return i;
		}
	}
	return -1;
}

static int NativeHd_IsMeshNode(const cgltf_node *node)
{
	return (node->mesh != NULL) && (node->skin == NULL);
}

// glTF position (+Y up, Blender units) -> CTR model units.
static void NativeHd_Point(const float m[16], const float in[3], float unit, float out[3])
{
	for (int a = 0; a < 3; a++)
	{
		out[a] = (m[a] * in[0] + m[4 + a] * in[1] + m[8 + a] * in[2] + m[12 + a]) / unit;
	}
}

static void NativeHd_Normal(const float m[16], const float in[3], float out[3])
{
	float len;
	for (int a = 0; a < 3; a++)
	{
		out[a] = m[a] * in[0] + m[4 + a] * in[1] + m[8 + a] * in[2];
	}
	len = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
	if (len > 0.0f)
	{
		out[0] /= len;
		out[1] /= len;
		out[2] /= len;
	}
}

static const cgltf_accessor *NativeHd_Attribute(const cgltf_attribute *attributes, cgltf_size count, cgltf_attribute_type type, int index)
{
	for (cgltf_size i = 0; i < count; i++)
	{
		if ((attributes[i].type == type) && (attributes[i].index == index))
		{
			return attributes[i].data;
		}
	}
	return NULL;
}

static int NativeHd_Unpack(const cgltf_accessor *accessor, float *out, cgltf_size vertices, int components)
{
	const cgltf_size have = cgltf_num_components(accessor->type);
	float *tmp;
	if ((accessor->count != vertices) || (have < (cgltf_size)components) || (have > 4))
	{
		return 0;
	}
	if (have == (cgltf_size)components)
	{
		return cgltf_accessor_unpack_floats(accessor, out, vertices * have) == vertices * have;
	}
	tmp = (float *)malloc(vertices * have * sizeof(float));
	if ((tmp == NULL) || (cgltf_accessor_unpack_floats(accessor, tmp, vertices * have) != vertices * have))
	{
		free(tmp);
		return 0;
	}
	for (cgltf_size v = 0; v < vertices; v++)
	{
		memcpy(out + v * components, tmp + v * have, (size_t)components * sizeof(float));
	}
	free(tmp);
	return 1;
}

static int NativeHd_LoadImage(struct NativeHdImage *out, const cgltf_image *image, const char *folder, size_t *total, char *error,
							  size_t errorBytes)
{
	const unsigned char *bytes = NULL;
	unsigned char *owned = NULL;
	size_t size = 0;
	int width = 0, height = 0;

	if (image->buffer_view != NULL)
	{
		const cgltf_buffer_view *view = image->buffer_view;
		if ((view->buffer->data == NULL) || (view->offset + view->size > view->buffer->size))
		{
			NativeHd_Error(error, errorBytes, "image %s: its bytes are outside the file", image->name ? image->name : "");
			return 0;
		}
		bytes = (const unsigned char *)view->buffer->data + view->offset;
		size = view->size;
	}
	else if (NativeHd_BareName(image->uri))
	{
		char path[1024];
		snprintf(path, sizeof(path), "%s%s", folder, image->uri);
		owned = NativeHd_ReadFile(path, &size);
		if (owned == NULL)
		{
			NativeHd_Error(error, errorBytes, "image %s: can't read it beside the .glb", image->uri);
			return 0;
		}
		bytes = owned;
	}
	else
	{
		NativeHd_Error(error, errorBytes, "image %s: only images inside the .glb or beside it", image->uri ? "named by a path" : "with no data");
		return 0;
	}
	if (size > 0x7fffffff)
	{
		free(owned);
		NativeHd_Error(error, errorBytes, "image too big");
		return 0;
	}
	out->rgba = NativeHd_DecodeImage(bytes, (int)size, &width, &height);
	free(owned);
	if (out->rgba == NULL)
	{
		NativeHd_Error(error, errorBytes, "image %s: not a PNG or JPEG this game can read", image->name ? image->name : "");
		return 0;
	}
	if ((width <= 0) || (height <= 0) || (width > NATIVE_HD_IMAGE_SIDE_MAX) || (height > NATIVE_HD_IMAGE_SIDE_MAX) ||
		(*total + (size_t)width * (size_t)height * 4 > NATIVE_HD_IMAGE_BYTES_MAX))
	{
		NativeHd_FreeImage(out->rgba);
		out->rgba = NULL;
		NativeHd_Error(error, errorBytes, "image %dx%d: textures go up to %dx%d, %u MB in all", width, height, NATIVE_HD_IMAGE_SIDE_MAX,
					   NATIVE_HD_IMAGE_SIDE_MAX, NATIVE_HD_IMAGE_BYTES_MAX >> 20);
		return 0;
	}
	*total += (size_t)width * (size_t)height * 4;
	out->width = width;
	out->height = height;
	return 1;
}

void NativeHdSkin_Free(struct NativeHdSkin *skin)
{
	if (skin == NULL)
	{
		return;
	}
	for (int i = 0; i < skin->imageCount; i++)
	{
		if (skin->images[i].rgba != NULL)
		{
			NativeHd_FreeImage(skin->images[i].rgba);
		}
	}
	free(skin->images);
	free(skin->frames);
	free(skin->positions);
	free(skin->normals);
	free(skin->uvs);
	free(skin->colors);
	free(skin->indices);
	free(skin->draws);
	memset(skin, 0, sizeof(*skin));
}

// Pass 1 counts, pass 2 fills: every triangle primitive of every mesh node in the default scene (or every node).
struct NativeHdBuild
{
	const cgltf_data *data;
	float unit;
	const char *folder;
	char *error;
	size_t errorBytes;
	struct NativeHdSkin *skin;
	const cgltf_image **imageOf; // skin->images[i] came from imageOf[i]
	size_t imageBytes;
};

static int NativeHd_ImageIndex(struct NativeHdBuild *b, const cgltf_material *material)
{
	const cgltf_texture *texture;
	const cgltf_image *image;
	if ((material == NULL) || !material->has_pbr_metallic_roughness)
	{
		return -1;
	}
	texture = material->pbr_metallic_roughness.base_color_texture.texture;
	if (texture == NULL)
	{
		return -1;
	}
	image = texture->image;
	if (image == NULL)
	{
		return -1;
	}
	for (int i = 0; i < b->skin->imageCount; i++)
	{
		if (b->imageOf[i] == image)
		{
			return i;
		}
	}
	if (!NativeHd_LoadImage(&b->skin->images[b->skin->imageCount], image, b->folder, &b->imageBytes, b->error, b->errorBytes))
	{
		return -2;
	}
	b->imageOf[b->skin->imageCount] = image;
	return b->skin->imageCount++;
}

static int NativeHd_Primitive(struct NativeHdBuild *b, const cgltf_node *node, const cgltf_primitive *prim, uint32_t *vertexAt,
							  uint32_t *indexAt)
{
	struct NativeHdSkin *skin = b->skin;
	const cgltf_mesh *mesh = node->mesh;
	const cgltf_accessor *pos = NativeHd_Attribute(prim->attributes, prim->attributes_count, cgltf_attribute_type_position, 0);
	const cgltf_accessor *nrm = NativeHd_Attribute(prim->attributes, prim->attributes_count, cgltf_attribute_type_normal, 0);
	const cgltf_accessor *col = NativeHd_Attribute(prim->attributes, prim->attributes_count, cgltf_attribute_type_color, 0);
	const cgltf_material *material = prim->material;
	const cgltf_accessor *uv;
	const cgltf_size n = pos->count;
	const uint32_t base = *vertexAt;
	struct NativeHdDraw *draw = &skin->draws[skin->drawCount];
	float m[16];
	float *tmp;
	int texcoord = 0;

	cgltf_node_transform_world(node, m);
	tmp = (float *)malloc(n * 4 * sizeof(float));
	if (tmp == NULL)
	{
		NativeHd_Error(b->error, b->errorBytes, "out of memory");
		return 0;
	}

	// Rest pose.
	if (!NativeHd_Unpack(pos, tmp, n, 3))
	{
		free(tmp);
		NativeHd_Error(b->error, b->errorBytes, "mesh %s: positions it can't read", mesh->name ? mesh->name : "");
		return 0;
	}
	for (cgltf_size v = 0; v < n; v++)
	{
		NativeHd_Point(m, tmp + v * 3, b->unit, skin->positions + (base + v) * 3);
	}
	// Each animation frame: the rest pose plus that shape key's offsets, or the rest pose where this mesh has none.
	for (int f = 1; f < skin->frameCount; f++)
	{
		const cgltf_accessor *delta = NULL;
		float *out = skin->positions + ((size_t)f * skin->vertexCount + base) * 3;
		for (cgltf_size t = 0; (t < mesh->target_names_count) && (t < prim->targets_count); t++)
		{
			struct NativeHdFrame named;
			if (NativeHd_ParseFrameName(mesh->target_names[t], &named) && (named.frame == skin->frames[f].frame) &&
				(strcmp(named.anim, skin->frames[f].anim) == 0))
			{
				delta = NativeHd_Attribute(prim->targets[t].attributes, prim->targets[t].attributes_count, cgltf_attribute_type_position, 0);
				break;
			}
		}
		if (delta == NULL)
		{
			memcpy(out, skin->positions + (size_t)base * 3, n * 3 * sizeof(float));
			continue;
		}
		if (!NativeHd_Unpack(pos, tmp, n, 3) || (delta->count != n))
		{
			free(tmp);
			NativeHd_Error(b->error, b->errorBytes, "mesh %s: shape key %s|%03d doesn't fit the mesh", mesh->name ? mesh->name : "",
						   skin->frames[f].anim, skin->frames[f].frame);
			return 0;
		}
		{
			float *d = (float *)malloc(n * 3 * sizeof(float));
			if ((d == NULL) || !NativeHd_Unpack(delta, d, n, 3))
			{
				free(d);
				free(tmp);
				NativeHd_Error(b->error, b->errorBytes, "mesh %s: shape key %s|%03d it can't read", mesh->name ? mesh->name : "",
							   skin->frames[f].anim, skin->frames[f].frame);
				return 0;
			}
			for (cgltf_size i = 0; i < n * 3; i++)
			{
				tmp[i] += d[i];
			}
			free(d);
		}
		for (cgltf_size v = 0; v < n; v++)
		{
			NativeHd_Point(m, tmp + v * 3, b->unit, out + v * 3);
		}
	}

	if ((nrm != NULL) && NativeHd_Unpack(nrm, tmp, n, 3))
	{
		for (cgltf_size v = 0; v < n; v++)
		{
			NativeHd_Normal(m, tmp + v * 3, skin->normals + (base + v) * 3);
		}
	}
	else
	{
		memset(skin->normals + (size_t)base * 3, 0, n * 3 * sizeof(float));
	}

	if ((material != NULL) && material->has_pbr_metallic_roughness)
	{
		texcoord = material->pbr_metallic_roughness.base_color_texture.texcoord;
	}
	uv = NativeHd_Attribute(prim->attributes, prim->attributes_count, cgltf_attribute_type_texcoord, texcoord);
	if ((uv == NULL) || !NativeHd_Unpack(uv, skin->uvs + (size_t)base * 2, n, 2))
	{
		memset(skin->uvs + (size_t)base * 2, 0, n * 2 * sizeof(float));
	}

	if ((col != NULL) && (cgltf_num_components(col->type) >= 3) && NativeHd_Unpack(col, tmp, n, (int)cgltf_num_components(col->type)))
	{
		const int c = (int)cgltf_num_components(col->type);
		for (cgltf_size v = 0; v < n; v++)
		{
			float *out = skin->colors + (base + v) * 4;
			out[0] = tmp[v * c + 0];
			out[1] = tmp[v * c + 1];
			out[2] = tmp[v * c + 2];
			out[3] = (c == 4) ? tmp[v * c + 3] : 1.0f;
		}
	}
	else
	{
		for (cgltf_size v = 0; v < n * 4; v++)
		{
			skin->colors[(size_t)base * 4 + v] = 1.0f;
		}
	}
	free(tmp);

	// Triangles, as indices into the whole skin.
	draw->firstIndex = *indexAt;
	if (prim->indices != NULL)
	{
		draw->indexCount = (uint32_t)prim->indices->count;
		for (cgltf_size i = 0; i < prim->indices->count; i++)
		{
			const cgltf_size index = cgltf_accessor_read_index(prim->indices, i);
			if (index >= n)
			{
				NativeHd_Error(b->error, b->errorBytes, "mesh %s: a triangle names vertex %u of %u", mesh->name ? mesh->name : "", (unsigned)index,
							   (unsigned)n);
				return 0;
			}
			skin->indices[*indexAt + i] = base + (uint32_t)index;
		}
	}
	else
	{
		draw->indexCount = (uint32_t)n;
		for (cgltf_size i = 0; i < n; i++)
		{
			skin->indices[*indexAt + i] = base + (uint32_t)i;
		}
	}

	draw->image = NativeHd_ImageIndex(b, material);
	if (draw->image == -2)
	{
		return 0;
	}
	draw->color[0] = draw->color[1] = draw->color[2] = draw->color[3] = 1.0f;
	draw->alphaMode = NATIVE_HD_ALPHA_OPAQUE;
	draw->alphaCutoff = 0.5f;
	draw->doubleSided = 0;
	if (material != NULL)
	{
		if (material->has_pbr_metallic_roughness)
		{
			memcpy(draw->color, material->pbr_metallic_roughness.base_color_factor, sizeof(draw->color));
		}
		draw->alphaMode = (material->alpha_mode == cgltf_alpha_mode_mask)    ? NATIVE_HD_ALPHA_MASK
						  : (material->alpha_mode == cgltf_alpha_mode_blend) ? NATIVE_HD_ALPHA_BLEND
																			 : NATIVE_HD_ALPHA_OPAQUE;
		draw->alphaCutoff = material->alpha_cutoff;
		draw->doubleSided = material->double_sided ? 1 : 0;
	}

	*vertexAt += (uint32_t)n;
	*indexAt += draw->indexCount;
	skin->drawCount++;
	return 1;
}

static int NativeHd_Usable(const cgltf_primitive *prim)
{
	const cgltf_accessor *pos = NativeHd_Attribute(prim->attributes, prim->attributes_count, cgltf_attribute_type_position, 0);
	return (prim->type == cgltf_primitive_type_triangles) && (pos != NULL) && (pos->count > 0) &&
		   ((prim->indices != NULL) ? (prim->indices->count % 3 == 0) : (pos->count % 3 == 0));
}

int NativeHdSkin_Load(struct NativeHdSkin *skin, const char *path, float unit, char *error, size_t errorBytes)
{
	cgltf_options options;
	cgltf_data *data = NULL;
	cgltf_result result;
	struct NativeHdBuild b;
	char folder[1024];
	unsigned char *bytes;
	size_t size = 0;
	uint64_t vertices = 0, indices = 0;
	int prims = 0, frames = 1, images = 0;
	struct NativeHdFrame *names = NULL;
	uint32_t vertexAt = 0, indexAt = 0;

	memset(skin, 0, sizeof(*skin));
	if (error != NULL && errorBytes > 0)
	{
		error[0] = '\0';
	}
	if (!(unit > 0.0f) || !isfinite(unit))
	{
		unit = NATIVE_HD_UNIT_DEFAULT;
	}
	NativeHd_Folder(folder, sizeof(folder), path);

	bytes = NativeHd_ReadFile(path, &size);
	if (bytes == NULL)
	{
		NativeHd_Error(error, errorBytes, "can't read it (missing, empty or over %u MB)", NATIVE_HD_FILE_MAX >> 20);
		return 0;
	}
	memset(&options, 0, sizeof(options));
	result = cgltf_parse(&options, bytes, size, &data);
	if (result != cgltf_result_success)
	{
		free(bytes);
		NativeHd_Error(error, errorBytes, "not a glTF file (cgltf error %d)", (int)result);
		return 0;
	}
	// cgltf keeps pointers into the bytes for a .glb's own buffer; they live as long as data does.
	for (cgltf_size i = 0; i < data->buffers_count; i++)
	{
		const char *uri = data->buffers[i].uri;
		if ((uri != NULL) && (strncmp(uri, "data:", 5) != 0) && !NativeHd_BareName(uri))
		{
			NativeHd_Error(error, errorBytes, "buffer %s: only files beside the .glb", uri);
			cgltf_free(data);
			free(bytes);
			return 0;
		}
	}
	result = cgltf_load_buffers(&options, data, path);
	if (result == cgltf_result_success)
	{
		result = cgltf_validate(data);
	}
	if (result != cgltf_result_success)
	{
		NativeHd_Error(error, errorBytes, "its data doesn't hold together (cgltf error %d)", (int)result);
		cgltf_free(data);
		free(bytes);
		return 0;
	}

	// Count, and gather the animation frames the shape keys name: every mesh node in the file.
	names = (struct NativeHdFrame *)calloc(NATIVE_HD_FRAMES_MAX, sizeof(*names));
	if (names == NULL)
	{
		NativeHd_Error(error, errorBytes, "out of memory");
		goto fail;
	}
	for (cgltf_size i = 0; i < data->nodes_count; i++)
	{
		const cgltf_node *node = &data->nodes[i];
		if (!NativeHd_IsMeshNode(node))
		{
			continue;
		}
		for (cgltf_size p = 0; p < node->mesh->primitives_count; p++)
		{
			const cgltf_primitive *prim = &node->mesh->primitives[p];
			const cgltf_accessor *pos;
			if (!NativeHd_Usable(prim))
			{
				continue;
			}
			pos = NativeHd_Attribute(prim->attributes, prim->attributes_count, cgltf_attribute_type_position, 0);
			vertices += pos->count;
			indices += (prim->indices != NULL) ? prim->indices->count : pos->count;
			prims++;
			images += (prim->material != NULL) ? 1 : 0;
		}
		for (cgltf_size t = 0; t < node->mesh->target_names_count; t++)
		{
			struct NativeHdFrame named;
			if (!NativeHd_ParseFrameName(node->mesh->target_names[t], &named) || (NativeHd_FindNamed(names, frames, &named) >= 0))
			{
				continue;
			}
			if (frames >= NATIVE_HD_FRAMES_MAX)
			{
				NativeHd_Error(error, errorBytes, "more than %d animation frames", NATIVE_HD_FRAMES_MAX - 1);
				goto fail;
			}
			names[frames++] = named;
		}
	}
	if (prims == 0)
	{
		NativeHd_Error(error, errorBytes, "no mesh of triangles in it");
		goto fail;
	}
	if ((vertices > NATIVE_HD_VERTICES_MAX) || (indices > NATIVE_HD_INDICES_MAX))
	{
		NativeHd_Error(error, errorBytes, "%u vertices, %u triangles: at most %u and %u", (unsigned)vertices, (unsigned)(indices / 3),
					   NATIVE_HD_VERTICES_MAX, NATIVE_HD_INDICES_MAX / 3);
		goto fail;
	}
	if (vertices * (uint64_t)frames * 3 * sizeof(float) > NATIVE_HD_POSE_BYTES_MAX)
	{
		NativeHd_Error(error, errorBytes, "%u vertices in %d frames is over %u MB of poses: fewer vertices or frames", (unsigned)vertices, frames,
					   NATIVE_HD_POSE_BYTES_MAX >> 20);
		goto fail;
	}

	skin->vertexCount = (uint32_t)vertices;
	skin->indexCount = (uint32_t)indices;
	skin->frameCount = frames;
	skin->frames = (struct NativeHdFrame *)malloc((size_t)frames * sizeof(*skin->frames));
	skin->positions = (float *)malloc((size_t)vertices * (size_t)frames * 3 * sizeof(float));
	skin->normals = (float *)malloc((size_t)vertices * 3 * sizeof(float));
	skin->uvs = (float *)malloc((size_t)vertices * 2 * sizeof(float));
	skin->colors = (float *)malloc((size_t)vertices * 4 * sizeof(float));
	skin->indices = (uint32_t *)malloc((size_t)indices * sizeof(uint32_t));
	skin->draws = (struct NativeHdDraw *)calloc((size_t)prims, sizeof(*skin->draws));
	skin->images = (struct NativeHdImage *)calloc((size_t)(images > 0 ? images : 1), sizeof(*skin->images));
	b.imageOf = (const cgltf_image **)calloc((size_t)(images > 0 ? images : 1), sizeof(*b.imageOf));
	if (!skin->frames || !skin->positions || !skin->normals || !skin->uvs || !skin->colors || !skin->indices || !skin->draws || !skin->images ||
		!b.imageOf)
	{
		free(b.imageOf);
		NativeHd_Error(error, errorBytes, "out of memory");
		goto fail;
	}
	memcpy(skin->frames, names, (size_t)frames * sizeof(*names));
	skin->frames[0].anim[0] = '\0';
	skin->frames[0].frame = 0;

	b.data = data;
	b.unit = unit;
	b.folder = folder;
	b.error = error;
	b.errorBytes = errorBytes;
	b.skin = skin;
	b.imageBytes = 0;
	for (cgltf_size i = 0; i < data->nodes_count; i++)
	{
		const cgltf_node *node = &data->nodes[i];
		if (!NativeHd_IsMeshNode(node))
		{
			continue;
		}
		for (cgltf_size p = 0; p < node->mesh->primitives_count; p++)
		{
			if (NativeHd_Usable(&node->mesh->primitives[p]) && !NativeHd_Primitive(&b, node, &node->mesh->primitives[p], &vertexAt, &indexAt))
			{
				free(b.imageOf);
				goto fail;
			}
		}
	}
	free(b.imageOf);

	for (int a = 0; a < 3; a++)
	{
		skin->boundsMin[a] = INFINITY;
		skin->boundsMax[a] = -INFINITY;
	}
	for (size_t i = 0; i < (size_t)skin->vertexCount * (size_t)skin->frameCount; i++)
	{
		for (int a = 0; a < 3; a++)
		{
			const float v = skin->positions[i * 3 + a];
			if (!isfinite(v))
			{
				NativeHd_Error(error, errorBytes, "a vertex that is not a number");
				goto fail;
			}
			skin->boundsMin[a] = (v < skin->boundsMin[a]) ? v : skin->boundsMin[a];
			skin->boundsMax[a] = (v > skin->boundsMax[a]) ? v : skin->boundsMax[a];
		}
	}

	free(names);
	cgltf_free(data);
	free(bytes);
	return 1;

fail:
	free(names);
	NativeHdSkin_Free(skin);
	cgltf_free(data);
	free(bytes);
	return 0;
}

int NativeHdSkin_FindFrame(const struct NativeHdSkin *skin, const char *anim, int frame)
{
	int earlier = -1, first = -1;
	if ((skin == NULL) || (anim == NULL))
	{
		return 0;
	}
	for (int i = 1; i < skin->frameCount; i++)
	{
		if (strcmp(skin->frames[i].anim, anim) != 0)
		{
			continue;
		}
		if (skin->frames[i].frame == frame)
		{
			return i;
		}
		if ((skin->frames[i].frame < frame) && ((earlier < 0) || (skin->frames[i].frame > skin->frames[earlier].frame)))
		{
			earlier = i;
		}
		if ((first < 0) || (skin->frames[i].frame < skin->frames[first].frame))
		{
			first = i;
		}
	}
	return (earlier >= 0) ? earlier : (first >= 0) ? first : 0;
}

size_t NativeHdSkin_Bytes(const struct NativeHdSkin *skin)
{
	size_t bytes;
	if (skin == NULL)
	{
		return 0;
	}
	bytes = (size_t)skin->vertexCount * ((size_t)skin->frameCount * 3 + 3 + 2 + 4) * sizeof(float) + (size_t)skin->indexCount * 4;
	for (int i = 0; i < skin->imageCount; i++)
	{
		bytes += (size_t)skin->images[i].width * (size_t)skin->images[i].height * 4;
	}
	return bytes;
}
