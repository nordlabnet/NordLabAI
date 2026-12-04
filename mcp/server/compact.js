'use strict';
// NordLab - a command answer that is too long for the model, made short and still valid JSON.
// The same function is in RFIX/app.html between the "tool result: pure helpers" markers;
// tools/check_tool_result.js checks that both copies give the same answer.

// --- tool result: pure helpers (keep in sync with RFIX/app.html) ---
function compactToolResult(text, cap) {
  text = String(text == null ? '' : text);
  if (text.length <= cap) return text;
  const note = 'The answer has ' + text.length + ' characters, more than the ' + cap +
    ' that fit. Shown: the first items of each long list, long texts cut. ' +
    'Do not guess the rest: narrow the request (a filter, fewer elements, fewer fields) and run it again.';
  let data;
  try { data = JSON.parse(text); } catch (e) {
    return text.slice(0, Math.max(0, cap - note.length - 10)) + '\n…[cut] ' + note;
  }
  const lists = {};
  function shrink(v, keep, strMax, path) {
    if (typeof v === 'string') return v.length > strMax ? v.slice(0, strMax) + '…[' + v.length + ' chars]' : v;
    if (Array.isArray(v)) {
      if (v.length > keep) lists[path || '$'] = v.length;
      return v.slice(0, keep).map((x, i) => shrink(x, keep, strMax, (path || '$') + '[' + i + ']'));
    }
    if (v && typeof v === 'object') {
      const o = {};
      for (const k of Object.keys(v)) o[k] = shrink(v[k], keep, strMax, (path ? path + '.' : '') + k);
      return o;
    }
    return v;
  }
  function wrap(d) {
    return JSON.stringify({ nordlabTruncated: true, totalChars: text.length, note: note, listLengths: lists, data: d });
  }
  for (const [keep, strMax] of [[50, 2000], [20, 1000], [10, 500], [5, 300], [3, 200], [1, 120]]) {
    for (const k of Object.keys(lists)) delete lists[k];
    const out = wrap(shrink(data, keep, strMax, ''));
    if (out.length <= cap) return out;
  }
  // Still too big (very many keys): the shape only.
  function shape(v, depth) {
    if (Array.isArray(v)) return depth > 3 ? 'array(' + v.length + ')' : [v.length ? shape(v[0], depth + 1) : 'empty', 'array(' + v.length + ')'];
    if (v && typeof v === 'object') {
      const keys = Object.keys(v);
      if (depth > 3) return 'object(' + keys.length + ' keys)';
      const o = {};
      for (const k of keys.slice(0, 40)) o[k] = shape(v[k], depth + 1);
      if (keys.length > 40) o['…'] = (keys.length - 40) + ' more keys';
      return o;
    }
    return typeof v;
  }
  for (const k of Object.keys(lists)) delete lists[k];
  const out = JSON.stringify({ nordlabTruncated: true, totalChars: text.length, note: note, shape: shape(data, 0) });
  return out.length <= cap ? out : JSON.stringify({ nordlabTruncated: true, totalChars: text.length, note: note });
}
// --- end tool result: pure helpers ---

module.exports = { compactToolResult };
