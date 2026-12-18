// sprites_brief.js - the words of a sprites job (brief.md): so that any capable agent understands it, one with a picture generator that
// returns a whole sheet as well as one that works on files with programs. In English, since every agent reads that; the owner's own
// words stand in it as they are. Holds no game data.
import {cellAt} from './sheets.js';

const num = x => +(+x).toFixed(2), quote = s => '> ' + s.trim().replace(/\n/g, '\n> ');
const TASK = {
  raise: 'Raise the resolution. Same figure, same pose, same outline, same colours, only finer: draw what the pixels mean (face, hair, folds, hands) instead of blowing the pixels up, and invent nothing that is not there.',
  detail: 'Improve the detail: cleaner lines, a clearer face and hands, better shading and material, at the wanted resolution. Pose, outline, clothes and colours stay.',
  redraw: 'Redraw every figure anew in the same pose, at the same place and size. It stays the same character.',
  clothes: 'Change the clothes and colours as the owner describes below. Body, face, pose, size and place stay; the change looks the same in every figure, seen from its side.',
  style: 'Develop the drawing style as the owner describes below (if nothing is written: cleaner, richer, closer to a good animated film), the same way in every figure. Character, pose, size and place stay.',
  poses: 'Draw further pictures of the same character into the empty cells. The figures that are on the sheet already stay exactly as they are: they show the character, the scale and the floor.',
  free: 'Do what the owner describes below, the same way in every figure.',
};

export function brief({wish, can, rows, data, ground, palette, group, part, remark, neighbours, K}) {
  const f = wish.factor, mine = rows.filter(r => !r.ref), many = rows.length > 1, fresh = rows.some(r => r.new), later = part[0] > 1, sheets = data.sheets, of = r => sheets.find(s => s.n === r.sheet), C = sheets[0].canvas, even = sheets.every(s => s.canvas.w === C.w && s.canvas.h === C.h);
  const best = s => [s.layout.w, s.layout.h].map(v => Math.round(v / s.layout.scale * Math.max(f, s.layout.scale))).join(' x ');
  const says = r => r.ref ? 'there already, only to look at: leave it as it is' : r.new ? 'EMPTY, to draw: ' + (r.text || 'a further pose that fits the others') : r.time ? 'shown at ticks ' + r.time : 'a single picture';
  const line = r => { const y = of(r).layout, [x, t] = cellAt(y, r.cell); return `| ${r.ref ? '-' : r.n} | ${r.name} | ${of(r).file} | ${x}, ${t} | ${x + y.anchor[0]}, ${t + y.anchor[1]} | ${says(r)} |`; };
  return `# Sprites of a fighting game character

You work in this folder. Read this file to its end, look at the pictures in \`input/\`, then make the pictures asked for and write them below
\`output/\`. Change nothing outside \`output/\` (small programs of your own may stand in \`work/\`). Install nothing and ask nothing: what is open, decide yourself.

## The task

${TASK[wish.kind]}
${wish.text.trim() ? `\nIn the owner's words, which count most:\n\n${quote(wish.text)}\n` : ''}${remark ? `\n**This is a further round.** \`input/earlier-*.png\` is what was made before, in the same layout. Start from it, keep what is good, and change this:\n\n${quote(remark)}\n` : ''}
Wanted resolution: **${f} x the original** (one pixel of the original becomes ${f} x ${f}). ${f === 1 ? 'That is pixel art at the original size: hard edges, no blur, few colours' + (wish.colours === 'fighter' ? ', and only the colours listed below.' : '.') : 'True colours and soft shading are allowed; outlines stay clean.'}

## What you have

| File | What it is |
|---|---|
${sheets.map(s => `| \`input/${s.file}\` | ${s.layout.w} x ${s.layout.h}: the figures${fresh ? ' that are there and the empty cells to fill' : ' to change'}, in ${s.layout.cols} x ${s.layout.rows} equal cells of ${s.layout.cell.join(' x ')}, on the plain ground ${ground}; one pixel of the original is ${num(s.layout.scale)} pixels here |`).join('\n')}
| \`input/frames/NAME.png\` | the same figures one by one in the original's own pixels with clear ground${even ? `, each ${C.w * K} x ${C.h * K} with the standing point at ${C.ax * K}, ${C.ay * K}` : ' (sizes and standing points: `job.json`)'} |
| \`input/reference.png\` | the character standing: face, hair, clothes, colours and proportions |
${neighbours ? '| `input/neighbours.png` | pictures that play directly before or after these and are **not** to be changed; yours must go together with them |\n' : ''}${later ? '| `input/made.png` | made already in this job for other poses: the same character, line, colours and style go on here |\n' : ''}| \`job.json\` | all of this as data, for programs |

${group ? `The figures belong to one animation (60 ticks a second${group.length ? ', ' + group.length + ' ticks long' : ''}), in this order:` : 'The figures:'}

| No | Name | Sheet | Corner of its cell | Standing point | |
|---|---|---|---|---|---|
${rows.map(line).join('\n')}

Colours of the character: ${palette.join(' ')}

## What must hold

1. ${many ? 'All figures are one and the same person in one animation. Work on the sheet as a whole, never figure by figure: the same face, hair, clothes, colours, line and light everywhere.' : 'It stays the character of `input/reference.png`.'}
2. Every figure keeps its place: same cell, same standing point, same height, same direction, same pose${fresh ? ' (the new ones: the given standing point as their floor, the same body size)' : ''}. Nothing is centred anew, enlarged, turned, left out, added or put in another order.
3. On a sheet the ground stays plain ${ground}: no pattern, no shadow, no frame, no text, no lines between cells. In single files it is clear (alpha 0). ${ground} appears nowhere in a figure.
4. Nothing crosses the border of its cell.

## What to deliver

One of these two, whichever you do best:

- **Sheets**: ${sheets.map(s => `\`output/${s.file}\` (best ${best(s)})`).join(', ')}: the whole sheet in the same layout and proportions. Any resolution is fine; the studio fits and cuts it. This is the way for a picture generator: give it the sheet as the picture to edit, together with \`input/reference.png\`${later ? ' and `input/made.png`' : ''}, and copy what it made here (some generators leave it in a folder of their own: it counts only once it is in \`output/\`).
- **Single files**: ${mine.length === 1 ? `\`output/frames/${mine[0].name}.png\`` : '`output/frames/NAME.png` for every figure'}${even ? `, ${Math.round(C.w * f)} x ${Math.round(C.h * f)} with the standing point at ${num(C.ax * f)}, ${num(C.ay * f)}` : ' (`out_canvas` and `out_anchor` in `job.json`)'}, clear ground. This is the way for programs and for drawing by code.

${can.makePictures ? 'You have a picture generator: use it, on the whole sheet at once.' : 'Without a picture generator, work on the pixels with a program of your own (map colours, redraw areas, scale along the edges).'}${f > 1 ? ' Plain enlarging of the pixels, or only smoothing their edges, is not a result: the review measures that. If what you made cannot be used, try once more; do not hand in an enlargement instead.' : ''}

## Before you end

Open your result, put it beside the input and go through "What must hold" point by point; mend what does not hold. Then end with one short sentence: what you did, and what is not as asked.
`;
}
