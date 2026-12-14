'use strict';
// NordLab MCP - the command catalogue: search, schemas, risk, recipes, block list.
// Reads the same files the add-on ships in <apx>\catalog (see tools/fetch_catalog.py).

const fs = require('fs');
const path = require('path');

const LANGS = ['ru', 'en', 'es', 'de'];

function readJson(file, fallback) {
  try {
    const text = fs.readFileSync(file, 'utf8').replace(/^﻿/, '');
    return JSON.parse(text);
  } catch (e) {
    return fallback;
  }
}

// Same rules as tools/gen_command_labels.py and commandRisk() in RFIX/app.html.
function riskOf(name) {
  const n = String(name || '');
  if (/^(Delete|Remove|Purge|Clear)/.test(n)) return 'delete';
  if (/(FromUser|^Pick|^Show|^Print|^Publish|^Quit|^Open|^New|^Save|^Import|^Export)/.test(n)) return 'interactive';
  if (/^(Get|Find|Search|Resolve|Calculate|Evaluate|Is|Has|Count|Enumerate|Filter|List)/.test(n)) return 'read';
  return 'write';
}

function candidateDirs(env) {
  const dirs = [];
  if (env.NORDLAB_CATALOG) dirs.push(env.NORDLAB_CATALOG);
  dirs.push(path.join(__dirname, '..', 'catalog'));                 // inside the .mcpb
  const pf = env.ProgramW6432 || env.ProgramFiles;
  dirs.push(path.join(__dirname, '..', '..', 'apx', 'catalog'));    // installed: <dir>\mcp\server next to <dir>\apx
  if (pf) dirs.push(path.join(pf, 'NordLabAI', 'apx', 'catalog'));   // installed add-on
  dirs.push(path.join(__dirname, '..', '..', 'catalog'));           // repository checkout
  return dirs;
}

function findCatalogDir(env) {
  for (const dir of candidateDirs(env || process.env)) {
    if (fs.existsSync(path.join(dir, 'index.json'))) return dir;
  }
  return null;
}

// The curated lists live in tools/ in the repository and in catalog/ when shipped.
function findSidecar(dir, name) {
  const local = dir && path.join(dir, name);
  if (local && fs.existsSync(local)) return local;
  const repo = path.join(__dirname, '..', '..', 'tools', name);
  return fs.existsSync(repo) ? repo : null;
}

function tokens(text) {
  return String(text || '').toLowerCase().split(/[^\p{L}\p{N}]+/u).filter((t) => t.length > 1);
}

// "GetElementsByCriteria" -> "get elements by criteria"
function splitCamel(name) {
  return String(name || '').replace(/([a-z0-9])([A-Z])/g, '$1 $2').replace(/([A-Z]+)([A-Z][a-z])/g, '$1 $2');
}

class Catalog {
  constructor(dir) {
    this.dir = dir;
    this.index = [];
    this.labels = {};
    this.unsafe = new Map();
    this.recipes = [];
    this.meta = {};
    this.alias = new Map();
    if (!dir) return;

    this.index = readJson(path.join(dir, 'index.json'), []) || [];
    this.meta = readJson(path.join(dir, 'meta.json'), {}) || {};
    const labels = readJson(path.join(dir, 'labels.json'), {}) || {};
    this.labels = labels.labels || {};

    const unsafeFile = findSidecar(dir, 'unsafe_commands.json');
    const unsafe = (unsafeFile && readJson(unsafeFile, {})) || {};
    for (const c of unsafe.commands || []) {
      if (c && c.name) this.unsafe.set(c.name, c.reason || 'blocked in NordLabAI');
    }

    const recipesFile = findSidecar(dir, 'recipes.json');
    this.recipes = ((recipesFile && readJson(recipesFile, {})) || {}).recipes || [];

    this.byName = new Map(this.index.map((e) => [e.n, e]));

    // Surface form (ru/es/de, imperatives) -> English term, as in the palette search.
    this.alias = new Map();
    const gloss = readJson(path.join(dir, 'glossary.json'), {}) || {};
    for (const term of gloss.terms || []) {
      if (!term || !term.en) continue;
      const canon = String(term.en).toLowerCase();
      for (const lang of ['ru', 'es', 'de']) {
        for (const w of term[lang] || []) this.alias.set(String(w).toLowerCase(), canon);
      }
    }
    for (const [canon, forms] of Object.entries(gloss.imperatives || {})) {
      for (const w of forms || []) this.alias.set(String(w).toLowerCase(), String(canon).toLowerCase());
    }
  }

  // Query words plus their English terms; inflected words match by a 4-letter prefix.
  expand(query) {
    const out = [];
    for (const w of tokens(splitCamel(query))) {
      out.push(w);
      let canon = this.alias.get(w);
      if (!canon && w.length >= 4) {
        for (const [k, v] of this.alias) if (k.length >= 4 && k.slice(0, 4) === w.slice(0, 4)) { canon = v; break; }
      }
      if (canon) out.push(...tokens(canon));
    }
    return [...new Set(out)];
  }

  get loaded() { return this.index.length > 0; }

  has(name) { return !!(this.byName && this.byName.has(name)); }

  risk(name) {
    const l = this.labels[name];
    return (l && l.risk) || riskOf(name);
  }

  label(name, lang) {
    const l = this.labels[name];
    return (l && (l[lang] || l.en)) || name;
  }

  unsafeReason(name) { return this.unsafe.get(name) || null; }

  search(query, opts) {
    const o = opts || {};
    const limit = Math.max(1, Math.min(Number(o.limit) || 20, 100));
    const group = o.group ? String(o.group).toLowerCase() : '';
    const q = this.expand(query);
    const results = [];
    for (const e of this.index) {
      if (group && String(e.g || '').toLowerCase().indexOf(group) < 0) continue;
      const l = this.labels[e.n] || {};
      const fields = [
        [tokens(splitCamel(e.n)).concat([e.n.toLowerCase()]), 5],
        [tokens(LANGS.map((x) => l[x] || '').join(' ')), 4],
        [tokens(e.g), 2],
        [tokens(e.d), 1],
      ];
      let score = q.length ? 0 : 1;
      for (const t of q) {
        let best = 0;
        for (const [words, weight] of fields) {
          for (const w of words) {
            if (w === t) best = Math.max(best, weight * 2);
            else if (t.length >= 3 && (w.startsWith(t) || t.startsWith(w) && w.length >= 4)) best = Math.max(best, weight);
          }
        }
        score += best;
      }
      if (score > 0) results.push([score, e]);
    }
    results.sort((a, b) => b[0] - a[0] || a[1].n.localeCompare(b[1].n));
    return results.slice(0, limit).map(([, e]) => ({
      name: e.n,
      group: e.g,
      label: this.label(e.n, o.lang || 'ru'),
      risk: this.risk(e.n),
      blocked: this.unsafe.has(e.n) || undefined,
      hasInput: !!e.i,
      description: String(e.d || '').slice(0, 300),
    }));
  }

  command(name) {
    if (!/^[A-Za-z0-9_]+$/.test(String(name || '')) || !this.has(name)) return null;
    const file = readJson(path.join(this.dir, 'commands', name + '.json'), null);
    const e = this.byName.get(name);
    return Object.assign({
      name,
      group: e.g,
      description: e.d,
      inputSchema: null,
      outputSchema: null,
    }, file || {}, {
      risk: this.risk(name),
      labels: LANGS.reduce((acc, x) => { acc[x] = this.label(name, x); return acc; }, {}),
      blocked: this.unsafeReason(name) || undefined,
    });
  }

  findRecipes(query, lang) {
    const q = tokens(query);
    const scored = this.recipes.map((r) => {
      const text = tokens([
        r.id, JSON.stringify(r.title || {}), JSON.stringify(r.when || {}),
        (r.steps || []).map((s) => s.command || '').join(' '),
      ].join(' '));
      let score = q.length ? 0 : 1;
      for (const t of q) if (text.some((w) => w === t || (t.length >= 4 && w.startsWith(t)))) score += 1;
      return [score, r];
    }).filter(([s]) => s > 0);
    scored.sort((a, b) => b[0] - a[0]);
    const pick = (v) => (v && typeof v === 'object' && !Array.isArray(v)) ? (v[lang] || v.en || v.ru) : v;
    return scored.slice(0, 5).map(([, r]) => ({
      id: r.id, title: pick(r.title), when: pick(r.when), steps: r.steps, notes: pick(r.notes),
    }));
  }
}

module.exports = { Catalog, findCatalogDir, riskOf, splitCamel };
