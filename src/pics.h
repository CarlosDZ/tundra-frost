#ifndef FROST_PICS_H
#define FROST_PICS_H

#include <stddef.h>
#include <stdint.h>

#include "imgshm.h"
#include "layers.h"

#define PICS_MAX 64
#define PICS_ANIMS 64

struct pic {
	uint32_t serial;
	const uint8_t *map;
	uint8_t *own;
	size_t size;
	struct img_head h;
	struct img_layout l;
	uint32_t *argb;
	long plane;
	int alpha;
	uint32_t colors[IMG_PALETTE];
};

struct pic_box {
	int x, y, w, h;
	int ix, iy, iw, ih;
};

typedef void (*pic_changed)(void *ctx, uint32_t serial,
                            const struct pic_box *zone);

struct pic_anim {
	uint32_t serial, plane;
	uint16_t layer, anim;
	uint64_t start;
	uint8_t seen, changed;
};

struct pics {
	struct pic p[PICS_MAX];
	int n;
	size_t total;
	struct pic_anim a[PICS_ANIMS];
	int na;
};

int pics_take(struct pics *ps, uint32_t serial, int fd);
void pics_drop(struct pics *ps, uint32_t serial);
void pics_free(struct pics *ps);
long pics_tick(struct pics *ps, const struct shm_layers *ly, int rows,
               uint64_t now, uint8_t *stale);
long pics_frame(struct pics *ps, const struct shm_layers *ly,
                const struct shape *s, struct pic **out);
const struct img_color *pics_palette(const struct pic *p, long plane);
const uint32_t *pics_argb(struct pic *p, long plane, const uint32_t *colors,
                          int alpha);
void pics_fit(int w, int h, int bw, int bh, int whole, int *dw, int *dh);
int pics_edit(struct pics *ps, int fd, pic_changed cb, void *ctx);
int pics_px(int32_t v, int unit);
void pics_box(const struct pic *p, const struct shape *s, int cw, int ch,
              struct pic_box *b);
int pics_rows(const struct pic *p, const struct shape *s, int cw, int ch,
              const struct pic_box *zone, int *top, int *bottom);
struct pic *pics_find(struct pics *ps, uint32_t serial);

#endif
