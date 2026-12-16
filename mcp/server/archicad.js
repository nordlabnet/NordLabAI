'use strict';
// NordLab MCP - client of Archicad's JSON API (http://127.0.0.1:19723..19744).
// Commands of the add-on are called through API.ExecuteAddOnCommand under the
// NordLabCommand namespace, exactly like tapirRun() in RFIX/app.html.

const http = require('http');

const FIRST_PORT = 19723;
const LAST_PORT = 19744;
const NAMESPACE = 'NordLabCommand';

function post(port, body, timeoutMs, host) {
  return new Promise((resolve, reject) => {
    const data = Buffer.from(JSON.stringify(body), 'utf8');
    const req = http.request({
      host: host || '127.0.0.1',
      port,
      path: '/',
      method: 'POST',
      headers: { 'Content-Type': 'application/json', 'Content-Length': data.length },
    }, (res) => {
      const chunks = [];
      res.on('data', (c) => chunks.push(c));
      res.on('end', () => {
        const text = Buffer.concat(chunks).toString('utf8');
        try {
          resolve(JSON.parse(text));
        } catch (e) {
          reject(new Error(`HTTP ${res.statusCode}: not JSON: ${text.slice(0, 200)}`));
        }
      });
    });
    req.setTimeout(timeoutMs, () => req.destroy(new Error(`no answer from Archicad in ${Math.round(timeoutMs / 1000)} s`)));
    req.on('error', reject);
    req.end(data);
  });
}

// Archicad answers {succeeded, result} or {succeeded:false, error:{code,message}}.
function unwrap(payload) {
  if (!payload || typeof payload !== 'object') throw new Error('empty answer from Archicad');
  if (payload.succeeded === false || payload.error) {
    const err = payload.error || {};
    const e = new Error(err.message || 'Archicad refused the command');
    e.code = err.code;
    throw e;
  }
  return payload.result !== undefined ? payload.result : payload;
}

class Archicad {
  constructor(opts) {
    const o = opts || {};
    this.host = o.host || '127.0.0.1';
    this.port = Number(o.port) || null;
    this.firstPort = Number(o.firstPort) || FIRST_PORT;
    this.lastPort = Number(o.lastPort) || LAST_PORT;
    this.timeoutMs = Number(o.timeoutMs) || 180000;
    this.ports = Array.isArray(o.ports) ? o.ports.map(Number) : null;	// tests: exact ports to scan
  }

  async api(command, parameters, port, timeoutMs) {
    const body = { command };
    if (parameters !== undefined) body.parameters = parameters;
    return unwrap(await post(port || this.port || this.firstPort, body, timeoutMs || this.timeoutMs, this.host));
  }

  // One instance: is it alive, which Archicad, which project, are our commands there.
  async probe(port) {
    const info = { port, alive: false };
    try {
      const alive = await this.api('API.IsAlive', undefined, port, 1500);
      info.alive = !!(alive && (alive.isAlive === undefined || alive.isAlive));
    } catch (e) {
      return info;
    }
    if (!info.alive) return info;
    try {
      const p = await this.api('API.GetProductInfo', undefined, port, 5000);
      info.archicad = { version: p.version, build: p.buildNumber, language: p.languageCode };
    } catch (e) { /* older builds */ }
    try {
      const v = await this.command('GetAddOnVersion', {}, port, 10000);
      info.nordlabCommands = true;
      info.engineVersion = v && v.version;
    } catch (e) {
      info.nordlabCommands = false;
      info.nordlabError = e.message;
    }
    if (info.nordlabCommands) {
      try {
        const pi = await this.command('GetProjectInfo', {}, port, 10000);
        info.project = { name: pi.projectName, location: pi.projectLocation, untitled: pi.isUntitled, teamwork: pi.isTeamwork };
      } catch (e) { /* not fatal */ }
    }
    return info;
  }

  // prefer(found) may name the instance to use (the one chosen in NordLab Settings);
  // otherwise the first instance with our commands. A chosen port that is still alive
  // is kept unless force is set.
  async discover(prefer, force) {
    const ports = this.ports ? this.ports.slice() : [];
    if (!this.ports) for (let p = this.firstPort; p <= this.lastPort; p++) ports.push(p);
    const all = await Promise.all(ports.map((p) => this.probe(p)));
    const found = all.filter((i) => i.alive);
    if (force || !this.port || !found.some((i) => i.port === this.port)) {
      const pick = (prefer && prefer(found)) || found.find((i) => i.nordlabCommands) || found[0];
      this.port = pick ? pick.port : null;
    }
    return found;
  }

  async command(name, parameters, port, timeoutMs) {
    const result = await this.api('API.ExecuteAddOnCommand', {
      addOnCommandId: { commandNamespace: NAMESPACE, commandName: name },
      addOnCommandParameters: parameters || {},
    }, port, timeoutMs);
    const resp = result && result.addOnCommandResponse !== undefined ? result.addOnCommandResponse : result;
    // Tapir commands report their own failures inside the response.
    if (resp && typeof resp === 'object' && resp.succeeded === false) {
      const e = new Error((resp.error && resp.error.message) || 'the command failed');
      e.response = resp;
      throw e;
    }
    return resp;
  }
}

module.exports = { Archicad, NAMESPACE, FIRST_PORT, LAST_PORT };
