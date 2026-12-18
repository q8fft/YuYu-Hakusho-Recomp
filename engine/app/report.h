/* report.h - what is written down when something goes wrong: a fault anywhere in the program, a step of the game that does not end.
 * On stderr, and in the delivered program as a file of its own beside its log. Nothing of it is sent anywhere, and it holds nothing of
 * the cartridge and no names of folders. Holds no game data. */
#ifndef YYH_REPORT_H
#define YYH_REPORT_H
#include <stddef.h>
#include <stdint.h>

/* from here on faults are written down. folder: where the files go, NULL: stderr only; program: its version, one line. On the game's thread */
void report_open(const char *folder, const char *program);
/* around each step of the game: one that takes longer than 2 seconds is reported while it lasts, and nothing is ended */
void report_step_begin(uint32_t at);          /* at: the number by which --input names the pads it is given */
void report_step_end(void);
void report_write(const char *what);          /* now: the game stopped by itself (game_fault_text) */
const char *report_file(void);                /* the last one's name, "" when there is none */
extern void (*report_crashed)(void);          /* called once the report of a fault is written, before the program ends; its window is dead by then */
extern const char *(*report_name)(const void *at, size_t *off);   /* a place in the game's logic by its name, NULL: not there (logic_load.c) */
#endif
