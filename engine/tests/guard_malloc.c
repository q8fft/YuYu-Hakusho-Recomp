/* guard_malloc.c - memory checking for the damage test (cmake -DYYH_GUARD=ON; tools/pack_faults.py damage). Every block ends at a page that is
 * not there, and what was freed is never there again: a read or a write outside a block ends the program at that place. The few bytes
 * between a block's end and the page (blocks stay at 16) are looked at when it is freed. Linked with --wrap. Holds no game data. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

void *__real_malloc(size_t n);
void __real_free(void *p);
void *__real_realloc(void *p, size_t n);
enum { PAGE = 4096, FILL = 0xA5 };
#define SPACE ((size_t)1 << 42)
typedef struct { size_t n, bytes; } Head;                  /* on the page before the block's first one */
static uint8_t *base;
static volatile LONG64 used;

static int ours(const void *p) { return base && (const uint8_t *)p >= base && (const uint8_t *)p < base + SPACE; }
static Head *head(const void *p) { return (Head *)(((uintptr_t)p & ~(uintptr_t)(PAGE - 1)) - PAGE); }
static void broken(const char *what) { fprintf(stderr, "guard: %s\n", what); fflush(stderr); __builtin_trap(); }

void *__wrap_malloc(size_t n) {
  if (!base) {
    void *q = VirtualAlloc(NULL, SPACE, MEM_RESERVE, PAGE_NOACCESS);
    if (InterlockedCompareExchangePointer((void **)&base, q, NULL)) VirtualFree(q, 0, MEM_RELEASE);
    if (getenv("YYH_GUARD_TEST")) { volatile char *t = __wrap_malloc(16); t[16] = 1; }   /* the control: this must end it */
  }
  if (n > SPACE / 4) return NULL;
  const size_t want = (n + 15) & ~(size_t)15, pages = (want + PAGE - 1) / PAGE + (want == 0), bytes = (pages + 1) * PAGE;
  const size_t at = (size_t)InterlockedExchangeAdd64(&used, (LONG64)(bytes + PAGE));
  if (at + bytes + PAGE > SPACE) broken("out of addresses");
  uint8_t *b = VirtualAlloc(base + at, bytes, MEM_COMMIT, PAGE_READWRITE);
  if (!b) return NULL;
  uint8_t *p = b + bytes - want - (want == 0) * 16;
  Head *h = head(p);
  h->n = n; h->bytes = bytes;
  memset(p, 0xCD, n);                                      /* not the 0 of a fresh page: what is used before it is set shows */
  memset(p + n, FILL, (size_t)(b + bytes - (p + n)));
  return p;
}
void __wrap_free(void *p) {
  if (!ours(p)) { __real_free(p); return; }
  Head *h = head(p);
  const size_t n = h->n, bytes = h->bytes;
  uint8_t *end = (uint8_t *)h + bytes;
  for (uint8_t *q = (uint8_t *)p + n; q < end; q++) if (*q != FILL) broken("something was written behind a block");
  VirtualFree(h, bytes, MEM_DECOMMIT);
}
void *__wrap_calloc(size_t n, size_t m) {
  if (m && n > (size_t)-1 / m) return NULL;
  void *p = __wrap_malloc(n * m);
  if (p) memset(p, 0, n * m);
  return p;
}
void *__wrap_realloc(void *p, size_t n) {
  if (p && !ours(p)) return __real_realloc(p, n);
  void *q = __wrap_malloc(n);
  if (p && q) { const size_t was = head(p)->n; memcpy(q, p, was < n ? was : n); __wrap_free(p); }
  return q;
}
