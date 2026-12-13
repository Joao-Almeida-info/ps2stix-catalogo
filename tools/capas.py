#!/usr/bin/env python3
"""Capas automaticas para o PS2 Console.

1. Le no ntfy os pedidos "capas faltando" que o PS2 manda (codigos dos jogos sem capa).
2. Baixa a capa de cada codigo no xlenore/ps2-covers (a mesma base do PCSX2).
3. Diminui para 140x200 (tamanho das capas do OPL) e salva em console/covers/<ID>_COV.jpg.
4. Atualiza console/covers/index.json, que o PS2 consulta para baixar as capas novas.

Tambem aceita codigos pela linha de comando: python3 tools/capas.py SLUS_205.00 SCES_532.02
"""
import io, json, os, re, sys, urllib.request

from PIL import Image

LOG_TOPIC = "https://ntfy.sh/ps2console-jp-7f3k9q2m/json?poll=1&since=48h"
SOURCE = "https://raw.githubusercontent.com/xlenore/ps2-covers/main/covers/default/{serial}.jpg"
OUT = os.path.join(os.path.dirname(__file__), "..", "console", "covers")
SIZE = (140, 200)
ID_RE = re.compile(r"^[A-Z]{4}_\d{3}\.\d{2}$")


def get(url, timeout=30):
    req = urllib.request.Request(url, headers={"User-Agent": "ps2console-capas"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def wanted_from_ntfy():
    ids = set()
    try:
        raw = get(LOG_TOPIC).decode("utf-8", "replace")
    except Exception as e:  # sem ntfy, segue so com a linha de comando
        print("ntfy indisponivel:", e)
        return ids
    for line in raw.splitlines():
        try:
            ev = json.loads(line)
            if ev.get("event") != "message":
                continue
            msg = json.loads(ev.get("message", "{}"))
            if msg.get("message") == "capas faltando":
                for i in (msg.get("data") or {}).get("ids", []):
                    if ID_RE.match(str(i)):
                        ids.add(str(i))
        except Exception:
            continue
    return ids


def serial_of(game_id):
    # SLUS_205.00 -> SLUS-20500 (formato do PCSX2 / xlenore)
    return game_id.replace("_", "-").replace(".", "")


def make_cover(game_id):
    data = get(SOURCE.format(serial=serial_of(game_id)))
    im = Image.open(io.BytesIO(data)).convert("RGB")
    # preenche 140x200 sem distorcer (corta o excesso no centro)
    w, h = im.size
    target = SIZE[0] / SIZE[1]
    if w / h > target:
        nw = int(h * target); im = im.crop(((w - nw) // 2, 0, (w - nw) // 2 + nw, h))
    else:
        nh = int(w / target); im = im.crop((0, (h - nh) // 2, w, (h - nh) // 2 + nh))
    im = im.resize(SIZE, Image.LANCZOS)
    path = os.path.join(OUT, game_id + "_COV.jpg")
    im.save(path, "JPEG", quality=85, optimize=False, progressive=False)
    make_small(im, game_id)
    return os.path.getsize(path)


SMALL = (100, 144)


def make_small(im, game_id):
    """Versao leve para o PS2 Console: 100x144 em cor cheia (PNG RGB, sem paleta: a capa
    de paleta derrubava o Athena). Ocupa ~57 KB de memoria de video, metade da capa do OPL."""
    sm = im.convert("RGB").resize(SMALL, Image.LANCZOS)
    sm.save(os.path.join(OUT, game_id + ".png"), optimize=False)


def main():
    os.makedirs(OUT, exist_ok=True)
    missing_path = os.path.join(OUT, "missing.json")
    missing = set(json.load(open(missing_path))) if os.path.exists(missing_path) else set()
    wanted = wanted_from_ntfy() | {a for a in sys.argv[1:] if ID_RE.match(a)}
    have = {f[:-8] for f in os.listdir(OUT) if f.endswith("_COV.jpg")}
    todo = sorted(wanted - have - missing)
    print("pedidos:", len(wanted), "ja tenho:", len(wanted & have), "a baixar:", len(todo))
    for gid in todo:
        try:
            size = make_cover(gid)
            have.add(gid)
            print("ok", gid, size, "bytes")
        except Exception as e:
            missing.add(gid)
            print("sem capa", gid, e)
    for gid in have:  # capas antigas sem a versao leve
        small = os.path.join(OUT, gid + ".png")
        if not os.path.exists(small) or Image.open(small).mode != "RGB":
            make_small(Image.open(os.path.join(OUT, gid + "_COV.jpg")), gid)
    json.dump(sorted(have), open(os.path.join(OUT, "index.json"), "w"))
    json.dump(sorted(missing), open(missing_path, "w"))


if __name__ == "__main__":
    main()
