# NordLabAI website

Static site, no framework and no npm packages: `node build.mjs` turns `src/` into `dist/`.

```
node build.mjs            # build dist/
node build.mjs --serve    # build and serve on http://127.0.0.1:8080
```

- `site.config.json` — version, prices (shown on the site; the real prices are the Stripe
  prices configured on the license server), download link, license server address, languages.
- `src/pages/<lang>/` — pages (front matter + HTML). `src/pages/<lang>/guide/` is the user
  guide; its table of contents is `guide` in `src/i18n/<lang>.json`.
- `src/assets/shots/<lang>/` — screenshots, see `SHOTS.md`.
- `src/assets/site.js` — buying (Stripe Checkout via the license server), the thank-you page,
  the account page (seats) and offline activation.

Pages call the license server (`server/license`) at `licenseServer`; set its
`ALLOWED_ORIGIN` to the site address and `SITE_URL`/`SITE_LANGS` to match.

## Deploy (Cloudflare Pages)

Build command `node build.mjs`, output directory `dist`, root directory `web`. `dist/_redirects`
maps short addresses (`/pricing`, `/thanks` …) to the default language. Put the installer files
under `/downloads/` (or change `download.setup` to their real URL, e.g. a GitHub release).

Before launch: domain in `siteUrl`, `supportEmail`, `licenseServer`, prices, legal pages
(imprint, privacy, EULA are drafts).
