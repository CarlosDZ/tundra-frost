#include "pics.h"

#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>

static struct pic *find(struct pics *ps, uint32_t serial) {
	for (int i = 0; serial && i < ps->n; i++)
		if (ps->p[i].serial == serial)
			return &ps->p[i];
	return NULL;
}

int pics_take(struct pics *ps, uint32_t serial, int fd) {
	const int need = F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
	int seals = fcntl(fd, F_GET_SEALS);
	struct stat st;
	if (seals < 0 || (seals & need) != need || fstat(fd, &st) < 0 ||
	    st.st_size < (off_t)sizeof(struct img_head) ||
	    (uint64_t)st.st_size > IMG_BYTES_MAX || ps->n == PICS_MAX ||
	    ps->total + (size_t)st.st_size > IMG_BYTES_MAX || find(ps, serial))
		return -1;
	size_t size = (size_t)st.st_size;
	uint8_t *m = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
	if (m == MAP_FAILED)
		return -1;
	struct pic *p = &ps->p[ps->n];
	memset(p, 0, sizeof(*p));
	if (img_check(m, size, &p->h, &p->l) < 0 || p->h.serial != serial) {
		munmap(m, size);
		return -1;
	}
	p->serial = serial, p->map = m, p->size = size, p->plane = -1;
	ps->n++;
	ps->total += size;
	return 0;
}

void pics_drop(struct pics *ps, uint32_t serial) {
	struct pic *p = find(ps, serial);
	if (!p)
		return;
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
		struct pic *p = s->kind == SHAPE_DRAW ? find(ps, s->image) : NULL;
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
	struct pic *p = find(ps, s->image);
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

const uint32_t *pics_argb(struct pic *p, long plane, const uint32_t *colors) {
	const uint8_t *src = p->map + p->l.planes + (size_t)plane * p->l.plane;
	if (p->h.kind == IMG_PIXELS)
		return (const uint32_t *)src;
	size_t n = (size_t)p->h.w * p->h.h;
	if (p->argb && p->plane == plane &&
	    !memcmp(p->colors, colors, sizeof(p->colors)))
		return p->argb;
	if (!p->argb && !(p->argb = malloc(n * 4)))
		return NULL;
	for (size_t i = 0; i < n; i++)
		p->argb[i] = colors[src[i]];
	memcpy(p->colors, colors, sizeof(p->colors));
	p->plane = plane;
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
