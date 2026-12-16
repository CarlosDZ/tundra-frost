#include "pics.h"

#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>

struct pic *pics_find(struct pics *ps, uint32_t serial) {
	for (int i = 0; serial && i < ps->n; i++)
		if (ps->p[i].serial == serial)
			return &ps->p[i];
	return NULL;
}

static uint8_t *sealed_map(int fd, size_t min, size_t *size) {
	const int need = F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
	int seals = fcntl(fd, F_GET_SEALS);
	struct stat st;
	if (seals < 0 || (seals & need) != need || fstat(fd, &st) < 0 ||
	    st.st_size < (off_t)min || (uint64_t)st.st_size > IMG_BYTES_MAX)
		return NULL;
	*size = (size_t)st.st_size;
	uint8_t *m = mmap(NULL, *size, PROT_READ, MAP_SHARED, fd, 0);
	return m == MAP_FAILED ? NULL : m;
}

int pics_take(struct pics *ps, uint32_t serial, int fd) {
	size_t size;
	if (ps->n == PICS_MAX || pics_find(ps, serial))
		return -1;
	uint8_t *m = sealed_map(fd, sizeof(struct img_head), &size);
	if (!m)
		return -1;
	struct pic *p = &ps->p[ps->n];
	memset(p, 0, sizeof(*p));
	if (ps->total + size > IMG_BYTES_MAX ||
	    img_check(m, size, &p->h, &p->l) < 0 || p->h.serial != serial) {
		munmap(m, size);
		return -1;
	}
	if (p->h.kind == IMG_CANVAS) {
		p->own = malloc(size);
		if (p->own)
			memcpy(p->own, m, size);
		munmap(m, size);
		if (!p->own)
			return -1;
		m = p->own;
	}
	p->serial = serial, p->map = m, p->size = size, p->plane = -1;
	ps->n++;
	ps->total += size;
	return 0;
}

void pics_drop(struct pics *ps, uint32_t serial) {
	struct pic *p = pics_find(ps, serial);
	if (!p)
		return;
	if (p->own)
		free(p->own);
	else
		munmap((void *)p->map, p->size);
	free(p->argb);
	ps->total -= p->size;
	int i = (int)(p - ps->p);
	memmove(p, p + 1, (size_t)(ps->n - i - 1) * sizeof(*p));
	ps->n--;
}

void pics_free(struct pics *ps) {
	while (ps->n)
		pics_drop(ps, ps->p[ps->n - 1].serial);
	ps->na = 0;
}

static struct img_anim anim_at(const struct pic *p, int a) {
	struct img_anim an;
	memcpy(&an, p->map + p->l.anims + (size_t)a * sizeof(an), sizeof(an));
	return an;
}

static uint32_t duration(const struct pic *p, uint32_t plane) {
	uint32_t ms;
	memcpy(&ms, p->map + p->l.durations + (size_t)plane * 4, 4);
	return ms;
}

static int anim_of(const struct pic *p, const struct shm_layers *ly,
                   const struct shape *s) {
	if (!s->text_len || (size_t)s->text + s->text_len > ly->pool ||
	    s->text_len >= IMG_NAME_MAX)
		return -1;
	for (int a = 0; a < p->h.nanims; a++) {
		struct img_anim an = anim_at(p, a);
		if (strlen(an.name) == s->text_len &&
		    !memcmp(an.name, ly->text + s->text, s->text_len))
			return a;
	}
	return -1;
}

static uint32_t plane_at(const struct pic *p, int a, uint64_t t,
                         uint64_t *left) {
	struct img_anim an = anim_at(p, a);
	uint64_t total = 0;
	*left = UINT64_MAX;
	for (uint32_t k = 0; k < an.n; k++)
		total += duration(p, an.first + k);
	if (an.n == 1 || !total || (!an.loop && t >= total))
		return an.first + (an.n == 1 || !total ? 0 : an.n - 1);
	if (an.loop)
		t %= total;
	for (uint32_t k = 0; k < an.n; k++) {
		uint32_t d = duration(p, an.first + k);
		if (t < d) {
			*left = d - t;
			return an.first + k;
		}
		t -= d;
	}
	return an.first + an.n - 1;
}

static struct pic_anim *entry(struct pics *ps, uint32_t serial, uint16_t layer,
                              int a) {
	for (int i = 0; i < ps->na; i++)
		if (ps->a[i].serial == serial && ps->a[i].layer == layer &&
		    ps->a[i].anim == a)
			return &ps->a[i];
	return NULL;
}

static int32_t floor_div(int32_t a, int32_t b) {
	return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static int layers_ok(const struct shm_layers *ly) {
	return ly && ly->n <= SHM_SHAPES && ly->pool <= SHM_POOL;
}

long pics_tick(struct pics *ps, const struct shm_layers *ly, int rows,
               uint64_t now, uint8_t *stale) {
	uint64_t next = UINT64_MAX;
	for (int i = 0; i < ps->na; i++)
		ps->a[i].seen = 0;
	for (int i = 0; layers_ok(ly) && i < ly->n; i++) {
		const struct shape *s = &ly->s[i];
		struct pic *p = s->kind == SHAPE_DRAW ? pics_find(ps, s->image) : NULL;
		int a = p ? anim_of(p, ly, s) : -1;
		if (a < 0)
			continue;
		struct pic_anim *e = entry(ps, p->serial, s->layer, a);
		if (!e && ps->na < PICS_ANIMS) {
			e = &ps->a[ps->na++];
			*e = (struct pic_anim){p->serial, UINT32_MAX, s->layer, (uint16_t)a,
			                       now,       0,          0};
		}
		if (!e)
			continue;
		uint64_t left = UINT64_MAX;
		if (!e->seen) {
			uint32_t pl = plane_at(p, a, now - e->start, &left);
			e->changed = pl != e->plane;
			e->plane = pl;
			e->seen = 1;
			if (left < next)
				next = left;
		}
		if (!e->changed)
			continue;
		int32_t y0 = floor_div(s->y, LAYER_UNIT);
		int32_t y1 = floor_div(s->y + s->h - 1, LAYER_UNIT);
		for (int32_t y = y0 < 0 ? 0 : y0; y <= y1 && y < rows; y++)
			stale[y] = 1;
	}
	int k = 0;
	for (int i = 0; i < ps->na; i++)
		if (ps->a[i].seen)
			ps->a[k++] = ps->a[i];
	ps->na = k;
	return next == UINT64_MAX ? -1 : next > INT_MAX ? INT_MAX : (long)next;
}

long pics_frame(struct pics *ps, const struct shm_layers *ly,
                const struct shape *s, struct pic **out) {
	struct pic *p = pics_find(ps, s->image);
	if (!p)
		return -1;
	*out = p;
	int a = anim_of(p, ly, s);
	struct pic_anim *e = a >= 0 ? entry(ps, p->serial, s->layer, a) : NULL;
	return e && e->plane != UINT32_MAX ? (long)e->plane : 0;
}

const struct img_color *pics_palette(const struct pic *p, long plane) {
	return (const struct img_color *)(p->map + p->l.palettes +
	                                  (size_t)plane * IMG_PALETTE *
	                                      sizeof(struct img_color));
}

static uint32_t fade(uint32_t argb, int alpha) {
	if (alpha >= 255)
		return argb;
	uint32_t out = 0, a = (uint32_t)alpha;
	for (int k = 0; k < 32; k += 8)
		out |= ((argb >> k & 0xFF) * a + 127) / 255 << k;
	return out;
}

const uint32_t *pics_argb(struct pic *p, long plane, const uint32_t *colors,
                          int alpha) {
	const uint8_t *src = p->map + p->l.planes + (size_t)plane * p->l.plane;
	int pixels = p->h.kind == IMG_PIXELS;
	uint32_t faded[IMG_PALETTE];
	if (pixels && alpha >= 255)
		return (const uint32_t *)src;
	if (!pixels) {
		for (int e = 0; e < IMG_PALETTE; e++)
			faded[e] = fade(colors[e], alpha);
		colors = faded;
	}
	size_t n = (size_t)p->h.w * p->h.h;
	if (p->argb && p->plane == plane && p->alpha == alpha &&
	    (pixels || !memcmp(p->colors, colors, sizeof(p->colors))))
		return p->argb;
	if (!p->argb && !(p->argb = malloc(n * 4)))
		return NULL;
	if (pixels) {
		const uint32_t *in = (const uint32_t *)src;
		for (size_t i = 0; i < n; i++)
			p->argb[i] = fade(in[i], alpha);
	} else {
		for (size_t i = 0; i < n; i++)
			p->argb[i] = colors[src[i]];
		memcpy(p->colors, colors, sizeof(p->colors));
	}
	p->plane = plane;
	p->alpha = alpha;
	return p->argb;
}

void pics_fit(int w, int h, int bw, int bh, int whole, int *dw, int *dh) {
	int s = bw / w < bh / h ? bw / w : bh / h;
	if (whole && s >= 1) {
		*dw = w * s, *dh = h * s;
		return;
	}
	if ((int64_t)bw * h <= (int64_t)bh * w) {
		*dw = bw;
		*dh = (int)(((int64_t)h * bw + w / 2) / w);
	} else {
		*dh = bh;
		*dw = (int)(((int64_t)w * bh + h / 2) / h);
	}
	*dw = *dw < 1 ? 1 : *dw;
	*dh = *dh < 1 ? 1 : *dh;
}

int pics_px(int32_t v, int unit) {
	int64_t px = (int64_t)v * unit;
	return (int)(px >= 0 ? (px + LAYER_UNIT / 2) / LAYER_UNIT
	                     : -((-px + LAYER_UNIT / 2) / LAYER_UNIT));
}

void pics_box(const struct pic *p, const struct shape *s, int cw, int ch,
              struct pic_box *b) {
	b->x = pics_px(s->x, cw), b->y = pics_px(s->y, ch);
	b->w = pics_px(s->x + s->w, cw) - b->x;
	b->h = pics_px(s->y + s->h, ch) - b->y;
	b->ix = b->x, b->iy = b->y, b->iw = b->ih = 0;
	if (b->w < 1 || b->h < 1 || !p->h.w || !p->h.h)
		return;
	if (!s->scale) {
		pics_fit(p->h.w, p->h.h, b->w, b->h, p->h.kind != IMG_PIXELS, &b->iw,
		         &b->ih);
		b->ix += (b->w - b->iw) / 2, b->iy += (b->h - b->ih) / 2;
		return;
	}
	b->ix += pics_px(s->at_x, cw), b->iy += pics_px(s->at_y, ch);
	b->iw = (int)(((int64_t)p->h.w * s->scale + LAYER_UNIT / 2) / LAYER_UNIT);
	b->ih = (int)(((int64_t)p->h.h * s->scale + LAYER_UNIT / 2) / LAYER_UNIT);
	b->iw = b->iw < 1 ? 1 : b->iw;
	b->ih = b->ih < 1 ? 1 : b->ih;
}

static int zone_span(int at, int len, int from, int n, int size, int lo, int hi,
                     int pad, int *a, int *b) {
	int64_t s0 = at + (int64_t)from * len / size - pad;
	int64_t s1 = at + ((int64_t)(from + n) * len + size - 1) / size + pad;
	*a = (int)(s0 > lo ? s0 : lo);
	*b = (int)(s1 < hi ? s1 : hi);
	return *b > *a ? 0 : -1;
}

int pics_rows(const struct pic *p, const struct shape *s, int cw, int ch,
              const struct pic_box *zone, int *top, int *bottom) {
	struct pic_box b;
	int x0, x1, y0, y1, pad = p->h.kind == IMG_PIXELS;
	pics_box(p, s, cw, ch, &b);
	if (b.iw < 1 || b.ih < 1 ||
	    zone_span(b.ix, b.iw, zone->x, zone->w, p->h.w, b.x, b.x + b.w, pad,
	              &x0, &x1) < 0 ||
	    zone_span(b.iy, b.ih, zone->y, zone->h, p->h.h, b.y, b.y + b.h, pad,
	              &y0, &y1) < 0)
		return -1;
	*top = floor_div(y0, ch);
	*bottom = floor_div(y1 - 1, ch);
	return 0;
}

static int edit_colors(struct pic *p, const struct img_edit *e,
                       const uint8_t *d) {
	if (e->h != 1 || !e->w || e->x + e->w > IMG_PALETTE)
		return -1;
	for (int k = 0; k < e->w; k++) {
		struct img_named nm;
		size_t at = (size_t)e->x + (size_t)k;
		memcpy(&nm, d + (size_t)k * sizeof(nm), sizeof(nm));
		if (nm.c.kind > IMG_NAMED ||
		    (nm.c.kind == IMG_TERMINAL && nm.c.ref > 255) ||
		    (nm.c.kind == IMG_NAMED && nm.c.ref != at * IMG_NAME_MAX))
			return -1;
		nm.name[IMG_NAME_MAX - 1] = 0;
		memcpy(p->own + p->l.palettes + at * sizeof(nm.c), &nm.c, sizeof(nm.c));
		memcpy(p->own + p->l.names + at * IMG_NAME_MAX, nm.name, IMG_NAME_MAX);
	}
	return 0;
}

static int edit_zone(struct pic *p, const struct img_edit *e,
                     const uint8_t *d) {
	size_t W = p->h.w;
	if (!e->w || !e->h || e->x + e->w > p->h.w || e->y + e->h > p->h.h)
		return -1;
	for (size_t r = 0; r < e->h; r++) {
		size_t at = (e->y + r) * W + e->x;
		const uint8_t *row = d + r * e->w;
		memcpy(p->own + p->l.planes + at, row, e->w);
		for (size_t c = 0; p->argb && p->plane == 0 && c < e->w; c++)
			p->argb[at + c] = p->colors[row[c]];
	}
	return 0;
}

int pics_edit(struct pics *ps, int fd, pic_changed cb, void *ctx) {
	size_t size, at = 0;
	int n = 0;
	uint8_t *m = sealed_map(fd, sizeof(struct img_edit), &size);
	if (!m)
		return -1;
	while (n >= 0 && size - at >= sizeof(struct img_edit)) {
		struct img_edit e;
		memcpy(&e, m + at, sizeof(e));
		size_t len = img_edit_len(&e);
		if (e.magic != IMG_EDIT_MAGIC || e.len != len ||
		    len > size - at - sizeof(e)) {
			n = -1;
			break;
		}
		const uint8_t *d = m + at + sizeof(e);
		struct pic *p = pics_find(ps, e.serial);
		at += sizeof(e) + len;
		if (!p || p->h.kind != IMG_CANVAS)
			continue;
		int whole = e.kind == EDIT_COLORS;
		if ((whole                 ? edit_colors(p, &e, d)
		     : e.kind == EDIT_ZONE ? edit_zone(p, &e, d)
		                           : -1) < 0) {
			n = -1;
			break;
		}
		struct pic_box z = {whole ? 0 : e.x,
		                    whole ? 0 : e.y,
		                    whole ? p->h.w : e.w,
		                    whole ? p->h.h : e.h,
		                    0,
		                    0,
		                    0,
		                    0};
		if (cb)
			cb(ctx, p->serial, &z);
		n++;
	}
	munmap(m, size);
	return n < 0 || at != size ? -1 : n;
}
