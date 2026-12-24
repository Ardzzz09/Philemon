"""Small changes to the engine copy that travels in the payload. Safe to run twice. patch_engine.py <engine dir>"""
import re, sys
E = sys.argv[1] + '/psxrecomp/tools/'


def ed(f, a, b, mark):
    s = open(E + f, encoding='utf-8', newline='').read(); nl = '\r\n' in s; s = s.replace('\r\n', '\n')
    if mark in s: return
    s, n = re.subn(a, lambda m: b, s, count=1, flags=re.S); assert n == 1, f
    open(E + f, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if nl else s); print('patched', f)


# players have no git
ed('title_build_data.py', r"revision = subprocess\.run\(.*?or 'nogit'", "revision = 'nogit'  # Philemon: players have no git", 'Philemon')
# recipients of the cross-block phase are independent (donors are frozen before it): let several processes share them
ed('compile_overlays.py', r"        for job_index, job in enumerate\(merged_jobs\):\n            phys_addr = job\['phys_addr'\]\n",
   "        shard = os.environ.get('PHILEMON_SHARD', '0/1').split('/')  # Philemon\n"
   "        for job_index, job in enumerate(merged_jobs):\n"
   "            if job_index % int(shard[1]) != int(shard[0]):\n                continue\n"
   "            phys_addr = job['phys_addr']\n", 'PHILEMON_SHARD')
