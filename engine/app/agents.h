/* agents.h - programs that work for the studio: definitions found beside it, jobs in folders of their own, copies of
 * packs to go back to. Knows no agent by name. Holds no game data. */
#ifndef YYH_AGENTS_H
#define YYH_AGENTS_H
#include <stddef.h>

typedef struct { int code; const char *type; char *b; size_t n; unsigned wait; } AgReply;   /* b: the receiver frees it */

void agents_open(const char *pages, const char *packs);
/* one request; 0: not one of these. r->wait: its answer takes time, agents_ready() has it later */
int agents_request(const char *how, const char *path, const char *query, int studio, const char *body, size_t n, AgReply *r);
int agents_ready(unsigned wait, AgReply *r);                 /* 1: r is filled */
void agents_forget(unsigned wait);                           /* nobody waits for it any more */
void agents_close(void);                                     /* ends every program it started */
#endif
