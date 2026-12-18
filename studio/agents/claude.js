// claude.js - Claude Code for the studio: what is installed and set (its own control messages, no model is asked), how one run is
// started (`claude -p`, its events as JSON lines) and what its lines say. Writes none of Claude's files. Holds no game data.
const two = (ar, en) => ({ar, en});
const lines = s => s.split('\n').map(l => { try { return JSON.parse(l); } catch { return null; } }).filter(Boolean);
const server = k => 'mcp__' + k.replace(/[^\w-]/g, '_');
let servers = [];                                                // the tool servers detect() has seen

export async function detect(ask) {
  const [v, s, p] = await Promise.all([ask('version'), ask('state'), ask('plugins')]), got = {};
  for (const m of lines(s.out)) if (m.type === 'control_response' && m.response?.subtype === 'success') got[m.response.request_id] = m.response.response;   // the account it also tells is left alone
  const all = (got.models?.models || []).map(m => ({id: m.value, name: m.displayName, about: m.description, efforts: m.supportsEffort ? m.supportedEffortLevels : [], real: m.resolvedModel, pictures: true}));
  if (!all.length) throw Error(s.err || v.err || 'claude: no answer');
  const list = all.filter(m => m.id !== 'default'), set = got.settings?.applied || {}, notes = [];
  servers = (got.servers?.mcpServers || []).filter(m => ['connected', 'pending'].includes(m.status) && m.source !== 'plugin').map(m => m.name);
  let plugins = [];
  try { plugins = JSON.parse(p.out).filter(q => q.enabled).map(q => ({id: q.id, name: q.id.split('@')[0], version: q.version === 'unknown' ? '' : q.version})); } catch { }
  notes.push(two('ليس في Claude Code مولد صور. يرى الصور، ويرسم بكتابة برامج (Python أو Node أو غيرهما) وتشغيلها، إن وُجدت على هذا الحاسوب.', 'Claude Code has no picture generator. It sees pictures, and draws by writing and running programs (Python, Node or others), if they are on this computer.'));
  return {
    version: v.out.trim().split(/\s+/)[0], models: list, model: (list.find(m => m.real === set.model) || list.find(m => m.id === set.model))?.id || set.model || '', effort: set.effort || '',
    efforts: [...new Set(list.flatMap(m => m.efforts))],
    skills: (got.models.commands || []).filter(c => c.name.includes(':') || /\((user|project|claude\.ai sync|plugin.*)\)\s*$/.test(c.description)).map(c => ({id: c.name, name: c.name, about: c.description.replace(/\s*\([^()]*\)\s*$/, '')})),
    plugins,
    tools: [{id: 'WebSearch', name: two('البحث في الشبكة', 'Web search'), about: ''}, {id: 'WebFetch', name: two('قراءة صفحات الشبكة', 'Reading web pages'), about: ''}, {id: 'Task', name: two('وكلاء فرعيون', 'Agents of its own'), about: two('يوزع العمل على وكلاء تابعين له', 'Spreads the work over agents below it')},
      ...servers.map(k => ({id: 'mcp:' + k, name: k, about: two('خادم أدوات مضبوط في Claude Code', 'A tool server set up in Claude Code')}))],
    modes: [{id: 'programs', name: two('ملفات المهمة وبرامج الرسم', 'The task\'s files, and programs that draw'), about: two('يكتب ملفاته في مجلد هذه المهمة، ويشغل Python وNode وImageMagick دون سؤال. لا صندوق معزول في Claude Code على ويندوز: البرامج التي يكتبها تعمل بصلاحياتك.', 'Claude writes files in this task\'s folder and runs Python, Node and ImageMagick without asking. Claude Code has no sandbox on Windows: the programs it writes run with your own rights.')},
      {id: 'files', name: two('ملفات المهمة فقط', 'The task\'s files only'), about: two('يكتب ملفات نصية في مجلد هذه المهمة ولا يشغل أي برنامج. لا تنتج بهذا صور PNG، بل SVG فقط.', 'Claude writes text files in this task\'s folder and runs no program. No PNG pictures can come this way, only SVG.')},
      {id: 'own', name: two('كما هو مضبوط في Claude Code', 'As it is set in Claude Code'), about: two('صلاحياته المضبوطة عندك. ما يحتاج إلى سؤالك يُرفض، لأن التشغيل يجري بلا نافذة.', 'The permissions you have set. What needs a question to you is refused, since the run has no window.')}],
    mode: 'programs',
    can: {seePictures: true, makePictures: false, runPrograms: true, web: true, skills: true},
    run: two('يكتب Claude في مجلد هذه المهمة، ويشغل برامج الرسم التي يكتبها.', 'Claude writes in this task\'s folder and runs the drawing programs it writes.'), notes,
  };
}

const OTHERS = ['WebSearch', 'WebFetch', 'Task'], FILES = ['Read', 'Glob', 'Grep', 'Edit', 'Write'], RUN = ['python', 'python3', 'py', 'node', 'magick'].flatMap(p => [`Bash(${p} *)`, `PowerShell(${p} *)`]);
// told before, so that no try is lost on a refusal
const MAY = {programs: '\n\nWhat may run here without a question: python, node and magick, each as one plain command that begins with the program\'s name (the folder is already the current one: no cd, no here-documents). Write longer programs to a file with the Write tool and run that file. Other commands are refused.', files: '\n\nNo program may run here: only your file tools work.'};
export function start({prompt, pictures = [], model, effort, skill, tools, mode, extra = []}) {
  const a = ['-p', '--output-format', 'stream-json', '--verbose'], may = [];
  if (mode !== 'own') {                                          // what a drawing task needs, and none of Claude's other tools (timers, messages, remote runs)
    a.push('--permission-mode', 'acceptEdits', '--tools', [...FILES, 'Skill', ...mode === 'files' ? [] : ['Bash', 'PowerShell'], ...OTHERS.filter(t => !tools || tools.includes(t))].join(','));
    may.push(...FILES, ...mode === 'files' ? [] : RUN);
  }
  if (model) a.push('--model', model);
  if (effort) a.push('--effort', effort);
  if (skill) may.push(`Skill(${skill})`);
  if (tools) {                                                   // the user's choice of tools for this run; nothing chosen: as it is set
    const on = t => tools.includes(t), not = OTHERS.filter(t => !on(t));
    may.push(...OTHERS.filter(on), ...servers.filter(k => on('mcp:' + k)).map(server));
    if (!tools.some(t => t.startsWith('mcp:'))) a.push('--strict-mcp-config'); else not.push(...servers.filter(k => !on('mcp:' + k)).map(server));
    if (not.length) a.push('--disallowedTools', not.join(','));
  }
  if (may.length) a.push('--allowedTools', may.join(','));
  return {args: [...a, ...extra], stdin: (skill ? `/${skill} ` : '') + prompt + (pictures.length ? `\n\nLook at these pictures with the Read tool first: ${pictures.join(', ')}` : '') + (mode === 'own' ? '' : MAY[mode] || MAY.programs)};
}

const USE = i => i.command || i.file_path || i.pattern || i.query || i.url || i.skill || i.description || '';
export function read(line) {
  let m;
  try { m = JSON.parse(line); } catch { return /^error\b/i.test(line) ? {error: line} : line.trim() ? {text: line, quiet: true} : null; }
  if (m.type === 'system') return m.subtype === 'init' ? {text: `${m.model}`, step: 'start', quiet: true} : null;
  if (m.type === 'result') {
    const no = [...new Set((m.permission_denials || []).map(d => `${d.tool_name}: ${USE(d.tool_input || {})}`.slice(0, 200)))];
    return {...m.is_error ? {error: m.result || (m.errors || []).join('\n') || m.subtype} : {done: true}, usage: {...m.usage, cost: m.total_cost_usd}, ...no.length ? {refused: no} : {}};
  }
  if (m.type !== 'assistant' && m.type !== 'user') return null;
  const c = Array.isArray(m.message?.content) ? m.message.content : [], use = c.find(x => x.type === 'tool_use'), text = c.filter(x => x.type === 'text').map(x => x.text).join('\n');
  if (m.type === 'user') { const r = c.find(x => x.type === 'tool_result' && x.is_error); return r ? {error: String(Array.isArray(r.content) ? r.content.map(x => x.text || '').join(' ') : r.content).slice(0, 400), quiet: true} : null; }
  return use ? {step: use.name, text: String(USE(use.input || {})).slice(0, 400)} : text ? {text} : null;
}
