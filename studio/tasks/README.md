# Tasks for agents

A task is one file here and its name in `list.json`. `js/agents.js` does the rest: choosing the agent, model, effort, skill, tools and
time, what leaves the computer, jobs with their progress, the frame of the review, trial, acceptance and remarks. It knows no task by name; a
task knows no agent. `sprites.js` is the first; one for moves, stages, music or stories is written the same way.

A page opens it with `openTask(id, what)` from `js/agents.js`. `what` is the task's own (plain data: it is kept with the job).

```js
export default {id: 'music', ar: 'الموسيقى', en: 'Music', start, form, missing, title, prepare, collect, compare, apply};
```

| Export | Does |
|---|---|
| `id`, `ar`, `en`, `minutes` | its name; the time a job has if nothing else is set |
| `kinds` | optional `{KIND: {ar, en}}`: kinds of it that may have an agent of their own; the wish says which in `wish.kind` |
| `start(what)` → wish | a wish to begin with; plain data |
| `form(what, wish, again)` → elements | the fields of the wish; they change it in place and call `again()` when the form looks different now |
| `advice(wish, can)` → words | optional: for an agent without a picture generator, what is to be expected of it for this wish; shown in the dialog |
| `missing(what, wish)` → words or null | why it cannot begin yet |
| `thumbs(what)` → elements | optional: what was chosen, to look at |
| `title(what, wish)` → words | the name of the job |
| `prepare(what, wish, {can, earlier})` → `[{title, files, brief, pictures, data}]` | the jobs, one after the other. `files`: `{"input/a.png": bytes, "brief.md": ...}`, put into the job's folder; `brief.md` is what the agent is told to read; `pictures`: names of those it should see; `data`: what `collect` needs later. `can`: what the agent can do (`makePictures`, `sheets` ...). `earlier`: `{items, remark}` when it is to improve an earlier result |
| `follow(data, items)` → `{files, pictures}` | only with several jobs: what the later ones get of the first |
| `collect({id, data, what, wish, files, read})` → `{items, notes}` | reads `output/` and checks it. An item: `{n, key, before, after, state: 'ok' / 'warn' / 'bad', why: [[code, words]]}` and what else the task needs; `after: null` or `bad`: it cannot be accepted. `notes`: `[[code, words]]` about all of it |
| `compare(item)` → element | before and after of one |
| `whole(items, {what, wish, now, again})` → element | optional: all of them together (an animation); `now()` gives the numbers of the chosen |
| `ways(what)` → `[[id, words]]` | optional: ways to accept (everywhere, only here) |
| `trial(items, {what, way})`, `trying()`, `endTrial()` | optional: in the running game without changing the pack. `trial` gives back words on what is seen there; `{bad: words}` when the game cannot be led to the picture: never let something else stand for it |
| `align(items)` → number | optional: puts right what stands off, when the owner asks for it |
| `apply(items, {what, wish, way, agent})` → words | into the pack through one `edit(...)`, so that Undo takes all of it back |
| `again(what, wish, items)` → `{what, wish, items}` | optional: the same task for some items, with a remark |

What must hold for every task: nothing enters the pack before it is accepted; what was not chosen stays untouched; what cannot be used is
said to be so in words; nothing taken from the game is written anywhere but into the job's folder and the player's own pack.

A check without any real agent: `test/agent/` is a stand-in with good and bad results (`tools/studio_check.py agents`).
