#ifndef FROST_UNPACK_H
#define FROST_UNPACK_H

#include <stddef.h>
#include <stdint.h>

uint8_t *unpack(const uint8_t *data, size_t len, uint32_t serial, size_t *size);

#endif
