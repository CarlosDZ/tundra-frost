#include "imgshm.c"
#include "pics.c"
#include "test.h"
#include "toa-sample.h"
#include "unpack.c"

#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

static struct pics ps;
static uint8_t *blob;
static size_t blob_len;

static int sealed(const uint8_t *b, size_t n, int seal) {
	int fd = memfd_create("t", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (fd < 0 || write(fd, b, n) != (ssize_t)n)
		return -1;
	if (seal)
		fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE);
	return fd;
}

static int take(uint32_t serial, int seal) {
	int fd = sealed(blob, blob_len, seal);
	int r = pics_take(&ps, serial, fd);
	close(fd);
	return r;
}

static void test_take(void) {
	size_t len;
	void *toa = toa_make(&len);
	blob = toa ? unpack(toa, len, 5, &blob_len) : NULL;
	free(toa);
	CHECK(blob && take(5, 0) < 0 && ps.n == 0,
	      "a memory that can still change is refused");
	CHECK(take(6, 1) < 0 && ps.n == 0,
	      "one whose serial is not the one announced too");
	CHECK(take(5, 1) == 0 && ps.n == 1 && ps.total == blob_len,
	      "a sealed one is kept, and counted");
	CHECK(take(5, 1) < 0 && ps.n == 1, "the same serial twice is refused");
}

static struct shm_layers ly;

static void place(const char *anim) {
	memset(&ly, 0, sizeof(ly));
	ly.n = 1;
	ly.s[0] = (struct shape){.kind = SHAPE_DRAW,
	                         .y = 64,
	                         .w = 256,
	                         .h = 128,
	                         .layer = 3,
	                         .image = 5};
	if (anim) {
		ly.s[0].text_len = (uint16_t)strlen(anim);
		memcpy(ly.text, anim, strlen(anim));
		ly.pool = ly.s[0].text_len;
	}
}

static int marked(const uint8_t *stale, int rows, int from, int to) {
	for (int y = 0; y < rows; y++)
		if (stale[y] != (y >= from && y <= to))
			return 0;
	return 1;
}

static void test_anim(void) {
	uint8_t stale[6] = {0};
	struct pic *p;
	place("blink");
	long next = pics_tick(&ps, &ly, 6, 1000, stale);
	CHECK(next == 100 && marked(stale, 6, 1, 2) &&
	          pics_frame(&ps, &ly, &ly.s[0], &p) == 1,
	      "an animation starts on its first frame, and its rows are painted");
	memset(stale, 0, sizeof(stale));
	next = pics_tick(&ps, &ly, 6, 1060, stale);
	CHECK(next == 40 && marked(stale, 6, -1, -1),
	      "until its frame changes nothing is painted");
	next = pics_tick(&ps, &ly, 6, 1100, stale);
	CHECK(next == 50 && marked(stale, 6, 1, 2) &&
	          pics_frame(&ps, &ly, &ly.s[0], &p) == 2,
	      "then the next frame");
	memset(stale, 0, sizeof(stale));
	next = pics_tick(&ps, &ly, 6, 1160, stale);
	CHECK(next == 90 && marked(stale, 6, 1, 2) &&
	          pics_frame(&ps, &ly, &ly.s[0], &p) == 1,
	      "and a loop starts again");
	place(NULL);
	memset(stale, 0, sizeof(stale));
	CHECK(pics_tick(&ps, &ly, 6, 1200, stale) == -1 && ps.na == 0 &&
	          pics_frame(&ps, &ly, &ly.s[0], &p) == 0 &&
	          marked(stale, 6, -1, -1),
	      "with no animation it shows its base and wakes nothing");
	place("run");
	CHECK(pics_tick(&ps, &ly, 6, 1200, stale) == -1 &&
	          pics_frame(&ps, &ly, &ly.s[0], &p) == 0,
	      "an animation it does not have is its base too");
	ly.s[0].image = 99;
	CHECK(pics_frame(&ps, &ly, &ly.s[0], &p) == -1,
	      "an image the window does not have is not drawn");
}

static void test_colors(void) {
	struct pic *p = &ps.p[0];
	uint32_t colors[IMG_PALETTE] = {0, 0xff3366cc, 0xffff9900};
	const uint32_t *px = pics_argb(p, 0, colors, 255);
	CHECK(px && px[0] == 0xff3366cc && px[1] == 0 && px[3] == 0xffff9900 &&
	          px[5] == 0xff3366cc,
	      "a plane is painted with the colors given");
	CHECK(pics_argb(p, 0, colors, 255) == px, "and kept while they stay");
	colors[1] = 0xff112233;
	px = pics_argb(p, 0, colors, 255);
	CHECK(px[0] == 0xff112233, "a new theme paints it again");
	const struct img_color *pal = pics_palette(p, 2);
	CHECK(pal[1].r == 0xff && pal[2].kind == IMG_NAMED,
	      "each frame brings its palette");
}

static void test_fit(void) {
	int w, h;
	pics_fit(4, 2, 36, 40, 1, &w, &h);
	CHECK(w == 36 && h == 18, "a drawing at the largest whole scale");
	pics_fit(4, 2, 3, 3, 1, &w, &h);
	CHECK(w == 3 && h == 2, "smaller than its box only if it does not fit");
	pics_fit(100, 50, 30, 30, 0, &w, &h);
	CHECK(w == 30 && h == 15, "an image fills its box without deforming");
	pics_fit(50, 100, 30, 30, 0, &w, &h);
	CHECK(w == 15 && h == 30, "on either side");
}

static uint8_t ebuf[4096];
static size_t elen;

static void rec(uint32_t serial, int kind, int x, int y, int w, int h,
                const void *data) {
	struct img_edit e = {IMG_EDIT_MAGIC, serial,      (uint16_t)kind,
	                     (uint16_t)x,    (uint16_t)y, (uint16_t)w,
	                     (uint16_t)h,    0,           0};
	e.len = (uint32_t)img_edit_len(&e);
	memcpy(ebuf + elen, &e, sizeof(e));
	memset(ebuf + elen + sizeof(e), 0, e.len);
	size_t n = kind == EDIT_ZONE ? (size_t)(w * h)
	                             : (size_t)w * sizeof(struct img_named);
	memcpy(ebuf + elen + sizeof(e), data, n);
	elen += sizeof(e) + e.len;
}

static struct pic_box zones[8];
static int nzones;

static void changed(void *ctx, uint32_t serial, const struct pic_box *z) {
	(void)ctx, (void)serial;
	zones[nzones++ % 8] = *z;
}

static int send_edits(size_t len, int seal) {
	int fd = sealed(ebuf, len, seal);
	nzones = 0;
	int r = pics_edit(&ps, fd, changed, NULL);
	close(fd);
	return r;
}

static int same_argb(struct pic *p, const uint32_t *colors) {
	const uint8_t *src = p->map + p->l.planes;
	for (size_t i = 0; i < (size_t)p->h.w * p->h.h; i++)
		if (p->argb[i] != colors[src[i]])
			return 0;
	return 1;
}

static void test_canvas(void) {
	struct img_head h;
	struct img_layout l;
	pics_free(&ps);
	img_canvas(16, 8, 20, &h, &l);
	blob = calloc(1, l.size);
	blob_len = l.size;
	memcpy(blob, &h, sizeof(h));
	CHECK(take(20, 1) == 0 && ps.p[0].own && ps.p[0].map == ps.p[0].own &&
	          ps.total == l.size,
	      "the window keeps its own copy of a canvas");
	struct pic *p = &ps.p[0];
	uint32_t colors[IMG_PALETTE] = {0, 0xff0000ff, 0xff00ff00, 0xffff0000};
	pics_argb(p, 0, colors, 255);
	static const uint8_t z[6] = {1, 2, 3, 3, 2, 1};
	struct img_named nm = {{IMG_FIXED, 255, 1, 2, 3, 0, 0}, ""};
	elen = 0;
	rec(20, EDIT_ZONE, 4, 2, 3, 2, z);
	rec(20, EDIT_COLORS, 5, 0, 1, 1, &nm);
	const uint8_t *pl = p->map + p->l.planes;
	const struct img_color *pal = pics_palette(p, 0);
	CHECK(send_edits(elen, 1) == 2 && pl[2 * 16 + 4] == 1 &&
	          pl[3 * 16 + 6] == 1 && pl[2 * 16 + 7] == 0 && pal[5].r == 1 &&
	          pal[5].b == 3,
	      "changes write the zone and the palette of the canvas");
	CHECK(nzones == 2 && zones[0].x == 4 && zones[0].y == 2 &&
	          zones[0].w == 3 && zones[0].h == 2 && zones[1].w == 16 &&
	          zones[1].h == 8,
	      "and tell the zone each one changed, all of it for a color");
	CHECK(same_argb(p, colors),
	      "the painted canvas changes in the zone alone, as if painted anew");
	nm.c = (struct img_color){IMG_NAMED, 255, 0, 0, 0, 0, 6 * IMG_NAME_MAX};
	memcpy(nm.name, "accent", 7);
	elen = 0;
	rec(20, EDIT_COLORS, 6, 0, 1, 1, &nm);
	CHECK(send_edits(elen, 1) == 1 &&
	          !strcmp((const char *)p->map + p->l.names + pal[6].ref, "accent"),
	      "a color by name keeps its name");
	elen = 0;
	rec(99, EDIT_ZONE, 0, 0, 1, 1, z);
	CHECK(send_edits(elen, 1) == 0 && nzones == 0,
	      "a change for a canvas the window no longer has is skipped");
	struct img_named two[2] = {nm, nm};
	int refused = 0;
	for (int k = 0; k < 7; k++) {
		elen = 0;
		if (k == 0)
			rec(20, EDIT_ZONE, 14, 0, 3, 1, z);
		else if (k == 1)
			rec(20, EDIT_ZONE, 0, 7, 1, 2, z);
		else if (k == 2)
			rec(20, EDIT_COLORS, 255, 0, 2, 1, two);
		else if (k == 3)
			rec(20, EDIT_COLORS, 7, 0, 1, 1, &nm);
		else
			rec(20, EDIT_ZONE, 0, 0, 1, 1, z);
		if (k == 4)
			ebuf[0] ^= 1;
		refused += send_edits(k == 5 ? elen - 4 : elen, k != 6) < 0;
	}
	CHECK(refused == 7 && pl[0] == 0,
	      "a zone off the canvas, colors past the palette, a name in the "
	      "wrong place, a wrong magic, a short record or a memory that can "
	      "still change are refused");
	const uint32_t *half = pics_argb(p, 0, colors, 128);
	CHECK(half && half[2 * 16 + 4] == 0x80000080,
	      "a canvas fades by its opacity");
	free(blob);
	blob = NULL;
}

static void test_pixels(void) {
	struct img_head h = {IMG_MAGIC, 30, IMG_PIXELS, 2, 1, 0, 1, 0, 0};
	struct img_layout l;
	img_layout(&h, &l);
	blob = calloc(1, l.size);
	blob_len = l.size;
	memcpy(blob, &h, sizeof(h));
	uint32_t two[2] = {0xff204080, 0x80402010};
	memcpy(blob + l.planes, two, sizeof(two));
	CHECK(take(30, 1) == 0, "an image is taken");
	struct pic *p = pics_find(&ps, 30);
	const uint32_t *px = pics_argb(p, 0, NULL, 255);
	CHECK(px == (const uint32_t *)(p->map + p->l.planes),
	      "opaque it is drawn from its memory");
	px = pics_argb(p, 0, NULL, 128);
	CHECK(px && px[0] == 0x80102040 && px[1] == 0x40201008 &&
	          ((const uint32_t *)(p->map + p->l.planes))[0] == two[0],
	      "faded it is drawn from a copy");
	free(blob);
	blob = NULL;
}

static void test_place_box(void) {
	struct pic p = {.h = {.kind = IMG_CANVAS, .w = 16, .h = 16}};
	struct shape s = {.kind = SHAPE_DRAW,
	                  .y = 64,
	                  .w = 256,
	                  .h = 128,
	                  .scale = 4 * LAYER_UNIT};
	struct pic_box b, z = {0, 2, 1, 1, 0, 0, 0, 0};
	int top, bottom;
	pics_box(&p, &s, 8, 16, &b);
	CHECK(b.x == 0 && b.y == 16 && b.w == 32 && b.h == 32 && b.ix == 0 &&
	          b.iy == 16 && b.iw == 64 && b.ih == 64,
	      "a scale sets the size of the drawing, from the corner of its "
	      "cells");
	CHECK(pics_rows(&p, &s, 8, 16, &z, &top, &bottom) == 0 && top == 1 &&
	          bottom == 1,
	      "a zone paints only the rows it shows on");
	z.y = 4;
	CHECK(pics_rows(&p, &s, 8, 16, &z, &top, &bottom) == 0 && top == 2 &&
	          bottom == 2,
	      "the next row down");
	z.y = 8;
	CHECK(pics_rows(&p, &s, 8, 16, &z, &top, &bottom) < 0,
	      "below its cells it paints nothing");
	z.y = 0, z.x = 8;
	CHECK(pics_rows(&p, &s, 8, 16, &z, &top, &bottom) < 0, "nor right of them");
	s.at_x = -2 * LAYER_UNIT, s.at_y = -LAYER_UNIT / 2;
	pics_box(&p, &s, 8, 16, &b);
	CHECK(b.ix == -16 && b.iy == 8, "a place moves it, also before its cells");
	z.x = 4, z.y = 0;
	CHECK(pics_rows(&p, &s, 8, 16, &z, &top, &bottom) < 0,
	      "and its zones with it: what lands above its cells paints nothing");
	z.y = 2;
	CHECK(pics_rows(&p, &s, 8, 16, &z, &top, &bottom) == 0 && top == 1 &&
	          bottom == 1,
	      "what lands inside paints its row");
	s.scale = LAYER_UNIT / 2, s.at_x = s.at_y = 0;
	pics_box(&p, &s, 8, 16, &b);
	CHECK(b.iw == 8 && b.ih == 8, "a scale under one shrinks it");
	s.scale = 0;
	pics_box(&p, &s, 8, 16, &b);
	CHECK(b.iw == 32 && b.ih == 32 && b.ix == 0 && b.iy == 16,
	      "without a scale it fits its cells as before");
}

int main(void) {
	test_take();
	if (!blob)
		return test_summary();
	test_anim();
	test_colors();
	test_fit();
	pics_drop(&ps, 5);
	CHECK(ps.n == 0 && ps.total == 0, "drop lets the image go");
	free(blob);
	test_canvas();
	test_pixels();
	test_place_box();
	pics_free(&ps);
	CHECK(ps.n == 0 && ps.total == 0, "free lets a canvas go");
	return test_summary();
}
