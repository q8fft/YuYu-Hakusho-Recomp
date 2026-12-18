/* logic_load.c - the game's logic in a program that is given away without it. yyh_open.c has it made from the player's
 * own cartridge on his computer (object files in game/logic-BUILD); here the pieces are put into memory and joined to the engine:
 * a linker for exactly what that compiler writes. The same code as a linked-in one, so nothing of the game's running is
 * different. Holds no game data. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "game_rt.h"
#include "yyh_app.h"

static const struct { const char *name; const void *at; } HERE[] = {
#define SYM(name) {#name, (const void *)(uintptr_t)&name},
#include "logic_syms.def"
#undef SYM
};

typedef struct { uint8_t *b; size_t n; IMAGE_FILE_HEADER *h; IMAGE_SECTION_HEADER *s; IMAGE_SYMBOL *sym; const char *names; uint8_t **at; } Object;
static Object *obj;
static int objects, symbols, obj_room, sym_room;
typedef struct { char name[64]; void *at; } Symbol;
static Symbol *sym;
static uint8_t *code_at;
static size_t code_size;
static char why[200];
static uint64_t sum;                                        /* of the pieces' bytes, whatever their order */

const char *logic_why(void) { return why; }
static int no(const char *a, const char *b) { snprintf(why, sizeof why, "%s%s", a, b); return 0; }
static int writable(const IMAGE_SECTION_HEADER *s) { return (s->Characteristics & IMAGE_SCN_MEM_WRITE) != 0; }
static int wanted(const IMAGE_SECTION_HEADER *s) { return !(s->Characteristics & (IMAGE_SCN_LNK_REMOVE | IMAGE_SCN_LNK_INFO | IMAGE_SCN_MEM_DISCARDABLE)); }
static void name_of(const Object *o, const IMAGE_SYMBOL *s, char out[64]) {
  if (s->N.Name.Short) snprintf(out, 64, "%.8s", (const char *)s->N.ShortName);
  else snprintf(out, 64, "%s", o->names + s->N.Name.Long);
}
static void *find(const char *name) {
  for (int i = 0; i < symbols; i++) if (!strcmp(sym[i].name, name)) return sym[i].at;
  for (size_t i = 0; i < sizeof HERE / sizeof *HERE; i++) if (!strcmp(HERE[i].name, name)) return (void *)(uintptr_t)HERE[i].at;
  return NULL;
}

/* room for one more, zeroed */
static void *more(void *list, int n, int *room, size_t each) {
  if (n < *room) return list;
  const int was = *room;
  void *q = realloc(list, (size_t)(*room = 2 * was + 64) * each);
  if (!q) { fprintf(stderr, "yyh: no memory\n"); exit(4); }
  memset((char *)q + (size_t)was * each, 0, (size_t)(*room - was) * each);
  return q;
}
static int read_object(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return no("cannot read ", path);
  obj = more(obj, objects, &obj_room, sizeof *obj);
  Object *o = &obj[objects];
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  rewind(f);
  o->b = malloc((size_t)(n > 0 ? n : 0) + 1);
  const int ok = o->b && n > (long)sizeof *o->h && fread(o->b, 1, (size_t)n, f) == (size_t)n;
  fclose(f);
  objects++;
  uint64_t s = 0xCBF29CE484222325u;
  for (long i = 0; ok && i < n; i++) s = (s ^ o->b[i]) * 0x100000001B3u;
  sum += s;
  if (!ok) return no("cannot read ", path);
  o->b[n] = 0;
  o->n = (size_t)n;
  o->h = (IMAGE_FILE_HEADER *)(void *)o->b;
  o->s = (IMAGE_SECTION_HEADER *)(void *)(o->h + 1);
  if (o->h->Machine != IMAGE_FILE_MACHINE_AMD64 || o->h->PointerToSymbolTable + o->h->NumberOfSymbols * (size_t)IMAGE_SIZEOF_SYMBOL > o->n) return no("damaged: ", path);
  o->sym = (IMAGE_SYMBOL *)(void *)(o->b + o->h->PointerToSymbolTable);
  o->names = (const char *)(o->sym + o->h->NumberOfSymbols);
  o->at = calloc((size_t)o->h->NumberOfSections + 1, sizeof *o->at);
  for (int k = 0; k < o->h->NumberOfSections; k++)
    if (o->s[k].PointerToRawData && (size_t)o->s[k].PointerToRawData + o->s[k].SizeOfRawData > o->n) return no("damaged: ", path);
  return o->at != NULL;
}

/* memory the engine's own variables can be reached from in 32 bits */
static uint8_t *room(size_t size) {
  const uintptr_t step = 0x100000, base = (uintptr_t)GetModuleHandleA(NULL) & ~(step - 1);
  for (uintptr_t k = size / step + 2; k < 0x600; k++) {
    if (base < k * step) break;
    void *p = VirtualAlloc((void *)(base - k * step), size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (p) return p;
  }
  return NULL;
}
static size_t lay(uint8_t *mem, size_t at, int data) {     /* one kind of section after another */
  for (int i = 0; i < objects; i++)
    for (int k = 0; k < obj[i].h->NumberOfSections; k++) {
      const IMAGE_SECTION_HEADER *s = &obj[i].s[k];
      if (!wanted(s) || writable(s) != data) continue;
      at = (at + 63) & ~(size_t)63;
      if (mem) {
        obj[i].at[k] = mem + at;
        if (s->PointerToRawData) memcpy(mem + at, obj[i].b + s->PointerToRawData, s->SizeOfRawData);
      }
      at += s->SizeOfRawData;
    }
  return at;
}
static int join(const Object *o, const uint8_t *base) {
  char name[64];
  for (int k = 0; k < o->h->NumberOfSections; k++) {
    const IMAGE_SECTION_HEADER *s = &o->s[k];
    if (!o->at[k]) continue;
    const uint8_t *r = o->b + s->PointerToRelocations;
    DWORD n = s->NumberOfRelocations;
    IMAGE_RELOCATION q;
    if (s->Characteristics & IMAGE_SCN_LNK_NRELOC_OVFL) { memcpy(&q, r, IMAGE_SIZEOF_RELOCATION); n = q.RelocCount - 1; r += IMAGE_SIZEOF_RELOCATION; }
    for (; n--; r += IMAGE_SIZEOF_RELOCATION) {
      if (r + IMAGE_SIZEOF_RELOCATION > o->b + o->n) return no("damaged piece", "");
      memcpy(&q, r, IMAGE_SIZEOF_RELOCATION);
      const IMAGE_SYMBOL *y = &o->sym[q.SymbolTableIndex];
      uint8_t *p = o->at[k] + q.VirtualAddress;
      uint8_t *to = y->SectionNumber > 0 && o->at[y->SectionNumber - 1] ? o->at[y->SectionNumber - 1] + y->Value : NULL;
      if (!to) { name_of(o, y, name); to = find(name); if (!to) return no("the engine has no ", name); }
      int32_t add;
      if (q.Type == IMAGE_REL_AMD64_ADDR64) { uint64_t v; memcpy(&v, p, 8); v += (uint64_t)(uintptr_t)to; memcpy(p, &v, 8); continue; }
      memcpy(&add, p, 4);
      int64_t v;
      if (q.Type == IMAGE_REL_AMD64_ADDR32NB) v = to + add - base;
      else if (q.Type >= IMAGE_REL_AMD64_REL32 && q.Type <= IMAGE_REL_AMD64_REL32_5) v = to + add - (p + 4 + (q.Type - IMAGE_REL_AMD64_REL32));
      else return no("a kind of reference it does not know", "");
      if (v != (int32_t)v) return no("too far away in memory", "");
      add = (int32_t)v;
      memcpy(p, &add, 4);
    }
  }
  return 1;
}

const char *logic_name(const void *at, size_t *off) {
  const uint8_t *p = at;
  const Symbol *best = NULL;
  if (!code_at || p < code_at || p >= code_at + code_size) return NULL;
  for (int i = 0; i < symbols; i++) if ((uint8_t *)sym[i].at <= p && (!best || sym[i].at > best->at)) best = &sym[i];
  *off = (size_t)(p - (best ? (uint8_t *)best->at : code_at));
  return best ? best->name : "the game's logic";
}

static int read_all(const char *dir) {
  static char path[100000];
  WIN32_FIND_DATAA fd;
  sum = 0;
  snprintf(path, sizeof path, "%s/*.o", dir);
  HANDLE h = FindFirstFileA(path, &fd);
  int ok = h != INVALID_HANDLE_VALUE || no("nothing in ", dir);
  if (ok) {
    do { snprintf(path, sizeof path, "%s/%s", dir, fd.cFileName); ok = read_object(path); } while (ok && FindNextFileA(h, &fd));
    FindClose(h);
  }
  return ok;
}
static void let_go(void) { for (int i = 0; i < objects; i++) { free(obj[i].b); free(obj[i].at); } free(obj); obj = NULL; objects = obj_room = 0; }
uint64_t logic_sum(const char *dir) { const int ok = read_all(dir); let_go(); return ok ? sum : 0; }

const void *logic_load(const char *dir, uint64_t whole) {
  symbols = 0;
  int ok = read_all(dir) && (sum == whole || no("a damaged piece in ", dir));
  const size_t code = ok ? (lay(NULL, 0, 0) + 4095) & ~(size_t)4095 : 0, all = ok ? lay(NULL, code, 1) : 0;
  uint8_t *mem = ok ? room(all + 4096) : NULL;
  if (ok && !mem) ok = no("no memory near the program", "");
  if (ok) { lay(mem, 0, 0); lay(mem, code, 1); }
  for (int i = 0; ok && i < objects; i++)
    for (DWORD k = 0; ok && k < obj[i].h->NumberOfSymbols; k += 1u + obj[i].sym[k].NumberOfAuxSymbols) {
      const IMAGE_SYMBOL *y = &obj[i].sym[k];
      if (y->StorageClass != IMAGE_SYM_CLASS_EXTERNAL || y->SectionNumber <= 0 || !obj[i].at[y->SectionNumber - 1]) continue;
      sym = more(sym, symbols, &sym_room, sizeof *sym);
      name_of(&obj[i], y, sym[symbols].name);
      sym[symbols++].at = obj[i].at[y->SectionNumber - 1] + y->Value;
    }
  const u32 *made_for = ok ? find("game_contract") : NULL;   /* whole pieces, but another version's: an old folder "make", old files under this name */
  if (ok && (!made_for || *made_for != GAME_CONTRACT)) ok = no("it was made by another version's tools: ", "unpack the whole zip again if this stays");
  for (int i = 0; ok && i < objects; i++) ok = join(&obj[i], mem);
  for (int i = 0; ok && i < objects; i++)                    /* how to leave its routines early (game_fault) */
    for (int k = 0; k < obj[i].h->NumberOfSections; k++)
      if (obj[i].at[k] && !memcmp(obj[i].s[k].Name, ".pdata", 7) && obj[i].s[k].SizeOfRawData)
        RtlAddFunctionTable((PRUNTIME_FUNCTION)(void *)obj[i].at[k], obj[i].s[k].SizeOfRawData / (DWORD)sizeof(RUNTIME_FUNCTION), (DWORD64)(uintptr_t)mem);
  let_go();
  DWORD was;
  if (ok && !VirtualProtect(mem, code, PAGE_EXECUTE_READ, &was)) ok = no("not allowed to run it", "");
  if (!ok) return NULL;
  FlushInstructionCache(GetCurrentProcess(), mem, code);
  code_at = mem;
  code_size = code;
  const void *l = find("game_logic");
  if (!l) no("the engine has no ", "game_logic");
  return l;
}
