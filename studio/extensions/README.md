# Pages of your own

The studio is plain JavaScript modules: no build, no packages. A file in this folder that `list.json` names is loaded with the
studio, and what it registers is a page like the others.

```json
["balance.js"]
```

`balance.js` is a working example: every fighter of the pack in one table, each value a field.

## What a page is

```js
import {page, t, el, S, edit} from '../js/core.js';
page({id: 'mine', order: 85, icon: '★', ar: 'صفحتي', en: 'My page', render(root, arg) { root.append(el('h1', {}, t('مرحبًا', 'Hello'))); }, leave() {}});
```

`render` fills an empty element and runs again after every change; `arg` is what follows `#/mine/` in the address.

## What it may use

| From | What |
|---|---|
| `core.js` `S` | `S.doc` the pack (docs/CONTENT_FORMAT.md), `S.files`, `S.fighters`, `S.moves`, `S.messages` |
| `core.js` `edit(label, doc => {...}, {files, merge, quiet})` | the only way to change a pack: it is saved, the engine loads it, and Undo takes it back |
| `core.js` `numberField textField selectField check field button card note ask dialog toast` | fields bound to a path of the pack, with inherited values marked |
| `core.js` `api(command, values)` | any command of the engine (the list is in docs/CONTENT_FORMAT.md, "The engine for tools") |
| `core.js` `choices label origin entry full go on emit` | names of things, where they come from, moving between pages, events (`change`, `loaded`, `tick`) |
| `parts.js` | pickers for pictures, fighters, moves and sounds; editors for rules and computer play |
| `live.js` | `duel tryBattle prepare seek replay play` : anything at once in the running game |

A page runs with the studio's own rights on this computer: add only pages you trust.
