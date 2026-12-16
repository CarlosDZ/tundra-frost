#ifndef FROST_IMAGES_H
#define FROST_IMAGES_H

#include <stddef.h>
#include <stdint.h>

#define IMAGES_MAX 64
#define IMAGES_BYTES (64u << 20)
#define UPLOADS_MAX 4
#define UPLOADS_BYTES (48u << 20)
#define EDITS_BYTES (4u << 20)

enum { REF_NONE, REF_USED, REF_SHOWN };

struct image {
	uint16_t id;
	uint32_t serial, age;
	size_t bytes;
	int fd;
	uint8_t *canvas;
};

struct upload {
	uint16_t id;
	uint8_t *buf;
	size_t len, cap;
};

struct images_ops {
	int (*make)(void *ctx, const uint8_t *data, size_t len, uint32_t serial,
	            size_t *bytes);
	void (*sent)(void *ctx, uint32_t serial, int fd);
	void (*gone)(void *ctx, uint32_t serial, int fd);
	int (*refs)(void *ctx, uint16_t id);
	void *ctx;
	int (*canvas)(void *ctx, uint32_t serial, const uint8_t *blob, size_t size);
	void (*edits)(void *ctx, const uint8_t *buf, size_t len);
};

struct images {
	struct image im[IMAGES_MAX];
	int n;
	struct upload up[UPLOADS_MAX];
	int nup;
	size_t total, pending;
	uint32_t serial, age;
	struct images_ops ops;
	uint8_t *edit;
	size_t nedit, capedit;
};

int images_apc(struct images *s, const char *str, size_t n);
uint32_t images_serial(const struct images *s, uint16_t id);
void images_resend(struct images *s);
int images_flush(struct images *s);
void images_free(struct images *s);

#endif
