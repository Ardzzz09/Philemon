"""Philemon build engine. Runs inside the bundled Python; the window talks to it
through JSON lines on stdout.

  forge.py identify <disc file>
  forge.py build --title p1 --disc <file> --work <dir> --dest <dir>
"""
import argparse, base64, glob, gzip, hashlib, json, os, re, shutil, struct, subprocess, sys, threading, time
import concurrent.futures

HERE = os.path.dirname(os.path.abspath(__file__))
ENGINE = os.path.join(HERE, 'engine', 'psxrecomp')
TOOLS = os.path.join(HERE, 'toolchain')
TITLES = {
    'p1': dict(serial='SLUS_003.39', folder='Persona', exe='Persona.exe', gid='SLUS-00339', size=707025312),
    'p2': dict(serial='SLUS_011.58', folder='Persona 2 Eternal Punishment', exe='Persona_2_-_Eternal_Punishment.exe', gid='SLUS-01158', size=None),
    'p2b': dict(serial='SLUS_013.39', folder='Persona 2 Bonus Disc', exe='Persona_2_-_Eternal_Punishment__USA___Bonus_Disc_.exe', gid='SLUS-01339', size=None),
}

def say(**k):
    sys.stdout.write(json.dumps(k, ensure_ascii=True) + '\n'); sys.stdout.flush()

class Fail(Exception):
    def __init__(self, code, detail=''): super().__init__(code); self.code, self.detail = code, detail

# ---------------------------------------------------------------- disc
def track1(path):
    """data track behind a .cue, or the file itself"""
    if path.lower().endswith('.cue'):
        txt = open(path, encoding='utf-8', errors='replace').read()
        m = re.search(r'FILE\s+"([^"]+)"', txt) or re.search(r'FILE\s+(\S+)', txt)
        if not m: raise Fail('cue_empty')
        p = os.path.join(os.path.dirname(path), m.group(1))
        if not os.path.isfile(p): raise Fail('cue_missing_bin', m.group(1))
        return p
    return path

def identify(path):
    if not os.path.isfile(path): raise Fail('no_file')
    if path.lower().endswith('.chd'):
        return dict(title=None, chd=True)        # checked later by the engine
    p = track1(path)
    with open(p, 'rb') as f:
        head = f.read(16)
        raw = head[:12] == b'\0' + b'\xff' * 10 + b'\0'
        ss, off = (2352, 24) if raw else (2048, 0)
        def sec(n, c=1):
            out = b''
            for i in range(c): f.seek((n + i) * ss + off); out += f.read(2048)
            return out
        pvd = sec(16)
        if pvd[1:6] != b'CD001': raise Fail('not_ps1')
        lba, size = struct.unpack_from('<I', pvd, 158)[0], struct.unpack_from('<I', pvd, 166)[0]
        root = sec(lba, max(1, min(16, size // 2048)))
    for t, d in TITLES.items():
        if d['serial'].encode() in root:
            if not raw: raise Fail('need_raw')
            return dict(title=t, chd=False)
    m = re.search(rb'S[CL][A-Z]{2}_\d{3}\.\d\d', root)
    raise Fail('other_game', m.group().decode() if m else '')

# ---------------------------------------------------------------- running tools
def child_env(work):
    e = {k: v for k, v in os.environ.items() if not k.upper().startswith(('PYTHON', 'CC', 'CXX', 'CMAKE', 'RETCOMM', 'PSXRECOMP', 'MSYS', 'MINGW'))}
    sysroot = os.environ.get('SystemRoot', r'C:\Windows')
    e['CCACHE_DISABLE'] = '1'  # leave no cache in the player's profile
    e['Python3_ROOT_DIR'] = os.path.join(TOOLS, 'python')  # ours, never the one installed on the PC
    e['PATH'] = os.pathsep.join([os.path.join(TOOLS, 'bin'), os.path.join(TOOLS, 'python'), sysroot + r'\System32', sysroot, sysroot + r'\System32\WindowsPowerShell\v1.0'])
    tmp = os.path.join(work, 'tmp'); os.makedirs(tmp, exist_ok=True)
    dep = os.path.join(TOOLS, 'deps')
    e.update(TEMP=tmp, TMP=tmp, PSXRECOMP_TOOLCHAIN_DIR=TOOLS, RETCOMM_TOOLCHAIN_DIR=TOOLS, PSX_DEPS_OFFLINE='1', PYTHONNOUSERSITE='1',
             PYTHONUTF8='1', PYTHONIOENCODING='utf-8', PYTHONDONTWRITEBYTECODE='1', CCACHE_DISABLE='1', ZLIB_ROOT=dep,
             SDL3_DIR=os.path.join(dep, 'lib', 'cmake', 'SDL3'))
    return e

def run(cmd, cwd, env, logf, on_line=None, code='tool_failed'):
    logf.write('\n$ ' + subprocess.list2cmdline(cmd) + '\n'); logf.flush()
    p = subprocess.Popen(cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                         creationflags=0x08000000 | 0x00004000)       # no window, below-normal priority
    tail = []
    for b in p.stdout:
        s = b.decode('utf-8', 'replace').rstrip()
        logf.write(s + '\n'); tail = (tail + [s])[-12:]
        if on_line: on_line(s)
    logf.flush()
    if p.wait(): raise Fail(code, '\n'.join(tail))

def link(src, dst):
    """directory junction (no admin rights needed); a copy where the disk has none"""
    try:
        import _winapi
        _winapi.CreateJunction(src, dst)
    except OSError: shutil.copytree(src, dst)

def clean(work):
    """never walk through a junction: drop the links first, then the folder"""
    for n in ('psxrecomp', 'recomp-ui'):
        p = os.path.join(work, 'project', n)
        if os.path.isjunction(p): os.rmdir(p)
    shutil.rmtree(work, ignore_errors=True)

# ---------------------------------------------------------------- recipes
def rebuild_captures(title, binfile, out):
    """overlay captures (code the game loads at run time) from the player's disc"""
    doc = json.load(gzip.open(os.path.join(HERE, 'recipes', title + '.json.gz')))
    bios = open(os.path.join(ENGINE, 'bios', 'openbios.bin'), 'rb').read()
    f = open(binfile, 'rb')
    def disc(at, n):
        r = bytearray(); s, o = divmod(at, 2048)
        while len(r) < n: f.seek(s * 2352 + 24 + o); r += f.read(2048 - o); s += 1; o = 0
        return bytes(r[:n])
    os.makedirs(out, exist_ok=True); res = []
    for name, blocks in doc['files'].items():
        L = []
        for b in blocks:
            buf = bytearray(b['n'])
            for at, n, s, o in reversed(b['ops']):        # the largest copies win
                buf[at:at + n] = bios[o:o + n] if doc['sources'][s]['t'] == 'bios' else disc(o, n)
            for at, hx in b['lit']: v = bytes.fromhex(hx); buf[at:at + len(v)] = v
            if hashlib.sha256(buf).hexdigest() != b['sha256']: raise Fail('recipe_mismatch', b['meta'].get('load_addr', ''))
            L.append(dict(b['meta'], bytes_b64=base64.b64encode(buf).decode()))
        p = os.path.join(out, name); json.dump(L, open(p, 'w')); res.append(p)
    for name, d in doc.get('extra', {}).items(): json.dump(d, open(os.path.join(out, name), 'w'))
    f.close(); return res

# ---------------------------------------------------------------- modules
def cores(): return max(1, (os.cpu_count() or 4) - 2)

def ram_gb():
    import ctypes
    class M(ctypes.Structure):
        _fields_ = [('n', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(k, ctypes.c_ulonglong) for k in ('total', 'avail', 'a', 'b', 'c', 'd', 'e')]
    m = M(); m.n = ctypes.sizeof(m); ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m)); return m.avail / 2 ** 30

def modules(caps, work, cache, overlays, proj, env, logf, frac):
    """The engine compiles the blocks of one region strictly in turn, which takes over half an hour. Side by side:
    1. every block on its own (its modules are named and checked by content);
    2. the entries one block teaches about another. The engine freezes what it learns from before this phase,
       so each receiving block can be done by its own process (PHILEMON_SHARD, see tools/patch_engine.py)."""
    blocks = [(c, b) for c in caps for b in json.load(open(c))]
    lock = threading.Lock(); n = len(blocks) or 1; done = [0]
    w = max(1, min(cores(), int(ram_gb() / 1.2)))
    def tick():
        with lock: done[0] += 1; frac(done[0] / (2 * n))
    def merge(d):
        for f in glob.glob(os.path.join(d, 'cache', '**', '*'), recursive=True):
            if not f.endswith(('.dll', '.ranges', '.pair-lock')): continue
            o = os.path.join(cache, os.path.relpath(f, os.path.join(d, 'cache')))
            with lock:
                os.makedirs(os.path.dirname(o), exist_ok=True)
                if not os.path.exists(o): shutil.copy2(f, o)
    def go(d, c, e):
        with open(os.path.join(d, 'log'), 'wb') as log:
            r = subprocess.run(overlays(c, os.path.join(d, 'cache'), 1), cwd=proj, env=e, stdout=log, stderr=log, stdin=subprocess.DEVNULL, creationflags=0x08004000).returncode
        t = open(os.path.join(d, 'log'), encoding='utf-8', errors='replace').read()
        with lock: logf.write('\n---- %s -> %d\n%s' % (d, r, t)); logf.flush()
        return r, t
    def alone(j):
        i, (c, b) = j; d = os.path.join(work, 'mod', 'a%d' % i); os.makedirs(d)
        f = os.path.join(d, 'c.json')
        with open(f, 'w') as o: json.dump([b], o)
        r, t = go(d, f, env); merge(d); shutil.rmtree(d, ignore_errors=True); tick(); return t
    def cross(j):
        c, i, k = j; d = os.path.join(work, 'mod', 'b%d' % i); shutil.copytree(cache, os.path.join(d, 'cache'))
        go(d, c, dict(env, PHILEMON_SHARD='%d/%d' % (i, k))); tick(); return d
    t0 = time.time(); blocks.sort(key=lambda j: -len(j[1]['bytes_b64']))
    with concurrent.futures.ThreadPoolExecutor(w) as ex: res = list(ex.map(alone, enumerate(blocks)))
    if not glob.glob(os.path.join(cache, '**', '*.dll'), recursive=True): raise Fail('modules_failed', res[0][-1500:])
    t1 = time.time()
    for c in caps:
        k = min(w, len(json.load(open(c))))  # every process reads all the blocks first: no more than fit at once
        with concurrent.futures.ThreadPoolExecutor(w) as ex: ds = list(ex.map(cross, [(c, i, k) for i in range(k)]))
        for d in ds: merge(d); shutil.rmtree(d, ignore_errors=True)
    logf.write('\nmodules: %d blocks, %d at a time, %.0fs alone + %.0fs crossed\n' % (n, w, t1 - t0, time.time() - t1)); logf.flush()

# ---------------------------------------------------------------- build
STEPS = [('check', 6), ('translate', 10), ('compile', 52), ('modules', 28), ('install', 4)]

def build(a):
    T = TITLES[a.title]; t0 = time.time()
    work = os.path.join(a.work, a.title); dest = a.dest
    clean(work)
    os.makedirs(work, exist_ok=True); os.makedirs(dest, exist_ok=True)
    logp = os.path.join(a.work, 'build-%s.log' % a.title); logf = open(logp, 'w', encoding='utf-8')
    env = child_env(a.work); py = os.path.join(TOOLS, 'python', 'python.exe'); cli = os.path.join(ENGINE, 'psxrecomp_cli.py')
    proj = os.path.join(work, 'project'); shutil.copytree(os.path.join(HERE, 'titles', a.title), proj)
    for n in ('psxrecomp', 'recomp-ui'): link(os.path.join(HERE, 'engine', n), os.path.join(proj, n))
    state = dict(base=0, span=0, last=-1)
    def step(name):
        b = 0
        for n, w in STEPS:
            if n == name: state.update(base=b, span=w, last=-1); break
            b += w
        say(ev='step', step=name, pct=b)
        logf.write('\n==== %s  %.0fs\n' % (name, time.time() - t0)); logf.flush()
    def frac(x):
        p = round(state['base'] + state['span'] * max(0, min(1, x)), 1)
        if p > state['last']: state['last'] = p; say(ev='pct', pct=p)

    step('check')
    got = identify(a.disc)
    if got['title'] and got['title'] != a.title: raise Fail('wrong_disc', got['title'])
    if shutil.disk_usage(work).free < 6 << 30: raise Fail('disk_space')
    run([py, cli, 'verify-disc', '--project-root', proj, '--config', os.path.join(proj, 'game.toml'), '--disc', a.disc], proj, env, logf, code='bad_dump')

    step('translate')
    C = ['--project-root', proj, '--config', os.path.join(proj, 'game.toml')]
    shutil.rmtree(os.path.join(ENGINE, 'recompiler', 'build'), ignore_errors=True)  # it remembers the previous title's path
    def gl(s):
        m = re.match(r'\[(\d+)/(\d+)\]', s)
        if m: frac(.1 + .7 * int(m.group(1)) / int(m.group(2)))
    run([py, cli, 'generate'] + C + ['--disc', a.disc], proj, env, logf, gl, 'generate_failed')
    binf = glob.glob(os.path.join(proj, 'disc', '*.bin'))
    if not binf: raise Fail('bad_dump', 'no working image')
    caps = rebuild_captures(a.title, binf[0], os.path.join(work, 'captures'))

    step('compile')
    bd = os.path.join(proj, 'build', 'rel')
    root = os.path.join(proj, 'psxrecomp').replace('\\', '/')
    run([py, cli, 'rebuild'] + C + ['--build-dir', bd, '--no-pgo', '--disc', a.disc] + ['--cmake-extra=-D' + d for d in (
        'Python3_EXECUTABLE=' + os.path.join(TOOLS, 'python', 'python.exe').replace('\\', '/'), 'Python3_FIND_REGISTRY=NEVER',
        'PSXRECOMP_ROOT=' + root, 'PSX_BUILD_MODE=quick', 'PSX_TITLE_MANIFEST=title.toml',
        'CMAKE_BUILD_TYPE=Release', 'PSX_DEBUG_TOOLS=OFF', 'PSX_DEPS_OFFLINE=ON')], proj, env, logf, gl, 'compile_failed')

    step('modules')
    rec = os.path.join(ENGINE, 'recompiler', 'build', 'psxrecomp-game.exe')
    cache = os.path.join(work, 'cache')
    def overlays(c, out, jobs):
        return [py, os.path.join(ENGINE, 'tools', 'compile_overlays.py'), '--captures', c, '--game-toml', os.path.join(proj, 'game.toml'), '--recompiler', rec,
                '--runtime-include', os.path.join(ENGINE, 'runtime', 'include'), '--out-dir', out, '--gcc', os.path.join(TOOLS, 'bin', 'gcc.exe'), '--jobs', str(jobs)]
    if a.title == 'p1': modules(caps, work, cache, overlays, proj, env, logf, frac)   # checked: same 6996 entries as in turn
    else:   # small blocks: in turn is quicker, and side by side would lose a few entries that need several blocks at once
        n = [0]
        def ol(s):
            if s.startswith(('Overlay  ', '  compile')): n[0] += 1; frac(1 - .985 ** n[0])
        for c in caps: run(overlays(c, cache, cores()), proj, env, logf, ol, 'modules_failed')

    step('install')
    install(T, proj, bd, cache, dest)
    logf.close()
    if not a.keep: clean(work)
    say(ev='done', title=a.title, dest=dest, exe=os.path.join(dest, T['exe']), seconds=round(time.time() - t0))

def install(T, proj, bd, cache, dest):
    """program files are replaced; saves, settings and controls are kept"""
    cp = lambda s, d: shutil.copy2(s, d)
    exe = os.path.join(bd, T['exe'])
    if not os.path.isfile(exe): raise Fail('compile_failed', T['exe'])
    for d in ('saves', 'mods', 'cache'): os.makedirs(os.path.join(dest, d), exist_ok=True)
    try: cp(exe, dest)
    except PermissionError: raise Fail('game_running')
    for f in ('libc++.dll', 'libunwind.dll'): cp(os.path.join(TOOLS, 'bin', f), dest)
    for d in ('assets', 'bios'): shutil.copytree(os.path.join(bd, d), os.path.join(dest, d), dirs_exist_ok=True)
    cp(os.path.join(proj, 'game.toml'), dest)
    b = os.path.join(dest, 'mods', 'bundled'); shutil.rmtree(b, ignore_errors=True); shutil.copytree(os.path.join(bd, 'mods', 'bundled'), b)
    c = os.path.join(dest, 'cache', T['gid']); shutil.rmtree(c, ignore_errors=True); shutil.copytree(os.path.join(cache, T['gid']), c)
    o = os.path.join(dest, 'overlay_toolchain'); shutil.rmtree(o, ignore_errors=True); shutil.copytree(os.path.join(ENGINE, 'overlay_toolchain'), o)
    L = os.path.join(dest, 'licenses'); shutil.copytree(os.path.join(HERE, 'licenses'), L, dirs_exist_ok=True)
    for f in ('input.ini', 'keybinds.ini'):
        if not os.path.exists(os.path.join(dest, f)): cp(os.path.join(proj, f), dest)
    def first(name, txt):
        p = os.path.join(dest, name)
        if not os.path.exists(p): open(p, 'w', encoding='utf-8', newline='\n').write(txt)
    first('settings.toml', '[video]\nfullscreen = 1\nvsync = true\ninternal_resolution = "6x"\n')
    first('config.ini', '[KeyMap]\nTurbo = None\nTurboToggle = None\n')
    first(os.path.join('mods', 'state.toml'), 'format_version = 2\n\n[[feature]]\npackage_id = "%s.diagnostics"\nid = "recording"\nenabled = false\n\n'
          '[[feature]]\npackage_id = "psx.integration.playable-replays"\nid = "playable-replays"\nenabled = false\n' % T['gid'].lower())

def main():
    ap = argparse.ArgumentParser(); s = ap.add_subparsers(dest='cmd', required=True)
    i = s.add_parser('identify'); i.add_argument('path')
    b = s.add_parser('build'); b.add_argument('--title', required=True, choices=TITLES)
    for k in ('disc', 'work', 'dest'): b.add_argument('--' + k, required=True)
    b.add_argument('--keep', action='store_true')
    a = ap.parse_args()
    try:
        if a.cmd == 'identify': say(ev='disc', **identify(a.path))
        else: build(a)
    except Fail as e: say(ev='error', code=e.code, detail=e.detail[-1500:]); return 1
    except Exception as e: say(ev='error', code='internal', detail='%s: %s' % (type(e).__name__, e)); return 1
    return 0

if __name__ == '__main__': sys.exit(main())
