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
	const uint32_t *px = pics_argb(p, 0, colors);
	CHECK(px && px[0] == 0xff3366cc && px[1] == 0 && px[3] == 0xffff9900 &&
	          px[5] == 0xff3366cc,
	      "a plane is painted with the colors given");
	CHECK(pics_argb(p, 0, colors) == px, "and kept while they stay");
	colors[1] = 0xff112233;
	px = pics_argb(p, 0, colors);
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
	return test_summary();
}
