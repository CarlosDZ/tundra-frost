#include "layers.c"
#include "test.h"

#include <string.h>

static struct layers ly;
static int damaged;

static void on_damage(void *ctx, const struct layer *l) {
	(void)ctx, (void)l;
	damaged++;
}

static int apc(const char *s, int row, int col) {
	return layers_apc(&ly, s, strlen(s), (uint16_t)row, (uint16_t)col,
	                  on_damage, NULL);
}

static int pooled(uint16_t off, uint16_t len, const char *want) {
	return len == strlen(want) && !memcmp(ly.text + off, want, len);
}

static void test_shapes(void) {
	CHECK(apc("frost layer 1 below; rect 0 0.5 10 3 radius 0.5 fill surface "
	          "line border 1",
	          5, 3) == 1 &&
	          ly.n == 1 && ly.nshape == 1 && damaged == 1,
	      "a layer with a rectangle is kept, and its rows are damaged");
	const struct shape *r = &ly.s[0];
	CHECK(r->kind == SHAPE_RECT && r->x == 0 && r->y == 32 && r->w == 640 &&
	          r->h == 192 && r->radius == 32 && r->line_px == 1 &&
	          pooled(r->fill, r->fill_len, "surface") &&
	          pooled(r->line, r->line_len, "border"),
	      "in 64ths of a cell, with its colours by name");
	CHECK(ly.l[0].row == 5 && ly.l[0].col == 3 && ly.l[0].top == 0 &&
	          ly.l[0].bottom == 3 && !ly.l[0].above,
	      "anchored at the cell of the cursor, below the text, over four rows");
	CHECK(apc("frost layer 2 above; text 9.5 4.25 1%2F12 size 0.6 color dim "
	          "align right valign top",
	          5, 3) == 1 &&
	          ly.n == 2,
	      "a layer with text above the text");
	const struct shape *t = &ly.s[1];
	CHECK(t->kind == SHAPE_TEXT && t->above && t->size == 38 &&
	          t->align == ALIGN_END && t->valign == ALIGN_START &&
	          pooled(t->text, t->text_len, "1/12") &&
	          pooled(t->fill, t->fill_len, "dim"),
	      "the text, decoded, with its size, colour and alignment");
	CHECK(apc("frost layer 3 below; text 0 0 hi", 0, 0) == 1 &&
	          pooled(ly.s[2].fill, ly.s[2].fill_len, "text"),
	      "text without colour takes the colour of the text");
	CHECK(apc("Gf=100;AAAA", 0, 0) == 0 && ly.n == 3,
	      "other APC strings are not frost's");
}

static void test_wrong(void) {
	const char *bad[] = {
	    "frost layer 4 below; rect 0 0 -1 1",
	    "frost layer 4 below; rect 0 0 1 1 glow red",
	    "frost layer 4 below; rect 0 0 1",
	    "frost layer 4 below; rect 0 0 1 1 fill Red",
	    "frost layer 4 below; rect 0 0 1 1 fill #12345",
	    "frost layer 4 below; rect 0 0 1 1 line border 0",
	    "frost layer 4 below; rect 0 0 2000 1",
	    "frost layer 4 below; text 0 0 a%0Ab",
	    "frost layer 4 below; text 0 0 a%4",
	    "frost layer 4 below; text 0 0 a size 9",
	    "frost layer 4 sideways; rect 0 0 1 1",
	    "frost layer 0 below; rect 0 0 1 1",
	    "frost layer 4 below extra; rect 0 0 1 1",
	};
	int kept = 1;
	for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++)
		kept &= apc(bad[i], 0, 0) == 1 && ly.n == 3;
	CHECK(kept, "a layer with anything wrong is ignored whole");
}

static void test_change(void) {
	damaged = 0;
	CHECK(apc("frost layer 1 below; rect 0 0 1 1", 5, 3) == 1 && ly.n == 3 &&
	          damaged == 2,
	      "the same number replaces the layer, damaging old and new rows");
	int ok = 1;
	for (int i = 0; i < ly.n; i++)
		if (ly.l[i].id == 2)
			ok = pooled(ly.s[ly.l[i].first].text, ly.s[ly.l[i].first].text_len,
			            "1/12") &&
			     pooled(ly.s[ly.l[i].first].fill, ly.s[ly.l[i].first].fill_len,
			            "dim");
	CHECK(ok && ly.pool == 4 + 3 + 2 + 4,
	      "the texts of the others survive the change");
	CHECK(apc("frost delete 2", 0, 0) == 1 && ly.n == 2, "delete by number");
	damaged = 0;
	layers_erase(&ly, 5, 4, 80, on_damage, NULL);
	CHECK(ly.n == 2 && !damaged, "erasing beside the anchor keeps the layer");
	layers_erase(&ly, 5, 0, 4, on_damage, NULL);
	CHECK(ly.n == 1 && damaged == 1, "erasing the anchor takes it away");
	CHECK(apc("frost clear", 0, 0) == 1 && ly.n == 0 && ly.nshape == 0 &&
	          ly.pool == 0,
	      "clear takes them all");
}

static void test_limits(void) {
	char cmd[64];
	for (int i = 1; i <= LAYER_MAX + 1; i++) {
		snprintf(cmd, sizeof(cmd), "frost layer %d below; rect 0 0 1 1", i);
		apc(cmd, 0, 0);
	}
	CHECK(ly.n == LAYER_MAX, "no more layers than the limit");
	apc("frost clear", 0, 0);
	static char big[SHAPE_MAX * 24 + 64];
	size_t n = (size_t)snprintf(big, sizeof(big), "frost layer 1 below");
	for (int i = 0; i <= SHAPE_MAX; i++)
		n += (size_t)snprintf(big + n, sizeof(big) - n, "; rect 0 0 1 1");
	CHECK(apc(big, 0, 0) == 1 && ly.n == 0, "nor more shapes");
}

static void test_place(void) {
	uint16_t map[4] = {2, 3, 0, 1};
	struct shm_layers out;
	apc("frost layer 1 below; rect 0.5 1 2 1", 0, 3);
	layers_place(&ly, map, 4, 1, &out);
	CHECK(out.n == 1 && out.s[0].x == 3 * 64 + 32 && out.s[0].y == 4 * 64,
	      "placed on the screen row its anchor has now, below history");
	map[2] = 9;
	layers_place(&ly, map, 4, 0, &out);
	CHECK(out.n == 0, "a layer whose row is not shown is not placed");
	apc("frost clear", 0, 0);
}

static void test_history(void) {
	static struct layers old;
	struct shm_layers out;
	uint16_t map[4] = {0, 1, 2, 3};
	apc("frost layer 1 below; rect 0 0 2 1 fill surface", 0, 2);
	apc("frost layer 2 below; text 0 0 hi color dim", 1, 0);
	layers_keep(&ly, 0, &old, 40);
	CHECK(ly.n == 1 && old.n == 1 && old.l[0].line == 40 &&
	          !memcmp(old.text + old.s[0].fill, "surface", 7) &&
	          pooled(ly.s[0].text, ly.s[0].text_len, "hi"),
	      "a layer whose row scrolls out goes to the history with its text");
	layers_place(&ly, map, 4, 2, &out);
	layers_place_old(&old, 39, 2, &out);
	CHECK(out.n == 2 && out.s[1].y == 1 * 64 && out.s[1].x == 2 * 64 &&
	          !memcmp(out.text + out.s[1].fill, "surface", 7) &&
	          !memcmp(out.text + out.s[0].text, "hi", 2),
	      "placed on the view row of its line, after the screen's layers");
	layers_place(&ly, map, 4, 2, &out);
	layers_place_old(&old, 41, 2, &out);
	CHECK(out.n == 1, "a line not in the view shows no layer");
	char cmd[64];
	for (int i = 0; i < LAYER_MAX; i++) {
		snprintf(cmd, sizeof(cmd), "frost layer %d below; rect 0 0 1 1", i + 3);
		apc(cmd, 3, 0);
		layers_keep(&ly, 3, &old, 50 + (uint32_t)i);
	}
	CHECK(old.n == LAYER_MAX && old.l[0].line == 50,
	      "a full history drops its oldest layer");
	apc("frost clear", 0, 0);
}

static void test_draw(void) {
	layers_reset(&ly);
	CHECK(apc("frost layer 3 above; draw 7 0 0 8 4 anim blink", 2, 1) == 1 &&
	          ly.n == 1 && ly.nshape == 1,
	      "a layer with a drawing is kept");
	const struct shape *d = &ly.s[0];
	CHECK(d->kind == SHAPE_DRAW && d->image == 7 && d->w == 8 * LAYER_UNIT &&
	          d->h == 4 * LAYER_UNIT && pooled(d->text, d->text_len, "blink"),
	      "with its number, its cells and its animation by name");
	CHECK(ly.l[0].top == 0 && ly.l[0].bottom == 3, "over the rows it covers");
	static struct shm_layers out;
	uint16_t map[6] = {0, 1, 2, 3, 4, 5};
	layers_place(&ly, map, 6, 0, &out);
	CHECK(out.n == 1 && out.s[0].layer == 3 && out.s[0].x == LAYER_UNIT &&
	          out.s[0].y == 2 * LAYER_UNIT && out.s[0].image == 7,
	      "placed at its cell, with the id of its layer");
	static const char *const wrong[] = {
	    "frost layer 4 above; draw 0 0 0 1 1",
	    "frost layer 4 above; draw 65536 0 0 1 1",
	    "frost layer 4 above; draw x 0 0 1 1",
	    "frost layer 4 above; draw 7 0 0 0 1",
	    "frost layer 4 above; draw 7 0 0 1",
	    "frost layer 4 above; draw 7 0 0 1 1 anim",
	    "frost layer 4 above; draw 7 0 0 1 1 anim a anim b",
	    "frost layer 4 above; draw 7 0 0 1 1 fill red",
	    "frost layer 4 above; draw 7 0 0 1 1 anim "
	    "abcdefghijklmnopqrstuvwxyz012345",
	};
	int kept = 0;
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++)
		kept += apc(wrong[i], 0, 0) != 1 || ly.n != 1;
	CHECK(kept == 0,
	      "a drawing without a number or a size, or with a wrong option, "
	      "is refused");
}

static void test_scale(void) {
	layers_reset(&ly);
	CHECK(apc("frost layer 3 above; draw 7 0 0 8 4 scale 3 at -1.5 2 "
	          "alpha 128",
	          0, 0) == 1 &&
	          ly.nshape == 1,
	      "a drawing takes a scale, a place in its cells and an opacity");
	const struct shape *d = &ly.s[0];
	CHECK(d->scale == 3 * LAYER_UNIT && d->at_x == -96 &&
	          d->at_y == 2 * LAYER_UNIT && d->fade == 127,
	      "kept in cell units, the opacity as how much it fades");
	CHECK(apc("frost layer 3 above; draw 7 0 0 8 4 scale 64 at -16000.5 "
	          "522240",
	          0, 0) == 1 &&
	          ly.s[0].at_x == -16000 * LAYER_UNIT - 32 &&
	          ly.s[0].at_y == 522240 * LAYER_UNIT,
	      "a drawing sits as far from its cells as it is big");
	apc("frost layer 3 above; draw 7 0 0 8 4 scale 0.25", 0, 0);
	CHECK(ly.s[0].scale == LAYER_UNIT / 4 && !ly.s[0].at_x && !ly.s[0].fade,
	      "less than one shrinks it, and without the rest it sits at the "
	      "corner, opaque");
	apc("frost layer 3 above; draw 7 0 0 8 4", 0, 0);
	CHECK(!ly.s[0].scale, "without a scale it fits its cells as before");
	static const char *const wrong[] = {
	    "frost layer 4 above; draw 7 0 0 1 1 scale 0",
	    "frost layer 4 above; draw 7 0 0 1 1 scale 1.5",
	    "frost layer 4 above; draw 7 0 0 1 1 scale 256",
	    "frost layer 4 above; draw 7 0 0 1 1 scale -2",
	    "frost layer 4 above; draw 7 0 0 1 1 scale 2 scale 3",
	    "frost layer 4 above; draw 7 0 0 1 1 at 1 1",
	    "frost layer 4 above; draw 7 0 0 1 1 scale 2 at 1",
	    "frost layer 4 above; draw 7 0 0 1 1 scale 2 at 1 x",
	    "frost layer 4 above; draw 7 0 0 1 1 scale 2 at 522241 0",
	    "frost layer 4 above; draw 7 0 0 1 1 scale 2 at 0 -522240.1",
	    "frost layer 4 above; draw 7 1025 0 1 1",
	    "frost layer 4 above; draw 7 0 0 1 1 alpha 256",
	    "frost layer 4 above; draw 7 0 0 1 1 alpha -1",
	    "frost layer 4 above; draw 7 0 0 1 1 alpha 9 alpha 9",
	};
	int kept = 0;
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++)
		kept += apc(wrong[i], 0, 0) != 1 || ly.n != 1;
	CHECK(kept == 0,
	      "a scale of zero, a fraction above one, past 255, twice, a place "
	      "without a scale or past 2048 by 255 cells, a box past 1024 cells "
	      "or an opacity out of 0 to 255 is refused");
}

static void test_interface(void) {
	static char cmd[1 << 17];
	static struct shm_layers out;
	static uint16_t map[80];
	int shapes = 0, longest = 0;
	layers_reset(&ly);
	for (int l = 1; l <= 24; l++) {
		size_t n = (size_t)snprintf(cmd, sizeof(cmd), "frost layer %d %s", l,
		                            l > 20 ? "above" : "below");
		for (int i = 0; i < 40; i++, shapes++) {
			int y = (l * 3 + i) % 60;
			if (i % 2)
				n += (size_t)snprintf(cmd + n, sizeof(cmd) - n,
				                      "; text %d.5 %d Layer%%20%d size 0.8 "
				                      "color text align left",
				                      i, y, i);
			else
				n += (size_t)snprintf(cmd + n, sizeof(cmd) - n,
				                      "; rect %d %d 12 1 radius 0.25 fill "
				                      "surface line border 1",
				                      i, y);
		}
		longest = (int)n > longest ? (int)n : longest;
		apc(cmd, 0, 0);
	}
	for (int y = 0; y < 80; y++)
		map[y] = (uint16_t)y;
	layers_place(&ly, map, 80, 0, &out);
	CHECK(ly.n == 24 && ly.nshape == shapes && out.n == shapes &&
	          longest < (1 << 17),
	      "a whole interface of 24 layers and 960 shapes fits a screen, "
	      "each layer in one sequence");
}

static void test_edge(void) {
	layers_reset(&ly);
	CHECK(apc("frost layer 1 below; rect 0 0 4 2 radius 0.5 fill surface", 0,
	          0) == 1 &&
	          !ly.s[0].pixel,
	      "a rectangle is smooth unless it says otherwise");
	CHECK(apc("frost layer 1 below; rect 0 0 4 2 radius 0.5 fill surface "
	          "edge pixel",
	          0, 0) == 1 &&
	          ly.n == 1 && ly.s[0].pixel,
	      "edge pixel asks for one without smoothing");
	CHECK(apc("frost layer 1 below; rect 0 0 4 2 edge smooth", 0, 0) == 1 &&
	          ly.n == 1 && !ly.s[0].pixel,
	      "edge smooth gives it back");
	CHECK(apc("frost layer 2 below; rect 0 0 4 2 edge round", 0, 0) == 1 &&
	          apc("frost layer 2 below; text 0 0 a edge pixel", 0, 0) == 1 &&
	          ly.n == 1,
	      "edge takes only smooth or pixel, and only in a rectangle");
}

int main(void) {
	test_shapes();
	test_wrong();
	test_change();
	test_limits();
	test_place();
	test_history();
	test_draw();
	test_scale();
	test_interface();
	test_edge();
	return test_summary();
}
