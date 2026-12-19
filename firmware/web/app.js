// Shared helpers for the BC-250 pages. PIN (if set on the Pico) is asked once and kept in this browser.
function pin() { try { return localStorage.getItem('pin') || ''; } catch (e) { return ''; } }
function setPin(p) { try { p ? localStorage.setItem('pin', p) : localStorage.removeItem('pin'); } catch (e) {} }

// fetch with the PIN header; on 403 ask for the PIN once and retry
async function api(path, opts) {
  opts = opts || {};
  for (let k = 0; k < 2; k++) {
    const h = Object.assign({ 'X-PIN': pin() }, opts.headers || {});
    const r = await fetch(path, Object.assign({}, opts, { headers: h }));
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
async function getJson(path, ms) {
  const ctl = new AbortController(), timer = setTimeout(() => ctl.abort(), ms || 4000);
  try { return await (await fetch(path, { cache: 'no-store', signal: ctl.signal })).json(); }
  finally { clearTimeout(timer); }
}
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
const WIFI_MODES = { 1: 'Only while the console is off', 2: 'Only when I turn it on', 0: 'Always', 3: 'Never' };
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

// v12.3: light / dark switch in the top right corner of every page. Follows the phone's setting until it is used;
// switching back to what the phone uses makes it follow the phone again. Kept in this browser (read in each <head>).
(function () {
  const root = document.documentElement, sys = matchMedia('(prefers-color-scheme: dark)');
  const dark = () => root.dataset.theme ? root.dataset.theme === 'dark' : sys.matches;
  const b = document.createElement('button');
  b.id = 'theme';
  b.type = 'button';
  function draw() {
    const d = dark();
    b.title = d ? 'Light theme' : 'Dark theme';
    b.setAttribute('aria-label', 'Switch to the ' + b.title.toLowerCase());
    b.innerHTML = '<svg viewBox="0 0 24 24" aria-hidden="true">' + (d
      ? '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/>'
      : '<path d="M20 14.5A8.5 8.5 0 0 1 9.5 4 8.5 8.5 0 1 0 20 14.5z"/>') + '</svg>';
  }
  b.onclick = function () {
    const want = dark() ? 'light' : 'dark', own = (want === 'dark') !== sys.matches;
    if (own) root.dataset.theme = want; else delete root.dataset.theme;
    try { own ? localStorage.setItem('theme', want) : localStorage.removeItem('theme'); } catch (e) {}
    draw();
  };
  sys.addEventListener('change', draw);
  draw();
  document.querySelector('main').prepend(b);
})();
