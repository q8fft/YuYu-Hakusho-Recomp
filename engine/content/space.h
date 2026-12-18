/* space.h - content memory: where the engine's own content stands beside the game's data, in the form the game's logic
 * reads. The logic names data by 24-bit addresses; the original leaves these free, and they belong to content:
 *   - banks $C0-$FD: $2000-$FFFF (57,344 bytes each). While a scene plays whose header stands in one, it shows the work memory at
 *     $0000-$1FFF, as the program's banks do, and may show an original bank in its upper half (space_alias); everywhere else and at any
 *     other time such a bank is what it is without packs;
 *   - $2000-$7FFF of the program's banks ($80-$BF), for tables that hold 16-bit pointers (space_low);
 *   - addresses from $10400000 (beyond 24 bits): the per-fighter tables with rows for new fighters (tables.def).
 * Without content no table is moved and nothing here is ever read. Holds no game data. */
#ifndef YYH_SPACE_H
#define YYH_SPACE_H
#include <stddef.h>
#include "game_rt.h"

enum { SPACE_SLOTS = 10, SLOT_BANKS = 5, SPACE_FIRST = 0xC0, SPACE_SHARED = 0xF2, SPACE_LAST = 0xFD };
/* a place to put data one after another: banks first..last, each from $2000 */
typedef struct { int first, last, bank; u32 at; int full; } Space;

void space_clear(void);                       /* no content: the game's own tables, every bank empty */
void space_tables(int rows);                  /* moves the per-fighter tables; `rows` rows for fighters from FIGHTER_NEW */
u8 *space_row(int table, int number);         /* the row of fighter (or list entry) `number`, an even number; writable */
int space_row_size(int table);
Space space_banks(int first, int last);       /* empties them and gives them out again */
u32 space_put(Space *s, const void *p, size_t n);   /* n bytes in one bank (NULL: zeros); their address, 0: no room */
u32 space_low(int bank, const void *p, size_t n);   /* in $2000-$7FFF of a program bank */
u8 *space_place(u32 a, size_t n);             /* n bytes at a place of a content bank that is given out already, NULL: not content */
u8 *space_at(u32 a);                          /* the bytes behind a content address, NULL: not content */
void space_alias(int bank, int rom_bank);     /* the bank's upper half shows this original bank */
u8 space_read(u32 a, int *ok);                /* for mem8_far / set8_far */
int space_write(u32 a, u8 v);
enum { FIGHTER_NEW = 64 };                    /* the first new fighter's number (2 per fighter; the original's: 0-54) */
#endif
