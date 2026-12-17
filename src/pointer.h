#ifndef FROST_POINTER_H
#define FROST_POINTER_H

#include <stddef.h>

#define POINTER_SHAPES 34

int pointer_parse(const char *p, size_t n);
const char *pointer_name(int shape);

#endif
