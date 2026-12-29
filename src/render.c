#include "render.h"

#include <stdio.h>
#include <string.h>

#define PAL_FG 256
#define PAL_BG 257
#define PAL_CURSOR 258

static const uint32_t base16[16] = {
    0x1f2529, 0xff1712, 0x65c55b, 0xd2a408, 0x5c96ff, 0xe57fdd,
    0x11c2ca, 0x889196, 0x3e494f, 0xff3e2f, 0x89dc80, 0xecbd3a,
    0xa0c6ff, 0xfa9ff2, 0x10dee7, 0xe2e6e9,
};
#define DEFAULT_BG 0x0f1417
#define DEFAULT_TEXT 0xccd2d6
#define DEFAULT_BORDER 0x3e494f

static const char *const named_keys[NAMED_COLORS] = {
    "background", "surface", "text",  "dim",  "border",
    "focus",      "accent",  "alert", "warn", "ok"};
static const uint32_t named_fallback[NAMED_COLORS] = {
    DEFAULT_BG, 0x1f2529, DEFAULT_TEXT, 0x889196, DEFAULT_BORDER,
    0x74acfe,   0x66dc5c, 0xff1712,     0xd2a408, 0x65c55b};

static uint32_t opaque(uint32_t rgb) { return 0xFF000000u | (rgb & 0xFFFFFF); }

static uint32_t theme_pick(const struct tdraw_theme *t, const char *own,
                           const char *common, uint32_t fallback) {
	if (!t)
		return opaque(fallback);
	uint32_t c = tdraw_theme_color(t, common, opaque(fallback));
	return own ? tdraw_theme_color(t, own, c) : c;
}

void render_theme(struct render *r, const struct tdraw_theme *t) {
	static const uint8_t level[6] = {0, 95, 135, 175, 215, 255};
	char name[16];
	r->tm = t;
	for (int i = 0; i < 16; i++) {
		snprintf(name, sizeof(name), "color%d", i);
		r->theme[i] = theme_pick(t, NULL, name, base16[i]);
	}
	for (int i = 16; i < 232; i++) {
		int k = i - 16;
		r->theme[i] = opaque((uint32_t)level[k / 36] << 16 |
		                     (uint32_t)level[k / 6 % 6] << 8 | level[k % 6]);
	}
	for (int i = 232; i < 256; i++) {
		uint32_t g = (uint32_t)(8 + 10 * (i - 232));
		r->theme[i] = opaque(g << 16 | g << 8 | g);
	}
	r->theme[PAL_FG] = theme_pick(t, "frost.text", "text", DEFAULT_TEXT);
	r->theme[PAL_BG] =
	    theme_pick(t, "frost.background", "background", DEFAULT_BG);
	r->theme[PAL_CURSOR] = theme_pick(t, "frost.cursor", "color12", base16[12]);
	r->selection = theme_pick(t, "frost.selection", "border", DEFAULT_BORDER);
	for (int i = 0; i < NAMED_COLORS; i++) {
		char own[32];
		snprintf(own, sizeof(own), "frost.%s", named_keys[i]);
		r->named[i] = theme_pick(t, own, named_keys[i], named_fallback[i]);
	}
}

int render_init(struct render *r, int size) {
	memset(r, 0, sizeof(*r));
	const char *err;
	r->font = tdraw_font_open("mono", size, &err);
	if (!r->font) {
		fprintf(stderr, "frost: no mono font: %s\n", err);
		return -1;
	}
	r->bold = tdraw_font_open("mono.bold", size, &err);
	struct tdraw_font_metrics m;
	tdraw_font_metrics(r->font, &m);
	if (m.cell <= 0) {
		fprintf(stderr, "frost: the first mono font is not monospaced\n");
		render_free(r);
		return -1;
	}
	if (r->bold) {
		struct tdraw_font_metrics b;
		tdraw_font_metrics(r->bold, &b);
		if (b.cell != m.cell || b.height != m.height) {
			tdraw_font_free(r->bold);
			r->bold = NULL;
		}
	}
	r->cw = m.cell, r->ch = m.height, r->ascent = m.ascent;
	render_theme(r, NULL);
	return 0;
}

void render_free(struct render *r) {
	tdraw_font_free(r->font);
	tdraw_font_free(r->bold);
	for (int i = 0; i < SMALL_FONTS; i++)
		tdraw_font_free(r->small[i].f);
	memset(r, 0, sizeof(*r));
}

void render_fit(struct render *r, int width, int height, int *cols, int *rows) {
	int m = (2 * r->cw + 1) / 3;
	int inner_w = width - 2 * m, inner_h = height - 2 * m;
	*cols = inner_w / r->cw > 0 ? inner_w / r->cw : 1;
	*rows = inner_h / r->ch > 0 ? inner_h / r->ch : 1;
	r->width = width, r->height = height;
	r->ox = (width - *cols * r->cw) / 2;
	r->oy = (height - *rows * r->ch) / 2;
	if (r->ox < 0)
		r->ox = 0;
	if (r->oy < 0)
		r->oy = 0;
}

static uint32_t slot(const struct render *r, const struct view *v, int i) {
	return v->palette_set && v->palette_set[i] ? opaque(v->palette[i])
	                                           : r->theme[i];
}

uint32_t render_color(const struct render *r, const struct view *v,
                      uint32_t color, int fg) {
	switch (COLOR_KIND(color)) {
	case 2:
		return opaque(color);
	case 1:
		return slot(r, v, (int)(color & 0xFF));
	}
	int s = fg ? PAL_FG : PAL_BG;
	if (v->reverse)
		s = fg ? PAL_BG : PAL_FG;
	return slot(r, v, s);
}

static uint32_t mix(uint32_t a, uint32_t b) {
	uint32_t out = 0xFF000000u;
	for (int sh = 0; sh < 24; sh += 8)
		out |= ((a >> sh & 0xFF) + (b >> sh & 0xFF)) / 2 << sh;
	return out;
}

static void colors(const struct render *r, const struct view *v,
                   const struct cell *c, uint32_t *fg, uint32_t *bg) {
	*fg = render_color(r, v, c->fg, 1);
	*bg = render_color(r, v, c->bg, 0);
	if (c->attr & ATTR_INVERSE) {
		uint32_t t = *fg;
		*fg = *bg;
		*bg = t;
	}
	if (c->attr & ATTR_DIM)
		*fg = mix(*fg, *bg);
	if (c->attr & ATTR_HIDDEN)
		*fg = *bg;
}

static size_t utf8(char *p, uint32_t cp) {
	if (cp < 0x80) {
		p[0] = (char)cp;
		return 1;
	}
	if (cp < 0x800) {
		p[0] = (char)(0xC0 | cp >> 6);
		p[1] = (char)(0x80 | (cp & 0x3F));
		return 2;
	}
	if (cp < 0x10000) {
		p[0] = (char)(0xE0 | cp >> 12);
		p[1] = (char)(0x80 | (cp >> 6 & 0x3F));
		p[2] = (char)(0x80 | (cp & 0x3F));
		return 3;
	}
	p[0] = (char)(0xF0 | cp >> 18);
	p[1] = (char)(0x80 | (cp >> 12 & 0x3F));
	p[2] = (char)(0x80 | (cp >> 6 & 0x3F));
	p[3] = (char)(0x80 | (cp & 0x3F));
	return 4;
}

static int shown_cols(const struct render *r, const struct view *v) {
	return r->clip_cols > 0 && r->clip_cols < v->cols ? r->clip_cols : v->cols;
}

static struct tdraw_font *font_of(const struct render *r,
                                  const struct cell *c) {
	return (c->attr & ATTR_BOLD) && r->bold ? r->bold : r->font;
}

static int is_block(uint32_t cp) {
	return cp >= 0x2580 && cp <= 0x259F && (cp < 0x2591 || cp > 0x2593);
}

static int part(int whole, int eighths) {
	int n = (whole * eighths + 4) / 8;
	return n > 0 ? n : 1;
}

static int block(struct tdraw_canvas *c, uint32_t cp, int px, int py, int w,
                 int h, uint32_t col) {
	static const uint8_t quads[] = {4, 8, 1, 13, 9, 7, 11, 2, 6, 14};
	int hw = w / 2, hh = h / 2;
	if (cp >= 0x2581 && cp <= 0x2588) {
		int bh = part(h, (int)(cp - 0x2580));
		tdraw_fill(c, px, py + h - bh, w, bh, col);
	} else if (cp >= 0x2589 && cp <= 0x258F) {
		tdraw_fill(c, px, py, part(w, (int)(0x2590 - cp)), h, col);
	} else if (cp == 0x2580) {
		tdraw_fill(c, px, py, w, hh, col);
	} else if (cp == 0x2590) {
		tdraw_fill(c, px + hw, py, w - hw, h, col);
	} else if (cp == 0x2594) {
		tdraw_fill(c, px, py, w, part(h, 1), col);
	} else if (cp == 0x2595) {
		int bw = part(w, 1);
		tdraw_fill(c, px + w - bw, py, bw, h, col);
	} else if (cp >= 0x2596 && cp <= 0x259F) {
		unsigned q = quads[cp - 0x2596];
		if (q & 1)
			tdraw_fill(c, px, py, hw, hh, col);
		if (q & 2)
			tdraw_fill(c, px + hw, py, w - hw, hh, col);
		if (q & 4)
			tdraw_fill(c, px, py + hh, hw, h - hh, col);
		if (q & 8)
			tdraw_fill(c, px + hw, py + hh, w - hw, h - hh, col);
	} else {
		return 0;
	}
	return 1;
}

static void glyph(struct render *r, struct tdraw_canvas *c,
                  const struct cell *cl, int px, int py, uint32_t color) {
	char b[4];
	struct tdraw_font *f = font_of(r, cl);
	int w = (cl->attr & ATTR_WIDE) ? 2 * r->cw : r->cw;
	if (!block(c, cl->cp, px, py, w, r->ch, color))
		tdraw_text(c, f, px, py, b, utf8(b, cl->cp), color);
	for (int i = 0; i < CELL_COMB && cl->comb[i]; i++)
		tdraw_text(c, f, px, py, b, utf8(b, cl->comb[i]), color);
}

static void decorate(struct render *r, struct tdraw_canvas *c,
                     const struct cell *cl, int px, int py, uint32_t fg,
                     const struct view *v) {
	int t = r->ch / 16 > 0 ? r->ch / 16 : 1;
	int w = (cl->attr & ATTR_WIDE) ? 2 * r->cw : r->cw;
	unsigned ul = (cl->attr & ATTR_UL_MASK) >> ATTR_UL_SHIFT;
	if (ul) {
		uint32_t col = cl->ul ? render_color(r, v, cl->ul, 1) : fg;
		int uy = py + r->ascent + t;
		if (uy + 3 * t > py + r->ch)
			uy = py + r->ch - 3 * t;
		switch (ul) {
		case UL_DOUBLE:
			tdraw_fill(c, px, uy, w, t, col);
			tdraw_fill(c, px, uy + 2 * t, w, t, col);
			break;
		case UL_CURLY: {
			float xy[2 * 5];
			for (int i = 0; i < 5; i++) {
				xy[2 * i] = (float)px + (float)w * (float)i / 4.0f;
				xy[2 * i + 1] =
				    (float)uy + (i % 2 ? 2.0f * (float)t : 0.0f) + 0.5f;
			}
			struct tdraw_pen pen = {col, (float)t, 1};
			tdraw_polyline(c, xy, 5, &pen);
			break;
		}
		case UL_DOTTED:
			for (int x = 0; x < w; x += 2 * t)
				tdraw_fill(c, px + x, uy, t, t, col);
			break;
		case UL_DASHED:
			for (int x = 0; x < w; x += r->cw)
				tdraw_fill(c, px + x, uy, (r->cw + 1) / 2, t, col);
			break;
		default:
			tdraw_fill(c, px, uy, w, t, col);
		}
	}
	if (cl->attr & ATTR_STRIKE)
		tdraw_fill(c, px, py + r->ascent - r->ascent / 3, w, t, fg);
	if (cl->attr & ATTR_OVERLINE)
		tdraw_fill(c, px, py, w, t, fg);
}

static uint32_t back(const struct render *r, const struct view *v,
                     const struct cell *c, int i) {
	uint32_t fg, bg;
	if (i >= v->sel_from && i < v->sel_to)
		return r->selection;
	colors(r, v, c, &fg, &bg);
	return bg;
}

static int ly_digit(int c) {
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static uint32_t layer_color(const struct render *r, const char *p, size_t n) {
	if (n == 7 || n == 9) {
		uint32_t v = 0;
		int ok = p[0] == '#';
		for (size_t i = 1; ok && i < n; i++) {
			int d = ly_digit(p[i]);
			ok = d >= 0;
			v = v << 4 | (uint32_t)(d < 0 ? 0 : d);
		}
		if (ok)
			return n == 7 ? opaque(v) : (v & 0xFF) << 24 | v >> 8;
	}
	if (n > 5 && n <= 7 && !memcmp(p, "color", 5)) {
		int i = 0;
		for (size_t k = 5; k < n && i >= 0; k++)
			i = p[k] >= '0' && p[k] <= '9' ? i * 10 + (p[k] - '0') : -1;
		if (i >= 0 && i < 16)
			return r->theme[i];
	}
	for (int i = 0; i < NAMED_COLORS; i++)
		if (strlen(named_keys[i]) == n && !memcmp(named_keys[i], p, n))
			return r->named[i];
	return r->theme[PAL_FG];
}

static struct tdraw_font *small_font(struct render *r, int px) {
	if (px < 6)
		px = 6;
	if (px > TDRAW_FONT_SIZE_MAX)
		px = TDRAW_FONT_SIZE_MAX;
	for (int i = 0; i < SMALL_FONTS; i++)
		if (r->small[i].f && r->small[i].px == px)
			return r->small[i].f;
	const char *err;
	struct tdraw_font *f = tdraw_font_open("ui", px, &err);
	if (!f)
		return NULL;
	tdraw_font_free(r->small[SMALL_FONTS - 1].f);
	memmove(&r->small[1], &r->small[0],
	        (SMALL_FONTS - 1) * sizeof(r->small[0]));
	r->small[0].px = px, r->small[0].f = f;
	return f;
}

static int in_pool(const struct shm_layers *ly, uint16_t off, uint16_t len) {
	return (size_t)off + len <= ly->pool;
}

static void layer_rect(struct render *r, struct tdraw_canvas *c,
                       const struct shm_layers *ly, const struct shape *s,
                       int py) {
	int x0 = r->ox + pics_px(s->x, r->cw), y0 = r->oy + pics_px(s->y, r->ch);
	int x1 = r->ox + pics_px(s->x + s->w, r->cw);
	int y1 = r->oy + pics_px(s->y + s->h, r->ch);
	float rad = (float)pics_px(s->radius, r->cw);
	if (y1 <= py || y0 >= py + r->ch || x1 <= x0 || y1 <= y0)
		return;
	if (s->fill_len && in_pool(ly, s->fill, s->fill_len)) {
		struct tdraw_pen p = {layer_color(r, ly->text + s->fill, s->fill_len),
		                      0, !s->pixel};
		tdraw_rect(c, (float)x0, (float)y0, (float)(x1 - x0), (float)(y1 - y0),
		           rad, &p);
	}
	if (s->line_len && in_pool(ly, s->line, s->line_len)) {
		float lw = (float)s->line_px, half = lw / 2.0f;
		struct tdraw_pen p = {layer_color(r, ly->text + s->line, s->line_len),
		                      lw, !s->pixel};
		tdraw_rect(c, (float)x0 + half, (float)y0 + half, (float)(x1 - x0) - lw,
		           (float)(y1 - y0) - lw, rad > half ? rad - half : 0.0f, &p);
	}
}

static void layer_text(struct render *r, struct tdraw_canvas *c,
                       const struct shm_layers *ly, const struct shape *s,
                       int py) {
	if (!s->text_len || !in_pool(ly, s->text, s->text_len) ||
	    !in_pool(ly, s->fill, s->fill_len))
		return;
	struct tdraw_font *f = small_font(r, pics_px(s->size, r->ch));
	if (!f)
		return;
	struct tdraw_font_metrics m;
	tdraw_font_metrics(f, &m);
	const char *t = ly->text + s->text;
	int w = tdraw_text_width(f, t, s->text_len);
	int x = r->ox + pics_px(s->x, r->cw), y = r->oy + pics_px(s->y, r->ch);
	x -= s->align == ALIGN_CENTER ? w / 2 : s->align == ALIGN_END ? w : 0;
	y -= s->valign == ALIGN_CENTER ? m.height / 2
	     : s->valign == ALIGN_END  ? m.height
	                               : 0;
	if (y + m.height <= py || y >= py + r->ch)
		return;
	tdraw_text(c, f, x, y, t, s->text_len,
	           layer_color(r, ly->text + s->fill, s->fill_len));
}

static uint32_t pic_color(const struct render *r, const struct view *v,
                          const struct pic *p, const struct img_color *c) {
	uint32_t argb =
	    0xFF000000u | (uint32_t)c->r << 16 | (uint32_t)c->g << 8 | c->b;
	if (c->kind == IMG_TERMINAL && c->ref < 256)
		argb = slot(r, v, c->ref);
	else if (c->kind == IMG_NAMED && c->ref < p->h.names_len && r->tm)
		argb = tdraw_theme_color(
		    r->tm, (const char *)p->map + p->l.names + c->ref, argb);
	uint32_t a = ((argb >> 24) * c->alpha + 127) / 255;
	return a << 24 | ((argb >> 16 & 0xFF) * a + 127) / 255 << 16 |
	       ((argb >> 8 & 0xFF) * a + 127) / 255 << 8 |
	       ((argb & 0xFF) * a + 127) / 255;
}

static int max3(int a, int b, int c) {
	return a > b ? (a > c ? a : c) : (b > c ? b : c);
}

static int min3(int a, int b, int c) {
	return a < b ? (a < c ? a : c) : (b < c ? b : c);
}

static int layer_draw(struct render *r, struct tdraw_canvas *c,
                      const struct view *v, const struct shm_layers *ly,
                      const struct shape *s, int py, int cx1) {
	struct pic *p;
	struct pic_box b;
	if (!v->pics)
		return 0;
	long plane = pics_frame(v->pics, ly, s, &p);
	if (plane < 0)
		return 0;
	pics_box(p, s, r->cw, r->ch, &b);
	int bx = r->ox + b.x, by = r->oy + b.y;
	int ix = r->ox + b.ix, iy = r->oy + b.iy;
	int vx0 = max3(bx, ix, r->ox), vx1 = min3(bx + b.w, ix + b.iw, cx1);
	int vy0 = max3(by, iy, py), vy1 = min3(by + b.h, iy + b.ih, py + r->ch);
	if (b.iw < 1 || vx1 <= vx0 || vy1 <= vy0)
		return 0;
	uint32_t colors[IMG_PALETTE] = {0};
	if (p->h.kind != IMG_PIXELS) {
		const struct img_color *pal = pics_palette(p, plane);
		for (uint32_t e = 0; e < p->h.npal; e++)
			colors[e] = pic_color(r, v, p, &pal[e]);
	}
	const uint32_t *px = pics_argb(p, plane, colors, 255 - s->fade);
	int W = p->h.w, H = p->h.h;
	if (!px)
		return 0;
	tdraw_clip(c, vx0, vy0, vx1 - vx0, vy1 - vy0);
	if (s->scale >= LAYER_UNIT) {
		int k = s->scale / LAYER_UNIT;
		int sx0 = (vx0 - ix) / k, sx1 = (vx1 - ix + k - 1) / k;
		int sy0 = (vy0 - iy) / k, sy1 = (vy1 - iy + k - 1) / k;
		tdraw_pixels(c, px + (size_t)sy0 * (size_t)W + (size_t)sx0, sx1 - sx0,
		             sy1 - sy0, W * 4, ix + sx0 * k, iy + sy0 * k,
		             (sx1 - sx0) * k, (sy1 - sy0) * k, 0);
	} else
		tdraw_pixels(c, px, W, H, W * 4, ix, iy, b.iw, b.ih,
		             p->h.kind == IMG_PIXELS && (b.iw != W || b.ih != H));
	return 1;
}

static void paint_layers(struct render *r, struct tdraw_canvas *c,
                         const struct view *v, int y, int above) {
	const struct shm_layers *ly = v->layers;
	if (!ly || !ly->n || ly->n > SHM_SHAPES || ly->pool > SHM_POOL)
		return;
	int py = r->oy + y * r->ch, clipped = 0;
	int cx1 = r->ox + shown_cols(r, v) * r->cw;
	for (int i = 0; i < ly->n; i++) {
		const struct shape *s = &ly->s[i];
		if (s->above != above)
			continue;
		if (!clipped) {
			tdraw_clip(c, r->ox, py, cx1 - r->ox, r->ch);
			clipped = 1;
		}
		if (s->kind == SHAPE_RECT)
			layer_rect(r, c, ly, s, py);
		else if (s->kind == SHAPE_TEXT)
			layer_text(r, c, ly, s, py);
		else if (s->kind == SHAPE_DRAW && layer_draw(r, c, v, ly, s, py, cx1))
			tdraw_clip(c, r->ox, py, cx1 - r->ox, r->ch);
	}
	if (clipped)
		tdraw_unclip(c);
}

void render_row(struct render *r, struct tdraw_canvas *c, const struct view *v,
                int y) {
	const struct cell *row = v->cells + (size_t)v->map[y] * v->cols;
	int py = r->oy + y * r->ch, at = y * v->cols, cols = shown_cols(r, v);
	uint32_t fg, bg, fg2, bg2;

	for (int x = 0; x < cols;) {
		bg = back(r, v, &row[x], at + x);
		int k = x + 1;
		while (k < cols) {
			bg2 = back(r, v, &row[k], at + k);
			if (bg2 != bg)
				break;
			k++;
		}
		tdraw_fill(c, r->ox + x * r->cw, py, (k - x) * r->cw, r->ch, bg);
		x = k;
	}
	paint_layers(r, c, v, y, 0);

	char buf[1024];
	for (int x = 0; x < cols;) {
		const struct cell *cl = &row[x];
		if (!cl->cp || (cl->attr & (ATTR_WIDE_TAIL | ATTR_HIDDEN))) {
			x++;
			continue;
		}
		colors(r, v, cl, &fg, &bg);
		if ((cl->attr & ATTR_WIDE) || cl->comb[0] || is_block(cl->cp)) {
			int span = (cl->attr & ATTR_WIDE) ? 2 : 1;
			if (x + span <= cols)
				glyph(r, c, cl, r->ox + x * r->cw, py, fg);
			x += span;
			continue;
		}
		struct tdraw_font *f = font_of(r, cl);
		int start = x;
		size_t n = 0;
		while (x < cols && n + 4 <= sizeof(buf)) {
			const struct cell *d = &row[x];
			if (!d->cp || d->comb[0] || is_block(d->cp) ||
			    (d->attr & (ATTR_WIDE | ATTR_WIDE_TAIL | ATTR_HIDDEN)) ||
			    font_of(r, d) != f)
				break;
			colors(r, v, d, &fg2, &bg2);
			if (fg2 != fg)
				break;
			n += utf8(buf + n, d->cp);
			x++;
		}
		tdraw_text(c, f, r->ox + start * r->cw, py, buf, n, fg);
	}

	for (int x = 0; x < cols; x++) {
		const struct cell *cl = &row[x];
		int link = at + x >= v->link_from && at + x < v->link_to;
		if ((!link &&
		     !(cl->attr & (ATTR_UL_MASK | ATTR_STRIKE | ATTR_OVERLINE))) ||
		    (cl->attr & ATTR_WIDE_TAIL) ||
		    ((cl->attr & ATTR_WIDE) && x + 1 >= cols))
			continue;
		struct cell u = *cl;
		if (link && !(u.attr & ATTR_UL_MASK))
			u.attr |= UL_SINGLE << ATTR_UL_SHIFT, u.ul = 0;
		colors(r, v, cl, &fg, &bg);
		decorate(r, c, &u, r->ox + x * r->cw, py, fg, v);
	}
	paint_layers(r, c, v, y, 1);
}

void render_cursor(struct render *r, struct tdraw_canvas *c,
                   const struct view *v, int focused, int lit) {
	if (!v->cursor_visible || (v->cursor_blink && focused && !lit))
		return;
	int x = v->x, y = v->y;
	if (x < 0 || x >= shown_cols(r, v) || y < 0 || y >= v->rows)
		return;
	const struct cell *row = v->cells + (size_t)v->map[y] * v->cols;
	if ((row[x].attr & ATTR_WIDE_TAIL) && x > 0)
		x--;
	const struct cell *cl = &row[x];
	int w = (cl->attr & ATTR_WIDE) ? 2 * r->cw : r->cw;
	int px = r->ox + x * r->cw, py = r->oy + y * r->ch;
	int t = r->ch / 16 > 0 ? r->ch / 16 : 1;
	uint32_t color = slot(r, v, PAL_CURSOR);
	int shape = v->cursor_shape != CURSOR_DEFAULT ? (int)v->cursor_shape
	            : r->cursor                       ? r->cursor
	                                              : CURSOR_BAR;

	switch (shape) {
	case CURSOR_BLOCK:
		if (!focused) {
			struct tdraw_pen pen = {color, 1.0f, 0};
			tdraw_rect(c, (float)px + 0.5f, (float)py + 0.5f, (float)w - 1.0f,
			           (float)r->ch - 1.0f, 0.0f, &pen);
			break;
		}
		tdraw_fill(c, px, py, w, r->ch, color);
		if (cl->cp && !(cl->attr & ATTR_HIDDEN)) {
			uint32_t fg, bg;
			colors(r, v, cl, &fg, &bg);
			glyph(r, c, cl, px, py, bg);
		}
		break;
	case CURSOR_UNDERLINE:
		tdraw_fill(c, px, py + r->ch - 2 * t, w, 2 * t, color);
		break;
	default:
		tdraw_fill(c, px, py, r->cw / 8 > 0 ? r->cw / 8 : 1, r->ch, color);
	}
}
