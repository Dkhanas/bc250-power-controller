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
function bars(rssi) {   // dBm -> ▂▄▆█ (empty bars as ▁)
  const n = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : rssi >= -85 ? 1 : 0;
  return '▂▄▆█'.split('').map((c, i) => i < n ? c : '▁').join('');
}
function signalWord(rssi) { return rssi >= -55 ? 'excellent' : rssi >= -65 ? 'good' : rssi >= -75 ? 'fair' : rssi >= -85 ? 'weak' : 'very weak'; }
function duration(s) {
  s = Math.floor(s);
  const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
  return d ? d + ' d ' + h + ' h' : h ? h + ' h ' + m + ' min' : m ? m + ' min' : s + ' s';
}
