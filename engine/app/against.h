/* against.h - developer switches that hold the running program against a recorded log of the original (used during development). Nothing
 * here runs unless its switch is given. Holds no game data. */
#ifndef YYH_AGAINST_H
#define YYH_AGAINST_H
#include <stdint.h>

/* log: a tick log ("T tick frame pads S", "W addressvalue ..."); out: what differed after each tick, one line "tick frames count
 * address:ours/log ..."; leave: ranges no tick defines, "0E,60-65"; step: every tick starts from the log's state of the tick before
 * (one tick is judged at a time), 0: the program runs on from its own; late: a file of lines "TICK PAD0 PAD1 N", or NULL: in that tick the
 * fighters from the Nth on (0 or 1) find these pads, as if the console's frame interrupt had read them after the tick began (it does when a tick takes several
 * frames). 0 ok */
int against_open(const char *log, const char *out, const char *leave, const char *late, int step);
void against_tick(uint32_t tick, long long shown);   /* shown: the number of the frame it began in, -1: not known (pace = fast) */                /* after each tick */
void against_resumed(void);                      /* the program has just loaded a state: the log is held from its next tick on */
int against_close(void);                         /* 0: the log was held to its end */
int rows_open(const char *path);                 /* per tick: tick, width, a weighted sum of each of the 224 rows */
void rows_tick(uint32_t tick);
void rows_close(void);
int states_open(const char *path);               /* per tick a line "tick ram video memory": sums of the work RAM, of the picture's whole state, and of
                                                  its tile memory, colours and sprite list alone (the same in every version of the engine) */
void states_tick(uint32_t tick);
void states_close(void);
void memory_dump(uint32_t tick, const char *what); /* what: "TICK:FILE": after that tick tile memory (65,536 bytes), colours (512), sprite list
                                                     (544) into FILE, the shape of the reference's own dump (YYH_TICK_DUMP) */
/* every read and write where the game has nothing, a line "tick r|w address"; a read gives value (0: as always) */
int strays_open(const char *path, int value);
void strays_close(void);
/* every command to the sound side, "tick channel value"; sound data loaded: "tick -1 address" */
int sounds_open(const char *path);
void sounds_close(void);
#endif
