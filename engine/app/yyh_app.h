/* yyh_app.h - the yyh program as a function, so the exe and the host test run the same code. Holds no game data. */
#ifndef YYH_APP_H
#define YYH_APP_H
#include <stdio.h>
#include "eng_host.h"

/* yyh with no more words than it needs: the list is in yyh_app.c (--help). Exit: 0 ok, 2 usage or no ROM named, 3 ROM refused,
 * 4 the game could not start, 5 the host could not, 6 the game stopped with a fault (report on stderr),
 * 7 --against: the log was not held to its end. */
int yyh_run(int argc, char **argv, EngHostStats *stats);
const char *yyh_rom_named(int argc, char **argv);   /* the cartridge file these words or yyh.cfg name, NULL: none; nothing is said and nothing stays set */
int serve_command(const char *line, size_t n, FILE *to);   /* one tool command (yyh_serve.c); 1: "quit" */
extern const char *serve_packs;
extern int serve_inside;          /* 1: a command's files stand in the current folder and nowhere else */
int place_ok(const char *name);   /* a name below a folder that cannot lead anywhere else */
int serve_tick(void);             /* a tick of the game, then the values the inspector holds */
int yyh_serve(void);              /* the engine for tools (yyh_serve.c); called by yyh_run with --serve */
#include <stdint.h>
uint64_t logic_sum(const char *dir);        /* the game's logic made on this computer (logic_load.c): what its files add up to, 0 unreadable */
const void *logic_load(const char *dir, uint64_t whole);   /* NULL: logic_why() */
const char *logic_why(void);
const char *logic_name(const void *at, size_t *off);       /* the routine a place in it belongs to, NULL: it is not there */
extern void (*studio_opened)(const char *url);   /* told the studio's address, once it can be opened */
int yyh_studio(const char *exe, const char *packs, const char *pages, int port, int show);   /* yyh_studio.c: --studio */
#endif
