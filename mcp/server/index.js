#!/usr/bin/env node
'use strict';
// NordLab MCP server: lets Claude (Desktop or Code, on the user's own
// subscription) work with the open Archicad project through the commands the
// NordLabAI add-on registers. No dependencies: MCP is JSON-RPC 2.0 over stdio,
// one message per line. Logs go to stderr; stdout carries protocol only.

const { Catalog, findCatalogDir } = require('./catalog');
const { Archicad } = require('./archicad');
const { validate } = require('./validate');
const journal = require('./journal');

const SERVER_INFO = { name: 'nordlab', title: 'NordLab for Archicad', version: '0.1.0' };
const PROTOCOL_VERSIONS = ['2026-07-28', '2025-11-25', '2025-06-18', '2025-03-26', '2024-11-05'];
const MAX_RESULT_CHARS = 200000;

const INSTRUCTIONS = [
  'NordLab connects you to the Archicad project that is open on this computer.',
  'Start with archicad_status. To do something: find_recipes (verified chains) or find_commands,',
  'then get_command for the exact input schema, then run_command. Never invent command names or',
  'fields: use only what get_command returns. Lengths are in metres (1.5 = 1500 mm).',
  'Use dry_run first for anything that changes the model, and tell the user what will change.',
  'Commands with risk "delete" need confirm:true, and only after the user agreed in this chat.',
  'Answer the user in their language.',
].join(' ');

// ---------------------------------------------------------------- tool table

const TOOLS = [
  {
    name: 'archicad_status',
    title: 'Archicad status',
    description: 'Find running Archicad instances (ports 19723-19744): version, open project, whether the NordLab commands are available, which instance and workspace journal are in use.',
    inputSchema: { type: 'object', properties: {}, additionalProperties: false },
    annotations: { readOnlyHint: true, openWorldHint: false },
  },
  {
    name: 'select_archicad',
    title: 'Select Archicad instance',
    description: 'Choose which running Archicad to work with (when several are open) and/or which NordLab workspace journal to write to.',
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
    description: 'Run one catalogue command in the open Archicad project. Parameters are checked against the input schema first. dry_run:true only checks and shows what would be sent. Commands with risk "delete" need confirm:true after the user agreed. Blocked commands are refused. Every run is written to the workspace journal.',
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

  const workspace = () => journal.pickWorkspace(env, workspaceId);

  function requireCatalog() {
    if (!catalog.loaded) {
      throw new ToolError('The NordLab command catalogue was not found. Reinstall NordLabAI or set NORDLAB_CATALOG to the folder with index.json.');
    }
  }

  async function ensurePort() {
    if (archicad.port) return archicad.port;
    await archicad.discover();
    if (!archicad.port) throw noArchicad(null);
    return archicad.port;
  }

  const handlers = {
    async archicad_status() {
      const instances = await archicad.discover();
      const ws = workspace();
      return {
        selectedPort: archicad.port,
        instances,
        hint: instances.length === 0
          ? 'Archicad is not running, or its JSON interface is off.'
          : (instances.some((i) => i.nordlabCommands) ? undefined : 'Archicad runs, but the NordLabAI add-on (NordLabCommand) is not loaded in it.'),
        catalog: catalog.loaded ? { dir: catalog.dir, commands: catalog.index.length, version: catalog.meta.catalogVersion } : null,
        workspace: ws ? { id: ws.id, name: ws.name, path: ws.path } : null,
        workspaces: journal.workspaces(env).map((w) => ({ id: w.id, name: w.name })),
      };
    },

    async select_archicad(args) {
      const out = {};
      if (args.port !== undefined) {
        const info = await archicad.probe(args.port);
        if (!info.alive) throw new ToolError(`No Archicad answers on port ${args.port}.`);
        archicad.port = args.port;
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

      if (args.dry_run) {
        return { dryRun: true, valid: true, command: name, risk: c.risk, parameters: params };
      }
      if (c.risk === 'delete' && args.confirm !== true) {
        throw new ToolError(`"${name}" deletes data. Ask the user first; run again with confirm:true only after they agree.`);
      }

      await ensurePort();
      const ws = workspace();
      let result;
      try {
        try {
          result = await archicad.command(name, params);
        } catch (e) {
          if (!isConnectionError(e)) throw e;
          // Archicad was closed or restarted on another port: look again once.
          if (env.NORDLAB_PORT) throw noArchicad(archicad.port);
          archicad.port = null;
          await ensurePort();
          result = await archicad.command(name, params);
        }
      } catch (e) {
        if (e instanceof ToolError) throw e;
        if (isConnectionError(e)) throw noArchicad(archicad.port);
        journal.append(ws, journal.entry(name, c.risk, params, { ok: false, error: e.message }));
        throw new ToolError(`Archicad: ${e.message}`);
      }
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
    let text = typeof value === 'string' ? value : JSON.stringify(value, null, 1);
    if (text.length > MAX_RESULT_CHARS) {
      text = text.slice(0, MAX_RESULT_CHARS) + `\n... cut: the answer has ${text.length} characters. Narrow the request (filters, fewer elements).`;
    }
    return text;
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
