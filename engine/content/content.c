/* content.c - content.h: loads the packs and answers the places in the game's logic that ask for content
 * (tools/lift816/overrides/content.json). Holds no game data. */
#include "content.h"

#include <stdlib.h>
#include <string.h>
#include "ct.h"
#include "eng_audio.h"
#include "files.h"
#include "png.h"
#include "sprites.h"
#include "song.h"
#include "text.h"
#include "wav.h"

CtState ct;
int ct_on;
static int forced[RECS];
static struct { unsigned long entered, commits, own_scenes, hits; } seen;
void stance_clear(void);

/* ---- sounds ------------------------------------------------------------------------------------------------------------------- */
static struct Sound { char *path, *name; int state; Wav w; } **wavs;   /* state 0: not read yet, 1 read, -1 it cannot be (said once) */
static int nwavs;
void sounds_clear(void) {
  eng_audio_stop_pcm(-1);
  for (int i = 0; i < nwavs; i++) { wav_free(&wavs[i]->w); free(wavs[i]->path); free(wavs[i]->name); free(wavs[i]); }
  free(wavs);
  wavs = NULL;
  nwavs = 0;
}
/* the file as it is remembered, NULL: no memory, or no name inside the pack */
static struct Sound *sound_of(const Pack *p, const char *s) {
  char *path = pack_file(p, s);
  if (!path) return NULL;
  int i = 0;
  while (i < nwavs && strcmp(wavs[i]->path, path)) i++;
  if (i < nwavs) free(path);
  else {
    void *q = realloc(wavs, (size_t)(nwavs + 1) * sizeof *wavs);
    if (q) wavs = q;
    if (!q || !(wavs[nwavs] = calloc(1, sizeof **wavs))) { free(path); return NULL; }
    wavs[nwavs]->path = path;
    wavs[nwavs]->name = file_path(p->id, s);
    nwavs++;
  }
  return wavs[i];
}
static int sound_read(struct Sound *s, char *err, size_t errn) {   /* 0: its samples are there; -1 and a sentence, the first time */
  *err = 0;
  if (!s->state) s->state = wav_load(s->path, &s->w, err, errn) ? -1 : 1;
  return s->state > 0 ? 0 : -1;
}
/* every sound a pack names is looked at when the pack is loaded: its header only */
static void sounds_check(const Pack *p, const JVal *v) {
  for (const JVal *c = v ? v->child : NULL; c; c = c->next) {
    const size_t n = c->type == J_STR ? strlen(c->str) : 0;
    if (n > 4 && !_stricmp(c->str + n - 4, ".wav")) {
      char err[300];
      struct Sound *s = sound_of(p, c->str);
      Wav w;
      if (s && !s->state && wav_check(s->path, &w, err, sizeof err)) { s->state = -1; ct_error(p, c->line, "%s", err); continue; }
      if (s && !s->state && w.said) ct_warn(p, c->line, "%s says it has %llu samples and holds %llu; the %llu are played", c->str, (unsigned long long)w.said, (unsigned long long)w.frames, (unsigned long long)w.frames);
      if (s && !s->state && (w.rate < 1000 || w.rate > 768000)) ct_warn(p, c->line, "%s: it says it has %.0f samples a second, far from what sound files have (8,000 to 192,000); it is played as it says", c->str, w.rate);
    }
    sounds_check(p, c);
  }
}
/* every picture a pack names, at load: what the battle would say of it only when it is first shown. Its pixels are read then */
static int device_name(const char *s) {                    /* a name Windows keeps for a device, in any folder, with any ending */
  static const char *const DEV[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
  for (const char *a = s; *a;) {
    size_t n = strcspn(a, "/\\"), b = strcspn(a, ".");
    if (b > n) b = n;
    while (b && a[b - 1] == ' ') b--;
    for (int i = 0; i < 6; i++) if (b == strlen(DEV[i]) && !_strnicmp(a, DEV[i], b)) return 1;
    if (b == 4 && (!_strnicmp(a, "COM", 3) || !_strnicmp(a, "LPT", 3)) && a[3] >= '0' && a[3] <= '9') return 1;
    a += n + (a[n] != 0);
  }
  return 0;
}
static void picture_check(const Pack *p, const JVal *v) {
  char err[300];
  char *path = device_name(v->str) ? NULL : pack_file(p, v->str);
  if (device_name(v->str)) ct_warn(p, v->line, "%s: Windows keeps this name for a device; no file can have it", v->str);
  else if (!path) ct_warn(p, v->line, "%s: a file is named by its place inside the pack", v->str);
  else if (!file_there(path)) ct_warn(p, v->line, "%s: there is no such file in the pack", v->str);
  else if (png_check(path, err, sizeof err)) ct_warn(p, v->line, "%s: %s", v->str, err);
  free(path);
}
static void pictures_check(const Pack *p, const JVal *v, int of) {   /* of: inside a picture's own object, where "file" names one */
  for (const JVal *c = v ? v->child : NULL; c; c = c->next) {
    const size_t n = c->type == J_STR ? strlen(c->str) : 0;
    if (n && ((n > 4 && !_stricmp(c->str + n - 4, ".png")) || (of && c->key && !strcmp(c->key, "file") && !(n > 4 && !_stricmp(c->str + n - 4, ".wav"))))) picture_check(p, c);
    const int pic = c->key && (!strcmp(c->key, "images") || !strcmp(c->key, "art") || !strcmp(c->key, "stance") || !strcmp(c->key, "fonts"));
    pictures_check(p, c, pic || (of && c->type == J_OBJ));
  }
}
static eng_audio_counts said;
static void sounds_say(void) {                          /* what the sound had to get over, once for each kind and load of packs */
  const eng_audio_counts *c = eng_audio_count();
  if (!memcmp(c, &said, sizeof said)) return;
  if (c->commands_lost && !said.commands_lost) ct_warn(NULL, 0, "more than 32 commands waited on one channel of the sound; the oldest were left out");
  if (c->tracks_stopped && !said.tracks_stopped) ct_warn(NULL, 0, "a song's data never comes to a note or a rest (4,096 steps); it was stopped there");
  if (c->clips_missing && !said.clips_missing) ct_warn(NULL, 0, "the saved state plays a sound of a pack that is not there now; it stays silent");
  said = *c;
}
static int sound_find(const char *name, eng_audio_clip *c) {   /* a saved state names it "pack/file" */
  char err[300];
  const char *file = strchr(name, '/');
  if (!file) return -1;
  const size_t n = (size_t)(file - name);
  for (int i = 0; i < packs_count(); i++) {
    if (strncmp(packs_at(i)->id, name, n) || packs_at(i)->id[n]) continue;
    struct Sound *s = sound_of(packs_at(i), file + 1);
    if (!s || sound_read(s, err, sizeof err)) return -1;
    c->samples = s->w.pcm; c->frames = s->w.frames; c->channels = s->w.channels; c->rate = s->w.rate;
    return 0;
  }
  return -1;
}
static const struct Sound *sound_get(const JVal *v, const Pack *p, float *gain) {
  const char *s = v->type == J_STR ? v->str : j_str(v, "file", NULL);
  if (!s) { ct_error(p, v->line, "a sound is named by its file or its id"); return NULL; }
  const Ent *e = strstr(s, ".wav") ? NULL : ent_find(K_SOUND, s, p);
  if (e) { if (gain) *gain = real_of(ent_num(e, "volume", *gain)); s = ent_str(e, "file", "", &p); }
  char err[300];
  struct Sound *w = sound_of(p, s);
  if (!w) ct_error(p, v->line, "there is no sound \"%s\"", s);
  if (w && sound_read(w, err, sizeof err)) { if (*err) ct_error(p, v->line, "%s", err); return NULL; }
  return w;
}
const Wav *ct_wav(const JVal *v, const Pack *p, float *gain) { const struct Sound *s = sound_get(v, p, gain); return s ? &s->w : NULL; }
/* channel 1-3: it stands in for one of the game's own effects there, and obeys what the game says to that channel; only then may it go
 * round ("loop": true, the second it goes back to, or [from, to]). 0: it is heard once */
#define LOUD 1e6f                                       /* far past the loudest there is; a saved state holds no more (aud_front.c) */
static void sound_play(const JVal *v, const Pack *p, int r, int channel, const JVal *loop) {
  const char *s = v->type == J_STR ? v->str : j_str(v, "file", "");
  if (!strncmp(s, "voice/", 6)) { snd_command(2, (u8)(0x20 + 16 * (r & 1) + (atoi(s + 6) & 15))); return; }
  float gain = v->type == J_OBJ ? real_of(j_num(v, "volume", 0.8)) : 0.8f;
  if (*s == '@') { snd_command(1, (u8)atoi(s + 1)); return; }        /* one of the game's own, by number */
  const struct Sound *w = sound_get(v, p, &gain);
  if (!w) return;
  gain = gain > LOUD ? LOUD : gain < -LOUD ? -LOUD : gain;
  eng_audio_clip c = {.samples = w->w.pcm, .frames = w->w.frames, .channels = w->w.channels, .rate = w->w.rate, .gain = gain, .channel = channel,
                      .name = w->name};
  if (v->type == J_OBJ && j_get(v, "loop")) loop = j_get(v, "loop");
  if (channel && loop && !(loop->type == J_BOOL && !loop->num)) {
    c.loop_end = (double)c.frames;
    if (loop->type == J_NUM) c.loop_at = loop->num * c.rate;
    if (loop->type == J_ARR && loop->count == 2) { c.loop_at = j_at(loop, 0)->num * c.rate; c.loop_end = j_at(loop, 1)->num * c.rate; }
    if (!(c.loop_at >= 0) || c.loop_end > (double)c.frames || !(c.loop_end - c.loop_at >= 64)) {
      ct_error(p, loop->line, "\"loop\" is not inside the sound (%.2f seconds)", (double)c.frames / c.rate);
      c.loop_at = 0; c.loop_end = c.frames >= 64 ? (double)c.frames : 0;
    }
  }
  eng_audio_play_pcm(&c);
}
void ct_sound(const JVal *v, const Pack *p, int r) { sound_play(v, p, r, 0, NULL); }
/* numbers from 0x20 on are the voices of the two fighters, 16 each: "voice": {"3": "file.wav"} of a fighter; any other is
 * changed for the whole game by "sounds": {"@N": ...} */
int content_sound(int channel, u8 v) {
  if (!ct_on || channel > 3) return 0;
  const int again = ct.heard[channel] == v;
  ct.heard[channel] = v;
  if (v < 0x40 && !again) eng_audio_channel_fade(channel, 0);          /* a pack's sound there ends as the game's own would: at a stop and at the next one */
  if (v >= 0x70 && v < 0x80) eng_audio_channel_fade(channel, 16 * (v & 15) / 62.5);   /* 16 ticks of the game's effect clock for each */
  if (!v || v >= 0x40) return 0;
  if (scene_silent()) return 1;
  char key[24];
  const Pack *p = NULL;
  const JVal *s = NULL, *loop = NULL;
  if (v >= 0x20) {
    const Fighter *f = ct.rec[v >> 4 & 1].active ? fighter_by(ct.rec[v >> 4 & 1].number) : NULL;
    snprintf(key, sizeof key, "voice.%d", v & 15);
    if (f) s = ent_get(f->e, key, &p);
  } else {
    snprintf(key, sizeof key, "@%d", v);
    const Ent *e = ent_find(K_SOUND, key, NULL);
    if (e) { s = ent_get(e, "file", &p); loop = ent_get(e, "loop", NULL); }
  }
  if (!s) return 0;
  if (!again) sound_play(s, p, v >> 4 & 1, channel, loop);
  return 1;
}

/* ---- packs ---------------------------------------------------------------------------------------------------------------------- */
void yc_unload(void) {
  messages_clear();
  text_clear();
  run_clear();
  stage_clear();
  scenes_clear();
  sprites_clear();
  stance_clear();
  select_reset();
  moves_clear();
  fighters_clear();
  rules_clear();
  songs_clear();
  sounds_clear();
  packs_clear();
  space_clear();
  memset(&ct, 0, sizeof ct);
  ct_on = 0;
  images_free_all();                                     /* the lists and the screen's pictures were emptied with the scenes */
}
int yc_load(const char *dir, const char *extra) {
  void *was = state_keep();                                /* loaded afresh in a running game: what is on goes on, found again by its names */
  yc_unload();
  packs_load(dir, extra, counter_name);
  if (packs_count()) {
    if (fighters_load()) ct_error(NULL, 0, "out of memory: no fighter of a pack is there");
    ct_on = 1;
    for (int i = 0; i < packs_count(); i++) { sounds_check(packs_at(i), packs_at(i)->doc.root); pictures_check(packs_at(i), packs_at(i)->doc.root, 0); }
    eng_audio_clip_finder(sound_find);
    songs_load();
  }
  state_back(was);
  if (ct_on && ct.song) snd_command(0, 1);                 /* its data is another one: it begins anew */
  return ct_error_count();
}
const char *yc_messages(void) { return ct_messages(); }
int yc_force(const char *s) {
  const int side = *s - '1';
  if (side < 0 || side > 1 || s[1] != '=') return -1;
  const Fighter *f = fighter_named(s + 2, NULL);
  const int n = f ? f->number : orig_number(s + 2);
  if (n < 0) return -1;
  forced[side] = n + 1;
  return 0;
}

void fighter_dress(int r) {                                /* its colours, the game's own way, and where scenes take them from */
  GameRegs q = {.y = (u16)(r * REC_STEP), .bank = 0x81};
  game_run(0x818500, 0, 0x81, 0, &q);
  memcpy(game_ram + 0x2600 + 32 * r, game_ram + 0x900 + 32 * r, 32);
  memcpy(game_ram + 0x2680 + 32 * r, game_ram + 0x980 + 32 * r, 32);
}
/* the second row of a new fighter's colours, which the game loads for the one he comes from by that one's number */
static void more_colors(int r) {
  const Fighter *f = RW(r, R_NUMBER) >= FIGHTER_NEW ? fighter_by(RW(r, R_NUMBER)) : NULL;
  const u32 from = f ? fighter_more_colors(f->kind, RW(r, R_SECOND)) : 0;
  u8 c[32];
  if (!from) return;
  for (u32 i = 0; i < 32; i++) c[i] = mem8(from + i);
  if (!memcmp(game_ram + 0x2680 + 32 * r, c, 32)) return;
  memcpy(game_ram + 0x2680 + 32 * r, c, 32);
  memcpy(game_ram + 0x980 + 32 * r, c, 32);
  const u16 lo = (u16)(0x180 + 32 * r), hi = (u16)(lo + 32);
  if (W(0xBC) > lo) W(0xBC) = lo;                         /* what of the colours goes to the screen next */
  if (W(0xBE) < hi) W(0xBE) = hi;
}
enum { BODY_A = 0xA, BODY_B = 0x1C, BODY_AT = 0x3000, BODY_PIECES = 0xFFC0 };   /* two bodies have one more part than the rest */
void body_load(void) {
  static const struct { u32 routine; u16 at; } PART[2] = {{0x81872D, 0}, {0x818741, 0x400}};
  W(0x20) = W(BODY_PIECES) = BODY_AT;
  W(0x22) = BODY_PIECES + 2;
  for (int r = 0; r < RECS; r++) {
    GameRegs q = {.a = mem16(RW(r, R_KIND) + game_table[TAB_BODY_LISTS]), .bank = 0x81};
    game_run(0x818755, 0, 0x81, 0, &q);
  }
  for (int r = 0; r < RECS; r++) {
    const int kind = fighter_kind(RW(r, R_KIND)), k = kind == BODY_A ? 0 : kind == BODY_B ? 1 : -1;
    if (k < 0) continue;
    GameRegs q = {.bank = 0x81};
    game_run(PART[k].routine, 0, 0x81, 0, &q);
    slot_setup(r, SET_TILES, UNIT_PAIR, SLOT_COPY);
    slot_address(r, PART[k].at);
    slot_bank(r, 0x7F);
    slot_size(r, 0x400);
    W(0xD0 + 2 * r) = r ? 0x3600 : 0x2A00;
    B(0x110 + 2 * r) = 0x80;
    B(0x88) |= (u8)(1 << r);
  }
}
void body_show(int r) {
  const u16 pose = RW(r, R_POSE);
  if (pose > 9) return;
  RW(r, R_FRAME) = mem16(0x880000u | (u16)(mem16(RW(r, R_KIND) + game_table[TAB_BODY_FRAMES]) + 2 * pose));
  const u32 x = BODY_PIECES + 16 * r + mem8(0x819FA1u + pose);
  slot_size(r, (u16)(W(x + 2) - W(x)));
  slot_address(r, W(x));
  slot_bank(r, 0x7E);
  slot_unit(r, UNIT_PAIR, SLOT_COPY);
  slot_feed(r, SET_TILES);
  W(0xD0 + 2 * r) = r ? 0x2C00 : 0x2000;
  B(0x110 + 2 * r) = 0x80;
  B(0x88) |= (u8)(1 << r);
}
/* ---- a fighter enters a battle ------------------------------------------------------------------------------------------------- */
int on_enter(u32 at, GameRegs *q) {
  (void)at;
  const int r = rec_of(q->y);
  if (!ct_on || r < 0) return 0;
  const u16 was = q->x;
  if (forced[r]) {
    const int n = forced[r] - 1;
    forced[r] = 0;
    RW(r, R_NUMBER) = q->x = (u16)n;
    RW(r, R_KIND) = (u16)(n >= FIGHTER_NEW ? n : n < 0x28 ? n : mem16(0x8BBABAu + (u32)n - 0x28));
  }
  buffs_end(r);
  if (!r) ct.exchange = 0;
  ct.rec[r] = (RecState){.number = q->x, .entered = 1, .hp = RW(r, R_HP)};
  for (int i = 0; i < counters(); i++) { float *of; counter_at(i, &of); of[r] = 0; }
  Fighter *f = fighter_by(q->x);
  if (f) { fighter_ready(f); ct.rec[r].active = 1; seen.entered++; }
  if (was != q->x) { fighter_dress(r); body_load(); }
  return 0;
}
int on_block(u32 at, GameRegs *q) {
  (void)at;
  const int r = rec_of(q->y);
  if (!ct_on || r < 0 || !ct.rec[r].active) return 0;
  live_update(r);
  q->a = (u16)(0x4000 * (1 + r));
  return 2;
}
/* a rule makes more of a value of the move that is on than the game's byte holds: said once for each time the rule did it */
static void value_cut(int r, int what, double v, const Move *m) {
  static const char *const NAME[4] = {"cost", "power", "damage", "stun"};
  for (int i = buffs(); i-- > 0;) {
    Buff *b = buff_at(i);
    if (!b->on || b->rec != r || b->what != BF_BLOCK || b->index != what) continue;
    if (!b->told) ct_warn(NULL, b->line, "a rule makes the \"%s\" of %s %g; the game holds 0 to 255, so it is 255", NAME[what], m->e ? m->e->id : MOVE_NAME[m->code], v);
    b->told = 1;
    return;
  }
}
void live_update(int r) {
  RecState *s = &ct.rec[r];
  const Fighter *f = fighter_by(s->number);
  if (f) s->live = f->block; else block_orig(&s->live, s->number);
  const Move *m = move_at((s->armed ? s->armed : s->move) - 1);
  if (m) block_put(&s->live, m->code, m);
  for (int i = 0; i < buffs(); i++)
    if (buff_at(i)->on && buff_at(i)->rec == r && buff_at(i)->what == BF_BLOCK) {
      for (int k = 0; k < 4 * CODES; k++) {
        const double v = buff_apply(r, BF_BLOCK, k / CODES, s->live.b[0x16 + k]);
        if (v >= 255.5 && m && k % CODES == m->code) value_cut(r, k / CODES, v, m);
        s->live.b[0x16 + k] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5);
      }
      if (!s->active) { s->active = 1; RW(r, R_BLOCK) = (u16)(0x4000 * (1 + r)); }
      break;
    }
}
enum { MOVE_VALUES = 0x88F29E };
u8 move8(u32 at) {
  const u32 k = at - MOVE_VALUES;
  if (k < 0x4000 || k >= 0xC000) return mem8(at);
  const u32 o = k & 0x3FFF;
  return o < BLOCK_N ? ct.rec[(k >> 14) - 1].live.b[o] : 0;
}
u16 move16(u32 at) { return (u16)(move8(at) | move8(at + 1) << 8); }

/* ---- a move: pressed, accepted, played, landed ------------------------------------------------------------------------------------ */
static u16 key_mask(int code, int side) { return W(0x1FC0 + 4 * (u32)code + (u32)side); }
enum { KEYS_FIRST4 = 0xC0C0, KEY_L = 0x20, KEY_R = 0x10 };
void (*content_pads_taken)(uint16_t record);
int on_pad_fresh(u32 at, GameRegs *q) { (void)at; if (content_pads_taken) content_pads_taken((uint16_t)(0x1000 + q->y)); return 0; }
void live_armed(int r) {                                   /* ... with a move pressed and not yet accepted */
  const Move *m = move_at(ct.rec[r].armed - 1);
  live_update(r);
  if (!m || m->code < 12) return;                          /* both down groups: the press may be read as either */
  const int as = m->code < 16 ? m->code : m->code - 4;
  block_put(&ct.rec[r].live, as, m);
  block_put(&ct.rec[r].live, as + 4, m);
}
static int command_give(int r, u16 d, u16 fresh, int dir, int but) {
  RecState *s = &ct.rec[r];
  if (but < 0) return 0;
  const Move *m = fighter_move(r, dir, but);
  if (!m) return 0;
  const int group = m->code < 16 ? m->code / 4 : 3, as = m->code < 16 ? m->code : m->code - 4;
  if (group == 1 && (s16)W(0x414) < 0) return 0;                        /* an answer needs something to answer */
  s->armed = m->index + 1;
  s->armed_as = (u8)(fighter_dir(r, dir, but) * BUTTONS + but + 1);
  live_armed(r);
  RW(r, R_DIR) = (u16)((d & 0xFFF0) | (group == 0 ? 1 : group == 1 ? 2 : group == 3 ? 4 : 8));
  RW(r, R_FRESH) = (u16)((fresh & ~(KEYS_FIRST4 | KEY_L | KEY_R)) | key_mask(as, RW(r, R_SIDE)));
  return 0;
}
int on_command(u32 at, GameRegs *q) {
  (void)at;
  const int r = rec_of(q->y);
  if (!ct_on || r < 0 || !ct.rec[r].active) return 0;
  RecState *s = &ct.rec[r];
  if (RW(r, R_GIVEN)) return 0;
  if (s->armed || s->move) { s->armed = s->move = 0; live_update(r); }
  const u16 d = RW(r, R_DIR), fresh = RW(r, R_FRESH);
  const int dir = d & 1 ? 0 : d & 2 ? 1 : d & 4 ? 3 : d & 8 ? 2 : -1;   /* the game's own order: forward, back, down, up */
  if (dir < 0 || !(fresh & (KEYS_FIRST4 | KEY_L | KEY_R))) return 0;
  int but = -1;
  for (int b = 0; b < 4 && but < 0; b++) if (fresh & key_mask(dir * 4 + b, RW(r, R_SIDE))) but = b;
  if (but < 0) but = fresh & KEY_L ? 4 : fresh & KEY_R ? 5 : -1;
  int planned = dir;
  if (ai_planned(r, &planned, &but)) return command_give(r, d, fresh, planned, but);
  return command_give(r, d, fresh, dir, but);
}
int on_commit(u32 at, GameRegs *q) {
  (void)at;
  const int r = rec_of(q->y);
  if (!ct_on || r < 0) return 0;
  RecState *s = &ct.rec[r];
  seen.commits++;
  s->move = s->armed;
  s->as = s->armed_as;
  s->armed = 0;
  const Move *m = move_at(s->move - 1);
  if (m) q->a = (u16)m->code;
  if (s->active) live_update(r);
  RW(r, R_CODE) = q->a;
  rules_fire(ON_USE, r, 0);
  return m ? 2 : 0;
}
/* A scene of the game may bring a fighter's colours from a fixed place (a fist in the other one's scene). Where a row of
 * the colours being set up has only colours of the fighter this one comes from, it gets this fighter's in their place. */
static u16 row_done[2][8][16];
/* a scene starts: the command's own (state $0A), or one the game goes on with (state $22; +$08 says after what) */
enum { ST_COMMAND = 0xA, ST_OTHER = 0x22, R_THEN = 8, THEN_ARRIVE = 0x14, THEN_OUTCOME = 0x18, THEN_ANSWERED = 0x1C };
static void scene_colors(int attacker) {
  for (int set = 0; set < 2; set++)                       /* those of the scene being set up, and those on the screen */
    for (int row = 0; row < 8; row++) {
      u16 *c = (u16 *)(void *)(game_ram + (set ? 0x900 : 0x2300) + 32 * row);
      if (!memcmp(c, row_done[set][row], 32)) continue;
      for (int k = 0; k < RECS; k++) {
        const int r = attacker ^ k, o = r ^ 1;
        const Fighter *f = fighter_by(ct.rec[r].number);
        if (!f || !ct.rec[r].active) continue;
        /* the other one may be the original himself: then only the scenes of this one's own command are surely this one's */
        if (!ct.rec[o].active && fighter_kind(RW(o, R_KIND)) == f->kind && (k || (RW(r, R_STATE) == ST_OTHER && RW(r, R_THEN) == THEN_OUTCOME))) continue;
        u16 from[16], to[16];
        for (u32 i = 0; i < 16; i++) from[i] = mem16(mem24(0x81858Cu + (u32)f->kind / 2 * 3) + 2 * i);
        memcpy(to, c, 32);
        int in = 0, n = 0, tinted = 0;
        for (int i = 1; i < 16; i++) {
          if (!c[i]) continue;
          n++;
          for (int j = 1; j < 16; j++) if (c[i] == from[j]) {
            to[i] = f->pal[0][j];
            in++;
            tinted += (c[i] & 31) != (c[i] >> 10 & 31);
            break;
          }
        }
        if (in < n || tinted < 4) continue;
        memcpy(c, to, 32);
        memcpy(row_done[set][row], to, 32);
        break;
      }
    }
}
int on_scene(u32 at, GameRegs *q) {
  (void)at;
  const int r = rec_of(q->y);
  if (scene_next && !game_quiet && r >= 0 && !RW(r, R_STEP) && RW(r, R_STATE) == ST_COMMAND) {
    const u32 h = scene_take();
    RW(r, 0x90) = (u16)h;
    RW(r, 0x92) = (u16)(h >> 16);
    q->a = (u16)((q->a & 0xFF00) | h >> 16);
    return 2;
  }
  if (!ct_on || r < 0 || RW(r, R_STEP)) return 0;
  const int own = RW(r, R_STATE) == ST_COMMAND, then = RW(r, R_THEN), u = !own && then == THEN_ANSWERED ? r ^ 1 : r;
  if (!own && (RW(r, R_STATE) != ST_OTHER || (then != THEN_ARRIVE && then != THEN_OUTCOME && then != THEN_ANSWERED))) return 0;
  const Move *m = move_at(ct.rec[u].move - 1);
  if (!m || RW(u, 0x5A)) return 0;
  if (!own && RW(r, 0x90) == W(0x47A) && (u8)RW(r, 0x92) == (u8)W(0x47C)) return 0;   /* the scene before it goes over into this one */
  const int hit = (s16)W(0x43A) >= 0 && (s16)W(0x43C) > 0;
  u32 h = m->scene[own ? SCENE_STRIKE : then != THEN_OUTCOME ? SCENE_ARRIVE : hit ? SCENE_HIT : SCENE_MISS].header;
  if (!h && own) h = orig_header(m->who < 0x28 ? m->who : mem16(0x8BBABAu + (u32)m->who - 0x28), m->code);
  if (!h) return 0;
  seen.own_scenes++;
  RW(r, 0x90) = (u16)h;
  RW(r, 0x92) = (u16)(h >> 16);
  q->a = (u16)((q->a & 0xFF00) | h >> 16);
  return 2;
}
int do_stance(u32 at, GameRegs *q) {
  (void)at;
  const int r = rec_of(q->y);
  if (r >= 0 && pose_next[r] >= 0 && !W(0x450) && !game_quiet) q->a = (u16)((q->a & 0xFF00) | pose_next[r]);
  if (r >= 0 && !game_quiet) stance_of_record(r);
  if (!ct_on || r < 0) return 0;
  if (W(0x450) || !ct.rec[r].active) return 0;
  return stance_draw(r, (u8)q->a, W(0x40), W(0x42));
}
/* What health is about to change by is 16 bits with a sign, and so is a hit: more than 0x7FFF would turn round and heal. Nobody of the
 * original has the values for it; packs do. All health there is are 0x6000. */
enum { HIT_MOST = 0x7FFF };
static double hit_most(double v) { return v >= HIT_MOST ? HIT_MOST : v > -HIT_MOST ? v : -HIT_MOST; }
void pending_add(int r, double v) { RW(r, R_PENDING) = (u16)(int)hit_most((s16)RW(r, R_PENDING) + (int)hit_most(v)); }
int on_hit_apply(u32 at, GameRegs *q) {
  (void)at;
  const int t = rec_of(q->y);
  if (!ct_on || t < 0) return 0;
  const int from = t ^ 1, full = (int)hit_most(rules_damage(from, t, W(0x43C)));
  seen.hits++;
  rules_fire(ON_HIT, from, full);
  rules_fire(ON_HURT, t, full);
  int now = full;
  const Move *m = move_at(ct.rec[from].move - 1);
  const Pack *p = NULL;
  const JVal *h = m && m->e ? ent_get(m->e, "hits", &p) : NULL;          /* "hits": {"count": 5, "every": 8} */
  const int n = j_int(h, "count", 1);
  if (n > 1 && full > 0) {
    now = full / n;
    const int every = j_int(h, "every", 8);
    split_add((Split){.rec = t, .every = every > 0 ? every : 1, .wait = every > 0 ? every : 1, .left = n - 1, .amount = full - now});
  }
  q->a = (u16)(int)hit_most((s16)RW(t, R_PENDING) + now);
  return 2;
}
/* ---- battle messages of the engine's own: numbers after the game's ------------------------------------------------------------------ */
enum { GAME_MESSAGES = 292, STRIP = 0x2A00, STRIP_COLS = 28 };
static struct { char *s; const Pack *p; } *msgs;
static int nmsgs;
void messages_clear(void) {
  for (int i = 0; i < nmsgs; i++) free(msgs[i].s);
  free(msgs);
  msgs = NULL;
  nmsgs = 0;
}
int message_new(const char *text, const Pack *p) {
  void *q = realloc(msgs, (size_t)(nmsgs + 1) * sizeof *msgs);
  if (!q) return 0;
  msgs = q;
  msgs[nmsgs].p = p;
  msgs[nmsgs].s = malloc(strlen(text) + 1);
  if (!msgs[nmsgs].s) return 0;
  strcpy(msgs[nmsgs].s, text);
  int w;
  u32 no;
  if (text_measure(p, text, 0, &w, &no) && w > 8 * STRIP_COLS) ct_warn(p, 0, "a battle message is %d pixels wide, the box has %d: \"%s\"", w, 8 * STRIP_COLS, text);
  if (no) ct_warn(p, 0, "no font has the letter U+%04X of \"%s\"", (unsigned)no, text);
  return GAME_MESSAGES + nmsgs++;
}
const char *message_text(int id) { return id >= GAME_MESSAGES && id < GAME_MESSAGES + nmsgs ? msgs[id - GAME_MESSAGES].s : NULL; }
int do_message(u32 at, GameRegs *q) {
  (void)at;
  const int n = q->y / 2 - GAME_MESSAGES;
  if (!ct_on || n < 0) return 0;
  u8 bits[16 * STRIP_COLS] = {0};
  if (n < nmsgs) text_draw(msgs[n].p, msgs[n].s, (int)strlen(msgs[n].s), bits, STRIP_COLS, 8 * STRIP_COLS, 16, 0, 0, -1, 8 * STRIP_COLS);
  for (int c = 0; c < STRIP_COLS; c++) for (int y = 0; y < 16; y++) B(STRIP + 16 * c + y) = bits[y * STRIP_COLS + c];
  slot_setup(0, SET_TILES, UNIT_ONE, SLOT_COPY);           /* up to the screen, the game's own way */
  slot_address(0, STRIP);
  slot_bank(0, 0x7E);
  slot_size(0, 0x2A0);
  B(0x88) |= 1;
  B(0x110) = 0;
  W(0xD0) = 0x1C60;
  return 1;
}

int content_run(u16 entry, GameRegs *q) { (void)entry; (void)q; return 0; }
int on_exit_main(u32 at, GameRegs *q) { (void)at; (void)q; return 0; }
int on_exit_sub(u32 at, GameRegs *q) { (void)at; (void)q; return 0; }

/* ---- the frame ------------------------------------------------------------------------------------------------------------------------ */
enum { IN_BATTLE = 8 };
void content_frame(void) {
  if (!game_pace) images_cleared();                       /* fast: the screen's pictures are cleared at each frame's end */
  sounds_say();
  if (!ct_on) return;
  const int main = W(0), sub = W(2);
  for (int r = 0; r < RECS; r++) {                        /* picked: its data is there before any screen asks for it */
    Fighter *f = RW(r, R_NUMBER) >= FIGHTER_NEW ? fighter_by(RW(r, R_NUMBER)) : NULL;
    if (f && f->slot < 0) fighter_ready(f);
  }
  if (main == IN_BATTLE) {
    int fresh = 0;
    for (int r = 0; r < RECS; r++)
      if (ct.rec[r].entered) { ct.rec[r].entered = 0; fresh = 1; run_enter(r); ct.rec[r].hp = RW(r, R_HP); rules_fire(ON_ENTER, r, 0); }
    if (fresh) scene_prepare();
    if (sub == 0 && (ct.main_was != main || ct.sub_was != 0)) {
      ct.exchange++;
      rules_exchange();
      for (int r = 0; r < RECS; r++) rules_fire(ON_EXCHANGE, r, 0);
    }
    EACH(Split, s, splits)
      if (s->left && !--s->wait) {
        const int part = s->amount / s->left;
        pending_add(s->rec, part);
        s->amount -= part;
        s->left--;
        s->wait = s->every;
      }
    for (int r = 0; r < RECS; r++) {
      const u16 hp = RW(r, R_HP);
      if (!hp && ct.rec[r].hp) { rules_fire(ON_DOWN, r, 0); rules_fire(ON_WIN, r ^ 1, 0); }
      ct.rec[r].hp = RW(r, R_HP);
    }
    rules_tick();
    if (!W(0x450)) for (int r = 0; r < RECS; r++) more_colors(r);
    const int u = rec_of(W(0x400));
    if (u >= 0 && W(2) >= 4 && (RW(u, R_STATE) == 0xA || RW(u, R_STATE) == 0x22)) scene_colors(u);
  }
  ct.main_was = main;
  ct.sub_was = sub;
  ai_tick();
  run_frame();
  stage_frame();
  select_frame();
  art_screens();
  scene_frame();
  lasting_sweep();
}
void yc_report(FILE *f) {
  fprintf(f, "packs %d, errors %d\n", packs_count(), ct_error_count());
  for (int i = 0; i < fighter_count(); i++) { const Fighter *k = fighter_at(i); fprintf(f, "fighter %s number %d from @%d cell %d\n", k->e->id, k->number, k->origin / 2, k->cell); }
  for (int i = 0; i < move_count(); i++) { const Move *m = move_at(i); if (m->e) fprintf(f, "move %s class %d cost %d power %d damage %d stun %d scene %06X length %d\n", m->e->id, m->cls, m->cost, m->power, m->damage, m->stun, (unsigned)m->scene[0].header, m->scene[0].length); }
  fprintf(f, "entered %lu, commits %lu, own scenes %lu, hits %lu\n", seen.entered, seen.commits, seen.own_scenes, seen.hits);
  for (int r = 0; r < RECS; r++) fprintf(f, "record %d: number %d active %d hp %u\n", r, ct.rec[r].number, ct.rec[r].active, RW(r, R_HP));
  fputs(ct_messages(), f);
}
