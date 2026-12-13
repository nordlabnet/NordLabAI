# NordLabAI license server

Issues license keys after a Stripe payment, activates them per machine and gives
every new machine a 14-day trial. One fetch handler (`src/app.js`) runs as a
Cloudflare Worker with D1 (`src/worker.js`) or locally under Node
(`tools/dev-server.mjs`). No npm dependencies.

## How the pieces fit

| Step | Who | What happens |
| --- | --- | --- |
| Buy | website → `POST /v1/checkout` | Stripe Checkout, one-time payment (`mode=payment`) |
| Paid | Stripe → `POST /v1/stripe/webhook` | key `NLAI-XXXX-XXXX-XXXX-XXXX` created, e-mail sent (Resend, optional) |
| Thank-you page | website → `GET /v1/order?session_id=` | shows the key; asks Stripe itself if the webhook is late |
| Activate | add-on → `POST /v1/activate` | takes a seat, returns a license file signed with ECDSA P-256 |
| Every start | add-on | checks the signature offline with the public key in `src/NordLabLicenseKey.h` |
| Every 30 days | add-on → `POST /v1/validate` | drops the license if it was refunded or the seat was freed |
| Trial | add-on → `POST /v1/trial` | 14 days, once per machine; without a server the add-on runs it locally |
| No internet | add-on shows a request code → website → `POST /v1/offline` | license text to paste back |
| Seats | website → `POST /v1/seats`, `/v1/seats/release` | list and free machines (the key is the password) |
| Refund | Stripe `charge.refunded` | key revoked |
| Pilots, students, bank transfer | `POST /v1/admin/issue` with `ADMIN_TOKEN` | key without Stripe |

A machine is identified by three hashes (Windows MachineGuid, computer name,
system disk serial). Two of three must match, so a renamed PC or a new disk keeps
its seat. Nothing from Archicad projects is ever sent.

## Signing keys

```
node tools/keygen.mjs <private folder>
```

writes `license-private.jwk` (server secret `LICENSE_PRIVATE_KEY`, never commit it),
`license-public.jwk` and `NordLabLicenseKey.h` (copy to `src/` of the add-on and
rebuild). Changing the key pair invalidates every license issued with the old one,
so make the production pair once, on your own PC, before the first sale.

The key in `src/NordLabLicenseKey.h` today is a **development** key (id in the file).

## Local test with the add-on

```
node tools/keygen.mjs dev-data          # once
node tools/dev-server.mjs --data dev-data
curl -X POST http://127.0.0.1:8787/v1/admin/issue -H "Authorization: Bearer dev" -d "{\"edition\":\"team\"}"
```

Copy `dev-data/NordLabLicenseKey.h` to `src/`, rebuild, and add
`"licenseServer": "http://127.0.0.1:8787"` to `%APPDATA%\NordLabAI\settings.json`.

## Deploy (Cloudflare)

See `wrangler.toml.example`. Stripe needs three Prices (Solo, Team 5, Office per
seat) and a webhook endpoint `https://<server>/v1/stripe/webhook` with the events
`checkout.session.completed`, `checkout.session.async_payment_succeeded`,
`charge.refunded`. Start with test keys (`sk_test_...`).

The add-on reads the server address from the build (`NORDLAB_LICENSE_SERVER` in
`src/NordLabLicense.cpp`) and the price page from `NORDLAB_BUY_URL`; both are empty
until the domain is chosen.

## Tests

```
npm test
```
