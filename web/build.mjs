// NordLabAI website: a dependency-free static site generator.
//
//   node build.mjs            build into dist/
//   node build.mjs --serve    build, then serve dist/ on http://127.0.0.1:8080
//
// Sources:
//   site.config.json          prices, download link, license server address, languages
//   src/layout.html           the page frame (header, footer)
//   src/i18n/<lang>.json      interface strings and the guide's table of contents
//   src/pages/<lang>/**.html  pages: front matter (--- key: value ---) + HTML body
//   src/assets/**             CSS, JS, images, screenshots (copied as they are)
//
// Tokens inside pages and the layout:
//   {{L}}                     language prefix, e.g. /ru
//   {{t:key}}                 string from src/i18n/<lang>.json
//   {{cfg:key.sub}}           value from site.config.json
//   {{price:solo}}            formatted price for the page language
//   {{shot:name|caption}}     screenshot figure: src/assets/shots/<lang>/<name>.png, else
//                             the shot of another language, else a placeholder
//   {{guide-nav}}             the guide's table of contents with the current page marked
//   {{guide-pager}}           previous / next links inside the guide
//
// The guide as PDF (EN and RU, with screenshots) is made from the same pages: node pdf.mjs
//
// Missing screenshots are listed in dist/shots-missing.txt.

import fs from 'node:fs';
import path from 'node:path';
import http from 'node:http';
import { fileURLToPath } from 'node:url';

const root = path.dirname(fileURLToPath(import.meta.url));
const src = path.join(root, 'src');
const dist = path.join(root, 'dist');
const config = JSON.parse(fs.readFileSync(path.join(root, 'site.config.json'), 'utf8'));
// For local testing: LICENSE_SERVER=http://127.0.0.1:8787 node build.mjs --serve
if (process.env.LICENSE_SERVER) config.licenseServer = process.env.LICENSE_SERVER;
const layout = fs.readFileSync(path.join(src, 'layout.html'), 'utf8');

function walk(dir) {
  if (!fs.existsSync(dir)) return [];
  return fs.readdirSync(dir, { withFileTypes: true }).flatMap((e) => {
    const p = path.join(dir, e.name);
    return e.isDirectory() ? walk(p) : [p];
  });
}

function parsePage(text) {
  const meta = {};
  let body = text;
  const m = /^---\r?\n([\s\S]*?)\r?\n---\r?\n/.exec(text);
  if (m) {
    for (const line of m[1].split(/\r?\n/)) {
      const i = line.indexOf(':');
      if (i > 0) meta[line.slice(0, i).trim()] = line.slice(i + 1).trim();
    }
    body = text.slice(m[0].length);
  }
  return { meta, body };
}

function get(obj, dotted) {
  return dotted.split('.').reduce((o, k) => (o == null ? undefined : o[k]), obj);
}

function esc(s) {
  return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}

function formatPrice(lang, amount) {
  const locale = { ru: 'ru-RU', en: 'en-IE', de: 'de-DE', es: 'es-ES' }[lang] || 'en-IE';
  return new Intl.NumberFormat(locale, {
    style: 'currency', currency: config.prices.currency, maximumFractionDigits: 0,
  }).format(amount);
}

const missingShots = new Set();

function shotFigure(lang, spec, t) {
  const [name, caption = ''] = spec.split('|');
  const langs = [lang, ...config.languages.filter((l) => l !== lang)];
  for (const l of langs) {
    for (const ext of ['png', 'jpg', 'webp']) {
      const file = path.join(src, 'assets', 'shots', l, `${name}.${ext}`);
      if (fs.existsSync(file)) {
        if (l !== lang) missingShots.add(`${lang}/${name} (uses ${l})`);
        return `<figure class="shot"><a href="/assets/shots/${l}/${name}.${ext}" target="_blank" rel="noopener">` +
          `<img src="/assets/shots/${l}/${name}.${ext}" alt="${esc(caption)}" loading="lazy"></a>` +
          (caption ? `<figcaption>${caption}</figcaption>` : '') + '</figure>';
      }
    }
  }
  missingShots.add(`${lang}/${name}`);
  return `<figure class="shot shot--missing"><div class="shot-ph"><span>${esc(t.shotSoon || 'Screenshot')}</span>` +
    `<code>${esc(name)}</code></div>${caption ? `<figcaption>${caption}</figcaption>` : ''}</figure>`;
}

function guideNav(t, lang, current) {
  const items = t.guide || [];
  let html = '<nav class="guide-nav" aria-label="Guide"><ol>';
  for (const item of items) {
    const href = `/${lang}/guide/${item.slug ? item.slug + '/' : ''}`;
    const on = item.slug === current ? ' class="on" aria-current="page"' : '';
    html += `<li><a href="${href}"${on}>${esc(item.title)}</a></li>`;
  }
  return html + '</ol></nav>';
}

function guidePager(t, lang, current) {
  const items = t.guide || [];
  const i = items.findIndex((x) => x.slug === current);
  if (i < 0) return '';
  const link = (item, cls, label) => item
    ? `<a class="${cls}" href="/${lang}/guide/${item.slug ? item.slug + '/' : ''}"><small>${esc(label)}</small>${esc(item.title)}</a>`
    : '<span></span>';
  return `<div class="pager">${link(items[i - 1], 'prev', t.prev)}${link(items[i + 1], 'next', t.next)}</div>`;
}

// Small Markdown subset for legal texts: headings, paragraphs, lists, bold, italics, code.
function markdown(text) {
  const inline = (x) => esc(x).replace(/\*\*(.+?)\*\*/g, '<b>$1</b>').replace(/\*(.+?)\*/g, '<i>$1</i>').replace(/`(.+?)`/g, '<code>$1</code>');
  const out = [];
  let para = [];
  let list = null;
  const flush = () => {
    if (para.length) out.push(`<p>${inline(para.join(' '))}</p>`);
    para = [];
    if (list) out.push(`<${list.tag}>${list.items.map((i) => `<li>${inline(i)}</li>`).join('')}</${list.tag}>`);
    list = null;
  };
  for (const line of text.split(/\r?\n/)) {
    let m;
    if ((m = /^(#{1,3}) (.*)/.exec(line))) { flush(); out.push(`<h${m[1].length}>${inline(m[2])}</h${m[1].length}>`); }
    else if ((m = /^(- |\d+\. )(.*)/.exec(line))) {
      const tag = m[1] === '- ' ? 'ul' : 'ol';
      if (para.length || (list && list.tag !== tag)) flush();
      if (!list) list = { tag, items: [] };
      list.items.push(m[2]);
    } else if (!line.trim()) flush();
    else if (list) list.items[list.items.length - 1] += ' ' + line.trim();
    else para.push(line.trim());
  }
  flush();
  return out.join('\n');
}

function render(text, ctx) {
  const { lang, t, slug, pagePath } = ctx;
  return text.replace(/\{\{([^{}]+)\}\}/g, (all, token) => {
    token = token.trim();
    if (token === 'L') return `/${lang}`;
    if (token === 'lang') return lang;
    if (token === 'path') return pagePath;
    if (token === 'guide-nav') return guideNav(t, lang, slug);
    if (token === 'guide-pager') return guidePager(t, lang, slug);
    if (token === 'year') return String(new Date().getFullYear());
    if (token.startsWith('t:')) {
      const v = get(t, token.slice(2));
      if (v === undefined) throw new Error(`${lang}: missing string ${token}`);
      return v;
    }
    if (token.startsWith('cfg:')) {
      const v = get(config, token.slice(4));
      if (v === undefined) throw new Error(`missing config ${token}`);
      return esc(v);
    }
    if (token.startsWith('tjson:')) return JSON.stringify(get(t, token.slice(6))).replace(/</g, '\\u003c');
    if (token.startsWith('md:')) {
      // ../legal/EULA.md inside the repository; legal/EULA.md next to the site when copied alone.
      const wanted = path.resolve(root, token.slice(3));
      const local = path.join(root, 'legal', path.basename(wanted));
      return markdown(fs.readFileSync(fs.existsSync(wanted) ? wanted : local, 'utf8'));
    }
    if (token.startsWith('price:')) return formatPrice(lang, config.prices[token.slice(6)]);
    if (token.startsWith('shot:')) return shotFigure(lang, token.slice(5), t);
    return all;
  });
}

function copyDir(from, to) {
  for (const file of walk(from)) {
    const target = path.join(to, path.relative(from, file));
    fs.mkdirSync(path.dirname(target), { recursive: true });
    fs.copyFileSync(file, target);
  }
}

export function build() {
  fs.rmSync(dist, { recursive: true, force: true });
  fs.mkdirSync(dist, { recursive: true });
  copyDir(path.join(src, 'assets'), path.join(dist, 'assets'));
  missingShots.clear();
  let count = 0;

  for (const lang of config.languages) {
    const t = JSON.parse(fs.readFileSync(path.join(src, 'i18n', `${lang}.json`), 'utf8'));
    const pagesDir = path.join(src, 'pages', lang);
    for (const file of walk(pagesDir).filter((f) => f.endsWith('.html'))) {
      const rel = path.relative(pagesDir, file).replace(/\\/g, '/').replace(/\.html$/, '');
      const { meta, body } = parsePage(fs.readFileSync(file, 'utf8'));
      // index -> /lang/, guide/index -> /lang/guide/, pricing -> /lang/pricing/, 404 -> /lang/404.html
      const route = rel === 'index' ? '' : rel.endsWith('/index') ? rel.slice(0, -6) + '/' : rel === '404' ? '404.html' : rel + '/';
      const pagePath = `/${lang}/${route}`;
      const slug = rel.startsWith('guide/') ? rel.slice(6).replace(/\/?index$/, '') : rel === 'guide/index' ? '' : null;
      const ctx = { lang, t, slug, pagePath };
      if (slug !== null) meta.nav = meta.nav || 'guide';
      const pageBody = slug === null ? body
        : `<div class="wrap guide" style="padding-top:40px">{{guide-nav}}<article class="doc">${body}{{guide-pager}}</article></div>`;
      const others = config.languages.filter((l) => l !== lang)
        .filter((l) => fs.existsSync(path.join(src, 'pages', l, rel + '.html')))
        .map((l) => `<a href="/${l}/${route}" hreflang="${l}" lang="${l}">${l.toUpperCase()}</a>`).join('');
      const alternates = config.languages
        .filter((l) => fs.existsSync(path.join(src, 'pages', l, rel + '.html')))
        .map((l) => `<link rel="alternate" hreflang="${l}" href="${config.siteUrl}/${l}/${route}">`).join('\n  ');
      let html = layout
        .replace('{{title}}', () => esc(meta.title ? `${meta.title} · NordLabAI` : 'NordLabAI'))
        .replace('{{description}}', () => esc(meta.description || t.metaDescription))
        .replace('{{nav-' + (meta.nav || 'none') + '}}', 'on')
        .replace(/\{\{nav-[a-z]+\}\}/g, '')
        .replace('{{body-class}}', meta.bodyClass || '')
        .replace('{{lang-links}}', () => others)
        .replace('{{alternates}}', () => alternates)
        .replace('{{api}}', () => esc(config.licenseServer));
      const content = render(pageBody, ctx).replace(/<h2>([\s\S]*?)<\/h2>/g, (all, inner) => {
        const id = inner.replace(/<[^>]+>/g, '').toLowerCase().replace(/[^\p{L}\p{N}]+/gu, '-').replace(/^-|-$/g, '');
        return `<h2 id="${id}">${inner}</h2>`;
      });
      html = render(html, ctx).replace('{{content}}', () => content);
      const out = route.endsWith('.html') ? path.join(dist, lang, route) : path.join(dist, lang, route, 'index.html');
      fs.mkdirSync(path.dirname(out), { recursive: true });
      fs.writeFileSync(out, html);
      count += 1;
    }
  }

  // The root: pick the visitor's language, default to the first in the list.
  const langs = JSON.stringify(config.languages);
  fs.writeFileSync(path.join(dist, 'index.html'), `<!doctype html><html><head><meta charset="utf-8">
<title>NordLabAI</title><meta name="robots" content="noindex">
<script>var l=${langs},n=(navigator.languages||[navigator.language||''])
.map(function(x){return String(x).slice(0,2).toLowerCase()}).filter(function(x){return l.indexOf(x)>=0})[0]||l[0];
location.replace('/'+n+'/'+location.search+location.hash);</script></head>
<body>${config.languages.map((l) => `<a href="/${l}/">${l.toUpperCase()}</a>`).join(' ')}</body></html>\n`);
  fs.copyFileSync(path.join(dist, config.languages[0], '404.html'), path.join(dist, '404.html'));
  // Short addresses Stripe and the add-on use: /thanks, /pricing, /activate, /account.
  const redirects = ['thanks', 'pricing', 'activate', 'account', 'download', 'guide']
    .map((p) => `/${p} /${config.languages[0]}/${p}/ 302`).join('\n');
  fs.writeFileSync(path.join(dist, '_redirects'), redirects + '\n');
  fs.writeFileSync(path.join(dist, 'shots-missing.txt'), [...missingShots].sort().join('\n') + '\n');
  return { count, missing: missingShots.size };
}

export function serve(port = 8080, onReady = () => console.log(`http://127.0.0.1:${port}/`)) {
  const types = { '.html': 'text/html; charset=utf-8', '.css': 'text/css', '.js': 'text/javascript', '.svg': 'image/svg+xml',
    '.png': 'image/png', '.jpg': 'image/jpeg', '.webp': 'image/webp', '.ico': 'image/x-icon', '.txt': 'text/plain; charset=utf-8',
    '.mp4': 'video/mp4' };
  return http.createServer((req, res) => {
    let p = decodeURIComponent(new URL(req.url, 'http://x').pathname);
    let file = path.join(dist, p);
    if (!file.startsWith(dist)) { res.writeHead(403); res.end(); return; }
    if (fs.existsSync(file) && fs.statSync(file).isDirectory()) file = path.join(file, 'index.html');
    if (!fs.existsSync(file)) {
      const short = /^\/(thanks|pricing|activate|account|download|guide)\/?$/.exec(p);
      if (short) { res.writeHead(302, { location: `/${config.languages[0]}/${short[1]}/` + (new URL(req.url, 'http://x').search) }); res.end(); return; }
      res.writeHead(404, { 'content-type': types['.html'] });
      res.end(fs.readFileSync(path.join(dist, '404.html')));
      return;
    }
    res.writeHead(200, { 'content-type': types[path.extname(file)] || 'application/octet-stream' });
    fs.createReadStream(file).pipe(res);
  }).listen(port, '127.0.0.1', onReady);
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const { count, missing } = build();
  console.log(`built ${count} pages into dist/; screenshots still missing: ${missing} (dist/shots-missing.txt)`);
  if (process.argv.includes('--serve')) serve(Number(process.env.PORT) || 8080);
}
