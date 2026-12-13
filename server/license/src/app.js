// NordLabAI license server: one fetch handler for Cloudflare Workers and Node.
//
// Called by the add-on (WinHTTP, JSON):
//   POST /v1/activate        {key, fp:[a,b,c], machine}   -> signed license file
//   POST /v1/deactivate      {key, fp}                     -> frees the seat of this machine
//   POST /v1/validate        {key, fp}                     -> active | revoked | released
//   POST /v1/trial           {fp, machine}                 -> signed 14-day trial (one per machine)
// Called by the website:
//   POST /v1/offline         {code}                        -> license file for a machine without internet
//   POST /v1/checkout        {edition, seats, lang}        -> Stripe Checkout URL
//   GET  /v1/order?session_id=...                          -> the key after payment (thank-you page)
//   POST /v1/seats           {key}                         -> machines that use the key
//   POST /v1/seats/release   {key, id}                     -> frees a seat (dead or lost machine)
//   POST /v1/stripe/webhook                                -> payments and refunds
//   POST /v1/admin/issue     (Bearer ADMIN_TOKEN)          -> key for pilots, students, bank transfers
//
// Environment: LICENSE_PRIVATE_KEY (P-256 JWK), STRIPE_SECRET_KEY, STRIPE_WEBHOOK_SECRET,
// PRICE_SOLO, PRICE_TEAM, PRICE_OFFICE_SEAT, SITE_URL, STRIPE_AUTOMATIC_TAX ("1"),
// RESEND_API_KEY + MAIL_FROM (optional), ADMIN_TOKEN, ALLOWED_ORIGIN (CORS for the site).

import {
  CURRENT_MAJOR, TRIAL_DAYS, newLicenseKey, normalizeLicenseKey, cleanFingerprint, sameMachine,
  importPrivateKey, signLicense, licensePayload, trialPayload, maskKey,
} from './license.js';
import { b64urlToBytes } from './base64.js';
import { stripeRequest, verifyStripeSignature } from './stripe.js';
import { sendLicenseMail } from './mail.js';

export const EDITIONS = {
  solo: { seats: () => 1, price: (env) => env.PRICE_SOLO, quantity: () => 1 },
  team: { seats: () => 5, price: (env) => env.PRICE_TEAM, quantity: () => 1 },
  office: {
    seats: (n) => Math.max(10, Math.min(500, Math.floor(Number(n) || 10))),
    price: (env) => env.PRICE_OFFICE_SEAT,
    quantity: (n) => Math.max(10, Math.min(500, Math.floor(Number(n) || 10))),
  },
};

const LANGS = ['en', 'ru', 'de', 'es'];

function json(status, body, extraHeaders = {}) {
  return new Response(JSON.stringify(body), {
    status,
    headers: { 'Content-Type': 'application/json; charset=utf-8', ...extraHeaders },
  });
}

function fail(status, error, message, extra = {}) {
  return json(status, { ok: false, error, message, ...extra });
}

function corsHeaders(env, request) {
  const origin = request.headers.get('Origin');
  const allowed = (env.ALLOWED_ORIGIN || '').split(',').map((s) => s.trim()).filter(Boolean);
  if (!origin || !allowed.includes(origin)) return {};
  return {
    'Access-Control-Allow-Origin': origin,
    'Access-Control-Allow-Methods': 'GET, POST, OPTIONS',
    'Access-Control-Allow-Headers': 'Content-Type',
    Vary: 'Origin',
  };
}

async function readJson(request) {
  try {
    const text = await request.text();
    if (text.length > 20000) return null;
    const body = JSON.parse(text);
    return body && typeof body === 'object' ? body : null;
  } catch {
    return null;
  }
}

function cleanMachine(name) {
  return typeof name === 'string' ? name.replace(/[^\p{L}\p{N} ._\-]/gu, '').slice(0, 64) : '';
}

export function createApp({ store, env, now = () => new Date(), fetchImpl = fetch }) {
  let privateKeyPromise = null;
  const privateKey = () => {
    if (!env.LICENSE_PRIVATE_KEY) throw new Error('LICENSE_PRIVATE_KEY is not set');
    privateKeyPromise ||= importPrivateKey(env.LICENSE_PRIVATE_KEY);
    return privateKeyPromise;
  };

  // --- activation ------------------------------------------------------------------

  async function activate({ key, fp, machine }) {
    const normalized = normalizeLicenseKey(key);
    const print = cleanFingerprint(fp);
    if (!normalized || !print) return fail(400, 'bad_request', 'License key or machine data is not valid.');

    const license = await store.getLicense(normalized);
    if (!license) return fail(404, 'unknown_key', 'This license key does not exist.');
    if (license.status !== 'active') return fail(403, 'revoked', 'This license key was revoked (refund or abuse).');

    const t = now();
    const activations = await store.listActivations(normalized);
    let activation = activations.find((a) => a.active && sameMachine(a.fp, print));
    if (activation) {
      // Same machine again (reinstall, other Windows user, new disk): same seat, fresh prints.
      activation = { ...activation, fp: print, machine: cleanMachine(machine) || activation.machine, lastSeen: t.toISOString() };
    } else {
      const used = activations.filter((a) => a.active);
      if (used.length >= license.seats) {
        return fail(409, 'no_seats', 'All seats of this key are in use. Free one in your account or on the other machine.', {
          seats: license.seats,
          machines: used.map((a) => ({ id: a.id, machine: a.machine, lastSeen: a.lastSeen })),
        });
      }
      activation = {
        id: crypto.randomUUID(), key: normalized, fp: print, machine: cleanMachine(machine),
        created: t.toISOString(), lastSeen: t.toISOString(), active: true,
      };
    }
    await store.putActivation(activation);

    const file = await signLicense(licensePayload({ license, activation, now: t }), await privateKey());
    const used = (await store.listActivations(normalized)).filter((a) => a.active).length;
    return json(200, { ok: true, license: file, seats: license.seats, used });
  }

  async function deactivate({ key, fp }) {
    const normalized = normalizeLicenseKey(key);
    const print = cleanFingerprint(fp);
    if (!normalized || !print) return fail(400, 'bad_request', 'License key or machine data is not valid.');
    const activations = await store.listActivations(normalized);
    const activation = activations.find((a) => a.active && sameMachine(a.fp, print));
    if (!activation) return json(200, { ok: true, released: false });
    await store.putActivation({ ...activation, active: false, lastSeen: now().toISOString() });
    return json(200, { ok: true, released: true });
  }

  async function validate({ key, fp }) {
    const normalized = normalizeLicenseKey(key);
    const print = cleanFingerprint(fp);
    if (!normalized || !print) return fail(400, 'bad_request', 'License key or machine data is not valid.');
    const license = await store.getLicense(normalized);
    if (!license) return json(200, { ok: true, status: 'unknown' });
    if (license.status !== 'active') return json(200, { ok: true, status: 'revoked' });
    const activation = (await store.listActivations(normalized)).find((a) => a.active && sameMachine(a.fp, print));
    if (!activation) return json(200, { ok: true, status: 'released' });
    await store.putActivation({ ...activation, lastSeen: now().toISOString() });
    return json(200, { ok: true, status: 'active' });
  }

  async function trial({ fp, machine }) {
    const print = cleanFingerprint(fp);
    if (!print) return fail(400, 'bad_request', 'Machine data is not valid.');
    const t = now();
    let record = (await store.listTrials()).find((r) => sameMachine(r.fp, print));
    if (!record) {
      record = {
        id: crypto.randomUUID(), fp: print, machine: cleanMachine(machine), created: t.toISOString(),
        expires: new Date(t.getTime() + TRIAL_DAYS * 86400000).toISOString(),
      };
      await store.putTrial(record);
    }
    const file = await signLicense(trialPayload({ trial: { ...record, fp: print }, now: t }), await privateKey());
    return json(200, { ok: true, license: file, expires: record.expires, expired: new Date(record.expires) <= t });
  }

  // The add-on shows a request code when it has no internet: base64url of {key, fp, machine}.
  async function offline({ code }) {
    if (typeof code !== 'string' || code.length > 2000) return fail(400, 'bad_request', 'The request code is not valid.');
    let request;
    try {
      request = JSON.parse(new TextDecoder().decode(b64urlToBytes(code.replace(/\s+/g, ''))));
    } catch {
      return fail(400, 'bad_request', 'The request code is not valid.');
    }
    return activate(request);
  }

  // --- the website's account page (the key itself is the password) ------------------

  async function seats({ key }) {
    const normalized = normalizeLicenseKey(key);
    const license = normalized && (await store.getLicense(normalized));
    if (!license) return fail(404, 'unknown_key', 'This license key does not exist.');
    const machines = (await store.listActivations(normalized)).filter((a) => a.active)
      .map((a) => ({ id: a.id, machine: a.machine, created: a.created, lastSeen: a.lastSeen }));
    return json(200, {
      ok: true, key: maskKey(normalized), edition: license.edition, seats: license.seats,
      status: license.status, major: license.major, machines,
    });
  }

  async function releaseSeat({ key, id }) {
    const normalized = normalizeLicenseKey(key);
    if (!normalized || typeof id !== 'string') return fail(400, 'bad_request', 'Key or machine is missing.');
    const activation = (await store.listActivations(normalized)).find((a) => a.id === id && a.active);
    if (!activation) return fail(404, 'not_found', 'This machine does not use the key.');
    await store.putActivation({ ...activation, active: false, lastSeen: now().toISOString() });
    return json(200, { ok: true });
  }

  // --- selling ------------------------------------------------------------------------

  async function issueLicense({ edition, seats: count, email, source, lang }) {
    const license = {
      key: newLicenseKey(), edition, seats: count, major: CURRENT_MAJOR, email: email || '',
      status: 'active', created: now().toISOString(), source,
    };
    await store.putLicense(license);
    const mail = await sendLicenseMail(env, { email, key: license.key, seats: count, lang }, fetchImpl)
      .catch((e) => ({ sent: false, reason: e.message }));
    return { license, mail };
  }

  // Idempotent: Stripe retries webhooks, and the thank-you page may get there first.
  async function issueForSession(session) {
    const existing = await store.getOrder(session.id);
    if (existing) return existing;
    const meta = session.metadata || {};
    const edition = EDITIONS[meta.edition] ? meta.edition : 'solo';
    const count = EDITIONS[edition].seats(meta.seats);
    const email = (session.customer_details && session.customer_details.email) || session.customer_email || '';
    const key = newLicenseKey();
    await store.putOrder({
      sessionId: session.id, paymentIntent: session.payment_intent || '', key, email, edition, seats: count,
      amount: session.amount_total || 0, currency: session.currency || '', created: now().toISOString(),
    });
    const order = await store.getOrder(session.id);
    if (order.key !== key) return order; // another request issued it a moment earlier
    await store.putLicense({
      key, edition, seats: count, major: CURRENT_MAJOR, email, status: 'active',
      created: now().toISOString(), source: `stripe:${session.id}`,
    });
    await sendLicenseMail(env, { email, key, seats: count, lang: meta.lang }, fetchImpl).catch(() => null);
    return order;
  }

  async function checkout({ edition, seats: count, lang }) {
    const plan = EDITIONS[edition];
    if (!plan) return fail(400, 'bad_request', 'Unknown edition.');
    const price = plan.price(env);
    if (!env.STRIPE_SECRET_KEY || !price) return fail(503, 'not_configured', 'Payments are not configured yet.');
    const site = (env.SITE_URL || '').replace(/\/$/, '');
    const language = LANGS.includes(lang) ? lang : 'en';
    // The website has its pages under /<lang>/; SITE_LANGS lists the languages it has.
    const siteLangs = String(env.SITE_LANGS || 'en,ru').split(',').map((x) => x.trim());
    const page = siteLangs.includes(language) ? language : siteLangs[0] || 'en';
    const session = await stripeRequest(env, 'POST', '/checkout/sessions', {
      mode: 'payment',
      line_items: [{ price, quantity: plan.quantity(count) }],
      success_url: `${site}/${page}/thanks/?session_id={CHECKOUT_SESSION_ID}`,
      cancel_url: `${site}/${page}/pricing/`,
      allow_promotion_codes: 'true',
      billing_address_collection: 'required',
      tax_id_collection: { enabled: 'true' },
      automatic_tax: { enabled: env.STRIPE_AUTOMATIC_TAX === '1' ? 'true' : 'false' },
      invoice_creation: { enabled: 'true' },
      customer_creation: 'always',
      locale: language === 'en' ? 'auto' : language,
      metadata: { edition, seats: String(plan.seats(count)), lang: language },
      payment_intent_data: { metadata: { edition, seats: String(plan.seats(count)) } },
    }, fetchImpl);
    return json(200, { ok: true, url: session.url });
  }

  async function order(sessionId) {
    if (!sessionId || !/^cs_[A-Za-z0-9_]+$/.test(sessionId)) return fail(400, 'bad_request', 'No session.');
    let found = await store.getOrder(sessionId);
    if (!found && env.STRIPE_SECRET_KEY) {
      // The webhook has not arrived yet: ask Stripe directly.
      const session = await stripeRequest(env, 'GET', `/checkout/sessions/${sessionId}`, null, fetchImpl);
      if (session.payment_status === 'paid') found = await issueForSession(session);
    }
    if (!found) return json(202, { ok: false, error: 'pending', message: 'Payment is not confirmed yet.' });
    return json(200, { ok: true, key: found.key, edition: found.edition, seats: found.seats, email: found.email });
  }

  async function webhook(request) {
    const raw = await request.text();
    const valid = await verifyStripeSignature(raw, request.headers.get('Stripe-Signature'),
      env.STRIPE_WEBHOOK_SECRET, Math.floor(now().getTime() / 1000));
    if (!valid) return fail(400, 'bad_signature', 'Signature check failed.');
    const event = JSON.parse(raw);
    const object = event.data && event.data.object;
    switch (event.type) {
      case 'checkout.session.completed':
      case 'checkout.session.async_payment_succeeded':
        if (object.payment_status === 'paid') await issueForSession(object);
        break;
      case 'charge.refunded':
        if (object.refunded && object.payment_intent) {
          const o = await store.getOrderByPaymentIntent(object.payment_intent);
          if (o) await store.setLicenseStatus(o.key, 'revoked');
        }
        break;
      default:
        break;
    }
    return json(200, { received: true });
  }

  async function adminIssue(request, body) {
    const auth = request.headers.get('Authorization') || '';
    if (!env.ADMIN_TOKEN || auth !== `Bearer ${env.ADMIN_TOKEN}`) return fail(401, 'unauthorized', 'No.');
    const edition = EDITIONS[body.edition] ? body.edition : 'solo';
    const count = body.seats ? Math.max(1, Math.min(500, Math.floor(Number(body.seats)))) : EDITIONS[edition].seats();
    const { license, mail } = await issueLicense({
      edition, seats: count, email: body.email, lang: body.lang, source: `admin:${String(body.note || '').slice(0, 80)}`,
    });
    return json(200, { ok: true, key: license.key, seats: license.seats, mailed: mail.sent });
  }

  // --- routing ------------------------------------------------------------------------

  return async function handle(request) {
    const url = new URL(request.url);
    const cors = corsHeaders(env, request);
    if (request.method === 'OPTIONS') return new Response(null, { status: 204, headers: cors });

    let response;
    try {
      if (request.method === 'GET' && url.pathname === '/v1/health') {
        response = json(200, { ok: true, major: CURRENT_MAJOR });
      } else if (request.method === 'GET' && url.pathname === '/v1/order') {
        response = await order(url.searchParams.get('session_id'));
      } else if (request.method === 'POST' && url.pathname === '/v1/stripe/webhook') {
        response = await webhook(request);
      } else if (request.method === 'POST') {
        const body = await readJson(request);
        if (!body) {
          response = fail(400, 'bad_request', 'The request body is not JSON.');
        } else {
          switch (url.pathname) {
            case '/v1/activate': response = await activate(body); break;
            case '/v1/deactivate': response = await deactivate(body); break;
            case '/v1/validate': response = await validate(body); break;
            case '/v1/trial': response = await trial(body); break;
            case '/v1/offline': response = await offline(body); break;
            case '/v1/seats': response = await seats(body); break;
            case '/v1/seats/release': response = await releaseSeat(body); break;
            case '/v1/checkout': response = await checkout(body); break;
            case '/v1/admin/issue': response = await adminIssue(request, body); break;
            default: response = fail(404, 'not_found', 'Unknown address.');
          }
        }
      } else {
        response = fail(404, 'not_found', 'Unknown address.');
      }
    } catch (e) {
      response = fail(500, 'server_error', e && e.message ? e.message : 'Server error.');
    }
    for (const [k, v] of Object.entries(cors)) response.headers.set(k, v);
    return response;
  };
}
