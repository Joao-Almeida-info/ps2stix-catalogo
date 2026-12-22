#!/usr/bin/env python3
"""Copias em base64 (.txt) dos arquivos binarios do repositorio.

O PS2 so fala HTTP puro e o raw.githack.com so entrega por HTTP arquivos de texto
(js, json, txt...). Para .elf, .png, .irx etc. ele redireciona para HTTPS e o PS2 falha
("TLS"). Entao cada binario ganha uma copia em bin64/<caminho>.txt que o PS2 decodifica.
"""
import base64, os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
DIRS = ["console/athena", "console/mc", "console/neutrino", "console/covers", "dist", "native/out", "console/fmcb", "console/art", "console/musica", "console/opl"]
TEXT = (".js", ".json", ".txt", ".md")


def main():
    want = set()
    for d in DIRS:
        for base, _, files in os.walk(os.path.join(ROOT, d)):
            for f in files:
                if f.lower().endswith(TEXT):
                    continue
                if d == "native/out" and not f.lower().endswith(".elf"):
                    continue   # fotos e registros do emulador nao vao para o PS2
                src = os.path.join(base, f)
                rel = os.path.relpath(src, ROOT).replace(os.sep, "/")
                dst = os.path.join(ROOT, "bin64", rel + ".txt")
                want.add(os.path.normpath(dst))
                raw = open(src, "rb").read()
                data = base64.b64encode(raw)
                # arquivos grandes: tambem em pedacos de 256 KB (o PS2 tem pouca memoria)
                if len(raw) > 512 * 1024:
                    CH = 256 * 1024
                    n = (len(raw) + CH - 1) // CH
                    for k in range(n):
                        pp = os.path.join(ROOT, "bin64", rel + ".p%03d.txt" % k)
                        want.add(os.path.normpath(pp))
                        chunk = base64.b64encode(raw[k * CH:(k + 1) * CH])
                        if not (os.path.exists(pp) and open(pp, "rb").read() == chunk):
                            os.makedirs(os.path.dirname(pp), exist_ok=True)
                            open(pp, "wb").write(chunk)
                    pj = os.path.join(ROOT, "bin64", rel + ".parts.json")
                    want.add(os.path.normpath(pj))
                    open(pj, "w").write('{"parts": %d, "size": %d}' % (n, len(raw)))
                if os.path.exists(dst) and open(dst, "rb").read() == data:
                    continue
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                open(dst, "wb").write(data)
                print("b64", rel)
    for base, _, files in os.walk(os.path.join(ROOT, "bin64")):
        for f in files:
            p = os.path.normpath(os.path.join(base, f))
            if p not in want:
                os.remove(p); print("removido", p)


if __name__ == "__main__":
    main()
