// live.js - the game itself beside every page: plays in real time with picture and sound, shows any moment of a move, and
// starts whatever is being worked on. Holds no game data.
import {S, t, el, api, raw, post, locked, ready, emit, on, button, toast, full, packId, select, label} from './core.js';

export const PAD = {left: 0x200, right: 0x100, up: 0x800, down: 0x400, a: 0x80, b: 0x8000, x: 0x40, y: 0x4000, l: 0x20, r: 0x10, start: 0x1000, select: 0x2000};
const KEYS = {ArrowLeft: 'left', ArrowRight: 'right', ArrowUp: 'up', ArrowDown: 'down', KeyX: 'a', KeyZ: 'b', KeyS: 'x', KeyA: 'y', KeyQ: 'l', KeyW: 'r', Enter: 'start', Backspace: 'select'};
export const live = {on: false, speed: 1, mute: localStorage.mute === '1', what: '', detail: 0 /* pixels for one of the game's; 0: as the drawings and the screen ask for */, main: 0, sub: 0, tick: 0, fault: false, frames: 0, auto: null};
const down = new Set();
let canvas, ctx, pic, audio, gain, when = 0, held = 0, name, help;

function sound(pcm) {
  if (!audio || live.mute || !pcm.length) return;
  const n = pcm.length / 2, b = audio.createBuffer(2, n, 48000), l = b.getChannelData(0), r = b.getChannelData(1);
  for (let i = 0; i < n; i++) { l[i] = pcm[2 * i] / 32768; r[i] = pcm[2 * i + 1] / 32768; }
  const s = audio.createBufferSource();
  s.buffer = b;
  s.connect(gain);
  const now = audio.currentTime;
  if (when < now + 0.01 || when > now + 0.35) when = now + 0.05;
  s.start(when);
  when += n / 48000;
}
async function tick(n, a = 0, b = 0) {                       // plays n ticks and shows the last; not locked
  const shown = canvas.clientWidth * (devicePixelRatio || 1);    // the screen's own pixels it has
  const r = await post(`/live?n=${n}&a=${a.toString(16)}&b=${b.toString(16)}&k=${live.detail}&room=${Math.max(1, Math.ceil(shown / 256 - .01))}`), h = new Uint32Array(r, 0, 9);
  const [, w, high, , heard, main, sub, fault, at] = h;
  if (!pic || pic.width !== w || pic.height !== high) { canvas.width = w; canvas.height = high; pic = ctx.createImageData(w, high); }
  const look = high > 224 && w > shown ? 'auto' : '';             // a frame finer than its place is reduced, not thinned out
  if (canvas.style.imageRendering !== look) canvas.style.imageRendering = look;
  pic.data.set(new Uint8Array(r, 36, w * high * 4));
  ctx.putImageData(pic, 0, 0);
  if (n <= 8) sound(new Int16Array(r, 36 + w * high * 4, heard * 2));
  Object.assign(live, {main, sub, w, h: high, tick: at, frames: live.frames + 1});
  if (fault && !live.fault) toast(t('توقفت اللعبة بعطل؛ أعد تشغيلها.', 'The game stopped with a fault; start it again.'), 'bad');
  live.fault = !!fault;
  if (fault) live.on = false;
  return live;
}
export const ticks = (n, a, b) => locked(() => tick(n, a, b));
function pads() {
  let a = held;
  for (const k of down) a |= PAD[k];
  for (const g of navigator.getGamepads?.() || []) {
    if (!g) continue;
    const B = g.buttons, on = i => B[i]?.pressed;
    a |= (on(14) || g.axes[0] < -.5 ? PAD.left : 0) | (on(15) || g.axes[0] > .5 ? PAD.right : 0) | (on(12) || g.axes[1] < -.5 ? PAD.up : 0) | (on(13) || g.axes[1] > .5 ? PAD.down : 0)
      | (on(0) ? PAD.b : 0) | (on(1) ? PAD.a : 0) | (on(2) ? PAD.y : 0) | (on(3) ? PAD.x : 0) | (on(4) ? PAD.l : 0) | (on(5) ? PAD.r : 0) | (on(9) ? PAD.start : 0) | (on(8) ? PAD.select : 0);
  }
  return a;
}
let last = 0, owed = 0, busy = false;
async function loop(now) {
  requestAnimationFrame(loop);
  if (!live.on) { last = now; return; }
  owed = Math.min(owed + (now - last) / 1000 * 60.0988 * live.speed, 6);
  last = now;
  const n = Math.min(4, Math.floor(owed));
  if (!n || busy) return;
  busy = true;
  owed -= n;
  try { await locked(async () => { if (!live.on) return; const p = live.auto?.(n) || [pads(), 0]; await tick(n, p[0], p[1]); }); } catch (e) { live.on = false; toast(e.message, 'bad'); }
  busy = false;
  emit('tick');
}
export function play(v = true) {
  if (v && !audio) { try { audio = new AudioContext({sampleRate: 48000}); gain = audio.createGain(); gain.gain.value = 0.8; gain.connect(audio.destination); } catch { /* without sound */ } }
  audio?.resume?.();
  live.on = v;
  draw();
}

// ---- what to play ---------------------------------------------------------------------------------------------------
let again = null;                                            // how the thing on the screen began
const IN_BATTLE = () => live.main === 8 && live.sub === 2;
async function until(ok, most, a = 0, b = 0, step = 6) { for (let k = 0; k < most; k += step) { await ticks(step, a, b); if (ok()) return true; } return false; }
export async function awake() {                               // the game has come past its first moments
  if (live.fault) await api('reset');
  const {tick: at} = await api('state');
  if (at < 120) await ticks(120 - at);
}
async function start(what, title, extra) {
  live.on = false;
  live.auto = null;
  held = 0;
  await ready(extra);
  await awake();
  const r = await api('start', {what});
  if (!r.ok) throw Error(t('لا يمكن تشغيله؛ راجع رسائل الحزمة.', 'It cannot be started; see the messages of the pack.'));
  live.what = title;
}
const tryPack = (battle, more) => ({yyh_pack: 2, id: 'preview', name: 'preview', order: 9999, ...more, battles: {now: {name: 'Preview', menu: false, ...battle}}});
export async function tryBattle(battle, title, more) {       // any battle as a pack writes one, without adding it to the pack
  S.trying = tryPack(battle, more);
  await start('preview:now', title, S.trying);
  again = () => tryBattle(battle, title, more);
}
/* a battle between two fighters, from its first moment; idle: nobody plays the second one */
export async function duel(fighter, opponent = '@3', {idle = false, stage = 0, full: gauges = false, seen = true, more = null, ...rest} = {}) {
  const b = {fighter: full(fighter), opponent: full(opponent), players: idle ? 2 : 1, stage: typeof stage === 'string' ? full(stage) : stage, ...rest};
  if (gauges) { b.power = {fighter: 20, opponent: 20}; b.spirit = {fighter: 20, opponent: 20}; }
  await tryBattle(b, label('fighters', fighter) + ' × ' + label('fighters', opponent), more);
  again = () => duel(fighter, opponent, {idle, stage, full: gauges, seen, more, ...rest});
  if (!await until(IN_BATTLE, 1500)) throw Error(t('لم تبدأ المعركة', 'the battle did not begin'));
  if (seen) play();
}
export async function battle(id) { S.trying = null; await start(full(id), id); again = () => battle(id); play(); }
export async function chapter(id) { S.trying = null; await start(full(id), id); again = () => chapter(id); play(); }
export async function title() { S.trying = null; live.on = false; live.auto = null; await ready(); await api('reset'); again = title; live.what = t('اللعبة من بدايتها', 'The game from its start'); play(); }
export const restart = () => again ? again() : title();

// a command of fighter 1, given as a player would: direction held, gauge full, button
const RECORD = 0x1000, CHARGE = 0x20, REC = 0x180;
export async function command(code) {
  const [dir, but] = code.split('.'), answer = dir === 'back', hold = {forward: PAD.right, back: PAD.left, up: PAD.up, down: PAD.down, down2: PAD.down}[dir];
  const charge = r => api('write', {at: 0x7E0000 + RECORD + r * REC + CHARGE, bytes: [0, 0x60]});
  await ticks(6);
  if (answer) {                                              // the other one strikes first
    for (let k = 0; k < 24; k += 6) await ticks(6, hold, PAD.left);
    await charge(1); await charge(0);
    await ticks(4, hold, PAD.left | PAD.a);
  } else await ticks(20, hold);
  for (let k = 0; k < 40; k++) {
    await charge(0);
    await ticks(4, hold | PAD[but], answer ? PAD.left : 0);
    await ticks(4, hold, answer ? PAD.left : 0);
    const s = await api('state');
    if (s.records[0].move || s.records[0].state >= 0xA || s.records[1].state >= 0xA && !answer) return s;
  }
  return api('state');
}
// the moment a move's own scene begins is kept, so any moment of it is there at once. The fighter who does it is a guest with
// the gauges full and this move on a command of its own, whatever it costs and whoever has it in the pack.
export const PARTS = ['scene', 'scene_arrive', 'scene_hit', 'scene_miss'];
export const moment = {key: '', at: 1};
// part: 0-3, + 16 for each scene it has gone over into; id: the scene is one of the game's own, with this number
export async function prepare(move, code, fighter, opponent = '@3', stage = 0, part = 0, id = '') {
  // to see it miss, the other one answers with all strength and the move has none
  const dir = code.split('.')[0].replace('down2', 'down'), miss = (part & 15) === 3, more = {fighters: {me: {base: full(fighter), name: 'Preview', moves: {[dir + '.r']: miss ? 'preview:weak' : full(move)}}}};
  if (miss) { more.fighters.them = {base: full(opponent), name: 'Preview', moves: {'back.b': 'preview:answer'}}; more.moves = {weak: {base: full(move), power: 1}, answer: {base: '@3/back.b', power: 255}}; }
  moment.key = '';
  await duel('preview:me', miss ? 'preview:them' : opponent, {idle: true, stage, full: true, seen: false, more});
  await command(dir + '.r');
  await api('run', {ticks: 400, stop: {scene: true}});
  let z = await api('state');
  if (part) {
    if (miss) await api('write', {at: 0x7E0000 + RECORD + REC + CHARGE, bytes: [0, 0x60]});
    await api('run', {ticks: 1500, pads: miss ? Array.from({length: 80}, (_, k) => [4 * k, 0, PAD.right | (k & 1 ? PAD.b : 0)]) : [], stop: id ? {id} : {part}});
    z = await api('state');
  }
  if (id && part ? z.scene !== parseInt(id.slice(1), 16) : z.part !== part && (part || !z.records[0].scene_tick)) throw Error(part ? t('لم يظهر هذا المشهد في التجربة', 'this scene did not come up in the try') : t('لم يبدأ مشهد الحركة', 'the scene of the move did not begin'));
  await api('save', {file: 'moment.sav'});
  Object.assign(moment, {at: z.part >= 0 ? z.clock : id && part ? 1 : z.records[0].scene_tick, key: [move, code, fighter, opponent, stage, part, id].join('|')});
  live.what = label('moves', move);
  again = () => replay();
  return moment;
}
/* moment t of the prepared move; `scene`: [id, value] as it is being edited */
let want = null;
export async function seek(t, scene) {
  want = {t, scene};
  if (seek.busy) return;
  seek.busy = true;
  try {
    live.on = false;
    while (want) {
      const w = want;
      want = null;
      await locked(async () => {
        await raw('restore', {file: 'moment.sav'});
        if (w.scene) await raw('try', {scene: full(w.scene[0]), text: JSON.stringify(w.scene[1])});
        await tick(Math.max(1, Math.round(w.t) - moment.at + 1));
      });
    }
  } finally { seek.busy = false; draw(); }
}
export async function replay(scene) {
  await locked(async () => { await raw('restore', {file: 'moment.sav'}); if (scene) await raw('try', {scene: full(scene[0]), text: JSON.stringify(scene[1])}); });
  replay.from = (await api('state')).tick;
  again = () => replay(scene);
  play();
}
export async function hear(value) { await ready(S.trying); await api('sound', {value, pack: packId()}); play(); }
export const since = () => live.tick - replay.from + moment.at;   // the moment of the scene while it plays

// ---- the panel --------------------------------------------------------------------------------------------------------
const bar = el('div.livebar'), overlay = el('div.overlay');
export const layer = overlay;                                // a page may put handles over the picture (256 x 224)
export function draw() {
  bar.replaceChildren(
    button(live.on ? '⏸' : '▶', () => play(!live.on), 'main', 'play'), button('⏭', async () => { play(false); await ticks(1); }, '', 'step'),
    button('↻', restart, '', 'restart'),
    select([[.25, '¼×'], [.5, '½×'], [1, '1×'], [2, '2×'], [4, '4×']], live.speed, v => { live.speed = +v; }),
    button(live.mute ? '🔇' : '🔊', () => { live.mute = !live.mute; localStorage.mute = live.mute ? 1 : 0; draw(); }, '', 'mute'),
    button(t('اللعبة', 'The game'), title, '', 'title'));
  if (name) name.textContent = live.what;
}
export function mount(side) {
  canvas = el('canvas', {tabIndex: 0, width: 512, height: 224, 'aria-label': t('شاشة اللعبة', 'The game')});
  ctx = canvas.getContext('2d');
  name = el('div.livename');
  canvas.addEventListener('keydown', e => { if (KEYS[e.code]) { down.add(KEYS[e.code]); e.preventDefault(); } });
  canvas.addEventListener('keyup', e => { if (KEYS[e.code]) { down.delete(KEYS[e.code]); e.preventDefault(); } });
  canvas.addEventListener('blur', () => down.clear());
  canvas.addEventListener('click', () => canvas.focus());
  const pad = k => { const f = v => e => { e.preventDefault(); if (v) held |= PAD[k]; else held &= ~PAD[k]; }; return el('button.pad.' + k, {onpointerdown: f(1), onpointerup: f(0), onpointerleave: f(0)}, {left: '←', right: '→', up: '↑', down: '↓'}[k] || k.toUpperCase()); };
  side.replaceChildren(el('div.screen', {}, canvas, overlay), name, bar,
    el('div.pads', {dir: 'ltr'}, ['left', 'up', 'down', 'right', 'y', 'x', 'b', 'a', 'l', 'r', 'start'].map(pad)),
    help = el('p.note', {}, keys()));
  draw();
  requestAnimationFrame(loop);
}
const keys = () => t('انقر الشاشة ثم العب: الأسهم، X=A، Z=B، S=X، A=Y، Q=L، W=R، Enter=Start.', 'Click the screen and play: arrows, X=A, Z=B, S=X, A=Y, Q=L, W=R, Enter=Start.');
on('lang', () => { if (help) help.textContent = keys(); draw(); });
