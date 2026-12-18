/* input.c - input.h. Holds no game data. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eng_rt.h"
#include "input.h"
#include "options.h"

enum { BUTTONS = 12 };
static const uint16_t BIT[BUTTONS] = {ENG_PAD_UP, ENG_PAD_DOWN, ENG_PAD_LEFT, ENG_PAD_RIGHT, ENG_PAD_A, ENG_PAD_B, ENG_PAD_X, ENG_PAD_Y,
                                      ENG_PAD_L, ENG_PAD_R, ENG_PAD_START, ENG_PAD_SELECT};   /* as options.def has them */
typedef struct { uint8_t player, what; int16_t code, sign; uint16_t bit; } Source;
enum { KEY, BUTTON, AXIS };
static Source *from;
static int sources, stick, seat[2], neutral;
static SDL_Gamepad **pads;                      /* by place, in the order they came; a place that is left stays empty until somebody takes it */
static int places;

static void add(int player, int what, int code, int sign, uint16_t bit) {
  Source *q = realloc(from, (size_t)(sources + 1) * sizeof *q);
  if (!q) return;
  from = q;
  from[sources++] = (Source){(uint8_t)player, (uint8_t)what, (int16_t)code, (int16_t)sign, bit};
}
static int source(int player, char *s, uint16_t bit) {
  if (strncmp(s, "pad:", 4)) {
    const SDL_Scancode c = SDL_GetScancodeFromName(strcmp(s, "Comma") ? s : ",");
    if (c == SDL_SCANCODE_UNKNOWN) return 0;
    add(player, KEY, c, 0, bit);
    return 1;
  }
  s += 4;
  const SDL_GamepadButton b = SDL_GetGamepadButtonFromString(s);
  if (b != SDL_GAMEPAD_BUTTON_INVALID) { add(player, BUTTON, b, 0, bit); return 1; }
  const size_t n = strlen(s);
  if (n < 2 || (s[n - 1] != '+' && s[n - 1] != '-')) return 0;
  const int sign = s[n - 1] == '+' ? 1 : -1;
  s[n - 1] = 0;
  const SDL_GamepadAxis a = SDL_GetGamepadAxisFromString(s);
  if (a == SDL_GAMEPAD_AXIS_INVALID) return 0;
  add(player, AXIS, a, sign, bit);
  return 1;
}
void input_open(void) {
  sources = 0;
  stick = opt_i(OPT_stick);
  neutral = !strcmp(opt_s(OPT_opposite), "none");
  seat[0] = opt_i(OPT_p1_pad);
  seat[1] = opt_i(OPT_p2_pad);
  for (int k = 0; k < 2 * BUTTONS; k++) {
    char *list = SDL_strdup(opt_s(OPT_p1_up + k));
    for (char *s = list, *next; s; s = next) {
      if ((next = strchr(s, ',')) != NULL) *next++ = 0;
      while (*s == ' ') s++;
      for (size_t n = strlen(s); n && s[n - 1] == ' ';) s[--n] = 0;
      if (*s && !source(k / BUTTONS, s, BIT[k % BUTTONS])) fprintf(stderr, "yyh: player %d has no button from \"%s\": it is neither a key's name nor pad: with a button or an axis (docs/OPTIONS.md)\n", k / BUTTONS + 1, s);
    }
    SDL_free(list);
  }
}
void input_close(void) {
  for (int i = 0; i < places; i++) if (pads[i]) SDL_CloseGamepad(pads[i]);
  free(pads); pads = NULL; places = 0;
  free(from); from = NULL; sources = 0;
}

static int held(int place) { return place == seat[0] - 1 || place == seat[1] - 1; }
int input_event(const SDL_Event *e) {
  int at;
  if (e->type == SDL_EVENT_GAMEPAD_ADDED) {
    for (at = 0; at < places; at++) if (pads[at] && SDL_GetGamepadID(pads[at]) == e->gdevice.which) return 0;
    for (at = 0; at < places && pads[at]; at++) {}
    if (at == places) {
      SDL_Gamepad **q = realloc(pads, (size_t)(places + 1) * sizeof *q);
      if (!q) return 0;
      (pads = q)[places++] = NULL;
    }
    pads[at] = SDL_OpenGamepad(e->gdevice.which);
    return pads[at] && held(at) ? 2 : 0;
  }
  if (e->type != SDL_EVENT_GAMEPAD_REMOVED) return 0;
  for (at = 0; at < places; at++) if (pads[at] && SDL_GetGamepadID(pads[at]) == e->gdevice.which) break;
  if (at == places) return 0;
  SDL_CloseGamepad(pads[at]);
  pads[at] = NULL;
  if (!held(at)) return 0;
  for (int k = 0; k < places; k++) if (pads[k] && !held(k)) { pads[at] = pads[k]; pads[k] = NULL; return 0; }   /* one that waited takes his place */
  return 1;
}

void input_read(uint16_t pad[2]) {
  const bool *keys = SDL_GetKeyboardState(NULL);
  pad[0] = pad[1] = 0;
  for (int i = 0; i < sources; i++) {
    const Source *s = &from[i];
    const int at = seat[s->player] - 1;
    SDL_Gamepad *g = at >= 0 && at < places ? pads[at] : NULL;
    int on = 0;
    if (s->what == KEY) on = keys[s->code] && !(s->code == SDL_SCANCODE_RETURN && (SDL_GetModState() & SDL_KMOD_ALT));   /* Alt+Enter = full screen */
    else if (g && s->what == BUTTON) on = SDL_GetGamepadButton(g, (SDL_GamepadButton)s->code);
    else if (g) on = SDL_GetGamepadAxis(g, (SDL_GamepadAxis)s->code) * s->sign > stick;
    if (on) pad[s->player] |= s->bit;
  }
  for (int p = 0; p < 2 && neutral; p++) {
    if ((pad[p] & (ENG_PAD_LEFT | ENG_PAD_RIGHT)) == (ENG_PAD_LEFT | ENG_PAD_RIGHT)) pad[p] &= (uint16_t)~(ENG_PAD_LEFT | ENG_PAD_RIGHT);
    if ((pad[p] & (ENG_PAD_UP | ENG_PAD_DOWN)) == (ENG_PAD_UP | ENG_PAD_DOWN)) pad[p] &= (uint16_t)~(ENG_PAD_UP | ENG_PAD_DOWN);
  }
}
