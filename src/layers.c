#include "layers.h"

#include <string.h>

struct tok {
	const char *p;
	size_t n;
};

enum { OPT_ANIM = 1, OPT_SCALE = 2, OPT_AT = 4, OPT_ALPHA = 8 };

struct build {
	struct layer l;
	struct shape s[SHAPE_MAX];
	int ns, pool;
	unsigned seen;
	char text[LAYER_POOL];
};

static int ly_next(const char **p, const char *end, struct tok *t) {
	while (*p < end && **p == ' ')
		(*p)++;
	if (*p >= end)
		return 0;
	t->p = *p;
	while (*p < end && **p != ' ')
		(*p)++;
	t->n = (size_t)(*p - t->p);
	return 1;
}

static int ly_is(const struct tok *t, const char *w) {
	size_t n = strlen(w);
	return t->n == n && !memcmp(t->p, w, n);
}

static int ly_number_to(const struct tok *t, long span, int32_t *out) {
	size_t i = 0;
	int neg = 0, digits = 0;
	long whole = 0, frac = 0, scale = 1;
	if (i < t->n && t->p[i] == '-')
		neg = 1, i++;
	for (; i < t->n && t->p[i] >= '0' && t->p[i] <= '9'; i++, digits++)
		if ((whole = whole * 10 + (t->p[i] - '0')) > span / LAYER_UNIT)
			return -1;
	if (i < t->n && t->p[i] == '.')
		for (i++; i < t->n && t->p[i] >= '0' && t->p[i] <= '9'; i++, digits++)
			if (scale < 100000)
				frac = frac * 10 + (t->p[i] - '0'), scale *= 10;
	if (i != t->n || !digits)
		return -1;
	long v = whole * LAYER_UNIT + (frac * LAYER_UNIT + scale / 2) / scale;
	if (v > span)
		return -1;
	*out = (int32_t)(neg ? -v : v);
	return 0;
}

static int ly_number(const struct tok *t, int32_t *out) {
	return ly_number_to(t, LAYER_SPAN, out);
}

static int ly_integer(const struct tok *t, long lo, long hi, long *out) {
	long v = 0;
	if (!t->n)
		return -1;
	for (size_t i = 0; i < t->n; i++) {
		if (t->p[i] < '0' || t->p[i] > '9')
			return -1;
		if ((v = v * 10 + (t->p[i] - '0')) > hi)
			return -1;
	}
	if (v < lo)
		return -1;
	*out = v;
	return 0;
}

static int ly_hex(int c) {
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static int ly_keep(struct build *b, const char *p, size_t n, uint16_t *off,
                   uint16_t *len) {
	if (b->pool + (int)n > LAYER_POOL)
		return -1;
	memcpy(b->text + b->pool, p, n);
	*off = (uint16_t)b->pool, *len = (uint16_t)n;
	b->pool += (int)n;
	return 0;
}

static int ly_color(struct build *b, const struct tok *t, uint16_t *off,
                    uint16_t *len) {
	if (t->n && t->p[0] == '#') {
		if (t->n != 7 && t->n != 9)
			return -1;
		for (size_t i = 1; i < t->n; i++)
			if (ly_hex(t->p[i]) < 0)
				return -1;
	} else {
		if (!t->n || t->n > 32)
			return -1;
		for (size_t i = 0; i < t->n; i++) {
			char c = t->p[i];
			if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			      c == '_' || c == '.' || c == '-'))
				return -1;
		}
	}
	return ly_keep(b, t->p, t->n, off, len);
}

static int ly_text(struct build *b, const struct tok *t, uint16_t *off,
                   uint16_t *len) {
	char buf[LAYER_TEXT_MAX];
	size_t n = 0;
	for (size_t i = 0; i < t->n; i++) {
		int c = (unsigned char)t->p[i];
		if (c == '%') {
			int h1 = i + 2 < t->n ? ly_hex(t->p[i + 1]) : -1;
			int h2 = i + 2 < t->n ? ly_hex(t->p[i + 2]) : -1;
			if (h1 < 0 || h2 < 0)
				return -1;
			c = h1 << 4 | h2;
			i += 2;
		}
		if (c < 0x20 || c == 0x7f || n == sizeof(buf))
			return -1;
		buf[n++] = (char)c;
	}
	return n ? ly_keep(b, buf, n, off, len) : -1;
}

static int ly_name(struct build *b, const struct tok *t, uint16_t *off,
                   uint16_t *len) {
	if (!t->n || t->n >= SHAPE_NAME_MAX)
		return -1;
	for (size_t i = 0; i < t->n; i++)
		if ((unsigned char)t->p[i] <= ' ' || t->p[i] == 0x7f)
			return -1;
	return ly_keep(b, t->p, t->n, off, len);
}

static int ly_choice(const struct tok *t, const char *a, const char *b,
                     const char *c, uint8_t *out) {
	if (ly_is(t, a))
		*out = ALIGN_START;
	else if (ly_is(t, b))
		*out = ALIGN_CENTER;
	else if (ly_is(t, c))
		*out = ALIGN_END;
	else
		return -1;
	return 0;
}

static int ly_once(struct build *b, unsigned opt) {
	if (b->seen & opt)
		return -1;
	b->seen |= opt;
	return 0;
}

static int ly_draw_option(struct build *b, struct shape *s, const struct tok *t,
                          const struct tok *a, const char **p,
                          const char *end) {
	long v;
	if (ly_is(t, "anim"))
		return ly_once(b, OPT_ANIM) < 0 ? -1
		                                : ly_name(b, a, &s->text, &s->text_len);
	if (ly_is(t, "scale")) {
		int32_t sc;
		if (ly_once(b, OPT_SCALE) < 0 || ly_number(a, &sc) < 0 || sc < 1 ||
		    sc > SHAPE_SCALE_MAX || (sc > LAYER_UNIT && sc % LAYER_UNIT))
			return -1;
		s->scale = (uint16_t)sc;
		return 0;
	}
	if (ly_is(t, "alpha")) {
		if (ly_once(b, OPT_ALPHA) < 0 || ly_integer(a, 0, 255, &v) < 0)
			return -1;
		s->fade = (uint8_t)(255 - v);
		return 0;
	}
	if (ly_is(t, "at")) {
		struct tok y;
		return ly_once(b, OPT_AT) < 0 ||
		               ly_number_to(a, LAYER_AT_SPAN, &s->at_x) < 0 ||
		               !ly_next(p, end, &y) ||
		               ly_number_to(&y, LAYER_AT_SPAN, &s->at_y) < 0
		           ? -1
		           : 0;
	}
	return -1;
}

static int ly_option(struct build *b, struct shape *s, const struct tok *t,
                     const char **p, const char *end) {
	struct tok a;
	long px;
	int rect = s->kind == SHAPE_RECT;
	if (!ly_next(p, end, &a))
		return -1;
	if (s->kind == SHAPE_DRAW)
		return ly_draw_option(b, s, t, &a, p, end);
	if (rect && ly_is(t, "radius"))
		return ly_number(&a, &s->radius) < 0 || s->radius < 0 ? -1 : 0;
	if (rect && ly_is(t, "edge")) {
		if (!ly_is(&a, "pixel") && !ly_is(&a, "smooth"))
			return -1;
		s->pixel = ly_is(&a, "pixel");
		return 0;
	}
	if (rect && ly_is(t, "fill"))
		return ly_color(b, &a, &s->fill, &s->fill_len);
	if (rect && ly_is(t, "line")) {
		struct tok w;
		if (ly_color(b, &a, &s->line, &s->line_len) < 0 ||
		    !ly_next(p, end, &w) || ly_integer(&w, 1, 16, &px) < 0)
			return -1;
		s->line_px = (uint16_t)px;
		return 0;
	}
	if (!rect && ly_is(t, "size"))
		return ly_number(&a, &s->size) < 0 || s->size < LAYER_UNIT / 4 ||
		               s->size > 4 * LAYER_UNIT
		           ? -1
		           : 0;
	if (!rect && ly_is(t, "color"))
		return ly_color(b, &a, &s->fill, &s->fill_len);
	if (!rect && ly_is(t, "align"))
		return ly_choice(&a, "left", "center", "right", &s->align);
	if (!rect && ly_is(t, "valign"))
		return ly_choice(&a, "top", "middle", "bottom", &s->valign);
	return -1;
}

static int32_t ly_floor_div(int32_t a, int32_t b) {
	return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static void ly_extent(struct layer *l, const struct shape *s) {
	int32_t top, bottom;
	if (s->kind != SHAPE_TEXT) {
		top = ly_floor_div(s->y, LAYER_UNIT);
		bottom = ly_floor_div(s->y + s->h - 1, LAYER_UNIT);
	} else {
		top = ly_floor_div(s->y - s->size, LAYER_UNIT);
		bottom = ly_floor_div(s->y + s->size, LAYER_UNIT);
	}
	if (bottom < top)
		bottom = top;
	if (!l->n || top < l->top)
		l->top = top;
	if (!l->n || bottom > l->bottom)
		l->bottom = bottom;
}

static int ly_shape(struct build *b, const char *p, const char *end) {
	struct tok t;
	int32_t v[4];
	if (!ly_next(&p, end, &t))
		return 0;
	if (b->ns == SHAPE_MAX)
		return -1;
	struct shape *s = &b->s[b->ns];
	memset(s, 0, sizeof(*s));
	s->above = b->l.above;
	if (ly_is(&t, "rect"))
		s->kind = SHAPE_RECT;
	else if (ly_is(&t, "text"))
		s->kind = SHAPE_TEXT, s->size = LAYER_UNIT;
	else if (ly_is(&t, "draw"))
		s->kind = SHAPE_DRAW;
	else
		return -1;
	if (s->kind == SHAPE_DRAW) {
		long id;
		if (!ly_next(&p, end, &t) || ly_integer(&t, 1, 65535, &id) < 0)
			return -1;
		s->image = (uint32_t)id;
	}
	int nums = s->kind == SHAPE_TEXT ? 2 : 4;
	for (int i = 0; i < nums; i++)
		if (!ly_next(&p, end, &t) || ly_number(&t, &v[i]) < 0)
			return -1;
	s->x = v[0], s->y = v[1];
	if (s->kind != SHAPE_TEXT) {
		if (v[2] < 0 || v[3] < 0 ||
		    (s->kind == SHAPE_DRAW && (v[2] == 0 || v[3] == 0)))
			return -1;
		s->w = v[2], s->h = v[3];
	} else if (!ly_next(&p, end, &t) ||
	           ly_text(b, &t, &s->text, &s->text_len) < 0) {
		return -1;
	}
	b->seen = 0;
	while (ly_next(&p, end, &t))
		if (ly_option(b, s, &t, &p, end) < 0)
			return -1;
	if ((b->seen & OPT_AT) && !(b->seen & OPT_SCALE))
		return -1;
	if (s->kind == SHAPE_TEXT && !s->fill_len &&
	    ly_keep(b, "text", 4, &s->fill, &s->fill_len) < 0)
		return -1;
	ly_extent(&b->l, s);
	b->l.n++;
	b->ns++;
	return 0;
}

static int ly_find(const struct layers *ly, uint16_t id) {
	for (int i = 0; i < ly->n; i++)
		if (ly->l[i].id == id)
			return i;
	return -1;
}

static void ly_drop(struct layers *ly, int i, layer_gone cb, void *ctx) {
	struct layer l = ly->l[i];
	if (cb)
		cb(ctx, &l);
	int pool_off = ly->pool, pool_len = 0;
	for (int k = l.first; k < l.first + l.n; k++) {
		const struct shape *s = &ly->s[k];
		uint16_t offs[3] = {s->fill, s->line, s->text};
		uint16_t lens[3] = {s->fill_len, s->line_len, s->text_len};
		for (int j = 0; j < 3; j++)
			if (lens[j]) {
				pool_off = offs[j] < pool_off ? offs[j] : pool_off;
				pool_len += lens[j];
			}
	}
	if (pool_len) {
		memmove(ly->text + pool_off, ly->text + pool_off + pool_len,
		        (size_t)(ly->pool - pool_off - pool_len));
		ly->pool -= pool_len;
	}
	memmove(ly->s + l.first, ly->s + l.first + l.n,
	        (size_t)(ly->nshape - l.first - l.n) * sizeof(*ly->s));
	ly->nshape -= l.n;
	for (int k = l.first; k < ly->nshape; k++) {
		struct shape *s = &ly->s[k];
		if (s->fill_len && s->fill > pool_off)
			s->fill = (uint16_t)(s->fill - pool_len);
		if (s->line_len && s->line > pool_off)
			s->line = (uint16_t)(s->line - pool_len);
		if (s->text_len && s->text > pool_off)
			s->text = (uint16_t)(s->text - pool_len);
	}
	memmove(ly->l + i, ly->l + i + 1, (size_t)(ly->n - i - 1) * sizeof(*ly->l));
	ly->n--;
	for (int k = i; k < ly->n; k++)
		ly->l[k].first = (uint16_t)(ly->l[k].first - l.n);
}

void layers_reset(struct layers *ly) { ly->n = ly->nshape = ly->pool = 0; }

static int ly_parse_layer(struct build *b, const char *p, const char *end,
                          const char *rest, const char *all) {
	struct tok t;
	long id;
	if (!ly_next(&p, end, &t) || ly_integer(&t, 1, 65535, &id) < 0 ||
	    !ly_next(&p, end, &t))
		return -1;
	b->l.id = (uint16_t)id;
	if (ly_is(&t, "above"))
		b->l.above = 1;
	else if (!ly_is(&t, "below"))
		return -1;
	if (ly_next(&p, end, &t))
		return -1;
	while (rest) {
		const char *semi = memchr(rest, ';', (size_t)(all - rest));
		const char *stop = semi ? semi : all;
		if (ly_shape(b, rest, stop) < 0)
			return -1;
		rest = semi ? semi + 1 : NULL;
	}
	return 0;
}

int layers_apc(struct layers *ly, const char *s, size_t n, uint16_t row,
               uint16_t col, layer_gone cb, void *ctx) {
	static struct build b;
	const char *end = s + n, *semi = memchr(s, ';', n);
	const char *head_end = semi ? semi : end, *p = s;
	struct tok t;
	long id;
	if (!ly_next(&p, head_end, &t) || !ly_is(&t, "frost"))
		return 0;
	if (!ly_next(&p, head_end, &t))
		return 1;
	if (ly_is(&t, "clear")) {
		while (ly->n)
			ly_drop(ly, ly->n - 1, cb, ctx);
		return 1;
	}
	if (ly_is(&t, "delete")) {
		int i;
		if (ly_next(&p, head_end, &t) && ly_integer(&t, 1, 65535, &id) == 0 &&
		    (i = ly_find(ly, (uint16_t)id)) >= 0)
			ly_drop(ly, i, cb, ctx);
		return 1;
	}
	if (!ly_is(&t, "layer"))
		return 1;
	memset(&b.l, 0, sizeof(b.l));
	b.ns = b.pool = 0;
	if (ly_parse_layer(&b, p, head_end, semi ? semi + 1 : NULL, end) < 0)
		return 1;
	int old = ly_find(ly, b.l.id);
	if (old >= 0)
		ly_drop(ly, old, cb, ctx);
	if (ly->n == LAYER_MAX || ly->nshape + b.ns > SHAPE_MAX ||
	    ly->pool + b.pool > LAYER_POOL)
		return 1;
	struct layer *l = &ly->l[ly->n++];
	*l = b.l;
	l->row = row, l->col = col;
	l->first = (uint16_t)ly->nshape;
	l->n = (uint16_t)b.ns;
	for (int i = 0; i < b.ns; i++) {
		struct shape *d = &ly->s[ly->nshape++];
		*d = b.s[i];
		if (d->fill_len)
			d->fill = (uint16_t)(d->fill + ly->pool);
		if (d->line_len)
			d->line = (uint16_t)(d->line + ly->pool);
		if (d->text_len)
			d->text = (uint16_t)(d->text + ly->pool);
	}
	memcpy(ly->text + ly->pool, b.text, (size_t)b.pool);
	ly->pool += b.pool;
	if (cb)
		cb(ctx, l);
	return 1;
}

void layers_erase(struct layers *ly, uint16_t row, int x0, int x1,
                  layer_gone cb, void *ctx) {
	for (int i = ly->n - 1; i >= 0; i--)
		if (ly->l[i].row == row && ly->l[i].col >= x0 && ly->l[i].col < x1)
			ly_drop(ly, i, cb, ctx);
}

void layers_place(const struct layers *ly, const uint16_t *map, int rows,
                  int shift, struct shm_layers *out) {
	int n = 0;
	for (int i = 0; i < ly->n; i++) {
		const struct layer *l = &ly->l[i];
		int y = 0;
		while (y < rows && map[y] != l->row)
			y++;
		if (y == rows)
			continue;
		for (int k = l->first; k < l->first + l->n; k++) {
			struct shape *d = &out->s[n++];
			*d = ly->s[k];
			d->x += l->col * LAYER_UNIT;
			d->y += (y + shift) * LAYER_UNIT;
			d->layer = l->id;
		}
	}
	out->n = (uint16_t)n;
	out->pool = (uint16_t)ly->pool;
	memcpy(out->text, ly->text, (size_t)ly->pool);
}

static void ly_pool_span(const struct layers *ly, const struct layer *l,
                         int *off, int *len) {
	*off = ly->pool, *len = 0;
	for (int k = l->first; k < l->first + l->n; k++) {
		const struct shape *s = &ly->s[k];
		uint16_t offs[3] = {s->fill, s->line, s->text};
		uint16_t lens[3] = {s->fill_len, s->line_len, s->text_len};
		for (int j = 0; j < 3; j++)
			if (lens[j]) {
				*off = offs[j] < *off ? offs[j] : *off;
				*len += lens[j];
			}
	}
}

void layers_keep(struct layers *from, uint16_t row, struct layers *to,
                 uint32_t line) {
	for (int i = 0; i < from->n;) {
		const struct layer *l = &from->l[i];
		if (l->row != row) {
			i++;
			continue;
		}
		int off, len;
		ly_pool_span(from, l, &off, &len);
		while (to->n && (to->n == LAYER_MAX || to->nshape + l->n > SHAPE_MAX ||
		                 to->pool + len > LAYER_POOL))
			ly_drop(to, 0, NULL, NULL);
		if (to->nshape + l->n <= SHAPE_MAX && to->pool + len <= LAYER_POOL) {
			struct layer *d = &to->l[to->n++];
			*d = *l;
			d->line = line;
			d->first = (uint16_t)to->nshape;
			for (int k = l->first; k < l->first + l->n; k++) {
				struct shape *s = &to->s[to->nshape++];
				*s = from->s[k];
				if (s->fill_len)
					s->fill = (uint16_t)(s->fill - off + to->pool);
				if (s->line_len)
					s->line = (uint16_t)(s->line - off + to->pool);
				if (s->text_len)
					s->text = (uint16_t)(s->text - off + to->pool);
			}
			memcpy(to->text + to->pool, from->text + off, (size_t)len);
			to->pool += len;
		}
		ly_drop(from, i, NULL, NULL);
	}
}

void layers_place_old(const struct layers *old, uint32_t top, int shown,
                      struct shm_layers *out) {
	int n = out->n, base = out->pool;
	if (base + old->pool > SHM_POOL)
		return;
	for (int i = 0; i < old->n; i++) {
		const struct layer *l = &old->l[i];
		if (l->line < top || l->line - top >= (uint32_t)shown)
			continue;
		for (int k = l->first; k < l->first + l->n && n < SHM_SHAPES; k++) {
			struct shape *d = &out->s[n++];
			*d = old->s[k];
			d->layer = l->id;
			d->x += l->col * LAYER_UNIT;
			d->y += (int32_t)(l->line - top) * LAYER_UNIT;
			if (d->fill_len)
				d->fill = (uint16_t)(d->fill + base);
			if (d->line_len)
				d->line = (uint16_t)(d->line + base);
			if (d->text_len)
				d->text = (uint16_t)(d->text + base);
		}
	}
	out->n = (uint16_t)n;
	memcpy(out->text + base, old->text, (size_t)old->pool);
	out->pool = (uint16_t)(base + old->pool);
}
