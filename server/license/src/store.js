// Storage for licenses, machine activations, trials and orders.
//
// Two implementations with the same async interface:
//   MemoryStore - tests, and the Node dev server (which saves it to a JSON file)
//   D1Store     - Cloudflare D1 (SQLite), schema in schema.sql
//
// license:    { key, edition, seats, major, email, status: 'active'|'revoked', created, source }
// activation: { id, key, fp: [a,b,c], machine, created, lastSeen, active }
// trial:      { id, fp: [a,b,c], machine, created, expires }
// order:      { sessionId, paymentIntent, key, email, edition, seats, amount, currency, created }

export class MemoryStore {
  constructor(data) {
    this.data = data || { licenses: {}, activations: [], trials: [], orders: {} };
  }

  async getLicense(key) { return this.data.licenses[key] || null; }
  async putLicense(license) { this.data.licenses[license.key] = { ...license }; }
  async setLicenseStatus(key, status) {
    if (this.data.licenses[key]) this.data.licenses[key].status = status;
  }

  async listActivations(key) {
    return this.data.activations.filter((a) => a.key === key).map((a) => ({ ...a }));
  }
  async putActivation(activation) {
    const i = this.data.activations.findIndex((a) => a.id === activation.id);
    if (i >= 0) this.data.activations[i] = { ...activation };
    else this.data.activations.push({ ...activation });
  }

  async listTrials() { return this.data.trials.map((t) => ({ ...t })); }
  async putTrial(trial) { this.data.trials.push({ ...trial }); }

  async getOrder(sessionId) { return this.data.orders[sessionId] || null; }
  async getOrderByPaymentIntent(pi) {
    return Object.values(this.data.orders).find((o) => o.paymentIntent === pi) || null;
  }
  // Like the D1 version: the first order for a session wins.
  async putOrder(order) {
    if (!this.data.orders[order.sessionId]) this.data.orders[order.sessionId] = { ...order };
  }
}

function rowToActivation(r) {
  return {
    id: r.id, key: r.license_key, fp: [r.fp_a, r.fp_b, r.fp_c], machine: r.machine,
    created: r.created, lastSeen: r.last_seen, active: !!r.active,
  };
}

function rowToLicense(r) {
  return {
    key: r.license_key, edition: r.edition, seats: r.seats, major: r.major, email: r.email,
    status: r.status, created: r.created, source: r.source,
  };
}

function rowToOrder(r) {
  return {
    sessionId: r.session_id, paymentIntent: r.payment_intent, key: r.license_key, email: r.email,
    edition: r.edition, seats: r.seats, amount: r.amount, currency: r.currency, created: r.created,
  };
}

export class D1Store {
  constructor(db) { this.db = db; }

  async getLicense(key) {
    const r = await this.db.prepare('SELECT * FROM licenses WHERE license_key = ?').bind(key).first();
    return r ? rowToLicense(r) : null;
  }
  async putLicense(l) {
    await this.db.prepare(
      `INSERT INTO licenses (license_key, edition, seats, major, email, status, created, source)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?)
       ON CONFLICT(license_key) DO UPDATE SET edition = excluded.edition, seats = excluded.seats,
         major = excluded.major, email = excluded.email, status = excluded.status`
    ).bind(l.key, l.edition, l.seats, l.major, l.email || '', l.status, l.created, l.source || '').run();
  }
  async setLicenseStatus(key, status) {
    await this.db.prepare('UPDATE licenses SET status = ? WHERE license_key = ?').bind(status, key).run();
  }

  async listActivations(key) {
    const { results } = await this.db.prepare('SELECT * FROM activations WHERE license_key = ? ORDER BY created')
      .bind(key).all();
    return results.map(rowToActivation);
  }
  async putActivation(a) {
    await this.db.prepare(
      `INSERT INTO activations (id, license_key, fp_a, fp_b, fp_c, machine, created, last_seen, active)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
       ON CONFLICT(id) DO UPDATE SET fp_a = excluded.fp_a, fp_b = excluded.fp_b, fp_c = excluded.fp_c,
         machine = excluded.machine, last_seen = excluded.last_seen, active = excluded.active`
    ).bind(a.id, a.key, a.fp[0], a.fp[1], a.fp[2], a.machine || '', a.created, a.lastSeen, a.active ? 1 : 0).run();
  }

  async listTrials() {
    const { results } = await this.db.prepare('SELECT * FROM trials').all();
    return results.map((r) => ({
      id: r.id, fp: [r.fp_a, r.fp_b, r.fp_c], machine: r.machine, created: r.created, expires: r.expires,
    }));
  }
  async putTrial(t) {
    await this.db.prepare(
      'INSERT INTO trials (id, fp_a, fp_b, fp_c, machine, created, expires) VALUES (?, ?, ?, ?, ?, ?, ?)'
    ).bind(t.id, t.fp[0], t.fp[1], t.fp[2], t.machine || '', t.created, t.expires).run();
  }

  async getOrder(sessionId) {
    const r = await this.db.prepare('SELECT * FROM orders WHERE session_id = ?').bind(sessionId).first();
    return r ? rowToOrder(r) : null;
  }
  async getOrderByPaymentIntent(pi) {
    const r = await this.db.prepare('SELECT * FROM orders WHERE payment_intent = ?').bind(pi).first();
    return r ? rowToOrder(r) : null;
  }
  async putOrder(o) {
    await this.db.prepare(
      `INSERT INTO orders (session_id, payment_intent, license_key, email, edition, seats, amount, currency, created)
       VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) ON CONFLICT(session_id) DO NOTHING`
    ).bind(o.sessionId, o.paymentIntent || '', o.key, o.email || '', o.edition, o.seats, o.amount || 0,
      o.currency || '', o.created).run();
  }
}
