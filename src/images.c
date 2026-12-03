#include "images.h"

#include <stdlib.h>
#include <string.h>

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

static void finish(struct images *s, int u) {
	struct upload up = s->up[u];
	s->up[u].buf = NULL;
	up_drop(s, u);
	if (++s->serial == 0)
		s->serial = 1;
	uint32_t serial = s->serial;
	size_t bytes = 0;
	int fd = s->ops.make
	             ? s->ops.make(s->ops.ctx, up.buf, up.len, serial, &bytes)
	             : -1;
	free(up.buf);
	if (fd < 0)
		return;
	int old = im_find(s, up.id), kept = 0;
	size_t held = 0;
	for (int i = 0; i < s->n; i++)
		if (i != old && s->ops.refs &&
		    s->ops.refs(s->ops.ctx, s->im[i].id) == REF_SHOWN)
			held += s->im[i].bytes, kept++;
	if (kept == IMAGES_MAX || bytes > IMAGES_BYTES - held) {
		if (s->ops.gone)
			s->ops.gone(s->ops.ctx, serial, fd);
		return;
	}
	if (old >= 0)
		im_drop(s, old);
	while (s->n == IMAGES_MAX || s->total + bytes > IMAGES_BYTES)
		im_drop(s, victim(s));
	s->im[s->n++] = (struct image){up.id, serial, ++s->age, bytes, fd};
	s->total += bytes;
	if (s->ops.sent)
		s->ops.sent(s->ops.ctx, serial, fd);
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

int images_apc(struct images *s, const char *str, size_t len) {
	const char *p = str, *end = str + len;
	size_t n;
	const char *w = word(&p, end, &n);
	if (!is(w, n, "frost"))
		return 0;
	w = word(&p, end, &n);
	if (!is(w, n, "image"))
		return 0;
	w = word(&p, end, &n);
	long id = 0;
	for (size_t i = 0; i < n && id <= 65535; i++)
		id = w[i] >= '0' && w[i] <= '9' ? id * 10 + (w[i] - '0') : 65536;
	if (!n || id < 1 || id > 65535)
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
	for (int i = 0; i < s->n && s->ops.sent; i++)
		s->ops.sent(s->ops.ctx, s->im[i].serial, s->im[i].fd);
}

void images_free(struct images *s) {
	while (s->nup)
		up_drop(s, s->nup - 1);
	while (s->n)
		im_drop(s, s->n - 1);
}
