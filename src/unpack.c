#include "unpack.h"

#include <stdlib.h>
#include <string.h>
#include <tundra/draw.h>
#include <tundra/toa.h>

#include "imgshm.h"

static uint8_t *pixels(const uint8_t *data, size_t len, uint32_t serial,
                       size_t *size) {
	const char *err;
	struct tdraw_image *im = tdraw_image_decode(data, len, &err);
	struct img_head h = {IMG_MAGIC, serial, IMG_PIXELS, 0, 0, 0, 1, 0, 0};
	struct img_layout l;
	uint8_t *out = NULL;
	int w, ht;

	if (!im)
		return NULL;
	tdraw_image_size(im, &w, &ht);
	h.w = (uint16_t)(w > IMG_SIDE_MAX ? 0 : w);
	h.h = (uint16_t)(ht > IMG_SIDE_MAX ? 0 : ht);
	if (img_layout(&h, &l) == 0 && (out = calloc(1, l.size))) {
		memcpy(out, &h, sizeof(h));
		memcpy(out + l.planes, tdraw_image_pixels(im), l.plane);
		*size = l.size;
	}
	tdraw_image_free(im);
	return out;
}

static void put_palette(uint8_t *at, const struct ttoa *t,
                        const struct ttoa_color *pal) {
	struct img_color *c = (struct img_color *)at;

	for (int e = 0; e < 1 << t->bpp; e++)
		c[e] = (struct img_color){pal[e].kind, pal[e].alpha, pal[e].r,
		                          pal[e].g,    pal[e].b,     0,
		                          pal[e].ref};
}

static uint8_t *drawing(const uint8_t *data, size_t len, uint32_t serial,
                        size_t *size) {
	struct ttoa t;
	struct img_head h = {IMG_MAGIC, serial, IMG_INDEX, 0, 0, 0, 1, 0, 0};
	struct img_layout l;
	uint32_t frames = 1;

	if (ttoa_open(data, len, &t) < 0)
		return NULL;
	for (int a = 0; a < t.nanims; a++)
		frames += t.anims[a].nframes;
	h.w = (uint16_t)t.width, h.h = (uint16_t)t.height;
	h.nanims = (uint16_t)t.nanims;
	h.nframes = frames;
	h.names_len = (uint32_t)t.names_len;
	h.npal = 1u << t.bpp;
	size_t cells = (size_t)t.cols * (size_t)t.rows;
	uint16_t *map = malloc(cells * sizeof(*map));
	uint8_t *out = NULL;
	if (!map || img_layout(&h, &l) < 0 || !(out = calloc(1, l.size))) {
		free(map);
		return NULL;
	}
	memcpy(out, &h, sizeof(h));
	memcpy(out + l.names, t.names, t.names_len);
	ttoa_paint(&t, t.map, out + l.planes);
	put_palette(out + l.palettes, &t, t.palette);
	uint32_t f = 1;
	for (int a = 0; a < t.nanims; a++) {
		const struct ttoa_anim *an = &t.anims[a];
		struct img_anim ia = {{0}, f, an->nframes, an->flags & TTOA_LOOP, {0}};
		struct ttoa_color pal[256];

		strncpy(ia.name, t.names + an->name, IMG_NAME_MAX - 1);
		memcpy(out + l.anims + (size_t)a * sizeof(ia), &ia, sizeof(ia));
		memcpy(map, t.map, cells * sizeof(*map));
		memcpy(pal, t.palette, sizeof(*pal) << t.bpp);
		for (int k = 0; k < an->nframes; k++, f++) {
			uint32_t ms = t.frames[an->first + k].duration;

			ttoa_step(&t, an->first + k, map, pal);
			ttoa_paint(&t, map, out + l.planes + (size_t)f * l.plane);
			put_palette(out + l.palettes +
			                (size_t)f * IMG_PALETTE * sizeof(struct img_color),
			            &t, pal);
			memcpy(out + l.durations + (size_t)f * 4, &ms, 4);
		}
	}
	free(map);
	*size = l.size;
	return out;
}

uint8_t *unpack(const uint8_t *data, size_t len, uint32_t serial,
                size_t *size) {
	if (len >= 3 && !memcmp(data, "TOA", 3))
		return drawing(data, len, serial, size);
	return pixels(data, len, serial, size);
}
