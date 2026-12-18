/* pack.h - content packs (docs/CONTENT_FORMAT.md): folders with a pack.json and its pictures and sounds. A pack defines
 * entries (fighters, moves, scenes, battles, ...), each named "pack:id"; an entry may come from another one ("base") and
 * a later pack may change an entry of an earlier one, or of the original game ("@..."). A value is looked up through the
 * changes, newest first, then through the base. Holds no game data. */
#ifndef YYH_PACK_H
#define YYH_PACK_H
#include <stddef.h>
#include <stdint.h>
#include "json.h"

typedef enum { K_FIGHTER, K_MOVE, K_SCENE, K_BATTLE, K_STAGE, K_SONG, K_SOUND, K_CHAPTER, K_RULE, K_KINDS } Kind;
typedef struct Pack {
  char id[64], *dir;
  JDoc doc;
  int rank, order, refused, used;
  uint64_t sum;                 /* of its pack.json as it was read: the same number, the same contents */
} Pack;
typedef struct { const JVal *v; Pack *pack; } Layer;
typedef struct Ent {
  Kind kind;
  char *id;                     /* "pack:id", or "@..." for changes to the original */
  Layer *layer;                 /* oldest first */
  int nlayer, index;            /* index: its place among the entries of its kind */
  struct Ent *base;             /* the entry it comes from; NULL: none, or an original ("base" says which) */
} Ent;

/* loads every pack of dir in order (dir/packs.json may give "order" and "off"); returns the number of packs refused.
 * counter: called for the name of every counter its rules use */
int packs_load(const char *dir, const char *extra, void (*counter)(const char *name));
void packs_clear(void);
int packs_count(void);
const Pack *packs_at(int i);
const Pack *pack_named(const char *id);                           /* NULL: not there, or refused */
int ent_count(Kind k);
Ent *ent_at(Kind k, int i);
Ent *ent_find(Kind k, const char *ref, const Pack *from);          /* NULL: no such entry ("@..." too, unless changed) */
/* a value by its path ("stats.knockdown"); from: the pack that wrote it. NULL: not given */
const JVal *ent_get(const Ent *e, const char *path, const Pack **from);
const char *ent_str(const Ent *e, const char *path, const char *def, const Pack **from);
/* a number that may be given as a change of what it comes from: 12, "+5", "-5", "x1.5", "=12" */
double ent_num(const Ent *e, const char *path, double base);
double num_of(const JVal *v, double base);
uint64_t val_sum(uint64_t h, const JVal *v);                      /* what a value says, as a sum, wherever it stands in its file */
uint64_t ent_sum(const Ent *e);                                   /* ... a whole entry with its bases; 0: no entry */
const char *ent_origin(const Ent *e);                             /* the "@..." at the end of its bases, or NULL */
char *pack_file(const Pack *p, const char *name);                 /* the path of a file of the pack, which the caller frees; NULL: not a name inside it */

/* messages for the person making content: kept for the report and the studio */
void ct_error(const Pack *p, int line, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void ct_warn(const Pack *p, int line, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
const char *ct_messages(void);                                    /* one JSON object per line */
int ct_error_count(void);
extern const char *const KIND_NAME[K_KINDS];
#endif
