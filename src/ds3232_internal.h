#ifndef DS3232_INTERNAL_H
#define DS3232_INTERNAL_H

// Internal API for ds3232. Not for application code — subject to change without
// notice. Included only by src/ds3232.c and tests/test_ds3232.c.

#include <stdint.h>

// Pack a 0..99 decimal value into packed BCD. Values above 99 saturate at 0x99
// in the caller; the helper itself is cheap and does no bounds check.
uint8_t ds3232_bcd_encode(uint8_t value);

// Unpack a packed-BCD byte to a 0..99 decimal value. Garbage in → garbage out;
// the helper does not validate the two nibbles.
uint8_t ds3232_bcd_decode(uint8_t bcd);

#endif
