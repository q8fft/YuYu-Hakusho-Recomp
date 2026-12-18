/* lz.h - the packing of the original's picture streams. Holds no game data. */
#ifndef YYH_LZ_H
#define YYH_LZ_H
#include <stddef.h>
#include "game_mem.h"
size_t lz_unpack(u32 from, u8 *out, size_t cap);          /* a stream of the game's memory; the bytes written */
size_t lz_pack(const u8 *in, size_t n, u8 *out, size_t cap);   /* 0: does not fit */
#endif
