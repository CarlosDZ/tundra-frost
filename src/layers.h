#ifndef FROST_LAYERS_H
#define FROST_LAYERS_H

#include <stddef.h>
#include <stdint.h>

#define LAYER_MAX 64
#define SHAPE_MAX 1024
#define LAYER_POOL 16384
#define LAYER_UNIT 64
#define LAYER_SPAN (1024 * LAYER_UNIT)
#define LAYER_AT_SPAN (2048L * 255 * LAYER_UNIT)
#define LAYER_TEXT_MAX 256
#define SHAPE_NAME_MAX 32
#define SHAPE_SCALE_MAX (255 * LAYER_UNIT)

enum { SHAPE_RECT, SHAPE_TEXT, SHAPE_DRAW };
enum { ALIGN_START, ALIGN_CENTER, ALIGN_END };

struct shape {
	int32_t x, y, w, h, radius, size;
	uint16_t fill, fill_len, line, line_len, text, text_len;
	uint8_t kind, above, align, valign;
	uint16_t line_px, layer;
	uint32_t image;
	int32_t at_x, at_y;
	uint16_t scale;
	uint8_t fade, pixel;
};

struct layer {
	uint16_t id, row, col, first, n;
	uint8_t above;
	int32_t top, bottom;
	uint32_t line;
};

struct layers {
	int n, nshape, pool;
	struct layer l[LAYER_MAX];
	struct shape s[SHAPE_MAX];
	char text[LAYER_POOL];
};

#define SHM_SHAPES (2 * SHAPE_MAX)
#define SHM_POOL (2 * LAYER_POOL)

struct shm_layers {
	uint16_t n, pool;
	struct shape s[SHM_SHAPES];
	char text[SHM_POOL];
};

typedef void (*layer_gone)(void *ctx, const struct layer *l);

void layers_reset(struct layers *ly);
int layers_apc(struct layers *ly, const char *s, size_t n, uint16_t row,
               uint16_t col, layer_gone cb, void *ctx);
void layers_erase(struct layers *ly, uint16_t row, int x0, int x1,
                  layer_gone cb, void *ctx);
void layers_place(const struct layers *ly, const uint16_t *map, int rows,
                  int shift, struct shm_layers *out);
void layers_keep(struct layers *from, uint16_t row, struct layers *to,
                 uint32_t line);
void layers_place_old(const struct layers *old, uint32_t top, int shown,
                      struct shm_layers *out);

#endif
