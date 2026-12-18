/* game_mem.h - the game's memory as its logic sees it: 128 KiB of work memory, and the player's ROM file as read-only
 * data. Content added by the engine lives in the engine's own structures, not here. Holds no game data. */
#ifndef GAME_MEM_H
#define GAME_MEM_H
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;

extern u8 game_ram[0x20000];
extern const u8 *game_bank[256];                  /* the upper half of each data bank (32 KiB), NULL: nothing there */
typedef struct __attribute__((packed, may_alias)) { u16 v; } GameWord;

#define B(o) game_ram[(u32)(o)]
#define W(o) (((GameWord *)(game_ram + (u32)(o)))->v)
#define P(o) ((u32)W(o) | (u32)B((o) + 2) << 16)

u8 mem8_far(u32 a);
void set8_far(u32 a, u8 v);
static inline u8 *mem_ram(u32 a) {                 /* a data address inside work memory, else NULL */
  if ((a & 0x40E000) == 0) return game_ram + (a & 0x1FFF);
  if ((a & 0xFE0000) == 0x7E0000) return game_ram + (a & 0x1FFFF);
  return 0;
}
static inline u8 mem8(u32 a) {
  const u8 *p = mem_ram(a);
  if (p) return *p;
  if ((a & 0x8000) && a < 0x1000000) { const u8 *b = game_bank[a >> 16]; if (b) return b[a & 0x7FFF]; }
  return mem8_far(a);
}
static inline u16 mem16(u32 a) { return (u16)(mem8(a) | mem8(a + 1) << 8); }
static inline u32 mem24(u32 a) { return (u32)mem16(a) | (u32)mem8(a + 2) << 16; }
static inline void set8(u32 a, u8 v) {
  u8 *p = mem_ram(a);
  if (p) *p = v; else set8_far(a, v);
}
static inline void set16(u32 a, u16 v) { set8(a, (u8)v); set8(a + 1, (u8)(v >> 8)); }
#define data8 mem8
#define data16 mem16

/* a fighter's record: base $1000 in work memory, i the record (0 or $180 in the original battles), off the field */
static inline u8 REC8(u32 i, u32 off) { return mem8(0x801000u + off + i); }
static inline u16 REC16(u32 i, u32 off) { return mem16(0x801000u + off + i); }
static inline void SET_REC8(u32 i, u32 off, u8 v) { set8(0x801000u + off + i, v); }
static inline void SET_REC16(u32 i, u32 off, u16 v) { set16(0x801000u + off + i, v); }

static inline u16 div16(u16 a, u8 b) { return b ? (u16)(a / b) : 0xFFFF; }
static inline u16 mod16(u16 a, u8 b) { return b ? (u16)(a % b) : a; }
#endif
