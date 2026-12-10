#!/usr/bin/env python3
"""Baixa os homebrews listados em apps.json, extrai o ELF de .7z/.zip/.tar.gz
e gera dist/ + catalog.json com links raw que o PS2Stix consegue baixar direto."""
import fnmatch, json, os, re, shutil, subprocess, sys, tarfile, tempfile, urllib.request, zipfile

ROOT = os.path.dirname(os.path.abspath(__file__))
DIST = os.path.join(ROOT, "dist")
REPO = os.environ.get("GITHUB_REPOSITORY", "Joao-Almeida-info/ps2stix-catalogo")
BRANCH = os.environ.get("BRANCH", "main")
TOKEN = os.environ.get("GITHUB_TOKEN")
RAW = f"https://raw.githubusercontent.com/{REPO}/{BRANCH}/dist/"


def api(path):
    req = urllib.request.Request("https://api.github.com" + path,
                                 headers={"Accept": "application/vnd.github+json", "User-Agent": "ps2stix"})
    if TOKEN:
        req.add_header("Authorization", "Bearer " + TOKEN)
    with urllib.request.urlopen(req) as r:
        return json.load(r)


def get_release(repo, tag):
    if tag == "latest-stable":
        return api(f"/repos/{repo}/releases/latest")
    return api(f"/repos/{repo}/releases/tags/{tag}")


def download(url, path):
    req = urllib.request.Request(url, headers={"User-Agent": "ps2stix"})
    with urllib.request.urlopen(req) as r, open(path, "wb") as f:
        shutil.copyfileobj(r, f)


def extract(archive, outdir):
    name = archive.lower()
    if name.endswith(".zip"):
        zipfile.ZipFile(archive).extractall(outdir)
    elif name.endswith((".tar.gz", ".tgz", ".tar")):
        with tarfile.open(archive) as t:
            t.extractall(outdir, filter="data")
    elif name.endswith(".7z"):
        subprocess.run(["7z", "x", "-y", "-o" + outdir, archive], check=True, stdout=subprocess.DEVNULL)
    else:
        return False
    return True


def find_inner(folder, pattern):
    rx = re.compile(pattern, re.I)
    hits = []
    for dp, _, files in os.walk(folder):
        for f in files:
            if rx.search(f):
                hits.append(os.path.join(dp, f))
    # o menor caminho costuma ser o ELF principal (variantes ficam em subpastas)
    hits.sort(key=lambda p: (p.count(os.sep), len(p)))
    return hits[0] if hits else None


def find_asset(app):
    """Devolve (release, asset). tag "scan" procura o lancamento mais novo que tenha um arquivo compativel."""
    rx = re.compile(app["asset"], re.I)
    tag = app.get("tag", "latest-stable")
    rels = api(f"/repos/{app['repo']}/releases?per_page=30") if tag == "scan" else [get_release(app["repo"], tag)]
    for rel in rels:
        if rel.get("draft"):
            continue
        asset = next((a for a in rel.get("assets", []) if rx.search(a["name"])), None)
        if asset:
            return rel, asset
    return (rels[0] if rels else {}), None


def build_app(app, work):
    rel, asset = find_asset(app)
    if not asset:
        raise RuntimeError(f"nenhum asset casa com {app['asset']} em {app['repo']}@{rel.get('tag_name')}")
    tmp = os.path.join(work, asset["name"])
    download(asset["browser_download_url"], tmp)

    if app.get("inner") and not re.search(app["inner"], asset["name"], re.I):
        out = os.path.join(work, "x_" + app["file"])
        if not extract(tmp, out):
            raise RuntimeError("formato nao suportado: " + asset["name"])
        src = find_inner(out, app["inner"])
        if not src:
            raise RuntimeError(f"nenhum arquivo casa com {app['inner']} dentro de {asset['name']}")
    else:
        src = tmp

    shutil.copyfile(src, os.path.join(DIST, app["file"]))
    return {
        "name": app["name"],
        "desc": f"{app['desc']} Versao {rel.get('tag_name')}.",
        "version": rel.get("tag_name"),
        "url": RAW + app["file"],
        "dest": app["dest"],
        "category": app.get("category", "Apps"),
        "size": os.path.getsize(os.path.join(DIST, app["file"])),
    }


def main():
    apps = json.load(open(os.path.join(ROOT, "apps.json"), encoding="utf-8"))
    os.makedirs(DIST, exist_ok=True)
    old = {}
    if os.path.exists(os.path.join(ROOT, "catalog.json")):
        old = {a["name"]: a for a in json.load(open(os.path.join(ROOT, "catalog.json"))).get("apps", [])}

    catalog, failed, report = [], 0, []
    with tempfile.TemporaryDirectory() as work:
        for app in apps:
            try:
                entry = build_app(app, work)
                print(f"OK   {app['name']} -> {entry['version']}")
            except Exception as e:  # mantem a versao anterior se a nova falhar
                failed += 1
                print(f"ERRO {app['name']}: {e}", file=sys.stderr)
                report.append(f"ERRO {app['name']} ({app['repo']}): {e}")
                try:
                    for rel in api(f"/repos/{app['repo']}/releases?per_page=5"):
                        report.append(f"   {rel.get('tag_name')}: " + ", ".join(a["name"] for a in rel.get("assets", [])))
                except Exception as e2:
                    report.append(f"   (nao consegui listar lancamentos: {e2})")
                entry = old.get(app["name"])
            if entry:
                catalog.append(entry)

    with open(os.path.join(ROOT, "catalog.json"), "w", encoding="utf-8") as f:
        json.dump({"version": 1, "apps": catalog}, f, ensure_ascii=False, indent=2)
    with open(os.path.join(ROOT, "relatorio.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(report) or "Tudo certo.")
    print(f"{len(catalog)} apps no catalogo, {failed} falhas")
    sys.exit(1 if failed and not catalog else 0)


if __name__ == "__main__":
    main()
