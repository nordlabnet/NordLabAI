#!/usr/bin/env node
'use strict';
// NordLab MCP server: lets Claude (Desktop or Code, on the user's own
// subscription) work with the open Archicad project through the commands the
// NordLabAI add-on registers. No dependencies: MCP is JSON-RPC 2.0 over stdio,
// one message per line. Logs go to stderr; stdout carries protocol only.

const fs = require('fs');
const path = require('path');
const { Catalog, findCatalogDir } = require('./catalog');
const { Archicad } = require('./archicad');
const { validate } = require('./validate');
const journal = require('./journal');
const { compactToolResult } = require('./compact');

// Oldest Node.js major line that still receives security fixes (update when a line ends).
const MIN_NODE_MAJOR = 22;

const SERVER_INFO = { name: 'nordlab', title: 'NordLab for Archicad', version: '0.1.0' };
const PROTOCOL_VERSIONS = ['2026-07-28', '2025-11-25', '2025-06-18', '2025-03-26', '2024-11-05'];
const MAX_RESULT_CHARS = 120000;
const REPEAT_WINDOW_MIN = 30;

// The same rules the palette's system prompt gives its model (RFIX/app.html,
// systemPrompt), learned on live projects.
const INSTRUCTIONS = [
  'NordLab connects you to the Archicad project that is open on this computer.',
  'Start with archicad_status; follow the workspace instructions it returns (the user\'s conventions).',
  'To do something: find_recipes first (verified chains) and follow a matching recipe instead of',
  'inventing a chain; otherwise find_commands, then get_command for the exact input AND output schema,',
  'then run_command. Never invent command names, field names or GUIDs: read the model first',
  '(GetSelectedElements, GetElementsByCriteria, GetDetailsOfElements) and copy names from the schemas.',
  'Units are internal: lengths in metres with a dot ("1.5" is 1500 mm), areas m2, angles radians.',
  'propertyCriteria[].value of GetElementsByCriteria is always a STRING.',
  'Match the ask: a table or list is GetElementsByCriteria (+ GetPropertyValuesOfElements), no change to',
  'the plan; to select on the plan use DeselectAll then ChangeSelectionOfElements. Never add',
  'RedrawCurrentDatabase, HighlightElements, FitInWindow or ZoomToElements unless the user asked.',
  'Before anything that changes the model run it with dry_run:true (the command\'s own preview when it',
  'has one) and tell the user what will change. confirm:true is required, and only after the user agreed',
  'in this chat, for deleting commands, Teamwork/file/library operations and for repeating a change that',
  'already succeeded in the last 30 minutes (read_journal shows what ran). Commands with risk',
  '"interactive" wait for the user to click in Archicad: tell them before you run one.',
  'Answer the user in their language; keep command and field names unchanged.',
].join(' ');

// Changes that are hard to undo or reach outside the open project: they need
// the user's explicit yes even though their names do not start with Delete.
const HIGH_IMPACT = /^(Teamwork|Upload|Open|New|Close|Save|Merge|Unmerge|Reset|Reindex|Consolidate|DeleteAndReplace|IFCFileOperation|ExportIssuesToBCF|ReleaseProjectData|ReleaseLockableObjectSet|ReleaseElements|BreakHotlink|Purge)/;

// ---------------------------------------------------------------- tool table

const TOOLS = [
  {
    name: 'archicad_status',
    title: 'Archicad status',
    description: 'Find running Archicad instances (ports 19723-19744): version, open project, whether the NordLab commands are available, which instance is used (the user chooses it in NordLab Settings, otherwise the first with NordLab commands) and which workspace journal.',
    inputSchema: { type: 'object', properties: {}, additionalProperties: false },
    annotations: { readOnlyHint: true, openWorldHint: false },
  },
  {
    name: 'select_archicad',
    title: 'Select Archicad instance',
    description: 'Choose which running Archicad to work with for the rest of this session (when several are open; normally the user picks it in NordLab Settings) and/or which NordLab workspace journal to write to.',
    inputSchema: {
      type: 'object',
      properties: {
        port: { type: 'integer', minimum: 1, maximum: 65535, description: 'port from archicad_status' },
        workspace: { type: 'string', description: 'workspace id or name from archicad_status' },
      },
      additionalProperties: false,
    },
    annotations: { readOnlyHint: true, openWorldHint: false },
  },
  {
    name: 'find_commands',
    title: 'Find Archicad commands',
    description: 'Search the NordLab command catalogue (about 800 Archicad commands) by words (English works best; Russian, German and Spanish work through the glossary and labels). Returns names, groups, risk (read/write/delete/interactive) and short descriptions.',
    inputSchema: {
      type: 'object',
      properties: {
        query: { type: 'string', description: 'what you need, e.g. "select elements by property" or "площадь зон"' },
        group: { type: 'string', description: 'optional command group filter, e.g. "Element Commands"' },
        limit: { type: 'integer', minimum: 1, maximum: 100 },
      },
      required: ['query'],
      additionalProperties: false,
    },
    annotations: { readOnlyHint: true, openWorldHint: false },
  },
  {
    name: 'get_command',
    title: 'Command schema',
    description: 'Full description of one command: input schema (the exact parameters), output schema, an example and its risk level. Call it before run_command.',
    inputSchema: {
      type: 'object',
      properties: { name: { type: 'string' } },
      required: ['name'],
      additionalProperties: false,
    },
    annotations: { readOnlyHint: true, openWorldHint: false },
  },
  {
    name: 'find_recipes',
    title: 'Find verified recipes',
    description: 'Verified chains of commands for common tasks (select by property, tables of elements, etc.) with exact field names. Prefer a recipe over building a chain yourself.',
    inputSchema: {
      type: 'object',
      properties: { query: { type: 'string' }, lang: { type: 'string', enum: ['ru', 'en'] } },
      additionalProperties: false,
    },
    annotations: { readOnlyHint: true, openWorldHint: false },
  },
  {
    name: 'run_command',
    title: 'Run an Archicad command',
    description: 'Run one catalogue command in the open Archicad project. Parameters are checked against the input schema first. dry_run:true previews: commands with their own dryRun report what would change without changing anything, others get the schema check only. confirm:true (only after the user agreed) is needed for deleting commands, Teamwork/file/library operations and for repeating a change that succeeded in the last 30 minutes. Blocked commands are refused. Every real run is written to the workspace journal.',
    inputSchema: {
      type: 'object',
      properties: {
        name: { type: 'string', description: 'command name from find_commands / get_command' },
        parameters: { type: 'object', description: 'command parameters exactly as in the input schema' },
        dry_run: { type: 'boolean', description: 'only validate, do not run' },
        confirm: { type: 'boolean', description: 'required for risk "delete": the user agreed' },
      },
      required: ['name'],
      additionalProperties: false,
    },
    annotations: { readOnlyHint: false, destructiveHint: true, idempotentHint: false, openWorldHint: false },
  },
  {
    name: 'read_journal',
    title: 'Read the run journal',
    description: 'Recent entries of the NordLab run journal of the workspace: what was run (from the palette or from Claude), with which result and which elements.',
    inputSchema: {
      type: 'object',
      properties: {
        limit: { type: 'integer', minimum: 1, maximum: 200 },
        command: { type: 'string' },
        status: { type: 'string', enum: ['ok', 'error'] },
      },
      additionalProperties: false,
    },
    annotations: { readOnlyHint: true, openWorldHint: false },
  },
];

// ------------------------------------------------------------------- handlers

class ToolError extends Error {}

function isConnectionError(e) {
  return !!e && ['ECONNREFUSED', 'ECONNRESET', 'EHOSTUNREACH', 'ETIMEDOUT'].includes(e.code);
}

function hasDryRun(schema) {
  return !!(schema && schema.properties && schema.properties.dryRun);
}

function noArchicad(port) {
  return new ToolError(`No running Archicad was found${port ? ' on port ' + port : ' on ports 19723-19744'}. Open Archicad with the NordLabAI add-on and try again.`);
}

function makeServer(options) {
  const o = options || {};
  const env = o.env || process.env;
  const catalogDir = o.catalogDir !== undefined ? o.catalogDir : findCatalogDir(env);
  const catalog = new Catalog(catalogDir);
  // NORDLAB_PORT pins one Archicad instance; without it all ports are scanned.
  const archicad = o.archicad || new Archicad({
    port: env.NORDLAB_PORT,
    firstPort: env.NORDLAB_PORT,
    lastPort: env.NORDLAB_PORT,
    timeoutMs: env.NORDLAB_TIMEOUT_MS,
  });
  let workspaceId = null;
  // NORDLAB_PORT or select_archicad fix the instance for this session; otherwise the
  // Archicad chosen in NordLab Settings (settings.json, mcpTarget) is used and followed
  // when the user changes it there.
  let explicitPort = !!env.NORDLAB_PORT;
  let targetKey;

  const workspace = () => journal.pickWorkspace(env, workspaceId);

  function settingsTarget() {
    try {
      const s = JSON.parse(fs.readFileSync(path.join(journal.dataDir(env), 'settings.json'), 'utf8'));
      const t = s && s.mcpTarget;
      if (t && (t.port || t.project || t.location)) {
        return { port: Number(t.port) || null, project: String(t.project || ''), location: String(t.location || '') };
      }
    } catch (e) { /* no settings yet */ }
    return null;
  }

  // The same project file first, then the same project name, then the same port:
  // ports move when Archicads are restarted in another order.
  function pickTarget(found, t) {
    if (!t) return null;
    const ours = found.filter((i) => i.nordlabCommands);
    const proj = (i) => i.project || {};
    return (t.location && ours.find((i) => proj(i).location === t.location)) ||
      (t.project && ours.find((i) => !proj(i).untitled && proj(i).name === t.project)) ||
      (t.port && ours.find((i) => i.port === t.port)) || null;
  }

  // Re-pick when the choice in Settings changed since the last look.
  async function discover() {
    const t = explicitPort ? null : settingsTarget();
    const key = JSON.stringify(t);
    const changed = !explicitPort && key !== targetKey;
    targetKey = key;
    const found = await archicad.discover((list) => pickTarget(list, t), changed);
    return { found, target: t, targetFound: !!pickTarget(found, t) };
  }

  function requireCatalog() {
    if (!catalog.loaded) {
      throw new ToolError('The NordLab command catalogue was not found. Reinstall NordLabAI or set NORDLAB_CATALOG to the folder with index.json.');
    }
  }

  async function ensurePort() {
    if (archicad.port && (explicitPort || JSON.stringify(settingsTarget()) === targetKey)) return archicad.port;
    await discover();
    if (!archicad.port) throw noArchicad(null);
    return archicad.port;
  }

  // Node is the user's own (or Claude Desktop's) and is never updated by NordLab: say so
  // when it is too old to still get security fixes.
  function nodeStatus() {
    const major = Number(String(process.versions.node).split('.')[0]);
    const out = { version: process.versions.node };
    if (major < MIN_NODE_MAJOR) {
      out.warning = `Node.js ${process.versions.node} is old and no longer gets security fixes: ` +
        'ask the user to install the current LTS from nodejs.org (or: winget upgrade OpenJS.NodeJS.LTS).';
    }
    return out;
  }

  const handlers = {
    async archicad_status() {
      const { found: instances, target, targetFound } = await discover();
      const ws = workspace();
      // The catalogue must describe the engine that actually runs: a different
      // engine version may lack commands or fields the schemas promise.
      const tag = catalog.meta.tapirTag;
      for (const i of instances) {
        if (tag && i.engineVersion && i.engineVersion !== tag) {
          i.warning = `the command engine reports ${i.engineVersion}, the catalogue describes ${tag}: schemas may not match`;
        }
      }
      let chosen;
      if (explicitPort) chosen = 'fixed for this session (NORDLAB_PORT or select_archicad)';
      else if (!target) chosen = 'automatic: the first Archicad with NordLab commands';
      else {
        const what = target.project || ('port ' + target.port);
        chosen = targetFound
          ? `"${what}", chosen in NordLab Settings`
          : `"${what}" is chosen in NordLab Settings but is not open now: tell the user, the first Archicad with NordLab commands is used meanwhile`;
      }
      return {
        selectedPort: archicad.port,
        chosen,
        instances,
        hint: instances.length === 0
          ? 'Archicad is not running, or its JSON interface is off.'
          : (instances.some((i) => i.nordlabCommands) ? undefined : 'Archicad runs, but the NordLabAI add-on (NordLabCommand) is not loaded in it.'),
        catalog: catalog.loaded ? { dir: catalog.dir, commands: catalog.index.length, engineTag: tag } : null,
        workspace: ws ? { id: ws.id, name: ws.name, path: ws.path } : null,
        workspaceInstructions: journal.instructions(ws) || undefined,
        workspaces: journal.workspaces(env).map((w) => ({ id: w.id, name: w.name })),
        node: nodeStatus(),
      };
    },

    async select_archicad(args) {
      const out = {};
      if (args.port !== undefined) {
        const info = await archicad.probe(args.port);
        if (!info.alive) throw new ToolError(`No Archicad answers on port ${args.port}.`);
        archicad.port = args.port;
        explicitPort = true;
        out.instance = info;
      }
      if (args.workspace !== undefined) {
        const ws = journal.pickWorkspace(env, args.workspace);
        if (!ws) throw new ToolError(`Unknown workspace "${args.workspace}".`);
        workspaceId = ws.id;
        out.workspace = { id: ws.id, name: ws.name, path: ws.path };
      }
      return out;
    },

    async find_commands(args) {
      requireCatalog();
      return { results: catalog.search(args.query, { group: args.group, limit: args.limit }) };
    },

    async get_command(args) {
      requireCatalog();
      const c = catalog.command(args.name);
      if (!c) {
        const near = catalog.search(args.name, { limit: 5 }).map((r) => r.name);
        throw new ToolError(`Unknown command "${args.name}". Similar: ${near.join(', ') || 'none'}.`);
      }
      delete c.docsUrl;
      if (hasDryRun(c.inputSchema)) c.preview = 'run_command with dry_run:true shows what would change';
      if (c.risk === 'interactive') c.note = 'waits for the user in Archicad (a click, a dialog): tell the user before running it';
      if (HIGH_IMPACT.test(c.name)) c.note = 'hard to undo or reaches outside the project: needs confirm:true after the user agreed';
      return c;
    },

    async find_recipes(args) {
      requireCatalog();
      return { recipes: catalog.findRecipes(args.query || '', args.lang || 'ru') };
    },

    async run_command(args) {
      requireCatalog();
      const name = String(args.name || '');
      const params = args.parameters === undefined ? {} : args.parameters;
      const c = catalog.command(name);
      if (!c) throw new ToolError(`Unknown command "${name}". Use find_commands; do not invent names.`);

      const blocked = catalog.unsafeReason(name);
      if (blocked) throw new ToolError(`Blocked in NordLabAI: ${blocked}`);

      const errors = validate(c.inputSchema, params);
      if (errors.length) {
        throw new ToolError('Parameters do not match the input schema:\n- ' + errors.join('\n- ') +
          '\nCall get_command and fix the parameters.');
      }

      // dry_run: the command's own preview when its schema has dryRun (nothing
      // changes, no undo step), otherwise the schema check alone.
      const ownDryRun = hasDryRun(c.inputSchema);
      if (args.dry_run && !ownDryRun) {
        return { dryRun: true, valid: true, preview: 'schema check only: this command has no preview of its own',
          command: name, risk: c.risk, parameters: params };
      }

      const ws = workspace();
      if (!args.dry_run && args.confirm !== true) {
        if (c.risk === 'delete') {
          throw new ToolError(`"${name}" deletes data. Ask the user first; run again with confirm:true only after they agree.`);
        }
        if (HIGH_IMPACT.test(name)) {
          throw new ToolError(`"${name}" is hard to undo or reaches outside the open project. Explain it to the user; run again with confirm:true only after they agree.`);
        }
        if (c.risk === 'write') {
          const minutes = journal.lastSuccessMinutes(ws, name, params, REPEAT_WINDOW_MIN);
          if (minutes !== null) {
            throw new ToolError(`"${name}" with these exact parameters already succeeded ${minutes} min ago. Running it again would repeat the change. Ask the user; use confirm:true only if they want it twice.`);
          }
        }
      }

      const sent = args.dry_run ? Object.assign({}, params, { dryRun: true }) : params;
      await ensurePort();
      let result;
      try {
        try {
          result = await archicad.command(name, sent);
        } catch (e) {
          if (!isConnectionError(e)) throw e;
          // Archicad was closed or restarted on another port: look again once.
          if (env.NORDLAB_PORT) throw noArchicad(archicad.port);
          archicad.port = null;
          await ensurePort();
          result = await archicad.command(name, sent);
        }
      } catch (e) {
        if (e instanceof ToolError) throw e;
        if (isConnectionError(e)) throw noArchicad(archicad.port);
        if (args.dry_run) throw new ToolError(`Archicad (preview): ${e.message}`);
        journal.append(ws, journal.entry(name, c.risk, params, { ok: false, error: e.message }));
        throw new ToolError(`Archicad: ${e.message}`);
      }
      // A preview changes nothing, so it does not go to the journal.
      if (args.dry_run) return { dryRun: true, valid: true, preview: result };
      journal.append(ws, journal.entry(name, c.risk, params, { ok: true, result }));
      return result === undefined ? { ok: true } : result;
    },

    async read_journal(args) {
      const ws = workspace();
      if (!ws) return { workspace: null, entries: [], hint: 'No NordLab workspace yet: open the NordLabAI palette once to create one.' };
      return { workspace: { id: ws.id, name: ws.name }, entries: journal.read(ws, args) };
    },
  };

  function toText(value) {
    const text = typeof value === 'string' ? value : JSON.stringify(value, null, 1);
    if (text.length <= MAX_RESULT_CHARS) return text;
    // Too long: valid JSON with the first items of each long list, as the palette does.
    return compactToolResult(typeof value === 'string' ? value : JSON.stringify(value), MAX_RESULT_CHARS);
  }

  async function callTool(name, args) {
    const tool = TOOLS.find((t) => t.name === name);
    if (!tool) return { isError: true, content: [{ type: 'text', text: `Unknown tool ${name}` }] };
    const input = args && typeof args === 'object' ? args : {};
    const bad = validate(tool.inputSchema, input);
    if (bad.length) return { isError: true, content: [{ type: 'text', text: 'Bad arguments: ' + bad.join('; ') }] };
    try {
      const value = await handlers[name](input);
      return { content: [{ type: 'text', text: toText(value) }] };
    } catch (e) {
      const text = e instanceof ToolError ? e.message : `${name} failed: ${e.message}`;
      return { isError: true, content: [{ type: 'text', text }] };
    }
  }

  async function handle(msg) {
    const { id, method, params } = msg;
    switch (method) {
      case 'initialize': {
        const asked = params && params.protocolVersion;
        return {
          protocolVersion: PROTOCOL_VERSIONS.includes(asked) ? asked : PROTOCOL_VERSIONS[0],
          capabilities: { tools: { listChanged: false } },
          serverInfo: SERVER_INFO,
          instructions: INSTRUCTIONS,
        };
      }
      case 'ping':
        return {};
      case 'tools/list':
        return { tools: TOOLS };
      case 'tools/call':
        return callTool(params && params.name, params && params.arguments);
      default: {
        if (id === undefined) return undefined; // notification we do not need
        const err = new Error(`Method not found: ${method}`);
        err.code = -32601;
        throw err;
      }
    }
  }

  return { handle, callTool, catalog, archicad, TOOLS };
}

// ---------------------------------------------------------------- stdio loop

function serveStdio(server, input, output) {
  const send = (obj) => output.write(JSON.stringify(obj) + '\n');
  let buffer = '';
  let pending = 0;
  let ended = false;
  const maybeExit = () => { if (ended && pending === 0 && input === process.stdin) process.exit(0); };

  async function dispatch(line) {
    let msg;
    try {
      msg = JSON.parse(line);
    } catch (e) {
      send({ jsonrpc: '2.0', id: null, error: { code: -32700, message: 'Parse error' } });
      return;
    }
    if (Array.isArray(msg) || !msg || typeof msg !== 'object') {
      send({ jsonrpc: '2.0', id: null, error: { code: -32600, message: 'Invalid request' } });
      return;
    }
    if (msg.method === undefined) return; // a response to us; we send no requests
    const isRequest = msg.id !== undefined && msg.id !== null;
    pending++;
    try {
      const result = await server.handle(msg);
      if (isRequest) send({ jsonrpc: '2.0', id: msg.id, result: result === undefined ? {} : result });
    } catch (e) {
      if (isRequest) send({ jsonrpc: '2.0', id: msg.id, error: { code: e.code || -32603, message: e.message } });
    } finally {
      pending--;
      maybeExit();
    }
  }

  input.setEncoding('utf8');
  input.on('data', (chunk) => {
    buffer += chunk;
    let nl;
    while ((nl = buffer.indexOf('\n')) >= 0) {
      const line = buffer.slice(0, nl).replace(/\r$/, '');
      buffer = buffer.slice(nl + 1);
      if (line.trim()) dispatch(line);
    }
  });
  input.on('end', () => { ended = true; maybeExit(); });
}

if (require.main === module) {
  const server = makeServer();
  process.stderr.write(`nordlab-mcp ${SERVER_INFO.version}: catalogue ${server.catalog.loaded ? server.catalog.dir + ' (' + server.catalog.index.length + ' commands)' : 'NOT FOUND'}\n`);
  serveStdio(server, process.stdin, process.stdout);
}

module.exports = { makeServer, serveStdio, TOOLS, PROTOCOL_VERSIONS };
