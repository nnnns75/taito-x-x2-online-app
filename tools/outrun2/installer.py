#!/usr/bin/env python3
"""installer.py <dump> <kit> : vérifie le dump (game.lock), le copie dans <kit>/Local et télécharge les outils MSYS2."""
import hashlib, pathlib, shutil, subprocess, sys, urllib.request

dump, kit = (pathlib.Path(a).resolve() for a in sys.argv[1:3])
sha = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
found = sorted(dump.rglob('Jennifer_VGA'), key=lambda p: len(p.parts))
if not found:
    sys.exit('Jennifer_VGA introuvable sous %s' % dump)
base, game, tools = found[0].parent, kit / 'Local/test/disk0/Jennifer', kit / 'Local/tools'
rows = [l.split(' ', 2) for l in (kit / 'game.lock').read_text().splitlines() if l.strip()]
print('Vérification de %d fichiers...' % len(rows), flush=True)
bad = [n for h, size, n in rows if not (base / n).is_file() or sha(base / n) != h.lower()[-64:]]
if bad:
    sys.exit('%d fichiers manquants ou différents (version attendue : SDX 1.003), par exemple : %s' % (len(bad), ', '.join(bad[:5])))
for _, _, name in rows:
    (game / name).parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(base / name, game / name)
cache = tools / 'paquets'
cache.mkdir(parents=True, exist_ok=True)
for line in (kit / 'packages.lock').read_text().splitlines():
    if not line.strip():
        continue
    want, name = line.split()
    target = cache / name
    if not target.is_file() or sha(target) != want:
        print('Téléchargement de', name, flush=True)
        urllib.request.urlretrieve('https://repo.msys2.org/mingw/mingw64/' + name, target)
    if sha(target) != want:
        sys.exit('Empreinte incorrecte : ' + name)
    subprocess.run(['tar', '-xf', str(target), '-C', str(tools)], check=True)
