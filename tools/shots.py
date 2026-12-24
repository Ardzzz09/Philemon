"""Pictures of the launcher for the documentation, made with headless Edge and a
fake backend, so they show only Philemon's own interface: shots.py [outdir]"""
import os, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); UI = os.path.join(ROOT, 'app', 'ui').replace('\\', '/') + '/'
EDGE = os.path.join(os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)'), r'Microsoft\Edge\Application\msedge.exe')
out = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'docs', 'images')); os.makedirs(out, exist_ok=True)
MOCK = '''<script>
const mk = o => Object.assign({disc: '', discOk: false, dest: 'C:\\\\Games\\\\Persona', ready: false, res: '6x', full: true}, o);
const ST = {busy: false, titles: {p1: mk({disc: 'C:\\\\Discs\\\\Persona (USA).cue', discOk: true, ready: %(ready)s}), p2: mk({disc: 'C:\\\\Discs\\\\Persona 2 - Eternal Punishment (USA).cue', discOk: true, ready: %(ready)s, dest: 'C:\\\\Games\\\\Persona 2 Eternal Punishment'}), p2b: mk({dest: 'C:\\\\Games\\\\Persona 2 Bonus Disc'})}};
const OP = {settings: {'video.internal_resolution': '6x', 'video.vsync': 'on'}, keys: {cross: 'X, Mouse1'}, pad: {}, hot: {}, fps: {on: true, rate: '120'}};
const put = a => { if (a.group === 'fps') OP.fps[a.key] = a.key === 'on' ? a.value === 'true' : a.value; else OP[a.group][a.key] = a.value; (window.LOG ||= []).push([a.group, a.key, a.value]); return structuredClone(OP); };
let H; window.__TAURI__ = {core: {invoke: async (c, a) => c === 'state' ? ST : c === 'options' ? OP : c === 'set_option' ? put(a) : null}, event: {listen: (n, f) => { if (n === 'forge') H = f; }}, dialog: {}, window: {getCurrentWindow: () => ({})}};
const click = s => document.querySelector(s).click(), key = (k, code) => document.dispatchEvent(new KeyboardEvent('keydown', {key: k, code, bubbles: true, cancelable: true}));
setTimeout(async () => { const later = () => new Promise(r => setTimeout(r, 120)); %(act)s }, 400);
</script>'''
CASES = {
    'home': '',
    'persona-1': "click('#open1');",
    'persona-2': "click('#open2');",
    'building': "click('#open2'); click('#panel2 .go'); await later(); H({payload: {ev: 'step', step: 'compile', pct: 44}});",
    'settings-keyboard': "click('#open1'); key('Escape', 'Escape');",
    'settings-display': "click('#open2'); key('Escape', 'Escape'); await later(); click('[data-tab=\"3\"]');",
}
if __name__ == '__main__':
    src = open(UI + 'index.html', encoding='utf-8').read().replace('<head>', '<head><style>*{transition:none!important}</style><base href="file:///' + UI + '">')
    tmp = tempfile.mkdtemp()

    def shot(c):
        n, act = c; h = os.path.join(tmp, n + '.html')
        open(h, 'w', encoding='utf-8').write(src.replace('<script src="options.js">', MOCK % dict(act=act, ready='false' if n == 'building' else 'true') + '<script src="options.js">'))
        subprocess.run([EDGE, '--headless=new', '--disable-gpu', '--hide-scrollbars', '--allow-file-access-from-files', '--window-size=1200,740', '--force-device-scale-factor=1', '--virtual-time-budget=3500',
                        '--user-data-dir=' + os.path.join(tmp, n), '--screenshot=' + os.path.join(out, n + '.png'), 'file:///' + h.replace('\\', '/')], capture_output=True, timeout=90)
    with ThreadPoolExecutor(3) as ex: list(ex.map(shot, CASES.items()))
    shutil.rmtree(tmp, ignore_errors=True); print(os.listdir(out))
