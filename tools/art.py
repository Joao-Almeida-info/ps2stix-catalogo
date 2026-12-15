#!/usr/bin/env python3
"""Capas maiores e prints dos jogos (acervo aberto libretro-thumbnails), no tamanho que o PS2 aguenta."""
import io, json, os, re, subprocess, urllib.parse, urllib.request
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
OUT = os.path.join(ROOT, "console", "art", "pkg")
REPO = "libretro-thumbnails/Sony_-_PlayStation_2"
# id do jogo no pendrive -> palavras para achar o nome no acervo
GAMES = {
    "SLUS_216.78": "dragon ball z budokai tenkaichi 3",
    "SADE_209.46": "grand theft auto san andreas",
    "SLUS_210.87": "mortal kombat shaolin monks",
    "SLES_527.25": "need for speed underground 2",
    "SLUS_205.00": "red dead revolver",
    "SCES_532.02": "tekken 5",
    "SLPM_663.74": "winning eleven 10",
}

def tree(folder):
    out = subprocess.check_output(["gh", "api", f"repos/{REPO}/git/trees/master?recursive=1"]).decode()
    return [t["path"] for t in json.loads(out)["tree"] if t["path"].startswith(folder + "/")]

def norm(s): return re.sub(r"[^a-z0-9 ]", " ", s.lower())

def best(paths, words):
    w = words.split(); cand = []
    for p in paths:
        n = norm(os.path.basename(p))
        if all(x in n.split() for x in w):
            score = (0 if "(usa)" in p.lower() else 1, len(n))
            cand.append((score, p))
    return sorted(cand)[0][1] if cand else None

def get(path):
    url = f"https://raw.githubusercontent.com/{REPO}/master/" + urllib.parse.quote(path)
    return Image.open(io.BytesIO(urllib.request.urlopen(url, timeout=60).read())).convert("RGB")

UPSCALER = os.environ.get("UPSCALER")   # realesrgan-ncnn-vulkan (IA que redesenha bordas e tira os pixels)
def upscale(im):
    if not UPSCALER: return im
    import tempfile
    d = tempfile.mkdtemp(); a = os.path.join(d, "in.png"); b = os.path.join(d, "out.png")
    im.save(a)
    r = subprocess.run([UPSCALER, "-i", a, "-o", b, "-n", "realesrgan-x4plus", "-s", "4", "-t", "128"], capture_output=True)
    if r.returncode != 0 or not os.path.exists(b):
        print("ampliador falhou:", r.returncode, r.stderr.decode()[-900:]); return im
    return Image.open(b).convert("RGB")

def fit(im, w, h):
    im.thumbnail((w, h), Image.LANCZOS); return im

os.makedirs(os.path.join(OUT, "capas2"), exist_ok=True)
os.makedirs(os.path.join(OUT, "snaps"), exist_ok=True)
allp = subprocess.check_output(["gh", "api", f"repos/{REPO}/git/trees/master?recursive=1"]).decode()
paths = [t["path"] for t in json.loads(allp)["tree"]]
box = [p for p in paths if p.startswith("Named_Boxarts/")]
snp = [p for p in paths if p.startswith("Named_Snaps/")]
tit = [p for p in paths if p.startswith("Named_Titles/")]
man = []
for gid, words in GAMES.items():
    b = best(box, words)
    if b:
        im = fit(get(b), 256, 256); f = f"capas2/{gid}.png"; im.save(os.path.join(OUT, f), optimize=True); print(gid, "capa", b, im.size)
    for k, src in enumerate([best(snp, words), best(tit, words)]):
        if not src: continue
        im = upscale(get(src)); im.thumbnail((512, 384), Image.LANCZOS); f = f"snaps/{gid}_{k + 1}.jpg"
        im.save(os.path.join(OUT, f), quality=94); print(gid, "print", src, im.size)
for base, _, files in os.walk(OUT):
    for f in files:
        p = os.path.join(base, f); man.append(f"{os.path.getsize(p)} {os.path.relpath(p, OUT).replace(os.sep, '/')}")
open(os.path.join(ROOT, "console", "art", "manifest.txt"), "w").write("\n".join(sorted(man)) + "\n")
