/* ai.c - how the computer plays, as a pack writes it (docs/CONTENT_FORMAT.md): "ai": [{"if": {...}, "use": "down.r", "weight": 2}, ...]
 * of a fighter or a battle. The game's own player goes on with its gauges, waits and answers; when it is about to press, or when a
 * rule with "act" says so, the first matching rules decide what. A command in another direction is first held until its
 * gauge reaches "charge" (percent), as anybody must. Holds no game data. */
#include <stdlib.h>
#include <string.h>
#include "ct.h"

enum { C_DIR = 0xBE, C_BUTTON = 0xBF, C_PRESS = 0xC2, S_WAITING = 2, PLAN_TICKS = 30 };

static const JVal *rules_of(int r, int which, const Pack **p) {
  if (!which) { const Ent *b = run_battle(); return b && r ? ent_get(b, "ai", p) : NULL; }
  const Fighter *f = fighter_by(ct.rec[r].number);
  return f ? ent_get(f->e, "ai", p) : NULL;
}
/* "forward.a" ... "down.r", also "down2.a": direction and button; -1: no command */
static int command(const char *s, int *dir, int *but) {
  static const char *const DIR[] = {"forward", "back", "up", "down", "down2"};
  const char *dot = strchr(s, '.');
  if (!dot || !dot[1] || dot[2]) return -1;
  const char *b = strchr("abxylr", dot[1]);
  for (int i = 0; i < 5; i++)
    if (b && strlen(DIR[i]) == (size_t)(dot - s) && !strncmp(DIR[i], s, strlen(DIR[i]))) { *dir = i > 3 ? 3 : i; *but = (int)(b - "abxylr"); return 0; }
  return -1;
}
static int usable(int r, int dir, int but) {                 /* the gauge it takes from holds enough */
  const Move *m = fighter_move(r, dir, but);
  const int code = m ? m->code : dir * 4 + (but > 3 ? 0 : but);
  if (!m && but > 3) return 0;
  const int cost = m ? m->cost : move8(0x88F29Eu + RW(r, R_BLOCK) + 0x16 + (u32)code);
  if (dir == 1 && (s16)W(0x414) < 0) return 0;               /* an answer needs something to answer */
  return cost <= RW(r, code >= 12 ? R_DOWN : R_UP);
}
void ai_tick(void) { for (int r = 0; r < RECS; r++) if (ct.plan[r].ticks) ct.plan[r].ticks--; }
static void press(int r) {
  const int d = ct.plan[r].dir, b = ct.plan[r].but;
  RB(r, C_BUTTON) = (u8)(d * 4 + (b > 3 ? 0 : b) + (d == 3 && RB(r, R_DOWN2) ? 4 : 0));
  RB(r, C_PRESS) = 1;
  ct.plan[r].hold = 0;
  ct.plan[r].ticks = PLAN_TICKS;
}
int on_com_press(u32 at, GameRegs *q) {
  (void)at;
  const int r = rec_of(q->y);
  if (!ct_on || r < 0) return 0;
  const int ready = RW(r, R_STATE) == S_WAITING && !RW(r, R_GIVEN), pressing = RB(r, C_PRESS) != 0;
  if (ct.plan[r].hold) {
    if (!ready || ((s16)W(0x414) >= 0 && ct.plan[r].dir != 1)) { ct.plan[r].hold = 0; return 0; }   /* attacked: the game answers */
    RB(r, C_DIR) = (u8)(ct.plan[r].dir + 1);
    if (RW(r, R_CHARGE) >= ct.plan[r].hold || RW(r, R_CHARGE) >= HP_FULL) press(r); else RB(r, C_PRESS) = 0;
    return 0;
  }
  if (!pressing && (!ready || ct.plan[r].ticks)) return 0;
  const JVal *pick = NULL;
  double sum = 0;
  for (int which = 0; which < 2 && !pick; which++) {
    const Pack *p = NULL;
    const JVal *list = rules_of(r, which, &p);
    for (const JVal *v = list && list->type == J_ARR ? list->child : NULL; v; v = v->next) {
      const double act = j_num(v, "act", 0);                 /* percent a second: presses when the game would wait */
      if (!pressing && (act <= 0 || !ct_chance(act / 60))) continue;
      if (!cond_ok(j_get(v, "if"), r)) continue;
      const char *use = j_str(v, "use", "original");
      int d, b;
      if (strcmp(use, "none") && strcmp(use, "original")) {
        if (command(use, &d, &b)) { ct_error(p, v->line, "\"use\" names a command like \"down.b\", \"original\" or \"none\""); continue; }
        if (!usable(r, d, b)) continue;
      }
      const double w = j_num(v, "weight", 0);                /* without a weight: this one, unless those before it were drawn */
      if (w <= 0) { if (!pick) pick = v; break; }
      sum += w;
      if (ct_chance(100 * w / sum)) pick = v;
    }
  }
  if (!pick) return 0;
  const char *use = j_str(pick, "use", "original");
  int d = 0, b = 0;
  if (!strcmp(use, "original")) return 0;
  if (!strcmp(use, "none")) { RB(r, C_PRESS) = 0; return 0; }
  command(use, &d, &b);
  const double charge = j_num(pick, "charge", d == 1 ? 0 : 60);
  ct.plan[r].dir = d; ct.plan[r].but = b;
  ct.plan[r].hold = 1 + (int)(HP_FULL * (charge < 0 ? 0 : charge > 100 ? 100 : charge) / 100);
  RB(r, C_DIR) = (u8)(d + 1);
  if (charge <= 0) press(r); else RB(r, C_PRESS) = 0;
  return 0;
}
/* the press of the computer reached the command: what the rule meant (L and R are buttons the game does not have) */
int ai_planned(int r, int *dir, int *but) {
  if (!ct.plan[r].ticks || !RW(r, R_COM)) return 0;
  *dir = ct.plan[r].dir; *but = ct.plan[r].but;
  ct.plan[r].ticks = 0;
  return 1;
}
