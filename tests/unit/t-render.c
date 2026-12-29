#include "history.c"
#include "imgshm.c"
#include "layers.c"
#include "pics.c"
#include "render.c"
#include "pointer.c"
#include "screen.c"
#include "test.h"
#include "toa-sample.h"
#include "unpack.c"
#include "vt.c"
#include "width.c"

#include "bdf-write.h"

#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define W 46
#define H 46
#define BLACK 0xff000000u
#define WHITE 0xffffffffu
#define RED 0xffff0000u
#define BLUE 0xff0000ffu
#define GREEN 0xff00ff00u

static const uint8_t A[16] = {0x00, 0x18, 0x24, 0x42, 0x42, 0x7e, 0x42, 0x42,
                              0x42, 0x42, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t SPACE[16] = {0};

static char home[256];
static uint32_t px[W * H];
static struct tdraw_canvas *cv;
static struct render r;
static struct scr s;
static struct view v;
static struct shm_layers placed;
static struct pics pics;

static void write_file(const char *name, const char *text) {
	char p[512];
	snprintf(p, sizeof(p), "%s/.config/tundra/%s", home, name);
	FILE *f = fopen(p, "w");
	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

static void setup(void) {
	const char *tmp = getenv("TMPDIR");
	snprintf(home, sizeof(home), "%s/frost-render-XXXXXX", tmp ? tmp : "/tmp");
	if (!mkdtemp(home))
		exit(1);
	char p[512], conf[600];
	snprintf(p, sizeof(p), "%s/.config", home);
	mkdir(p, 0700);
	snprintf(p, sizeof(p), "%s/.config/tundra", home);
	mkdir(p, 0700);
	static const struct bdf_glyph g[] = {{'A', A}, {' ', SPACE}};
	snprintf(p, sizeof(p), "%s/test.bdf", home);
	bdf_write(p, 8, 16, 12, g, 2);
	snprintf(conf, sizeof(conf), "mono = %s\n", p);
	write_file("fonts", conf);
	write_file("theme", "background = 000000\ntext = ffffff\n"
	                    "color1 = ff0000\ncolor4 = 0000ff\ncolor12 = 00ff00\n");
	setenv("HOME", home, 1);
	cv = tdraw_canvas_new(px, W, H, W * 4);
}

static void start(const char *seq) {
	scr_free(&s);
	scr_init(&s, 4, 2);
	scr_feed(&s, (const uint8_t *)seq, strlen(seq));
	struct grid *g = &s.grid[s.alt];
	layers_place(&s.ly[s.alt], g->map, s.rows, 0, &placed);
	v = (struct view){s.cols,
	                  s.rows,
	                  g->cells,
	                  g->map,
	                  s.x,
	                  s.y,
	                  s.pending,
	                  s.cursor_visible,
	                  s.cursor_shape,
	                  s.cursor_blink,
	                  s.reverse,
	                  s.palette,
	                  s.palette_set,
	                  NULL,
	                  0,
	                  0,
	                  0,
	                  0,
	                  &placed,
	                  &pics};
	memset(px, 0, sizeof(px));
}

static uint32_t at(int x, int y) { return px[y * W + x]; }

static uint32_t pix(int cx, int cy, int x, int y) {
	return at(r.ox + cx * r.cw + x, r.oy + cy * r.ch + y);
}

static void test_layout(void) {
	int cols, rows;
	render_fit(&r, W, H, &cols, &rows);
	CHECK(r.cw == 8 && r.ch == 16 && r.ascent == 12,
	      "the cell comes from the mono font");
	CHECK(cols == 4 && rows == 2 && r.ox == 7 && r.oy == 7,
	      "the grid keeps two thirds of a cell's width from each edge, "
	      "centered in the rest");
	start("abcd");
	r.clip_cols = 2;
	render_row(&r, cv, &v, 0);
	r.clip_cols = 0;
	CHECK(pix(1, 0, 0, 0) != 0 && pix(2, 0, 0, 0) == 0 && pix(3, 0, 7, 15) == 0,
	      "a row stops at the columns of its pane");
}

static void test_colors(void) {
	start("");
	CHECK(render_color(&r, &v, COLOR_DEFAULT, 1) == WHITE &&
	          render_color(&r, &v, COLOR_DEFAULT, 0) == BLACK,
	      "default colours from text and background");
	CHECK(render_color(&r, &v, COLOR_INDEX(1), 1) == RED &&
	          render_color(&r, &v, COLOR_INDEX(2), 1) == 0xff65c55bu,
	      "colours 0 to 15 from the theme, Tundra oscura for what it lacks");
	CHECK(render_color(&r, &v, COLOR_INDEX(16), 1) == BLACK &&
	          render_color(&r, &v, COLOR_INDEX(196), 1) == RED &&
	          render_color(&r, &v, COLOR_INDEX(232), 1) == 0xff080808u &&
	          render_color(&r, &v, COLOR_INDEX(255), 1) == 0xffeeeeeeu,
	      "the 256 colour cube and grays of xterm");
	CHECK(render_color(&r, &v, COLOR_RGB(1, 2, 3), 1) == 0xff010203u,
	      "24-bit colour as it is");
	start("\x1b]4;1;#00ff00\x07\x1b]11;#123456\x07");
	CHECK(render_color(&r, &v, COLOR_INDEX(1), 1) == 0xff00ff00u &&
	          render_color(&r, &v, COLOR_DEFAULT, 0) == 0xff123456u,
	      "a program sets a colour over the theme");
	start("\x1b[?5h");
	CHECK(render_color(&r, &v, COLOR_DEFAULT, 1) == BLACK,
	      "reverse video swaps the default colours");
}

static void test_cells(void) {
	start("\x1b[31;44mA");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 1, 5) == RED && pix(0, 0, 0, 0) == BLUE,
	      "a letter in its colour on its background");
	CHECK(pix(1, 0, 0, 0) == BLACK, "the rest of the row, the background");

	start("\x1b[7mA");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 1, 5) == BLACK && pix(0, 0, 0, 0) == WHITE, "inverse");

	start("\x1b[8mA");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 1, 5) == BLACK, "hidden");

	start("\x1b[4;31m ");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 0, 13) == RED && pix(0, 0, 7, 13) == RED &&
	          pix(0, 0, 0, 12) == BLACK,
	      "an underline under the baseline, across the cell");

	start("\xe2\x96\x94\xe2\x96\x95\xe2\x96\x81\xe2\x96\x9a");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 0, 1) == WHITE && pix(0, 0, 7, 1) == WHITE &&
	          pix(0, 0, 0, 2) == BLACK && pix(1, 0, 7, 15) == WHITE &&
	          pix(1, 0, 6, 0) == BLACK && pix(2, 0, 3, 14) == WHITE &&
	          pix(2, 0, 3, 13) == BLACK,
	      "eighth blocks fill the edge of the cell, whatever the font");
	CHECK(pix(3, 0, 0, 0) == WHITE && pix(3, 0, 3, 7) == WHITE &&
	          pix(3, 0, 4, 0) == BLACK && pix(3, 0, 7, 15) == WHITE &&
	          pix(3, 0, 0, 8) == BLACK,
	      "and quadrants their quarters");

	start("\x1b_frost layer 1 below; rect 1 0 2 1 fill color4\x1b\\");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 4, 8) == BLACK && pix(1, 0, 0, 0) == BLUE &&
	          pix(2, 0, 7, 15) == BLUE && pix(3, 0, 0, 0) == BLACK,
	      "a layer below fills where it says, in cells");
	start("\x1b_frost layer 1 below; rect 0 0 4 1 fill color4\x1b\\A");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 1, 5) == WHITE && pix(0, 0, 0, 0) == BLUE,
	      "the text is painted over a layer below");
	start("\x1b_frost layer 1 above; rect 0 0 1 1 fill color1\x1b\\A");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 1, 5) == RED, "a layer above covers the text");
	start("\x1b_frost layer 1 below; rect 0 0 2 2 radius 0.5 fill "
	      "#ffffff80\x1b\\");
	render_row(&r, cv, &v, 0);
	render_row(&r, cv, &v, 1);
	CHECK(pix(0, 0, 0, 0) == BLACK && pix(0, 0, 4, 8) == 0xff808080u &&
	          pix(1, 1, 7, 15) == BLACK && pix(1, 1, 3, 8) == 0xff808080u,
	      "with round corners and alpha, over two rows");
	start("\x1b_frost layer 1 below; rect 0 0 2 2 radius 1 fill "
	      "color1\x1b\\");
	render_row(&r, cv, &v, 0);
	int halves = 0;
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < 8; x++)
			halves += pix(0, 0, x, y) != BLACK && pix(0, 0, x, y) != RED;
	start("\x1b_frost layer 1 below; rect 0 0 2 2 radius 1 fill color1 "
	      "edge pixel\x1b\\");
	render_row(&r, cv, &v, 0);
	int steps = 0;
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < 8; x++)
			steps += pix(0, 0, x, y) != BLACK && pix(0, 0, x, y) != RED;
	CHECK(halves > 0 && steps == 0 && pix(0, 0, 0, 0) == BLACK &&
	          pix(0, 0, 7, 7) == RED,
	      "edge pixel paints the corner in whole pixels, without half tones");

	start("\x1b[4:2m ");
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 3, 13) == WHITE && pix(0, 0, 3, 14) == BLACK &&
	          pix(0, 0, 3, 15) == WHITE,
	      "a double underline");
}

static void test_cursor(void) {
	start("A\x1b[1;1H\x1b[2 q");
	render_row(&r, cv, &v, 0);
	render_cursor(&r, cv, &v, 1, 1);
	CHECK(pix(0, 0, 0, 0) == GREEN && pix(0, 0, 1, 5) == BLACK,
	      "a block cursor in colour 12, with its letter in the background "
	      "colour");

	start("A\x1b[1;1H\x1b[2 q");
	render_row(&r, cv, &v, 0);
	render_cursor(&r, cv, &v, 0, 1);
	CHECK(pix(0, 0, 0, 0) == GREEN && pix(0, 0, 3, 8) == BLACK &&
	          pix(0, 0, 1, 5) == WHITE,
	      "without focus, its outline");

	start("A");
	render_row(&r, cv, &v, 0);
	render_cursor(&r, cv, &v, 1, 1);
	CHECK(pix(1, 0, 0, 5) == GREEN && pix(1, 0, 1, 5) == BLACK,
	      "by default, a line");

	start("A");
	render_row(&r, cv, &v, 0);
	render_cursor(&r, cv, &v, 1, 0);
	CHECK(pix(1, 0, 0, 5) == BLACK, "and it blinks off");
	render_cursor(&r, cv, &v, 0, 0);
	CHECK(pix(1, 0, 0, 5) == GREEN, "but not without focus");

	start("\x1b[?25l");
	render_cursor(&r, cv, &v, 1, 1);
	CHECK(pix(0, 0, 0, 5) == 0, "a hidden cursor is not painted");
}

static void test_draw(void) {
	size_t len, size;
	void *toa = toa_make(&len);
	uint8_t *b = toa ? unpack(toa, len, 42, &size) : NULL;
	int fd = memfd_create("t", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	CHECK(b && fd >= 0 && write(fd, b, size) == (ssize_t)size &&
	          fcntl(fd, F_ADD_SEALS,
	                F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE) == 0 &&
	          pics_take(&pics, 42, fd) == 0,
	      "the window takes a drawing");
	close(fd);
	free(b);
	free(toa);
	start("\033_frost layer 1 below; draw 3 0 0 2 1\033\\");
	CHECK(placed.n == 1 && placed.s[0].kind == SHAPE_DRAW, "a layer draws it");
	placed.s[0].image = 42;
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 0, 4) == 0xff3366cc && pix(0, 0, 3, 7) == 0xff3366cc &&
	          pix(1, 0, 4, 4) == 0xffff9900 && pix(0, 0, 4, 4) == BLACK &&
	          pix(0, 0, 4, 8) == 0xff3366cc && pix(0, 0, 0, 3) == BLACK,
	      "at the largest whole scale in its cells, centered, with the "
	      "colors of the theme");
	placed.s[0].image = 43;
	memset(px, 0, sizeof(px));
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 0, 4) == BLACK,
	      "an image the window does not have is not drawn");
	pics_free(&pics);
}

static int give(const void *b, size_t n) {
	int fd = memfd_create("t", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (fd < 0 || write(fd, b, n) != (ssize_t)n ||
	    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE)) {
		if (fd >= 0)
			close(fd);
		return -1;
	}
	return fd;
}

static void scaled(const char *seq) {
	start(seq);
	for (int i = 0; i < placed.n; i++)
		if (placed.s[i].kind == SHAPE_DRAW)
			placed.s[i].image = 50;
	render_row(&r, cv, &v, 0);
}

static void test_scale(void) {
	struct img_head h;
	struct img_layout l;
	img_canvas(4, 4, 50, &h, &l);
	uint8_t *b = calloc(1, l.size);
	memcpy(b, &h, sizeof(h));
	struct img_color *pal = (struct img_color *)(b + l.palettes);
	pal[1] = (struct img_color){IMG_FIXED, 255, 0xff, 0, 0, 0, 0};
	pal[2] = (struct img_color){IMG_TERMINAL, 255, 0, 0, 0, 0, 4};
	memset(b + l.planes, 1, 16);
	b[l.planes + 5] = 2;
	int fd = give(b, l.size);
	CHECK(r.cw == 8 && r.ch == 16 && pics_take(&pics, 50, fd) == 0,
	      "the window takes a canvas");
	close(fd);
	free(b);
	scaled("\033_frost layer 1 below; draw 3 0 0 2 1 scale 3 at 0.25 0\033\\");
	CHECK(pix(0, 0, 2, 0) == RED && pix(0, 0, 1, 0) == BLACK &&
	          pix(0, 0, 5, 3) == BLUE && pix(0, 0, 4, 3) == RED &&
	          pix(1, 0, 5, 11) == RED && pix(1, 0, 6, 0) == BLACK &&
	          pix(0, 0, 2, 12) == BLACK,
	      "a scale draws each pixel as a square that size, where it is "
	      "placed");
	scaled("\033_frost layer 1 below; draw 3 0 0 1 1 scale 3 at 0.25 0; "
	       "rect 2 0 1 1 fill color4\033\\");
	CHECK(pix(0, 0, 7, 0) == RED && pix(1, 0, 0, 0) == BLACK &&
	          pix(2, 0, 4, 4) == BLUE,
	      "it is cut at the edge of its cells, and what comes after is "
	      "drawn whole");
	scaled("\033_frost layer 1 below; draw 3 0 0 2 1 scale 4 at -0.5 "
	       "-0.5\033\\");
	CHECK(pix(0, 0, 0, 0) == RED && pix(0, 0, 0, 8) == BLACK,
	      "a place may start before its cells");
	scaled("\033_frost layer 1 below; draw 3 0 0 2 1 scale 3 at 0.25 0 "
	       "alpha 128\033\\");
	uint32_t half = pix(0, 0, 2, 0);
	CHECK((half >> 24) == 0xff && (half >> 16 & 0xff) >= 0x7f &&
	          (half >> 16 & 0xff) <= 0x81 && !(half & 0xffff),
	      "an opacity lets what is below show through");
	scaled("\033_frost layer 1 below; draw 3 0 0 2 1 scale 0.5\033\\");
	CHECK(pix(0, 0, 0, 0) != BLACK && pix(0, 0, 2, 0) == BLACK &&
	          pix(0, 0, 0, 2) == BLACK,
	      "a scale under one shrinks it");
	struct img_edit e = {IMG_EDIT_MAGIC, 50, EDIT_ZONE, 0, 0, 1, 1, 0, 8};
	uint8_t rec[sizeof(e) + 8] = {0};
	memcpy(rec, &e, sizeof(e));
	rec[sizeof(e)] = 2;
	fd = give(rec, sizeof(rec));
	CHECK(pics_edit(&pics, fd, NULL, NULL) == 1, "a change reaches it");
	close(fd);
	scaled("\033_frost layer 1 below; draw 3 0 0 2 1 scale 3 at 0.25 0\033\\");
	CHECK(pix(0, 0, 2, 0) == BLUE && pix(0, 0, 4, 3) == RED,
	      "and is drawn as it is now");
	pics_free(&pics);
}

static void test_far(void) {
	struct img_head h;
	struct img_layout l;
	img_canvas(2048, 1, 51, &h, &l);
	uint8_t *b = calloc(1, l.size);
	memcpy(b, &h, sizeof(h));
	struct img_color *pal = (struct img_color *)(b + l.palettes);
	pal[1] = (struct img_color){IMG_FIXED, 255, 0xff, 0, 0, 0, 0};
	pal[2] = (struct img_color){IMG_TERMINAL, 255, 0, 0, 0, 0, 4};
	memset(b + l.planes, 1, 2048);
	b[l.planes + 2047] = 2;
	int fd = give(b, l.size);
	CHECK(pics_take(&pics, 51, fd) == 0, "the window takes a wide canvas");
	close(fd);
	free(b);
	start("\033_frost layer 1 below; draw 3 0 0 2 1 scale 255 at -65248.125 "
	      "0\033\\");
	for (int i = 0; i < placed.n; i++)
		if (placed.s[i].kind == SHAPE_DRAW)
			placed.s[i].image = 51;
	render_row(&r, cv, &v, 0);
	CHECK(pix(0, 0, 0, 0) == BLUE && pix(1, 0, 7, 15) == BLUE,
	      "a drawing placed thousands of cells away shows its far end");
	pics_free(&pics);
}

int main(void) {
	setup();
	if (render_init(&r, 16) < 0) {
		printf("not ok - no font\n");
		return 1;
	}
	struct tdraw_theme *t = tdraw_theme_open();
	const char *err;
	if (t && tdraw_theme_load(t, &err) >= 0)
		render_theme(&r, t);
	test_layout();
	test_colors();
	test_cells();
	test_cursor();
	test_draw();
	test_scale();
	test_far();
	render_free(&r);
	tdraw_theme_free(t);
	scr_free(&s);
	tdraw_canvas_free(cv);
	return test_summary();
}
