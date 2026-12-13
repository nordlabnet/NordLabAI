// License keys and signed license files.
//
// A license file is what the add-on keeps on disk:
//   {"format":"nordlabai-license-1","payload":"<base64url JSON>","sig":"<base64url r||s>"}
// The signature is ECDSA P-256 with SHA-256 over the payload bytes exactly as
// encoded. The add-on checks it with the Windows CNG (BCrypt) and the public key
// compiled into it, so no third-party crypto code ships in the plugin.

import { bytesToB64url, b64urlToBytes } from './base64.js';

export const LICENSE_FORMAT = 'nordlabai-license-1';
export const PRODUCT = 'NordLabAI';
export const CURRENT_MAJOR = 2;
export const TRIAL_DAYS = 14;

// Crockford base32 without I, L, O, U: nothing to misread when a key is typed.
const KEY_ALPHABET = '0123456789ABCDEFGHJKMNPQRSTVWXYZ';

export function newLicenseKey() {
  const bytes = crypto.getRandomValues(new Uint8Array(16));
  let chars = '';
  for (const b of bytes) chars += KEY_ALPHABET[b & 31];
  return 'NLAI-' + chars.match(/.{4}/g).join('-');
}

// Accepts what people paste: lower case, spaces, missing dashes, O for 0, I/L for 1.
export function normalizeLicenseKey(input) {
  if (typeof input !== 'string') return null;
  let s = input.toUpperCase().replace(/[\s\-_]/g, '');
  if (s.startsWith('NLAI')) s = s.slice(4);
  s = s.replace(/O/g, '0').replace(/[IL]/g, '1');
  if (s.length !== 16) return null;
  for (const c of s) if (!KEY_ALPHABET.includes(c)) return null;
  return 'NLAI-' + s.match(/.{4}/g).join('-');
}

export function maskKey(key) {
  return key ? key.slice(0, 5) + '****-****-****-' + key.slice(-4) : '';
}

// --- fingerprints --------------------------------------------------------------
// The add-on sends three hex hashes (Windows MachineGuid, computer name, system
// volume serial). A machine is "the same" when at least two of them match, so
// renaming the PC or replacing the disk does not cost a seat.

export function cleanFingerprint(fp) {
  if (!Array.isArray(fp) || fp.length !== 3) return null;
  const out = fp.map((p) => (typeof p === 'string' ? p.toLowerCase() : ''));
  if (out.some((p) => !/^[0-9a-f]{16,64}$/.test(p))) return null;
  return out;
}

export function sameMachine(a, b) {
  let hits = 0;
  for (let i = 0; i < 3; i++) if (a[i] && a[i] === b[i]) hits++;
  return hits >= 2;
}

// --- signing -----------------------------------------------------------------------

const ALG = { name: 'ECDSA', namedCurve: 'P-256' };
const SIGN = { name: 'ECDSA', hash: 'SHA-256' };

export async function importPrivateKey(jwkText) {
  const jwk = typeof jwkText === 'string' ? JSON.parse(jwkText) : jwkText;
  return crypto.subtle.importKey('jwk', jwk, ALG, false, ['sign']);
}

export async function importPublicKey(jwkText) {
  const jwk = typeof jwkText === 'string' ? JSON.parse(jwkText) : jwkText;
  const pub = { kty: jwk.kty, crv: jwk.crv, x: jwk.x, y: jwk.y };
  return crypto.subtle.importKey('jwk', pub, ALG, false, ['verify']);
}

export async function signLicense(payload, privateKey) {
  const bytes = new TextEncoder().encode(JSON.stringify(payload));
  const sig = new Uint8Array(await crypto.subtle.sign(SIGN, privateKey, bytes));
  return { format: LICENSE_FORMAT, payload: bytesToB64url(bytes), sig: bytesToB64url(sig) };
}

// Same check the add-on makes; used by tests and by the dev tools.
export async function verifyLicense(file, publicKey) {
  if (!file || file.format !== LICENSE_FORMAT) return null;
  const bytes = b64urlToBytes(file.payload);
  const ok = await crypto.subtle.verify(SIGN, publicKey, b64urlToBytes(file.sig), bytes);
  return ok ? JSON.parse(new TextDecoder().decode(bytes)) : null;
}

export function licensePayload({ license, activation, now }) {
  return {
    v: 1,
    product: PRODUCT,
    type: 'license',
    edition: license.edition,
    key: license.key,
    seats: license.seats,
    major: license.major,
    email: license.email || '',
    fp: activation.fp,
    activation: activation.id,
    issued: now.toISOString(),
    expires: null,
  };
}

export function trialPayload({ trial, now }) {
  return {
    v: 1,
    product: PRODUCT,
    type: 'trial',
    edition: 'trial',
    key: '',
    seats: 1,
    major: CURRENT_MAJOR,
    email: '',
    fp: trial.fp,
    activation: trial.id,
    issued: now.toISOString(),
    expires: trial.expires,
  };
}
