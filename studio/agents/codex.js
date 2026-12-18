// codex.js - Codex CLI for the studio: what is installed and set (asked of its own app server), how one run is started
// (`codex exec`, its events as JSON lines) and what its lines say. Writes none of Codex's files. Holds no game data.
const two = (ar, en) => ({ar, en}), quoted = v => JSON.stringify(String(v));
let servers = [];                                                // the tool servers detect() has seen
const lines = s => s.split('\n').map(l => { try { return JSON.parse(l); } catch { return null; } }).filter(Boolean);

export async function detect(ask) {
  const [v, s] = await Promise.all([ask('version'), ask('state')]), got = {}, notes = [];
  for (const m of lines(s.out)) if (m.id != null && m.result) got[m.id] = m.result;
  const set = got[2]?.config || {};
  let list = got[1]?.data?.filter(m => !m.hidden).map(m => ({id: m.model, name: m.displayName, about: m.description, efforts: m.supportedReasoningEfforts.map(e => e.reasoningEffort), effort: m.defaultReasoningEffort, pictures: m.inputModalities?.includes('image')}));
  if (!list) {                                                  // an older one without this server: its list of models alone
    const a = lines((await ask('models')).out)[0];
    list = (a?.models || []).filter(m => m.visibility === 'list').map(m => ({id: m.slug, name: m.display_name, about: m.description, efforts: m.supported_reasoning_levels.map(e => e.effort), effort: m.default_reasoning_level, pictures: m.input_modalities?.includes('image')}));
  }
  if (!list.length) throw Error(s.err || v.err || 'codex: no answer');
  if (set.model && !list.some(m => m.id === set.model)) notes.push(two(`النموذج المضبوط في إعدادات Codex (${set.model}) غير موجود في قائمة هذا الإصدار. إن رفضه Codex فاختر نموذجًا من القائمة.`, `The model set in Codex (${set.model}) is not in the list this version gives. If Codex refuses it, choose one from the list.`));
  servers = Object.entries(set.mcp_servers || {}).filter(([k, m]) => m.enabled !== false && /^[\w-]+$/.test(k)).map(([k]) => k);
  const makes = got[3] ? !!got[3].imageGeneration : undefined;
  if (makes) notes.push(two('يختار Codex بنفسه بين مولد الصور وكتابة برنامج يرسم. مهارة imagegen، إن كانت في القائمة، تجعله يستعمل المولد. وتبقى صور المولد أيضًا في مجلد Codex الخاص (.codex/generated_images).', 'Codex chooses by itself between its picture generator and a program that draws. The skill imagegen, if it is in the list, makes it use the generator. The generator\'s pictures also stay in Codex\'s own folder (.codex/generated_images).'));
  return {
    version: v.out.trim().split(/\s+/).pop(), models: list, model: set.model || '', effort: set.model_reasoning_effort || '',
    efforts: [...new Set(list.flatMap(m => m.efforts))],
    skills: (got[4]?.data?.[0]?.skills || []).filter(k => k.enabled).map(k => ({id: k.name, name: k.interface?.displayName || k.name, about: k.interface?.shortDescription || k.shortDescription || k.description})),
    plugins: (got[5]?.marketplaces || []).flatMap(m => m.plugins).filter(p => p.installed && p.enabled).map(p => ({id: p.id, name: p.interface?.displayName || p.name, version: p.localVersion || p.version || ''})),
    tools: [...makes ? [{id: 'image', name: two('مولد الصور', 'Picture generator'), about: two('يرسم الصور بمولد OpenAI', 'Makes pictures with the generator of OpenAI')}] : [],
      ...got[3]?.webSearch ? [{id: 'web', name: two('البحث في الشبكة', 'Web search'), about: ''}] : [],
      ...servers.map(k => ({id: 'mcp:' + k, name: k, about: two('خادم أدوات مضبوط في Codex', 'A tool server set up in Codex')}))],
    modes: [{id: 'workspace', name: two('مجلد المهمة فقط', 'The task\'s folder only'), about: two('يقرأ Codex الملفات ويكتب في مجلد هذه المهمة فقط، داخل صندوقه المعزول، وبلا شبكة لأوامره.', 'Codex reads files and writes only in this task\'s folder, inside its sandbox; its commands have no network.')},
      {id: 'own', name: two('كما هو مضبوط في Codex', 'As it is set in Codex'), about: two(`إعداداته الآن: العزل ${set.sandbox_mode || 'الافتراضي'}، والموافقات ${set.approval_policy || 'الافتراضية'}.`, `Set now: sandbox ${set.sandbox_mode || 'default'}, approvals ${set.approval_policy || 'default'}.`)}],
    mode: 'workspace',
    can: {seePictures: list.some(m => m.pictures), makePictures: makes, runPrograms: true, web: got[3]?.webSearch, skills: true},
    run: two('يكتب Codex في مجلد هذه المهمة فقط.', 'Codex writes only in this task\'s folder.'), notes,
  };
}

export function start({folder, prompt, pictures = [], model, effort, skill, tools, mode, extra = []}) {
  const a = ['exec', '--json', '--skip-git-repo-check', '--color', 'never', '-C', folder];
  if (mode !== 'own') a.push('-s', 'workspace-write');
  if (model) a.push('-m', model);
  if (effort) a.push('-c', 'model_reasoning_effort=' + quoted(effort));
  if (tools) {                                                   // the user's choice of tools for this run; nothing chosen: as it is set
    a.push(tools.includes('image') ? '--enable' : '--disable', 'image_generation', '-c', 'web_search=' + quoted(tools.includes('web') ? 'live' : 'disabled'));
    for (const k of servers) if (!tools.includes('mcp:' + k)) a.push('-c', `mcp_servers.${k}.enabled=false`);
  }
  for (const p of pictures) a.push('-i', /^([a-z]:|\/)/i.test(p) ? p : folder + '/' + p);
  a.push(...extra, '-');                                         // the prompt comes through the standard input
  return {args: a, stdin: (skill ? `Use the skill $${skill} for this task.\n\n` : '') + prompt};
}

const STEP = {command_execution: i => i.command, file_change: i => (i.changes || []).map(c => `${c.kind} ${c.path}`).join(', '), mcp_tool_call: i => `${i.server}.${i.tool}`, web_search: i => i.query, reasoning: i => i.text, image_generation: i => i.status || ''};
export function read(line) {
  let m;
  try { m = JSON.parse(line); } catch { return /^error\b/i.test(line) ? {error: line} : line.trim() ? {text: line, quiet: true} : null; }   // its own log, in between
  const i = m.item;
  if (m.type === 'turn.completed') return {done: true, usage: m.usage};
  if (m.type === 'turn.failed' || m.type === 'error') return {error: m.error?.message || m.message || 'error'};
  if (!i) return null;
  if (i.type === 'agent_message') return m.type === 'item.completed' ? {text: i.text} : null;
  if (i.type === 'error') return {error: i.message, quiet: true};
  return m.type === 'item.started' || m.type === 'item.completed' ? {step: i.type, text: (STEP[i.type]?.(i) || '').slice(0, 400), finished: m.type === 'item.completed'} : null;
}
