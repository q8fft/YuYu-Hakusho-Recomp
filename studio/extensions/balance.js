// balance.js - an example of a page of one's own: the fighters of the pack in one table, every value a field.
import {S, t, el, page, api, edit, number, numberOf, label, put, note, card} from '../js/core.js';
import {STATS} from '../js/parts.js';

page({id: 'balance', order: 85, icon: '⚖', ar: 'الموازنة', en: 'Balance', async render(root) {
  const list = Object.keys(S.doc?.fighters || {}), base = [];
  for (const id of list) base.push((await api('values', {who: numberOf(S.doc.fighters[id].base || id)})).stats || {});
  const cell = (id, i, [k, , name]) => { const v = S.doc.fighters[id].stats?.[k], now = number(v, base[i][k]); return el('td', {}, el('input', {type: 'number', min: 0, max: 255, value: String(now), style: {width: '70px', fontWeight: v == null ? '' : 'bold'}, data: {key: id + k}, onchange: e => edit(t('موازنة ', 'Balance ') + name, d => put(d, ['fighters', id, 'stats', k], +e.target.value === base[i][k] ? undefined : +e.target.value))})); };
  root.append(el('h1', {}, t('موازنة المقاتلين', 'Balance of the fighters')), card(null,
    list.length ? el('table', {}, el('tr', {}, el('th'), STATS.map(([, ar, en]) => el('th', {}, t(ar, en)))), list.map((id, i) => el('tr', {}, el('td', {}, label('fighters', id)), STATS.map(s => cell(id, i, s))))) : note(t('لا مقاتلين في الحزمة.', 'No fighters in the pack.')),
    note(t('الغامق قيمة تخص المقاتل؛ غيره موروث.', 'Bold: the fighter’s own value; the rest comes from his base.'))));
}});
