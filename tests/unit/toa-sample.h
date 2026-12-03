#ifndef FROST_TOA_SAMPLE_H
#define FROST_TOA_SAMPLE_H

#include <stdio.h>
#include <tundra/toa.h>

static const char toa_sample[] = "size = 4 2\n"
                                 "\n"
                                 "palette {\n"
                                 "\t. = clear\n"
                                 "\tk = 3366cc\n"
                                 "\ta = accent ff9900\n"
                                 "}\n"
                                 "\n"
                                 "base {\n"
                                 "\trow = k..a\n"
                                 "\trow = .kk.\n"
                                 "}\n"
                                 "\n"
                                 "anim {\n"
                                 "\tname = blink\n"
                                 "\tloop = yes\n"
                                 "}\n"
                                 "\n"
                                 "frame {\n"
                                 "\tms = 100\n"
                                 "}\n"
                                 "\n"
                                 "frame {\n"
                                 "\tms = 50\n"
                                 "\tset = k ff0000\n"
                                 "}\n";

static void *toa_none(void *ctx, const char *path, size_t *len) {
	(void)ctx, (void)path, (void)len;
	return NULL;
}

static void *toa_make(size_t *len) {
	void *toa;
	char err[TTOA_ERR_MAX];
	if (ttoa_compile(toa_sample, sizeof(toa_sample) - 1, toa_none, NULL, &toa,
	                 len, err) < 0) {
		printf("# %s\n", err);
		return NULL;
	}
	return toa;
}

#endif
