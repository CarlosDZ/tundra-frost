#include "images.c"
#include "imgshm.c"
#include "png-encode.h"
#include "test.h"
#include "toa-sample.h"
#include "unpack.c"

#include <stdlib.h>

static struct images st;
static int made, nsent, ngone, shown_id, used_id;
static uint32_t sent[64], gone[64];
static uint8_t last[64];
static size_t last_len, fake_bytes = 1000;

static int fake_make(void *ctx, const uint8_t *data, size_t len,
                     uint32_t serial, size_t *bytes) {
	(void)ctx;
	made++;
	last_len = len;
	memcpy(last, data, len < sizeof(last) ? len : sizeof(last));
	if (len && data[0] == 'X')
		return -1;
	*bytes = fake_bytes;
	return 100 + (int)serial;
}

static void fake_sent(void *ctx, uint32_t serial, int fd) {
	(void)ctx, (void)fd;
	sent[nsent++ % 64] = serial;
}

static void fake_gone(void *ctx, uint32_t serial, int fd) {
	(void)ctx, (void)fd;
	gone[ngone++ % 64] = serial;
}

static int fake_refs(void *ctx, uint16_t id) {
	(void)ctx;
	return id == shown_id ? REF_SHOWN : id == used_id ? REF_USED : REF_NONE;
}

static int apc(const char *s) { return images_apc(&st, s, strlen(s)); }

static void test_upload(void) {
	st.ops =
	    (struct images_ops){fake_make, fake_sent, fake_gone, fake_refs, NULL};
	CHECK(apc("frost image 5 part aGVs") == 1 && !made && st.nup == 1,
	      "a part is kept until the data that ends it");
	CHECK(apc("frost image 5 data bG8=") == 1 && made == 1 && last_len == 5 &&
	          !memcmp(last, "hello", 5) && st.nup == 0,
	      "the parts are put together and decoded once");
	uint32_t first = images_serial(&st, 5);
	CHECK(first && nsent == 1 && sent[0] == first,
	      "the image gets a serial, and goes to the window");
	apc("frost image 5 data d29ybGQ=");
	uint32_t second = images_serial(&st, 5);
	CHECK(second && second != first && ngone == 1 && gone[0] == first &&
	          st.n == 1,
	      "the same number again replaces it");
	CHECK(apc("frost image 5 drop") == 1 && !images_serial(&st, 5) &&
	          ngone == 2 && gone[1] == second && st.total == 0,
	      "drop lets it go");
	made = 0;
	apc("frost image 6 data ab*d");
	apc("frost image 6 data abc");
	CHECK(!made && !st.nup && !images_serial(&st, 6),
	      "bad base64 drops the upload");
	apc("frost image 7 data WA==");
	CHECK(made == 1 && !images_serial(&st, 7) && nsent == 2,
	      "a file that does not decode leaves nothing");
	apc("frost image 0 data aGVs");
	apc("frost image 65536 data aGVs");
	apc("frost image 8 send aGVs");
	apc("frost image 8 data aGVs more");
	CHECK(made == 1 && !st.nup,
	      "a wrong number, verb or a word too many is ignored");
	CHECK(apc("frost layer 1 above") == 0 && apc("frost imagery") == 0,
	      "what is not an image is left to the layers");
	for (int i = 11; i <= 15; i++) {
		char b[64];
		snprintf(b, sizeof(b), "frost image %d part aGVs", i);
		apc(b);
	}
	CHECK(st.nup == UPLOADS_MAX && st.up[0].id == 12 && st.pending == 12,
	      "at most four uploads at a time: the oldest goes");
	images_free(&st);
	CHECK(!st.nup && !st.pending, "free drops the uploads");
}

static void test_limit(void) {
	images_free(&st);
	nsent = ngone = 0;
	fake_bytes = 30u << 20;
	shown_id = 1, used_id = 2;
	apc("frost image 1 data aGVs");
	apc("frost image 2 data aGVs");
	apc("frost image 3 data aGVs");
	CHECK(images_serial(&st, 1) && !images_serial(&st, 2) &&
	          images_serial(&st, 3) && st.total == 60u << 20,
	      "past 64 MB the oldest out of view goes, never the one in view");
	apc("frost image 4 data aGVs");
	CHECK(images_serial(&st, 1) && !images_serial(&st, 3) &&
	          images_serial(&st, 4),
	      "and one no layer uses goes first");
	used_id = 4;
	apc("frost image 5 data aGVs");
	CHECK(images_serial(&st, 1) && !images_serial(&st, 4) &&
	          images_serial(&st, 5),
	      "then one a layer uses out of view");
	fake_bytes = 40u << 20;
	int before = ngone;
	apc("frost image 6 data aGVs");
	CHECK(!images_serial(&st, 6) && images_serial(&st, 5) &&
	          images_serial(&st, 1) && ngone == before + 1,
	      "one that cannot fit beside what is in view is refused, and "
	      "nothing goes for it");
	nsent = 0;
	images_resend(&st);
	CHECK(nsent == 2, "an attached window gets every image again");
	images_free(&st);
	CHECK(st.n == 0 && st.total == 0, "free lets every image go");
	fake_bytes = 1000;
	shown_id = used_id = 0;
}

static void test_unpack(void) {
	size_t len, size;
	void *toa = toa_make(&len);
	uint8_t *b = toa ? unpack(toa, len, 7, &size) : NULL;
	struct img_head h;
	struct img_layout l;
	CHECK(b && img_check(b, size, &h, &l) == 0 && h.serial == 7 &&
	          h.kind == IMG_INDEX && h.w == 4 && h.h == 2 && h.nframes == 3 &&
	          h.nanims == 1 && h.npal == 4,
	      "a drawing unpacks to its base and a plane per frame");
	if (!b)
		return;
	struct img_anim a;
	memcpy(&a, b + l.anims, sizeof(a));
	uint32_t d1, d2;
	memcpy(&d1, b + l.durations + 4, 4);
	memcpy(&d2, b + l.durations + 8, 4);
	CHECK(!strcmp(a.name, "blink") && a.first == 1 && a.n == 2 && a.loop &&
	          d1 == 100 && d2 == 50,
	      "with its animation by name and the time of each frame");
	const uint8_t *p0 = b + l.planes;
	CHECK(p0[0] == 1 && p0[1] == 0 && p0[3] == 2 && p0[4] == 0 && p0[5] == 1,
	      "a plane is the palette entry of each pixel");
	const struct img_color *c0 = (const void *)(b + l.palettes);
	const struct img_color *c2 =
	    (const void *)(b + l.palettes + 2 * IMG_PALETTE * sizeof(*c0));
	CHECK(c0[0].alpha == 0 && c0[1].kind == IMG_FIXED && c0[1].r == 0x33 &&
	          c0[2].kind == IMG_NAMED &&
	          !strcmp((const char *)b + l.names + c0[2].ref, "accent") &&
	          c2[1].r == 0xff && c2[1].b == 0,
	      "each plane has its palette, named colors by name");
	uint8_t *bad = malloc(size);
	int refused = 0;
	for (int k = 0; k < 6; k++) {
		memcpy(bad, b, size);
		struct img_head *bh = (struct img_head *)bad;
		size_t n = size;
		if (k == 0)
			bh->magic ^= 1;
		else if (k == 1)
			n--;
		else if (k == 2)
			((struct img_anim *)(bad + l.anims))->first = 3;
		else if (k == 3)
			bad[l.names + h.names_len - 1] = 'x';
		else if (k == 4)
			bh->w = 4096;
		else
			bh->kind = IMG_PIXELS;
		struct img_head h2;
		struct img_layout l2;
		refused += img_check(bad, n, &h2, &l2) < 0;
	}
	CHECK(refused == 6,
	      "a wrong magic, a short file, an animation out of its frames, names "
	      "without an end or wrong sizes are refused");
	free(bad);
	free(b);
	free(toa);
	static const uint8_t rgba[16] = {255, 0, 0,   128, 0,   255, 0,   255,
	                                 0,   0, 255, 255, 255, 255, 255, 255};
	uint8_t png[512];
	size_t plen = png_encode(png, 2, 2, rgba);
	b = unpack(png, plen, 8, &size);
	CHECK(b && img_check(b, size, &h, &l) == 0 && h.kind == IMG_PIXELS &&
	          h.w == 2 && h.h == 2 && h.nframes == 1,
	      "a PNG unpacks to its pixels");
	if (b) {
		uint32_t px[4];
		memcpy(px, b + l.planes, sizeof(px));
		CHECK(px[1] == 0xff00ff00 && px[2] == 0xff0000ff &&
		          (px[0] >> 24) == 0x80,
		      "premultiplied ARGB, row after row");
	}
	free(b);
	CHECK(!unpack((const uint8_t *)"TOA no", 6, 9, &size) &&
	          !unpack((const uint8_t *)"\x89PNG", 4, 9, &size),
	      "a broken drawing or image unpacks to nothing");
}

int main(void) {
	test_upload();
	test_limit();
	test_unpack();
	return test_summary();
}
