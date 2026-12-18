# Adding an agent

The studio knows no agent by name. An agent is a pair of files: `NAME.json` (which program, what it may be asked) and
`NAME.js` (how to understand its answers). Nothing is built again; reload the page.

Where they stand:

- here, `studio/agents/`: those that come with the studio;
- your own: a folder `agents` beside the folder `packs`. One with the same `id` takes the place of the studio's.

Start from a copy of one of the pairs here. `studio/test/agent/` has a stand-in that needs no account.

## NAME.json

| Field | Meaning |
|---|---|
| `id`, `name`, `provider` | short name (letters, digits, `-`), the name shown, the company it sends its work to |
| `programs` | where to look, in this order: a name on PATH, or a whole path; `%VARIABLE%` and `{dir}` (the definition's folder) are filled in |
| `first` | arguments that always come first (for a program run by another: `["{dir}/tool.py"]`) |
| `module` | the `.js` file |
| `asks` | the questions the page may ask, by name. Nothing else runs outside a job |
| `never` | arguments that are refused wherever they come from, with `*`: put every switch here that goes round the permissions |
| `env` | variables for its programs: `"NAME": "value"`, or `null` to take one away |

A question is a list of arguments, or an object:

| Field | Meaning |
|---|---|
| `args` | the arguments |
| `stdin` | a text, or a list of values: each goes in as one line of JSON. `{here}` is the folder it is asked in |
| `until` | a text, or a list: its input stays open until all of them stood in its answer (for programs that speak over stdin) |
| `limit` | seconds, 60 if left out |

Choose questions that ask no model: they cost nothing and are asked each time the page opens.

## NAME.js

A module with three functions. Texts for people are a text or `{ar, en}`.

**`detect(ask)`**: `await ask('version')` gives `{code, out, err}`. Returns what was really found:

    {version, model, effort, mode,                     what is set now
     models: [{id, name, efforts: [...]}],
     skills: [{id, name, about}], plugins: [...], tools: [{id, name, about}],
     modes: [{id, name, about}],                       what a run may do, in words: shown before the start
     can: {seePictures, makePictures, runPrograms, web, skills, sheets: [[w, h]]},
     run, notes}                                       one sentence on a run as it is; things to know

Leave out what the program did not tell. If it cannot be used, throw an error with its own words. Some answers hold an
e-mail address or an account: take only the fields you need.

**`start({folder, prompt, pictures, model, effort, skill, tools, mode, extra})`** returns `{args, stdin}` for one run in
`folder`, which is also the current folder. What the user did not choose is empty: pass no switch for it, then it runs as
it is set. Put the prompt on stdin if the program allows it.

**`read(line)`** gets each line of its output: `{text}`, `{step, text}` (a tool it uses), `{error}`, `{done: true, usage}`,
with `refused: [...]` if it was not allowed something, `quiet: true` for what only the full log shows; or `null`.

## Permissions

- Ask for the least that works, for this run only, by switches. Never write the agent's settings, never read its sign-in.
- Find out what happens when something is refused: nobody can answer a question there. Some agents go on, others end
  the whole run. So `start()` tells the agent in the prompt what may run.
- Say in `modes` what is allowed in plain words, also what is not guarded: some agents have a sandbox, others have none
  on many Windows computers, and a program they write runs with the user's rights.

## What the studio does with a job

A folder of its own (`%LOCALAPPDATA%\YuYuStudio\jobs\...`), outside the game and every project. The program starts
without a window, with its arguments as a list and no shell; `.cmd` files are resolved to what they start. It ends with
all it started when you stop it, when its time is up (an hour if nothing is said) and when the studio closes.

## Trying it

`python tools/agents_check.py` checks the studio's side with the stand-in. For your agent: open the page, look at what
it found, then give it one sprite with a cheap model.
