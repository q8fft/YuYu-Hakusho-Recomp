// helper.js - an optional helper: a program with a model of the user's own, running on this computer. Off until a port is given here.
// It can redraw a picture of the pack and write or change an entry of it; what it makes is shown first and put into the pack only on a
// click, like any other change (undo, the same checks). Every other page works without it, and the game never asks it.
// Holds no game data.
import {S, t, el, page, edit, button, card, note, field, select, label, fileList, fileUrl, toast, parse, write, ENTRY, KINDS, freeId, go} from './core.js';
import {picture, colorsOf, quantise, unground, encode, show, add, freeName} from './art.js';

const KEY = 'helper', set = JSON.parse(localStorage[KEY] || '{}'), keep = () => { localStorage[KEY] = JSON.stringify(set); };
const V = {file: '', wish: '', much: .45, kind: 'moves', id: '', want: '', made: null, text: '', busy: ''};
const headers = {'X-Studio': '1'}, sleep = ms => new Promise(r => setTimeout(r, ms));

async function consult(port, path, body) {                    // through the engine, which reaches this computer only
  const r = await fetch(`/helper?port=${port}&path=${encodeURIComponent(path)}`, {method: 'POST', headers, body: JSON.stringify(body)});
  if (r.status !== 202) throw Error(await r.text());
  for (;;) {
    await sleep(400);
    const a = await fetch('/helper', {headers});
    if (a.status === 202) continue;
    const text = await a.text();
    if (!a.ok) throw Error(t('لم يجب المساعد. هل برنامجه يعمل على هذا المنفذ؟ ', 'The helper did not answer. Is its program running at this port? ') + text.slice(0, 200));
    try { return JSON.parse(text); } catch { throw Error(t('جواب غير مفهوم من المساعد', 'An answer of the helper that makes no sense')); }
  }
}

// ---- pictures: the interface many image programs share (img2img of the Stable Diffusion web interface) -------------------------------------------
const GROUND = [255, 0, 255], TIMES = 6;
const base64 = b => { let s = ''; for (let i = 0; i < b.length; i += 32768) s += String.fromCharCode(...b.subarray(i, i + 32768)); return btoa(s); };
async function redraw() {
  const p = await picture(V.file), colors = (await colorsOf(p.who)).first, w = Math.ceil(p.w * TIMES / 64) * 64, h = Math.ceil(p.h * TIMES / 64) * 64, x0 = w - p.w * TIMES >> 1, y0 = h - p.h * TIMES >> 1;
  const big = new Uint32Array(w * h).fill((255 << 24 | GROUND[2] << 16 | GROUND[1] << 8 | GROUND[0]) >>> 0), one = v => { const c = p.full ? [v & 255, v >>> 8 & 255, v >>> 16 & 255] : colors[v]; return (255 << 24 | c[2] << 16 | c[1] << 8 | c[0]) >>> 0; };
  for (let y = 0; y < p.h * TIMES; y++) for (let x = 0; x < p.w * TIMES; x++) { const v = p.d[(y / TIMES | 0) * p.w + (x / TIMES | 0)]; if (v) big[(y + y0) * w + x + x0] = one(v); }
  const r = await consult(set.image, '/sdapi/v1/img2img', {init_images: [base64(await encode({w, h, d: big, full: true}))], prompt: V.wish + ', 16-bit pixel art sprite, flat colours, dark outline, plain magenta background', negative_prompt: 'blurry, gradient, photo, text', denoising_strength: V.much, width: w, height: h, steps: 24});
  if (!r.images?.[0]) throw Error(t('لم تأت صورة', 'No picture came'));
  const c = new OffscreenCanvas(w, h).getContext('2d', {willReadFrequently: true});
  c.drawImage(await createImageBitmap(await (await fetch('data:image/png;base64,' + r.images[0].split(',').at(-1))).blob()), 0, 0, w, h);
  const all = new Uint32Array(c.getImageData(0, 0, w, h).data.buffer), small = new Uint32Array(p.w * p.h);
  for (let y = 0; y < p.h; y++) for (let x = 0; x < p.w; x++) {  // a square of the answer is one pixel: its middle value, channel by channel
    const l = [[], [], []];
    for (let b = 1; b < TIMES - 1; b++) for (let a = 1; a < TIMES - 1; a++) { const v = all[(y * TIMES + y0 + b) * w + x * TIMES + x0 + a]; for (let k = 0; k < 3; k++) l[k].push(v >>> 8 * k & 255); }
    const m = l.map(q => q.sort((a, b) => a - b)[q.length >> 1]);
    small[y * p.w + x] = (255 << 24 | m[2] << 16 | m[1] << 8 | m[0]) >>> 0;
  }
  const d = unground({d: small}, 'colour', GROUND, 70);
  V.made = {w: p.w, h: p.h, ox: p.ox, oy: p.oy, who: p.who, full: p.full, d: p.full ? d : quantise({w: p.w, h: p.h, d}, colors), from: p.from, made: {helper: r.model || 'image', wish: V.wish}};
}

// ---- entries: the interface many language programs share (/v1/chat/completions) -----------------------------------------------------------------
const section = (text, name) => { const at = text.indexOf('\n## ' + name); return at < 0 ? '' : text.slice(at, text.indexOf('\n## ', at + 4) >>> 0); };
const PART = {fighters: 'fighters', moves: 'moves', scenes: 'scenes', stages: 'stages, battles', battles: 'stages, battles', chapters: 'stages, battles', songs: 'songs', sounds: 'songs', rules: 'rules'};
async function compose() {
  const guide = await (await fetch('/format')).text(), was = S.doc[V.kind]?.[V.id], parts = ['The basics', PART[V.kind], ...(V.kind === 'fighters' || V.kind === 'moves' || V.kind === 'battles' ? ['rules'] : [])].map(n => section(guide, n)).join('\n');
  const names = KINDS.map(k => Object.keys(S.doc[k] || {}).length ? k + ': ' + Object.keys(S.doc[k]).join(', ') : '').filter(Boolean).join('\n');
  const r = await consult(set.text, '/v1/chat/completions', {model: set.model || 'default', stream: false, temperature: .4, messages: [
    {role: 'system', content: `You write one entry of a content pack for a fighting game, as JSON. Answer with the JSON value of the entry only, no explanation. The format:\n${parts}\n\nIn the pack are already:\n${names}\nPictures: ${fileList(/\.png$/i).join(', ') || 'none'}`},
    {role: 'user', content: (was ? `The entry "${V.id}" of "${V.kind}" is now:\n${write(was)}\n\nChange it: ` : `A new entry of "${V.kind}": `) + V.want}]});
  const s = r.choices?.[0]?.message?.content || '', a = s.indexOf('{'), b = s.lastIndexOf('}');
  if (a < 0 || b < a) throw Error(t('لم يأت نص يمكن وضعه في الحزمة', 'No text came that can go into the pack'));
  V.text = write(parse(s.slice(a, b + 1)));
}

const work = (what, fn) => async () => {
  V.busy = what; go('helper');
  try { await fn(); } catch (e) { console.error(e); toast(e.message, 'bad', 9000); } finally { V.busy = ''; if (location.hash === '#/helper') go('helper'); }
};
const port = k => el('input', {type: 'number', min: 1, max: 65535, value: String(set[k] || ''), placeholder: k === 'image' ? '7860' : '11434', data: {act: 'port-' + k, key: 'port-' + k}, onchange: e => { const v = +e.target.value | 0; if (v > 0 && v < 65536) set[k] = v; else delete set[k]; keep(); go('helper'); }});
const line = (k, placeholder) => el('textarea', {rows: 3, dir: 'auto', placeholder, data: {act: 'wish-' + k, key: 'wish-' + k}, oninput: e => { V[k] = e.target.value; }}, V[k]);

page({id: 'helper', order: 88, icon: '✦', ar: 'مساعد اختياري', en: 'Optional helper', async render(root) {
  if (!S.doc) return void root.append(note(t('أنشئ حزمة أولًا.', 'Make a pack first.')));
  const pics = fileList(/\.png$/i);
  if (!pics.includes(V.file)) V.file = pics[0] || '';
  root.append(el('h1', {}, t('مساعد اختياري', 'Optional helper')),
    card(t('الاتصال', 'Connection'), note(t('كل ما في الاستوديو يعمل دون هذه الصفحة. إن كان على جهازك برنامج ذكاء اصطناعي يعمل، فاكتب رقم منفذه هنا ليساعدك. الاستوديو لا يتصل بغير هذا الجهاز، ولا يتصل بشيء ما دام الحقلان فارغين.', 'Everything in the studio works without this page. If a program with an AI model runs on this computer, give its port here and it can help. The studio reaches nothing but this computer, and nothing at all while both fields are empty.')),
      el('div.cols', {}, field(t('منفذ برنامج الصور', 'Port of the picture program'), port('image'), {hint: t('أي برنامج له واجهة img2img المعروفة في Stable Diffusion WebUI', 'Any program with the img2img interface of the Stable Diffusion web interface')}),
        field(t('منفذ برنامج النصوص', 'Port of the text program'), port('text'), {hint: t('أي برنامج له واجهة ‎/v1/chat/completions مثل Ollama وLM Studio', 'Any program with /v1/chat/completions, such as Ollama or LM Studio')}),
        field(t('اسم النموذج', 'Name of the model'), el('input', {value: set.model || '', dir: 'ltr', data: {act: 'model', key: 'model'}, onchange: e => { set.model = e.target.value.trim(); keep(); }})))),
    set.image && card(t('رسم', 'A picture'), pics.length ? [field(t('ينطلق من هذه الصورة', 'Starting from this picture'), el('div.row', {}, select(pics.map(n => [n, n]), V.file, v => { V.file = v; V.made = null; go('helper'); }, {key: 'helper-file'}), V.file && el('img', {src: fileUrl(V.file), alt: '', style: 'image-rendering:pixelated;max-height:96px'}))),
      field(t('ماذا تريد؟', 'What do you want?'), line('wish', t('مثلًا: ذراعه ممدودة إلى الأمام (الإنجليزية تُفهم أفضل)', 'for example: his arm stretched forward'))),
      field(t('كم يبتعد عن الصورة', 'How far from the picture'), el('input', {type: 'range', min: .1, max: .9, step: .05, value: String(V.much), data: {act: 'much'}, onchange: e => { V.much = +e.target.value; }})),
      button(V.busy === 'image' ? t('يرسم…', 'Drawing…') : t('ارسم', 'Draw'), work('image', redraw), V.busy ? 'off' : 'main', 'helper-draw'),
      V.made && el('div.row', {data: {act: 'helper-picture'}}, show(V.made, (await colorsOf(V.made.who)).first, 3), el('div', {},
        button(t('أضفها إلى الحزمة', 'Add it to the pack'), async () => { const name = freeName(V.file.replace(/\.png$/i, '') + '_helper'), p = V.made; V.made = null; await add(t('صورة من المساعد ', 'Picture of the helper ') + name, [{...p, name}]); go('art', name); }, 'main', 'helper-add')))]
      : note(t('ارسم صورة في صفحة الرسوم أو انسخ واحدة، ثم عد.', 'Draw or copy a picture on the art page first.'))),
    set.text && card(t('كتابة أو تعديل', 'Writing or changing'), el('div.row', {}, select(KINDS.map(k => [k, t(...ENTRY[k])]), V.kind, v => { V.kind = v; V.id = ''; V.text = ''; go('helper'); }, {key: 'helper-kind'}),
      select([['', t('جديد', 'a new one')], ...Object.keys(S.doc[V.kind] || {}).map(i => [i, label(V.kind, i)])], V.id, v => { V.id = v; V.text = ''; go('helper'); }, {key: 'helper-id'})),
      field(t('ماذا تريد؟', 'What do you want?'), line('want', t('مثلًا: حركة ضعيفة الضرر تسرق الطاقة الروحية من الخصم', 'for example: a weak strike that takes spirit from the opponent'))),
      button(V.busy === 'text' ? t('يكتب…', 'Writing…') : t('اكتب', 'Write'), work('text', compose), V.busy ? 'off' : 'main', 'helper-write'),
      V.text && [el('textarea', {rows: 14, dir: 'ltr', class: 'code', data: {act: 'helper-text', key: 'helper-text'}, oninput: e => { V.text = e.target.value; }}, V.text),
        button(t('ضعه في الحزمة', 'Put it into the pack'), async () => {
          const v = parse(V.text), id = V.id || freeId(V.kind, typeof v.name === 'string' ? v.name : v.name?.en || V.kind.slice(0, -1));
          await edit(t('من المساعد: ', 'From the helper: ') + id, d => { (d[V.kind] ||= {})[id] = v; });
          V.text = '';
          const bad = S.messages.filter(m => m.level === 'error');
          toast(bad.length ? t('وُضع، وللمحرك ملاحظات عليه: ', 'It is in, and the engine has remarks: ') + bad[0].text : t('وُضع في الحزمة. «تراجع» يزيله.', 'It is in the pack. Undo takes it out.'), bad.length ? 'bad' : 'good', 7000);
          if (['fighters', 'moves', 'battles', 'chapters'].includes(V.kind)) go(V.kind === 'chapters' ? 'story' : V.kind, id);
        }, 'main', 'helper-put')]));
}});
