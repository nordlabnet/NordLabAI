// NordLabAI website: buying, the thank-you page, the account page and offline activation.
// Talks to the license server (server/license) whose address is in <meta name="nl-api">.
(function () {
  'use strict';
  var T = window.NL_T || {};
  var LANG = window.NL_LANG || 'en';
  var API = (document.querySelector('meta[name="nl-api"]') || {}).content || '';
  API = API.replace(/\/$/, '');

  function $(sel, root) { return (root || document).querySelector(sel); }
  function $$(sel, root) { return Array.prototype.slice.call((root || document).querySelectorAll(sel)); }
  function fmt(s, vars) { return String(s || '').replace(/\{(\w+)\}/g, function (_, k) { return vars && vars[k] != null ? vars[k] : ''; }); }
  function say(el, text, kind) { if (!el) return; el.textContent = text || ''; el.className = 'msg' + (kind ? ' ' + kind : ''); }
  function esc(s) { return String(s).replace(/[&<>"]/g, function (c) { return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]; }); }

  function call(method, path, body) {
    return fetch(API + path, {
      method: method,
      headers: body ? { 'content-type': 'application/json' } : {},
      body: body ? JSON.stringify(body) : undefined,
    }).then(function (r) {
      return r.json().catch(function () { return {}; }).then(function (data) { data._status = r.status; return data; });
    });
  }

  function errorText(data) {
    if (!data) return T.netError;
    switch (data.error) {
      case 'not_configured': return T.notConfigured;
      case 'unknown_key': return T.unknownKey;
      case 'bad_key': return T.badKey;
      case 'revoked': return T.revoked;
      case 'no_seats': return T.noSeats;
      case 'bad_request': return data.message || T.netError;
      default: return data.message || T.netError;
    }
  }

  function normalizeKey(v) { return String(v || '').trim().toUpperCase().replace(/\s+/g, ''); }

  function copyButton(btn, text) {
    btn.addEventListener('click', function () {
      var done = function () { btn.textContent = T.copied; setTimeout(function () { btn.textContent = T.copy; }, 1800); };
      if (navigator.clipboard) navigator.clipboard.writeText(text()).then(done, done); else done();
    });
  }

  // --- mobile menu ----------------------------------------------------------------------
  var menu = $('.menu-btn');
  if (menu) menu.addEventListener('click', function () {
    var nav = $('#nav');
    var open = nav.classList.toggle('open');
    menu.setAttribute('aria-expanded', open ? 'true' : 'false');
  });

  // --- pricing: Stripe Checkout ----------------------------------------------------------
  $$('[data-buy]').forEach(function (btn) {
    btn.addEventListener('click', function () {
      var plan = btn.closest('.plan');
      var msg = $('.msg', plan);
      var seatsInput = $('input[name=seats]', plan);
      var body = { edition: btn.getAttribute('data-buy'), lang: LANG };
      if (seatsInput) body.seats = Math.max(Number(seatsInput.min) || 1, Number(seatsInput.value) || 0);
      btn.disabled = true;
      say(msg, T.working);
      call('POST', '/v1/checkout', body).then(function (data) {
        if (data.ok && data.url) { location.href = data.url; return; }
        btn.disabled = false;
        say(msg, errorText(data), 'err');
      }, function () { btn.disabled = false; say(msg, T.netError, 'err'); });
    });
  });
  $$('.plan input[name=seats]').forEach(function (input) {
    var plan = input.closest('.plan');
    var total = $('[data-total]', plan);
    var each = Number(input.getAttribute('data-each'));
    var cur = input.getAttribute('data-currency') || 'EUR';
    function update() {
      var n = Math.max(Number(input.min) || 1, Math.floor(Number(input.value) || 0));
      if (total) total.textContent = new Intl.NumberFormat(document.documentElement.lang, { style: 'currency', currency: cur, maximumFractionDigits: 0 }).format(n * each);
    }
    input.addEventListener('input', update);
    update();
  });

  // --- thank-you page: show the key --------------------------------------------------------
  var thanks = $('#order');
  if (thanks) {
    var session = new URLSearchParams(location.search).get('session_id');
    var tries = 0;
    var poll = function () {
      if (!session) { say($('.msg', thanks), T.orderMissing, 'err'); return; }
      call('GET', '/v1/order?session_id=' + encodeURIComponent(session)).then(function (data) {
        if (data.ok) {
          $('[data-key]', thanks).textContent = data.key;
          $('[data-edition]', thanks).textContent = (T.edition || {})[data.edition] || data.edition;
          $('[data-seats]', thanks).textContent = data.seats;
          $('[data-email]', thanks).textContent = data.email || '';
          $('.order-ok', thanks).hidden = false;
          $('.order-wait', thanks).hidden = true;
          copyButton($('[data-copy]', thanks), function () { return data.key; });
          return;
        }
        if (data.error === 'pending' && tries++ < 40) { say($('.msg', thanks), T.orderPending); setTimeout(poll, 3000); return; }
        say($('.msg', thanks), data.error === 'pending' ? T.orderPending : T.orderMissing, 'err');
      }, function () { say($('.msg', thanks), T.netError, 'err'); });
    };
    poll();
  }

  // --- account: seats of a key -------------------------------------------------------------
  var account = $('#account');
  if (account) {
    var form = $('form', account);
    var out = $('.seats-out', account);
    var msg = $('.msg', account);
    var keyInput = $('input[name=key]', account);
    var fromUrl = new URLSearchParams(location.hash.slice(1)).get('key');
    if (fromUrl) keyInput.value = fromUrl;
    var load = function () {
      var key = normalizeKey(keyInput.value);
      if (!/^NLAI(-?[0-9A-Z]{4}){4}$/.test(key)) { say(msg, T.badKey, 'err'); return; }
      say(msg, T.working);
      call('POST', '/v1/seats', { key: key }).then(function (data) {
        if (!data.ok) { out.innerHTML = ''; say(msg, errorText(data), 'err'); return; }
        say(msg, data.status === 'active' ? '' : T.revoked, data.status === 'active' ? '' : 'err');
        var html = '<p><b>NordLabAI ' + esc((T.edition || {})[data.edition] || data.edition) + '</b> · ' + esc(data.key) + '<br>' +
          esc(fmt(T.seatsOf, { used: data.machines.length, seats: data.seats })) + '</p>';
        if (!data.machines.length) html += '<p class="small">' + esc(T.noMachines) + '</p>';
        html += '<ul class="machines">' + data.machines.map(function (m) {
          var d = function (iso) { return iso ? new Date(iso).toLocaleDateString(document.documentElement.lang) : '—'; };
          return '<li><div><b>' + esc(m.machine || '—') + '</b><small>' + esc(T.activated) + ' ' + d(m.created) + ' · ' + esc(T.lastSeen) + ' ' + d(m.lastSeen) +
            '</small></div><button class="btn btn--ghost btn--sm" data-release="' + esc(m.id) + '" data-name="' + esc(m.machine || '') + '">' + esc(T.release) + '</button></li>';
        }).join('') + '</ul>';
        out.innerHTML = html;
        $$('[data-release]', out).forEach(function (b) {
          b.addEventListener('click', function () {
            if (!confirm(fmt(T.releaseAsk, { name: b.getAttribute('data-name') }))) return;
            b.disabled = true;
            call('POST', '/v1/seats/release', { key: key, id: b.getAttribute('data-release') }).then(function (r) {
              if (r.ok) { load(); setTimeout(function () { say(msg, T.released, 'ok'); }, 400); } else { b.disabled = false; say(msg, errorText(r), 'err'); }
            }, function () { b.disabled = false; say(msg, T.netError, 'err'); });
          });
        });
      }, function () { say(msg, T.netError, 'err'); });
    };
    form.addEventListener('submit', function (e) { e.preventDefault(); load(); });
    if (fromUrl) load();
  }

  // --- offline activation --------------------------------------------------------------------
  var offline = $('#offline');
  if (offline) {
    var oform = $('form', offline);
    var omsg = $('.msg', offline);
    var result = $('.offline-result', offline);
    var text = $('textarea[name=license]', offline);
    copyButton($('[data-copy]', offline), function () { return text.value; });
    oform.addEventListener('submit', function (e) {
      e.preventDefault();
      var code = $('textarea[name=code]', offline).value.replace(/\s+/g, '');
      if (code.length < 20) { say(omsg, T.badCode, 'err'); return; }
      say(omsg, T.working);
      call('POST', '/v1/offline', { code: code }).then(function (data) {
        if (!data.ok) { result.hidden = true; say(omsg, data.error === 'bad_request' ? T.badCode : errorText(data), 'err'); return; }
        say(omsg, '');
        text.value = JSON.stringify(data.license);
        result.hidden = false;
      }, function () { say(omsg, T.netError, 'err'); });
    });
  }
})();
