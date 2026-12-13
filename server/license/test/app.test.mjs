import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createApp } from '../src/app.js';
import { MemoryStore } from '../src/store.js';
import {
  importPublicKey, verifyLicense, normalizeLicenseKey, newLicenseKey, sameMachine,
} from '../src/license.js';
import { signStripePayload, formEncode, verifyStripeSignature } from '../src/stripe.js';
import { bytesToB64url } from '../src/base64.js';

const pair = await crypto.subtle.generateKey({ name: 'ECDSA', namedCurve: 'P-256' }, true, ['sign', 'verify']);
const privJwk = JSON.stringify(await crypto.subtle.exportKey('jwk', pair.privateKey));
const pubKey = await importPublicKey(await crypto.subtle.exportKey('jwk', pair.publicKey));

const FP1 = ['a'.repeat(32), 'b'.repeat(32), 'c'.repeat(32)];
const FP2 = ['d'.repeat(32), 'e'.repeat(32), 'f'.repeat(32)];
const FP3 = ['1'.repeat(32), '2'.repeat(32), '3'.repeat(32)];

function setup(extraEnv = {}, fetchImpl) {
  let clock = new Date('2027-01-10T10:00:00Z');
  const store = new MemoryStore();
  const env = {
    LICENSE_PRIVATE_KEY: privJwk, ADMIN_TOKEN: 'secret', STRIPE_WEBHOOK_SECRET: 'whsec_test',
    ...extraEnv,
  };
  const handle = createApp({ store, env, now: () => clock, fetchImpl });
  const call = async (method, path, body, headers = {}) => {
    const res = await handle(new Request(`http://x${path}`, {
      method, headers, body: body === undefined ? undefined : typeof body === 'string' ? body : JSON.stringify(body),
    }));
    return { status: res.status, body: await res.json() };
  };
  return { store, env, call, advance: (days) => { clock = new Date(clock.getTime() + days * 86400000); } };
}

async function issue(call, edition = 'team', seats) {
  const r = await call('POST', '/v1/admin/issue', { edition, seats }, { Authorization: 'Bearer secret' });
  assert.equal(r.status, 200);
  return r.body.key;
}

test('key format and normalization', () => {
  const k = newLicenseKey();
  assert.match(k, /^NLAI-[0-9A-HJKMNP-TV-Z]{4}(-[0-9A-HJKMNP-TV-Z]{4}){3}$/);
  assert.equal(normalizeLicenseKey(k.toLowerCase().replace(/-/g, ' ')), k);
  assert.equal(normalizeLicenseKey('nlai-0000-1111-2222-3333'), 'NLAI-0000-1111-2222-3333');
  assert.equal(normalizeLicenseKey('NLAI-OOOO-IIII-LLLL-3333'), 'NLAI-0000-1111-1111-3333');
  assert.equal(normalizeLicenseKey('NLAI-123'), null);
  assert.equal(normalizeLicenseKey(42), null);
});

test('same machine needs two of three prints', () => {
  assert.ok(sameMachine(FP1, [FP1[0], FP1[1], 'x']));
  assert.ok(!sameMachine(FP1, [FP1[0], 'y', 'x']));
});

test('activate returns a license the public key verifies', async () => {
  const { call } = setup();
  const key = await issue(call, 'solo');
  const r = await call('POST', '/v1/activate', { key: key.toLowerCase(), fp: FP1, machine: 'PC-1 <script>' });
  assert.equal(r.status, 200);
  const payload = await verifyLicense(r.body.license, pubKey);
  assert.equal(payload.key, key);
  assert.equal(payload.edition, 'solo');
  assert.equal(payload.type, 'license');
  assert.equal(payload.major, 2);
  assert.deepEqual(payload.fp, FP1);
  assert.equal(payload.expires, null);

  // tampering breaks the signature
  const forged = { ...r.body.license, payload: bytesToB64url(new TextEncoder().encode(JSON.stringify({ ...payload, seats: 99 }))) };
  assert.equal(await verifyLicense(forged, pubKey), null);
});

test('seats: same machine reuses its seat, extra machines are refused, release frees one', async () => {
  const { call } = setup();
  const key = await issue(call, 'team', 2);
  assert.equal((await call('POST', '/v1/activate', { key, fp: FP1, machine: 'A' })).status, 200);
  // reinstall with a new disk: two of three prints match, same seat
  const again = await call('POST', '/v1/activate', { key, fp: [FP1[0], FP1[1], '9'.repeat(32)], machine: 'A' });
  assert.equal(again.body.used, 1);
  assert.equal((await call('POST', '/v1/activate', { key, fp: FP2, machine: 'B' })).status, 200);
  const full = await call('POST', '/v1/activate', { key, fp: FP3, machine: 'C' });
  assert.equal(full.status, 409);
  assert.equal(full.body.error, 'no_seats');
  assert.equal(full.body.machines.length, 2);

  const list = await call('POST', '/v1/seats', { key });
  assert.equal(list.body.machines.length, 2);
  assert.ok(list.body.key.includes('****'));
  const b = list.body.machines.find((m) => m.machine === 'B');
  assert.equal((await call('POST', '/v1/seats/release', { key, id: b.id })).status, 200);
  assert.equal((await call('POST', '/v1/validate', { key, fp: FP2 })).body.status, 'released');
  assert.equal((await call('POST', '/v1/activate', { key, fp: FP3, machine: 'C' })).status, 200);

  assert.equal((await call('POST', '/v1/deactivate', { key, fp: FP1 })).body.released, true);
  assert.equal((await call('POST', '/v1/validate', { key, fp: FP1 })).body.status, 'released');
  assert.equal((await call('POST', '/v1/validate', { key, fp: FP3 })).body.status, 'active');
});

test('unknown, malformed and revoked keys', async () => {
  const { call, store } = setup();
  assert.equal((await call('POST', '/v1/activate', { key: 'NLAI-0000-0000-0000-0000', fp: FP1 })).body.error, 'unknown_key');
  assert.equal((await call('POST', '/v1/activate', { key: 'nope', fp: FP1 })).status, 400);
  assert.equal((await call('POST', '/v1/activate', { key: newLicenseKey(), fp: ['x', 'y', 'z'] })).status, 400);
  assert.equal((await call('POST', '/v1/activate', 'not json')).status, 400);
  const key = await issue(call);
  await store.setLicenseStatus(key, 'revoked');
  assert.equal((await call('POST', '/v1/activate', { key, fp: FP1 })).body.error, 'revoked');
  assert.equal((await call('POST', '/v1/validate', { key, fp: FP1 })).body.status, 'revoked');
});

test('trial: 14 days, once per machine, survives a reinstall', async () => {
  const { call, advance } = setup();
  const first = await call('POST', '/v1/trial', { fp: FP1, machine: 'A' });
  assert.equal(first.status, 200);
  const payload = await verifyLicense(first.body.license, pubKey);
  assert.equal(payload.type, 'trial');
  assert.equal(payload.expires, '2027-01-24T10:00:00.000Z');
  advance(20);
  const later = await call('POST', '/v1/trial', { fp: [FP1[0], 'f'.repeat(32), FP1[2]], machine: 'A' });
  assert.equal(later.body.expires, first.body.expires);
  assert.equal(later.body.expired, true);
  const other = await call('POST', '/v1/trial', { fp: FP2 });
  assert.equal(other.body.expired, false);
});

test('offline activation through a request code', async () => {
  const { call } = setup();
  const key = await issue(call, 'solo');
  const code = bytesToB64url(new TextEncoder().encode(JSON.stringify({ key, fp: FP1, machine: 'Offline PC' })));
  const r = await call('POST', '/v1/offline', { code: code.slice(0, 20) + '\n' + code.slice(20) });
  assert.equal(r.status, 200);
  assert.equal((await verifyLicense(r.body.license, pubKey)).key, key);
  assert.equal((await call('POST', '/v1/offline', { code: '!!!' })).status, 400);
});

test('admin issue needs the token', async () => {
  const { call } = setup();
  assert.equal((await call('POST', '/v1/admin/issue', { edition: 'solo' })).status, 401);
  assert.equal((await call('POST', '/v1/admin/issue', { edition: 'solo' }, { Authorization: 'Bearer wrong' })).status, 401);
});

test('stripe signature check', async () => {
  const header = await signStripePayload('{"a":1}', 'whsec_x', 1000);
  assert.ok(await verifyStripeSignature('{"a":1}', header, 'whsec_x', 1100));
  assert.ok(!(await verifyStripeSignature('{"a":2}', header, 'whsec_x', 1100)));
  assert.ok(!(await verifyStripeSignature('{"a":1}', header, 'whsec_y', 1100)));
  assert.ok(!(await verifyStripeSignature('{"a":1}', header, 'whsec_x', 2000)));
  assert.equal(formEncode({ a: [{ price: 'p', quantity: 2 }], m: { e: 'x y' } }),
    'a%5B0%5D%5Bprice%5D=p&a%5B0%5D%5Bquantity%5D=2&m%5Be%5D=x%20y');
});

test('webhook issues one key per paid session; refund revokes it', async () => {
  const { call, store } = setup();
  const now = Math.floor(new Date('2027-01-10T10:00:00Z').getTime() / 1000);
  const session = {
    id: 'cs_test_123', payment_status: 'paid', payment_intent: 'pi_1', amount_total: 74900, currency: 'eur',
    customer_details: { email: 'buyer@example.com' }, metadata: { edition: 'team', seats: '5', lang: 'ru' },
  };
  const send = async (event) => {
    const raw = JSON.stringify(event);
    return call('POST', '/v1/stripe/webhook', raw, { 'Stripe-Signature': await signStripePayload(raw, 'whsec_test', now) });
  };
  const bad = await call('POST', '/v1/stripe/webhook', '{}', { 'Stripe-Signature': 't=1,v1=00' });
  assert.equal(bad.status, 400);

  await send({ type: 'checkout.session.completed', data: { object: session } });
  await send({ type: 'checkout.session.completed', data: { object: session } }); // Stripe retry
  assert.equal(Object.keys(store.data.licenses).length, 1);

  const order = await call('GET', '/v1/order?session_id=cs_test_123');
  assert.equal(order.status, 200);
  assert.equal(order.body.seats, 5);
  assert.equal(order.body.email, 'buyer@example.com');
  assert.equal((await call('POST', '/v1/activate', { key: order.body.key, fp: FP1 })).status, 200);

  await send({ type: 'charge.refunded', data: { object: { refunded: true, payment_intent: 'pi_1' } } });
  assert.equal((await call('POST', '/v1/activate', { key: order.body.key, fp: FP1 })).body.error, 'revoked');

  // an unpaid (SEPA pending) session issues nothing
  await send({ type: 'checkout.session.completed', data: { object: { ...session, id: 'cs_test_2', payment_status: 'unpaid' } } });
  assert.equal(Object.keys(store.data.licenses).length, 1);
});

test('thank-you page asks Stripe when the webhook is late', async () => {
  const fetchImpl = async (url) => {
    assert.ok(url.startsWith('https://api.stripe.com/v1/checkout/sessions/cs_test_late'));
    return new Response(JSON.stringify({
      id: 'cs_test_late', payment_status: 'paid', payment_intent: 'pi_9', customer_details: { email: 'x@example.com' },
      metadata: { edition: 'office', seats: '12' },
    }), { status: 200 });
  };
  const { call } = setup({ STRIPE_SECRET_KEY: 'sk_test_x' }, fetchImpl);
  const r = await call('GET', '/v1/order?session_id=cs_test_late');
  assert.equal(r.status, 200);
  assert.equal(r.body.edition, 'office');
  assert.equal(r.body.seats, 12);
  assert.equal((await call('GET', '/v1/order?session_id=../../etc')).status, 400);
});

test('checkout builds a one-time payment session', async () => {
  let sent;
  const fetchImpl = async (url, init) => {
    sent = { url, body: decodeURIComponent(init.body) };
    return new Response(JSON.stringify({ url: 'https://checkout.stripe.com/c/pay/cs_test_x' }), { status: 200 });
  };
  const { call } = setup({
    STRIPE_SECRET_KEY: 'sk_test_x', PRICE_OFFICE_SEAT: 'price_office', SITE_URL: 'https://site.example/', STRIPE_AUTOMATIC_TAX: '1',
  }, fetchImpl);
  const r = await call('POST', '/v1/checkout', { edition: 'office', seats: 3, lang: 'de' });
  assert.equal(r.body.url, 'https://checkout.stripe.com/c/pay/cs_test_x');
  assert.ok(sent.body.includes('mode=payment'));
  assert.ok(sent.body.includes('line_items[0][price]=price_office'));
  assert.ok(sent.body.includes('line_items[0][quantity]=10')); // office starts at 10 seats
  assert.ok(sent.body.includes('metadata[seats]=10'));
  assert.ok(sent.body.includes('automatic_tax[enabled]=true'));
  assert.ok(sent.body.includes('success_url=https://site.example/en/thanks/?session_id={CHECKOUT_SESSION_ID}'));
  assert.equal((await call('POST', '/v1/checkout', { edition: 'solo' })).body.error, 'not_configured');
  assert.equal((await call('POST', '/v1/checkout', { edition: 'gold' })).status, 400);
});

test('CORS only for the site origin', async () => {
  const store = new MemoryStore();
  const handle = createApp({ store, env: { ALLOWED_ORIGIN: 'https://site.example' } });
  const ok = await handle(new Request('http://x/v1/health', { headers: { Origin: 'https://site.example' } }));
  assert.equal(ok.headers.get('Access-Control-Allow-Origin'), 'https://site.example');
  const other = await handle(new Request('http://x/v1/health', { headers: { Origin: 'https://evil.example' } }));
  assert.equal(other.headers.get('Access-Control-Allow-Origin'), null);
});
