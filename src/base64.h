#ifndef FROST_BASE64_H
#define FROST_BASE64_H

#include <stddef.h>

long base64_decode(const char *in, size_t n, char *out);

#endif
