// The few Stripe calls the license server needs, over plain fetch (no SDK, so
// the same code runs in a Cloudflare Worker and in Node).

const API = 'https://api.stripe.com/v1';

// Stripe's form encoding: nested objects and arrays as a[b][0][c]=...
export function formEncode(obj, prefix = '', out = []) {
  for (const [k, v] of Object.entries(obj)) {
    if (v === undefined || v === null) continue;
    const name = prefix ? `${prefix}[${k}]` : k;
    if (Array.isArray(v)) {
      v.forEach((item, i) => {
        if (item !== null && typeof item === 'object') formEncode(item, `${name}[${i}]`, out);
        else out.push(`${encodeURIComponent(`${name}[${i}]`)}=${encodeURIComponent(item)}`);
      });
    } else if (typeof v === 'object') {
      formEncode(v, name, out);
    } else {
      out.push(`${encodeURIComponent(name)}=${encodeURIComponent(v)}`);
    }
  }
  return out.join('&');
}

export async function stripeRequest(env, method, path, params, fetchImpl = fetch) {
  const init = {
    method,
    headers: {
      Authorization: `Bearer ${env.STRIPE_SECRET_KEY}`,
      'Content-Type': 'application/x-www-form-urlencoded',
      'Stripe-Version': '2024-06-20',
    },
  };
  let url = API + path;
  if (params && method === 'GET') url += '?' + formEncode(params);
  else if (params) init.body = formEncode(params);
  const res = await fetchImpl(url, init);
  const body = await res.json();
  if (!res.ok) {
    const message = body && body.error && body.error.message ? body.error.message : `HTTP ${res.status}`;
    throw new Error(`Stripe: ${message}`);
  }
  return body;
}

// Stripe-Signature: t=<unix>,v1=<hex hmac>[,v1=...]. The HMAC-SHA256 is over
// "<t>.<raw body>" with the endpoint's whsec_ secret.
export async function verifyStripeSignature(rawBody, header, secret, nowSeconds, toleranceSeconds = 300) {
  if (!header || !secret) return false;
  let t = null;
  const v1 = [];
  for (const part of header.split(',')) {
    const [k, v] = part.split('=');
    if (k === 't') t = Number(v);
    if (k === 'v1' && v) v1.push(v);
  }
  if (!t || v1.length === 0) return false;
  if (Math.abs(nowSeconds - t) > toleranceSeconds) return false;

  const key = await crypto.subtle.importKey('raw', new TextEncoder().encode(secret),
    { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']);
  const mac = new Uint8Array(await crypto.subtle.sign('HMAC', key, new TextEncoder().encode(`${t}.${rawBody}`)));
  const expected = [...mac].map((b) => b.toString(16).padStart(2, '0')).join('');
  return v1.some((sig) => timingSafeEqual(sig, expected));
}

function timingSafeEqual(a, b) {
  if (a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return diff === 0;
}

// Test helper and dev tool: the header Stripe would send for this body.
export async function signStripePayload(rawBody, secret, t) {
  const key = await crypto.subtle.importKey('raw', new TextEncoder().encode(secret),
    { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']);
  const mac = new Uint8Array(await crypto.subtle.sign('HMAC', key, new TextEncoder().encode(`${t}.${rawBody}`)));
  return `t=${t},v1=${[...mac].map((b) => b.toString(16).padStart(2, '0')).join('')}`;
}
