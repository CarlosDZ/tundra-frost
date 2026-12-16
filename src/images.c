#include "images.h"

#include <stdlib.h>
#include <string.h>

#include "imgshm.h"

static int b64_value(int c) {
	if (c >= 'A' && c <= 'Z')
		return c - 'A';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 26;
	if (c >= '0' && c <= '9')
		return c - '0' + 52;
	if (c == '+')
		return 62;
	if (c == '/')
		return 63;
	return -1;
}

static long b64_decode(const char *in, size_t n, uint8_t *out) {
	size_t o = 0;
	if (n % 4)
		return -1;
	for (size_t i = 0; i < n; i += 4) {
		int pad = (in[i + 3] == '=') + (in[i + 2] == '=' && in[i + 3] == '=');
		if (pad && i + 4 != n)
			return -1;
		uint32_t v = 0;
		for (int k = 0; k < 4 - pad; k++) {
			int d = b64_value((unsigned char)in[i + k]);
			if (d < 0)
				return -1;
			v |= (uint32_t)d << (18 - 6 * k);
		}
		out[o++] = (uint8_t)(v >> 16);
		if (pad < 2)
			out[o++] = (uint8_t)(v >> 8);
		if (pad < 1)
			out[o++] = (uint8_t)v;
	}
	return (long)o;
}

static int up_find(const struct images *s, uint16_t id) {
	for (int i = 0; i < s->nup; i++)
		if (s->up[i].id == id)
			return i;
	return -1;
}

static void up_drop(struct images *s, int i) {
	s->pending -= s->up[i].len;
	free(s->up[i].buf);
	memmove(s->up + i, s->up + i + 1,
	        (size_t)(s->nup - i - 1) * sizeof(*s->up));
	s->nup--;
}

static int im_find(const struct images *s, uint16_t id) {
	for (int i = 0; i < s->n; i++)
		if (s->im[i].id == id)
			return i;
	return -1;
}

static void im_drop(struct images *s, int i) {
	struct image im = s->im[i];
	s->total -= im.bytes;
	memmove(s->im + i, s->im + i + 1, (size_t)(s->n - i - 1) * sizeof(*s->im));
	s->n--;
	if (s->ops.gone)
		s->ops.gone(s->ops.ctx, im.serial, im.fd);
	free(im.canvas);
}

static int victim(const struct images *s) {
	int best = -1, best_ref = REF_SHOWN;
	for (int i = 0; i < s->n; i++) {
		int ref = s->ops.refs ? s->ops.refs(s->ops.ctx, s->im[i].id) : REF_NONE;
		if (ref < best_ref ||
		    (ref == best_ref && best >= 0 && s->im[i].age < s->im[best].age))
			best = i, best_ref = ref;
	}
	return best;
}

static uint32_t next_serial(struct images *s) {
	if (++s->serial == 0)
		s->serial = 1;
	return s->serial;
}

static int im_room(struct images *s, uint16_t id, size_t bytes) {
	int old = im_find(s, id), kept = 0;
	size_t held = 0;
	for (int i = 0; i < s->n; i++)
		if (i != old && s->ops.refs &&
		    s->ops.refs(s->ops.ctx, s->im[i].id) == REF_SHOWN)
			held += s->im[i].bytes, kept++;
	return kept < IMAGES_MAX && bytes <= IMAGES_BYTES - held;
}

static void im_add(struct images *s, struct image im) {
	int old = im_find(s, im.id);
	if (old >= 0)
		im_drop(s, old);
	while (s->n == IMAGES_MAX || s->total + im.bytes > IMAGES_BYTES)
		im_drop(s, victim(s));
	im.age = ++s->age;
	s->im[s->n++] = im;
	s->total += im.bytes;
}

static void finish(struct images *s, int u) {
	struct upload up = s->up[u];
	s->up[u].buf = NULL;
	up_drop(s, u);
	uint32_t serial = next_serial(s);
	size_t bytes = 0;
	int fd = s->ops.make
	             ? s->ops.make(s->ops.ctx, up.buf, up.len, serial, &bytes)
	             : -1;
	free(up.buf);
	if (fd < 0)
		return;
	if (!im_room(s, up.id, bytes)) {
		if (s->ops.gone)
			s->ops.gone(s->ops.ctx, serial, fd);
		return;
	}
	im_add(s, (struct image){up.id, serial, 0, bytes, fd, NULL});
	if (s->ops.sent)
		s->ops.sent(s->ops.ctx, serial, fd);
}

static void canvas_new(struct images *s, uint16_t id, long w, long h) {
	struct img_head hd;
	struct img_layout l;
	uint8_t *blob;
	int u = up_find(s, id);

	if (u >= 0)
		up_drop(s, u);
	if (img_canvas((uint16_t)w, (uint16_t)h, 0, &hd, &l) < 0 ||
	    !im_room(s, id, l.size) || !(blob = calloc(1, l.size)))
		return;
	hd.serial = next_serial(s);
	memcpy(blob, &hd, sizeof(hd));
	im_add(s, (struct image){id, hd.serial, 0, l.size, -1, blob});
	if (s->ops.canvas)
		s->ops.canvas(s->ops.ctx, hd.serial, blob, l.size);
}

int images_flush(struct images *s) {
	if (!s->nedit)
		return 0;
	if (s->ops.edits)
		s->ops.edits(s->ops.ctx, s->edit, s->nedit);
	s->nedit = 0;
	return 1;
}

static uint8_t *edit_add(struct images *s, struct img_edit *e) {
	size_t len = img_edit_len(e), whole = sizeof(*e) + len;
	if (whole > EDITS_BYTES)
		return NULL;
	if (s->nedit + whole > EDITS_BYTES)
		images_flush(s);
	if (s->nedit + whole > s->capedit) {
		size_t cap = s->capedit ? s->capedit : 4096;
		while (cap < s->nedit + whole)
			cap *= 2;
		uint8_t *b = realloc(s->edit, cap);
		if (!b)
			return NULL;
		s->edit = b, s->capedit = cap;
	}
	e->magic = IMG_EDIT_MAGIC;
	e->len = (uint32_t)len;
	memcpy(s->edit + s->nedit, e, sizeof(*e));
	uint8_t *payload = s->edit + s->nedit + sizeof(*e);
	memset(payload, 0, len);
	s->nedit += whole;
	return payload;
}

static int up_chunk(struct images *s, uint16_t id, const char *b64, size_t n,
                    int last) {
	int u = up_find(s, id);
	if (u < 0) {
		if (s->nup == UPLOADS_MAX)
			up_drop(s, 0);
		u = s->nup++;
		s->up[u] = (struct upload){id, NULL, 0, 0};
	}
	struct upload *up = &s->up[u];
	size_t more = n / 4 * 3;
	if (s->pending + more > UPLOADS_BYTES) {
		up_drop(s, u);
		return -1;
	}
	if (up->len + more > up->cap) {
		size_t cap = up->cap ? up->cap : 4096;
		while (cap < up->len + more)
			cap *= 2;
		uint8_t *b = realloc(up->buf, cap);
		if (!b) {
			up_drop(s, u);
			return -1;
		}
		up->buf = b, up->cap = cap;
	}
	long got = b64_decode(b64, n, up->buf + up->len);
	if (got < 0) {
		up_drop(s, u);
		return -1;
	}
	up->len += (size_t)got;
	s->pending += (size_t)got;
	if (last)
		finish(s, u);
	return 0;
}

static const char *word(const char **p, const char *end, size_t *n) {
	while (*p < end && **p == ' ')
		(*p)++;
	const char *w = *p;
	while (*p < end && **p != ' ')
		(*p)++;
	*n = (size_t)(*p - w);
	return w;
}

static int is(const char *w, size_t n, const char *want) {
	return n == strlen(want) && !memcmp(w, want, n);
}

static int number(const char **p, const char *end, long lo, long hi,
                  long *out) {
	size_t n;
	const char *w = word(p, end, &n);
	long v = 0;
	if (!n)
		return -1;
	for (size_t i = 0; i < n; i++)
		if (w[i] < '0' || w[i] > '9' || (v = v * 10 + (w[i] - '0')) > hi)
			return -1;
	if (v < lo)
		return -1;
	*out = v;
	return 0;
}

static int hex_digit(int c) {
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static int name_char(int c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	       (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
}

static int color_token(const char *w, size_t n, struct img_named *out) {
	const char *hash = memchr(w, '#', n);
	size_t name = hash ? (size_t)(hash - w) : n, hex = n - name - 1;
	uint32_t v = 0;
	long ref = 0;
	memset(out, 0, sizeof(*out));
	if (!hash || (hex != 6 && hex != 8) || name >= IMG_NAME_MAX)
		return -1;
	for (size_t i = 0; i < hex; i++) {
		int d = hex_digit((unsigned char)hash[1 + i]);
		if (d < 0)
			return -1;
		v = v << 4 | (uint32_t)d;
	}
	if (hex == 6)
		v = v << 8 | 0xff;
	out->c = (struct img_color){IMG_FIXED,
	                            (uint8_t)v,
	                            (uint8_t)(v >> 24),
	                            (uint8_t)(v >> 16),
	                            (uint8_t)(v >> 8),
	                            0,
	                            0};
	if (!name)
		return 0;
	for (size_t i = 0; i < name; i++)
		if (!name_char((unsigned char)w[i]))
			return -1;
	int terminal = name > 5 && name <= 8 && !memcmp(w, "color", 5);
	for (size_t i = 5; terminal && i < name; i++)
		if (w[i] < '0' || w[i] > '9')
			terminal = 0;
		else
			ref = ref * 10 + (w[i] - '0');
	if (terminal) {
		if (ref > 255)
			return -1;
		out->c.kind = IMG_TERMINAL;
		out->c.ref = (uint16_t)ref;
		return 0;
	}
	out->c.kind = IMG_NAMED;
	memcpy(out->name, w, name);
	return 0;
}

static void canvas_colors(struct images *s, struct image *im, const char *p,
                          const char *end) {
	static struct img_named got[IMG_PALETTE];
	struct img_layout l;
	struct img_head hd;
	long first;
	int n = 0;
	size_t len;
	const char *w;

	if (number(&p, end, 0, IMG_PALETTE - 1, &first) < 0)
		return;
	while ((w = word(&p, end, &len)), len)
		if (first + n == IMG_PALETTE || color_token(w, len, &got[n++]) < 0)
			return;
	struct img_edit e = {
	    0, im->serial, EDIT_COLORS, (uint16_t)first, 0, (uint16_t)n, 1, 0, 0};
	uint8_t *out = n ? edit_add(s, &e) : NULL;
	if (!out)
		return;
	memcpy(&hd, im->canvas, sizeof(hd));
	img_layout(&hd, &l);
	for (int k = 0; k < n; k++) {
		size_t at = (size_t)(first + k);
		if (got[k].c.kind == IMG_NAMED)
			got[k].c.ref = (uint16_t)(at * IMG_NAME_MAX);
		memcpy(im->canvas + l.palettes + at * sizeof(struct img_color),
		       &got[k].c, sizeof(got[k].c));
		memcpy(im->canvas + l.names + at * IMG_NAME_MAX, got[k].name,
		       IMG_NAME_MAX);
	}
	memcpy(out, got, (size_t)n * sizeof(*got));
}

static void canvas_zone(struct images *s, struct image *im, const char *p,
                        const char *end) {
	struct img_layout l;
	struct img_head hd;
	long x, y, w, h;
	size_t n, rest;

	memcpy(&hd, im->canvas, sizeof(hd));
	if (number(&p, end, 0, hd.w - 1, &x) < 0 ||
	    number(&p, end, 0, hd.h - 1, &y) < 0 ||
	    number(&p, end, 1, hd.w - x, &w) < 0 ||
	    number(&p, end, 1, hd.h - y, &h) < 0)
		return;
	const char *b64 = word(&p, end, &n);
	word(&p, end, &rest);
	if (rest || n % 4 || !n ||
	    n / 4 * 3 - (b64[n - 1] == '=') - (b64[n - 2] == '=') !=
	        (size_t)(w * h))
		return;
	struct img_edit e = {0,           im->serial,  EDIT_ZONE,
	                     (uint16_t)x, (uint16_t)y, (uint16_t)w,
	                     (uint16_t)h, 0,           0};
	uint8_t *out = edit_add(s, &e);
	if (!out)
		return;
	if (b64_decode(b64, n, out) != w * h) {
		s->nedit = (size_t)(out - s->edit) - sizeof(e);
		return;
	}
	img_layout(&hd, &l);
	for (long r = 0; r < h; r++)
		memcpy(im->canvas + l.planes + (size_t)(y + r) * hd.w + (size_t)x,
		       out + (size_t)(r * w), (size_t)w);
}

int images_apc(struct images *s, const char *str, size_t len) {
	const char *p = str, *end = str + len;
	size_t n;
	const char *w = word(&p, end, &n);
	if (!is(w, n, "frost"))
		return 0;
	w = word(&p, end, &n);
	if (!is(w, n, "image"))
		return 0;
	long id, cw, ch;
	if (number(&p, end, 1, 65535, &id) < 0)
		return 1;
	w = word(&p, end, &n);
	if (is(w, n, "drop")) {
		int u = up_find(s, (uint16_t)id), i = im_find(s, (uint16_t)id);
		if (u >= 0)
			up_drop(s, u);
		if (i >= 0)
			im_drop(s, i);
		return 1;
	}
	if (is(w, n, "canvas")) {
		size_t rest;
		if (number(&p, end, 1, IMG_INDEX_SIDE_MAX, &cw) == 0 &&
		    number(&p, end, 1, IMG_INDEX_SIDE_MAX, &ch) == 0 &&
		    (word(&p, end, &rest), !rest))
			canvas_new(s, (uint16_t)id, cw, ch);
		return 1;
	}
	if (is(w, n, "colors") || is(w, n, "zone")) {
		int i = im_find(s, (uint16_t)id);
		if (i >= 0 && s->im[i].canvas) {
			if (*w == 'c')
				canvas_colors(s, &s->im[i], p, end);
			else
				canvas_zone(s, &s->im[i], p, end);
		}
		return 1;
	}
	int last = is(w, n, "data");
	if (!last && !is(w, n, "part"))
		return 1;
	const char *b64 = word(&p, end, &n);
	size_t rest;
	word(&p, end, &rest);
	if (rest)
		return 1;
	up_chunk(s, (uint16_t)id, b64, n, last);
	return 1;
}

uint32_t images_serial(const struct images *s, uint16_t id) {
	int i = im_find(s, id);
	return i >= 0 ? s->im[i].serial : 0;
}

void images_resend(struct images *s) {
	s->nedit = 0;
	for (int i = 0; i < s->n; i++) {
		const struct image *im = &s->im[i];
		if (im->canvas && s->ops.canvas)
			s->ops.canvas(s->ops.ctx, im->serial, im->canvas, im->bytes);
		else if (!im->canvas && s->ops.sent)
			s->ops.sent(s->ops.ctx, im->serial, im->fd);
	}
}

void images_free(struct images *s) {
	while (s->nup)
		up_drop(s, s->nup - 1);
	while (s->n)
		im_drop(s, s->n - 1);
	free(s->edit);
	s->edit = NULL;
	s->nedit = s->capedit = 0;
}
