{
const T = window.__TAURI__, call = T.core.invoke, $ = s => document.querySelector(s);
const esc = s => String(s).replace(/[&<>"']/g, c => '&#' + c.charCodeAt(0) + ';');
const L = { sub1: 'Revelations, 1996', sub2: 'Eternal Punishment, 2000', drop: 'Drop your disc here',
  need: 'Needs your disc', can: 'Ready to build', ready: 'Ready to play', back: 'Back to both games',
  lead1: 'The first Persona at 120 FPS and high resolution, built on your PC from your own disc.',
  lead2: 'Sumaru City under the Joker curse, built on your PC from your own disc.',
  leadb: 'The extra disc that shipped with Eternal Punishment. ',
  main: 'Game', bonus: 'Bonus Disc', disc: 'Your disc', pick: 'Choose .cue file', change: 'Change', image: 'Picture', full: 'Full screen',
  folder: 'Folder', build: 'Build', play: 'Play', setup: 'Controls and settings', again: 'Build again', show: 'Open folder',
  hint: 'The first build takes several minutes and about 6 GB while it works. No internet needed.', hintKeys: 'Press Esc here or inside the game to change controls and settings.',
  res: r => r + (r === '6x' ? ' (recommended)' : ''), making: 'Building', doneT: 'Full moon', done: 'All set. The game has a shortcut on your desktop too.', failT: 'It did not work',
  steps: { unpack: 'Unpacking the tools. This only happens once.', check: 'Checking that your disc is a complete copy.', translate: 'Turning PlayStation code into PC code.', compile: 'Compiling the game. This is the longest part.', modules: 'Compiling battles, the city and the menus.', install: 'Putting everything in its folder.' },
  time: (m, s) => `${m}:${s} so far. You can keep using your PC.`, cancel: 'Cancel', log: 'Open log', close: 'Back', bye: 'Build cancelled.', recognised: 'Disc recognised:', busy: 'Wait for the build to finish.',
  E: { no_file: 'That file cannot be found.', cue_empty: 'That .cue is empty or damaged.', cue_missing_bin: 'The .cue points to a file that is not in the same folder:', not_ps1: 'That file is not a PlayStation disc.', need_raw: 'That is a cut-down ISO. A full .bin and .cue copy is needed.', other_game: 'That disc is another game or another region. The US versions are needed: SLUS-00339, SLUS-01158 and SLUS-01339.', wrong_disc: 'That disc is another of the games on this list.', bad_dump: 'Your copy does not match the original disc. Dump it again and retry.', disk_space: '6 GB must be free on the drive that holds your user folder.', game_open: 'The game is open. Change it from the menu inside the game, with Esc.', not_built: 'Build the game first. Its settings live next to it.', bad_value: 'That value is not valid.', game_running: 'The game is open. Close it and build again.', disc_moved: 'Your disc is no longer where it was. Choose it again.', cancelled: 'Build cancelled.', no_payload: 'This program is missing its tool package. Download the full file again.', other: 'Something failed while building. The log says where.' } };
const NAME = { p1: 'Persona', p2: 'Persona 2', p2b: 'Bonus Disc' };
let S, open = 0, two = 'p2', cur = null, t0 = 0, clock = 0, toastT = 0;
const t = k => L[k];
const file = p => p.split(/[\\/]/).pop();

function msg(raw, extra) {
  const [c, d] = String(raw).split('|'), E = L.E;
  return (E[c] || E.other) + (c === 'cue_missing_bin' && (d || extra) ? ' ' + (d || extra) : '');
}
function toast(m, ok) { const e = $('#toast'); e.textContent = m; e.className = ok ? 'ok' : ''; e.hidden = false; clearTimeout(toastT); toastT = setTimeout(() => e.hidden = true, 5200); }
async function safe(f) { try { return await f(); } catch (e) { toast(e === 'busy' ? t('busy') : msg(e)); } }

function panel(g) {
  const d = S.titles[g], b = g === 'p2b', st = d.ready && d.discOk;
  const tabs = g === 'p1' ? '' : `<div class="tabs"><button data-tab="p2" aria-pressed="${!b}">${t('main')}</button><button data-tab="p2b" aria-pressed="${b}">${t('bonus')}</button></div>`;
  return `<button class="back" data-a="back">← ${t('back')}</button>
  <h2>${g === 'p1' ? 'Revelations: Persona' : b ? 'Bonus Disc' : 'Persona 2: Eternal Punishment'}</h2>
  <p class="lead">${t(g === 'p1' ? 'lead1' : b ? 'leadb' : 'lead2')}</p>${tabs}
  <div class="f"><span>${t('disc')}</span><button class="pick ${d.discOk ? '' : 'need'}" data-a="disc" title="${esc(d.disc)}"><b>${d.discOk ? esc(file(d.disc)) : t('pick')}</b>${d.discOk ? `<i>${t('change')}</i>` : ''}</button></div>
  <div class="f"><label for="res-${g}">${t('image')}</label><div class="two"><select id="res-${g}">${['1x', '2x', '4x', '6x', '8x', '10x'].map(r => `<option value="${r}"${r === d.res ? ' selected' : ''}>${t('res')(r)}</option>`).join('')}</select><label class="chk"><input type="checkbox" id="full-${g}"${d.full ? ' checked' : ''}>${t('full')}</label></div></div>
  <div class="f"><span>${t('folder')}</span><button class="pick" data-a="dest" title="${esc(d.dest)}"><b>${esc(d.dest)}</b><i>${t('change')}</i></button></div>
  <button class="go" data-a="${st ? 'play' : 'build'}" ${d.discOk ? '' : 'disabled'}>${t(st ? 'play' : 'build')}</button>
  ${st ? `<div class="row"><button class="link" data-a="setup">${t('setup')}</button><button class="link" data-a="show">${t('show')}</button><button class="link" data-a="build">${t('again')}</button></div>` : ''}
  <p class="small">${t(st ? 'hintKeys' : 'hint')}</p>`;
}
function draw() {
  document.querySelectorAll('[data-t]').forEach(e => e.textContent = t(e.dataset.t));
  for (const g of ['p1', 'p2']) {
    const d = S.titles[g], k = d.ready && d.discOk ? 'ready' : d.discOk ? 'can' : 'need', c = $('#chip-' + g);
    c.textContent = t(k); c.style.setProperty('--c', { ready: '#8fe08a', can: '#ffd36b', need: '#ff7a86' }[k]);
  }
  $('#stage').className = open ? 'o' + open : '';
  $('#panel1').innerHTML = panel('p1'); $('#panel2').innerHTML = panel(two);
}
async function set(g, key, value) { const n = await safe(() => call('set_title', { title: g, key, value })); if (n) { S = n; draw(); } }
async function useDisc(path, hint) {
  const r = await safe(() => call('identify', { path })); if (!r) return;
  const g = r.title || hint; if (!g) return toast(msg('other_game'));
  await set(g, 'disc', r.path); open = g === 'p1' ? 1 : 2; if (g !== 'p1') two = g; draw(); toast(t('recognised') + ' ' + NAME[g], true);
}
$('#stage').addEventListener('click', async e => {
  const b = e.target.closest('button'); if (!b) return;
  if (b.id === 'open1' || b.id === 'open2') { open = +b.id[4]; draw(); setTimeout(() => $('#panel' + open + ' .pick')?.focus({ preventScroll: true }), 300); return; }
  if (b.dataset.tab) { two = b.dataset.tab; return draw(); }
  const g = open === 1 ? 'p1' : two;
  switch (b.dataset.a) {
    case 'back': open = 0; return draw();
    case 'disc': { const p = await T.dialog.open({ filters: [{ name: 'PlayStation', extensions: ['cue', 'bin', 'chd'] }] }); return p && useDisc(p, g); }
    case 'dest': { const p = await T.dialog.open({ directory: true }); return p && set(g, 'dest', p); }
    case 'setup': return Options.open(g);
    case 'play': return safe(async () => { await call('play', { title: g }); T.window.getCurrentWindow().minimize(); });
    case 'show': return safe(() => call('reveal', { what: g }));
    case 'build': return begin(g);
  }
});
$('#stage').addEventListener('change', e => { const g = open === 1 ? 'p1' : two; if (e.target.id.startsWith('res-')) set(g, 'res', e.target.value); if (e.target.id.startsWith('full-')) set(g, 'full', e.target.checked ? '1' : '0'); });

// The moon is the progress bar: new moon at 0 %, full moon at 100 %.
const shade = p => { const k = Math.cos(Math.PI * p), R = 101; return p >= 1 ? '' : `M0 ${-R}A${R} ${R} 0 0 0 0 ${R}A${Math.max(.01, Math.abs(k) * R)} ${R} 0 0 ${k > 0 ? 0 : 1} 0 ${-R}Z`; };
const PH = [0, .25, .5, .75, 1];
$('#phases').innerHTML = PH.map(p => `<svg viewBox="-110 -110 220 220"><use href="#moonface"/><path d="${shade(p)}" fill="#070b2c"/></svg>`).join('') + '<b></b>';
function moon(pct) {
  $('#shade').setAttribute('d', shade(pct / 100)); $('#phases b').textContent = Math.floor(pct) + ' %'; $('#phases').setAttribute('aria-valuenow', Math.floor(pct));
  document.querySelectorAll('#phases svg').forEach((s, i) => s.classList.toggle('on', pct / 100 >= PH[i] - .001));
}
const acts = l => $('#r-acts').innerHTML = l.map(([a, k, m]) => `<button class="btn${m ? ' main' : ''}" data-r="${a}">${t(k)}</button>`).join('');
function tick() { const s = Math.floor((Date.now() - t0) / 1000); $('#r-time').textContent = t('time')(Math.floor(s / 60), String(s % 60).padStart(2, '0')); }
function stepText(k) { $('#r-step').className = ''; $('#r-step').textContent = L.steps[k] || ''; }
async function begin(g) {
  cur = g; t0 = Date.now(); moon(0); $('#r-title').textContent = t('making') + ' ' + NAME[g].replace(' ', '\u00a0'); stepText('check'); acts([['cancel', 'cancel']]); tick();
  $('#rite').hidden = false; clearInterval(clock); clock = setInterval(tick, 1000);
  try { await call('build', { title: g }); } catch (e) { ended(e); }
}
async function ended(code, detail) {
  clearInterval(clock); S = await call('state'); draw(); if (code === 'internal' && L.E[detail]) code = detail;
  if (code === 'cancelled') { $('#rite').hidden = true; return toast(t('bye'), true); }
  if (code) { $('#r-time').textContent = ''; $('#r-title').textContent = t('failT'); $('#r-step').className = 'err'; $('#r-step').textContent = msg(code, detail); acts([['close', 'close', 1], ['log', 'log']]); }
  else { moon(100); $('#r-time').textContent = ''; $('#r-title').textContent = t('doneT'); $('#r-step').textContent = t('done'); acts([['play', 'play', 1], ['close', 'close']]); }
}
$('#r-acts').addEventListener('click', e => { const a = e.target.dataset.r;
  if (a === 'cancel') { e.target.disabled = true; call('cancel'); } if (a === 'close') $('#rite').hidden = true; if (a === 'log') call('reveal', { what: 'log' });
  if (a === 'play') { $('#rite').hidden = true; safe(async () => { await call('play', { title: cur }); T.window.getCurrentWindow().minimize(); }); } });
T.event.listen('forge', ({ payload: p }) => {
  if (p.ev === 'step') { stepText(p.step); moon(p.pct); } else if (p.ev === 'pct') moon(p.pct);
  else if (p.ev === 'finished') ended(); else if (p.ev === 'error') ended(p.code, p.detail); });

T.event.listen('tauri://drag-enter', () => $('#drop').hidden = !$('#rite').hidden);
T.event.listen('tauri://drag-leave', () => $('#drop').hidden = true);
T.event.listen('tauri://drag-drop', ({ payload }) => { $('#drop').hidden = true; if ($('#rite').hidden && $('#opts').hidden && payload.paths?.[0]) useDisc(payload.paths.find(p => /\.cue$/i.test(p)) || payload.paths[0]); });
{ const w = T.window.getCurrentWindow(); $('#w-min').onclick = () => w.minimize(); $('#w-max').onclick = () => w.toggleMaximize(); $('#w-close').onclick = () => w.close(); }
const Options = window.PhilemonOptions({ $, esc, call, safe, toast, NAME, state: () => S, refresh: async () => { S = await call('state'); draw(); } });
const settings = () => { if (!$('#rite').hidden) return; const g = open === 1 ? 'p1' : open === 2 ? two : null, ok = x => S.titles[x].ready; const x = g && ok(g) ? g : ['p1', 'p2', 'p2b'].find(ok); x ? Options.open(x) : toast(msg('not_built')); };
$('#gear').onclick = settings;
addEventListener('keydown', e => { if (e.key === 'Escape' && !e.defaultPrevented && !e.repeat) settings(); });

// A few golden butterflies crossing the room.
{ const c = $('#air'), x = c.getContext('2d'), still = matchMedia('(prefers-reduced-motion: reduce)').matches;
  const B = Array.from({ length: 7 }, (_, i) => ({ x: Math.random(), y: Math.random(), s: 7 + i * 1.7, v: .010 + .004 * (i % 3), f: 7 + i % 4, p: i * 1.9 }));
  const size = () => { c.width = c.clientWidth * devicePixelRatio; c.height = c.clientHeight * devicePixelRatio; }; size(); addEventListener('resize', size);
  let last = 0; const frame = n => { if (!still) requestAnimationFrame(frame); if (document.hidden || n - last < 30) return; const dt = Math.min(.1, (n - last) / 1000); last = n;
    x.setTransform(devicePixelRatio, 0, 0, devicePixelRatio, 0, 0); x.clearRect(0, 0, c.clientWidth, c.clientHeight);
    x.save(); if (open && $('#rite').hidden) { x.beginPath(); x.rect(open === 1 ? 0 : c.clientWidth * .47, 0, c.clientWidth * .53, c.clientHeight); x.clip(); } // never over the options
    for (const b of B) { b.x += b.v * dt; b.y -= b.v * .5 * dt; if (b.x > 1.05) b.x = -.05; if (b.y < -.05) b.y = 1.05;
      const w = Math.abs(Math.sin(n / 1000 * b.f + b.p)) * .85 + .15; x.save(); x.translate(b.x * c.clientWidth, b.y * c.clientHeight + Math.sin(n / 700 + b.p) * 14); x.rotate(.5);
      for (const s of [-1, 1]) { x.save(); x.scale(s * w, 1); x.fillStyle = '#f4cf72'; x.beginPath(); x.moveTo(0, 0); x.bezierCurveTo(b.s * .3, -b.s, b.s * 1.4, -b.s * 1.2, b.s * 1.2, -b.s * .3); x.bezierCurveTo(b.s, 0, b.s * .5, 0, 0, 0); x.fill(); x.fillStyle = '#c98a35'; x.beginPath(); x.moveTo(0, 0); x.bezierCurveTo(b.s * .9, 0, b.s, b.s * .9, b.s * .4, b.s * .8); x.fill(); x.restore(); }
      x.restore(); } x.restore(); }; requestAnimationFrame(frame); }
call('state').then(s => { S = s; draw(); });
}
