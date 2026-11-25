// Checks the pure run-journal helpers of RFIX/app.html in node: the duplicate
// check relies on them, and a wrong hash would silently skip a real command.
//
//   node tools/check_journal.js
//
// Exit code 1 on a failed case.

const fs = require('fs');
const path = require('path');

const HTML = path.join(__dirname, '..', 'RFIX', 'app.html');
const START = '// --- run journal: pure helpers';
const END = '// --- end run journal: pure helpers';

const source = fs.readFileSync(HTML, 'utf8');
const from = source.indexOf(START);
const to = source.indexOf(END);
if (from < 0 || to < 0 || to < from) {
  console.error('markers not found in RFIX/app.html — the block was moved or renamed');
  process.exit(1);
}
const body = source.slice(from, to);

const api = new Function(body + `
  return { nowStamp, stableStringify, hash32, paramsHash, journalStatus, journalError, journalGuids };`
)();

const cases = [];
function check(name, actual, expected) {
  cases.push({ name, ok: JSON.stringify(actual) === JSON.stringify(expected), actual, expected });
}

// --- stable stringify: key order must not change the hash --------------------
check('key order does not matter',
  api.stableStringify({ b: 1, a: { d: 2, c: [3, { f: 4, e: 5 }] } }),
  api.stableStringify({ a: { c: [3, { e: 5, f: 4 }], d: 2 }, b: 1 }));

check('arrays keep their order',
  api.stableStringify([1, 2]) === api.stableStringify([2, 1]), false);

// --- parameter hash ---------------------------------------------------------
const a = api.paramsHash('DeleteElements', { elementIds: [{ elementId: { guid: 'A' } }], dryRun: false });
const b = api.paramsHash('DeleteElements', { dryRun: false, elementIds: [{ elementId: { guid: 'A' } }] });
check('same parameters, same hash', a, b);
check('different command, different hash',
  api.paramsHash('DeleteWalls', { elementIds: [] }) === api.paramsHash('DeleteElements', { elementIds: [] }), false);
check('different guid, different hash',
  api.paramsHash('DeleteElements', { elementIds: [{ elementId: { guid: 'B' } }] }) ===
  api.paramsHash('DeleteElements', { elementIds: [{ elementId: { guid: 'A' } }] }), false);
check('hash is 8 hex chars', /^[0-9a-f]{8}$/.test(a), true);
check('empty params are stable', api.paramsHash('X', null), api.paramsHash('X', {}));

// --- status -----------------------------------------------------------------
check('ok response', api.journalStatus('{"succeeded":true,"executionResults":[]}'), 'ok');
check('nordlab error', api.journalStatus('{"nordlabError":"rejected by user"}'), 'error');
check('failed execution result', api.journalStatus('{"succeeded":false,"error":{"message":"no"},"executionResults":[]}'), 'error');
check('nested failure marker', api.journalStatus('{"executionResults":[{"succeeded":false}]}'), 'error');
check('non-json is ok', api.journalStatus('ok'), 'ok');

// --- error text -------------------------------------------------------------
check('error from nordlabError', api.journalError('{"nordlabError":"no workspace"}'), 'no workspace');
check('error from message', api.journalError('{"error":{"message":"missing wallsData"}}'), 'missing wallsData');
check('error from raw text', api.journalError('{"error":"bad request"}'), 'bad request');
check('no error', api.journalError('{"succeeded":true}'), '');

// --- element ids -------------------------------------------------------------
const guids = api.journalGuids(JSON.stringify({
  executionResults: [
    { elementId: { guid: '1811fb5e-e556-402e-a13b-2f67f21048f2' } },
    { elementId: { guid: '1811FB5E-E556-402E-A13B-2F67F21048F2' } },
    { elementId: { guid: '07E6E78C-1EA3-41D8-85FC-2887D3A2987D' } },
  ],
}));
check('ids are unique and upper-case', guids, ['1811FB5E-E556-402E-A13B-2F67F21048F2',
                                              '07E6E78C-1EA3-41D8-85FC-2887D3A2987D']);
check('no ids', api.journalGuids('{"ok":true}'), []);

// --- timestamp --------------------------------------------------------------
check('timestamp shape', /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}$/.test(api.nowStamp()), true);

// --- report -----------------------------------------------------------------
let failed = 0;
for (const item of cases) {
  if (item.ok) continue;
  failed += 1;
  console.error('FAIL ' + item.name + '\n  expected: ' + JSON.stringify(item.expected) +
                '\n  actual:   ' + JSON.stringify(item.actual));
}
console.log((cases.length - failed) + '/' + cases.length + ' journal checks passed');
process.exit(failed ? 1 : 0);
