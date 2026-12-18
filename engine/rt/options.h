/* options.h - the options of the program (options.def): where each stands now. Holds no game data. */
#ifndef ENG_OPTIONS_H
#define ENG_OPTIONS_H
#include <stdio.h>

enum {
#define OPT(id, key, type, low, high, classic, enhanced, touches, help) OPT_##id,
#include "options.def"
  OPT_COUNT
};

int opt_i(int id);                   /* a number; a FLAG as 0 or 1, a WORD as its place among its words */
double opt_f(int id);
const char *opt_s(int id);           /* as text; "" when there is none, never NULL */
int opt_given(int id);               /* 0 nobody said it, 1 the file, 2 the command line */

/* once, at the start: the file, then the command line, then opt_settle. What cannot be used is said on stderr, with its line and the nearest name */
int opt_file(const char *path);      /* "key = value" lines, '#' begins a comment except inside quotes; 0 ok, -1 no such file */
void opt_args(int argc, char **argv);   /* the first of two that name the same option counts; in a file the last */
void opt_settle(void);               /* the mode's column, then what was said */
extern int opt_quiet;                /* 1: nothing is said (a look at what the file names) */
int opt_set(int id, const char *value);   /* later (checks); 0 ok, -1 not a value of it (nothing changed) */

/* the mode that runs. touched: something else than options changed the game (packs in classic) */
const char *opt_mode(int touched);
size_t opt_text(char *to, size_t room, int touched);   /* the same without a file or memory asked for (report.c); how long it is */
void opt_say(FILE *f, int touched);  /* one line: the mode and what differs from it */
void opt_help(FILE *f);
void opt_table(FILE *f);             /* --options */
#endif
