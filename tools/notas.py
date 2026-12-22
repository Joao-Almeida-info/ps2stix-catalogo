#!/usr/bin/env python3
"""Nota da critica para o PS2 Console (3.7).

1. Le no ntfy os pedidos "notas faltando" que o PS2 manda (codigos dos jogos sem nota).
2. Acha o nome de cada codigo na lista de jogos do PCSX2 (GameIndex.yaml).
3. Pede a nota ao Supabase (funcao igdb-nota, que busca no IGDB uma vez por jogo e guarda).
4. Grava console/notas.txt ("ID nota|ano|genero|jogadores" por linha, -1 = sem nota), que o PS2 baixa e usa.

Tambem aceita codigos pela linha de comando: python3 tools/notas.py SLUS_205.00 SCES_532.02
"""
import json, os, re, sys, urllib.error, urllib.request

LOG_TOPIC = "https://ntfy.sh/ps2console-jp-7f3k9q2m/json?poll=1&since=48h"
GAMEINDEX = "https://raw.githubusercontent.com/PCSX2/pcsx2/master/bin/resources/GameIndex.yaml"
FUNC = "https://croemtmpeadihjgkjjgs.supabase.co/functions/v1/igdb-nota"
# chave publica (anon) do projeto ps2-console: so deixa chamar a funcao, nao le nem grava o banco
ANON = os.environ.get("SUPABASE_ANON", "")
OUT = os.path.join(os.path.dirname(__file__), "..", "console", "notas.txt")
ID_RE = re.compile(r"^[A-Z]{4}_\d{3}\.\d{2}$")
# jogos que o dono contou que sao outros (patch em cima do codigo de outro jogo): ficha fixa, sem buscar no IGDB
NOMES = {"SADE_209.46": "Grand Theft Auto: San Andreas"}   # codigos que o GameIndex nao tem
FIXO = {"SLPM_663.74": "-1||Esporte|"}   # Bomba Patch 2026 (feito em cima do Winning Eleven 10): sem nota da critica no IGDB


def get(url, data=None, headers=None, timeout=120):
    req = urllib.request.Request(url, data=data, headers={"User-Agent": "ps2console-notas", **(headers or {})})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def wanted_from_ntfy():
    ids = set()
    try:
        raw = get(LOG_TOPIC).decode("utf-8", "replace")
    except Exception as e:
        print("ntfy indisponivel:", e)
        return ids
    for line in raw.splitlines():
        try:
            ev = json.loads(line)
            if ev.get("event") != "message":
                continue
            msg = json.loads(ev.get("message", "{}"))
            if msg.get("message") == "notas faltando":
                for i in (msg.get("data") or {}).get("ids", []):
                    if ID_RE.match(str(i)):
                        ids.add(str(i))
        except Exception:
            continue
    return ids


def names(wanted):
    """SLUS_205.00 -> nome em ingles do GameIndex do PCSX2 (name-en quando existe)."""
    serials = {i.replace("_", "-").replace(".", ""): i for i in wanted}
    out, cur, data = {}, None, {}
    for line in get(GAMEINDEX).decode("utf-8", "replace").splitlines():
        if line and not line.startswith(" "):
            if cur in serials and data:
                out[serials[cur]] = data.get("name-en") or data.get("name")
            cur, data = line.rstrip(":").strip(), {}
        elif cur in serials:
            m = re.match(r"\s+(name|name-en):\s*\"?(.*?)\"?\s*$", line)
            if m:
                data[m.group(1)] = m.group(2)
    if cur in serials and data:
        out[serials[cur]] = data.get("name-en") or data.get("name")
    for k, v in out.items():   # "Jogo [Greatest Hits]" -> "Jogo"
        out[k] = re.sub(r"\s*[\[(][^\])]*[\])]\s*", " ", v).strip()
    return out


def main():
    have, old = {}, set()
    if os.path.exists(OUT):
        for line in open(OUT, encoding="utf-8"):
            p = line.rstrip("\n").split(" ", 1)
            if len(p) == 2 and ID_RE.match(p[0]):
                have[p[0]] = p[1]
                if "|" not in p[1]:
                    old.add(p[0])   # linha da 1a versao (so a nota): busca a ficha
    wanted = ((wanted_from_ntfy() | {a for a in sys.argv[1:] if ID_RE.match(a)}) - set(have)) | old
    for k in NOMES:
        if have.get(k, "").startswith("-1||"):
            wanted.add(k)   # ficou sem nome antes: busca de novo com o nome certo
    for k, v in FIXO.items():
        if have.get(k) != v and (k in have or k in wanted):
            have[k] = v
        wanted.discard(k)
    print("pedidos novos:", sorted(wanted))
    if not wanted:
        with open(OUT, "w", encoding="utf-8") as f:
            for s_ in sorted(have):
                f.write(f"{s_} {have[s_]}\n")
        return
    nm = names(wanted)
    for k in wanted:
        if k not in nm and k in NOMES:
            nm[k] = NOMES[k]
    for i in sorted(wanted - set(nm)):
        print("sem nome no GameIndex:", i)
        have[i] = "-1|||"
    jogos = [{"serial": k, "nome": v} for k, v in sorted(nm.items())]
    for k in range(0, len(jogos), 40):
        body = json.dumps({"jogos": jogos[k:k + 40]}).encode()
        try:
            r = json.loads(get(FUNC, body, {"Content-Type": "application/json", "Authorization": "Bearer " + ANON, "apikey": ANON}))
        except urllib.error.HTTPError as e:
            print("funcao falhou:", e.code, e.read()[:300])
            sys.exit(1)
        except Exception as e:
            print("funcao falhou:", e)
            sys.exit(1)
        fichas = r.get("fichas") or {}
        for s, n in (r.get("notas") or {}).items():
            if ID_RE.match(s):
                f = fichas.get(s) or {}
                clean = lambda v: re.sub(r"[^A-Za-z0-9 .,'-]", "", str(v)) if v is not None else ""
                nota = int(n) if isinstance(n, (int, float)) and 1 <= n <= 100 else -1
                have[s] = "%d|%s|%s|%s" % (nota, clean(f.get("ano")), clean(f.get("genero")), clean(f.get("jogadores")))
                print(s, nm.get(s), have[s])
    with open(OUT, "w", encoding="utf-8") as f:
        for s in sorted(have):
            f.write(f"{s} {have[s]}\n")


if __name__ == "__main__":
    main()
