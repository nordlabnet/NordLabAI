-- Cloudflare D1 schema for the NordLabAI license server.
-- Apply with: npx wrangler d1 execute nordlabai-licenses --file=schema.sql

CREATE TABLE IF NOT EXISTS licenses (
  license_key TEXT PRIMARY KEY,
  edition     TEXT NOT NULL,            -- solo | team | office
  seats       INTEGER NOT NULL,
  major       INTEGER NOT NULL,         -- licensed major version (2 = all 2.x)
  email       TEXT NOT NULL DEFAULT '',
  status      TEXT NOT NULL,            -- active | revoked
  created     TEXT NOT NULL,
  source      TEXT NOT NULL DEFAULT ''  -- stripe:<session> | admin:<note>
);

CREATE TABLE IF NOT EXISTS activations (
  id          TEXT PRIMARY KEY,
  license_key TEXT NOT NULL REFERENCES licenses(license_key),
  fp_a        TEXT NOT NULL,
  fp_b        TEXT NOT NULL,
  fp_c        TEXT NOT NULL,
  machine     TEXT NOT NULL DEFAULT '',
  created     TEXT NOT NULL,
  last_seen   TEXT NOT NULL,
  active      INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS activations_key ON activations(license_key);

CREATE TABLE IF NOT EXISTS trials (
  id       TEXT PRIMARY KEY,
  fp_a     TEXT NOT NULL,
  fp_b     TEXT NOT NULL,
  fp_c     TEXT NOT NULL,
  machine  TEXT NOT NULL DEFAULT '',
  created  TEXT NOT NULL,
  expires  TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS orders (
  session_id     TEXT PRIMARY KEY,
  payment_intent TEXT NOT NULL DEFAULT '',
  license_key    TEXT NOT NULL,
  email          TEXT NOT NULL DEFAULT '',
  edition        TEXT NOT NULL,
  seats          INTEGER NOT NULL,
  amount         INTEGER NOT NULL DEFAULT 0,
  currency       TEXT NOT NULL DEFAULT '',
  created        TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS orders_pi ON orders(payment_intent);
