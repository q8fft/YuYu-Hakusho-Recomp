// agy.js - AGY (Antigravity) CLI for the studio: what is installed and set (its client protocol and its own local commands, no model
// is asked), how one run is started (`agy -p`, its events as JSON lines) and what its lines say. Writes none of AGY's files.
// Holds no game data.
const two = (ar, en) => ({ar, en}), ORDER = ['none', 'low', 'medium', 'high', 'xhigh', 'max'];
const lines = s => s.split('\n').map(l => { try { return JSON.parse(l); } catch { return null; } }).filter(Boolean);
const apart = id => { const m = /^(.+)-(none|low|medium|high|xhigh|max)$/.exec(id); return m ? [m[1], m[2]] : [id, '']; };   // AGY names a model and its effort in one word
let models = [];

export async function detect(ask) {
  const [v, s, k, p, c] = await Promise.all(['version', 'state', 'skills', 'plugins', 'servers'].map(ask)), got = {};
  for (const m of lines(s.out)) if (m.id != null && m.result) got[m.id] = m.result;
  const all = got[1]?.models?.availableModels || [], by = new Map();
  if (!all.length) throw Error(s.err || v.err || 'agy: no answer');
  for (const m of all) { const [id, e] = apart(m.modelId); if (!by.has(id)) by.set(id, {id, name: m.name.replace(/ \([^()]*\)$/, e ? '' : '$&'), efforts: [], pictures: !!got[0]?.agentCapabilities?.promptCapabilities?.image}); if (e) by.get(id).efforts.push(e); }
  models = [...by.values()];
  for (const m of models) m.efforts.sort((a, b) => ORDER.indexOf(a) - ORDER.indexOf(b));
  const [model, effort] = apart(got[1].models.currentModelId || ''), list = s => { try { return JSON.parse(s); } catch { return []; } };
  const servers = c.out.split('\n').slice(1).map(l => /^(\S+)\s+\S+\s+enabled\b/.exec(l)?.[1]).filter(Boolean);
  return {
    version: v.out.trim(), models, model, effort, efforts: ORDER.filter(e => models.some(m => m.efforts.includes(e))),
    skills: (lines(k.out).find(m => m.event === 'command_result')?.command?.data?.skills || []).map(x => ({id: x.name, name: x.name, about: x.description})),
    plugins: list(p.out).filter(x => x.enabled).map(x => ({id: x.name, name: x.name, version: x.version || ''})),
    tools: [{id: 'web', name: two('قراءة صفحات الشبكة', 'Reading web pages'), about: ''}, ...servers.map(x => ({id: 'mcp:' + x, name: x, about: two('خادم أدوات مضبوط في AGY', 'A tool server set up in AGY')}))],
    modes: [{id: 'folder', name: two('ملفات المهمة وبرامج الرسم', 'The task\'s files, and programs that draw'), about: two('يكتب AGY في مجلد هذه المهمة، ويشغل Python وNode وImageMagick دون سؤال، وما يحتاج إلى سؤالك يُرفض. البرامج التي يكتبها تعمل بصلاحيات حسابك، ولا يحصرها نظام التشغيل في المجلد. هذا لهذا التشغيل وحده، وإعداداتك لا تتغير.', 'AGY writes in this task\'s folder and runs Python, Node and ImageMagick without asking; what needs a question to you is refused. The programs it writes run with your account\'s rights; the system does not keep them inside the folder. This holds for this run alone, your settings stay as they are.')},
      {id: 'own', name: two('كما هو مضبوط في AGY', 'As it is set in AGY'), about: two('الصلاحيات المضبوطة عندك في AGY. قد تسمح له بأكثر من مجلد المهمة.', 'The permissions you have set in AGY. They may allow it more than the task\'s folder.')}],
    mode: 'folder',
    can: {seePictures: !!got[0]?.agentCapabilities?.promptCapabilities?.image, makePictures: true, runPrograms: true, web: true, skills: true, sheets: [[832, 1248]]},   // the size its generator gave, in two runs
    run: two('يكتب AGY في مجلد هذه المهمة، ويشغل برامج الرسم التي يكتبها.', 'AGY writes in this task\'s folder and runs the drawing programs it writes.'),
    notes: [two('صور المولد في AGY بلا شفافية: يُبقي خلفية الورقة التي تُعطى له، وإن رسم صورة جديدة فخلفيتها بيضاء. وتبقى صوره أيضًا في مجلد AGY الخاص (.gemini/antigravity-cli/brain).', 'The pictures of AGY\'s generator have no transparency: it keeps the ground of a sheet it is given, and a new picture gets a white one. Its pictures also stay in AGY\'s own folder (.gemini/antigravity-cli/brain).')],
  };
}

const RUN = ['python', 'python3', 'py', 'node', 'magick'];
// a refused command ends AGY's whole run, and on Windows a rule holds for a command on one line only: so it is told what may run
const MAY = '\n\nWhat may run here without a question: python, node and magick, each as one command on one line that begins with the program\'s name. Write longer programs to a file in this folder and run that file (python draw.py). Do not use cd, pipes or any other command: they are refused, and that ends the run. Use your own file tools to read, list and write.';
export function start({prompt, pictures = [], model, effort, skill, tools, mode, extra = []}) {
  const a = ['--output-format', 'stream-json'], has = models.find(m => m.id === model)?.efforts;
  if (mode !== 'own') {
    const allow = [...RUN.map(p => `command(regex:${p} .*)`), ...tools?.includes('web') ? ['read_url(*)'] : [], ...(tools || []).filter(t => t.startsWith('mcp:')).map(t => `mcp(${t.slice(4)}/*)`)];
    a.push('--mode', 'accept-edits', '--settings', JSON.stringify({toolPermission: 'request-review', allowNonWorkspaceAccess: false, permissions: {allow}}));
  }
  if (model) { const e = effort || (has?.length ? has.includes('medium') ? 'medium' : has[0] : ''); a.push('--model', e && (!has || has.includes(e)) ? `${model}-${e}` : model); }
  else if (effort) a.push('--effort', effort);
  return {args: [...a, ...extra, '-p', (skill ? `/${skill} ` : '') + prompt + (pictures.length ? `\n\nLook at these pictures first: ${pictures.join(', ')}` : '') + (mode === 'own' ? '' : MAY)], stdin: ''};
}

export function read(line) {
  let m;
  try { m = JSON.parse(line); } catch { return /^error\b/i.test(line) ? {error: line} : line.trim() ? {text: line, quiet: true} : null; }
  if (m.event === 'init') return {step: 'start', text: m.init?.permission_mode || '', can: {makePictures: !!m.init?.tools?.includes('generate_image')}, quiet: true};
  if (m.event === 'result') {
    const r = m.result || {}, no = [...new Set((r.denied_actions || []).map(d => d.display_name || d.action))];
    return {...r.status === 'SUCCESS' ? {done: true, ...r.response ? {text: r.response} : {}} : {error: r.error?.message || r.error || r.response || r.status || 'agy'}, usage: r.usage, ...no.length ? {refused: no} : {}};
  }
  const s = m.step_update, i = s?.tool_info?.parameters || {}, sub = s?.subagent_info?.subagents || [];
  if (!s) return null;
  if (s.state === 'ERROR') return {error: String(s.tool_info?.error?.message || s.error?.message || s.tool_name || s.step_type).slice(0, 400), quiet: true};   // it goes on after these
  if (s.state !== 'ACTIVE') return null;                          // told when it began
  if (s.step_type === 'subagent') return {step: s.tool_name, text: sub.map(x => x.role || x.type_name).join(', ')};
  if (s.step_type === 'tool') return {step: s.tool_name, text: String(i.CommandLine || i.Path || i.AbsolutePath || i.TargetFile || i.Prompt || i.Query || Object.values(i).find(x => typeof x === 'string') || '').slice(0, 400)};
  return null;                                                    // its answer comes in pieces; `result` has it whole
}
