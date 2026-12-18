/* lz.c - lz.h. A flag byte, lowest bit first, its highest set bit ends it (7 items at most); 0 ends the stream. Bit 1:
 * one byte; bit 0: COUNT (0: 256), OFF: copy from 256 - OFF bytes back. Holds no game data. */
#include "lz.h"

#include <string.h>

size_t lz_unpack(u32 a, u8 *out, size_t cap) {
  size_t n = 0;
  for (;;) {
    unsigned f = mem8(a++);
    if (!f) return n;
    for (; f > 1; f >>= 1) {
      if (f & 1) { if (n >= cap) return n; out[n++] = mem8(a++); continue; }
      unsigned c = mem8(a++);
      const unsigned back = 256u - mem8(a++);
      if (!c) c = 256;
      for (; c; c--, n++) { if (n >= cap) return n; out[n] = n >= back ? out[n - back] : 0; }
    }
  }
}

size_t lz_pack(const u8 *in, size_t n, u8 *out, size_t cap) {
  size_t o = 0, flag = 0;
  int item = 7;
  for (size_t i = 0; i < n;) {
    size_t best = 0, off = 0;
    for (size_t b = 1; b <= 256 && b <= i; b++) {
      size_t k = 0;
      while (k < 256 && i + k < n && in[i + k] == in[i + k - b]) k++;
      if (k > best) { best = k; off = b; if (k == 256) break; }
    }
    if (item == 7) { if (o + 16 > cap) return 0; flag = o++; out[flag] = 0; item = 0; }
    if (best >= 3) { out[o++] = (u8)best; out[o++] = (u8)(256 - off); i += best; }
    else { out[flag] |= (u8)(1u << item); out[o++] = in[i++]; }
    item++;
    if (item == 7 || i >= n) out[flag] |= (u8)(1u << item);
  }
  if (o + 1 > cap) return 0;
  out[o++] = 0;
  return o;
}
