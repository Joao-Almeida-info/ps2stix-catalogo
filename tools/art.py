#!/usr/bin/env python3
"""Capas maiores e prints dos jogos (acervo aberto libretro-thumbnails), no tamanho que o PS2 aguenta."""
import io, json, os, re, struct, subprocess, urllib.parse, urllib.request, zlib
from PIL import Image, ImageOps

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
    "SLPM_663.74": "winning eleven 10",   # e o Bomba Patch 2026: capa enviada pelo dono (custom/)
}

# 3.8: imagens que o dono mandou (console/art/custom/<ID>_capa.png e <ID>_print1.png...) valem mais que o acervo;
# jogos em SEM_ACERVO (patch feito em cima de outro jogo) nao usam o acervo
CUSTOM = os.path.join(ROOT, "console", "art", "custom")
SEM_ACERVO = {"SLPM_663.74"}   # Bomba Patch 2026 (em cima do Winning Eleven 10)
def custom(gid, kind):
    for ext in (".png", ".jpg", ".jpeg"):
        p = os.path.join(CUSTOM, gid + "_" + kind + ext)
        if os.path.exists(p): return Image.open(p).convert("RGB")
    return None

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

# 3.0: tudo sai pronto para a memoria de video do PS2, comprimido com zlib (o PS2 ja tem a zlib):
# cabecalho de 16 bytes ("PSZ1", largura, altura, formato, tamanho comprimido) + dados.
# formato 0 = 32 bits (R, G, B, 0x80); formato 1 = 8 bits com paleta de 256 cores (paleta na ordem CSM1 do GS).
def psz(path, im, t8):
    w, h = im.size
    if t8:
        pal = im.quantize(256, method=Image.Quantize.MEDIANCUT, kmeans=3)
        q = im.quantize(palette=pal, dither=Image.Dither.FLOYDSTEINBERG)   # 3.1: pontilhado (sem ele o brilho/degrade virava degraus)
        p = (q.getpalette() or [])[:768]; p += [0] * (768 - len(p))
        clut = bytearray(1024)
        for i in range(256):
            j = (i & 0xE7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1)   # ordem da paleta no GS (CSM1)
            clut[j * 4:j * 4 + 4] = bytes((p[i * 3], p[i * 3 + 1], p[i * 3 + 2], 0x80))
        raw = bytes(clut) + q.tobytes()
    else:
        a = Image.new("L", im.size, 0x80); raw = Image.merge("RGBA", (*im.convert("RGB").split(), a)).tobytes()
    z = zlib.compress(raw, 9)
    hdr = b"PSZ1" + struct.pack("<HHBBHI", w, h, 1 if t8 else 0, 0, 0, len(z))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "wb").write(hdr + z)

# miniatura: o mesmo quadrado que a tela mostra (sem a faixa PlayStation 2 do alto), 128x128
def thumb(im):
    w, h = im.size; side = min(w, h); v0 = min(h - side, int(h * 12 / 100)); x0 = (w - side) // 2
    return im.crop((x0, v0, x0 + side, v0 + side)).resize((128, 128), Image.LANCZOS)

def bake_cover(src, gid):
    psz(os.path.join(OUT, "capas3", gid + ".psz"), fit(src.copy(), 256, 256), False)
    psz(os.path.join(OUT, "thumbs3", gid + ".psz"), thumb(src), False)

def bake_snap(src, gid, k):   # tela inteira do 480i (640x448), cortada como a tela mostrava
    psz(os.path.join(OUT, "snaps3", "%s_%d.psz" % (gid, k)), ImageOps.fit(src, (640, 448), Image.LANCZOS), True)

if __name__ == "__main__":
    import shutil
    for old in ("capas2", "snaps"):   # formato antigo sai do pacote (quem ja tem continua com ele no pendrive)
        shutil.rmtree(os.path.join(OUT, old), ignore_errors=True)
    allp = subprocess.check_output(["gh", "api", f"repos/{REPO}/git/trees/master?recursive=1"]).decode()
    paths = [t["path"] for t in json.loads(allp)["tree"]]
    box = [p for p in paths if p.startswith("Named_Boxarts/")]
    snp = [p for p in paths if p.startswith("Named_Snaps/")]
    tit = [p for p in paths if p.startswith("Named_Titles/")]
    man = []
    for gid, words in GAMES.items():
        c = custom(gid, "capa"); b = None if (c or gid in SEM_ACERVO) else best(box, words)
        if c: bake_cover(c, gid); print(gid, "capa (enviada)", c.size)
        elif b:
            im = get(b); bake_cover(im, gid); print(gid, "capa", b, im.size)
        mine = [custom(gid, "print%d" % k) for k in (1, 2)]
        if any(mine) or gid in SEM_ACERVO:
            for k in (1, 2):
                p = os.path.join(OUT, "snaps3", "%s_%d.psz" % (gid, k))
                if os.path.exists(p): os.remove(p)
            for k, im in enumerate(mine):
                if im: bake_snap(im, gid, k + 1); print(gid, "print (enviado)", k + 1)
            continue
        for k, src in enumerate([best(snp, words), best(tit, words)]):
            if not src: continue
            im = get(src); print(gid, "print", src, im.size); bake_snap(upscale(im), gid, k + 1)
    for base, _, files in os.walk(OUT):
        for f in files:
            p = os.path.join(base, f); man.append(f"{os.path.getsize(p)} {os.path.relpath(p, OUT).replace(os.sep, '/')}")
    open(os.path.join(ROOT, "console", "art", "manifest.txt"), "w").write("\n".join(sorted(man)) + "\n")
