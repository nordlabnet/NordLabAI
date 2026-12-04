'use strict';
// NordLab MCP - the run journal of a workspace (<workspace>\.nordlab\journal.jsonl).
// Lines use the palette's format (see journalCommand() in RFIX/app.html), so the
// palette and history_find see what Claude ran; they carry "source":"claude".

const fs = require('fs');
const path = require('path');

function dataDir(env) {
  const e = env || process.env;
  return e.NORDLAB_DATA_DIR || path.join(e.APPDATA || '.', 'NordLabAI');
}

// The registry is append-only: the last record of an id is the current one.
function workspaces(env) {
  let text = '';
  try { text = fs.readFileSync(path.join(dataDir(env), 'workspaces.jsonl'), 'utf8'); } catch (e) { return []; }
  const byId = new Map();
  for (const line of text.split(/\r?\n/)) {
    if (!line.trim()) continue;
    try {
      const r = JSON.parse(line);
      if (r && r.id) { byId.delete(r.id); byId.set(r.id, r); }
    } catch (e) { /* skip a broken line */ }
  }
  return [...byId.values()].map((r) => ({
    id: r.id, name: r.name || '', path: r.path || '', exists: !!r.path && fs.existsSync(r.path),
  }));
}

function pickWorkspace(env, wanted) {
  const all = workspaces(env);
  const id = wanted || (env || process.env).NORDLAB_WORKSPACE;
  if (id) return all.find((w) => w.id === id || w.name === id) || null;
  const live = all.filter((w) => w.exists);
  return live.length ? live[live.length - 1] : null;
}

// --- same helpers as the palette (tools/check_journal.js tests those) -------
function nowStamp(d) {
  d = d || new Date();
  const p = (n) => String(n).padStart(2, '0');
  return d.getFullYear() + '-' + p(d.getMonth() + 1) + '-' + p(d.getDate()) + 'T' +
         p(d.getHours()) + ':' + p(d.getMinutes()) + ':' + p(d.getSeconds());
}

function stableStringify(value) {
  if (value === null || typeof value !== 'object') return JSON.stringify(value);
  if (Array.isArray(value)) return '[' + value.map(stableStringify).join(',') + ']';
  return '{' + Object.keys(value).sort()
    .map((k) => JSON.stringify(k) + ':' + stableStringify(value[k])).join(',') + '}';
}

function hash32(text) {
  let h = 0x811c9dc5;
  for (let i = 0; i < text.length; i++) {
    h ^= text.charCodeAt(i);
    h = (h + ((h << 1) + (h << 4) + (h << 7) + (h << 8) + (h << 24))) >>> 0;
  }
  return ('0000000' + h.toString(16)).slice(-8);
}

function paramsHash(command, params) {
  return hash32(String(command || '') + '\u0000' + stableStringify(params || {}));
}

function guidsOf(text) {
  const seen = new Set();
  const re = /[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}/g;
  let m;
  while ((m = re.exec(String(text || ''))) && seen.size < 10) seen.add(m[0].toUpperCase());
  return [...seen];
}

function brief(params) {
  if (!params || typeof params !== 'object' || Array.isArray(params)) return '';
  return Object.entries(params)
    .filter(([, v]) => Array.isArray(v) && v.length)
    .map(([k, v]) => `${k}: ${v.length}`).join(' · ');
}

function entry(command, risk, params, outcome) {
  const e = {
    ts: nowStamp(),
    dialog: '',
    source: 'claude',
    command: String(command),
    risk,
    paramsHash: paramsHash(command, params),
    brief: brief(params),
    status: outcome.ok ? 'ok' : 'error',
  };
  if (!outcome.ok && outcome.error) e.error = String(outcome.error).slice(0, 240);
  const guids = outcome.ok ? guidsOf(JSON.stringify(outcome.result)) : [];
  if (guids.length) { e.count = guids.length; e.elements = guids; }
  return e;
}

function journalFile(ws) {
  return ws && ws.path ? path.join(ws.path, '.nordlab', 'journal.jsonl') : null;
}

function append(ws, e) {
  const file = journalFile(ws);
  if (!file) return false;
  try {
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.appendFileSync(file, JSON.stringify(e) + '\n', 'utf8');
    return true;
  } catch (err) {
    return false;
  }
}

function read(ws, opts) {
  const o = opts || {};
  const file = journalFile(ws);
  if (!file) return [];
  let text = '';
  try { text = fs.readFileSync(file, 'utf8'); } catch (e) { return []; }
  const out = [];
  for (const line of text.split(/\r?\n/)) {
    if (!line.trim()) continue;
    try {
      const r = JSON.parse(line);
      if (o.command && r.command !== o.command) continue;
      if (o.status && r.status !== o.status) continue;
      out.push(r);
    } catch (e) { /* skip */ }
  }
  const limit = Math.max(1, Math.min(Number(o.limit) || 20, 200));
  return out.slice(-limit);
}

// Minutes since this exact command and parameters last succeeded, within the window; else null.
function lastSuccessMinutes(ws, command, params, windowMin) {
  const hash = paramsHash(command, params);
  const entries = read(ws, { command, status: 'ok', limit: 200 });
  for (let i = entries.length - 1; i >= 0; i--) {
    const e = entries[i];
    if (e.paramsHash !== hash) continue;
    const t = new Date(e.ts).getTime();          // local time stamp, as the palette writes it
    if (!isFinite(t)) continue;
    const minutes = (Date.now() - t) / 60000;
    if (minutes <= windowMin) return Math.max(0, Math.round(minutes));
  }
  return null;
}

// The user's conventions for this workspace (<workspace>\.nordlab\instructions.md).
function instructions(ws) {
  if (!ws || !ws.path) return '';
  try {
    return fs.readFileSync(path.join(ws.path, '.nordlab', 'instructions.md'), 'utf8').trim().slice(0, 4000);
  } catch (e) {
    return '';
  }
}

module.exports = { lastSuccessMinutes, instructions,  dataDir, workspaces, pickWorkspace, entry, append, read, paramsHash, nowStamp };
