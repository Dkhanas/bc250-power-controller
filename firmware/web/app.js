// Shared helpers for the BC-250 pages. PIN (if set on the Pico) is asked once and kept in this browser.
function pin() { try { return localStorage.getItem('pin') || ''; } catch (e) { return ''; } }
function setPin(p) { try { p ? localStorage.setItem('pin', p) : localStorage.removeItem('pin'); } catch (e) {} }

// v12.6: console off = the Pico serves this page, console on = SteamOS does (the Pico's Wi-Fi is off then). An open page
// goes on with whichever answers: base = its address ('' = where the page came from), hosts = both, told by /api/status.
let base = '', hosts = [];
try { hosts = JSON.parse(localStorage.getItem('hosts') || '[]'); } catch (e) {}
function learnHosts(j) {
  if (!j || !Array.isArray(j.hosts)) return;
  const h = j.hosts.filter(x => /^\d+(\.\d+){3}$/.test(x));
  if (!h.length || h.join() === hosts.join()) return;
  hosts = h;
  try { localStorage.setItem('hosts', JSON.stringify(h)); } catch (e) {}
}
const bases = () => [...new Set([base, '', ...hosts.filter(h => h !== location.hostname).map(h => 'http://' + h)])];

// fetch with the PIN header; on 403 ask for the PIN once and retry
async function api(path, opts) {
  opts = opts || {};
  for (let k = 0, moved = false; k < 2; k++) {
    const h = Object.assign({ 'X-PIN': pin() }, opts.headers || {});
    let r;
    try { r = await fetch(base + path, Object.assign({}, opts, { headers: h })); }
    catch (e) {
      if (moved || (opts.signal && opts.signal.aborted)) throw e;
      moved = true;
      await getJson('/api/status');   // finds out who answers now
      if (opts.method === 'POST') throw e;   // it may have arrived: never do it twice
      k--;
      continue;
    }
    if (r.status === 403 && k === 0) { setPin(prompt('PIN') || ''); continue; }
    return r;
  }
}
function post(path, form) {
  const o = { method: 'POST' };
  if (form) {
    o.headers = { 'Content-Type': 'application/x-www-form-urlencoded' };
    o.body = new URLSearchParams(form).toString();
  }
  return api(path, o);
}
// v12.5.2: GET with a time limit. Without it, requests sent while the Pico's Wi-Fi is off hang for minutes and use up the
// browser's connections, so the page stayed "Not reachable" after the Pico was back, until it was reloaded.
// v12.6: no answer within 1.2 s (or an error): the other addresses are asked too, the first one to answer is used from then on.
function getJson(path, ms) {
  const list = bases(), ctls = [];
  return new Promise((ok, fail) => {
    let left = list.length, over = false, spread = null;
    function end() { over = true; clearTimeout(spread); ctls.forEach(c => c.abort()); }
    async function ask(b) {
      const ctl = new AbortController(), timer = setTimeout(() => ctl.abort(), ms || 4000);
      ctls.push(ctl);
      try {
        const r = await fetch(b + path, { cache: 'no-store', signal: ctl.signal });
        if (!r.ok) throw new Error(r.status);
        const j = await r.json();
        if (over) return;
        end();
        base = b;
        learnHosts(j);
        ok(j);
      } catch (e) {
        if (over) return;
        if (--left === 0) { end(); fail(e); } else others();
      } finally { clearTimeout(timer); }
    }
    function others() { if (spread) { clearTimeout(spread); spread = null; list.slice(1).forEach(ask); } }
    if (list.length > 1) spread = setTimeout(others, 1200);
    ask(list[0]);
  });
}
// opened by address (not as bc250.local) and that address is gone: links go to the one that answers
document.addEventListener('click', e => {
  const a = e.target.closest && e.target.closest('a[href^="/"]');
  if (a && base && /^[\d.]+$/.test(location.hostname)) { e.preventDefault(); location.href = base + a.getAttribute('href'); }
});
function esc(s) { return String(s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c])); }
function $(id) { return document.getElementById(id); }

// ---- settings pages (v11: one page per section)
async function loadSettings(msgId) {
  const r = await api('/api/settings');
  if (!r || !r.ok) { if (msgId) $(msgId).textContent = 'Could not load settings' + (r ? ' (' + r.status + ')' : ''); return null; }
  return r.json();
}
async function saveSettings(form, btnId, msgId) {
  $(btnId).disabled = true;
  $(msgId).className = 'mut';
  $(msgId).textContent = 'Saving…';
  const r = await post('/api/settings', form);
  $(btnId).disabled = false;
  if (r && r.ok) {
    const j = await r.json();
    $(msgId).className = 'ok';
    $(msgId).textContent = j.msg;
    return true;
  }
  $(msgId).className = 'bad';
  $(msgId).textContent = 'Failed' + (r ? ' (' + r.status + ')' : '');
  return false;
}
const WIFI_MODES = { 1: 'Automatic', 2: 'Only when I turn it on', 0: 'Always', 3: 'Off' };
function minutesText(m) {
  m = +m;
  if (!m) return 'Never';
  return m % 60 ? m + ' min' : (m / 60) + (m === 60 ? ' hour' : ' hours');
}

// ---- v11: unsaved changes - warn before leaving a page with edits that weren't saved
let dirty = false;
function trackDirty(ids) {
  ids.forEach(id => { const e = $(id); if (e) e.addEventListener('input', () => { dirty = true; }); });
  window.addEventListener('beforeunload', e => { if (dirty) { e.preventDefault(); e.returnValue = ''; } });
}
function markClean() { dirty = false; }
// small "Saved ✓" next to a control that saves by itself
async function saveNow(form, msgId) {
  $(msgId).className = 'mut';
  $(msgId).textContent = 'Saving…';
  const r = await post('/api/settings', form);
  let j = {};
  try { j = r ? await r.json() : {}; } catch (e) {}
  $(msgId).className = r && r.ok ? 'ok' : 'bad';
  $(msgId).textContent = r && r.ok ? 'Saved ✓' : (j.msg || 'Failed' + (r ? ' (' + r.status + ')' : ''));
  return r && r.ok;
}
// Signal strength as four little bars, the same icon on every page
function signal(rssi) {
  const n = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
  let t = '<svg class="sig" viewBox="0 0 16 12" role="img" aria-label="signal ' + n + ' of 4">';
  for (let i = 0; i < 4; i++) t += '<rect x="' + i * 4 + '" y="' + (9 - i * 3) + '" width="3" height="' + (3 + i * 3) + '" rx="1"' + (i < n ? '' : ' opacity=".3"') + '/>';
  return t + '</svg>';
}
function signalWord(rssi) { return rssi >= -55 ? 'excellent' : rssi >= -65 ? 'good' : rssi >= -75 ? 'fair' : rssi >= -85 ? 'weak' : 'very weak'; }
function duration(s) {
  s = Math.floor(s);
  const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
  return d ? d + ' d ' + h + ' h' : h ? h + ' h ' + m + ' min' : m ? m + ' min' : s + ' s';
}

// v12.3: theme button in the top right corner of every page. v12.6: opens a list: System (follows the phone), Light, Dark.
// Kept in this browser (read in each <head>); nothing saved = System.
(function () {
  const root = document.documentElement;
  const ICON = {
    system: '<rect x="3" y="4" width="18" height="12" rx="2"/><path d="M8 20h8M12 16v4"/>',
    light: '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/>',
    dark: '<path d="M20 14.5A8.5 8.5 0 0 1 9.5 4 8.5 8.5 0 1 0 20 14.5z"/>'
  };
  const NAME = { system: 'System', light: 'Light', dark: 'Dark' };
  const svg = t => '<svg viewBox="0 0 24 24" aria-hidden="true">' + ICON[t] + '</svg>';
  const now = () => NAME[root.dataset.theme] ? root.dataset.theme : 'system';
  const box = document.createElement('div');
  box.id = 'theme';
  box.innerHTML = '<button type="button" id="themebtn" aria-haspopup="true" aria-controls="themes"></button><div id="themes" role="group" aria-label="Theme"></div>';
  document.querySelector('main').prepend(box);
  const btn = $('themebtn'), list = $('themes');
  function draw(open) {
    const t = now();
    btn.innerHTML = svg(t);
    btn.title = 'Theme: ' + NAME[t];
    btn.setAttribute('aria-label', btn.title);
    btn.setAttribute('aria-expanded', !!open);
    list.style.display = open ? 'block' : 'none';
    list.innerHTML = Object.keys(NAME).map(k => '<button type="button" data-t="' + k + '" aria-pressed="' + (k === t) + '">' + svg(k) + NAME[k] + '</button>').join('');
  }
  const isOpen = () => list.style.display === 'block';
  btn.onclick = () => draw(!isOpen());
  list.onclick = e => {
    const b = e.target.closest('[data-t]');
    if (!b) return;
    const t = b.dataset.t;
    if (t === 'system') delete root.dataset.theme; else root.dataset.theme = t;
    try { t === 'system' ? localStorage.removeItem('theme') : localStorage.setItem('theme', t); } catch (e) {}
    draw(false);
    btn.focus();
  };
  document.addEventListener('click', e => { if (isOpen() && !e.composedPath().includes(box)) draw(false); });
  box.addEventListener('keydown', e => { if (e.key === 'Escape' && isOpen()) { draw(false); btn.focus(); } });
  draw(false);
})();
