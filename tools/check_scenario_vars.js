// Checks the scenario variable engine and the parameter shape check of
// RFIX/app.html in node. Both exist because the palette used to send literal
// "{{found.elements}}" to Archicad and accept whatever came back.
//
//   node tools/check_scenario_vars.js
//
// Exit code 1 on a failed case.

const fs = require('fs');
const path = require('path');

const HTML = path.join(__dirname, '..', 'RFIX', 'app.html');
const START = '// --- scenario variables and type checks';
const END = '// --- end scenario variables ---';

const source = fs.readFileSync(HTML, 'utf8');
const from = source.indexOf(START);
const to = source.indexOf(END);
if (from < 0 || to < 0 || to < from) {
  console.error('markers not found in RFIX/app.html — the block was moved or renamed');
  process.exit(1);
}
const body = source.slice(from, to);

const api = new Function(body + `
  return { lookupVar, varHint, substitute, checkValueShape,
           collectPlaceholders, checkVarPath, schemaKeyProblems, tokensOf };`
)();

const cases = [];
function check(name, actual, expected) {
  cases.push({ name, ok: JSON.stringify(actual) === JSON.stringify(expected), actual, expected });
}

// --- lookups -----------------------------------------------------------------
const vars = {
  minWidth: '1.5',
  found: { elements: [{ elementId: { guid: 'AC8DD10D-7A3C-452E-94E7-6728454FEF8A' } }], count: 7 },
  rows: [[1, 2], [3, 4]],
  story: 0,
  flag: true,
};

check('plain key', api.lookupVar('minWidth', vars), '1.5');
check('dotted path', api.lookupVar('found.count', vars), 7);
check('array index in a path', api.lookupVar('found.elements[0].elementId.guid', vars), 'AC8DD10D-7A3C-452E-94E7-6728454FEF8A');
check('two indexes', api.lookupVar('rows[1][0]', vars), 3);
check('missing root', api.lookupVar('nope.elements', vars), undefined);
check('missing leaf', api.lookupVar('found.nope', vars), undefined);

// --- substitute --------------------------------------------------------------
check('exact placeholder keeps the type', api.substitute('{{found.elements}}', vars), vars.found.elements);
check('exact number keeps the type', api.substitute('{{story}}', vars), 0);
check('text placeholder becomes text', api.substitute('шире {{minWidth}} м', vars), 'шире 1.5 м');
check('exact object placeholder keeps the object', api.substitute('{{found}}', vars), vars.found);
check('an object inside text becomes JSON', api.substitute('count {{found}}', vars), 'count ' + JSON.stringify(vars.found));
check('nested params are walked', api.substitute({ a: ['{{minWidth}}', { b: '{{found.count}}' }] }, vars),
  { a: ['1.5', { b: 7 }] });

const missing = [];
api.substitute({ p: '{{found.nope}}', q: 'x' }, vars, missing);
check('unresolved path is reported', missing, ['found.nope']);

const missingWhole = [];
api.substitute({ p: '{{nope.elements}}' }, vars, missingWhole);
check('unknown root is reported', missingWhole, ['nope.elements']);
check('known variables are described', api.varHint('found.nope', vars), 'found: elements, count');
check('arrays are described by length', api.varHint('rows[0]', vars), 'rows: array of 2');

// --- parameter shape check ---------------------------------------------------
const criteriaSchema = {
  type: 'object',
  properties: {
    types: { type: 'array', items: { type: 'string' } },
    propertyCriteria: {
      type: 'array',
      items: {
        type: 'object',
        properties: { value: { type: 'string' }, operator: { type: 'string', enum: ['greaterThan'] } },
        required: ['value'],
      },
    },
  },
};

check('a number where a string is expected',
  api.checkValueShape('params', { propertyCriteria: [{ value: 1500, operator: 'greaterThan' }] }, criteriaSchema, 0),
  'wrong type at params.propertyCriteria[0].value: expected string, got number');

check('the correct criteria pass',
  api.checkValueShape('params', { propertyCriteria: [{ value: '1.5', operator: 'greaterThan' }] }, criteriaSchema, 0),
  null);

check('a string array passes',
  api.checkValueShape('params', { types: ['Window'] }, criteriaSchema, 0), null);

check('a string where an array is expected',
  api.checkValueShape('params', { types: 'Window' }, criteriaSchema, 0),
  'wrong type at params.types: expected array, got string "Window"');

// --- static path check against output schemas --------------------------------
const foundSchema = {
  type: 'object',
  properties: {
    count: { type: 'integer' },
    elements: {
      type: 'array',
      items: {
        type: 'object',
        properties: { elementId: { type: 'object', properties: { guid: { type: 'string' } } } },
      },
    },
  },
};
const schemas = { found: foundSchema, minWidth: null };

check('path into a response', api.checkVarPath('found.elements[0].elementId.guid', schemas), { known: true, ok: true });
check('path to a scalar field', api.checkVarPath('found.count', schemas), { known: true, ok: true });
check('unknown root', api.checkVarPath('nope.elements', schemas), { known: false, ok: false });
check('wrong field name',
  api.checkVarPath('found.result', schemas),
  { known: true, ok: false, at: 'found', available: ['count', 'elements'] });
check('index into a non-array',
  api.checkVarPath('found[0]', schemas),
  { known: true, ok: false, at: 'found', available: [] });
check('a param has no known shape', api.checkVarPath('minWidth', schemas), { known: true, ok: true });

check('placeholders are collected deeply',
  api.collectPlaceholders({ a: '{{x}}', b: ['{{y.z}}', { c: 'no placeholder' }] }, []),
  ['x', 'y.z']);

// --- key / enum check --------------------------------------------------------
const inputSchema = {
  type: 'object',
  additionalProperties: false,
  properties: {
    types: { type: 'array', items: { type: 'string', enum: ['Window', 'Door'] } },
    limit: { type: 'integer' },
  },
  required: ['types'],
};

check('unknown parameter', api.schemaKeyProblems(inputSchema, { types: ['Window'], nope: 1 }),
  ['unknown parameter(s): nope — allowed: types, limit']);
check('missing required', api.schemaKeyProblems(inputSchema, { limit: 5 }),
  ['missing required parameter(s): types']);
check('bad enum literal', api.schemaKeyProblems(inputSchema, { types: ['Tree'] }),
  ['invalid value(s) for "types": ["Tree"] — allowed: Window, Door']);
check('placeholder is not checked against the enum',
  api.schemaKeyProblems(inputSchema, { types: '{{openingType}}' }), []);

// --- report -----------------------------------------------------------------
let failed = 0;
for (const item of cases) {
  if (item.ok) continue;
  failed += 1;
  console.error('FAIL ' + item.name + '\n  expected: ' + JSON.stringify(item.expected) +
                '\n  actual:   ' + JSON.stringify(item.actual));
}
console.log((cases.length - failed) + '/' + cases.length + ' scenario variable checks passed');
process.exit(failed ? 1 : 0);
