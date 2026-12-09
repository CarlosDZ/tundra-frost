#ifndef FROST_PASTE_H
#define FROST_PASTE_H

#include <stddef.h>

#define PASTE_WRAP 12

size_t paste_filter(const char *in, size_t n, int bracketed, char *out);

#endif
