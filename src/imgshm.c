#include "imgshm.h"

#include <string.h>

static uint64_t up8(uint64_t n) { return (n + 7) & ~(uint64_t)7; }

int img_layout(const struct img_head *h, struct img_layout *l) {
	if (h->magic != IMG_MAGIC || h->w < 1 || h->h < 1 || h->w > IMG_SIDE_MAX ||
	    h->h > IMG_SIDE_MAX || h->nframes < 1 || h->nframes > IMG_FRAMES_MAX)
		return -1;
	if (h->kind == IMG_PIXELS &&
	    (h->nframes != 1 || h->nanims || h->names_len || h->npal))
		return -1;
	if (h->kind != IMG_PIXELS &&
	    (h->w > IMG_INDEX_SIDE_MAX || h->h > IMG_INDEX_SIDE_MAX ||
	     h->npal < 1 || h->npal > IMG_PALETTE))
		return -1;
	if (h->kind == IMG_CANVAS &&
	    (h->nframes != 1 || h->nanims || h->names_len != IMG_CANVAS_NAMES ||
	     h->npal != IMG_PALETTE))
		return -1;
	if (h->kind != IMG_PIXELS && h->kind != IMG_INDEX && h->kind != IMG_CANVAS)
		return -1;
	if (h->names_len > 65535 || h->nanims > 255)
		return -1;
	uint64_t index = h->kind != IMG_PIXELS;
	uint64_t plane = (uint64_t)h->w * h->h * (index ? 1 : 4);
	uint64_t at = up8(sizeof(struct img_head));
	l->anims = (size_t)at;
	at = up8(at + (uint64_t)h->nanims * sizeof(struct img_anim));
	l->durations = (size_t)at;
	at = up8(at + (uint64_t)h->nframes * 4);
	l->palettes = (size_t)at;
	at = up8(at + index * h->nframes * IMG_PALETTE * sizeof(struct img_color));
	l->names = (size_t)at;
	at = up8(at + h->names_len);
	l->planes = (size_t)at;
	l->plane = (size_t)plane;
	at += plane * h->nframes;
	if (at > IMG_BYTES_MAX)
		return -1;
	l->size = (size_t)at;
	return 0;
}

int img_check(const uint8_t *p, size_t size, struct img_head *h,
              struct img_layout *l) {
	if (size < sizeof(*h))
		return -1;
	memcpy(h, p, sizeof(*h));
	if (img_layout(h, l) < 0 || l->size > size)
		return -1;
	if (h->names_len && p[l->names + h->names_len - 1])
		return -1;
	for (int i = 0; i < h->nanims; i++) {
		struct img_anim a;
		memcpy(&a, p + l->anims + (size_t)i * sizeof(a), sizeof(a));
		if (!memchr(a.name, 0, sizeof(a.name)) || a.n < 1 ||
		    a.first >= h->nframes || a.n > h->nframes - a.first)
			return -1;
	}
	return 0;
}

size_t img_edit_len(const struct img_edit *e) {
	size_t n = e->kind == EDIT_ZONE ? (size_t)e->w * e->h
	           : e->kind == EDIT_COLORS
	               ? (size_t)e->w * sizeof(struct img_named)
	               : 0;
	return (size_t)up8(n);
}

int img_canvas(uint16_t w, uint16_t h, uint32_t serial, struct img_head *hd,
               struct img_layout *l) {
	*hd = (struct img_head){IMG_MAGIC, serial, IMG_CANVAS,       w,          h,
	                        0,         1,      IMG_CANVAS_NAMES, IMG_PALETTE};
	return img_layout(hd, l);
}
