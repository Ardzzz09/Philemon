"""Collects everything the builder needs into payload/ (never committed).

    python tools/setup.py [--force]

Downloads, at pinned versions checked by commit or SHA-256:
  * psxrecomp and recomp-ui, the recompiler and its interface library
  * the RetroPorting toolchain (LLVM-MinGW, CMake, Ninja, SDL3, Python)
  * libwebp, the one source archive the engine would otherwise fetch by itself
and adds the title projects, recipes and builder of this repository.
No game data is downloaded, needed or produced here. Needs git and Python 3.10+.
"""
import argparse, hashlib, os, re, shutil, stat, subprocess, sys, urllib.request, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE, OUT = os.path.join(ROOT, '.cache'), os.path.join(ROOT, 'payload')
GIT = 'https://github.com/RetroPortingToolKit/'
ENGINE = {'psxrecomp': 'e33f267bbf22badaea316617108091f372dc3946', 'recomp-ui': '3a17a835e7a75f8e6d1a44ba0618a409d792737b'}
TOOLCHAIN = (GIT + 'RetroPorting-Toolchains/releases/download/v1.0.14/cmake-clang-v1-windows-x64.zip',
             '28da9742385e7ff875b3d9311e8ed89dbdc84f27b6ecba2bc0d0acc11f6d2b4d')
TITLES = {'p1': 'persona1', 'p2': 'persona2', 'p2b': 'bonus'}
SKIP = {'.git', '__pycache__', 'docs', '.github', 'node_modules'}


def remove(path):
    def unlock(f, p, _): os.chmod(p, stat.S_IWRITE); f(p)
    if os.path.isdir(path): shutil.rmtree(path, onerror=unlock)


def fetch(url, sha, path):
    ok = lambda: hashlib.sha256(open(path, 'rb').read()).hexdigest() == sha
    if not (os.path.exists(path) and ok()):
        print('download', url, flush=True); urllib.request.urlretrieve(url, path)
        if not ok(): os.remove(path); sys.exit('checksum mismatch: ' + url)
    return path


def tree(src, dst, skip_dirs=frozenset(), skip_file=lambda rel: False):
    remove(dst); n = 0
    for r, ds, fs in os.walk(src):
        rel = os.path.relpath(r, src).replace('\\', '/'); rel = '' if rel == '.' else rel + '/'
        ds[:] = [d for d in ds if d not in SKIP and rel + d not in skip_dirs]
        for f in fs:
            if f.endswith('.pyc') or f == '.git' or skip_file(rel + f): continue
            os.makedirs(os.path.join(dst, rel), exist_ok=True); shutil.copy2(os.path.join(r, f), os.path.join(dst, rel, f)); n += 1
    print(os.path.relpath(dst, ROOT), n, 'files', flush=True)


def git(*a, cwd=None): subprocess.run(['git', '-c', 'core.autocrlf=false', '-c', 'core.longpaths=true', *a], cwd=cwd, check=True)


def engine():
    for name, commit in ENGINE.items():
        d = os.path.join(CACHE, name)
        if not os.path.isdir(os.path.join(d, '.git')): git('clone', '--filter=blob:none', '--no-checkout', GIT + name + '.git', d)
        have = subprocess.run(['git', 'cat-file', '-e', commit + '^{commit}'], cwd=d, capture_output=True).returncode == 0
        if not have: git('fetch', 'origin', commit, cwd=d)
        git('checkout', '--quiet', '--force', commit, cwd=d)
        git('submodule', 'update', '--init', '--recursive', '--jobs', '8', cwd=d)
    e = os.path.join(OUT, 'engine', 'psxrecomp')
    tree(os.path.join(CACHE, 'psxrecomp'), e, {'recompiler/build', 'tools/tests', 'accuracy', 'tools/duckstation', 'tools/tasreplays'})
    tree(os.path.join(CACHE, 'recomp-ui'), os.path.join(OUT, 'engine', 'recomp-ui'), {'build'})
    for line in open(os.path.join(e, 'third_party', 'deps.manifest'), encoding='utf-8'):   # builds work with no network
        c = line.split()
        if len(c) == 4 and c[0] == 'psx_libwebp': shutil.copy2(fetch(c[3], c[2], os.path.join(CACHE, c[1])), os.path.join(e, 'third_party', c[1]))
    subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'patch_engine.py'), os.path.join(OUT, 'engine')], check=True)


def toolchain():
    d = os.path.join(CACHE, 'toolchain'); mark = os.path.join(d, '.sha256')
    if not (os.path.exists(mark) and open(mark).read() == TOOLCHAIN[1]):
        z = fetch(*TOOLCHAIN, os.path.join(CACHE, 'toolchain.zip')); remove(d)
        with zipfile.ZipFile(z) as f: f.extractall(d)
        open(mark, 'w').write(TOOLCHAIN[1])
    root = next(r for r, ds, fs in os.walk(d) if os.path.isfile(os.path.join(r, 'bin', 'cmake.exe')))
    other = re.compile(r'^(aarch64|arm64ec|armv7|i686)-')
    unused = re.compile(r'^(lldb|liblldb|clangd|clang-tidy|clang-format|llvm-(pdbutil|cov|ml|lib)|.*w64-mingw32uwp-|libclang_rt\.asan|git-clang|run-clang|scan-build|intercept|analyze-build)')

    def skip(rel):                                      # x64 only, no debugger, no tidy: about half the size
        b = rel.rsplit('/', 1)[-1]
        if rel.startswith('bin/') and (other.match(b) or unused.match(b)): return True
        if rel.startswith('lib/clang/') and '/lib/' in rel[10:]: return not re.search(r'windows/libclang_rt\.(builtins|profile)-x86_64', rel)
        return False
    tree(root, os.path.join(OUT, 'toolchain'), {'aarch64-w64-mingw32', 'arm64ec-w64-mingw32', 'armv7-w64-mingw32', 'i686-w64-mingw32', 'share/man', 'share/vim',
         'share/emacs', 'python/tcl', 'python/Lib/test', 'python/Lib/idlelib', 'python/Lib/tkinter', 'python/Lib/ensurepip'}, skip)


def own():
    """the parts that live in this repository"""
    for t, d in TITLES.items():
        T = os.path.join(OUT, 'titles', t); tree(os.path.join(ROOT, 'titles', d), T)
        os.makedirs(os.path.join(T, 'src', 'mods'), exist_ok=True)
        for f in os.listdir(os.path.join(ROOT, 'titles', 'common')): shutil.copy2(os.path.join(ROOT, 'titles', 'common', f), os.path.join(T, 'src', 'mods'))
    tree(os.path.join(ROOT, 'recipes'), os.path.join(OUT, 'recipes'), skip_file=lambda f: not f.endswith('.gz'))
    shutil.copy2(os.path.join(ROOT, 'builder', 'forge.py'), OUT)
    L = os.path.join(OUT, 'licenses'); os.makedirs(L, exist_ok=True); e = os.path.join(OUT, 'engine', 'psxrecomp')
    shutil.copy2(os.path.join(ROOT, 'LICENSE'), os.path.join(L, 'philemon-LICENSE.txt'))
    for a, b in (('LICENSE', 'psxrecomp-LICENSE.txt'), ('PERMISSIONS.md', 'psxrecomp-PERMISSIONS.md'), ('THIRD_PARTY_ATTRIBUTION.md', 'psxrecomp-THIRD_PARTY_ATTRIBUTION.md'), ('bios/OpenBIOS.LICENSE', 'OpenBIOS-LICENSE.txt')):
        shutil.copy2(os.path.join(e, a), os.path.join(L, b))
    shutil.copy2(os.path.join(OUT, 'engine', 'recomp-ui', 'LICENSE'), os.path.join(L, 'recomp-ui-LICENSE.txt'))
    for f in os.listdir(os.path.join(ROOT, 'app', 'ui', 'fonts')):
        if f.endswith('-OFL.txt'): shutil.copy2(os.path.join(ROOT, 'app', 'ui', 'fonts', f), L)


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--force', action='store_true', help='rebuild payload/ from scratch')
    a = ap.parse_args(); os.makedirs(CACHE, exist_ok=True)
    if a.force: remove(OUT)
    os.makedirs(OUT, exist_ok=True)
    if not os.path.isdir(os.path.join(OUT, 'engine', 'recomp-ui')): engine()
    if not os.path.isfile(os.path.join(OUT, 'toolchain', 'bin', 'cmake.exe')): toolchain()
    own(); print('payload ready')
