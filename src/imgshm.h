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

enum { IMG_PIXELS, IMG_INDEX };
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

int img_layout(const struct img_head *h, struct img_layout *l);
int img_check(const uint8_t *p, size_t size, struct img_head *h,
              struct img_layout *l);

#endif
