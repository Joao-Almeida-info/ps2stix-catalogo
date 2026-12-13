// PS2 Console - app 1.0: o inicializador completo (estilo PS5)
// Atualizado pelo Claude no GitHub; o PS2 baixa sozinho ao abrir.
//
// Regras aprendidas no seu PS2 (nao quebrar!):
//  - nunca criar Font nova: usar globalThis.UI_FONT (criar depois da rede trava o Athena)
//  - sem HTTPS: so HTTP (githack / ntfy)
//  - renomear arquivo por cima falha no pendrive: sobrescrever direto
//  - tela 640x448
//
// Abas: Jogos | Apps | Loja | Midia | Ajustes

try { Screen.setParam(Screen.DEPTH_TEST_ENABLE, false); } catch (e) {}

const VERSION = "1.0";
const W = 640, H = 448;
const pad = Pads.get();
const ui = globalThis.UI_FONT || new Font("default");

function log(level, msg, data) { try { remoteLog(level, msg, data); } catch (e) {} }
log("info", VERSION + ": inicio");

// =====================================================================
// utilidades
// =====================================================================
function col(r, g, b, a) { return Color.new(r | 0, g | 0, b | 0, a === undefined ? 128 : a | 0); }
function lerp(a, b, t) { return a + (b - a) * t; }
function clamp(v, a, b) { return v < a ? a : (v > b ? b : v); }
function ease(t) { return 1 - Math.pow(1 - clamp(t, 0, 1), 3); }
function textW(s, scale) {
    try { ui.scale = scale; return ui.getTextSize(String(s)).width; } catch (e) { return String(s).length * 9 * scale; }
}
function print(x, y, s, scale, c) { ui.scale = scale; ui.color = c; ui.print(x, y, String(s)); }
function printC(cx, y, s, scale, c) { print(cx - textW(s, scale) / 2, y, s, scale, c); }
function printR(rx, y, s, scale, c) { print(rx - textW(s, scale), y, s, scale, c); }
function cut(s, n) { s = String(s); return s.length > n ? s.substring(0, n - 3) + "..." : s; }
function fmtSize(n) {
    if (!n && n !== 0) return "";
    if (n < 1024) return n + " B";
    if (n < 1048576) return (n / 1024).toFixed(0) + " KB";
    if (n < 1073741824) return (n / 1048576).toFixed(1) + " MB";
    return (n / 1073741824).toFixed(2) + " GB";
}
function box(x, y, w, h, c) { Draw.rect(x, y, w, h, c); }
function frame(x, y, w, h, t, c) {
    box(x - t, y - t, w + 2 * t, t, c); box(x - t, y + h, w + 2 * t, t, c);
    box(x - t, y, t, h, c); box(x + w, y, t, h, c);
}

// ---------- arquivos ----------
function cwd() {
    try { const r = os.getcwd(); const p = Array.isArray(r) ? r[0] : r; if (p) return p.replace(/\/?$/, "/"); } catch (e) {}
    return "mass0:/APPS/PS2Console/";
}
const DIR = cwd();
function readText(path) {
    let f = null;
    try { f = std.open(path, "r"); } catch (e) { return null; }
    if (!f) return null;
    let out = "", line;
    while ((line = f.getline()) !== null) out += line + "\n";
    f.close();
    return out;
}
function writeText(path, text) {
    try { const f = std.open(path, "w"); if (!f) return false; f.puts(text); f.close(); return true; } catch (e) { return false; }
}
function readJSON(name, def) {
    const t = readText(DIR + name);
    if (!t) return def;
    try { return JSON.parse(t); } catch (e) { return def; }
}
function writeJSON(name, obj) { return writeText(DIR + name, JSON.stringify(obj)); }
function exists(path) {
    try { if (std.exists) return std.exists(path); } catch (e) {}
    try { const f = std.open(path, "r"); if (f) { f.close(); return true; } } catch (e) {}
    return false;
}
function mkdirs(path) {
    const m = /^([a-z0-9]+:\/?)(.*)$/i.exec(path);
    if (!m) return;
    let cur = m[1].replace(/\/?$/, "/");
    m[2].split("/").filter(p => p.length).forEach(p => { cur += p + "/"; try { os.mkdir(cur); } catch (e) {} });
}
// lista uma pasta: [{name, size, dir}]
function listDir(path) {
    try {
        const r = System.listDir(path);
        if (Array.isArray(r)) return r.filter(e => e && e.name && e.name !== "." && e.name !== "..");
    } catch (e) {}
    try {
        const r = os.readdir(path);
        const names = Array.isArray(r) && Array.isArray(r[0]) ? r[0] : [];
        return names.filter(n => n !== "." && n !== "..").map(n => {
            let dir = false, size = 0;
            try { const st = os.stat(path + n); const s = Array.isArray(st) ? st[0] : st; if (s) { size = s.size || 0; dir = s.mode !== undefined && (s.mode & 0x4000) !== 0; } } catch (e) {}
            if (!/\.[a-z0-9]{1,4}$/i.test(n) && size === 0) dir = true;
            return { name: n, size: size, dir: dir };
        });
    } catch (e) {}
    return [];
}

// =====================================================================
// ajustes (salvos no pendrive)
// =====================================================================
const THEMES = [
    { name: "Azul PS5", rgb: [20, 60, 150] },
    { name: "Roxo", rgb: [80, 30, 140] },
    { name: "Vermelho", rgb: [140, 25, 35] },
    { name: "Verde", rgb: [20, 110, 70] },
    { name: "Laranja", rgb: [150, 70, 15] },
    { name: "Grafite", rgb: [45, 45, 55] }
];
const settings = Object.assign({
    nick: "jotape.void", theme: 0, anim: 0, clock24: true,
    gsm: 0, logo: false, engine: "neutrino", covers: false, sort: 0
}, readJSON("settings.json", {}));
function saveSettings() { writeJSON("settings.json", settings); }
const ANIM_SPEEDS = [1.0, 1.8, 99];             // normal, rapida, sem animacao
const ANIM_NAMES = ["Normais", "Rapidas", "Desligadas"];
const GSM_MODES = ["", "fp", "fp::1"];
const GSM_NAMES = ["Desligado (480i)", "Progressivo (480p)", "Progressivo + compat."];
const SORT_NAMES = ["A-Z", "Recentes", "Mais jogados", "Favoritos primeiro"];
function animK(k) { return Math.min(1, k * ANIM_SPEEDS[settings.anim]); }

// dados por jogo: favorito, vezes jogadas, ultima vez, motor, video, compatibilidade...
const gameData = readJSON("games.json", {});
function gd(g) { const k = g.id || g.fname; if (!gameData[k]) gameData[k] = {}; return gameData[k]; }
function saveGames() { writeJSON("games.json", gameData); }

// =====================================================================
// biblioteca de jogos
// =====================================================================
const NEUTRINO_DIR = "mass0:/APPS/neutrino/";
let neutrinoCache = null;
function hasNeutrino() { if (neutrinoCache === null) neutrinoCache = exists(NEUTRINO_DIR + "neutrino.elf"); return neutrinoCache; }

function hueOf(name) {
    let h = 0;
    for (let i = 0; i < name.length; i++) h = (h * 31 + name.charCodeAt(i)) & 0xffff;
    const p = [[40, 70, 140], [120, 40, 60], [30, 100, 80], [110, 70, 20], [70, 40, 120], [20, 90, 120], [100, 30, 100], [60, 90, 30]];
    return p[h % p.length];
}
function initials(title) {
    const w = title.replace(/[^A-Za-z0-9 ]/g, " ").split(" ").filter(x => x.length > 2 || /^\d+$/.test(x));
    return ((w[0] || "?")[0] + (w[1] ? w[1][0] : (w[0] && w[0][1]) || "")).toUpperCase();
}

let devCache = null;
function devices() {
    if (devCache) return devCache;
    const out = [];
    for (let i = 0; i < 5; i++) {
        let info = null;
        try { info = System.getBDMInfo("mass" + i + ":"); } catch (e) { info = null; }
        if (!info && i === 0) info = { name: "usb" };
        if (!info) break;
        const map = { usb: "usb", ata: "ata", sdc: "mx4sio", sd: "ilink", udp: "udpbd" };
        out.push({ root: "mass" + i, bsd: map[info.name] || "usb" });
    }
    devCache = out;
    return out;
}

const idCache = readJSON("ids.json", {});
let games = [];
function scanGames() {
    const list = [];
    devices().forEach(d => {
        [["DVD", "DVD"], ["CD", "CD"], ["PS2/DVD", "DVD"], ["PS2/CD", "CD"]].forEach(([folder, kind]) => {
            const path = d.root + ":/" + folder + "/";
            listDir(path).forEach(e => {
                if (e.dir || !/\.(iso|zso)$/i.test(e.name)) return;
                const base = e.name.replace(/\.(iso|zso)$/i, "");
                const m = /^([A-Z]{4}[_-]\d{3}\.\d{2})\.(.+)$/.exec(base);
                const key = d.root + "/" + folder + "/" + e.name;
                const g = {
                    title: (m ? m[2] : base).replace(/_/g, " ").trim(),
                    id: m ? m[1].replace("-", "_") : (idCache[key] || ""),
                    fname: e.name, folder: folder, root: d.root, bsd: d.bsd,
                    file: path + e.name, size: e.size || 0, kind: kind, key: key,
                    idTried: !!m || key in idCache
                };
                g.rgb = hueOf(g.title); g.ini = initials(g.title);
                list.push(g);
            });
        });
    });
    games = list;
    sortGames();
    log("info", VERSION + ": biblioteca", { jogos: games.length });
}
function sortGames() {
    const by = settings.sort;
    games.sort((a, b) => {
        const da = gd(a), db = gd(b);
        if (by === 1 && (db.last || 0) !== (da.last || 0)) return (db.last || 0) - (da.last || 0);
        if (by === 2 && (db.plays || 0) !== (da.plays || 0)) return (db.plays || 0) - (da.plays || 0);
        if (by === 3 && !!db.fav !== !!da.fav) return db.fav ? 1 : -1;
        return a.title.toLowerCase() < b.title.toLowerCase() ? -1 : 1;
    });
}

// le o codigo do jogo de dentro do ISO (para jogos sem codigo no nome). Um por vez.
function readIsoId(path) {
    if (!/\.iso$/i.test(path)) return "";
    let f = null;
    try {
        f = std.open(path, "r");
        if (!f) return "";
        f.seek(0x8000, std.SEEK_SET);
        const pvd = f.readAsString(2048);
        if (!pvd || pvd.substring(1, 6) !== "CD001") { f.close(); return ""; }
        f.seek(0x8000 + 158, std.SEEK_SET);
        const lba = f.getByte() | (f.getByte() << 8) | (f.getByte() << 16) | (f.getByte() << 24);
        f.seek(4, std.SEEK_CUR);
        const len = f.getByte() | (f.getByte() << 8) | (f.getByte() << 16) | (f.getByte() << 24);
        if (len <= 0 || len > 2048 * 4) { f.close(); return ""; }
        f.seek(lba * 2048, std.SEEK_SET);
        const root = f.readAsString(len);
        f.close();
        const m = /[A-Z]{4}[-_][0-9]{3}\.[0-9]{2}/.exec(root || "");
        return m ? m[0].replace("-", "_") : "";
    } catch (e) { try { if (f) f.close(); } catch (x) {} return ""; }
}
let idDirty = false;
function idWorker() {
    const g = games.find(x => !x.idTried);
    if (!g) { if (idDirty) { writeJSON("ids.json", idCache); idDirty = false; } return; }
    g.idTried = true;
    g.id = readIsoId(g.file);
    idCache[g.key] = g.id;
    idDirty = true;
}

// =====================================================================
// capas (experimental, desligado por padrao: imagem depois da rede pode travar)
// =====================================================================
const coverCache = {};
let coverBroken = false;
(function coverGuard() {
    // se o teste de capa travou na ultima vez, desliga sozinho
    const st = (readText(DIR + "cover_test.txt") || "").trim();
    if (st === "testing" && settings.covers) {
        settings.covers = false; saveSettings();
        writeText(DIR + "cover_test.txt", "failed\n");
        log("warn", "capas travaram na ultima vez: desligadas");
        coverBroken = true;
    }
})();
function coverFor(g) {
    if (!settings.covers || !g || !g.id) return null;
    if (g.id in coverCache) return coverCache[g.id];
    coverCache[g.id] = null;
    const tries = [g.root + ":/ART/" + g.id + "_COV.png", g.root + ":/ART/" + g.id + "_COV.jpg"];
    for (const p of tries) {
        if (!exists(p)) continue;
        try {
            writeText(DIR + "cover_test.txt", "testing\n");
            const img = new Image(p);
            writeText(DIR + "cover_test.txt", "ok\n");
            coverCache[g.id] = img;
            break;
        } catch (e) {}
    }
    // guarda poucas imagens na memoria
    const keys = Object.keys(coverCache);
    if (keys.length > 6) delete coverCache[keys[0]];
    return coverCache[g.id];
}

// =====================================================================
// apps (pasta APPS do OPL)
// =====================================================================
let apps = [];
function scanApps() {
    const list = [];
    devices().forEach(d => {
        const base = d.root + ":/APPS/";
        listDir(base).forEach(e => {
            if (!e.dir) {
                if (/\.elf$/i.test(e.name)) list.push({ title: e.name.replace(/\.elf$/i, ""), path: base + e.name });
                return;
            }
            if (e.name === "PS2Console" || e.name === "neutrino") return;
            const cfg = readText(base + e.name + "/title.cfg");
            if (!cfg) return;
            const tt = /title=(.*)/.exec(cfg), b = /boot=(.*)/.exec(cfg);
            if (!b) return;
            list.push({ title: (tt ? tt[1] : e.name).trim(), path: base + e.name + "/" + b[1].trim() });
        });
    });
    list.sort((a, b) => a.title.toLowerCase() < b.title.toLowerCase() ? -1 : 1);
    list.push({ title: "Open PS2 Loader (memory card)", path: "mc0:/BOOT/BOOT2.ELF", special: true });
    list.push({ title: "uLaunchELF (memory card)", path: "mc0:/BOOT/BOOT3.ELF", special: true });
    apps = list;
}

// =====================================================================
// lancamento (jogos e apps)
// =====================================================================
let exitRequest = null;   // executado depois de desenhar a tela "Abrindo..."
function prepareIOP() {
    try { Network.deinit(); } catch (e) {}
    try { IOP.reset(); } catch (e) {}
    try { IOP.loadModule("usbmass_bd"); } catch (e) {}
    try { os.sleep(1000); } catch (e) {}
}
function neutrinoArgs(g) {
    const d = gd(g);
    const args = ["-cwd=" + NEUTRINO_DIR, "-bsd=" + g.bsd, "-dvd=" + g.root + ":" + g.folder + "/" + g.fname, "-qb"];
    const gsmIdx = d.gsm !== undefined ? d.gsm : settings.gsm;
    if (GSM_MODES[gsmIdx]) args.push("-gsm=" + GSM_MODES[gsmIdx]);
    if (d.gc && d.gc.length) args.push("-gc=" + d.gc.join(""));
    const logo = d.logo !== undefined ? d.logo : settings.logo;
    if (logo) args.push("-logo");
    if (d.vmc && g.id && exists(g.root + ":/VMC/" + g.id + "_0.vmc")) args.push("-mc0=" + g.root + ":VMC/" + g.id + "_0.vmc");
    return args;
}
function launchGame(g) {
    const d = gd(g);
    d.plays = (d.plays || 0) + 1;
    d.last = Date.now();
    saveGames();
    settings.lastGame = g.key; saveSettings();
    const engine = d.engine || settings.engine;
    // Neutrino so abre .iso; .zso vai pelo OPL
    if (engine === "neutrino" && hasNeutrino() && /\.iso$/i.test(g.fname)) {
        const args = neutrinoArgs(g);
        log("info", "jogar (neutrino)", { jogo: g.title, id: g.id, args: args });
        exitRequest = { label: g.title, run: () => { prepareIOP(); System.loadELF(NEUTRINO_DIR + "neutrino.elf", args); } };
    } else {
        log("info", "jogar (OPL)", { jogo: g.title, id: g.id, neutrino: hasNeutrino() });
        exitRequest = { label: "Open PS2 Loader", run: () => openOPL() };
    }
}
function openOPL() {
    prepareIOP();
    for (const p of ["mc0:/BOOT/BOOT2.ELF", "mc1:/BOOT/BOOT2.ELF", "mass0:/BOOT/BOOT2.ELF", "mass0:/APPS/OPL/OPNPS2LD.ELF"]) {
        if (p.indexOf("mc") !== 0 && !exists(p)) continue;
        try { System.loadELF(p); return; } catch (e) {}
    }
    throw new Error("OPL nao encontrado");
}
function launchApp(a) {
    log("info", "abrir app", { app: a.title, path: a.path });
    exitRequest = { label: a.title, run: () => { prepareIOP(); System.loadELF(a.path); } };
}

// =====================================================================
// rede: loja e instalacao do Neutrino (HTTP puro via githack)
// =====================================================================
const REPO = "Joao-Almeida-info/ps2stix-catalogo";
const RAW = "http://raw.githack.com/" + REPO + "/main/";
function toHttp(url) {
    const m = /^https?:\/\/raw\.githubusercontent\.com\/([^/]+)\/([^/]+)\/([^/]+)\/(.+)$/.exec(url);
    return m ? "http://raw.githack.com/" + m[1] + "/" + m[2] + "/" + m[3] + "/" + m[4] : url.replace(/^https:/, "http:");
}
function req() { const r = new Request(); r.verifyTLS = false; r.followRedirects = true; r.timeout = 60000; return r; }
function httpText(url) {
    const res = req().get(url + (url.indexOf("?") < 0 ? "?" : "&") + "t=" + Date.now());
    if (res.status_code !== 200) throw new Error("HTTP " + res.status_code);
    return res.text;
}
function httpFile(url, dest) {
    const i = dest.lastIndexOf("/");
    if (i > 0) mkdirs(dest.substring(0, i + 1));
    req().download(url, dest);
    return true;
}
let store = { loaded: false, loading: false, apps: [], error: "" };
function loadStore() {
    store.loading = true;
    try {
        const cat = JSON.parse(httpText(RAW + "catalog.json"));
        store.apps = (cat.apps || []).map(a => Object.assign({}, a, { http: toHttp(a.url), dest: a.dest.replace(/^mass:/, "mass0:") }));
        store.loaded = true; store.error = "";
        log("info", "loja carregada", { itens: store.apps.length });
    } catch (e) {
        store.error = String(e).substring(0, 60);
        log("warn", "loja falhou: " + e);
    }
    store.loading = false;
}

// =====================================================================
// tarefas longas com barra de progresso (desenha entre cada passo)
// =====================================================================
let job = null;   // {title, steps:[fn], i, msg, done, error}
function startJob(title, steps, onDone) { job = { title: title, steps: steps, i: 0, msg: "", done: false, error: "", onDone: onDone }; }
function jobTick() {
    if (!job || job.done) return;
    if (job.i >= job.steps.length) { job.done = true; if (job.onDone) job.onDone(); return; }
    try { job.msg = job.steps[job.i]() || job.msg; job.i++; }
    catch (e) { job.error = String(e).substring(0, 60); job.done = true; log("warn", job.title + " falhou: " + e); }
}
function installNeutrino() {
    const steps = [() => {
        const manifest = JSON.parse(httpText(RAW + "console/neutrino/manifest.json"));
        manifest.files.forEach(f => job.steps.push(() => {
            httpFile(RAW + "console/neutrino/" + f.path, NEUTRINO_DIR + f.path);
            return f.path;
        }));
        return "Lista de arquivos: " + manifest.files.length;
    }];
    startJob("Instalando Neutrino", steps, () => {
        neutrinoCache = null;
        log("info", "neutrino instalado", { ok: hasNeutrino() });
        toastMsg(hasNeutrino() ? "Neutrino instalado!" : "Falhou: neutrino.elf nao apareceu");
    });
}
function installStoreItem(a) {
    startJob("Baixando " + cut(a.name, 26), [() => {
        httpFile(a.http, a.dest);
        if (/^mass0:\/APPS\//i.test(a.dest) && /\.elf$/i.test(a.dest)) {
            const dir = a.dest.substring(0, a.dest.lastIndexOf("/") + 1);
            if (!exists(dir + "title.cfg")) writeText(dir + "title.cfg", "title=" + a.name + "\nboot=" + a.dest.split("/").pop() + "\n");
        }
        return "Salvo em " + a.dest;
    }], () => { toastMsg("Instalado: " + cut(a.name, 30)); log("info", "loja instalou", { app: a.name }); scanApps(); });
}

// =====================================================================
// estado da interface
// =====================================================================
const TABS = ["Jogos", "Apps", "Loja", "Midia", "Ajustes"];
let tab = 0, tabFrom = 0, tabAnim = 1;
let sel = 0, pos = 0, lastSel = -1, titleFade = 0;
let intro = 0, t = 0;
let bg = THEMES[settings.theme].rgb.slice();
let toast = "", toastT = 0;
let overlay = null;            // menu por cima: {kind, ...}
let healthy = false;
const lists = { apps: { sel: 0, y: 0 }, store: { sel: 0, y: 0 }, media: { sel: 0, y: 0 }, settings: { sel: 0, y: 0 } };
let mediaPath = "mass0:/", mediaItems = null;

function toastMsg(s) { toast = s; toastT = 200; }
function accent() { return THEMES[settings.theme].rgb; }
function aLight(a) { const r = accent(); return col(Math.min(255, r[0] * 1.8 + 40), Math.min(255, r[1] * 1.8 + 40), Math.min(255, r[2] * 1.8 + 40), a === undefined ? 128 : a); }

// =====================================================================
// teclado na tela (para o apelido)
// =====================================================================
const OSK_ROWS = ["ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ0123", "456789._- "];
function openKeyboard(title, value, done) { overlay = { kind: "osk", title: title, value: value, r: 0, c: 0, done: done, anim: 0, lower: true }; }

// =====================================================================
// desenho: fundo, topo, rodape
// =====================================================================
function drawBackground() {
    let target = accent();
    if (tab === 0 && games[sel]) { const g = games[sel].rgb; target = [(g[0] + target[0]) / 2, (g[1] + target[1]) / 2, (g[2] + target[2]) / 2]; }
    for (let i = 0; i < 3; i++) bg[i] = lerp(bg[i], target[i] * 0.6, animK(0.05));
    Screen.clear(col(bg[0], bg[1], bg[2]));
    const drift = settings.anim === 2 ? 0 : Math.sin(t / 140) * 18;
    box(0, 290 + drift * 0.4, W, H, col(0, 0, 0, 35));
    box(0, 330 + drift * 0.7, W, H, col(0, 0, 0, 35));
    box(0, 0, W, 62, col(0, 0, 0, 30));
}
function drawTopBar() {
    let x = 26;
    TABS.forEach((name, i) => {
        const active = i === tab;
        const sc = active ? 0.78 : 0.62;
        print(x, 22, name, sc, active ? col(255, 255, 255, 128) : col(210, 210, 210, 70));
        if (active) box(x, 47, textW(name, sc) * ease(tabAnim), 3, aLight(120));
        x += textW(name, sc) + 22;
    });
    let clock = "";
    try {
        const d = new Date();
        let h = d.getHours(); const m = ("0" + d.getMinutes()).slice(-2);
        if (!settings.clock24) { const ap = h >= 12 ? "pm" : "am"; h = h % 12 || 12; clock = h + ":" + m + ap; }
        else clock = ("0" + h).slice(-2) + ":" + m;
    } catch (e) {}
    printR(W - 22, 22, clock, 0.7, col(255, 255, 255, 128));
    printR(W - 22 - textW(clock, 0.7) - 16, 24, cut(settings.nick, 14), 0.55, col(230, 230, 230, 95));
}
function drawHints(text) {
    box(0, H - 28, W, 28, col(0, 0, 0, 60));
    print(22, H - 22, text, 0.47, col(230, 230, 230, 100));
    if (toastT > 0) {
        toastT--;
        const a = Math.min(128, toastT * 4);
        const w = textW(toast, 0.6) + 34;
        box(W / 2 - w / 2, H - 76, w, 32, col(0, 0, 0, a * 0.75));
        box(W / 2 - w / 2, H - 76, 4, 32, aLight(a));
        printC(W / 2, H - 69, toast, 0.6, col(255, 255, 255, a));
    }
}

// =====================================================================
// aba Jogos (fileira estilo PS5)
// =====================================================================
const TILE = 88, GAP = 16, ROW_Y = 128, BASE_X = 54;
function drawTile(i, introE) {
    const g = games[i];
    const d = i - pos;
    const near = clamp(1 - Math.abs(d), 0, 1);
    const scale = 1 + 0.4 * near;
    const size = TILE * scale;
    let x = BASE_X + d * (TILE + GAP) + (d > 0 ? 0.4 * TILE : 0) + (1 - introE) * 420;
    if (d > 0 && d < 1) x -= (1 - d) * 0.4 * TILE;
    const y = ROW_Y - (size - TILE) / 2 - near * 8;
    if (x > W || x + size < 0) return;
    box(x + 4, y + 6, size, size, col(0, 0, 0, 50));
    const cov = i === sel ? coverFor(g) : (settings.covers && g.id in coverCache ? coverCache[g.id] : null);
    if (cov) {
        try { cov.width = size; cov.height = size; cov.draw(x, y); } catch (e) { coverCache[g.id] = null; }
    } else {
        const c = g.rgb;
        box(x, y, size, size, col(c[0] * 1.6, c[1] * 1.6, c[2] * 1.6));
        box(x, y + size * 0.62, size, size * 0.38, col(0, 0, 0, 45));
        printC(x + size / 2, y + size * 0.2, g.ini, 1.25 * scale, col(255, 255, 255, 120));
        print(x + 6, y + size - 19, g.kind, 0.42 * scale, col(255, 255, 255, 90));
    }
    if (gd(g).fav) print(x + size - 18, y + 4, "*", 0.9 * scale, col(255, 220, 90, 128));
    if (i === sel) frame(x, y, size, size, 3, col(255, 255, 255, 60 + Math.sin(t / 10) * 40));
}
function drawGames() {
    const introE = ease(intro);
    if (!games.length) {
        print(54, 140, "Nenhum jogo encontrado", 0.95, col(255, 255, 255, 128));
        print(54, 180, "Coloque os .iso/.zso em DVD/ ou CD/ no pendrive.", 0.58, col(220, 220, 220, 100));
        print(54, 205, "Depois aperte START para recarregar a lista.", 0.58, col(220, 220, 220, 100));
        return;
    }
    for (let i = Math.max(0, sel - 3); i < Math.min(games.length, sel + 7); i++) if (i !== sel) drawTile(i, introE);
    drawTile(sel, introE);

    const g = games[sel], d = gd(g);
    const a = 128 * ease(titleFade), yo = (1 - ease(titleFade)) * 12;
    print(BASE_X, 268 + yo, cut(g.title, 34), 0.98, col(255, 255, 255, a));
    const meta = [g.id || "codigo ?", g.kind, fmtSize(g.size), d.plays ? "jogado " + d.plays + "x" : "nunca jogado"].filter(x => x).join("   ");
    print(BASE_X, 302 + yo, meta, 0.5, col(225, 225, 225, a * 0.8));
    const engine = (d.engine || settings.engine) === "neutrino" && hasNeutrino() && /\.iso$/i.test(g.fname) ? "Neutrino" : "OPL";
    box(BASE_X, 334 + yo, 124, 34, col(255, 255, 255, a));
    printC(BASE_X + 62, 341 + yo, "Jogar", 0.74, col(20, 20, 20, a));
    box(BASE_X + 136, 334 + yo, 40, 34, col(255, 255, 255, a * 0.25));
    printC(BASE_X + 156, 339 + yo, "...", 0.8, col(255, 255, 255, a));
    print(BASE_X + 190, 344 + yo, "via " + engine + "   " + (sel + 1) + "/" + games.length + "   ordem: " + SORT_NAMES[settings.sort], 0.46, col(230, 230, 230, a * 0.7));
}
function inputGames() {
    if (pad.justPressed(Pads.START) && !games.length) { scanGames(); toastMsg(games.length + " jogos"); return; }
    if (!games.length) return;
    if (pad.justPressed(Pads.RIGHT)) sel = Math.min(games.length - 1, sel + 1);
    if (pad.justPressed(Pads.LEFT)) sel = Math.max(0, sel - 1);
    if (pad.justPressed(Pads.R2)) sel = Math.min(games.length - 1, sel + 5);
    if (pad.justPressed(Pads.L2)) sel = Math.max(0, sel - 5);
    if (pad.justPressed(Pads.CROSS)) launchGame(games[sel]);
    if (pad.justPressed(Pads.SQUARE)) {
        const d = gd(games[sel]); d.fav = !d.fav; saveGames();
        toastMsg(d.fav ? "Adicionado aos favoritos" : "Removido dos favoritos");
    }
    if (pad.justPressed(Pads.TRIANGLE)) openGameMenu(games[sel]);
    if (pad.justPressed(Pads.START)) {
        settings.sort = (settings.sort + 1) % SORT_NAMES.length; saveSettings();
        const key = games[sel].key; sortGames(); sel = Math.max(0, games.findIndex(x => x.key === key)); pos = sel;
        toastMsg("Ordem: " + SORT_NAMES[settings.sort]);
    }
}

// ---------- menu de opcoes do jogo ----------
const GC_FLAGS = [["0", "Leitura rapida"], ["2", "Leitura sincrona"], ["3", "Desligar syscalls"], ["5", "Emular DVD-DL"], ["7", "Corrigir buffer"]];
function openGameMenu(g) { overlay = { kind: "game", g: g, sel: 0, anim: 0 }; }
function gameMenuItems(g) {
    const d = gd(g);
    const gsmIdx = d.gsm !== undefined ? d.gsm : settings.gsm;
    const items = [
        { label: "Jogar", value: "", act: () => { overlay = null; launchGame(g); } },
        { label: "Favorito", value: d.fav ? "Sim" : "Nao", act: () => { d.fav = !d.fav; saveGames(); } },
        { label: "Motor", value: (d.engine || settings.engine) === "neutrino" ? "Neutrino" : "OPL", act: () => { d.engine = (d.engine || settings.engine) === "neutrino" ? "opl" : "neutrino"; saveGames(); } },
        { label: "Video", value: GSM_NAMES[gsmIdx], act: () => { d.gsm = (gsmIdx + 1) % GSM_MODES.length; saveGames(); } },
        { label: "Logo do PS2", value: (d.logo !== undefined ? d.logo : settings.logo) ? "Sim" : "Nao", act: () => { d.logo = !(d.logo !== undefined ? d.logo : settings.logo); saveGames(); } },
        { label: "Memory card virtual", value: d.vmc ? "Sim (VMC/" + (g.id || "?") + "_0.vmc)" : "Nao", act: () => { d.vmc = !d.vmc; saveGames(); } }
    ];
    GC_FLAGS.forEach(([f, name]) => {
        const on = (d.gc || []).indexOf(f) >= 0;
        items.push({ label: "Compat. " + f + ": " + name, value: on ? "Ligado" : "Desligado", act: () => {
            d.gc = d.gc || [];
            if (on) d.gc = d.gc.filter(x => x !== f); else d.gc.push(f);
            d.gc.sort(); saveGames();
        } });
    });
    items.push({ label: "Informacoes", value: "", act: () => { overlay = { kind: "info", g: g, anim: 0 }; } });
    return items;
}

// =====================================================================
// listas genericas (Apps, Loja, Midia, Ajustes)
// =====================================================================
function drawList(state, items, opts) {
    const top = 84, rowH = 30, visible = 9;
    if (!items.length) { print(54, 140, opts.empty || "Nada aqui", 0.7, col(230, 230, 230, 110)); return; }
    state.sel = clamp(state.sel, 0, items.length - 1);
    const first = clamp(state.sel - 4, 0, Math.max(0, items.length - visible));
    const targetY = top + (state.sel - first) * rowH;
    state.y = state.y ? lerp(state.y, targetY, animK(0.3)) : targetY;
    const introE = ease(tabAnim);
    const ox = (1 - introE) * 40;
    box(40 + ox, state.y - 4, W - 80, rowH - 2, col(255, 255, 255, 30));
    box(40 + ox, state.y - 4, 4, rowH - 2, aLight(128));
    for (let i = first; i < Math.min(items.length, first + visible); i++) {
        const it = items[i];
        const y = top + (i - first) * rowH;
        const a = 128 * clamp(introE * 1.4 - (i - first) * 0.06, 0, 1);
        print(56 + ox, y, cut(it.label, 38), 0.6, col(255, 255, 255, a * (i === state.sel ? 1 : 0.75)));
        if (it.value !== undefined && it.value !== "") printR(W - 54, y + 2, cut(it.value, 24), 0.5, col(220, 220, 220, a * 0.8));
    }
    if (items.length > visible) printR(W - 30, top - 26, (state.sel + 1) + "/" + items.length, 0.45, col(220, 220, 220, 90));
    if (opts.footer) print(56, top + visible * rowH + 6, opts.footer, 0.47, col(220, 220, 220, 90));
}
function inputList(state, items) {
    if (!items.length) return null;
    if (pad.justPressed(Pads.DOWN)) state.sel = (state.sel + 1) % items.length;
    if (pad.justPressed(Pads.UP)) state.sel = (state.sel + items.length - 1) % items.length;
    if (pad.justPressed(Pads.R2)) state.sel = Math.min(items.length - 1, state.sel + 8);
    if (pad.justPressed(Pads.L2)) state.sel = Math.max(0, state.sel - 8);
    if (pad.justPressed(Pads.CROSS)) return items[clamp(state.sel, 0, items.length - 1)];
    return null;
}

// ---------- Apps ----------
function appItems() { return apps.map(a => ({ label: a.title, value: a.special ? "memory card" : (a.path.split("/").slice(-2, -1)[0] || ""), a: a })); }

// ---------- Loja ----------
let storeInstalled = {};
function refreshInstalled() { storeInstalled = {}; store.apps.forEach(a => { storeInstalled[a.dest] = exists(a.dest); }); }
function storeItems() { return store.apps.map(a => ({ label: a.name, value: (storeInstalled[a.dest] ? "instalado  " : "") + fmtSize(a.size), a: a })); }

// ---------- Midia (explorador do pendrive, so leitura) ----------
function loadMedia() {
    const list = listDir(mediaPath).sort((a, b) => (a.dir !== b.dir) ? (a.dir ? -1 : 1) : (a.name.toLowerCase() < b.name.toLowerCase() ? -1 : 1));
    mediaItems = [];
    if (/^[a-z0-9]+:\/.+/i.test(mediaPath)) mediaItems.push({ label: "..  (voltar)", value: "", up: true });
    list.forEach(e => mediaItems.push({ label: (e.dir ? "[ ] " : "") + e.name, value: e.dir ? "pasta" : fmtSize(e.size), e: e }));
    lists.media.sel = 0;
}

// ---------- Ajustes ----------
function settingsItems() {
    return [
        { label: "Apelido", value: settings.nick, act: () => openKeyboard("Apelido", settings.nick, v => { settings.nick = v || settings.nick; saveSettings(); }) },
        { label: "Tema de cor", value: THEMES[settings.theme].name, act: () => { settings.theme = (settings.theme + 1) % THEMES.length; saveSettings(); } },
        { label: "Animacoes", value: ANIM_NAMES[settings.anim], act: () => { settings.anim = (settings.anim + 1) % ANIM_NAMES.length; saveSettings(); } },
        { label: "Relogio", value: settings.clock24 ? "24 horas" : "12 horas", act: () => { settings.clock24 = !settings.clock24; saveSettings(); } },
        { label: "Ordem dos jogos", value: SORT_NAMES[settings.sort], act: () => { settings.sort = (settings.sort + 1) % SORT_NAMES.length; saveSettings(); sortGames(); } },
        { label: "Motor padrao", value: settings.engine === "neutrino" ? "Neutrino" : "OPL", act: () => { settings.engine = settings.engine === "neutrino" ? "opl" : "neutrino"; saveSettings(); } },
        { label: "Video padrao (Neutrino)", value: GSM_NAMES[settings.gsm], act: () => { settings.gsm = (settings.gsm + 1) % GSM_MODES.length; saveSettings(); } },
        { label: "Logo do PS2 ao abrir jogo", value: settings.logo ? "Sim" : "Nao", act: () => { settings.logo = !settings.logo; saveSettings(); } },
        { label: "Capas (experimental)", value: coverBroken ? "travou, desligado" : (settings.covers ? "Ligado" : "Desligado"), act: () => { settings.covers = !settings.covers; coverBroken = false; saveSettings(); toastMsg(settings.covers ? "Capas ligadas: se travar, desligo sozinho" : "Capas desligadas"); } },
        { label: hasNeutrino() ? "Reinstalar Neutrino" : "Instalar Neutrino (abre jogos direto)", value: hasNeutrino() ? "instalado" : "nao instalado", act: () => installNeutrino() },
        { label: "Recarregar jogos e apps", value: "", act: () => { devCache = null; scanGames(); scanApps(); toastMsg(games.length + " jogos, " + apps.length + " apps"); } },
        { label: "Sobre este console", value: "v" + VERSION, act: () => { overlay = { kind: "about", anim: 0 }; } },
        { label: "Abrir o OPL", value: "", act: () => { exitRequest = { label: "Open PS2 Loader", run: () => openOPL() }; } },
        { label: "Sair para o navegador do PS2", value: "", act: () => { exitRequest = { label: "Navegador", run: () => System.exitToBrowser() }; } }
    ];
}

// =====================================================================
// overlays (menus por cima)
// =====================================================================
function drawPanel(title, w, h, anim) {
    const e = ease(anim);
    box(0, 0, W, H, col(0, 0, 0, 70 * e));
    const x = W / 2 - w / 2, y = H / 2 - h / 2 + (1 - e) * 30;
    box(x, y, w, h, col(18, 22, 34, 120 * e));
    box(x, y, w, 4, aLight(128 * e));
    print(x + 20, y + 16, title, 0.75, col(255, 255, 255, 128 * e));
    return { x: x, y: y, e: e };
}
function fmtDate(ms) {
    try { const d = new Date(ms); return ("0" + d.getDate()).slice(-2) + "/" + ("0" + (d.getMonth() + 1)).slice(-2) + " " + ("0" + d.getHours()).slice(-2) + ":" + ("0" + d.getMinutes()).slice(-2); } catch (e) { return "?"; }
}
function drawOverlay() {
    const o = overlay;
    o.anim = Math.min(1, (o.anim || 0) + animK(0.12));
    if (o.kind === "game") {
        const items = gameMenuItems(o.g);
        const p = drawPanel(cut(o.g.title, 30), 520, 360, o.anim);
        o.sel = clamp(o.sel, 0, items.length - 1);
        const first = clamp(o.sel - 5, 0, Math.max(0, items.length - 10));
        for (let i = first; i < Math.min(items.length, first + 10); i++) {
            const y = p.y + 56 + (i - first) * 28;
            if (i === o.sel) box(p.x + 12, y - 4, 496, 26, col(255, 255, 255, 30 * p.e));
            print(p.x + 24, y, items[i].label, 0.56, col(255, 255, 255, 128 * p.e));
            if (items[i].value) printR(p.x + 500, y + 2, cut(items[i].value, 22), 0.48, col(220, 220, 220, 110 * p.e));
        }
        return "X escolher    O voltar";
    }
    if (o.kind === "info") {
        const g = o.g, d = gd(g);
        const p = drawPanel("Informacoes", 520, 300, o.anim);
        const rows = [["Titulo", g.title], ["Codigo", g.id || "nao encontrado"], ["Tipo", g.kind], ["Tamanho", fmtSize(g.size)],
            ["Arquivo", g.root + ":/" + g.folder + "/" + g.fname], ["Jogado", (d.plays || 0) + " vezes"],
            ["Ultima vez", d.last ? fmtDate(d.last) : "nunca"],
            ["Aviso", g.size > 4294967295 ? "maior que 4 GB (FAT32 nao aceita)" : "ok"]];
        rows.forEach((r, i) => {
            print(p.x + 24, p.y + 58 + i * 28, r[0], 0.52, col(200, 200, 200, 110 * p.e));
            print(p.x + 150, p.y + 58 + i * 28, cut(r[1], 30), 0.52, col(255, 255, 255, 128 * p.e));
        });
        return "O voltar";
    }
    if (o.kind === "about") {
        const p = drawPanel("Sobre", 520, 300, o.anim);
        if (!o.info) {
            o.info = { ip: "sem rede", temp: "?" };
            try { o.info.ip = (Network.getConfig() || {}).ip || "sem rede"; } catch (e) {}
            try { const tt = System.getTemperature(); if (tt !== undefined) o.info.temp = tt + " C"; } catch (e) {}
        }
        const rows = [["App", "PS2 Console " + VERSION], ["Jogos", String(games.length)], ["Apps", String(apps.length)],
            ["Neutrino", hasNeutrino() ? "instalado" : "nao instalado"], ["IP", o.info.ip], ["Temperatura", o.info.temp],
            ["Pasta", DIR], ["Feito por", "jotape.void + Claude"]];
        rows.forEach((r, i) => {
            print(p.x + 24, p.y + 58 + i * 28, r[0], 0.52, col(200, 200, 200, 110 * p.e));
            print(p.x + 170, p.y + 58 + i * 28, cut(r[1], 30), 0.52, col(255, 255, 255, 128 * p.e));
        });
        return "O voltar";
    }
    if (o.kind === "osk") {
        const p = drawPanel(o.title, 560, 300, o.anim);
        box(p.x + 24, p.y + 52, 512, 34, col(0, 0, 0, 60 * p.e));
        print(p.x + 34, p.y + 59, o.value + ((t >> 4) & 1 ? "_" : " "), 0.7, col(255, 255, 255, 128 * p.e));
        OSK_ROWS.forEach((row, r) => {
            for (let c = 0; c < row.length; c++) {
                let ch = row[c]; if (o.lower) ch = ch.toLowerCase();
                const x = p.x + 30 + c * 50, y = p.y + 102 + r * 42;
                const on = r === o.r && c === o.c;
                box(x, y, 44, 36, on ? aLight(128 * p.e) : col(255, 255, 255, 25 * p.e));
                printC(x + 22, y + 8, ch === " " ? "_" : ch, 0.65, on ? col(20, 20, 20, 128 * p.e) : col(255, 255, 255, 128 * p.e));
            }
        });
        return "X letra  Triang apaga  Quadr. maiusc.  START ok  O cancela";
    }
    if (o.kind === "confirm") {
        const p = drawPanel(o.title, 460, 170, o.anim);
        print(p.x + 24, p.y + 60, cut(o.text, 40), 0.56, col(230, 230, 230, 128 * p.e));
        return "X confirmar    O cancelar";
    }
    return "";
}
function inputOverlay() {
    const o = overlay;
    if (pad.justPressed(Pads.CIRCLE)) { overlay = null; return; }
    if (o.kind === "game") {
        const items = gameMenuItems(o.g);
        if (pad.justPressed(Pads.DOWN)) o.sel = (o.sel + 1) % items.length;
        if (pad.justPressed(Pads.UP)) o.sel = (o.sel + items.length - 1) % items.length;
        if (pad.justPressed(Pads.CROSS)) items[clamp(o.sel, 0, items.length - 1)].act();
        return;
    }
    if (o.kind === "osk") {
        if (pad.justPressed(Pads.RIGHT)) o.c = (o.c + 1) % 10;
        if (pad.justPressed(Pads.LEFT)) o.c = (o.c + 9) % 10;
        if (pad.justPressed(Pads.DOWN)) o.r = (o.r + 1) % OSK_ROWS.length;
        if (pad.justPressed(Pads.UP)) o.r = (o.r + OSK_ROWS.length - 1) % OSK_ROWS.length;
        if (pad.justPressed(Pads.SQUARE)) o.lower = !o.lower;
        if (pad.justPressed(Pads.TRIANGLE)) o.value = o.value.slice(0, -1);
        if (pad.justPressed(Pads.CROSS) && o.value.length < 16) { let ch = OSK_ROWS[o.r][o.c]; if (o.lower) ch = ch.toLowerCase(); o.value += ch; }
        if (pad.justPressed(Pads.START)) { const v = o.value.trim(); overlay = null; o.done(v); }
        return;
    }
    if (o.kind === "confirm" && pad.justPressed(Pads.CROSS)) { overlay = null; o.yes(); }
}

// =====================================================================
// tela de tarefa (progresso) e tela de "abrindo"
// =====================================================================
function drawJob() {
    const p = drawPanel(job.title, 480, 170, 1);
    const total = Math.max(1, job.steps.length);
    const frac = job.done ? 1 : job.i / total;
    box(p.x + 24, p.y + 64, 432, 14, col(255, 255, 255, 30));
    box(p.x + 24, p.y + 64, 432 * frac, 14, aLight(128));
    print(p.x + 24, p.y + 92, job.error ? "Erro: " + job.error : cut(job.msg || "Comecando...", 40), 0.5, job.error ? col(255, 140, 140, 128) : col(230, 230, 230, 120));
    printR(p.x + 456, p.y + 92, Math.floor(frac * 100) + "%", 0.5, col(255, 255, 255, 128));
    return job.done ? "X fechar" : "Aguarde, nao desligue o PS2...";
}
function drawLaunching(label) {
    Screen.clear(col(0, 0, 0));
    printC(W / 2, 190, "Abrindo", 0.6, col(200, 200, 200, 110));
    printC(W / 2, 220, cut(label, 32), 0.9, col(255, 255, 255, 128));
    Screen.flip();
}

// =====================================================================
// inicio
// =====================================================================
scanGames();
scanApps();
if (settings.lastGame) { const i = games.findIndex(g => g.key === settings.lastGame); if (i >= 0) { sel = i; pos = i; } }
if (coverBroken) toastMsg("Capas travaram: desliguei pra voce");
else if (!hasNeutrino()) toastMsg("Dica: Ajustes > Instalar Neutrino abre jogos direto");

// =====================================================================
// laco principal
// =====================================================================
while (true) {
    pad.update();
    t++;
    let hints = "";

    if (exitRequest) {
        const r = exitRequest; exitRequest = null;
        drawLaunching(r.label);
        try { r.run(); } catch (e) { toastMsg("Nao abriu: " + String(e).substring(0, 40)); log("warn", "falha ao abrir " + r.label + ": " + e); }
    }

    // entrada
    if (job) {
        jobTick();
        if (job.done && pad.justPressed(Pads.CROSS)) { job = null; if (store.loaded) refreshInstalled(); }
    } else if (overlay) {
        inputOverlay();
    } else {
        if (pad.justPressed(Pads.R1)) { tabFrom = tab; tab = (tab + 1) % TABS.length; tabAnim = 0; }
        if (pad.justPressed(Pads.L1)) { tabFrom = tab; tab = (tab + TABS.length - 1) % TABS.length; tabAnim = 0; }
        if (pad.justPressed(Pads.SELECT)) overlay = { kind: "confirm", title: "Sair", text: "Voltar para o navegador do PS2?", yes: () => { exitRequest = { label: "Navegador", run: () => System.exitToBrowser() }; }, anim: 0 };
        else if (tab === 0) inputGames();
        else if (tab === 1) { const it = inputList(lists.apps, appItems()); if (it) launchApp(it.a); }
        else if (tab === 2) {
            if (!store.loaded) { if (!store.loading && pad.justPressed(Pads.CROSS)) { loadStore(); refreshInstalled(); } }
            else { const it = inputList(lists.store, storeItems()); if (it) installStoreItem(it.a); }
            if (pad.justPressed(Pads.START)) { loadStore(); refreshInstalled(); }
        }
        else if (tab === 3) {
            if (!mediaItems) loadMedia();
            const it = inputList(lists.media, mediaItems);
            if (it && it.up) { mediaPath = mediaPath.replace(/[^/]+\/$/, ""); loadMedia(); }
            else if (it && it.e && it.e.dir) { mediaPath += it.e.name + "/"; loadMedia(); }
            else if (pad.justPressed(Pads.CIRCLE) && /^[a-z0-9]+:\/.+/i.test(mediaPath)) { mediaPath = mediaPath.replace(/[^/]+\/$/, ""); loadMedia(); }
        }
        else if (tab === 4) { const it = inputList(lists.settings, settingsItems()); if (it) it.act(); }
    }

    // animacoes
    intro = Math.min(1, intro + animK(0.03));
    tabAnim = Math.min(1, tabAnim + animK(0.09));
    pos = settings.anim === 2 ? sel : lerp(pos, sel, animK(0.18));
    if (sel !== lastSel) { titleFade = 0; lastSel = sel; }
    titleFade = Math.min(1, titleFade + animK(0.08));
    if (t > 60 && t % 4 === 0 && !overlay && !job) idWorker();

    // desenho
    drawBackground();
    drawTopBar();
    const slide = (1 - ease(tabAnim)) * 30;
    if (tab === 0) { drawGames(); hints = "X Jogar  Triang Opcoes  Quadr. Favorito  START Ordem  L1/R1 Abas"; }
    else if (tab === 1) { drawList(lists.apps, appItems(), { empty: "Nenhum app em APPS/" }); hints = "X Abrir  L1/R1 Abas  SELECT Sair"; }
    else if (tab === 2) {
        if (store.loaded) drawList(lists.store, storeItems(), { footer: "Catalogo PS2Stix do seu GitHub" });
        else {
            print(54 + slide, 130, "Loja PS2Stix", 0.95, col(255, 255, 255, 128));
            print(54 + slide, 170, store.loading ? "Carregando..." : (store.error ? "Erro: " + store.error : "Aperte X para carregar o catalogo"), 0.6, col(225, 225, 225, 110));
        }
        hints = "X Instalar  START Atualizar lista  L1/R1 Abas";
    }
    else if (tab === 3) { print(54, 66, cut(mediaPath, 50), 0.5, col(230, 230, 230, 100)); drawList(lists.media, mediaItems || [], { empty: "Pasta vazia" }); hints = "X Entrar  O Voltar  L1/R1 Abas"; }
    else if (tab === 4) { drawList(lists.settings, settingsItems(), {}); hints = "X Mudar  L1/R1 Abas  SELECT Sair"; }
    if (overlay) hints = drawOverlay() || hints;
    if (job) hints = drawJob();
    drawHints(hints);
    Screen.flip();

    if (!healthy && t === 180) {
        healthy = true;
        try { if (globalThis.markHealthy) markHealthy(); } catch (e) {}
        log("info", VERSION + ": rodando bem (3s)", { jogos: games.length, apps: apps.length, neutrino: hasNeutrino() });
    }
}
