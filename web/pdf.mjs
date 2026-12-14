// The user guide as one PDF per language, made from the same pages as the website.
//
//   node pdf.mjs              -> src/assets/guide/NordLabAI-Guide-<lang>.pdf, then rebuilds dist/
//
// Needs Playwright with Chromium (npm i -g playwright && npx playwright install chromium);
// the website build itself does not. Run it after changing the guide or its screenshots and
// commit the PDFs: the hosting only copies files and cannot print.
//
// What it does: builds the site, serves dist/ locally, reads the <article> of every guide page
// in the order of `guide` in src/i18n/<lang>.json, joins them into one print page with a cover
// and contents, turns links between guide pages into links inside the PDF (other site links
// point to siteUrl), shrinks screenshots to JPEG and prints A4 with page numbers and bookmarks.

import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { build, serve } from './build.mjs';

const require = createRequire(import.meta.url);
const root = path.dirname(fileURLToPath(import.meta.url));
const config = JSON.parse(fs.readFileSync(path.join(root, 'site.config.json'), 'utf8'));
const outDir = path.join(root, 'src', 'assets', 'guide');

function loadPlaywright() {
  try { return require('playwright'); } catch { /* fall through */ }
  try { return require(require.resolve('playwright', { paths: [process.cwd(), path.join(root, '..')] })); } catch { /* fall through */ }
  console.error('pdf.mjs needs Playwright: npm i -g playwright && npx playwright install chromium');
  process.exit(1);
}

const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

const PRINT_CSS = `
@page { size: A4; margin: 16mm 15mm 18mm; }
html, body { background: #fff; }
body { font: 10.5pt/1.5 Inter, "Segoe UI", system-ui, Arial, sans-serif; color: #22252a; }
code, kbd { font-family: "JetBrains Mono", "Cascadia Mono", Consolas, monospace; }
a { color: #00759a; text-decoration: none; }
.doc { max-width: none; }
.chapter { break-before: page; }
.chapter > h1 { font-size: 24pt; margin: 0 0 10pt; padding-bottom: 6pt; border-bottom: 2px solid #00a0d1; }
.chapter > h1 small { display: block; font-size: 10pt; color: #00759a; font-weight: 600; letter-spacing: .08em; text-transform: uppercase; margin-bottom: 4pt; }
.doc h2 { font-size: 15pt; margin-top: 16pt; break-after: avoid; }
.doc h3 { font-size: 12pt; break-after: avoid; }
.doc .intro { font-size: 12pt; }
.shot { margin: 8pt 0 14pt; break-inside: avoid; text-align: center; }
.shot img { max-height: 120mm; width: auto; max-width: 100%; margin: 0 auto; box-shadow: none; }
.shot figcaption { font-size: 9pt; text-align: center; }
.shot--missing { display: none; }
.table-wrap { overflow: visible; }
table { font-size: 9.5pt; }
tr, .note, .tip, .warn, .say, .toc-cards a { break-inside: avoid; }
.toc-cards { grid-template-columns: 1fr 1fr; gap: 8pt; }
.toc-cards a { padding: 8pt 10pt; }
.pager, .guide-nav, .no-print { display: none; }
.cover { height: 250mm; display: flex; flex-direction: column; justify-content: space-between; }
.cover .brand { font-size: 13pt; font-weight: 700; color: #00759a; letter-spacing: .04em; }
.cover h1 { font-size: 40pt; line-height: 1.1; margin: 0 0 10pt; }
.cover .sub { font-size: 15pt; color: #5f646c; max-width: 140mm; }
.cover .shot img { max-height: 95mm; border: 1px solid #e0ddd6; border-radius: 6px; }
.cover .meta { font-size: 10pt; color: #5f646c; border-top: 1px solid #e0ddd6; padding-top: 8pt; }
.contents { break-before: page; }
.contents h1 { font-size: 24pt; }
.contents ol { font-size: 12pt; line-height: 2; padding-left: 1.6em; }
`;

async function guidePdf(browser, base, lang) {
  const t = JSON.parse(fs.readFileSync(path.join(root, 'src', 'i18n', `${lang}.json`), 'utf8'));
  const p = t.pdf;
  const chapters = t.guide;
  const page = await browser.newPage();
  const parts = [];
  for (const [i, ch] of chapters.entries()) {
    const url = `${base}/${lang}/guide/${ch.slug ? ch.slug + '/' : ''}`;
    const res = await page.goto(url);
    if (!res || !res.ok()) throw new Error(`${url}: ${res && res.status()}`);
    let html = await page.$eval('article.doc', (a) => {
      a.querySelectorAll('.pager').forEach((x) => x.remove());
      return a.innerHTML;
    });
    const key = ch.slug || 'start';
    html = html
      // The page title becomes a numbered chapter title.
      .replace(/<h1>[\s\S]*?<\/h1>/, `<h1 id="ch-${key}"><small>${esc(p.chapter)} ${i + 1}</small>${esc(ch.title)}</h1>`)
      // Headings get ids unique within the whole PDF.
      .replace(/<h2 id="([^"]+)"/g, `<h2 id="ch-${key}--$1"`)
      // A screenshot opens in a new tab on the site; in print it is just a picture.
      .replace(/<a href="\/assets\/shots\/[^"]+" target="_blank" rel="noopener">(<img[^>]+>)<\/a>/g, '$1')
      .replace(/ loading="lazy"/g, '')
      // Links to other guide pages jump inside the PDF; the rest go to the website.
      .replace(new RegExp(`href="/${lang}/guide/([a-z0-9-]*)/?(?:#([^"]*))?"`, 'g'), (all, slug, anchor) =>
        `href="#ch-${slug || 'start'}${anchor ? '--' + anchor : ''}"`)
      .replace(/href="#(?!ch-)([^"]+)"/g, `href="#ch-${key}--$1"`)
      .replace(/href="\/(?!\/)([^"]*)"/g, `href="${config.siteUrl}/$1"`);
    parts.push(`<section class="chapter doc">${html}</section>`);
  }

  const date = new Intl.DateTimeFormat(lang === 'ru' ? 'ru-RU' : 'en-GB', { year: 'numeric', month: 'long' }).format(new Date());
  const cover = `<section class="cover">
  <div class="brand">NordLabAI ${esc(config.version)}</div>
  <div><h1>${esc(p.title)}</h1><p class="sub">${esc(p.subtitle)}</p></div>
  <figure class="shot"><img src="/assets/shots/${fs.existsSync(path.join(root, 'src/assets/shots', lang, 'app-chat.png')) ? lang : 'en'}/app-chat.png" alt=""></figure>
  <div class="meta">${esc(p.version)} ${esc(config.version)} · ${esc(date)} · ${esc(config.siteUrl.replace(/^https?:\/\//, ''))} · ${esc(config.supportEmail)}</div>
</section>`;
  const contents = `<section class="contents"><h1>${esc(p.contents)}</h1><ol>${chapters
    .map((ch) => `<li><a href="#ch-${ch.slug || 'start'}">${esc(ch.title)}</a></li>`).join('')}</ol>
  <p class="small">${esc(p.online).replace('{url}', `<a href="${config.siteUrl}/${lang}/guide/">${esc(config.siteUrl.replace(/^https?:\/\//, ''))}/${lang}/guide</a>`)}</p></section>`;

  const doc = `<!doctype html><html lang="${lang}"><head><meta charset="utf-8"><title>${esc(p.title)} · NordLabAI ${esc(config.version)}</title>
<link rel="stylesheet" href="/assets/site.css"><style>${PRINT_CSS}</style></head>
<body>${cover}${contents}${parts.join('\n')}</body></html>`;
  const tmp = path.join(root, 'dist', lang, '_guide-print.html');
  fs.writeFileSync(tmp, doc);
  await page.goto(`${base}/${lang}/_guide-print.html`, { waitUntil: 'load' });
  // Screenshots: at most 1800 px wide and JPEG, so the PDF stays small enough to download.
  await page.evaluate(async () => {
    const imgs = [...document.images];
    await Promise.all(imgs.map((im) => (im.complete ? null : new Promise((r) => { im.onload = im.onerror = r; }))));
    for (const im of imgs) {
      if (!im.naturalWidth) continue;
      const w = Math.min(im.naturalWidth, 1800);
      const h = Math.round(im.naturalHeight * (w / im.naturalWidth));
      const c = document.createElement('canvas');
      c.width = w; c.height = h;
      const g = c.getContext('2d');
      g.fillStyle = '#fff'; g.fillRect(0, 0, w, h);
      g.drawImage(im, 0, 0, w, h);
      im.src = c.toDataURL('image/jpeg', 0.86);
      await im.decode();
    }
  });
  fs.mkdirSync(outDir, { recursive: true });
  const file = path.join(outDir, `NordLabAI-Guide-${lang}.pdf`);
  await page.pdf({
    path: file, format: 'A4', printBackground: true, preferCSSPageSize: true, outline: true, tagged: true,
    displayHeaderFooter: true,
    headerTemplate: '<span></span>',
    footerTemplate: `<div style="font:8px Inter,Arial,sans-serif;color:#888;width:100%;padding:0 15mm;display:flex;justify-content:space-between">
      <span>NordLabAI ${esc(config.version)} · ${esc(p.title)}</span><span><span class="pageNumber"></span> / <span class="totalPages"></span></span></div>`,
  });
  fs.rmSync(tmp);
  await page.close();
  return file;
}

const { chromium } = loadPlaywright();
build();
const port = 8700 + Math.floor(Math.random() * 200);
const server = await new Promise((resolve) => { const s = serve(port, () => resolve(s)); });
const browser = await chromium.launch();
try {
  for (const lang of config.languages) {
    const file = await guidePdf(browser, `http://127.0.0.1:${port}`, lang);
    console.log(`${path.relative(root, file)}  ${(fs.statSync(file).size / 1048576).toFixed(1)} MB`);
  }
} finally {
  await browser.close();
  server.close();
}
build();
