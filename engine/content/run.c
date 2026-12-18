/* run.c - new battles and story chapters a pack adds (docs/CONTENT_FORMAT.md): their entry in the top menu, and what
 * follows what. The game's own screens do the work: its menu, select and versus screens, its battle, and its story scenes
 * with their text window; this file only sets them up the way the game does and decides where to go when one ends.
 * Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ct.h"
#include "song.h"
#include "text.h"

enum { M_MENU = 4, M_BATTLE_SETUP = 6, M_BATTLE = 8, M_STORY = 0xC };
enum { S_TOP = 6, S_TOP_NEXT = 0xC, S_SELECT = 0x1C, S_VERSUS = 0x2C, VERSUS_FADE = 0xE };
enum { PAD_UP = 0x800, PAD_DOWN = 0x400, PAD_LEFT = 0x200, PAD_RIGHT = 0x100, PAD_A = 0x80, PAD_ANY = 0xF0F0 };
enum { SND_MOVE = 0x20, SND_OK = 0xC };
enum { ENTRY_X = 128, ENTRY_Y = 72, BUTTON = 0x8B9A0A, BUTTON_X = 0x2FC, BUTTON_Y = 0x2FE, CURSOR_X = 0x2B2, CURSOR_Y = 0x2B4, CURSOR_KIND = 0x2AC };

/* ---- the entries ------------------------------------------------------------------------------------------------------------------- */
static const Ent *entry(int n, Kind *kind) {
  for (int k = 0; k < 2; k++) {
    const Kind of = k ? K_BATTLE : K_CHAPTER;
    for (int i = 0; i < ent_count(of); i++) {
      const Ent *e = ent_at(of, i);
      const JVal *m = ent_get(e, "menu", NULL);
      if (*e->id == '@' || (m && !m->num)) continue;
      if (!n--) { *kind = of; return e; }
    }
  }
  return NULL;
}
static int entries(void) { Kind k; int n = 0; while (entry(n, &k)) n++; return n; }
static const char *name_of(const Ent *e, const Pack **p) {
  const JVal *v = ent_get(e, "name", p);
  const char *s = !v ? NULL : v->type == J_STR ? v->str : j_str(v, "en", v->child && v->child->str ? v->child->str : NULL);
  return s ? s : e->id;
}

/* ---- the button: the game's own one for its options, with another writing ------------------------------------------------------------ */
static Image button;
static int button_of = -1, button_attr;
static void button_make(u16 attr, int what) {
  const u32 n = mem8(BUTTON);
  int x0 = 99, y0 = 99, x1 = -99, y1 = -99;
  for (u32 i = 0; i < n; i++) {
    const int x = (s8)mem8(BUTTON + 1 + 4 * i), y = (s8)mem8(BUTTON + 2 + 4 * i);
    if (x < x0) x0 = x;
    if (y < y0) y0 = y;
    if (x + 16 > x1) x1 = x + 16;
    if (y + 16 > y1) y1 = y + 16;
  }
  image_free(&button);
  button_attr = attr;
  button = (Image){.w = x1 - x0, .h = y1 - y0, .ox = -x0, .oy = -y0, .pal_bits = 5};
  if (button.w < 16 || button.h < 16 || !(button.index = calloc((size_t)button.w, (size_t)button.h))) { button.index = NULL; return; }
  for (u32 i = n; i-- > 0;) {
    const int px = (s8)mem8(BUTTON + 1 + 4 * i) - x0, py = (s8)mem8(BUTTON + 2 + 4 * i) - y0;
    const u16 w = (u16)((mem16(BUTTON + 3 + 4 * i) & 0xCFFF) + attr);
    for (int y = 0; y < 16; y++)
      for (int x = 0; x < 16; x++) {
        const int c = vid_sprite_pixel(w, w & 0x4000 ? 15 - x : x, w & 0x8000 ? 15 - y : y);
        if (c) button.index[(py + y) * button.w + px + x] = (u8)c;
      }
  }
  /* the writing's ground is the colour most of the middle has; the writing, the one that comes next */
  int count[16] = {0}, ground = 1, ink = 1;
  const int mx = button.w / 4, my = button.h / 3;
  for (int y = my; y < button.h - my; y++) for (int x = mx; x < button.w - mx; x++) count[button.index[y * button.w + x]]++;
  for (int i = 1; i < 16; i++) if (count[i] > count[ground]) ground = i;
  for (int i = 1; i < 16; i++) if (i != ground && (ink == ground || count[i] > count[ink])) ink = i;
  int bx0 = button.w, bx1 = 0, by0 = button.h, by1 = 0;
  for (int y = 0; y < button.h; y++)
    for (int x = 0; x < button.w; x++)
      if (button.index[y * button.w + x] == ground) {
        int run = 0;
        for (int k = x; k < button.w && button.index[y * button.w + k] == ground; k++) run++;
        if (run < 6) continue;
        if (x < bx0) bx0 = x;
        if (x + run > bx1) bx1 = x + run;
        if (y < by0) by0 = y;
        if (y + 1 > by1) by1 = y + 1;
      }
  for (int y = by0; y < by1; y++) for (int x = bx0; x < bx1; x++) button.index[y * button.w + x] = (u8)ground;
  const Pack *p = NULL;
  Kind k;
  const Ent *e = what ? entry(what - 1, &k) : NULL;
  const char *s = e ? name_of(e, &p) : "NEW BATTLES";
  int wide;
  int len = text_measure(p, s, 0, &wide, NULL), lines = 1, cut = len;
  if (wide > bx1 - bx0) { cut = text_measure(p, s, bx1 - bx0, &wide, NULL); lines = 2; }
  for (int l = 0; l < lines; l++) {
    u8 bits[32 * 32] = {0};
    const char *t = l ? s + cut : s;
    while (l && *t == ' ') t++;
    len = l ? text_measure(p, t, bx1 - bx0, &wide, NULL) : cut;
    const int left = (bx0 + bx1 - wide) / 2, top = (by0 + by1) / 2 - 8 + (lines == 2 ? (l ? 5 : -5) : 0);
    text_draw(p, t, len, bits, 32, 8 * 32, 32, left, 8, -1, left + wide);
    for (int y = 0; y < 32; y++)
      for (int x = bx0; x < bx1; x++) {
        const int Y = y - 8 + top;
        if (Y >= by0 && Y < by1 && bits[32 * y + x / 8] >> (7 - x % 8) & 1) button.index[Y * button.w + x] = (u8)ink;
      }
  }
}
Image *run_button(int *what, int *attr) {
  if (*what < 0) { *what = button_of; *attr = button_attr; return &button; }
  if (button_of != *what || !button.index) { button_make((u16)*attr, *what); button_of = *what; }
  return &button;
}
void run_pieces(u32 at) {                                  /* the game draws its options button: ours stands across the cards */
  if (at != BUTTON || W(0) != M_MENU || W(2) != S_TOP || W(0x40) != W(BUTTON_X) || !entries()) return;
  const int want = ct.run.state == RUN_MENU || ct.run.state == RUN_SLIDE ? 1 + ct.run.shown : 0;
  if (button_of != want || !button.index) { button_make(W(0x44), want); button_of = want; }
  if (!image_tiles(&button)) return;
  const int off = W(0x42) - 0xC0;                          /* it comes and goes with the game's own, from the other side */
  static u32 pal[256];
  const u16 attr = (u16)((mem16(at + 3) & 0xCFFF) + W(0x44));
  figure_next(&(VidFigure){.tiles = button.tiles, .pal = pal, .w = (button.w + 7) & ~7, .h = (button.h + 7) & ~7, .x = (s16)W(0x40) - button.ox,
                           .y = ENTRY_Y - off - button.oy, .level = attr >> 12 & 3, .row = attr >> 9 & 7, .body = 0, .before = W(0xC6)});
}

static void cursor_to(u16 x, u16 y, u16 kind) { W(CURSOR_X) = x; W(CURSOR_Y) = y; W(CURSOR_KIND) = kind; W(0x228) = SND_MOVE; }
int on_menu_top(u32 at, GameRegs *q) {
  (void)at;
  if (ct.run.state == RUN_TO_SELECT) {                     /* the menu has all its drawings now: out of it as for the free battle */
    W(6) = 2;
    ct.run.state = RUN_LEAVE;
    q->a = PAD_A;
    return 1;
  }
  const int n = ct_on ? entries() : 0;
  const u16 pad = W(0x70);
  if (!n) return 0;
  if (ct.run.state != RUN_MENU) {
    ct.run.state = RUN_NONE;
    if (!(pad & PAD_UP) || W(6) == 4) return 0;
    W(0x25E) = W(6);
    cursor_to(ENTRY_X, ENTRY_Y, W(0x312));
    ct.run.state = RUN_MENU;
    if (ct.run.shown >= n) ct.run.shown = 0;
    q->a = 0;
    return 1;
  }
  q->a = 0;
  if (pad & PAD_DOWN) {
    const u32 card = W(6) == 2 ? 0x2DC : 0x2BC;
    cursor_to(W(card), W(card + 2), W(card + 0x16));
    ct.run.state = RUN_NONE;
  } else if (pad & (PAD_LEFT | PAD_RIGHT)) {
    ct.run.shown = (ct.run.shown + (pad & PAD_RIGHT ? 1 : n - 1)) % n;
    W(0x228) = SND_MOVE;
  } else if (pad & PAD_A) {                                /* the cards leave as for the game's own free battle */
    W(6) = 2;
    ct.run.state = RUN_SLIDE;
    q->a = PAD_A;
  }
  return 1;
}

/* ---- steps --------------------------------------------------------------------------------------------------------------------------- */
static const Ent *chapter(void) { return ct.run.chapter ? ent_at(K_CHAPTER, ct.run.chapter - 1) : NULL; }
static const Ent *battle(void) { return ct.run.battle ? ent_at(K_BATTLE, ct.run.battle - 1) : NULL; }
const Ent *run_battle(void) {                              /* a pack's own, or an original one with a pack's changes */
  return ct.run.state >= RUN_SELECT && ct.run.state <= RUN_BATTLE ? battle() : ct.run.edit ? ent_at(K_BATTLE, ct.run.edit - 1) : NULL;
}
static const JVal *steps(const Pack **p) { const Ent *c = chapter(); return c ? ent_get(c, "steps", p) : NULL; }
static const JVal *step(const Pack **p) { return j_at(steps(p), ct.run.step); }

static int number_of(const char *ref, const Pack *p, int line) {
  const Fighter *f = fighter_named(ref, p);
  if (f) return f->number;
  if (*ref == '@' && atoi(ref + 1) >= 0 && atoi(ref + 1) < 28) return 2 * atoi(ref + 1);
  ct_error(p, line, "there is no fighter \"%s\"", ref);
  return 0;
}
static int kind_of_number(int n) { return n >= FIGHTER_NEW || n < 0x28 ? n : mem16(0x8BBABAu + (u32)n - 0x28); }
static int fighter_field(const Ent *e, const char *name, int def) {
  const Pack *p = NULL;
  const JVal *v = ent_get(e, name, &p);
  return v && v->type == J_STR && strcmp(v->str, "select") ? number_of(v->str, p, v->line) : def;
}
static int chosen(void) {                                  /* who fights for the player: -1: picked on the select screen */
  const Ent *b = battle(), *c = chapter();
  const int n = fighter_field(b, "fighter", -1);
  if (n >= 0) return n;
  if (ct.run.picked) return ct.run.picked - 1;
  return c ? fighter_field(c, "fighter", -1) : -1;
}
static void sides(int one) {
  const Ent *b = battle();
  const JVal *two = ent_get(b, "players", NULL);
  const int other = fighter_field(b, "opponent", 4);
  memset(game_ram + 0x1000, 0, 0x300);
  RW(0, R_NUMBER) = (u16)one; RW(0, R_KIND) = (u16)kind_of_number(one);
  RW(1, R_NUMBER) = (u16)other; RW(1, R_KIND) = (u16)kind_of_number(other);
  RW(1, R_COM) = two && two->num == 2 ? 0 : 0xFFFF;
}
static void battle_next(void) {                            /* the way on that leads to a battle's set-up */
  for (u16 i = 0; i < 48; i++) if ((mem8(0x81F641u + i) & 0xFE) == 6) { W(0x12C) = i; return; }
}
static void battle_go(void) {                              /* main 6 comes next: what the game's own story sets before it */
  const Ent *b = battle();
  const Pack *p = NULL;
  const JVal *s = ent_get(b, "stage", &p);
  W(0x12E) = 0x1111;
  W(0x130) = 0;
  battle_next();
  W(0x202) = (u16)(2 * (u16)int_of(ent_num(b, "mode", 4)));
  W(0x128) = (u16)stage_base(stage_named(s, p));
  ct.run.state = RUN_BATTLE;
  ct.battle = ct.run.battle;
}
static void select_go(void) {
  GameRegs q = {.bank = 0x8B};
  game_run(0x8BD287, 0, 0x8B, 0, &q);                      /* how many fighters may be picked so far */
  W(0x202) = 0;
  W(2) = S_SELECT;
  W(4) = W(6) = 0;
  ct.run.state = RUN_SELECT;
  ct.run.picks = ct.run.dark = 0;
}
static void say_go(void);
/* the step that is on: `menu`: we are on the menu's screen, 1 its cards gone, 2 it only begins; else the screen is dark */
static void step_go(int menu) {
  const Pack *p = NULL;
  for (int guard = 0; guard < 1000; guard++) {
    const JVal *s = step(&p);
    if (chapter() && s) {
      const char *to = j_str(s, "goto", NULL), *b = j_str(s, "battle", NULL);
      if (to) {
        const JVal *l = steps(NULL);
        int i = 0, found = 0;
        for (const JVal *q = l->child; q; q = q->next, i++) if (!strcmp(j_str(q, "label", ""), to)) { ct.run.step = i; found = 1; break; }
        if (found) continue;
        ct_error(p, s->line, "there is no step with the label \"%s\"", to);
        ct.run.step = 1 << 20;
        continue;
      }
      ct.run.battle = 0;
      if (b) {
        const Ent *e = ent_find(K_BATTLE, b, p);
        if (!e) { ct_error(p, s->line, "there is no battle \"%s\"", b); ct.run.step++; continue; }
        ct.run.battle = e->index + 1;
      } else if (!j_get(s, "say") && !j_get(s, "original")) { if (j_get(s, "end")) ct.run.step = 1 << 20; else ct.run.step++; continue; }
    } else if (chapter() || ct.run.over) {                 /* over: back to the menu */
      ct.run.state = RUN_NONE;
      ct.battle = 0;
      W(0) = M_MENU;
      W(2) = W(4) = W(6) = 0;
      return;
    }
    break;
  }
  const int one = ct.run.battle ? chosen() : 0;
  if (one < 0) {
    if (menu == 1) { select_go(); return; }
    ct.run.state = RUN_TO_SELECT;                          /* the select screen stands on what the whole menu has drawn */
    ct.run.dark = 1;
    if (menu) return;
    W(0) = M_MENU;
    W(2) = W(4) = W(6) = 0;
    return;
  }
  if (menu) {                                              /* the versus screen's own way out: a fade, then main 6 */
    W(2) = S_VERSUS;
    W(4) = VERSUS_FADE;
    ct.run.state = RUN_FADE;
    return;
  }
  if (ct.run.battle) {
    sides(one);
    battle_go();
    frame_events(0x81);                                    /* as the game's story leaves its scene */
    B(0x8C) = 0x81;
    B(0x90) = 0;
    band_line(0);
    W(0x122) = 0;
    W(0x8A) = 0;
    W(0) = M_BATTLE_SETUP;
    W(2) = W(4) = W(6) = 0;
  } else say_go();
}
static void step_over(int won) {
  const Pack *p = NULL;
  const JVal *s = step(&p);
  const char *to = s && ct.run.battle ? j_str(s, won ? "win" : "lose", NULL) : NULL;
  int next = ct.run.step + 1;
  if (!chapter()) { ct.run.over = 1; step_go(0); return; }
  if (to) {
    int i = 0;
    next = -1;
    for (const JVal *q = steps(NULL)->child; q; q = q->next, i++) if (!strcmp(j_str(q, "label", ""), to)) next = i;
    if (next < 0 && !strcmp(to, "again")) next = ct.run.step;
    if (next < 0 && !strcmp(to, "next")) next = ct.run.step + 1;
    if (next < 0 && !strcmp(to, "end")) next = 1 << 20;
    if (next < 0) { ct_error(p, s->line, "there is no step with the label \"%s\"", to); next = 1 << 20; }
  } else if (ct.run.battle && !won) next = 1 << 20;        /* a lost battle ends the chapter unless it says otherwise */
  ct.run.step = next;
  step_go(0);
}

/* ---- a story scene: the game's own, with the pack's text in its window ------------------------------------------------------------------- */
enum { SCRIPT = 0xD0E, TEXT_HELD = 0x504, SCENE_OVER = 0x430, LINE_CELLS = 28, LINE_BYTES = 448, LINE_BUF = 0xFE30, WINDOW = 0x7400, LINES = 4 };
static u32 script;                                         /* clear; wait, again; the end */
static const JVal *pages(const Pack **p) {
  if (ct.run.state == RUN_EDIT) return ent_get(ent_at(K_CHAPTER, ct.run.edit_say - 1), "say", p);
  const JVal *s = step(p), *v = j_get(s, "say");
  return v && v->type == J_OBJ ? j_get(v, "text") : v;
}
static const char *page(int n, const JVal **v) {
  const JVal *t = pages(NULL), *q = t && t->type == J_ARR ? j_at(t, n) : n ? NULL : t;
  if (v) *v = q;
  return !q ? NULL : q->type == J_STR ? q->str : j_str(q, "text", "");
}
static int script_make(void) {
  if (script) return 0;
  script = space_low(0x8C, NULL, 8);
  u8 *b = space_at(script);
  if (!b) { script = 0; return -1; }
  const u16 again = (u16)(script + 1);
  const u8 code[8] = {0x01, 0x06, 0x01, 0x0F, 0x02, (u8)again, (u8)(again >> 8), 0x00};
  memcpy(b, code, 8);
  return 0;
}
static void say_go(void) {
  const Pack *p = NULL;
  const JVal *s = step(&p), *o = j_get(s, "original");
  const int like = o ? int_of(o->num) : j_int(s, "scene", 1);
  if (script_make()) { ct.run.state = RUN_NONE; return; }
  ct.run.say = (RunSay){.original = o != NULL};
  W(0x12C) = (u16)(like < 0 || like > 47 ? 0 : like);
  W(0) = M_STORY;
  W(2) = W(4) = W(6) = 0;
  ct.run.state = RUN_SAY;
}
static void line_show(const Pack *p, const char *s, int n, int line, int shown, int right) {
  u8 bits[16 * LINE_CELLS] = {0};
  text_draw(p, s, n, bits, LINE_CELLS, 8 * LINE_CELLS, 16, 0, 0, shown, right);
  for (int c = 0; c < LINE_CELLS; c++) for (int y = 0; y < 16; y++) B(LINE_BUF + 16 * c + y) = (u8)~bits[y * LINE_CELLS + c];   /* the window is drawn inverted */
  slot_setup(0, SET_TILES_HIGH, UNIT_ONE, SLOT_COPY);
  slot_address(0, LINE_BUF);
  slot_bank(0, 0x7E);
  slot_size(0, LINE_BYTES);
  B(0x110) = 0x80;
  W(0xD0) = (u16)(WINDOW + line * LINE_CELLS * 16);
  B(0x88) |= 1;
}
static void say_frame(void) {
  RunSay *k = &ct.run.say;
  if (W(2) == 4 && !k->loaded) { k->loaded = 1; if (!k->original) W(SCRIPT) = (u16)script; }
  if (W(2) == 0xA && ct.run.state == RUN_SAY) {                                     /* its end: the way out that leads to a battle's set-up, dark */
    battle_next();
    return;
  }
  if (k->original || W(2) < 6 || W(2) > 8) return;
  if (k->over) { W(SCRIPT) = (u16)(script + 7); if (W(2) == 8 && W(TEXT_HELD)) W(SCENE_OVER) = 1; return; }
  W(SCENE_OVER) = 0;                                       /* the picture stays as long as the text goes on */
  if (!k->begun) { if (W(2) < 8 || W(TEXT_HELD)) return; k->begun = 1; }   /* the picture says when the words start */
  if (k->clear) { if (--k->clear == 1) W(SCRIPT) = (u16)script; return; }
  const Pack *p = NULL;
  const JVal *v = NULL;
  pages(&p);
  const char *s = page(k->page, &v);
  if (!s) { k->over = 1; return; }
  if (k->told != k->page + 1 && v) {
    k->told = k->page + 1;
    k->wait = -j_int(v, "before", 0);
    if (j_get(v, "sound")) ct_sound(j_get(v, "sound"), p, 0);
    const JVal *song = j_get(v, "song");
    if (!song && !k->page && ct.run.state == RUN_SAY) song = j_get(step(&p), "song");   /* of the whole step */
    if (song) song_play(song_ref(song, p));
  }
  const int press = W(0x70) & PAD_ANY;
  /* where the line being written starts */
  const char *t = s + k->from;
  for (int i = 0; i < k->line; i++) { t += text_measure(p, t, 8 * LINE_CELLS, NULL, NULL); while (*t == ' ' || *t == '\n') t++; }
  if (k->line >= LINES || !*t) {                           /* the window is full, or the page is read */
    const int len = (int)strlen(s + k->from), hold = j_int(v, "ticks", 90 + (len < 200 ? len : 200));
    if (press || ++k->wait > hold) {
      if (*t) k->from = (int)(t - s); else { k->page++; k->from = 0; }
      k->line = k->shown = k->wait = 0;
      k->clear = page(k->page, NULL) ? 4 : 0;
    }
    return;
  }
  if (B(0x88) & 1) return;                                 /* the scene itself uses this way to the screen now */
  const int n = text_measure(p, t, 8 * LINE_CELLS, NULL, NULL), right = text_rtl(t, n) ? 8 * LINE_CELLS : 0;
  const int speed = j_int(v, "speed", 2);
  if (press) k->shown = 1 << 10;
  else if (++k->wait < speed) return;
  else k->shown++;
  k->wait = 0;
  int wide;
  text_measure(p, t, 8 * LINE_CELLS, &wide, NULL);
  u8 none[16 * LINE_CELLS] = {0};
  const int letters = text_draw(p, t, n, none, LINE_CELLS, 8 * LINE_CELLS, 16, 0, 0, 0, right ? right : wide);
  line_show(p, t, n, k->line, k->shown, right ? right : wide);
  if (k->shown >= letters) { k->line++; k->shown = 0; }
}

/* ---- battles: what the entry says about the two who fight, and changes to the original story ------------------------------------------------- */
static double side_num(const Ent *b, const char *what, int r, double def) {
  char name[40];
  snprintf(name, sizeof name, "%s.%s", what, r ? "opponent" : "fighter");
  const JVal *v = ent_get(b, name, NULL);
  return v && v->type == J_NUM ? v->num : def;
}
void run_enter(int r) {                                    /* the fighter of this record has just entered */
  const Ent *b = run_battle();
  if (!b) return;
  const double hp = side_num(b, "hp", r, 100);
  if (hp > 0 && hp < 100) {
    RW(r, R_HP) = (u16)(HP_FULL * hp / 100);
    GameRegs q = {.y = (u16)(r * REC_STEP), .bank = 0x81};
    game_run(0x81ECD8, 0, 0x81, 0, &q);                    /* its bar, the game's own drawing */
  }
  if (hp > 100) buff_taken(r, 100 / hp);                   /* the bar is full at 100: more means that each hit takes less of it */
  const double up = side_num(b, "power", r, -1), down = side_num(b, "spirit", r, -1);
  if (up >= 0) gauge_set(r, R_UP, up);
  if (down >= 0) gauge_set(r, R_DOWN, down);
  if (r && RW(r, R_COM)) fighter_com(b, "com", &RB(r, 0xC6), 1);
}
static const Ent *orig_ent(Kind k, int n) {
  char id[12];
  snprintf(id, sizeof id, "@%d", n);
  return ent_find(k, id, NULL);
}
static void story_frame(void) {                            /* the original story with a pack's changes: "@N", N the chapter */
  const int main = W(0);
  if (main != ct.main_seen && main == M_BATTLE_SETUP) {
    const Ent *b = W(0x12E) ? orig_ent(K_BATTLE, W(0x12C)) : NULL;
    ct.run.edit = b ? b->index + 1 : 0;
    if (b) {
      const Pack *p = NULL;
      const JVal *s = ent_get(b, "stage", &p);
      for (int r = 0; r < RECS; r++) {
        const int n = fighter_field(b, r ? "opponent" : "fighter", -1);
        if (n >= 0) { RW(r, R_NUMBER) = (u16)n; RW(r, R_KIND) = (u16)kind_of_number(n); }
      }
      if (s) W(0x128) = (u16)stage_base(stage_named(s, p));
    }
  }
  if (main != M_BATTLE && main != M_BATTLE_SETUP) ct.run.edit = 0;
  if (main != ct.main_seen && main == M_STORY) {
    const Ent *c = orig_ent(K_CHAPTER, W(0x12C));
    if (c && ent_get(c, "say", NULL)) { ct.run.edit_say = c->index + 1; ct.run.say = (RunSay){0}; script_make(); ct.run.state = RUN_EDIT; }
  }
  ct.main_seen = main;
}

/* ---- the frame ------------------------------------------------------------------------------------------------------------------------------ */
/* for a saved state: which entry the menu shows, by its name; how far a chapter is, by what the step says and not by its place */
const char *run_entry(int n) { Kind k; const Ent *e = entry(n, &k); return e ? e->id : ""; }
int run_entry_of(const char *id) { Kind k; const Ent *e; for (int n = 0; (e = entry(n, &k)); n++) if (!strcmp(e->id, id)) return n; return -1; }
uint64_t run_sum(void) {
  if (ct.run.state == RUN_EDIT) return val_sum(1, pages(NULL));
  return ct.run.state > RUN_MENU && chapter() ? val_sum(2, step(NULL)) : 0;
}
int run_fits(Run *r, uint64_t sum) {                       /* 1: it goes on from there; r->step: where that step stands now */
  const Run was = ct.run;
  ct.run = *r;
  int ok = run_sum() == sum;
  const JVal *s = !ok && chapter() && r->state != RUN_EDIT ? steps(NULL) : NULL;
  for (int i = 0, n = 0; s && i < s->count; i++) {         /* steps were put in or taken out before it: it must be plain which one it is */
    ct.run.step = i;
    if (run_sum() == sum && !n++) r->step = i;
    ok = n == 1;
  }
  ct.run.step = r->step;
  if (ok && (r->state == RUN_SAY || r->state == RUN_EDIT) && !r->say.original) {
    const char *t = page(r->say.page, NULL);
    ok = t ? (size_t)r->say.from <= strlen(t) : !r->say.from;
  }
  ct.run = was;
  return ok;
}
void run_script(void) { if (ct.run.state == RUN_SAY || ct.run.state == RUN_EDIT) script_make(); }
void run_clear(void) { image_free(&button); button_of = -1; script = 0; }
void run_start(Kind kind, int index) {
  ct.run.chapter = kind == K_CHAPTER ? index + 1 : 0;
  ct.run.battle = kind == K_BATTLE ? index + 1 : 0;
  ct.run.step = ct.run.over = ct.run.picked = ct.run.dark = 0;
}
int run_dark(void) { return ct.run.dark && ct.run.state >= RUN_FADE && ct.run.state <= RUN_TO_MENU; }
int run_named(const char *ref) {                           /* for tools: from any screen */
  Kind k = K_CHAPTER;
  const Ent *e = ent_find(k, ref, NULL);
  if (!e) e = ent_find(k = K_BATTLE, ref, NULL);
  if (!e) return -1;
  run_start(k, e->index);
  ct.run.state = RUN_TO_MENU;                              /* the menu leaves the screen as a battle expects it; nobody sees it */
  ct.run.dark = 1;
  W(0) = M_MENU;
  W(2) = W(4) = W(6) = 0;
  return 0;
}
/* somebody is picked: -1 as it says, or the fighter the battle names for the other side */
int run_picked(void) { return ct.run.state == RUN_SELECT && ++ct.run.picks == 2 ? fighter_field(battle(), "opponent", 4) : -1; }
int run_picks_for_com(void) { return ct.run.state == RUN_SELECT && ct.run.picks >= 1; }
void run_frame(void) {
  Kind k;
  if (ct.run.state == RUN_EDIT && W(0) != M_STORY) ct.run.state = RUN_NONE;
  if (ct.run.state <= RUN_MENU) story_frame(); else ct.main_seen = W(0);
  switch (ct.run.state) {
    case RUN_EDIT: say_frame(); break;
    case RUN_MENU: if (W(0) != M_MENU || W(2) != S_TOP) ct.run.state = RUN_NONE; break;
    case RUN_SLIDE:
      if (W(0) == M_MENU && W(2) != S_TOP) {
        const Ent *e = entry(ct.run.shown, &k);
        if (!e) { ct.run.state = RUN_NONE; break; }
        run_start(k, e->index);
        step_go(1);
      }
      break;
    case RUN_FADE: if (W(0) == M_BATTLE_SETUP) step_go(0); break;
    case RUN_TO_MENU:
      if (W(0) == M_MENU && W(2) == S_TOP) step_go(2);
      else if (ct.run.dark && W(0) && W(0) != M_MENU) { W(0) = M_MENU; W(2) = W(4) = W(6) = 0; }   /* asked for while the game was starting, which clears its memory */
      break;
    case RUN_LEAVE: if (W(0) == M_MENU && W(2) != S_TOP) select_go(); break;
    case RUN_SELECT:
      if (W(0) == M_MENU && W(2) == S_VERSUS) {
        const int one = W(0x24E);
        ct.run.picked = one + 1;
        sides(one);
        ct.run.state = RUN_VERSUS;
      } else if (W(0) != M_MENU || W(2) == S_TOP) ct.run.state = RUN_NONE;   /* the player went back */
      break;
    case RUN_VERSUS: if (W(0) == M_BATTLE_SETUP) { sides(ct.run.picked - 1); battle_go(); } break;
    case RUN_BATTLE: if (W(0) != M_BATTLE && W(0) != M_BATTLE_SETUP) step_over(W(0x12A) == 0); break;
    case RUN_SAY: if (W(0) == M_STORY) say_frame(); else step_over(1); break;
    default: break;
  }
}
int on_song(u32 at, GameRegs *q) {
  (void)at;
  const Ent *b = ct_on ? run_battle() : NULL;
  if (!b) return 0;
  const Pack *p = NULL;
  const JVal *s = ent_get(b, "song", &p);
  if (s && s->type == J_STR) { song_next(song_ref(s, p)); return 0; }
  if (!s && ct.run.edit) return 0;
  q->x = (u16)(3 * (s && s->type == J_NUM ? int_of(s->num) & 0xFFFF : W(0x128)));
  return 2;
}
