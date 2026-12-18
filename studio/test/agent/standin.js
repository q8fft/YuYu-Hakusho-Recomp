// standin.js - the module of the stand-in agent (standin.py), for checks only; never given away. Holds no game data.
export async function detect(ask) {
  const [v, m] = [await ask('version'), await ask('models')];
  return {version: v.out.trim(), models: m.out.trim().split('\n').map(l => { const [id, name] = l.split('\t'); return {id, name: name.trim(), efforts: ['low', 'high']}; }), model: 'good', efforts: ['low', 'high'], effort: 'low',
    skills: [{id: 'redraw', name: 'redraw', about: 'draws'}], tools: [], plugins: [], modes: [], can: {seePictures: true, makePictures: true, skills: true}, run: {ar: 'يكتب في مجلد المهمة فقط.', en: 'Writes only in the task\'s folder.'}, notes: []};
}
export const start = ({folder, prompt, pictures, model, effort, skill, extra = []}) => ({args: ['run', '--model', model || 'good', '--effort', effort || 'low', ...skill ? ['--skill', skill] : [], ...(pictures || []).flatMap(p => ['--picture', p]), '--folder', folder, ...extra], stdin: prompt});
export function read(line) {
  try { const m = JSON.parse(line); return m.say ? {text: m.say} : m.error ? {error: m.error} : m.done ? {done: true, usage: m.usage} : null; } catch { return line.trim() ? {text: line} : null; }
}
