"""Stops game data, private paths and stray files from being committed. Looks at
every file git would track: check_repo.py"""
import gzip, json, os, re, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); os.chdir(ROOT)
KINDS = {'.rs', '.py', '.js', '.css', '.html', '.c', '.h', '.cpp', '.toml', '.json', '.md', '.txt', '.ini', '.lock', '.yml', '.desktop', '.gz', '.png', '.ico', '.ttf', ''}
PLACES = {'.png': ('app/icons/', 'docs/images/'), '.ico': ('app/icons/',), '.ttf': ('app/ui/fonts/',), '.gz': ('recipes/',)}
MAGIC = [b'\x00' + b'\xff' * 10 + b'\x00', b'PS-X EXE', b'MZ', b'\x7fELF', b'\x01CD001', b'MComprHD']
PRIVATE = re.compile(r'[A-Za-z]:[\\/]+Users[\\/]+\w|/home/\w|/c/Users/|gh[pousr]_[A-Za-z0-9]{20}|github_pat_|-----BEGIN [A-Z ]*PRIVATE KEY')
bad = []
files = subprocess.run(['git', 'ls-files', '-co', '--exclude-standard', '-z'], capture_output=True, check=True).stdout.decode().split('\0')
for f in filter(os.path.isfile, filter(None, files)):
    ext = os.path.splitext(f)[1].lower(); data = open(f, 'rb').read(); say = lambda why: bad.append(f'{f}: {why}')
    if ext not in KINDS: say('file type not allowed')
    if ext in PLACES and not f.startswith(PLACES[ext]): say('not the place for this kind of file')
    if len(data) > 600_000: say(f'{len(data)} bytes is too large')
    if any(data.startswith(m) for m in MAGIC): say('looks like a disc image or a program')
    if ext in ('.png', '.ico', '.ttf'): continue
    if ext == '.gz':
        data = gzip.decompress(data); doc = json.loads(data)
        lit = sum(len(h) // 2 for bs in doc['files'].values() for b in bs for _, h in b['lit'])
        if lit > 1024: say(f'{lit} literal bytes; a recipe should only hold positions')
        if b'bytes_b64' in data: say('contains captured code')
    text = data.decode('utf-8', 'replace')
    if f != 'tools/check_repo.py' and PRIVATE.search(text): say('private path or credential: ' + PRIVATE.search(text).group()[:30])
    if ext in ('.c', '.h', '.cpp') and len(re.findall(r'0x[0-9A-Fa-f]{2}\b', text)) > 600: say('large byte table')
print('\n'.join(bad) or f'{len(files) - 1} files checked, all clean'); sys.exit(bool(bad))
