/* ct.h - what the content modules share (content.h is the outside). A fighter or a move of a pack is an entity of the
 * engine: a fighter has its own number and its own row in every table the game keys by fighter; a move has its own
 * command, values, scene, timing, sounds and rules. Holds no game data. */
#ifndef YYH_CT_H
#define YYH_CT_H
#include <stdio.h>
#include "content.h"
#include "er.h"
#include "game_rt.h"
#include "image.h"
#include "pack.h"
#include "space.h"
#include "vid.h"

/* ---- the battle records ------------------------------------------------------------------------------------------------ */
enum { RECS = 2, REC_STEP = 0x180, HP_FULL = 0x6000 };
#define RW(r, off) (*(u16 *)(void *)(game_ram + 0x1000 + (r) * REC_STEP + (off)))
#define RB(r, off) (game_ram[0x1000 + (r) * REC_STEP + (off)])
static inline int rec_of(u16 y) { return y == 0 ? 0 : y == REC_STEP ? 1 : -1; }
enum { R_STATE = 0, R_STEP = 2, R_BLOCK = 0xA, R_SECOND = 0x12, R_COM = 0x10, R_FRESH = 0x16, R_KIND = 0x18, R_NUMBER = 0x1A,
       R_SIDE = 0x1C, R_HP = 0x1E, R_CHARGE = 0x20, R_UP = 0x22, R_DOWN = 0x24, R_PENDING = 0x26, R_DIR = 0x4C, R_POSE = 0x54, R_FRAME = 0x56,
       R_GIVEN = 0x5E, R_PHASE = 0x60, R_CODE = 0x64, R_DOWN2 = 0x74, R_STATS = 0x9E, R_TICKS = 0xB0 };

/* ---- moves --------------------------------------------------------------------------------------------------------------- */
enum { DIRS = 5, BUTTONS = 6, CODES = 20, BLOCK_N = 102 };          /* forward back up down down2; a b x y l r */
typedef struct { u8 b[BLOCK_N]; } Block;
enum { SCENE_STRIKE, SCENE_ARRIVE, SCENE_HIT, SCENE_MISS, SCENE_KINDS };
typedef struct MoveScene {
  const JVal *v;                /* NULL: the original's */
  const Pack *pack;
  u32 header;                   /* the address the game plays it from */
  int length;                   /* ticks */
  int effects;                  /* what of its background's own play goes on: EFFECTS_*, 0: nothing */
  int whose;                    /* the original fighter its background comes from, -1: the move's own */
  struct MoveScene *then;       /* the scene it goes over into, NULL: none */
} MoveScene;
enum { EFFECTS_LAYERS = 1, EFFECTS_SPRITES = 2, EFFECTS_SOUNDS = 4 };   /* its layers and light; its sprites that are nobody's body */
typedef struct Move {
  const Ent *e;                 /* NULL: an original move as it is */
  int who, code;                /* the original move it comes from: variant number, code 0-19 */
  int cls, effect, cost, power, damage, stun;
  MoveScene scene[SCENE_KINDS]; /* the command itself, what it looks like at the other one, and the two outcomes */
  int index;
} Move;
Move *move_get(const char *ref, const Pack *from, int line);        /* "pack:id" or "@N/down.b"; NULL with a message */
Move *move_orig(int who, int code);                                 /* with a pack's changes to it, if any */
Move *move_at(int index);
int move_count(void);
void moves_clear(void);
void block_put(Block *b, int code, const Move *m);
void block_orig(Block *b, int who);

/* ---- fighters ------------------------------------------------------------------------------------------------------------- */
typedef struct Fighter {
  const Ent *e;
  int number, origin, kind;     /* its own number; the original variant and the original body it comes from */
  int cell;                     /* the select screen's cell it stands in (0-17), -1: none */
  int slot;                     /* the loaded place that holds its data, -1 */
  Block block;
  u8 stats[2][7], com[3][108];
  u16 pal[2][16];               /* its colours, and those of the second one when both sides are the same */
  int own_stance;
  struct Art { u32 piece; int in, known; u16 rest[16]; const Ent *e; const Pack *pack; const JVal *v; struct Image im; } *art;
                                /* its own pictures in place of the game's, by piece list, and while what plays (sprites.h) */
  int nart;                     /* -1: not made yet */
} Fighter;
int fighters_load(void);                                            /* after packs_load */
void fighters_clear(void);
int fighter_count(void);
Fighter *fighter_at(int i);
Fighter *fighter_by(int number);                                    /* NULL: an original without changes */
Fighter *fighter_named(const char *ref, const Pack *from);
int orig_number(const char *ref);                          /* "@N": the original fighter N (0-27) as the game counts, 2 N; else -1 */
void fighter_ready(Fighter *f);                                     /* its data into content memory */
Move *fighter_move(int rec, int dir, int button);                   /* what the press gives now; NULL: the original's */
const u16 *fighter_colors(int number, int second, u16 tmp[16]);
u32 fighter_more_colors(int kind, int second);          /* where the second row of his colours is, 0: he has none */
int fighter_dir(int rec, int dir, int button);                       /* 4 (down2) in place of 3 when the press means it now */
int fighter_command(const Fighter *f, int dir, int button, Move *m[], int n);   /* the moves a command can give; how many */

typedef struct { int rec, left, every, wait, amount; } Split;             /* a hit that lands in parts */
typedef struct { int x, ticks; } Shake;
typedef struct { u32 rgb; int ticks, all; } Flash;
/* several of each may be on at the same time: as many as there are. n: places in use; one that is over is free when the last ones are */
typedef struct { void *v; int n, cap; } Grow;
extern Grow splits, shakes, flashes;
#define EACH(T, p, list) for (T *p = (list).v, *p##_end = p + (list).n; p != p##_end; p++)   /* nothing may be added inside */
void split_add(Split s);
void shake_add(int x, int ticks);
void flash_add(u32 rgb, int ticks);
void lasting_sweep(void);                                           /* those that are over give their place back; once a tick */

/* ---- the running battle ----------------------------------------------------------------------------------------------------- */
typedef struct {
  int number;                   /* the fighter in this record, as the game numbers it */
  int active;                   /* 1: content has a say in this record */
  int move, armed;              /* move index + 1: in use; pressed and not yet accepted */
  Block live;                   /* the move values the game reads */
  u8 armed_as, as;              /* the command of both: direction * 6 + button + 1 */
  int entered;
  u16 hp;
  u8 turn, after;               /* of record 0: whose command the scene on the screen is + 1, whose turn * 4; 1: a scene that comes after commands */
} RecState;
typedef struct { int on, rec, what, index; float mul, add; int exchanges, ticks, line, told; } Buff;   /* line: the rule's, for messages */
enum { RUN_NONE, RUN_MENU, RUN_SLIDE, RUN_FADE, RUN_TO_SELECT, RUN_LEAVE, RUN_TO_MENU, RUN_SELECT, RUN_VERSUS, RUN_BATTLE, RUN_SAY, RUN_EDIT, RUN_LAST = RUN_EDIT };
typedef struct { int loaded, original, page, from, line, shown, wait, clear, over, told, begun; } RunSay;
typedef struct { int state, shown, chapter, battle, step, over, picked, picks, edit, edit_say, dark; RunSay say; } Run;     /* run.c */
typedef struct {
  RecState rec[RECS];
  int cell_show[18];            /* select: which fighter of a cell's list is shown */
  int exchange, main_was, sub_was, main_seen;
  int battle;                   /* the pack battle that is on: its index + 1 */
  Run run;
  int stage;                    /* the pack stage that is on: its index + 1 */
  struct { int dir, but, ticks, hold; } plan[RECS];             /* what the computer decided to press, by a pack's rule */
  struct {                                                     /* the own scene on the screen: */
    u32 at; int kind, from, t;                                 /* header, which of the move's four, since when, its clock */
    int move, part, link, self, target, done;                  /* whose events were last given (move index + 1, 0: none), between whom, up to which tick */
  } scene;
  u8 heard[4];                  /* the last sound number the game gave each channel */
  int song, song_next;          /* the pack song that is on: its index + 1; what the next one the game starts will be */
  u32 rng;
} CtState;                      /* what else goes on: counters and changes (rules.c). state.c writes all of it into a saved state, by names */
extern CtState ct;
extern int ct_on;                                                   /* packs are loaded */
void fighter_dress(int rec);                                        /* its colours onto the screen */
void body_load(void);                                                /* the stance pictures of both, as at a battle's start */
void body_show(int rec);                                             /* ... and the pose it is in, now */
void live_update(int rec);                                          /* the values again: block + moves + buffs */
void live_armed(int rec);
int ct_chance(double percent);

void figure_next(const VidFigure *f);                               /* the same for a sprite of any size in the game's list */
/* the picture that stands in for the piece list `at`, which the game draws in sprite colour row `row`. f: whose it is, rec: where he
 * fights (-1: no battle); second: he stands in his second colours; rest: the 16 colours it has when nothing happens to it
 * (f->pal[0] for his body), NULL: not known, its colours stay */
typedef struct { Image *im; const u16 *rest; int rec; const Fighter *f; int second; } ArtPick;
int art_find(u32 at, int row, ArtPick *o);                          /* 1: there is one */
/* rules: "rules": [{"on": "hit", "if": {...}, "do": [...]}] of a fighter, a move or a battle (rules.c) */
#define PLACE(id, what)
#define LIST(id, what)
#define KEY(id, word, leads)
#define NAMES(id, leads)
#define ON(id, word) ON_##id,
enum {
#include "words.def"
  ON_COUNT };
int cond_ok(const JVal *c, int rec);
void rules_fire(int on, int rec, double amount);                    /* ON_HIT, ...; amount: the hit's damage */
double rules_damage(int from, int to, double damage);
void rules_tick(void);
void rules_exchange(void);
double buff_apply(int rec, int what, int index, double v);
enum { BF_STAT, BF_BLOCK, BF_DEALT, BF_TAKEN };
void buff_taken(int rec, double mul);                               /* every hit on it, for the whole battle */
int buffs(void);                                                    /* the places of what lasts a while; some may be free (on == 0) */
Buff *buff_at(int i);
Buff *buff_new(void);                                               /* the first free place; NULL: no memory */
void buffs_end(int rec);
void counter_name(const char *name);                                /* gives a counter of the packs its place */
int counters(void);
const char *counter_at(int i, float **of);                          /* its name; of: its value for either record */
float *counter_by(const char *name, int rec);
void rules_reset(void);                                             /* no counter, no change, no shake is on */
void rules_clear(void);                                             /* ... and the names are forgotten */
void pending_add(int rec, double v);                                /* what its health is about to lose (below 0: win); never past what the game's 16 bits hold */
void gauge_set(int rec, int off, double v);                         /* R_UP or R_DOWN, with its picture */

/* ---- scenes (scene.c) --------------------------------------------------------------------------------------------------------- */
void scene_header(const Move *m, int kind);                          /* fills m->scene[kind].header and .length, and the scenes after it */
u32 scene_orig(const char *ref, const Pack *p, int line);            /* "@0/down.x/arrive": one of the game's own; 0 with a message */
const MoveScene *scene_at(const Move *m, int kind, int link);       /* NULL: not there */
int scene_is(u32 header, int *move, int *kind, int *link);          /* which own scene stands at this address; 0: none */
int scene_silent(void);                                             /* the own scene on the screen leaves the sounds of its background out */
void scene_free(MoveScene *k);                                      /* those it goes over into */
int message_new(const char *text, const Pack *p);                   /* a battle message of the engine's own; its number */
const char *message_text(int id);                                   /* NULL: none of the engine's own */
void messages_clear(void);
void scene_prepare(void);                                           /* makes the pictures of both fighters' own scenes */
void scenes_clear(void);
void scene_frame(void);                                             /* one tick: its pictures and events */
void picture_next(const ErPicture *p);                              /* shown with the sprites the logic makes this tick */
void art_ready(Fighter *f);                                         /* sprites.c */
void art_screens(void);                                             /* ... every tick; of those who stand on a screen that is no battle */
void art_clear(Fighter *f);
extern int stance_rec;                                               /* ... the last one */
void stance_of_record(int r);                                      /* whose stance the game draws next */
int stance_draw(int rec, int frame, int x, int y);                  /* 1: drawn from the fighter's own pictures */
const u32 *body_palette(const Image *im, int number, int second, u32 *tmp);

/* a picture that is on its way to the screen, for a saved state: where its image comes from, and all else of it. state.c writes it by names */
enum { OF_ART, OF_STANCE, OF_SCENE, OF_BUTTON, OF_FLAT, OF_KINDS };
typedef struct {
  int shown, figure, of, second;                                     /* shown: it is there already, until the game gives its next sprites; figure: a sprite, else a picture over them */
  int number, target, move, part, link, n, in;                       /* the fighter; the move whose scene; which image; only what `of` needs */
  u32 at;
  const char *name;                                                  /* a scene's image that has one; NULL: the n-th */
  int colors, follow;                                                /* pal and rest are there */
  u32 pal[256], rest[16];
  VidFigure f;
  ErPicture p;
} Passing;
int picture_out(int i, Passing *o);                                  /* the i-th; -1: it has no name, 0: there is none, nor after it */
void picture_in(const Passing *q);                                   /* all that are shown first; one whose image is not there any more is left out */
void pictures_in_end(void);
int pictures_hold(const void *p);                       /* 1: a list on its way to the screen points at p */

/* ---- a saved state (state.c) ------------------------------------------------------------------------------------------------------------------ */
void *state_keep(void);                                             /* what is on now, by names; state_back: the same after the packs were loaded afresh */
void state_back(void *kept);
const char *run_entry(int n);                                        /* the menu's entry n by name; run_entry_of: where it stands, -1: nowhere */
int run_entry_of(const char *id);
uint64_t run_sum(void);                                             /* what the step that is on says */
int run_fits(Run *r, uint64_t sum);
int select_shown(int cell);                                         /* which new fighter a cell of the select screen shows, 0: the original */
void select_show(int cell, int number);
void scenes_again(void);                                            /* another moment of the game: nothing of the last frame is shown */
void run_script(void);                                              /* the script of a story text that is on stands in the game's bank again (always in the same place) */

/* ---- sound ------------------------------------------------------------------------------------------------------------------------ */
int scene_try(const char *id, const char *text);                    /* for tools: this scene as the text says, until the packs are loaded again */
void ct_sound(const JVal *v, const Pack *p, int r);                 /* "file.wav", "pack:id", "@N": an original by number, "voice/N": a voice of record r */
void sounds_clear(void);
struct Wav;
const struct Wav *ct_wav(const JVal *v, const Pack *p, float *gain);   /* the sound file a value names, or NULL with a message */

/* ---- select, menus and battles ----------------------------------------------------------------------------------------------------- */
int stage_named(const JVal *v, const Pack *p);                      /* 0-2 the original ones, then the packs' */
int stage_base(int n);                                              /* that stage comes next; the original it stands on */
void stage_frame(void);
void stage_clear(void);
void ai_tick(void);                                                  /* ai.c */
int ai_planned(int rec, int *dir, int *but);
void fighter_com_print(FILE *f, int number);
void fighter_com(const Ent *e, const char *path, u8 prof[108], int say);   /* what an entry changes of a way to play; say: warn of what does not fit a byte */
void run_frame(void);
void run_enter(int rec);
void run_clear(void);
void run_start(Kind kind, int index);
int run_named(const char *ref);                                     /* starts a battle or chapter; -1: not there */
void run_pieces(u32 at);
struct Image *run_button(int *what, int *attr);                      /* the picture it puts there; what < 0: which one it is now; else made, when it is another one */
int run_picked(void);
int run_picks_for_com(void);
int rights_check(const char *path, double *percent, int *tiles, size_t *bytes);   /* what of the game a file holds; 0 ok (rights.c) */
int run_dark(void);                                      /* a tool started it: nobody sees the menu on the way */
const Ent *run_battle(void);                                        /* the pack battle that is on, or NULL */
void select_reset(void);
void select_frame(void);
#endif
