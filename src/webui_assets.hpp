// Front-end assets for the web UI mode, embedded as string literals so the
// executable stays a single file.  Plain HTML/CSS/JS: the C++ side only exposes
// the /api/ endpoints.
#pragma once

namespace ipsaudio {

inline const char* kIndexHtml = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>IndexPSPAudioEditor</title><link rel="stylesheet" href="/app.css"></head>
<body>
<div id="shell">
  <header>
    <div class="brand"><span class="logo"></span><b>IndexPSP</b><i>Audio Editor</i></div>
    <nav><button class="tab on" data-tab="snd">PSPSND</button><button class="tab" data-tab="bgm">PSPBGM</button><button class="tab" data-tab="other">Other</button></nav><div id="otherBar" style="display:none"><button id="oFolder">Open folder…</button><button id="oFile">Open file…</button><button id="oExport">Export WAV…</button></div>
    <div class="grow"></div>
    <input id="q" class="search" placeholder="filter by name…" />
    <button id="btnOpen" class="pill">Open…</button>
    <button id="btnSave" class="pill accent">Save &amp; export…</button>
    <button id="btnFs" class="pill ghost" title="Fullscreen">⛶</button>
  </header>

  <section id="player">
    <button id="btnPlay" class="play">▶</button>
    <button id="btnStop" class="stop" title="Stop">■</button>
    <div class="clock"><span id="tNow">0:00.000</span><span class="sep">/</span><span id="tAll">0:00.000</span></div>
    <div id="bar" class="bar">
      <div id="barFill" class="fill"></div><div id="barAB" class="ab"></div>
      <div id="mA" class="mk a" hidden></div><div id="mB" class="mk b" hidden></div>
      <div id="knob" class="knob"></div>
    </div>
    <label class="chk"><input type="checkbox" id="loopOn" checked> Loop</label>
    <label class="chk"><input type="checkbox" id="abMode"> A/B pick</label>
  </section>

  <section id="main">
    <div id="listHead"></div>
    <div id="list" class="rows"></div>
    <aside id="side">
      <div class="card">
        <div class="label">Selection</div>
        <div id="selInfo" class="muted">nothing selected</div>
        <div class="label">Loop start / end</div>
        <div class="row2"><input id="loopA" placeholder="0:00.000"><input id="loopB" placeholder="0:00.000"></div>
        <button id="btnLoop" class="pill wide">Set loop points</button>
        <div class="row2"><input id="newRate" type="number" min="8000" max="48000" step="1000" value="44100">
        <span class="muted small">Hz for new entries</span></div>
        <button id="btnAppend" class="pill wide">Append WAV as new entry…</button>
        <button id="btnReplace" class="pill wide">Replace with WAV…</button>
        <div class="label">Note</div>
        <textarea id="note" rows="3" placeholder="note for this entry"></textarea>
        <div class="marks"><span class="muted small">Mark:</span>
          <button data-mark="0" class="dot none" title="clear"></button>
          <button data-mark="1" class="dot m1" title="to change"></button>
          <button data-mark="2" class="dot m2" title="to investigate"></button>
          <button data-mark="3" class="dot m3" title="interesting"></button></div>
        <button id="btnRevert" class="pill wide ghost">Revert this entry</button>
      </div>
      <div class="card stat"><div class="label">Container</div><div id="stat" class="muted">–</div></div>
    </aside>
  </section>
  <footer><span id="status">ready</span></footer>
</div>
<script src="/app.js"></script></body></html>
)HTML";

inline const char* kAppCss = R"CSS(:root{
  --bg:#0e1015; --bg2:#12151d; --card:#171b24; --card2:#1d222d; --line:#262c39;
  --txt:#e8ecf4; --mut:#8b93a7; --acc:#4c8dff; --acc2:#7aa8ff;
  --m1:#ff8a8a; --m2:#ffc46b; --m3:#6ddfa0;
}
*{box-sizing:border-box}
html,body{margin:0;height:100%}
body{background:radial-gradient(1200px 700px at 20% -10%,#1b2436 0%,var(--bg) 60%);color:var(--txt);
  font:13px/1.5 "OPPO Sans","Segoe UI",system-ui,"Yu Gothic UI",sans-serif;overflow:hidden}
#shell{display:flex;flex-direction:column;height:100vh}
header{display:flex;align-items:center;gap:10px;padding:10px 14px;border-bottom:1px solid var(--line);
  background:rgba(18,21,29,.82);backdrop-filter:blur(14px)}
.brand{display:flex;align-items:center;gap:8px;font-size:14px}
.brand i{color:var(--mut);font-style:normal;font-weight:400}
.logo{width:18px;height:18px;border-radius:5px;background:linear-gradient(135deg,var(--acc),#8f5cff)}
nav{display:flex;gap:4px;margin-left:14px;background:var(--card);padding:3px;border-radius:10px}
.tab{border:0;background:transparent;color:var(--mut);padding:6px 14px;border-radius:8px;cursor:pointer;font:inherit}
.tab.on{background:var(--acc);color:#fff;box-shadow:0 2px 12px rgba(76,141,255,.35)}
.grow{flex:1}
.pill{border:1px solid var(--line);background:var(--card2);color:var(--txt);padding:7px 14px;border-radius:10px;
  cursor:pointer;font:inherit}
.pill:hover{background:#242b39;border-color:#33405a}
.pill.accent{background:var(--acc);border-color:transparent;color:#fff}
.pill.accent:hover{background:#3d7ef2}
.pill.ghost{background:transparent}
.pill.wide{width:100%;margin-top:6px}
#player{display:flex;align-items:center;gap:12px;padding:12px 16px;border-bottom:1px solid var(--line);
  background:linear-gradient(180deg,rgba(29,34,45,.9),rgba(18,21,29,.4))}
.play{width:44px;height:44px;border-radius:14px;border:0;cursor:pointer;font-size:16px;color:#fff;
  background:linear-gradient(135deg,var(--acc),#7a5cff);box-shadow:0 6px 20px rgba(76,141,255,.35)}
.stop{width:34px;height:34px;border-radius:10px;border:1px solid var(--line);background:var(--card);
  color:var(--mut);cursor:pointer}
.clock{font-variant-numeric:tabular-nums;font-size:13px;color:var(--txt);min-width:132px}
.clock .sep{color:var(--mut);margin:0 6px}
.bar{position:relative;flex:1;height:26px;cursor:pointer;touch-action:none}
.bar:before{content:"";position:absolute;left:0;right:0;top:11px;height:5px;border-radius:3px;background:#232a38}
.fill{position:absolute;left:0;top:11px;height:5px;border-radius:3px;background:linear-gradient(90deg,var(--acc),var(--acc2));width:0}
.ab{position:absolute;top:11px;height:5px;border-radius:3px;background:rgba(122,168,255,.35);display:none}
.knob{position:absolute;top:5px;width:16px;height:16px;margin-left:-8px;border-radius:50%;background:#fff;
  box-shadow:0 2px 8px rgba(0,0,0,.5);left:0}
.mk{position:absolute;top:6px;width:2px;height:15px;background:var(--acc2)}
.mk.a:after,.mk.b:after{position:absolute;top:-14px;font-size:10px;color:var(--acc2)}
.mk.a:after{content:"A"} .mk.b:after{content:"B"}
.chk{display:flex;align-items:center;gap:6px;color:var(--mut);font-size:12px;white-space:nowrap}
#main{flex:1;display:flex;min-height:0}
#listHead{position:absolute;visibility:hidden}
#list{flex:1;overflow:auto;padding:0 6px 8px}
.rows{--h:30px}
.row{display:grid;grid-template-columns:52px 58px 54px 84px 80px 74px 80px 80px 1.6fr 1fr;gap:2px;align-items:center;
  height:30px;padding:0 8px;border-radius:8px;cursor:default;font-variant-numeric:tabular-nums}
.row:nth-child(odd){background:rgba(255,255,255,.012)}
.row:hover{background:rgba(76,141,255,.10)}
.row.sel{background:rgba(76,141,255,.20);box-shadow:inset 0 0 0 1px rgba(122,168,255,.55)}
.row .ord{font-weight:600;color:var(--mut)}
.row.mod .ord{color:#ff7b7b}
.row.applied .ord{color:var(--m3)}
.row.m1{background:rgba(255,138,138,.13)} .row.m2{background:rgba(255,196,107,.13)} .row.m3{background:rgba(109,223,160,.13)}
.row.m1 .ord{color:var(--m1)} .row.m2 .ord{color:var(--m2)} .row.m3 .ord{color:var(--m3)}
.row .dur,.row .rate{color:var(--mut)}
.row.oth{grid-template-columns:52px 1.6fr 90px 90px 60px 60px 90px}
#otherBar{display:flex;gap:8px;padding:8px 18px}
.row .tag{color:var(--acc2);font-size:11px}
.row .nm{color:#cdd7ea;font-family:ui-monospace,Consolas,monospace;font-size:11px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.search{background:#111520;border:1px solid #232a3a;border-radius:9px;color:var(--fg);padding:6px 10px;font:12px inherit;min-width:190px}
#side{width:300px;border-left:1px solid var(--line);padding:12px;overflow:auto;background:rgba(18,21,29,.5)}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:12px;margin-bottom:10px}
.label{font-size:11px;text-transform:uppercase;letter-spacing:.08em;color:var(--mut);margin:10px 0 6px}
.card .label:first-child{margin-top:0}
.muted{color:var(--mut)} .small{font-size:11px}
.row2{display:flex;gap:6px}
input,textarea{width:100%;background:var(--bg2);border:1px solid var(--line);color:var(--txt);
  border-radius:9px;padding:7px 9px;font:inherit}
input:focus,textarea:focus{outline:none;border-color:var(--acc)}
textarea{resize:vertical}
.marks{display:flex;align-items:center;gap:8px;margin:10px 0 4px}
.dot{width:18px;height:18px;border-radius:50%;border:2px solid var(--line);background:var(--card);cursor:pointer}
.dot.m1{background:var(--m1);border-color:var(--m1)} .dot.m2{background:var(--m2);border-color:var(--m2)}
.dot.m3{background:var(--m3);border-color:var(--m3)}
.dot.none{background:transparent}
footer{padding:6px 14px;border-top:1px solid var(--line);color:var(--mut);font-size:12px;background:rgba(18,21,29,.85)}
#list::-webkit-scrollbar,#side::-webkit-scrollbar{width:10px}
#list::-webkit-scrollbar-thumb,#side::-webkit-scrollbar-thumb{background:#2a3242;border-radius:6px}
)CSS";

inline const char* kAppJs = R"JS(const $ = (s) => document.querySelector(s);
const st = { kind: 'snd', path: '', rows: [], orows: [], total: 0, sel: -1, t: 0, dur: 0, ab: { a: null, b: null }, playing: false };
const fmt = (sec) => {
  if (!isFinite(sec) || sec < 0) sec = 0;
  const m = Math.floor(sec / 60), s = sec - m * 60;
  return m + ':' + (s < 10 ? '0' : '') + s.toFixed(3);
};
const api = async (p, body) => {
  const r = await fetch(p, body === undefined ? {} :
    { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  const ct = r.headers.get('content-type') || '';
  return ct.includes('json') ? r.json() : r;
};
const setStatus = (t) => { $('#status').textContent = t; };

async function loadRows() {
  if (st.kind === 'other') {
    const r = await api('/api/other/rows');
    st.orows = r.items || []; st.total = st.orows.length; st.path = r.root || '';
    render();
    $('#stat').textContent = st.total + ' file(s) ' + (r.dir ? '(folder)' : '(file)');
    setStatus(st.path || 'no folder opened');
    return;
  }
  const r = await api('/api/rows?from=0&count=' + (st.total || 100000));
  st.rows = r.rows; st.total = r.total; st.kind = r.kind; st.path = r.path;
  render();
  $('#stat').textContent = r.kind === 'snd'
    ? r.total + ' samples, ' + r.sections + ' sections'
    : r.total + ' tracks';
  setStatus(r.path || 'no file');
}

function render() {
  if (st.kind === 'other') {
    $('#listHead').innerHTML = '';
    $('#list').innerHTML = st.orows.map((r, i) => {
      const cls = ['row', 'oth'];
      if (i === st.sel) cls.push('sel');
      const cells = [i + 1, esc(r.name), r.kind, r.rate || '-', r.ch || '-', r.bits || '-',
                     r.dur ? fmt(r.dur) : '-'];
      return '<div class="' + cls.join(' ') + '" data-i="' + i + '">' +
        cells.map((c, k) => '<span class="' + (k === 0 ? 'ord' : '') + '">' + c + '</span>').join('') +
        '</div>';
    }).join('');
    return;
  }
  const head = st.kind === 'snd'
    ? ['#', 'seg', 'idx', 'rate', 'bytes', 'length', 'loop A', 'loop B', 'name', 'note']
    : ['#', 'track', 'ch', 'rate', 'bytes', 'length', 'loop A', 'loop B', 'name', 'note'];
  $('#listHead').innerHTML = '';
  const q = (($('#q') && $('#q').value) || '').trim().toLowerCase();
  const view = q
    ? st.rows.filter((r) => (r.name || '').toLowerCase().includes(q) ||
                             (r.note || '').toLowerCase().includes(q))
    : st.rows;
  const rows = view.map((r, i) => {
    const cls = ['row'];
    if (i === st.sel) cls.push('sel');
    if (r.staged) cls.push('mod');
    if (r.applied) cls.push('applied');
    if (r.mark) cls.push('m' + r.mark);
    const cells = st.kind === 'snd'
      ? [r.ord, r.a, r.b, r.rate, r.bytes, fmt(r.dur), r.hasLoop ? fmt(r.loopA) : '-', r.hasLoop ? fmt(r.loopB) : '-']
      : [r.ord, r.a, r.ch, r.rate, r.bytes, fmt(r.dur), r.hasLoop ? fmt(r.loopA) : '-', r.hasLoop ? fmt(r.loopB) : '-'];
    const note = r.note ? '<span class="tag">' + esc(r.note) + '</span>' : '';
    return '<div class="' + cls.join(' ') + '" data-i="' + st.rows.indexOf(r) + '">' +
      cells.map((c, k) => '<span class="' + (k === 0 ? 'ord' : k === 5 ? 'dur' : k === 3 ? 'rate' : '') + '">' + c + '</span>').join('') +
      '<span class="nm" title="' + esc(r.name || '') + '">' + esc(r.name || '') + '</span>' +
      '<span>' + note + '</span></div>';
  }).join('');
  $('#list').innerHTML = rows;
}
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

function selectRow(i) {
  st.sel = i; render();
  if (st.kind === 'other') {
    const o = st.orows[i];
    if (!o) return;
    $('#selInfo').textContent = o.name + '  \u00b7  ' + o.kind + '  \u00b7  ' +
      (o.rate || '?') + ' Hz  ' + (o.ch || '?') + ' ch  ' + (o.bits || '?') + ' bit';
    $('#loopA').value = ''; $('#loopB').value = '';
    $('#note').value = '';
    st.ab = { a: null, b: null }; st.dur = o.dur || 0; drawAB();
    return;
  }
  const r = st.rows[i];
  if (!r) return;
  $('#selInfo').innerHTML = (st.kind === 'snd'
    ? 'sample ' + r.a + ' / #' + r.b + ' &middot; ' + r.rate + ' Hz'
    : 'track ' + r.a + ' &middot; ' + r.rate + ' Hz') +
    (r.name ? ' &middot; <b>' + esc(r.name) + '</b>' : '');
  $('#loopA').value = r.hasLoop ? fmt(r.loopA) : '';
  $('#loopB').value = r.hasLoop ? fmt(r.loopB) : '';
  $('#note').value = r.note || '';
  st.ab = { a: r.hasLoop ? r.loopA : null, b: r.hasLoop ? r.loopB : null };
  drawAB();
}

function drawAB() {
  const bar = $('#bar'), w = bar.clientWidth;
  const pos = (s) => (st.dur ? Math.min(1, s / st.dur) : 0) * w;
  if (st.ab.a !== null && st.ab.b !== null && st.dur) {
    const a = pos(st.ab.a), b = pos(st.ab.b);
    $('#barAB').style.display = 'block';
    $('#barAB').style.left = a + 'px'; $('#barAB').style.width = Math.max(2, b - a) + 'px';
    $('#mA').hidden = false; $('#mB').hidden = false;
    $('#mA').style.left = a + 'px'; $('#mB').style.left = b + 'px';
  } else {
    $('#barAB').style.display = 'none'; $('#mA').hidden = true; $('#mB').hidden = true;
  }
}

function tick() {
  const au = window.au;
  if (au && !au.paused) {
    st.t = au.currentTime;
    $('#tNow').textContent = fmt(st.t);
    const w = $('#bar').clientWidth;
    $('#fill').style.width = (st.dur ? Math.min(1, st.t / st.dur) : 0) * w + 'px';
    $('#knob').style.left = (st.dur ? Math.min(1, st.t / st.dur) : 0) * w + 'px';
  }
  if (st.playing && au && au.paused) { st.playing = false; $('#btnPlay').textContent = '▶'; }
  requestAnimationFrame(tick);
}

async function play() {
  if (st.sel < 0) return setStatus('select an entry first');
  const r = st.rows[st.sel];
  const q = st.kind === 'other' ? ('?other=' + st.sel)
          : st.kind === 'snd' ? ('?a=' + r.a + '&b=' + r.b) : ('?track=' + r.a);
  const url = '/api/audio' + q + '&loop=' + ($('#loopOn').checked ? 1 : 0);
  if (window.au) { window.au.pause(); }
  const au = new Audio(url);
  window.au = au;
  au.addEventListener('loadedmetadata', () => {
    st.dur = au.duration;
    $('#tAll').textContent = fmt(st.dur);
    if ($('#loopOn').checked && st.ab.a !== null && st.ab.b !== null && st.ab.b > st.ab.a) {
      au.currentTime = st.ab.a;
    }
    au.loop = false;
    au.play();
    st.playing = true; $('#btnPlay').textContent = '❚❚';
    drawAB();
  });
  au.addEventListener('timeupdate', () => {
    if ($('#loopOn').checked && st.ab.a !== null && st.ab.b !== null && au.currentTime >= st.ab.b) {
      au.currentTime = st.ab.a;
    }
  });
  au.addEventListener('ended', () => { st.playing = false; $('#btnPlay').textContent = '▶'; });
}

function togglePlay() {
  const au = window.au;
  if (!au || !st.playing) return play();
  if (au.paused) { au.play(); st.playing = true; $('#btnPlay').textContent = '❚❚'; }
  else { au.pause(); st.playing = false; $('#btnPlay').textContent = '▶'; }
}

async function openFile() {
  const r = await api('/api/pick', { kind: 'bin' });
  if (!r.path) return;
  const o = await api('/api/open', { path: r.path });
  if (!o.ok) return setStatus('open failed: ' + (o.error || '?'));
  st.total = 0; st.sel = -1; st.ab = { a: null, b: null };
  await loadRows();
  setStatus('opened ' + r.path);
}

async function setLoop() {
  if (st.sel < 0) return setStatus('select an entry first');
  const r = st.rows[st.sel];
  const body = { loopA: $('#loopA').value, loopB: $('#loopB').value };
  if (st.kind === 'snd') { body.a = r.a; body.b = r.b; } else { body.track = r.a; }
  const o = await api('/api/loop', body);
  if (!o.ok) return setStatus('loop: ' + (o.error || '?'));
  await loadRows(); selectRow(st.sel); setStatus('loop points staged — save to write them');
}

async function appendWav() {
  if (!st.path) return setStatus('open a BIN first');
  const p = await api('/api/pick', { kind: 'wav' });
  if (!p.path) return;
  const body = { wav: p.path, rate: parseInt($('#newRate').value || '44100', 10),
                 loopA: $('#loopA').value, loopB: $('#loopB').value };
  // PSPSND: append into the section of the current selection (section 0 if none).
  if (st.kind === 'snd') body.a = (st.sel >= 0 ? st.rows[st.sel].a : 0);
  setStatus('encoding…');
  const o = await api('/api/append', body);
  if (!o.ok) return setStatus('append: ' + (o.error || '?'));
  await loadRows(); selectRow(st.total - 1);
  setStatus('appended 1 entry — save to rebuild the index');
}

async function replaceWav() {
  if (st.sel < 0) return setStatus('select an entry first');
  const p = await api('/api/pick', { kind: 'wav' });
  if (!p.path) return;
  const r = st.rows[st.sel];
  const body = { wav: p.path };
  if (st.kind === 'snd') { body.a = r.a; body.b = r.b; } else { body.track = r.a; }
  const o = await api('/api/replace', body);
  if (!o.ok) return setStatus('replace: ' + (o.error || '?'));
  await loadRows(); setStatus('replaced — save to write it');
}

async function saveBin() {
  if (!st.path) return setStatus('open a BIN first');
  const p = await api('/api/pick', { kind: 'save' });
  if (!p.path) return;
  const o = await api('/api/save', { path: p.path });
  if (!o.ok) return setStatus('save: ' + (o.error || '?'));
  await loadRows(); setStatus('saved ' + p.path + ' (' + o.bytes + ' bytes)');
}

async function revertSel() {
  if (st.sel < 0) return;
  const r = st.rows[st.sel];
  const body = st.kind === 'snd' ? { a: r.a, b: r.b } : { track: r.a };
  const o = await api('/api/revert', body);
  if (!o.ok) return setStatus('revert: ' + (o.error || '?'));
  await loadRows(); setStatus('reverted');
}

async function saveNote() {
  if (st.sel < 0) return;
  const r = st.rows[st.sel];
  const body = { text: $('#note').value, a: r.a, b: r.b, track: r.a };
  await api('/api/note', body); loadRows();
}

async function setMark(v) {
  if (st.sel < 0) return;
  const r = st.rows[st.sel];
  await api('/api/mark', { value: v, a: r.a, b: r.b, track: r.a });
  await loadRows(); selectRow(st.sel);
}

$('#list').addEventListener('click', (e) => {
  const row = e.target.closest('.row'); if (!row) return;
  selectRow(parseInt(row.dataset.i, 10));
});
$('#btnOpen').onclick = openFile;
$('#btnSave').onclick = saveBin;
$('#btnPlay').onclick = togglePlay;
$('#btnStop').onclick = () => { if (window.au) { window.au.pause(); window.au.currentTime = 0; } st.playing = false; $('#btnPlay').textContent = '▶'; };
$('#btnLoop').onclick = setLoop;
$('#btnAppend').onclick = appendWav;
$('#btnReplace').onclick = replaceWav;
$('#btnRevert').onclick = revertSel;
$('#note').onchange = saveNote;
document.querySelectorAll('[data-mark]').forEach((b) => b.onclick = () => setMark(parseInt(b.dataset.mark, 10)));
document.querySelectorAll('.tab').forEach((b) => b.onclick = async () => {
  document.querySelectorAll('.tab').forEach((x) => x.classList.toggle('on', x === b));
  st.kind = b.dataset.tab;
  $('#otherBar').style.display = st.kind === 'other' ? 'flex' : 'none';
  if (st.kind !== 'other') await api('/api/tab', { kind: st.kind });
  st.sel = -1; await loadRows();
});
const otherOpen = async (folder) => {
  const p = await api('/api/other/pick', { folder: folder });
  if (!p || !p.path) return;
  const r = await api('/api/other/scan', { path: p.path });
  if (!r.ok) return setStatus('error: ' + (r.error || 'scan failed'));
  st.kind = 'other';
  document.querySelectorAll('.tab').forEach((x) => x.classList.toggle('on', x.dataset.tab === 'other'));
  $('#otherBar').style.display = 'flex';
  st.sel = -1; await loadRows();
};
$('#oFolder').onclick = () => otherOpen(true);
$('#oFile').onclick = () => otherOpen(false);
$('#oExport').onclick = async () => {
  if (st.kind !== 'other' || st.sel < 0) return setStatus('select a file first');
  const p = await api('/api/pick', { kind: 'save' });
  if (!p.ok || !p.path) return;
  const r = await api('/api/other/export', { index: st.sel, path: p.path });
  setStatus(r.ok ? 'exported ' + p.path : 'error: ' + (r.error || 'export failed'));
};
$('#btnFs').onclick = () => { if (!document.fullscreenElement) document.documentElement.requestFullscreen(); else document.exitFullscreen(); };

const bar = $('#bar');
let dragging = false;
const seekTo = (ev) => {
  const r = bar.getBoundingClientRect();
  const f = Math.max(0, Math.min(1, (ev.clientX - r.left) / r.width));
  const sec = f * st.dur;
  if ($('#abMode').checked) {
    if (st.ab.a === null || (st.ab.b !== null)) { st.ab = { a: sec, b: null }; }
    else { st.ab.b = Math.max(sec, st.ab.a + 0.02); }
    $('#loopA').value = fmt(st.ab.a); if (st.ab.b !== null) $('#loopB').value = fmt(st.ab.b);
    drawAB(); st.t = sec; return;
  }
  if (window.au && st.dur) { window.au.currentTime = sec; st.t = sec; }
};
bar.addEventListener('pointerdown', (e) => { dragging = true; bar.setPointerCapture(e.pointerId); seekTo(e); });
bar.addEventListener('pointermove', (e) => { if (dragging) seekTo(e); });
bar.addEventListener('pointerup', () => { dragging = false; });
window.addEventListener('resize', drawAB);
loadRows().then(() => setStatus('ready — open a PSPSND.BIN or PSPBGM.BIN'));
tick();
)JS";

}  // namespace ipsaudio