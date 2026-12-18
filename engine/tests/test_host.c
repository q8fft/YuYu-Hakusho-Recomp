/* test_host.c - the host's options (engine/rt/options.def, HOST) with real SDL gamepads (virtual ones), keys, windows and sound devices, in a hidden
 * window: who holds which button, standing still, where the window opens, the picture's shape, the sound device.
 * Keys and devices are pressed and plugged in through functions inside the static SDL library; this is why the test is linked with it.
 * --control: no option is set, and the first table is expected wrongly: each part must fail. Exit 0 all held, 1 not, 77 a real gamepad is in the way.
 * Holds no game data. */
#include <math.h>
#include "../host/eng_host.c"

bool SDL_SendKeyboardKey(Uint64 t, SDL_KeyboardID id, int raw, SDL_Scancode c, bool down);
void *SDL_AddAudioDevice(bool recording, const char *name, const SDL_AudioSpec *spec, void *handle);
void SDL_AudioDeviceDisconnected(void *device);

static int control, fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("%s %d: ", control ? "found" : "FAIL", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static void set(int id, const char *v) { if (!control && opt_set(id, v)) { printf("FAIL: not set: %d %s\n", id, v); fails++; } }
static void key(SDL_Scancode c, int down) { SDL_SendKeyboardKey(0, 1, 0, c, down); }

static SDL_Joystick *joy[4];
static void plug(int k) {
  SDL_VirtualJoystickDesc d;
  SDL_INIT_INTERFACE(&d);
  d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  d.naxes = SDL_GAMEPAD_AXIS_COUNT;
  d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  d.name = "a test's pad";
  joy[k] = SDL_OpenJoystick(SDL_AttachVirtualJoystick(&d));
  if (!joy[k]) { printf("missing: virtual gamepads (%s)\n", SDL_GetError()); exit(77); }
}
static void unplug(int k) { const SDL_JoystickID id = SDL_GetJoystickID(joy[k]); SDL_CloseJoystick(joy[k]); joy[k] = NULL; SDL_DetachVirtualJoystick(id); }
static void all_up(void) {
  for (int c = 4; c < 232; c++) key((SDL_Scancode)c, 0);
  for (int k = 0; k < 4; k++) if (joy[k]) {
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) SDL_SetJoystickVirtualButton(joy[k], b, false);
    for (int x = 0; x < SDL_GAMEPAD_AXIS_COUNT; x++) SDL_SetJoystickVirtualAxis(joy[k], x, x >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? -32768 : 0);
  }
}
static int run(EngHostFrameFn fn, EngHostStats *st) {
  EngHostCfg c = {.title = "test", .scale = 2, .hidden = 1, .hz = 500};
  int at = 0;
  const int rc = eng_host_run(&c, fn, &at, st);
  for (int k = 0; k < 4; k++) joy[k] = NULL;
  return rc;
}

/* ---- buttons: a list of what is held, and what must reach the game three frames later ---------------------------- */
typedef struct { int kind, k, code, value; uint16_t p1, p2; } Press;     /* kind: 0 nothing, 1 key, 2 button of pad k, 3 axis of pad k, 4 unplug k, 5 plug k, 6 key looked at at once (SDL lets go of a right Shift Windows does not hold); value 9: held together with the next one */
static const Press *list;
static int presses(void *ctx) {
  int *at = ctx;
  const int i = *at / 4, step = (*at)++ % 4;
  const Press *p = &list[i];
  if (p->kind < 0) return 99;
  if (step == 0) {
    if (!i || list[i - 1].value != 9) all_up();
    if (p->kind == 1) key((SDL_Scancode)p->code, 1);
    if (p->kind == 2) SDL_SetJoystickVirtualButton(joy[p->k], p->code, true);
    if (p->kind == 3) SDL_SetJoystickVirtualAxis(joy[p->k], p->code, (Sint16)p->value);
    if (p->kind == 4) unplug(p->k);
    if (p->kind == 5) plug(p->k);
    if (p->kind == 6) { uint16_t now[2]; key((SDL_Scancode)p->code, 1); input_read(now); CHECK(now[0] == p->p1 && now[1] == p->p2, "press %d: %04X %04X", i, now[0], now[1]); }
  }
  if (step == 3 && p->value != 9 && p->kind != 6) CHECK(eng_input.pad[0] == (control && list[i].p1 ? p->p1 ^ 1 : p->p1) && eng_input.pad[1] == p->p2, "press %d: %04X %04X, not %04X %04X", i, eng_input.pad[0], eng_input.pad[1], p->p1, p->p2);
  return 0;
}
#define K(c, a, b) {1, 0, SDL_SCANCODE_##c, 0, a, b}
#define B(k, c, a, b) {2, k, SDL_GAMEPAD_BUTTON_##c, 0, a, b}
#define X(k, c, v, a, b) {3, k, SDL_GAMEPAD_AXIS_##c, v, a, b}
static const Press AS_BEFORE[] = {                       /* 1.2's table, written down from its source */
  {5, 0, 0, 0, 0, 0}, {5, 1, 0, 0, 0, 0}, {5, 2, 0, 0, 0, 0},
  K(UP, 0x0800, 0), K(DOWN, 0x0400, 0), K(LEFT, 0x0200, 0), K(RIGHT, 0x0100, 0), K(Z, 0x8000, 0), K(X, 0x0080, 0), K(A, 0x4000, 0), K(S, 0x0040, 0),
  K(Q, 0x0020, 0), K(W, 0x0010, 0), K(RETURN, 0x1000, 0), {6, 0, SDL_SCANCODE_RSHIFT, 0, 0x2000, 0}, K(BACKSPACE, 0x2000, 0), K(LSHIFT, 0, 0), K(I, 0, 0),
  {1, 0, SDL_SCANCODE_LALT, 9, 0, 0}, {1, 0, SDL_SCANCODE_LEFT, 9, 0, 0}, K(RIGHT, 0x0300, 0),
  B(0, SOUTH, 0x8000, 0), B(0, EAST, 0x0080, 0), B(0, WEST, 0x4000, 0), B(0, NORTH, 0x0040, 0), B(0, LEFT_SHOULDER, 0x0020, 0), B(0, RIGHT_SHOULDER, 0x0010, 0),
  B(0, START, 0x1000, 0), B(0, BACK, 0x2000, 0), B(0, DPAD_UP, 0x0800, 0), B(0, DPAD_DOWN, 0x0400, 0), B(0, DPAD_LEFT, 0x0200, 0), B(0, DPAD_RIGHT, 0x0100, 0),
  B(0, GUIDE, 0, 0), B(1, SOUTH, 0, 0x8000), B(1, DPAD_LEFT, 0, 0x0200), B(1, START, 0, 0x1000), B(2, SOUTH, 0, 0),
  X(0, LEFTX, 16000, 0, 0), X(0, LEFTX, 16001, 0x0100, 0), X(0, LEFTX, -16001, 0x0200, 0), X(0, LEFTX, -16000, 0, 0), X(0, LEFTY, -32768, 0x0800, 0), X(1, LEFTY, 32767, 0, 0x0400),
  X(0, RIGHTX, 32767, 0, 0), X(0, LEFT_TRIGGER, 32767, 0, 0),
  {4, 0, 0, 0, 0, 0}, B(2, SOUTH, 0x8000, 0), B(1, SOUTH, 0, 0x8000),        /* the third one waited, and takes the place of the first */
  {5, 0, 0, 0, 0, 0}, {4, 1, 0, 0, 0, 0}, B(0, EAST, 0, 0x0080), {-1, 0, 0, 0, 0, 0}};
static const Press SPLIT[] = {                           /* two at one keyboard, and one gamepad for the second player */
  {5, 0, 0, 0, 0, 0}, K(I, 0x0800, 0), K(UP, 0, 0x0800), K(COMMA, 0x8000, 0), K(KP_ENTER, 0, 0x1000), K(Z, 0, 0), {1, 0, SDL_SCANCODE_I, 9, 0, 0}, K(UP, 0x0800, 0x0800),
  B(0, SOUTH, 0, 0x8000), X(0, LEFT_TRIGGER, 32767, 0, 0x0020), X(0, LEFTX, 9000, 0, 0x0100), X(0, LEFTX, 7999, 0, 0),
  {2, 0, SDL_GAMEPAD_BUTTON_DPAD_LEFT, 9, 0, 0}, B(0, DPAD_RIGHT, 0, 0), {-1, 0, 0, 0, 0, 0}};

/* ---- standing still ---------------------------------------------------------------------------------------------------- */
static Uint64 last, gap;
static int what_stops, what_goes_on;
static Uint32 SDLCALL later(void *ctx, SDL_TimerID id, Uint32 ms) {
  (void)ctx; (void)id; (void)ms;
  SDL_Event e = {.type = (Uint32)what_goes_on};
  if (what_goes_on == SDL_EVENT_KEY_DOWN) e.key.scancode = SDL_SCANCODE_SPACE;
  SDL_PushEvent(&e);
  return 0;
}
static int stands(void *ctx) {
  int *at = ctx;
  const Uint64 now = SDL_GetTicks();
  if (*at && now - last > gap) gap = now - last;
  last = now;
  if (*at == 5) plug(0);
  if (*at == 40) {
    if (what_stops) { SDL_Event e = {.type = (Uint32)what_stops}; SDL_PushEvent(&e); } else unplug(0);
    SDL_AddTimer(600, later, NULL);
  }
  return ++*at > 500 ? 99 : 0;
}

/* ---- the window ---------------------------------------------------------------------------------------------------------- */
static SDL_Rect found, put_at;
static int window_now(void *ctx) {
  int *at = ctx, n = 0;
  SDL_Window **w = SDL_GetWindows(&n);
  if (n && *at == 2) { SDL_GetWindowSize(w[0], &found.w, &found.h); SDL_GetWindowPosition(w[0], &found.x, &found.y); }
  if (n && *at == 3 && put_at.w) { SDL_SetWindowSize(w[0], put_at.w, put_at.h); SDL_SetWindowPosition(w[0], put_at.x, put_at.y); }
  SDL_free(w);
  return ++*at > 40 ? 99 : 0;
}
static int pointer[3];
static int pointer_now(void *ctx) {
  int *at = ctx;
  SDL_Event e = {.type = *at == 5 ? SDL_EVENT_WINDOW_ENTER_FULLSCREEN : SDL_EVENT_WINDOW_LEAVE_FULLSCREEN};
  if (*at == 5 || *at == 10) SDL_PushEvent(&e);
  if (*at == 4) pointer[0] = SDL_CursorVisible();
  if (*at == 9) pointer[1] = SDL_CursorVisible();
  if (*at == 14) pointer[2] = SDL_CursorVisible();
  return ++*at > 15 ? 99 : 0;
}

/* ---- the picture: black and white columns and lines, one pixel of the game each, drawn into w x h ---------------- */
static int wants_w, wants_h, box[4], mixed, wrong;
static int shape(void *ctx) {
  int *at = ctx, n = 0;
  if ((*at)++ < 2) return 0;
  SDL_Window **ws = SDL_GetWindows(&n);
  SDL_Renderer *ren = SDL_GetRenderer(ws[0]);
  SDL_free(ws);
  EngFrame *fr = eng_frame();
  for (int y = 0; y < fr->h; y++) for (int x = 0; x < fr->w; x++) { const uint8_t v = (x * ENG_FRAME_W / fr->w + y * ENG_FRAME_H / fr->h) & 1 ? 255 : 60; uint8_t *p = (uint8_t *)fr->rgba + 4 * (y * fr->w + x); p[0] = p[1] = p[2] = v; p[3] = 255; }
  SDL_Texture *to = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, wants_w, wants_h), *tex = texture_for(ren, fr->w, fr->h);
  SDL_UpdateTexture(tex, NULL, fr->rgba, fr->w * 4);
  SDL_SetRenderTarget(ren, to);
  show(ren, tex, fr);
  SDL_Surface *s = SDL_RenderReadPixels(ren, NULL), *c = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32) : NULL;
  SDL_SetRenderTarget(ren, NULL);
  box[0] = wants_w; box[1] = wants_h; box[2] = box[3] = -1; mixed = wrong = 0;
  for (int y = 0; c && y < c->h; y++) for (int x = 0; x < c->w; x++) {
    const uint8_t v = ((uint8_t *)c->pixels)[y * c->pitch + 4 * x];
    if (!v) continue;
    if (x < box[0]) box[0] = x;
    if (y < box[1]) box[1] = y;
    if (x > box[2]) box[2] = x;
    if (y > box[3]) box[3] = y;
  }
  box[2] -= box[0] - 1; box[3] -= box[1] - 1;
  for (int y = 0; c && y < box[3]; y++) for (int x = 0; x < box[2]; x++) {     /* the middle of each must be its own colour alone */
    const double gx = (x + 0.5) * ENG_FRAME_W / box[2], gy = (y + 0.5) * ENG_FRAME_H / box[3], ox = fabs(gx - floor(gx) - 0.5), oy = fabs(gy - floor(gy) - 0.5);
    const int v = ((uint8_t *)c->pixels)[(y + box[1]) * c->pitch + 4 * (x + box[0])], is = ((int)gx + (int)gy) & 1 ? 255 : 60;
    if (v != 255 && v != 60) mixed++;
    if (ox < 0.5 - 0.51 * ENG_FRAME_W / box[2] && oy < 0.5 - 0.51 * ENG_FRAME_H / box[3] && abs(v - is) > 3) wrong++;
  }
  SDL_DestroySurface(s); SDL_DestroySurface(c);
  SDL_DestroyTexture(to);
  return 99;
}
static void shape_is(const char *fit, const char *pixel, int w, int h, int bw, int bh, int clean) {
  set(OPT_fit, fit); set(OPT_pixel, pixel);
  wants_w = w; wants_h = h;
  run(shape, NULL);
  CHECK(abs(box[2] - bw) <= !clean && abs(box[3] - bh) <= !clean && abs(box[0] - (w - bw) / 2) < 2 && abs(box[1] - (h - bh) / 2) < 2, "%s %s in %d x %d: %d x %d at %d %d, not %d x %d", fit, pixel, w, h, box[2], box[3], box[0], box[1], bw, bh);
  CHECK(!wrong, "%s %s in %d x %d: %d pixels are not their own colour", fit, pixel, w, h, wrong);
  CHECK(clean ? !mixed : 1, "%s %s in %d x %d: %d mixed pixels", fit, pixel, w, h, mixed);
}

/* ---- sound ---------------------------------------------------------------------------------------------------------------- */
static int heard[4];
static void *second;
static const char *now_on(void) { static char t[100]; const char *s = as ? SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(as)) : "none"; SDL_snprintf(t, sizeof t, "%s", s ? s : "?"); return t; }
static char names[4][100];
static int devices(void *ctx) {
  static int from_now;
  int *at = ctx;
  const SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, 48000};
  static int handle;
  const int step = (*at)++;
  if (step == 10) { SDL_strlcpy(names[0], now_on(), 100); from_now = SDL_GetAtomicInt(&audio_frames); }
  if (step == 60) { heard[0] = SDL_GetAtomicInt(&audio_frames) - from_now; second = SDL_AddAudioDevice(false, "The Second Speaker", &spec, &handle); }
  if (step == 70) { SDL_strlcpy(names[1], now_on(), 100); from_now = SDL_GetAtomicInt(&audio_frames); }
  if (step == 120) { heard[1] = SDL_GetAtomicInt(&audio_frames) - from_now; SDL_AudioDeviceDisconnected(second); }
  if (step == 130) { SDL_strlcpy(names[2], now_on(), 100); from_now = SDL_GetAtomicInt(&audio_frames); }
  if (step == 180) { heard[2] = SDL_GetAtomicInt(&audio_frames) - from_now; if (!control) { SDL_DestroyAudioStream(as); as = NULL; on_device = 0; second = SDL_AddAudioDevice(false, "Another", &spec, &names); } }   /* as when there was none at the start */
  if (step == 190) from_now = SDL_GetAtomicInt(&audio_frames);
  if (step == 240) { heard[3] = control ? 0 : SDL_GetAtomicInt(&audio_frames) - from_now; return 99; }
  return 0;
}
/* the one asked for comes while the game stands still: nobody may take sound then */
static int while_still[2];
static Uint32 SDLCALL comes(void *c, SDL_TimerID i, Uint32 ms) {
  (void)c; (void)i; (void)ms;
  static const SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, 48000};
  static int handle;
  second = SDL_AddAudioDevice(false, "The Second Speaker", &spec, &handle);
  while_still[0] = SDL_GetAtomicInt(&audio_frames);
  return 0;
}
static Uint32 SDLCALL back(void *c, SDL_TimerID i, Uint32 ms) {
  (void)c; (void)i; (void)ms;
  while_still[1] = SDL_GetAtomicInt(&audio_frames);
  SDL_Event e = {.type = SDL_EVENT_WINDOW_FOCUS_GAINED};
  SDL_PushEvent(&e);
  return 0;
}
static int device_while_still(void *ctx) {
  int *at = ctx;
  if (++*at == 20) { SDL_Event e = {.type = SDL_EVENT_WINDOW_FOCUS_LOST}; SDL_PushEvent(&e); SDL_AddTimer(400, comes, NULL); SDL_AddTimer(1100, back, NULL); }
  if (*at == 60) SDL_strlcpy(names[3], now_on(), 100);
  return *at > 60 ? 99 : 0;
}
static void silence(float *lr, int frames, void *ctx) { (void)ctx; memset(lr, 0, sizeof(float) * 2 * (size_t)frames); }

static int parts, parts_failed;
static void part(const char *name) {
  static const char *was_name;
  static int was_fails;
  if (was_name) { parts++; parts_failed += fails > was_fails; printf("%-14s %s\n", was_name, fails > was_fails ? control ? "found" : "FAILED" : "held"); }
  was_name = name; was_fails = fails;
}
int main(int argc, char **argv) {
  control = argc > 1 && !strcmp(argv[1], "--control");
  setvbuf(stdout, NULL, _IONBF, 0);
  opt_settle();
  SDL_setenv_unsafe(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1", 1);   /* a hint would end with the first SDL_Quit */
  if (!SDL_Init(SDL_INIT_GAMEPAD)) return 77;
  SDL_Delay(300); SDL_PumpEvents();
  if (SDL_HasGamepad()) { printf("missing: a computer without a gamepad for this test\n"); return 77; }
  SDL_Quit();
  EngHostStats st;

  part("as before"); list = AS_BEFORE; run(presses, NULL);
  part("own keys");
  set(OPT_p1_up, "I"); set(OPT_p1_b, "Comma"); set(OPT_p2_up, "Up, pad:dpup"); set(OPT_p2_start, "Keypad Enter"); set(OPT_p2_l, "pad:lefttrigger+");
  set(OPT_p1_pad, "0"); set(OPT_p2_pad, "1"); set(OPT_stick, "8000"); set(OPT_opposite, "none");
  list = SPLIT; run(presses, NULL);
  opt_set(OPT_p1_pad, "1");

  part("stands still");
  what_stops = SDL_EVENT_WINDOW_FOCUS_LOST; what_goes_on = SDL_EVENT_WINDOW_FOCUS_GAINED; gap = 0;
  if (!control) { run(stands, &st); CHECK(gap < 300, "focus lost without the option: still for %d ms", (int)gap); }
  set(OPT_pause_focus, "yes"); gap = 0; run(stands, &st);
  CHECK(gap > 450 && gap < 900, "focus lost: still for %d ms", (int)gap);
  what_stops = 0; what_goes_on = SDL_EVENT_KEY_DOWN; gap = 0;
  if (!control) { run(stands, &st); CHECK(gap < 300, "gamepad gone without the option: still for %d ms", (int)gap); }
  set(OPT_pause_pad, "yes"); gap = 0; run(stands, &st);
  CHECK(gap > 450 && gap < 900, "gamepad gone: still for %d ms", (int)gap);

  part("window");
  char f[2000];
  window_file(f, sizeof f);
  SDL_RemovePath(f);
  put_at = (SDL_Rect){70, 80, 700, 500};
  if (!control) { run(window_now, NULL); CHECK(found.w == 512 && found.h == 448 && !SDL_GetPathInfo(f, NULL), "without the option: %d x %d", found.w, found.h); }
  set(OPT_window_memory, "yes");
  run(window_now, NULL); put_at.w = 0; run(window_now, NULL);
  CHECK(found.x == 70 && found.y == 80 && found.w == 700 && found.h == 500, "opened at %d %d, %d x %d", found.x, found.y, found.w, found.h);
  SDL_SaveFile(f, "-30000 -30000 650 480\n", 22); run(window_now, NULL);
  CHECK(found.x > -5000 && found.y > -5000 && found.w == 650 && found.h == 480, "a screen that is gone: at %d %d, %d x %d", found.x, found.y, found.w, found.h);
  SDL_SaveFile(f, "x 1 2", 5); run(window_now, NULL);
  if (!control) CHECK(found.w == 512 && found.h == 448, "a damaged file: %d x %d", found.w, found.h);
  SDL_RemovePath(f);
  opt_set(OPT_window_memory, "no");
  set(OPT_display, "1"); run(window_now, NULL);

  part("pointer");
  if (!control) { run(pointer_now, NULL); CHECK(pointer[0] && pointer[1] && pointer[2], "without the option"); }
  set(OPT_hide_pointer, "yes"); run(pointer_now, NULL);
  CHECK(pointer[0] && !pointer[1] && pointer[2], "seen in the window %d, in full screen %d, after it %d", pointer[0], pointer[1], pointer[2]);

  part("picture");
  if (!control) { shape_is("whole", "square", 1920, 1080, 1024, 896, 1); shape_is("whole", "square", 200, 200, 200, 175, 0); shape_is("fill", "square", 1536, 1344, 1536, 1344, 1); }
  shape_is("fill", "square", 1920, 1080, 1234, 1080, 0);
  shape_is("fill", "tv", 1920, 1080, 1411, 1080, 0);
  shape_is("whole", "tv", 1920, 1080, 1170, 896, 0);
  shape_is("fill", "tv", 800, 1000, 800, 613, 0);

  part("sound");
  set(OPT_audio_device, "second speaker");
  eng_audio_set_source(silence, NULL, 48000);
  run(devices, &st);
  CHECK(SDL_strcmp(names[0], "The Second Speaker") && !SDL_strcmp(names[1], "The Second Speaker") && SDL_strcmp(names[2], "The Second Speaker"), "on \"%s\", then \"%s\", then \"%s\"", names[0], names[1], names[2]);
  CHECK(heard[0] > 0 && heard[1] > 0 && heard[2] > 0 && heard[3] > 0, "pulled: %d %d %d %d", heard[0], heard[1], heard[2], heard[3]);
  set(OPT_pause_focus, "yes");
  run(device_while_still, &st);
  CHECK(while_still[1] - while_still[0] < 4800, "a device came while the game stood still: %d frames pulled", while_still[1] - while_still[0]);
  CHECK(!SDL_strcmp(names[3], "The Second Speaker"), "then on \"%s\"", names[3]);
  part(NULL);
  printf("host: %d of %d parts %s\n", control ? parts_failed : parts - parts_failed, parts, control ? "found something, as each must" : "held");
  return control ? parts_failed == parts : fails > 0;
}
