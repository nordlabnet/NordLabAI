// Checks compactToolResult: a command answer longer than the limit reaches the model as
// valid JSON (first items of long lists, their real lengths, a note to narrow the request),
// never as an object cut in the middle. The palette (RFIX/app.html) and the MCP server
// (mcp/server/compact.js) carry the same function; both are checked and must agree.
//
//   node tools/check_tool_result.js
//
// Exit code 1 on a failed case.

const fs = require('fs');
const path = require('path');

const HTML = path.join(__dirname, '..', 'RFIX', 'app.html');
const START = '// --- tool result: pure helpers';
const END = '// --- end tool result: pure helpers ---';

const source = fs.readFileSync(HTML, 'utf8');
const from = source.indexOf(START);
const to = source.indexOf(END);
if (from < 0 || to < 0 || to < from) {
  console.error('markers not found in RFIX/app.html — the block was moved or renamed');
  process.exit(1);
}
const palette = new Function(source.slice(from, to) + '\nreturn compactToolResult;')();
const server = require(path.join(__dirname, '..', 'mcp', 'server', 'compact.js')).compactToolResult;

const cases = [];
function check(name, ok, detail) {
  cases.push({ name, ok: !!ok, detail });
}
function parses(text) {
  try { JSON.parse(text); return true; } catch (e) { return false; }
}

const guid = (i) => ('0000000' + i.toString(16)).slice(-8).toUpperCase() + '-0000-4000-8000-000000000000';
const many = JSON.stringify({ succeeded: true, result: { addOnCommandResponse: {
  elements: Array.from({ length: 5000 }, (_, i) => ({ elementId: { guid: guid(i) } })) } } });
const wide = JSON.stringify(Object.fromEntries(Array.from({ length: 4000 }, (_, i) => ['key' + i, 'value ' + i])));
const longText = JSON.stringify({ text: 'x'.repeat(50000) });
const notJson = 'plain text '.repeat(5000);
const small = JSON.stringify({ succeeded: true, result: { a: 1 } });

for (const [label, fn] of [['palette', palette], ['server', server]]) {
  check(label + ': short answer unchanged', fn(small, 20000) === small);

  const a = fn(many, 20000);
  check(label + ': long list fits the limit', a.length <= 20000, a.length);
  check(label + ': long list stays valid JSON', parses(a));
  const p = parses(a) ? JSON.parse(a) : {};
  check(label + ': says it was shortened', p.nordlabTruncated === true && p.totalChars === many.length);
  check(label + ': gives the real list length',
    (p.listLengths || {})['result.addOnCommandResponse.elements'] === 5000, JSON.stringify(p.listLengths));
  const kept = (((p.data || {}).result || {}).addOnCommandResponse || {}).elements || [];
  check(label + ': keeps the first elements in order', kept.length > 0 && kept[0].elementId.guid === guid(0));
  check(label + ': asks to narrow the request', /narrow the request/.test(p.note || ''));

  const w = fn(wide, 20000);
  check(label + ': many keys -> valid JSON within the limit', parses(w) && w.length <= 20000, w.length);

  const t = fn(longText, 20000);
  check(label + ': long string cut inside valid JSON', parses(t) && t.length <= 20000);

  const n = fn(notJson, 20000);
  check(label + ': plain text cut with a note', n.length <= 20000 && /narrow the request/.test(n));

  const d = fn(many, 200000);
  check(label + ': bigger limit for documents', d.length <= 200000 && parses(d));
}

for (const [text, cap] of [[many, 20000], [wide, 20000], [longText, 20000], [notJson, 20000], [many, 120000]]) {
  check('palette and server agree (' + text.length + '/' + cap + ')', palette(text, cap) === server(text, cap));
}

const failed = cases.filter((c) => !c.ok);
for (const c of failed) console.log('FAIL', c.name, c.detail === undefined ? '' : '— ' + c.detail);
console.log(`${cases.length - failed.length}/${cases.length} tool result checks passed`);
process.exit(failed.length ? 1 : 0);
