"""Builds dist/Philemon.exe: the launcher with the whole payload glued to its end.

    python tools/setup.py && python tools/release.py

Needs a Rust toolchain (rustup). The result contains no game data."""
import os, subprocess, tarfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); os.chdir(ROOT)


def clean(i):
    if '__pycache__' in i.name or i.name.endswith('.pyc') or '/recompiler/build' in i.name: return None
    i.uid = i.gid = 0; i.uname = i.gname = ''; i.mtime = 1766361600; return i


os.makedirs('dist', exist_ok=True)
home = os.path.expanduser('~')  # keep the builder's own folders out of the program
env = dict(os.environ, RUSTFLAGS=f'--remap-path-prefix={home}=home --remap-path-prefix={ROOT}=philemon')
subprocess.run(['cargo', 'build', '--release', '--locked', '--features', 'custom-protocol'], cwd='app', check=True, env=env)
exe, tar = os.path.join('app', 'target', 'release', 'Philemon.exe'), os.path.join('dist', 'payload.tar')
with tarfile.open(tar, 'w', format=tarfile.PAX_FORMAT) as t:
    for n in sorted(os.listdir('payload')): t.add('payload/' + n, n, filter=clean)
subprocess.run([exe, '--squeeze', tar, tar + '.zst'], check=True)
subprocess.run([exe, '--pack', tar + '.zst', os.path.join('dist', 'Philemon.exe')], check=True)
os.remove(tar); os.remove(tar + '.zst')
print('dist/Philemon.exe', os.path.getsize('dist/Philemon.exe') >> 20, 'MB')
