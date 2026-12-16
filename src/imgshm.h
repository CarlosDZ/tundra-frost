#ifndef FROST_IMGSHM_H
#define FROST_IMGSHM_H

#include <stddef.h>
#include <stdint.h>

#define IMG_MAGIC 0x31474d49u
#define IMG_SIDE_MAX 16384
#define IMG_INDEX_SIDE_MAX 2048
#define IMG_BYTES_MAX (64u << 20)
#define IMG_FRAMES_MAX 65536
#define IMG_NAME_MAX 32
#define IMG_PALETTE 256
#define IMG_CANVAS_NAMES (IMG_PALETTE * IMG_NAME_MAX)
#define IMG_EDIT_MAGIC 0x31544445u

enum { IMG_PIXELS, IMG_INDEX, IMG_CANVAS };
enum { IMG_FIXED, IMG_TERMINAL, IMG_NAMED };

struct img_head {
	uint32_t magic, serial;
	uint16_t kind, w, h, nanims;
	uint32_t nframes, names_len, npal;
};

struct img_anim {
	char name[IMG_NAME_MAX];
	uint32_t first, n;
	uint8_t loop, pad[7];
};

struct img_color {
	uint8_t kind, alpha, r, g, b, pad;
	uint16_t ref;
};

struct img_layout {
	size_t anims, durations, palettes, names, planes, plane, size;
};

enum { EDIT_ZONE, EDIT_COLORS };

struct img_edit {
	uint32_t magic, serial;
	uint16_t kind, x, y, w, h, pad;
	uint32_t len;
};

struct img_named {
	struct img_color c;
	char name[IMG_NAME_MAX];
};

int img_layout(const struct img_head *h, struct img_layout *l);
int img_check(const uint8_t *p, size_t size, struct img_head *h,
              struct img_layout *l);
size_t img_edit_len(const struct img_edit *e);
int img_canvas(uint16_t w, uint16_t h, uint32_t serial, struct img_head *hd,
               struct img_layout *l);

#endif
