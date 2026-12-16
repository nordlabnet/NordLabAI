'use strict';
// Tests of the NordLab MCP server without Archicad: a fake JSON API on a free
// port, a small fixture catalogue and a temporary %APPDATA%.
//
//     node mcp/test/test.js

const assert = require('assert');
const fs = require('fs');
const http = require('http');
const os = require('os');
const path = require('path');
const { spawn } = require('child_process');

const { makeServer } = require('../server/index');
const { Archicad } = require('../server/archicad');
const { validate } = require('../server/validate');
const journal = require('../server/journal');

let passed = 0;
let failed = 0;
async function test(name, fn) {
  try {
    await fn();
    passed++;
    console.log('ok   ' + name);
  } catch (e) {
    failed++;
    console.log('FAIL ' + name + '\n     ' + (e && e.stack || e).toString().split('\n').slice(0, 3).join('\n     '));
  }
}

// ------------------------------------------------------------------ fixtures

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'nordlab-mcp-'));
const catalogDir = path.join(tmp, 'catalog');
fs.mkdirSync(path.join(catalogDir, 'commands'), { recursive: true });

const commands = {
  GetAddOnVersion: { g: 'Application Commands', d: 'Retrieves the version.', input: null },
  GetProjectInfo: { g: 'Project Commands', d: 'Retrieves information about the project.', input: null },
  GetElementsByCriteria: {
    g: 'Element Commands', d: 'Returns elements (walls, windows, zones) by type and property criteria.',
    input: {
      type: 'object',
      properties: {
        types: { type: 'array', items: { type: 'string', enum: ['Wall', 'Window', 'Zone'] }, minItems: 1 },
        limit: { type: 'integer', minimum: 1 },
      },
      required: ['types'],
      additionalProperties: false,
    },
  },
  DeleteElements: {
    g: 'Element Commands', d: 'Deletes elements.',
    input: {
      type: 'object',
      properties: { elements: { type: 'array', items: { type: 'object' } } },
      required: ['elements'],
      additionalProperties: false,
    },
  },
  QuitArchicad: { g: 'Application Commands', d: 'Quits Archicad.', input: null },
  ModifyWalls: {
    g: 'Element Commands', d: 'Modifies walls.',
    input: {
      type: 'object',
      properties: { walls: { type: 'array', items: { type: 'object' } }, dryRun: { type: 'boolean' } },
      required: ['walls'],
      additionalProperties: false,
    },
  },
  TeamworkSend: { g: 'Teamwork Commands', d: 'Sends changes to the BIMcloud server.', input: null },
};

fs.writeFileSync(path.join(catalogDir, 'index.json'), JSON.stringify(
  Object.entries(commands).map(([n, c]) => ({ n, g: c.g, d: c.d, i: c.input ? 1 : 0 }))));
fs.writeFileSync(path.join(catalogDir, 'meta.json'), JSON.stringify({ catalogVersion: 'test', tapirTag: '2.0.0' }));
fs.writeFileSync(path.join(catalogDir, 'labels.json'), JSON.stringify({
  labels: { GetElementsByCriteria: { group: 'Element Commands', risk: 'read', ru: 'Найти элементы по условиям', en: 'Find elements by criteria' } },
}));
for (const [n, c] of Object.entries(commands)) {
  fs.writeFileSync(path.join(catalogDir, 'commands', n + '.json'),
    JSON.stringify({ name: n, group: c.g, description: c.d, inputSchema: c.input, outputSchema: null, docsUrl: 'x' }));
}
fs.writeFileSync(path.join(catalogDir, 'glossary.json'), JSON.stringify({ terms: [{ en: 'Zone', ru: ['зона', 'зоны'] }] }));
fs.writeFileSync(path.join(catalogDir, 'unsafe_commands.json'), JSON.stringify({ commands: [{ name: 'QuitArchicad', reason: 'not allowed' }] }));
fs.writeFileSync(path.join(catalogDir, 'recipes.json'), JSON.stringify({
  recipes: [{ id: 'select-by-property', title: { ru: 'Выделить по свойству', en: 'Select by property' }, when: { en: 'select windows wider than N' }, steps: [{ op: 'call', command: 'GetElementsByCriteria' }] }],
}));

const appData = path.join(tmp, 'appdata');
const wsPath = path.join(tmp, 'ws1');
fs.mkdirSync(path.join(appData, 'NordLabAI'), { recursive: true });
fs.mkdirSync(path.join(wsPath, '.nordlab'), { recursive: true });
fs.writeFileSync(path.join(wsPath, '.nordlab', 'instructions.md'), 'Стены — только в слое A-WALL.');
fs.writeFileSync(path.join(appData, 'NordLabAI', 'workspaces.jsonl'),
  JSON.stringify({ id: 'ws-old', name: 'Old', path: path.join(tmp, 'gone') }) + '\n' +
  JSON.stringify({ id: 'ws-1', name: 'Проект', path: wsPath }) + '\n');

// ------------------------------------------------------------- fake Archicad

const GUID = '1A2B3C4D-0000-1111-2222-333344445555';
const calls = [];
function fakeArchicad(project, location) {
  return new Promise((resolve) => {
    const srv = http.createServer((req, res) => {
      let body = '';
      req.on('data', (c) => { body += c; });
      req.on('end', () => {
        const msg = JSON.parse(body);
        calls.push(msg);
        let out;
        if (msg.command === 'API.IsAlive') out = { succeeded: true, result: { isAlive: true } };
        else if (msg.command === 'API.GetProductInfo') out = { succeeded: true, result: { version: 27, buildNumber: 6080, languageCode: 'RUS' } };
        else if (msg.command === 'API.ExecuteAddOnCommand') {
          const id = msg.parameters.addOnCommandId;
          if (id.commandNamespace !== 'NordLabCommand') {
            out = { succeeded: false, error: { code: 4011, message: 'unknown namespace' } };
          } else if (id.commandName === 'GetAddOnVersion') {
            out = { succeeded: true, result: { addOnCommandResponse: { version: '2.0.0' } } };
          } else if (id.commandName === 'GetProjectInfo') {
            out = { succeeded: true, result: { addOnCommandResponse: { projectName: project || 'House', projectLocation: location || '', isUntitled: project === '', isTeamwork: false } } };
          } else if (id.commandName === 'ModifyWalls') {
            const p = msg.parameters.addOnCommandParameters;
            out = { succeeded: true, result: { addOnCommandResponse: p.dryRun ? { dryRun: true, wouldChange: p.walls.length } : { executionResults: [{ success: true }] } } };
          } else if (id.commandName === 'TeamworkSend') {
            out = { succeeded: true, result: { addOnCommandResponse: {} } };
          } else if (id.commandName === 'GetElementsByCriteria') {
            out = { succeeded: true, result: { addOnCommandResponse: { count: 1, elements: [{ elementId: { guid: GUID } }] } } };
          } else {
            out = { succeeded: true, result: { addOnCommandResponse: { succeeded: false, error: { message: 'nope' } } } };
          }
        } else out = { succeeded: false, error: { code: 1, message: 'unknown command' } };
        res.setHeader('Content-Type', 'application/json');
        res.end(JSON.stringify(out));
      });
    });
    srv.listen(0, '127.0.0.1', () => resolve(srv));
  });
}

function text(r) { return r.content[0].text; }
function json(r) { return JSON.parse(text(r)); }

// ---------------------------------------------------------------------- run

(async () => {
  const srv = await fakeArchicad();
  const port = srv.address().port;
  const env = { APPDATA: appData, NORDLAB_PORT: String(port) };
  const s = makeServer({ env, catalogDir });

  await test('validate: required, enum, unknown field, integer', () => {
    const schema = commands.GetElementsByCriteria.input;
    assert.deepStrictEqual(validate(schema, { types: ['Wall'] }), []);
    assert.ok(validate(schema, {}).some((e) => /types: required/.test(e)));
    assert.ok(validate(schema, { types: ['Door'] }).some((e) => /one of/.test(e)));
    assert.ok(validate(schema, { types: ['Wall'], foo: 1 }).some((e) => /unknown field/.test(e)));
    assert.ok(validate(schema, { types: ['Wall'], limit: 1.5 }).some((e) => /integer/.test(e)));
    assert.ok(validate(null, { a: 1 }).length === 1);
    assert.deepStrictEqual(validate({ oneOf: [{ type: 'string' }, { type: 'integer' }] }, 3), []);
    assert.ok(validate({ oneOf: [{ type: 'string' }, { type: 'integer' }] }, true).length === 1);
  });

  await test('initialize negotiates the protocol version', async () => {
    const r = await s.handle({ id: 1, method: 'initialize', params: { protocolVersion: '2025-06-18' } });
    assert.strictEqual(r.protocolVersion, '2025-06-18');
    assert.ok(r.capabilities.tools);
    const r2 = await s.handle({ id: 2, method: 'initialize', params: { protocolVersion: '1999-01-01' } });
    assert.strictEqual(r2.protocolVersion, '2026-07-28');
  });

  await test('tools/list has every tool with a schema', async () => {
    const r = await s.handle({ id: 3, method: 'tools/list' });
    const names = r.tools.map((t) => t.name);
    for (const n of ['archicad_status', 'find_commands', 'get_command', 'run_command', 'find_recipes', 'read_journal', 'select_archicad']) {
      assert.ok(names.includes(n), n);
    }
    for (const t of r.tools) assert.strictEqual(t.inputSchema.type, 'object');
  });

  await test('the Archicad chosen in Settings is found by file, name or port', async () => {
    const a = await fakeArchicad('', '');
    const b = await fakeArchicad('Дом из бруса', 'C:\\P\\Дом из бруса.pln');
    const pa = a.address().port;
    const pb = b.address().port;
    const dir = path.join(tmp, 'appdata-target');
    fs.mkdirSync(path.join(dir, 'NordLabAI'), { recursive: true });
    const settingsFile = path.join(dir, 'NordLabAI', 'settings.json');
    const write = (t) => fs.writeFileSync(settingsFile, JSON.stringify({ lang: 'ru', mcpTarget: t }));
    const ac = new Archicad({ ports: [pa, pb] });
    const srv2 = makeServer({ env: { APPDATA: dir }, catalogDir, archicad: ac });
    try {
      write(null);
      let r = json(await srv2.callTool('archicad_status', {}));
      assert.strictEqual(r.selectedPort, pa);
      assert.ok(/automatic/.test(r.chosen));
      // Chosen with another port (Archicads restarted): found again by the file.
      write({ port: 1, project: 'Дом из бруса', location: 'C:\\P\\Дом из бруса.pln' });
      r = json(await srv2.callTool('archicad_status', {}));
      assert.strictEqual(r.selectedPort, pb);
      assert.ok(/chosen in NordLab Settings/.test(r.chosen));
      // A change in Settings is followed without a new session.
      write({ port: pa, project: '', location: '' });
      r = json(await srv2.callTool('archicad_status', {}));
      assert.strictEqual(r.selectedPort, pa);
      // A project that is not open: the user is told, the first one is used.
      write({ port: 2, project: 'Gone', location: 'C:\\gone.pln' });
      r = json(await srv2.callTool('archicad_status', {}));
      assert.strictEqual(r.selectedPort, pa);
      assert.ok(/not open now/.test(r.chosen));
      // select_archicad wins for the rest of the session.
      await srv2.callTool('select_archicad', { port: pb });
      write(null);
      r = json(await srv2.callTool('archicad_status', {}));
      assert.strictEqual(r.selectedPort, pb);
    } finally {
      a.close();
      b.close();
    }
  });

  await test('archicad_status finds the instance, project and workspace', async () => {
    const r = json(await s.callTool('archicad_status', {}));
    assert.strictEqual(r.selectedPort, port);
    assert.strictEqual(r.instances[0].nordlabCommands, true);
    assert.strictEqual(r.instances[0].project.name, 'House');
    assert.strictEqual(r.instances[0].archicad.version, 27);
    assert.strictEqual(r.workspace.id, 'ws-1');
    assert.ok(/A-WALL/.test(r.workspaceInstructions));
    assert.strictEqual(r.instances[0].warning, undefined);
  });

  await test('find_commands searches names and Russian labels', async () => {
    let r = json(await s.callTool('find_commands', { query: 'elements criteria' }));
    assert.strictEqual(r.results[0].name, 'GetElementsByCriteria');
    r = json(await s.callTool('find_commands', { query: 'найти элементы' }));
    assert.strictEqual(r.results[0].name, 'GetElementsByCriteria');
    assert.strictEqual(r.results[0].risk, 'read');
    // glossary: an inflected Russian word finds the English term
    r = json(await s.callTool('find_commands', { query: 'зонами' }));
    assert.ok(r.results.some((x) => x.name === 'GetElementsByCriteria'));
  });

  await test('get_command returns the schema, unknown names get suggestions', async () => {
    const r = json(await s.callTool('get_command', { name: 'DeleteElements' }));
    assert.strictEqual(r.risk, 'delete');
    assert.ok(r.inputSchema.required.includes('elements'));
    const bad = await s.callTool('get_command', { name: 'GetElementsByCriterio' });
    assert.ok(bad.isError && /Similar: GetElementsByCriteria/.test(text(bad)));
  });

  await test('find_recipes', async () => {
    const r = json(await s.callTool('find_recipes', { query: 'select windows', lang: 'en' }));
    assert.strictEqual(r.recipes[0].id, 'select-by-property');
    assert.strictEqual(r.recipes[0].title, 'Select by property');
  });

  await test('run_command: dry run does not call Archicad', async () => {
    const before = calls.length;
    const r = json(await s.callTool('run_command', { name: 'GetElementsByCriteria', parameters: { types: ['Window'] }, dry_run: true }));
    assert.strictEqual(r.valid, true);
    assert.strictEqual(calls.length, before);
  });

  await test('run_command: bad parameters are refused before Archicad', async () => {
    const before = calls.length;
    const r = await s.callTool('run_command', { name: 'GetElementsByCriteria', parameters: { types: 'Window' } });
    assert.ok(r.isError && /expected array/.test(text(r)));
    assert.strictEqual(calls.length, before);
  });

  await test('run_command: unknown, blocked and unconfirmed delete are refused', async () => {
    assert.ok((await s.callTool('run_command', { name: 'MakeCoffee' })).isError);
    const q = await s.callTool('run_command', { name: 'QuitArchicad' });
    assert.ok(q.isError && /Blocked/.test(text(q)));
    const d = await s.callTool('run_command', { name: 'DeleteElements', parameters: { elements: [] } });
    assert.ok(d.isError && /confirm:true/.test(text(d)));
  });

  await test('run_command runs in the NordLabCommand namespace and writes the journal', async () => {
    const r = json(await s.callTool('run_command', { name: 'GetElementsByCriteria', parameters: { types: ['Window'] } }));
    assert.strictEqual(r.count, 1);
    const last = calls[calls.length - 1];
    assert.strictEqual(last.parameters.addOnCommandId.commandNamespace, 'NordLabCommand');
    assert.strictEqual(last.parameters.addOnCommandId.commandName, 'GetElementsByCriteria');
    const lines = fs.readFileSync(path.join(wsPath, '.nordlab', 'journal.jsonl'), 'utf8').trim().split('\n');
    const e = JSON.parse(lines[lines.length - 1]);
    assert.strictEqual(e.source, 'claude');
    assert.strictEqual(e.status, 'ok');
    assert.deepStrictEqual(e.elements, [GUID]);
    assert.strictEqual(e.paramsHash, journal.paramsHash('GetElementsByCriteria', { types: ['Window'] }));
  });

  await test('run_command: a confirmed delete that fails in Archicad is an error in the journal', async () => {
    const r = await s.callTool('run_command', { name: 'DeleteElements', parameters: { elements: [] }, confirm: true });
    assert.ok(r.isError && /nope/.test(text(r)));
    const j = json(await s.callTool('read_journal', { status: 'error' }));
    assert.strictEqual(j.entries[j.entries.length - 1].command, 'DeleteElements');
  });

  await test('dry_run uses the command\'s own preview and leaves no journal entry', async () => {
    const jf = path.join(wsPath, '.nordlab', 'journal.jsonl');
    const before = fs.existsSync(jf) ? fs.readFileSync(jf, 'utf8') : '';
    const r = json(await s.callTool('run_command', { name: 'ModifyWalls', parameters: { walls: [{}, {}] }, dry_run: true }));
    assert.strictEqual(r.preview.wouldChange, 2);
    assert.strictEqual(calls[calls.length - 1].parameters.addOnCommandParameters.dryRun, true);
    assert.strictEqual(fs.existsSync(jf) ? fs.readFileSync(jf, 'utf8') : '', before);
  });

  await test('a repeated change needs confirm, then runs', async () => {
    const p = { walls: [{ x: 1 }] };
    assert.ok(!(await s.callTool('run_command', { name: 'ModifyWalls', parameters: p })).isError);
    const again = await s.callTool('run_command', { name: 'ModifyWalls', parameters: p });
    assert.ok(again.isError && /already succeeded/.test(text(again)));
    assert.ok(!(await s.callTool('run_command', { name: 'ModifyWalls', parameters: p, confirm: true })).isError);
    // other parameters are a different change
    assert.ok(!(await s.callTool('run_command', { name: 'ModifyWalls', parameters: { walls: [{ x: 2 }] } })).isError);
  });

  await test('Teamwork and other hard-to-undo commands need confirm', async () => {
    const r = await s.callTool('run_command', { name: 'TeamworkSend' });
    assert.ok(r.isError && /hard to undo/.test(text(r)));
    assert.ok(!(await s.callTool('run_command', { name: 'TeamworkSend', confirm: true })).isError);
    const g = json(await s.callTool('get_command', { name: 'TeamworkSend' }));
    assert.ok(/confirm/.test(g.note));
  });

  await test('paramsHash matches the palette implementation', () => {
    // Same function body as hash32/stableStringify in RFIX/app.html.
    const html = fs.readFileSync(path.join(__dirname, '..', '..', 'RFIX', 'app.html'), 'utf8');
    const start = html.indexOf('function stableStringify(');
    const end = html.indexOf('function journalStatus(');
    assert.ok(start > 0 && end > start, 'helpers not found in app.html');
    // eslint-disable-next-line no-new-func
    const palette = new Function(html.slice(start, end) + '; return paramsHash;')();
    const p = { b: [1, { z: 'ж', a: null }], a: 'x' };
    assert.strictEqual(journal.paramsHash('Cmd', p), palette('Cmd', p));
  });

  await test('no Archicad: a clear message', async () => {
    const dead = makeServer({ env: { APPDATA: appData, NORDLAB_PORT: '1' }, catalogDir });
    const r = await dead.callTool('run_command', { name: 'GetProjectInfo' });
    assert.ok(r.isError && /No running Archicad/.test(text(r)));
  });

  await test('stdio: initialize, tools/list, tools/call over a child process', async () => {
    const child = spawn(process.execPath, [path.join(__dirname, '..', 'server', 'index.js')], {
      env: Object.assign({}, process.env, env, { NORDLAB_CATALOG: catalogDir }),
      stdio: ['pipe', 'pipe', 'pipe'],
    });
    const answers = new Map();
    let buf = '';
    child.stdout.on('data', (c) => {
      buf += c;
      let nl;
      while ((nl = buf.indexOf('\n')) >= 0) {
        const m = JSON.parse(buf.slice(0, nl));
        buf = buf.slice(nl + 1);
        answers.set(m.id, m);
      }
    });
    const send = (m) => child.stdin.write(JSON.stringify(Object.assign({ jsonrpc: '2.0' }, m)) + '\n');
    send({ id: 1, method: 'initialize', params: { protocolVersion: '2025-11-25', capabilities: {}, clientInfo: { name: 't', version: '1' } } });
    send({ method: 'notifications/initialized' });
    send({ id: 2, method: 'tools/list' });
    send({ id: 3, method: 'tools/call', params: { name: 'get_command', arguments: { name: 'GetProjectInfo' } } });
    send({ id: 4, method: 'nope' });
    child.stdin.write('not json\n');
    const deadline = Date.now() + 5000;
    while (answers.size < 5 && Date.now() < deadline) await new Promise((r) => setTimeout(r, 20));
    child.stdin.end();
    await new Promise((r) => child.on('exit', r));
    assert.strictEqual(answers.get(1).result.serverInfo.name, 'nordlab');
    assert.ok(answers.get(2).result.tools.length >= 7);
    assert.ok(/GetProjectInfo/.test(answers.get(3).result.content[0].text));
    assert.strictEqual(answers.get(4).error.code, -32601);
    assert.strictEqual(answers.get(null).error.code, -32700);
  });

  srv.close();
  fs.rmSync(tmp, { recursive: true, force: true });
  console.log(`\n${passed} passed, ${failed} failed`);
  process.exit(failed ? 1 : 0);
})();
