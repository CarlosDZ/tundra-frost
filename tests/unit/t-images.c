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

static int ncanvas, nedits;
static uint8_t *snap, *edits;
static size_t snap_len, edits_len;

static int fake_canvas(void *ctx, uint32_t serial, const uint8_t *blob,
                       size_t size) {
	(void)ctx, (void)serial;
	ncanvas++;
	free(snap);
	snap = malloc(size);
	memcpy(snap, blob, size);
	snap_len = size;
	return 0;
}

static void fake_edits(void *ctx, const uint8_t *buf, size_t len) {
	(void)ctx;
	nedits++;
	free(edits);
	edits = malloc(len);
	memcpy(edits, buf, len);
	edits_len = len;
}

static int apc(const char *s) { return images_apc(&st, s, strlen(s)); }

static void test_upload(void) {
	st.ops = (struct images_ops){fake_make, fake_sent, fake_gone, fake_refs,
	                             NULL,      NULL,      NULL};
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

static const struct image *canvas_of(uint16_t id) {
	int i = im_find(&st, id);
	return i >= 0 ? &st.im[i] : NULL;
}

static void test_canvas(void) {
	struct img_head h;
	struct img_layout l;
	images_free(&st);
	st.ops = (struct images_ops){fake_make, fake_sent,   fake_gone, fake_refs,
	                             NULL,      fake_canvas, fake_edits};
	nsent = ngone = made = 0;
	apc("frost image 9 canvas 64 32");
	const struct image *im = canvas_of(9);
	CHECK(im && im->canvas && im->fd == -1 && ncanvas == 1 && !nsent &&
	          img_check(snap, snap_len, &h, &l) == 0 && h.kind == IMG_CANVAS &&
	          h.w == 64 && h.h == 32 && h.serial == im->serial &&
	          st.total == snap_len,
	      "a canvas is made empty, counted, and goes to the window whole");
	const struct img_color *pal = (const void *)(snap + l.palettes);
	CHECK(pal[0].alpha == 0 && pal[255].alpha == 0 && !snap[l.planes],
	      "with every entry transparent");
	apc("frost image 9 colors 1 #ff0000 color4#000000 accent#00ff00 "
	    "#11223344 colorful#000000");
	im = canvas_of(9);
	pal = (const void *)(im->canvas + l.palettes);
	CHECK(pal[1].kind == IMG_FIXED && pal[1].r == 0xff && pal[1].alpha == 255 &&
	          pal[2].kind == IMG_TERMINAL && pal[2].ref == 4 &&
	          pal[3].kind == IMG_NAMED && pal[3].g == 0xff &&
	          !strcmp((const char *)im->canvas + l.names + pal[3].ref,
	                  "accent") &&
	          pal[4].r == 0x11 && pal[4].alpha == 0x44 &&
	          pal[5].kind == IMG_NAMED,
	      "colors set entries from the one given: fixed, of the terminal, "
	      "or by name with a fallback");
	apc("frost image 9 zone 2 3 2 2 AQIDBA==");
	const uint8_t *pl = im->canvas + l.planes;
	CHECK(pl[3 * 64 + 2] == 1 && pl[3 * 64 + 3] == 2 && pl[4 * 64 + 2] == 3 &&
	          pl[4 * 64 + 3] == 4 && !pl[3 * 64 + 4],
	      "a zone writes its entries, row after row, into the canvas");
	CHECK(!nedits && images_flush(&st) == 1 && nedits == 1 &&
	          edits_len == 2 * sizeof(struct img_edit) +
	                           img_edit_len(&(struct img_edit){
	                               .kind = EDIT_COLORS, .w = 5}) +
	                           8 &&
	          !images_flush(&st),
	      "changes wait for the next screen, and go together once");
	struct img_edit e;
	memcpy(&e, edits + edits_len - 8 - sizeof(e), sizeof(e));
	CHECK(e.magic == IMG_EDIT_MAGIC && e.kind == EDIT_ZONE && e.x == 2 &&
	          e.y == 3 && e.w == 2 && e.h == 2 && e.len == 8 &&
	          e.serial == im->serial &&
	          !memcmp(edits + edits_len - 8, "\1\2\3\4", 4),
	      "a zone travels as its rectangle and its entries");
	apc("frost image 10 canvas 2048 2048");
	nsent = 0;
	int canvases = ncanvas;
	apc("frost image 10 zone 1000 1000 1 1 Bw==");
	images_flush(&st);
	CHECK(nedits == 2 && edits_len == sizeof(struct img_edit) + 8 &&
	          ncanvas == canvases && !nsent,
	      "a stroke on a big canvas sends only its zone");
	static const char *const wrong[] = {
	    "frost image 9 zone 63 0 2 1 AQI=",
	    "frost image 9 zone 0 31 1 2 AQI=",
	    "frost image 9 zone 0 0 2 1 AQID",
	    "frost image 9 zone 0 0 2 1 AQI= x",
	    "frost image 9 zone 0 0 0 1",
	    "frost image 9 colors 255 #000000 #000000",
	    "frost image 9 colors 256 #000000",
	    "frost image 9 colors 0 000000",
	    "frost image 9 colors 0 #00000g",
	    "frost image 9 colors 0 #0000000",
	    "frost image 9 colors 0 color256#000000",
	    "frost image 9 colors 0 a/b#000000",
	    "frost image 9 colors 0 abcdefghijklmnopqrstuvwxyz012345#000000",
	    "frost image 11 zone 0 0 1 1 AQ==",
	    "frost image 11 canvas 0 4",
	    "frost image 11 canvas 2049 4",
	    "frost image 11 canvas 4 4 more",
	};
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++)
		apc(wrong[i]);
	CHECK(!st.nedit && !canvas_of(11) && pl[63] == 0,
	      "a zone off its canvas or of the wrong size, a wrong color or "
	      "canvas, or a canvas that does not exist changes nothing");
	apc("frost image 12 data aGVs");
	apc("frost image 12 zone 0 0 1 1 AQ==");
	apc("frost image 12 colors 0 #000000");
	CHECK(!st.nedit, "nor does a zone on an image that is not a canvas");
	apc("frost image 10 zone 0 0 1 1 AQ==");
	canvases = ncanvas;
	nsent = 0;
	images_resend(&st);
	CHECK(!st.nedit && ncanvas == canvases + 2 && nsent == 1 &&
	          img_check(snap, snap_len, &h, &l) == 0 && h.w == 2048 &&
	          snap[l.planes] == 1,
	      "a new window gets each canvas as it is now, and no changes");
	nedits = 0;
	char big[8192];
	int sent_early = 0;
	for (int k = 0; k < 1100 && !sent_early; k++) {
		size_t n = (size_t)snprintf(big, sizeof(big),
		                            "frost image 10 zone 0 0 64 64 ");
		for (int c = 0; c < 4096 / 3 * 4 + 4; c++)
			big[n++] = 'A';
		memcpy(big + n - 4, "AA==", 4);
		big[n] = 0;
		apc(big);
		sent_early = nedits > 0;
	}
	CHECK(sent_early && edits_len <= EDITS_BYTES,
	      "changes past 4 MB go before the screen does");
	uint32_t old = canvas_of(9)->serial;
	ngone = 0;
	apc("frost image 9 canvas 8 8");
	CHECK(canvas_of(9)->serial != old && ngone == 1 && gone[0] == old,
	      "the same number makes a new canvas");
	apc("frost image 9 drop");
	images_free(&st);
	CHECK(!st.n && !st.total && !st.edit, "and drop or free lets it go");
	free(snap);
	free(edits);
}

int main(void) {
	test_upload();
	test_limit();
	test_unpack();
	test_canvas();
	return test_summary();
}
