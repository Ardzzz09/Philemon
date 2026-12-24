// The settings screen. It mirrors the menu inside the games (titles/common/philemon_menu.cpp)
// and edits the same files, so a change made in one place shows up in the other.
window.PhilemonOptions = ({ $, esc, call, safe, toast, NAME, state, refresh }) => {
  const TABS = ['Keyboard', 'Gamepad', 'Shortcuts', 'Display', 'Audio', 'Advanced'];
  const onoff = [['false', 'Off'], ['true', 'On']];
  // [button, label, default key, default gamepad source]
  const BUTTONS = {
    'Directions': [['up', 'D-pad up', 'Up', 'dpup'], ['down', 'D-pad down', 'Down', 'dpdown'], ['left', 'D-pad left', 'Left', 'dpleft'], ['right', 'D-pad right', 'Right', 'dpright']],
    'Buttons': [['cross', 'Cross', 'X', 'a'], ['circle', 'Circle', 'S', 'b'], ['square', 'Square', 'Z', 'x'], ['triangle', 'Triangle', 'A', 'y']],
    'Shoulders and stick clicks': [['l1', 'L1', 'Q', 'leftshoulder'], ['r1', 'R1', 'W', 'rightshoulder'], ['l2', 'L2', 'E', 'lefttrigger'], ['r2', 'R2', 'R', 'righttrigger'], ['l3', 'L3', 'T', 'leftstick'], ['r3', 'R3', 'Y', 'rightstick']],
    'Start and Select': [['start', 'Start', 'Return', 'start'], ['select', 'Select', 'Right Shift', 'back']],
    'Analog sticks': [['ls_up', 'Left stick up', 'Up', 'lefty-'], ['ls_down', 'Left stick down', 'Down', 'lefty+'], ['ls_left', 'Left stick left', 'Left', 'leftx-'], ['ls_right', 'Left stick right', 'Right', 'leftx+'],
      ['rs_up', 'Right stick up', 'None', 'righty-'], ['rs_down', 'Right stick down', 'None', 'righty+'], ['rs_left', 'Right stick left', 'None', 'rightx-'], ['rs_right', 'Right stick right', 'None', 'rightx+']],
  };
  const HOT = [['Fullscreen', 'Toggle fullscreen', 'Alt+Return'], ['QuickSave', 'Quick save', 'F5'], ['QuickLoad', 'Quick load', 'Shift+F5'], ['SaveStateMenu', 'Save state picker', 'F7'], ['Rewind', 'Rewind', 'F8'],
    ['Turbo', 'Fast forward (hold)', 'None'], ['TurboToggle', 'Fast forward (toggle)', 'None'], ['VolumeUp', 'Volume up', 'Keypad +'], ['VolumeDown', 'Volume down', 'Keypad -'], ['Scanlines', 'Toggle scanlines', 'F6'],
    ['DisplayPerf', 'Show performance', 'F'], ['AnalogMode', 'Analog button', 'F3'], ['SwapControllerPorts', 'Swap controller ports', 'Ctrl+F6']];
  // [setting, label, choices or [min, max, step, unit, shown multiplier], default, help]
  const PAGES = {
    Display: {
      'Window': [['video.fullscreen', 'Screen mode', [['0', 'Windowed'], ['1', 'Borderless'], ['2', 'Exclusive']], '1', 'Borderless switches to other windows without a flicker.']],
      'Frame rate': ['fps', ['video.vsync', 'VSync', [['immediate', 'Off'], ['on', 'On'], ['adaptive', 'Adaptive'], ['vrr', 'Variable refresh']], 'on', 'On avoids tearing. Frame interpolation may use its own timing instead.']],
      'Picture': [
        ['video.internal_resolution', 'Internal resolution', ['1x', '2x', '3x', '4x', '5x', '6x', '8x', '10x', '12x', '16x'].map(x => [x, x === '1x' ? '1x (original)' : x === '6x' ? '6x (recommended)' : x]), '6x', 'Higher is sharper and uses more of the graphics card.'],
        ['video.antialiasing_mode', 'Antialiasing', [['off', 'Off'], ['fxaa', 'FXAA'], ['fxaa_hq', 'FXAA high']], 'off', 'Smooths jagged edges.'],
        ['video.texture_filtering', 'Texture filtering', [['nearest', 'Original'], ['bilinear', 'Bilinear'], ['stable', '3D only'], ['xbr', 'xBR']], 'nearest', 'Bilinear softens textures; xBR rounds pixel art; 3D only leaves menus sharp.'],
        ['video.texture_lod', 'Mipmaps', [['off', 'Off'], ['mipmap', 'On']], 'off', 'Less shimmering on distant textures.'],
        ['video.anisotropic_filtering', 'Anisotropic filtering', [['1', 'Off'], ['2', '2x'], ['4', '4x'], ['8', '8x'], ['16', '16x']], '1', 'Clearer floors and walls seen at an angle.'],
        ['video.antialiasing', 'Smooth scaling', onoff, 'true', 'Blends pixels when the picture is stretched to the window.'],
        ['video.fmv_filter', 'Movie filtering', [['nearest', 'Original'], ['bilinear', 'Smooth'], ['sharp', 'Sharp'], ['bicubic', 'Bicubic']], 'nearest', 'How movies are enlarged.'],
        ['video.dithering', 'Dithering', [['off', 'Off'], ['on', 'Original'], ['fine', 'Fine']], 'on', 'The dotted pattern of the console.'],
        ['video.upscaler', 'FSR upscaling', [['off', 'Off'], ['fsr1', 'On']], 'off', "Sharpens the picture when the resolution is below the screen's."],
        ['video.fsr_sharpness', 'FSR sharpness', [0, 100, 10, '%'], '90', 'Only with FSR upscaling on.'],
        ['video.bloom', 'Bloom', [0, 2, .1, ''], '0', 'A soft glow around bright areas. 0 turns it off.']],
      'Steady 3D': [['video.geometry_correction', 'Vertex correction', onoff, 'false', 'Stops polygons from wobbling.'], ['video.perspective_texturing', 'Texture correction', onoff, 'false', 'Stops textures from bending. Works best with vertex correction.']],
      'Old TV look': [['video.crt_filter', 'Screen model', [['raw', 'Off'], ['crt', 'CRT'], ['composite', 'Composite'], ['trinitron', 'Trinitron']], 'raw', 'Colours and shape of an old television.'],
        ['video.scanlines', 'Scanlines', onoff, 'false', 'Dark lines between rows of the picture.'], ['video.scanline_strength', 'Scanline strength', [0, 1, .1, '%', 100], '0.5', 'How dark the scanlines are.']],
    },
    Audio: { 'Sound': [['audio.volume', 'Volume', [0, 100, 5, '%'], '100', 'Volume of the game only.'], ['audio.spu_hq', 'Enhanced audio', onoff, 'false', 'A cleaner mix than the original sound chip.'],
      ['audio.buffer_ms', 'Audio buffer', [30, 300, 10, ' ms'], '180', 'Raise it if the sound crackles. Lower means less delay.']] },
    Advanced: {
      'Rewind': [['video.rewind', 'Rewind', onoff, 'false', 'Lets the rewind shortcut step back in time. Uses more memory.'], ['video.rewind_depth', 'Rewind length', [['50', 'Short'], ['100', 'Medium'], ['150', 'Long'], ['200', 'Longest']], '50', 'How many moments are kept.'],
        ['video.rewind_interval', 'Rewind step', [['1', 'Every frame'], ['4', '4 frames'], ['8', '8 frames'], ['12', '12 frames'], ['15', '15 frames']], '15', 'Time between two kept moments.']],
      'Startup and input': [['video.fast_boot', 'Skip the console intro', onoff, 'false', 'Goes straight to the game.'], ['video.low_latency_input', 'Low latency input', onoff, 'true', 'Reads the controls again just before each picture.'],
        ['controller.select_shortcuts', 'Select button shortcuts', onoff, 'true', 'Engine shortcuts that hold Select on a gamepad.']],
      'Automatic resolution': [['video.dynamic_resolution', 'Automatic resolution', onoff, 'false', 'Lowers the internal resolution when the graphics card cannot keep up.'], ['video.supersample', 'Supersampling', [1, 4, .5, 'x'], '1', 'Renders above the target size and shrinks the result.']],
      'Expert picture settings': [['video.accurate_blending', 'Accurate blending', onoff, 'true', 'Closest to the console for transparent effects.'], ['video.fmv_chroma_smoothing', 'Movie colour smoothing', onoff, 'false', 'Removes blocky colours in movies.'],
        ['video.texture_window_batching', 'Texture window batching', onoff, 'false', 'A speed option. Leave it alone unless textures look wrong.'], ['video.pgxp_cpu_mode', 'PGXP CPU mode', onoff, 'false', "Follows 3D precision through more of the game's code."],
        ['video.pgxp_culling', 'PGXP precise culling', onoff, 'false', 'Needs vertex correction.'], ['video.pgxp_seam', 'PGXP seam correction', [['off', 'Off'], ['fine', 'Fine'], ['wide', 'Wide']], 'off', 'Closes thin gaps between polygons.'],
        ['video.pgxp_depth_buffer', 'PGXP depth buffer', onoff, 'false', 'Sorts 3D per pixel. Can break some scenes.'], ['video.pgxp_color_correction', 'PGXP color correction', onoff, 'false', 'Smoother shading on 3D models.'],
        ['video.pgxp_position_fallback', 'PGXP position fallback', onoff, 'true', 'Guesses vertices that could not be followed.'], ['video.pgxp_preserve_projection', 'PGXP keep projection', onoff, 'false', 'Keeps full precision after projection.']],
    },
  };
  const PAD = { a: 'A', b: 'B', x: 'X', y: 'Y', back: 'View', start: 'Menu', leftstick: 'Left stick click', rightstick: 'Right stick click', leftshoulder: 'LB', rightshoulder: 'RB', lefttrigger: 'LT', righttrigger: 'RT',
    dpup: 'D-pad up', dpdown: 'D-pad down', dpleft: 'D-pad left', dpright: 'D-pad right', 'lefty-': 'Left stick up', 'lefty+': 'Left stick down', 'leftx-': 'Left stick left', 'leftx+': 'Left stick right',
    'righty-': 'Right stick up', 'righty+': 'Right stick down', 'rightx-': 'Right stick left', 'rightx+': 'Right stick right', 'lefttrigger+': 'LT', 'righttrigger+': 'RT' };
  const STANDARD = ['a', 'b', 'x', 'y', 'leftshoulder', 'rightshoulder', 'lefttrigger', 'righttrigger', 'back', 'start', 'leftstick', 'rightstick', 'dpup', 'dpdown', 'dpleft', 'dpright'];
  const CODE = { Enter: 'Return', Escape: 'Escape', Backspace: 'Backspace', Tab: 'Tab', Space: 'Space', Minus: '-', Equal: '=', BracketLeft: '[', BracketRight: ']', Backslash: '\\', Quote: "'", Backquote: '`', Period: '.', Slash: '/', CapsLock: 'CapsLock',
    ArrowUp: 'Up', ArrowDown: 'Down', ArrowLeft: 'Left', ArrowRight: 'Right', Insert: 'Insert', Delete: 'Delete', Home: 'Home', End: 'End', PageUp: 'PageUp', PageDown: 'PageDown', ScrollLock: 'ScrollLock', Pause: 'Pause',
    ShiftLeft: 'Left Shift', ShiftRight: 'Right Shift', ControlLeft: 'Left Ctrl', ControlRight: 'Right Ctrl', AltLeft: 'Left Alt', AltRight: 'Right Alt',
    NumpadDivide: 'Keypad /', NumpadMultiply: 'Keypad *', NumpadSubtract: 'Keypad -', NumpadAdd: 'Keypad +', NumpadEnter: 'Keypad Enter', NumpadDecimal: 'Keypad .' };
  const MOUSE = { Mouse1: 'Left mouse', Mouse2: 'Middle mouse', Mouse3: 'Right mouse', Mouse4: 'Mouse 4', Mouse5: 'Mouse 5' };
  // SDL's name of the physical key, whatever the keyboard layout
  const keyName = c => /^Key[A-Z]$/.test(c) ? c[3] : /^Digit\d$/.test(c) ? c[5] : /^F\d+$/.test(c) ? c : /^Numpad\d$/.test(c) ? 'Keypad ' + c[6] : CODE[c];
  const none = v => !v || /^none$/i.test(v);

  let game = null, tab = 0, O = null, grab = null, timer = 0;
  const box = $('#opts'), page = $('#o-page'), help = $('#o-help'), over = $('#o-catch');
  const pair = (group, key, def) => { const v = (O[group][key] ?? def).split(',').map(s => s.trim()).map(s => none(s) ? '' : s); return [v[0] || '', v[1] || '']; };
  const row = (label, control, tip) => `<div class="o" data-tip="${esc(tip || '')}"><span>${esc(label)}</span>${control}</div>`;
  const keyBtn = (g, k, cell, text) => `<button class="key${text ? '' : ' none'}" data-g="${g}" data-k="${k}" data-c="${cell}">${esc(text || 'Not set')}</button>`;

  function bindings(group) {
    const kb = group === 'keys', tip = kb ? 'Click and press a key or mouse button. Right click clears it. Each control can have two.' : 'Click and press a button on your gamepad. Right click clears it. Each control can have two.';
    return Object.entries(BUTTONS).map(([h, l]) => `<h3>${h}</h3>` + l.map(b => {
      const p = pair(group, b[0], b[kb ? 2 : 3]); return row(b[1], `<div class="b">${[0, 1].map(c => keyBtn(group, b[0], c, p[c] && (kb ? MOUSE[p[c]] || p[c] : PAD[p[c].toLowerCase()] || p[c]))).join('')}</div>`, tip);
    }).join('')).join('') + (kb ? '' : '<h3>Sticks</h3>' + setting(['controller.p1_deadzone', 'Stick dead zone', [0, 16000, 500, '%', 100 / 32767], '3277', 'Raise it if a worn stick moves by itself.']));
  }
  function setting([id, label, c, def, tip]) {
    let v = O.settings[id] ?? def;
    if (id === 'video.vsync') v = { true: 'on', false: 'immediate', off: 'immediate' }[v] || v;
    if (id === 'video.fullscreen') v = { true: '1', false: '0' }[v] || v;
    if (Array.isArray(c[0])) return row(label, `<select data-s="${id}" aria-label="${esc(label)}">${c.some(x => x[0] === v) ? '' : `<option selected>${esc(v)}</option>`}${c.map(x => `<option value="${x[0]}"${x[0] === v ? ' selected' : ''}>${esc(x[1])}</option>`).join('')}</select>`, tip);
    const [lo, hi, step, unit, k = 1] = c;
    return row(label, `<div class="sl"><input type="range" data-s="${id}" aria-label="${esc(label)}" min="${lo}" max="${hi}" step="${step}" value="${esc(v)}" data-u="${unit}" data-m="${k}"><output>${show(v, k, unit)}</output></div>`, tip);
  }
  const show = (v, k, u) => +(v * k).toFixed(k > 1 || k < 1 ? 0 : 1) + u;
  const fps = () => !O.fps ? '' : row('Frame interpolation', `<select data-f="on" aria-label="Frame interpolation">${onoff.map(x => `<option value="${x[0]}"${x[0] === String(O.fps.on) ? ' selected' : ''}>${x[1]}</option>`).join('')}</select>`, 'Draws images between two real frames. The game keeps its original speed.')
    + row('Frame rate', `<select data-f="rate" aria-label="Frame rate"${O.fps.on ? '' : ' disabled'}>${[['display', 'Display refresh rate'], ['144', '144'], ['120', '120'], ['60', '60']].map(x => `<option value="${x[0]}"${x[0] === O.fps.rate ? ' selected' : ''}>${x[1]}</option>`).join('')}</select>`, 'Needs a screen that can show it. 60 keeps the original frame rate.');
  function draw(top) {
    box.className = game === 'p1' ? '' : 'two';
    $('#o-games').innerHTML = Object.keys(NAME).filter(g => state().titles[g].ready).map(g => `<button data-game="${g}" aria-pressed="${g === game}">${esc(NAME[g])}</button>`).join('');
    $('#o-tabs').innerHTML = TABS.map((t, i) => `<button data-tab="${i}"${i === tab ? ' aria-current="page"' : ''}>${t}</button>`).join('');
    const name = TABS[tab], y = page.scrollTop;
    page.innerHTML = name === 'Keyboard' ? bindings('keys') : name === 'Gamepad' ? bindings('pad')
      : name === 'Shortcuts' ? '<h3>Shortcuts inside the game</h3>' + HOT.map(([k, l, d]) => { const v = O.hot[k] ?? d; return row(l, `<div class="b one">${keyBtn('hot', k, 0, none(v) ? '' : v)}</div>`, 'Click and press a key; Ctrl, Alt and Shift can be combined. Right click turns it off.'); }).join('')
      : Object.entries(PAGES[name]).map(([h, l]) => `<h3>${h}</h3>` + l.map(s => s === 'fps' ? fps() : setting(s)).join('')).join('');
    page.insertAdjacentHTML('beforeend', '<h3>Reset</h3>' + row('Put this page back to its defaults', '<button class="key" data-o="reset">Restore defaults</button>', 'Only the page you are on changes.'));
    page.scrollTop = top ? 0 : y; help.textContent = 'Changes are saved at once and apply the next time the game starts.';
  }
  const put = async (group, key, value) => { const n = await safe(() => call('set_option', { title: game, group, key, value: String(value) })); if (n) O = n; return !!n; };
  async function bind(group, key, cell, value) {
    if (group === 'hot') { await put('hot', key, value || 'None'); return draw(); }
    const b = Object.values(BUTTONS).flat().find(x => x[0] === key), p = pair(group, key, b[group === 'keys' ? 2 : 3]);
    p[cell] = value; if (p[0] === p[1]) p[1] = '';
    await put(group, key, p.filter(Boolean).join(', ') || (group === 'keys' ? 'None' : 'none')); draw();
  }
  function stop() { grab = null; over.hidden = true; clearInterval(timer); }
  function listen(group, key, cell, label) {
    const until = Date.now() + 8000; grab = { group, key, cell };
    const rest = {}; // sticks and triggers do not always rest at zero
    const pads = () => [...navigator.getGamepads()].filter(p => p && p.mapping === 'standard');
    pads().forEach(p => rest[p.index] = [...p.axes]);
    let clear = false; // a button held from before does not count
    over.hidden = false; clearInterval(timer);
    timer = setInterval(() => {
      const s = Math.ceil((until - Date.now()) / 1000); if (s <= 0) return stop();
      over.firstElementChild.textContent = `${label}\n${group === 'pad' ? (pads().length ? 'Press a button or move a stick on your gamepad' : 'Connect a gamepad and press any button on it') : group === 'hot' ? 'Press the new shortcut' : 'Press a key or a mouse button'}\nEsc cancels (${s})`;
      if (group !== 'pad') return;
      let hit = null;
      for (const p of pads()) {
        const r = rest[p.index] ||= [...p.axes];
        p.buttons.forEach((b, i) => { if ((b.pressed || b.value > .6) && STANDARD[i]) hit ||= STANDARD[i]; });
        ['leftx', 'lefty', 'rightx', 'righty'].forEach((n, i) => { const v = p.axes[i] ?? 0; if (Math.abs(v) > .7 && Math.abs(v - (r[i] ?? 0)) > .4) hit ||= n + (v < 0 ? '-' : '+'); });
      }
      if (!hit) clear = true; else if (clear) { stop(); bind(group, key, cell, hit); }
    }, 40);
  }
  addEventListener('keydown', e => {
    if (box.hidden) return;
    if (!grab) { if (e.key === 'Escape') { e.preventDefault(); if (!e.repeat) close(); } return; }
    e.preventDefault(); e.stopImmediatePropagation(); if (e.repeat) return;
    if (e.key === 'Escape') return stop();
    const { group, key, cell } = grab, n = keyName(e.code);
    if (group === 'pad') return;
    if (group === 'hot' && /^(Shift|Control|Alt|Meta)/.test(e.code)) return; // wait for the real key
    if (!n) return toast('That key cannot be used. Try another one.');
    const full = group === 'hot' ? (e.ctrlKey ? 'Ctrl+' : '') + (e.altKey ? 'Alt+' : '') + (e.shiftKey ? 'Shift+' : '') + (/^Key/.test(e.code) && /^[a-z]$/i.test(e.key) ? e.key.toUpperCase() : n) : n;
    stop(); bind(group, key, cell, full);
  }, true);
  over.addEventListener('mousedown', e => { if (!grab) return; e.preventDefault(); const { group, key, cell } = grab; stop(); if (group === 'keys') bind(group, key, cell, 'Mouse' + (e.button + 1)); });
  box.addEventListener('contextmenu', e => { e.preventDefault(); const b = e.target.closest('[data-g]'); if (b && !grab) bind(b.dataset.g, b.dataset.k, +b.dataset.c, ''); });
  box.addEventListener('click', async e => {
    const b = e.target.closest('button'); if (!b) return; const d = b.dataset;
    if (d.o === 'close') return close();
    if (d.game) return show_(d.game);
    if (d.tab) { tab = +d.tab; return draw(true); }
    if (d.g) return listen(d.g, d.k, +d.c, b.closest('.o').firstElementChild.textContent);
    if (d.o === 'reset') {
      const name = TABS[tab]; b.disabled = true;
      const jobs = name === 'Shortcuts' ? HOT.map(h => ['hot', h[0], h[2]])
        : name === 'Keyboard' || name === 'Gamepad' ? Object.values(BUTTONS).flat().map(x => name === 'Keyboard' ? ['keys', x[0], x[2]] : ['pad', x[0], x[3]]).concat(name === 'Gamepad' ? [['settings', 'controller.p1_deadzone', '3277']] : [])
        : Object.values(PAGES[name]).flat().flatMap(s => s === 'fps' ? (O.fps ? [['fps', 'on', 'true'], ['fps', 'rate', '120']] : []) : [['settings', s[0], s[3]]]);
      let ok = true; for (const j of jobs) if (!(ok = await put(...j))) break;
      draw(); if (ok) toast(name + ' defaults restored.', true);
    }
  });
  box.addEventListener('input', e => { const i = e.target; if (i.type === 'range') i.nextElementSibling.textContent = show(i.value, +i.dataset.m, i.dataset.u); });
  box.addEventListener('change', async e => { const d = e.target.dataset; if (d.s) await put('settings', d.s, e.target.value); else if (d.f) await put('fps', d.f, e.target.value); else return; const key = d.s ? `[data-s="${d.s}"]` : `[data-f="${d.f}"]`; draw(); page.querySelector(key)?.focus({ preventScroll: true }); });
  for (const ev of ['mouseover', 'focusin']) page.addEventListener(ev, e => { const t = e.target.closest('.o')?.dataset.tip; if (t) help.textContent = t; });
  async function show_(g) { const n = await safe(() => call('options', { title: g })); if (!n) return; game = g; O = n; const was = box.hidden; box.hidden = false; draw(true); if (was) $('#o-tabs [aria-current]').focus(); }
  function close() { stop(); box.hidden = true; refresh(); }
  return { open: show_ };
};
