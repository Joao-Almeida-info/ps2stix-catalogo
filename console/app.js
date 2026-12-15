// PS2 Console - app 1.2: o inicializador completo (estilo PS5, com 720p/1080i)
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

const VERSION = "8.5";
// Modo isolado: a abertura normal nao usa internet (o iniciador nem liga a rede). A internet so
// e usada quando a pessoa aperta Ajustes > Conectar e atualizar, que reabre com a rede ligada.
// (Versao velha do iniciador nao define BOOT_ONLINE: ai continua como antes, conectado.)
const ONLINE = globalThis.BOOT_ONLINE !== false;
const W = 640, H = 448;
const pad = Pads.get();
const ui = globalThis.UI_FONT || new Font("default");

// O ntfy.sh limita mensagens por dia: o app agora junta tudo num arquivo e manda a sessao
// anterior numa mensagem so, na abertura seguinte.
// Depois que a tela comeca, nada de internet: os registros vao para um arquivo no pendrive
// e sao enviados na proxima abertura (antes da tela). Rede no meio da tela pode derrubar o PS2.
let logOffline = true;
function log(level, msg, data) {
    if (!logOffline) { try { remoteLog(level, msg, data); } catch (e) {} return; }
    try {
        const f = std.open(DIR + "pending_logs.txt", "a");
        if (f) { f.puts(JSON.stringify({ l: level, m: msg, d: data === undefined ? null : data, t: Date.now() }) + "\n"); f.close(); }
    } catch (e) {}
}

log("info", VERSION + ": inicio");

// =====================================================================
// utilidades
// =====================================================================
function c8(v) { v = v | 0; return v < 0 ? 0 : (v > 255 ? 255 : v); }
function col(r, g, b, a) { return Color.new(c8(r), c8(g), c8(b), a === undefined ? 128 : c8(a)); }
function lerp(a, b, t) { return a + (b - a) * t; }
function clamp(v, a, b) { return v < a ? a : (v > b ? b : v); }
function ease(t) { return 1 - Math.pow(1 - clamp(t, 0, 1), 3); }
// escala da tela: tudo e desenhado em 640x448 e ampliado para 720p/1080i
let KX = 1, KY = 1, OFX = 0, OFY = 0, BASE_KX = 1, BASE_KY = 1;
function textW(s, scale) {
    try { ui.scale = snap(Math.max(TXT_MIN, scale)) * Math.min(KX, KY); return ui.getTextSize(ascii(s)).width / KX; } catch (e) { return String(s).length * 9 * scale; }
}
// A fonte guarda uma copia de cada letra para cada tamanho usado. Tamanhos demais enchem a
// memoria de video e o PS2 congela ao precisar de letras novas (era isso ao trocar de aba).
// Entao so usamos poucos tamanhos fixos.
const SIZES = [0.62, 0.72, 0.85, 1.0, 1.25];
function snap(v) { let b = SIZES[0]; for (const z of SIZES) if (Math.abs(z - v) < Math.abs(b - v)) b = z; return b; }
// Texto legivel na TV: tamanho minimo maior, texto claro nunca muito transparente e com
// sombra escura por baixo (no 480i entrelacado letra fina e apagada "some").
const TXT_MIN = 0.62;
const SHADOW = Color.new(0, 0, 0, 90);
const ACC = { "á":"a","à":"a","â":"a","ã":"a","ä":"a","é":"e","ê":"e","è":"e","ë":"e","í":"i","ì":"i","î":"i","ï":"i","ó":"o","ò":"o","ô":"o","õ":"o","ö":"o","ú":"u","ù":"u","û":"u","ü":"u","ç":"c","ñ":"n",
    "Á":"A","À":"A","Â":"A","Ã":"A","Ä":"A","É":"E","Ê":"E","È":"E","Í":"I","Ó":"O","Ô":"O","Õ":"O","Ö":"O","Ú":"U","Ü":"U","Ç":"C","Ñ":"N" };
function ascii(s) {
    s = String(s);
    if (!/[^\x20-\x7e]/.test(s)) return s;
    let o = "";
    for (const ch of s) { const k = ch.charCodeAt(0); o += (k >= 32 && k < 127) ? ch : (ACC[ch] || "?"); }
    return o;
}
function print(x, y, s, scale, c) {
    s = ascii(s);
    scale = snap(Math.max(TXT_MIN, scale));
    const r = c & 255, g = (c >>> 8) & 255, b = (c >>> 16) & 255, a = (c >>> 24) & 255;
    const light = (r + g + b) / 3 >= 70;
    if (light && a > 6 && a < 100) c = Color.new(r, g, b, Math.min(128, 40 + a));
    const px = Math.round(x * KX + OFX), py = Math.round(y * KY + OFY), str = String(s);
    ui.scale = scale * Math.min(KX, KY);
    try { ui.dropshadow = 0; } catch (e) {}
    // sombra (texto claro) e letra desenhada 2 vezes, 1 pixel ao lado: tracos finos como "i" e "l"
    // ficavam com menos de 1 pixel e sumiam na TV ("Atv dade", "B b oteca")
    if (light && a > 30) { ui.color = SHADOW; ui.print(px + 2, py + 2, str); }
    ui.color = c;
    ui.print(px, py, str);
    ui.print(px + 1, py, str);
}
function printLite(x, y, s, scale, c) {
    s = ascii(s);
    scale = snap(Math.max(TXT_MIN, scale));
    ui.scale = scale * Math.min(KX, KY);
    try { ui.dropshadow = 0; } catch (e) {}
    ui.color = c;
    ui.print(Math.round(x * KX + OFX), Math.round(y * KY + OFY), String(s));
}
function printLiteR(rx, y, s, scale, c) { printLite(rx - textW(s, scale), y, s, scale, c); }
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
function boxRaw(x, y, w, h, c) { Draw.rect(x * BASE_KX, y * BASE_KY, w * BASE_KX, h * BASE_KY, c); }
function box(x, y, w, h, c) { Draw.rect(x * KX + OFX, y * KY + OFY, w * KX, h * KY, c); }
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
(function flushPendingLogs() {
    if (!ONLINE) return;   // guarda para a proxima vez que conectar
    let txt = "";
    try { txt = readText(DIR + "pending_logs.txt") || ""; } catch (e) {}
    if (!txt) return;
    const lines = txt.split("\n").filter(x => x).slice(-60);
    const items = [];
    lines.forEach(l => { try { const o = JSON.parse(l); items.push(o.m + (o.d ? " " + JSON.stringify(o.d) : "")); } catch (e) {} });
    try { remoteLog("info", "ultima sessao (" + items.length + ")", { linhas: items }); } catch (e) {}
    try { const f = std.open(DIR + "pending_logs.txt", "w"); if (f) f.close(); } catch (e) {}
})();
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
    gsm: 0, logo: false, engine: "neutrino", covers: false, sort: 0,
    video: 0, wide: false
}, readJSON("settings.json", {}));
function saveSettings() { writeJSON("settings.json", settings); }
const ANIM_SPEEDS = [1.0, 1.8, 99];             // normal, rapida, sem animacao
const ANIM_NAMES = ["Normais", "Rapidas", "Desligadas"];
const GSM_MODES = ["", "fp", "fp::1"];
const GSM_NAMES = ["Desligado (480i)", "Progressivo (480p)", "Progressivo + compat."];
const SORT_NAMES = ["A-Z", "Recentes", "Mais jogados", "Favoritos primeiro"];
// 30 quadros por segundo (padrao): metade do trabalho para o PS2, metade das imagens indo para a
// placa de video (menos chance da tela azul) e menos calor. As animacoes andam o dobro por quadro.
function fps30() { return settings.fps !== 60; }
function animK(k) { return Math.min(1, k * ANIM_SPEEDS[settings.anim] * (fps30() ? 2 : 1)); }

// dados por jogo: favorito, vezes jogadas, ultima vez, motor, video, compatibilidade...
const gameData = readJSON("games.json", {});
// chave fixa por arquivo (o codigo do jogo pode ser descoberto depois); migra dados antigos
function gd(g) {
    const k = g.key || g.fname;
    if (!gameData[k]) {
        const old = (g.id && gameData[g.id]) || gameData[g.fname];
        gameData[k] = old ? Object.assign({}, old) : {};
    }
    return gameData[k];
}
function saveGames() { writeJSON("games.json", gameData); }

// =====================================================================
// biblioteca de jogos
// =====================================================================
const NEUTRINO_DIR = "mass0:/APPS/neutrino/";
let neutrinoCache = null;
// Ajustes lia o memory card A CADA QUADRO (30-60x por segundo) para mostrar "instalado".
// Era a aba que mais dava tela azul. Agora le uma vez e guarda.
let mcBootCache = null;
function mcBootInstalled() { if (mcBootCache === null) { try { mcBootCache = fileSize("mc0:/PS2CONSOLE/athena.elf") === 1809076; } catch (e) { mcBootCache = false; } } return mcBootCache; }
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
let hiddenCount = 0;
function scanGames() {
    const list = [];
    hiddenCount = 0;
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
                const custom = gameData[key] || gameData[g.id] || gameData[g.fname];
                if (custom && custom.title) g.title = custom.title;
                g.rgb = hueOf(g.title); g.ini = initials(g.title);
                if (custom && custom.hidden && !settings.showHidden) { hiddenCount++; return; }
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
// Capas: carrega uma a cada 8 quadros e guarda para sempre (ate 16).
// Nunca libera (free) nem otimiza: liberar uma imagem que ja estava na fila da placa de
// video derrubava o PS2 em upload_texture_handler (2.6).
const COVER_MAX = 16;
let coverCount = 0;
let coverLastLoad = -99;
function coverFor(g, canLoad) {
    if (!settings.covers || !g || !g.id) return null;
    if (g.id in coverCache) return coverCache[g.id];
    if (canLoad === false || t - coverLastLoad < 8 || coverCount >= COVER_MAX) return null;
    coverLastLoad = t;
    let img = null;
    // so a capa leve (100x144, 256 cores, ~14 KB de memoria de video). As do OPL em ART/ sao
    // 8x maiores: 7 delas enchiam a memoria de video e o PS2 caia ao trocar de aba.
    for (const p of [smallCover(g)]) {
        if (!exists(p)) continue;
        try {
            writeText(DIR + "cover_test.txt", "testing\n");
            img = new Image(p);
            writeText(DIR + "cover_test.txt", "ok\n");
            break;
        } catch (e) { img = null; }
    }
    coverCache[g.id] = img;
    if (img) coverCount++;
    return img;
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
    // Sem internet o IOP so tem USB e memory card carregados, que e o que o proximo programa
    // precisa: resetar aqui deixava o PS2 sem como ler o arquivo e travava (Conectar e atualizar).
    if (!ONLINE) return;
    if (ONLINE) { try { Network.deinit(); } catch (e) {} }   // sem rede iniciada, deinit pode travar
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
// No modo isolado a rede nem foi iniciada: perguntar o IP nesse estado congela o PS2.
function netCfg() { if (!ONLINE) return {}; try { return Network.getConfig() || {}; } catch (e) { return {}; } }
function req() { const r = new Request(); r.verifyTLS = false; r.followRedirects = true; r.timeout = 30000; r.keepalive = false; return r; }
function httpText(url) {
    const res = req().get(url + (url.indexOf("?") < 0 ? "?" : "&") + "t=" + Date.now());
    if (res.status_code !== 200) throw new Error("HTTP " + res.status_code);
    return res.text;
}
// O githack so entrega texto por HTTP; binarios (.elf, .png, .irx...) ele manda para HTTPS e o
// PS2 da "erro TLS". Por isso cada binario tem uma copia em base64 em bin64/<caminho>.txt.
const B64 = (function () { const t = new Uint8Array(128); const a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; for (let i = 0; i < 64; i++) t[a.charCodeAt(i)] = i; return t; })();
function b64decode(s) {
    s = s.trim();
    let n = s.length; while (n && s.charCodeAt(n - 1) === 61) n--;
    const out = new Uint8Array((n * 3) >> 2);
    let o = 0, i = 0;
    for (; i + 3 < n; i += 4) {
        const a = B64[s.charCodeAt(i)], b = B64[s.charCodeAt(i + 1)], c = B64[s.charCodeAt(i + 2)], d = B64[s.charCodeAt(i + 3)];
        out[o++] = (a << 2) | (b >> 4); out[o++] = ((b & 15) << 4) | (c >> 2); out[o++] = ((c & 3) << 6) | d;
    }
    if (n - i >= 2) { const a = B64[s.charCodeAt(i)], b = B64[s.charCodeAt(i + 1)]; out[o++] = (a << 2) | (b >> 4);
        if (n - i === 3) { const c = B64[s.charCodeAt(i + 2)]; out[o++] = ((b & 15) << 4) | (c >> 2); } }
    return out.subarray(0, o);
}
function b64url(url) {
    const m = /^(http:\/\/raw\.githack\.com\/[^/]+\/[^/]+\/[^/]+\/)(.+)$/.exec(url);
    if (!m || /\.(js|json|txt|md)$/i.test(m[2])) return null;
    return m[1] + "bin64/" + m[2] + ".txt";
}
function httpFile(url, dest) {
    const i = dest.lastIndexOf("/");
    if (i > 0) mkdirs(dest.substring(0, i + 1));
    const alt = b64url(url);
    if (!alt) { req().download(url, dest); return true; }
    // arquivo grande: baixa e grava em pedacos de 256 KB (nunca o arquivo inteiro na memoria)
    let parts = null;
    try { parts = JSON.parse(httpText(alt.replace(/\.txt$/, ".parts.json"))); } catch (e) { parts = null; }
    const f = std.open(dest, "wb");
    if (!f) throw new Error("nao consegui gravar " + dest);
    let total = 0;
    try {
        if (parts && parts.parts) {
            for (let k = 0; k < parts.parts; k++) {
                if (globalThis.onPart) try { globalThis.onPart(k + 1, parts.parts); } catch (e) {}
                let bytes = b64decode(httpText(alt.replace(/\.txt$/, ".p" + ("00" + k).slice(-3) + ".txt")));
                f.write(bytes.buffer, bytes.byteOffset, bytes.length); total += bytes.length;
                bytes = null;
                try { std.gc(); } catch (e) {}
            }
        } else {
            const bytes = b64decode(httpText(alt));
            f.write(bytes.buffer, bytes.byteOffset, bytes.length); total = bytes.length;
        }
    } finally { f.close(); }
    const got = fileSize(dest);
    if (got !== total || (parts && parts.size && got !== parts.size)) throw new Error("gravou " + got + " de " + (parts ? parts.size : total) + " bytes");
    return true;
}
let store = { loaded: false, loading: false, apps: [], error: "" };
function loadStore() {
    store.loading = true;
    try {
        let txt = null;
        if (!ONLINE) { txt = readText(DIR + "catalog_cache.json"); if (!txt) throw new Error("sem internet: Ajustes > Conectar e atualizar"); }
        else { try { txt = httpText(RAW + "catalog.json"); writeText(DIR + "catalog_cache.json", txt); } catch (e) { txt = readText(DIR + "catalog_cache.json"); if (!txt) throw e; } }
        const cat = JSON.parse(txt);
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
// Internet no meio da tela congela o PS2 (aconteceu na Loja, no controle remoto...). Entao tudo que
// usa a internet vai para uma fila e e feito na PROXIMA ABERTURA, antes da tela, onde nunca travou.
const NET_TASKS = {
    store: a => installStoreItem(a),
    covers: () => syncCovers(true),
    neutrino: () => installNeutrino(),
    athena: () => installAutoRestart(),
    mcboot: () => installMcBoot()
};
const NET_NAMES = { store: "instalar da loja", covers: "baixar capas", neutrino: "instalar o Neutrino", athena: "instalar o Athena corrigido", mcboot: "instalar o inicio direto" };
function deferNet(kind, arg) {
    const q = settings.netQueue || [];
    if (!q.some(x => x.k === kind && JSON.stringify(x.a) === JSON.stringify(arg || null))) q.push({ k: kind, a: arg || null });
    settings.netQueue = q; saveSettings();
    toastMsg("Vou " + NET_NAMES[kind] + " quando conectar (Ajustes > Conectar e atualizar)");
}
function startJob(title, steps, onDone) { job = { title: title, steps: steps, i: 0, msg: "", done: false, error: "", onDone: onDone }; }
function jobTick() {
    if (!job || job.done) return;
    if (job.i >= job.steps.length) { job.done = true; if (job.onDone) job.onDone(); return; }
    try { job.msg = job.steps[job.i]() || job.msg; job.i++; }
    catch (e) { job.error = String(e).substring(0, 60); job.done = true; log("warn", job.title + " falhou: " + e); }
}
// os.stat nao funciona no pendrive deste Athena (dava -1); abre o arquivo e mede
function fileSize(p) {
    try { const f = std.open(p, "rb"); if (!f) return -1; f.seek(0, std.SEEK_END); const n = f.tell(); f.close(); return n; } catch (e) {}
    try { const st = os.stat(p); const o = Array.isArray(st) ? st[0] : st; if (o && o.size !== undefined && (!Array.isArray(st) || st[1] === 0)) return o.size; } catch (e) {}
    return -1;
}
// baixa arquivo por arquivo; se travar, a proxima tentativa continua de onde parou
function installNeutrino() {
    writeText(DIR + "install.txt", "inicio\n");
    log("info", "neutrino: instalacao comecou");
    let count = 0, skipped = 0;
    const steps = [() => {
        const manifest = JSON.parse(httpText(RAW + "console/neutrino/manifest.json"));
        manifest.files.forEach(f => job.steps.push(() => {
            const dest = NEUTRINO_DIR + f.path;
            if (fileSize(dest) === f.size) { skipped++; return "ja tinha: " + f.path; }
            writeText(DIR + "install.txt", "baixando " + f.path + "\n");
            httpFile(RAW + "console/neutrino/" + f.path, dest);
            const got = fileSize(dest);
            if (got !== -1 && got !== f.size) throw new Error(f.path + " veio com " + got + " de " + f.size + " bytes");
            count++;
            if (count % 10 === 0) log("info", "neutrino: " + count + " arquivos baixados", { ultimo: f.path });
            return f.path;
        }));
        return "Lista de arquivos: " + manifest.files.length;
    }];
    startJob("Instalando Neutrino", steps, () => {
        neutrinoCache = null;
        writeText(DIR + "install.txt", "pronto\n");
        log("info", "neutrino: instalado", { ok: hasNeutrino(), baixados: count, jaTinha: skipped });
        toastMsg(hasNeutrino() ? "Neutrino instalado!" : "Falhou: neutrino.elf nao apareceu");
    });
}
function checkInstall() {
    const st = (readText(DIR + "install.txt") || "").trim();
    if (st.indexOf("baixando ") === 0 || st === "inicio") {
        const where = st.replace("baixando ", "");
        log("warn", "neutrino: instalacao parou em " + where);
        toastMsg("Instalacao parou em " + cut(where, 22) + ". Tente de novo: continua de onde parou");
        writeText(DIR + "install.txt", "interrompida em " + where + "\n");
    }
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
// desenho: formas, fundo, topo, rodape
// =====================================================================
// formato da TV: em 16:9 a TV estica a imagem, entao encolhemos as formas na horizontal
function SX() { return settings.wide ? 0.75 : 1; }
// circulo feito com faixas de retangulo (o Draw.circle travou o seu PS2 na 1.4/1.5)
// formas retas e limpas (circulos feitos de retangulo ficavam serrilhados na TV)
// Cantos arredondados sem Draw.circle (que trava este Athena): o retangulo do meio mais
// algumas faixas finas em cima e embaixo, cada uma um pouco mais estreita (forma de PS5).
const RR_CACHE = {};
function rrInsets(r) {
    if (RR_CACHE[r]) return RR_CACHE[r];
    const n = Math.max(2, Math.min(20, r));
    const out = [];
    for (let k = 0; k < n; k++) { const dy = r - (k + 0.5) * r / n; out.push(r - Math.sqrt(Math.max(0, r * r - dy * dy))); }
    return (RR_CACHE[r] = { n: n, ins: out });
}
function rrect(x, y, w, h, r, c) {
    r = Math.min(r | 0, Math.floor(h / 2), Math.floor(w / 2));
    if (r < 2) { box(x, y, w, h, c); return; }
    // faixas em linhas inteiras e sem sobrepor (sobreposicao deixava listras no transparente);
    // faixas seguidas com a mesma largura viram um retangulo so (menos desenhos por quadro)
    const q = rrInsets(r);
    x = Math.round(x); y = Math.round(y); w = Math.round(w); h = Math.round(h);
    let top = 0;   // ate onde (de cima) as faixas ainda tem recuo
    const runs = [];
    for (let k = 0; k < q.n; k++) {
        const i = Math.round(q.ins[k]);
        const a = Math.round(k * r / q.n), b = Math.round((k + 1) * r / q.n);
        if (b <= a) continue;
        if (i <= 0) break;
        if (runs.length && runs[runs.length - 1].i === i) runs[runs.length - 1].b = b; else runs.push({ i: i, a: a, b: b });
        top = b;
    }
    box(x, y + top, w, h - 2 * top, c);
    runs.forEach(u => { box(x + u.i, y + u.a, w - 2 * u.i, u.b - u.a, c); box(x + u.i, y + h - u.b, w - 2 * u.i, u.b - u.a, c); });
}
function circle(x, y, r, c) { rrect(x - r, y - r, r * 2, r * 2, r, c); }
// particulas de luz (bokeh) estilo PS5
const bokeh = [];
for (let i = 0; i < 12; i++) bokeh.push({ x: Math.random() * W, y: 40 + Math.random() * 300, r: 18 + Math.random() * 60, vx: (Math.random() - 0.5) * 0.25, vy: (Math.random() - 0.5) * 0.12, a: 5 + Math.random() * 9 });

function bgAt(y) {
    const bands = 14, bh = Math.ceil(H / bands), i = clamp(Math.floor(y / bh), 0, bands - 1);
    const k = 0.62 - Math.pow(i / bands, 1.3) * 0.55;
    return col(bg[0] * k, bg[1] * k, bg[2] * k);
}
// apaga os cantos de uma imagem retangular (capa) pintando por cima a cor do que esta atras
function roundCorners(x, y, w, h, r, colorAt) {
    const q = rrInsets(r);
    x = Math.round(x); y = Math.round(y); w = Math.round(w); h = Math.round(h);
    for (let k = 0; k < q.n; k++) {
        const i = Math.round(q.ins[k]); if (i <= 0) continue;
        const a = Math.round(k * r / q.n), b = Math.round((k + 1) * r / q.n); if (b <= a) continue;
        const ct = colorAt(y + a), cb = colorAt(y + h - b);
        box(x, y + a, i, b - a, ct); box(x + w - i, y + a, i, b - a, ct);
        box(x, y + h - b, i, b - a, cb); box(x + w - i, y + h - b, i, b - a, cb);
    }
}
function drawBackground() {
    let target = accent();
    if (tab === 0 && games[sel]) { const g = games[sel].rgb; target = [(g[0] * 1.2 + target[0]) / 2, (g[1] * 1.2 + target[1]) / 2, (g[2] * 1.2 + target[2]) / 2]; }
    for (let i = 0; i < 3; i++) bg[i] = lerp(bg[i], target[i], animK(0.04));
    // degrade vertical: claro em cima, quase preto embaixo
    const bands = 14, bh = Math.ceil(H / bands);
    for (let i = 0; i < bands; i++) {
        const k = 0.62 - Math.pow(i / bands, 1.3) * 0.55;
        boxRaw(0, i * bh, W, bh + 1, col(bg[0] * k, bg[1] * k, bg[2] * k));
    }
    if (false) {
        bokeh.forEach(b => {
            b.x += b.vx; b.y += b.vy;
            if (b.x < -80) b.x = W + 60; if (b.x > W + 80) b.x = -60;
            if (b.y < 0 || b.y > 360) b.vy = -b.vy;
            circle(b.x, b.y, b.r, col(255, 255, 255, b.a));
        });
    }
    // brilho do topo (luz vindo de cima, como no PS5)
    boxRaw(0, 0, W, 2, col(255, 255, 255, 25));
}
function drawAvatar(x, y, r) {
    const a = accent();
    circle(x, y, r, col(a[0] * 1.6 + 40, a[1] * 1.6 + 40, a[2] * 1.6 + 40));
    printC(x, y - 9, (settings.nick[0] || "?").toUpperCase(), 0.6, col(255, 255, 255, 128));
}
let clockOffset = null;   // diferenca entre a hora da internet e o relogio do PS2
function nowDate() {
    if (clockOffset === null) return new Date();
    // hora UTC da internet + fuso (Bahia: UTC-3), lida com getUTC*
    return new Date(Date.now() + clockOffset + (settings.tz !== undefined ? settings.tz : -3) * 3600000);
}
function clockText() {
    try {
        const d = nowDate();
        if (clockOffset !== null) {
            let h = d.getUTCHours(); const m = ("0" + d.getUTCMinutes()).slice(-2);
            if (!settings.clock24) { const ap = h >= 12 ? "pm" : "am"; h = h % 12 || 12; return h + ":" + m + ap; }
            return ("0" + h).slice(-2) + ":" + m;
        }
        let h = d.getHours(); const m = ("0" + d.getMinutes()).slice(-2);
        if (!settings.clock24) { const ap = h >= 12 ? "pm" : "am"; h = h % 12 || 12; return h + ":" + m + ap; }
        return ("0" + h).slice(-2) + ":" + m;
    } catch (e) { return ""; }
}
function drawTopBar() {
    let x = 30;
    TABS.forEach((name, i) => {
        const active = i === tab;
        const sc = active ? 0.72 : 0.58;
        print(x, 16, name, sc, active ? col(255, 255, 255, 128) : col(220, 220, 220, 62));
        if (active) rrect(x, 38, textW(name, sc) * ease(tabAnim), 4, 2, col(255, 255, 255, 110));
        x += textW(name, sc) + 20;
    });
    const clock = clockText();
    printR(W - 24, 17, clock, 0.64, col(255, 255, 255, 128));
    const cx = W - 24 - textW(clock, 0.64) - 26;
    drawAvatar(cx, 27, 11);
}
function drawHints(text) {
    box(0, H - 26, W, 26, col(0, 0, 0, 55));
    print(24, H - 21, text, 0.44, col(230, 230, 230, 95));
    if (toastT > 0) {
        toastT--;
        const a = Math.min(128, toastT * 4);
        const w = textW(toast, 0.56) + 40;
        const y = H - 60 + (1 - ease(Math.min(1, (200 - toastT) / 15))) * 30;
        rrect(W - w - 16, y, w, 30, 15, col(10, 12, 20, a * 0.85));
        circle(W - w - 2, y + 15, 4, aLight(a));
        print(W - w + 2, y + 7, toast, 0.56, col(255, 255, 255, a));
    }
}

// =====================================================================
// aba Jogos: fileira de icones (titulo ao lado do selecionado), destaque e cartoes
// =====================================================================
const ICON = 62, BIG = 92, IGAP = 12, ROW_Y = 64, ROW_X = 34;
let gapAnim = 0;      // espaco animado para o titulo ao lado do icone selecionado
function iconColor(g, k) { const c = g.rgb; return col(c[0] * 1.7 * k + 20, c[1] * 1.7 * k + 20, c[2] * 1.7 * k + 20); }
function drawIcon(g, x, y, w, h, selected, maskFn) {
    const cov = coverFor(g, true);
    if (cov) {
        try { cov.width = w * KX; cov.height = h * KY; cov.draw(x * KX + OFX, y * KY + OFY); } catch (e) {}
        const dark = col(10, 12, 20, 128);
        roundCorners(x, y, w, h, 9, maskFn || (selected ? (() => dark) : bgAt));
    } else {
        rrect(x, y, w, h, 9, iconColor(g, selected ? 1 : 0.8));
        printC(x + w / 2, y + h * 0.2, g.ini, (selected ? 1.25 : 0.85), col(255, 255, 255, 120));
    }
    if (gd(g).fav) circle(x + w - 9, y + 9, 5, col(255, 210, 80));
}
function drawGameRow(introE) {
    const sx = SX();
    const g = games[sel];
    const titleW = textW(cut(g.title, 26), 0.62) + 28;
    gapAnim = lerp(gapAnim, titleW, animK(0.2));
    let x = ROW_X + (1 - introE) * 300;
    // icones antes do selecionado saem pela esquerda (como no PS5 o selecionado fica no inicio)
    const start = Math.max(0, Math.floor(pos) - 1);
    x -= (pos - start) * (ICON * sx + IGAP);
    for (let i = start; i < games.length && x < W; i++) {
        const near = clamp(1 - Math.abs(i - pos), 0, 1);
        const size = ICON + (BIG - ICON) * near;
        const w = size * sx;
        const y = ROW_Y + (BIG - size) / 2;
        if (x + w > -10) {
            if (i === sel) {
                rrect(x - 4, y - 4, w + 8, size + 8, 12, col(255, 255, 255, 110 + Math.sin(t / 12) * 18));
                rrect(x - 1, y - 1, w + 2, size + 2, 9, col(10, 12, 20, 120));
                drawIcon(games[i], x, y, w, size, true);
                const ta = 128 * ease(titleFade);
                print(x + w + 14, y + size / 2 - 12, cut(g.title, 26), 0.62, col(255, 255, 255, ta));
            } else {
                drawIcon(games[i], x, y, w, size, false);
            }
        }
        x += w + IGAP + (i === sel ? gapAnim * near : 0);
    }
}
function drawHeroArt(g, a) {
    // "arte" do jogo a direita, como a capa grande no PS5
    const w = 150, h = 212, x = W - w - 44, y = 170 + (1 - ease(titleFade)) * 10;
    rrect(x - 5, y - 5, w + 10, h + 10, 18, col(0, 0, 0, a * 0.35));
    const cov = coverFor(g, true);
    if (cov) {
        try { cov.width = w * KX; cov.height = h * KY; cov.draw(x * KX + OFX, y * KY + OFY); } catch (e) {}
        roundCorners(x, y, w, h, 14, () => col(0, 0, 0, 128));
    } else {
        rrect(x, y, w, h, 14, iconColor(g, 0.9));
        printC(x + w / 2, y + h / 2 - 28, g.ini, 1.25, col(255, 255, 255, a * 0.9));
        printC(x + w / 2, y + h - 40, "sem capa", 0.45, col(255, 255, 255, a * 0.6));
    }
}
function drawHero(introE) {
    const g = games[sel], d = gd(g);
    const a = 128 * ease(titleFade) * introE, yo = (1 - ease(titleFade)) * 14;
    drawHeroArt(g, a);
    // titulo grande (no lugar do "logo" do jogo no PS5)
    const big = cut(g.title, 19);
    print(ROW_X + 4, 186 + yo, big, 1.25, col(255, 255, 255, a));
    const meta = [g.id || "codigo ?", g.kind, fmtSize(g.size)].filter(x => x).join("   |   ");
    print(ROW_X + 6, 232 + yo, meta, 0.5, col(230, 230, 230, a * 0.75));
    // botoes: Jogar (pilula branca) e "..." (circulo)
    const by = 262 + yo;
    rrect(ROW_X + 4, by, 150 * SX() + 30, 38, 19, col(255, 255, 255, a));
    printC(ROW_X + 4 + (150 * SX() + 30) / 2, by + 9, "Jogar", 0.72, col(15, 15, 20, a));
    circle(ROW_X + 4 + 150 * SX() + 64, by + 19, 19, col(255, 255, 255, a * 0.22));
    printC(ROW_X + 4 + 150 * SX() + 64, by + 4, "...", 0.8, col(255, 255, 255, a));
    // cartoes de atividade
    const engine = gameEngineName(g);
    const cards = [
        ["Atividade", d.plays ? "Jogado " + d.plays + "x" : "Nunca jogado", d.last ? "Ultima: " + fmtDate(d.last) : "Aperte X para jogar"],
        ["Como abre", "via " + engine, (GSM_NAMES[d.gsm !== undefined ? d.gsm : settings.gsm] || "") + ((d.gc && d.gc.length) ? "  compat " + d.gc.join("") : "")],
        ["Biblioteca", (sel + 1) + " de " + games.length, "Ordem: " + SORT_NAMES[settings.sort] + (d.fav ? "  *fav" : "")]
    ];
    // dois cartoes na esquerda (a direita fica a capa)
    const cw = 186, cy = 310 + yo;
    cards.slice(0, 2).forEach((c, i) => {
        const cx = ROW_X + i * (cw + 12);
        rrect(cx, cy, cw, 70, 14, col(0, 0, 0, a * 0.32));
        print(cx + 14, cy + 9, c[0], 0.5, col(95, 100, 118, a));
        print(cx + 14, cy + 28, cut(c[1], 17), 0.6, col(255, 255, 255, a));
        print(cx + 14, cy + 49, cut(c[2], 21), 0.45, col(105, 105, 112, a));
    });
}
function gameEngineName(g) {
    const d = gd(g);
    return (d.engine || settings.engine) === "neutrino" && hasNeutrino() && /\.iso$/i.test(g.fname) ? "Neutrino" : "OPL";
}
function drawGames() {
    const introE = ease(intro);
    if (!games.length) {
        print(40, 140, "Nenhum jogo encontrado", 0.95, col(255, 255, 255, 128));
        print(40, 180, "Coloque os .iso/.zso em DVD/ ou CD/ no pendrive.", 0.58, col(220, 220, 220, 100));
        print(40, 205, "Depois aperte START para recarregar a lista.", 0.58, col(220, 220, 220, 100));
        return;
    }
    drawGameRow(introE);
    drawHero(introE);
}
function inputGames() {
    if (pad.justPressed(Pads.START) && !games.length) { scanGames(); toastMsg(games.length + " jogos"); return; }
    if (!games.length) return;
    if (pad.justPressed(Pads.RIGHT)) sel = Math.min(games.length - 1, sel + 1);
    if (pad.justPressed(Pads.LEFT)) sel = Math.max(0, sel - 1);
    // L2/R2: pula para a letra anterior/proxima
    const letter = i => (games[i].title[0] || "").toUpperCase();
    if (pad.justPressed(Pads.R2)) { const L = letter(sel); let i = sel; while (i < games.length - 1 && letter(i) === L) i++; sel = i; toastMsg("Letra " + letter(sel)); }
    if (pad.justPressed(Pads.L2)) { let i = sel; if (i > 0) i--; const L = letter(i); while (i > 0 && letter(i - 1) === L) i--; sel = i; toastMsg("Letra " + letter(sel)); }
    if (pad.justPressed(Pads.CROSS)) launchGame(games[sel]);
    if (pad.justPressed(Pads.SQUARE)) {
        const d = gd(games[sel]); d.fav = !d.fav; saveGames();
        toastMsg(d.fav ? "Adicionado aos favoritos" : "Removido dos favoritos");
    }
    if (pad.justPressed(Pads.TRIANGLE)) openGameMenu(games[sel]);
    if (pad.justPressed(Pads.UP)) overlay = { kind: "grid", sel: sel, top: 0, anim: 0 };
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
    items.push({ label: "Renomear", value: d.title ? "personalizado" : "", act: () => openKeyboard("Nome do jogo", g.title.substring(0, 16), v => {
        if (v) { d.title = v; saveGames(); const key = g.key; scanGames(); sel = Math.max(0, games.findIndex(x => x.key === key)); pos = sel; toastMsg("Renomeado"); }
    }) });
    items.push({ label: d.hidden ? "Mostrar na lista" : "Esconder da lista", value: "", act: () => {
        d.hidden = !d.hidden; saveGames(); overlay = null; scanGames(); sel = clamp(sel, 0, Math.max(0, games.length - 1)); pos = sel;
        toastMsg(d.hidden ? "Escondido (Ajustes > Mostrar ocultos)" : "Visivel de novo");
    } });
    items.push({ label: "Informacoes", value: "", act: () => { overlay = { kind: "info", g: g, anim: 0 }; } });
    return items;
}

// =====================================================================
// listas genericas (Apps, Loja, Midia, Ajustes)
// =====================================================================
// Listas (Apps, Loja, Midia, Ajustes) leves: o PS2 congelava ao abrir Loja/Ajustes.
// Fundo e selecao em retangulos simples, icone quadradinho, texto numa passada so,
// no maximo 6 linhas visiveis e descricao curta.
function drawList(state, items, opts) {
    const top = 64 + (opts.title ? 30 : 0), rowH = 32, visible = 6;
    const introE = ease(tabAnim);
    const ox = Math.round((1 - introE) * 50);
    if (opts.title) printLite(36 + ox, 58, opts.title, 0.82, col(255, 255, 255, 128));
    if (!items.length) { printLite(40 + ox, top + 40, opts.empty || "Nada aqui", 0.66, col(230, 230, 230, 110)); return; }
    state.sel = clamp(state.sel, 0, items.length - 1);
    const first = clamp(state.sel - 3, 0, Math.max(0, items.length - visible));
    const targetY = top + (state.sel - first) * rowH;
    state.y = state.y ? lerp(state.y, targetY, animK(0.35)) : targetY;
    const lw = W - 72, n = Math.min(items.length, visible);
    box(28 + ox, top - 10, lw + 16, n * rowH + 14, col(0, 0, 0, 40));
    box(36 + ox, Math.round(state.y - 4), lw, rowH - 3, col(255, 255, 255, 124));
    for (let i = first; i < first + n; i++) {
        const it = items[i];
        const y = top + (i - first) * rowH;
        const on = i === state.sel && Math.abs(state.y - targetY) < 6;
        const tc = on ? col(15, 15, 22, 128) : col(255, 255, 255, 115);
        if (it.icon) box(48 + ox, y + 4, 12, 12, it.iconCol || col(200, 200, 200));
        printLite((it.icon ? 70 : 50) + ox, y + 1, cut(it.label, 30), 0.56, tc);
        if (it.value !== undefined && it.value !== "") printLiteR(W - 48 + ox, y + 3, cut(it.value, 18), 0.47, on ? col(50, 50, 60, 128) : col(215, 215, 215, 100));
    }
    if (items.length > visible) printLiteR(W - 36, top - 30, (state.sel + 1) + "/" + items.length, 0.44, col(220, 220, 220, 100));
    const cur = items[state.sel];
    const desc = (cur && cur.desc) || opts.footer;
    if (desc) printLite(40 + ox, top + n * rowH + 12, cut(desc, 50), 0.45, col(225, 225, 225, 110));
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
function iconColorFor(name) { const c = hueOf(name); return col(c[0] * 1.8 + 20, c[1] * 1.8 + 20, c[2] * 1.8 + 20); }
function appItems() { return apps.map(a => ({ icon: true, iconCol: iconColorFor(a.title), desc: a.path, label: a.title, value: a.special ? "memory card" : (a.path.split("/").slice(-2, -1)[0] || ""), a: a })); }

// ---------- Loja ----------
let storeInstalled = {};
function refreshInstalled() { storeInstalled = {}; store.apps.forEach(a => { storeInstalled[a.dest] = exists(a.dest); }); }
function storeItems() { return store.apps.map(a => ({ icon: true, iconCol: iconColorFor(a.name), desc: a.desc || a.dest, label: a.name, value: (storeInstalled[a.dest] ? "instalado  " : "") + fmtSize(a.size), a: a })); }

// ---------- Midia (explorador do pendrive, so leitura) ----------
function loadMedia() {
    const list = listDir(mediaPath).sort((a, b) => (a.dir !== b.dir) ? (a.dir ? -1 : 1) : (a.name.toLowerCase() < b.name.toLowerCase() ? -1 : 1));
    mediaItems = [];
    if (/^[a-z0-9]+:\/.+/i.test(mediaPath)) mediaItems.push({ label: "..  (voltar)", value: "", up: true });
    list.filter(e => e && typeof e.name === "string" && e.name.length < 120 && !/[\x00-\x1f]/.test(e.name)).slice(0, 200).forEach(e => mediaItems.push({ label: (e.dir ? "[ ] " : "") + e.name, value: e.dir ? "pasta" : fmtSize(e.size), e: e }));
    lists.media.sel = 0;
}

// ---------- Ajustes ----------
function settingsItems() {
    return [
        { label: "Apelido", desc: "Aparece no topo, ao lado do relogio", value: settings.nick, act: () => openKeyboard("Apelido", settings.nick, v => { settings.nick = v || settings.nick; saveSettings(); }) },
        { label: "Teste de hardware", desc: "Mede processador, memorias, pendrive, memory cards, rede e temperatura", value: "", act: () => { overlay = { kind: "hw", anim: 0, res: runHardwareTest() }; } },
        { label: "Temperatura", desc: "Painel com a temperatura agora e dos ultimos 4 minutos", value: tempOk ? (tempNow !== null ? tempNow.toFixed(1) + " C" : "ver") : "indisponivel", act: () => { overlay = { kind: "temp", anim: 0 }; } },
        { label: "Saida de video (experimental)", desc: "1080i leve: desenha em 640x540 e o PS2 estica para 1080i. Sem imagem? espere 10 s", value: VIDEO_NAMES[settings.video_pending !== undefined ? settings.video_pending : (settings.video || 0)] + (settings.video_pending !== undefined ? " (reiniciar)" : ""), act: () => { const cur = settings.video_pending !== undefined ? settings.video_pending : (settings.video || 0); tryVideo(VIDEO_CYCLE[(VIDEO_CYCLE.indexOf(cur) + 1) % VIDEO_CYCLE.length]); } },
        { label: "Formato da TV", desc: "16:9 deixa quadrados certinhos em TV widescreen", value: settings.wide ? "16:9 (widescreen)" : "4:3", act: () => { settings.wide = !settings.wide; saveSettings(); } },
        { label: "Quadros por segundo", desc: "30 deixa o PS2 mais leve, frio e estavel. 60 e mais fluido", value: fps30() ? "30 (leve)" : "60", act: () => { settings.fps = fps30() ? 60 : 30; saveSettings(); } },
        { label: "Tema de cor", desc: "Cor de fundo e de destaque", value: THEMES[settings.theme].name, act: () => { settings.theme = (settings.theme + 1) % THEMES.length; saveSettings(); } },
        { label: "Animacoes", desc: "Rapidas ou desligadas deixam tudo mais agil", value: ANIM_NAMES[settings.anim], act: () => { settings.anim = (settings.anim + 1) % ANIM_NAMES.length; saveSettings(); } },
        { label: "Relogio", value: settings.clock24 ? "24 horas" : "12 horas", act: () => { settings.clock24 = !settings.clock24; saveSettings(); } },
        { label: "Ordem dos jogos", value: SORT_NAMES[settings.sort], act: () => { settings.sort = (settings.sort + 1) % SORT_NAMES.length; saveSettings(); sortGames(); } },
        { label: "Motor padrao", desc: "Neutrino abre o jogo direto; OPL abre o Open PS2 Loader", value: settings.engine === "neutrino" ? "Neutrino" : "OPL", act: () => { settings.engine = settings.engine === "neutrino" ? "opl" : "neutrino"; saveSettings(); } },
        { label: "Video padrao (Neutrino)", desc: "Modo de video forcado dentro dos jogos (480p precisa de componente)", value: GSM_NAMES[settings.gsm], act: () => { settings.gsm = (settings.gsm + 1) % GSM_MODES.length; saveSettings(); } },
        { label: "Logo do PS2 ao abrir jogo", value: settings.logo ? "Sim" : "Nao", act: () => { settings.logo = !settings.logo; saveSettings(); } },
        { label: "Baixar capas agora", desc: "Pega no GitHub as capas dos seus jogos que faltam na pasta ART", value: "", act: () => deferNet("covers") },
        { label: "Capas (experimental)", desc: "Usa as capas da pasta ART. Se travar, desliga sozinho", value: coverBroken ? "travou, desligado" : (settings.covers ? "Ligado" : "Desligado"), act: () => { settings.covers = !settings.covers; coverBroken = false; saveSettings(); toastMsg(settings.covers ? "Capas ligadas: se travar, desligo sozinho" : "Capas desligadas"); } },
        { label: hasNeutrino() ? "Reinstalar Neutrino" : "Instalar Neutrino (abre jogos direto)", desc: "Baixa uns 470 KB. Se parar no meio, continua de onde parou", value: hasNeutrino() ? "instalado" : "nao instalado", act: () => deferNet("neutrino") },
        { label: "Iniciar direto no PS2 Console", desc: "Instala no memory card e ajusta o FreeMcBoot (R1 continua abrindo o de sempre)", value: mcBootInstalled() ? "instalado" : "", act: () => deferNet("mcboot") },
        { label: "Desfazer inicio direto", desc: "Volta a configuracao do FreeMcBoot de antes (backup FREEMCB.PS2)", value: "", act: () => { overlay = { kind: "confirm", title: "Desfazer", text: "Restaurar o FreeMcBoot de antes?", yes: undoMcBoot, anim: 0 }; } },
        { label: "Controle remoto", desc: "Comandos pelo ntfy.sh/ps2console-ctl-jp-9q4r7t (ex.: jogar tekken)", value: ctlOn ? "Ligado" : "Desligado", act: () => { ctlOn = !ctlOn; settings.remote2 = ctlOn; saveSettings(); log("info", "controle remoto " + (ctlOn ? "ligado" : "desligado")); } },
        { label: "Mostrar jogos ocultos", desc: "Jogos escondidos pelo menu do jogo (Triangulo)", value: settings.showHidden ? "Sim" : ("Nao (" + hiddenCount + ")"), act: () => { settings.showHidden = !settings.showHidden; saveSettings(); scanGames(); sel = clamp(sel, 0, Math.max(0, games.length - 1)); pos = sel; } },
        { label: "Recarregar jogos e apps", value: "", act: () => { devCache = null; scanGames(); scanApps(); toastMsg(games.length + " jogos, " + apps.length + " apps"); } },
        { label: "Conectar e atualizar", desc: "Reabre com internet: atualizacao, capas, loja, novidades e o que estiver na fila", value: ONLINE ? "conectado" : "isolado", act: () => { exitRequest = { label: "Conectando", run: goOnline }; } },
        { label: "Reiniciar o PS2 Console", desc: "Reabre do zero sem desligar o PS2 (tambem: SELECT > Reiniciar)", value: "", act: () => { exitRequest = { label: "Reiniciando", run: restartApp }; } },
        { label: "Atualizar agora", desc: "Reabre o PS2 Console na hora para baixar a versao nova (sem desligar o PS2)", value: "v" + VERSION, act: () => { exitRequest = { label: "Conectando", run: goOnline }; } },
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
    rrect(x, y, w, h, 16, col(18, 22, 34, 120 * e));
    rrect(x + w / 2 - 30, y + 6, 60, 4, 2, aLight(110 * e));
    print(x + 20, y + 16, title, 0.75, col(255, 255, 255, 128 * e));
    return { x: x, y: y, e: e };
}
// ---------- teste de hardware (sem internet: so medicoes locais) ----------
function runHardwareTest() {
    const R = [];   // [nome, valor, ok(true/false/null)]
    // virgula no lugar do ponto decimal: o ponto e fino demais e sumia na TV ("551 C")
    const add = (n, v, ok) => R.push([n, String(v).replace(/(\d)\.(\d)/g, "$1,$2"), ok]);
    try { const c = System.getCPUInfo(); add("Processador (EE)", "rev " + c.revision + "  cache " + c.ICacheSize + "/" + c.DCacheSize + " KB", true); } catch (e) { add("Processador (EE)", "nao informou", null); }
    try {
        const t0 = Date.now(); let n = 0, x = 0;
        while (Date.now() - t0 < 150) { for (let i = 0; i < 1000; i++) x = (x + i * 7) % 1000003; n += 1000; }
        const ops = Math.round(n / 150);
        add("Velocidade do JS", ops + " mil op/s", ops > 300);
    } catch (e) { add("Velocidade do JS", "erro", false); }
    try { const m = System.getMemoryStats(); const used = (m.used || 0) / 1048576; add("Memoria principal", used.toFixed(1) + " MB usados de 32 MB", used < 24); } catch (e) { add("Memoria principal", "nao informou", null); }
    try { const g = System.getGPUInfo(); add("Placa de video (GS)", "id " + g.id + "  rev " + g.revision, true); } catch (e) {}
    try { const v = Screen.getMemoryStats(Screen.VRAM_USED_TOTAL) / 1048576; add("Memoria de video", v.toFixed(2) + " MB usados de 4 MB", v < 3.5); } catch (e) { add("Memoria de video", "nao informou", null); }
    try { const avg = frameMs.reduce((a, b) => a + b, 0) / Math.max(1, frameMs.length); const fps = avg > 0 ? 1000 / avg : 0; add("Quadros por segundo", fps.toFixed(0) + " (meta " + (fps30() ? 30 : 60) + ")", fps >= (fps30() ? 25 : 50)); } catch (e) {}
    try { const tt = System.getTemperature(); add("Temperatura", (Math.round(tt * 10) / 10) + " C", tt < 60); } catch (e) { add("Temperatura", "nao informou", null); }
    // pendrive: leitura e gravacao
    try {
        const src = [DIR + "athena.elf", DIR + "app.js"].find(p => fileSize(p) > 0);
        const f = std.open(src, "rb"); const buf = new ArrayBuffer(256 * 1024); let rd = 0; const t0 = Date.now();
        for (let i = 0; i < 4; i++) { const r = f.read(buf, 0, buf.byteLength); if (!r) break; rd += r; }
        f.close(); const ms = Math.max(1, Date.now() - t0); const mbs = rd / 1048576 / (ms / 1000);
        add("Pendrive (leitura)", mbs.toFixed(2) + " MB/s", mbs > 0.8);
    } catch (e) { add("Pendrive (leitura)", "erro: " + e, false); }
    try {
        const tmp = DIR + "teste_hw.tmp", buf = new ArrayBuffer(256 * 1024); const t0 = Date.now();
        const f = std.open(tmp, "wb"); f.write(buf, 0, buf.byteLength); f.close();
        const ms = Math.max(1, Date.now() - t0); const ok = fileSize(tmp) === buf.byteLength; try { os.remove(tmp); } catch (e) {}
        const mbs = 0.25 / (ms / 1000);
        add("Pendrive (gravacao)", ok ? mbs.toFixed(2) + " MB/s" : "falhou", ok && mbs > 0.3);
    } catch (e) { add("Pendrive (gravacao)", "erro: " + e, false); }
    for (const port of [0, 1]) {
        try { const mc = System.getMCInfo(port); if (mc && mc.type) add("Memory card " + (port + 1), Math.round((mc.freemem || 0)) + " KB livres" + (mc.format ? "" : " (sem formatar)"), (mc.freemem || 0) > 500); else add("Memory card " + (port + 1), "vazio", null); } catch (e) { add("Memory card " + (port + 1), "nao leu", null); }
    }
    add("Correcao da tela azul", slotStatus + (slotFix ? ("  zerada " + slotZeroed + "x" + (slotFirst !== null ? "  lixo visto 0x" + slotFirst.toString(16) : "  sem lixo")) : ""), slotFix ? true : null);
    try { const ip = netCfg().ip; add("Rede (cabo)", ip ? "IP " + ip : "sem IP", !!ip); } catch (e) { add("Rede (cabo)", "desligada", null); }
    add("Controle", "respondendo", true);
    try { writeText(DIR + "diagnostico.txt", R.map(r => (r[2] === false ? "[!] " : "[ok] ") + r[0] + ": " + r[1]).join("\n") + "\n"); } catch (e) {}
    log("info", "teste de hardware", { itens: R.map(r => r[0] + ": " + r[1]) });
    return R;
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
            try { o.info.ip = netCfg().ip || "sem rede"; } catch (e) {}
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
    if (o.kind === "video") {
        o.left--;
        if (o.left <= 0) { videoDecide(false); return ""; }
        const p = drawPanel("Saida de video", 480, 190, o.anim);
        print(p.x + 24, p.y + 56, "Esta vendo esta mensagem?", 0.62, col(255, 255, 255, 128 * p.e));
        print(p.x + 24, p.y + 88, "Modo: " + VIDEO_NAMES[o.idx], 0.52, col(225, 225, 225, 120 * p.e));
        print(p.x + 24, p.y + 118, "Voltando sozinho em " + Math.ceil(o.left / 60) + "s...", 0.52, aLight(128 * p.e));
        box(p.x + 24, p.y + 150, 432 * (o.left / 600), 6, aLight(128 * p.e));
        return "X manter este modo    O voltar agora";
    }
    if (o.kind === "cc") {
        const e = ease(o.anim);
        box(0, 0, W, H, col(0, 0, 0, 60 * e));
        const items = ccItems();
        const ph = 150, py = H - ph * e;
        box(0, py, W, ph, col(14, 16, 26, 122));
        box(0, py, W, 2, aLight(100));
        print(24, py + 12, "Central de controle", 0.55, col(230, 230, 230, 110));
        printR(W - 24, py + 12, clockText() + "   " + cut(settings.nick, 14), 0.5, col(230, 230, 230, 100));
        const cw = (W - 48 - (items.length - 1) * 8) / items.length;
        items.forEach((it, i) => {
            const x = 24 + i * (cw + 8), y = py + 42, on = i === o.sel;
            rrect(x, y - (on ? 6 : 0), cw, 84, 12, on ? col(255, 255, 255, 120) : col(255, 255, 255, 22));
            print(x + 8, y + 10 - (on ? 6 : 0), it.t, 0.5, on ? col(15, 15, 20, 128) : col(255, 255, 255, 120));
            print(x + 6, y + 46 - (on ? 6 : 0), cut(it.s, 10), 0.36, on ? col(40, 40, 50, 128) : col(210, 210, 210, 100));
        });
        return "Esq/Dir escolher   X abrir   O ou SELECT fechar";
    }
    if (o.kind === "grid") {
        const e = ease(o.anim);
        box(0, 0, W, H, col(6, 8, 16, 118 * e));
        print(30, 18, "Biblioteca", 0.8, col(255, 255, 255, 128 * e));
        printR(W - 30, 22, games.length + " jogos" + (hiddenCount ? "  (" + hiddenCount + " ocultos)" : ""), 0.48, col(210, 210, 210, 100 * e));
        const cols = settings.wide ? 7 : 5, gap = 14;
        const tw = (W - 60 - gap * (cols - 1)) / cols, th = settings.wide ? tw / 0.75 : tw;
        const rows = Math.max(1, Math.floor((H - 120) / (th + 30)));
        const row = Math.floor(o.sel / cols);
        if (row < o.top) o.top = row; if (row >= o.top + rows) o.top = row - rows + 1;
        for (let i = o.top * cols; i < Math.min(games.length, (o.top + rows) * cols); i++) {
            const c = i % cols, r = Math.floor(i / cols) - o.top;
            const x = 30 + c * (tw + gap), y = 60 + r * (th + 30) + (1 - e) * 20;
            const on = i === o.sel;
            const gm = () => col(7, 9, 17, 128);
            if (on) { rrect(x - 4, y - 4, tw + 8, th + 8, 13, col(255, 255, 255, 100 + Math.sin(t / 12) * 20)); rrect(x - 1, y - 1, tw + 2, th + 2, 10, col(7, 9, 17, 128)); }
            drawIcon(games[i], x, y, tw, th, on, gm);
            print(x, y + th + 6, cut(games[i].title, Math.floor(tw / 7)), 0.38, col(255, 255, 255, (on ? 128 : 90) * e));
        }
        return "X selecionar   Triang opcoes   O fechar";
    }
    if (o.kind === "text") {
        const p = drawPanel(cut(o.title, 34), 580, 380, o.anim);
        const vis = 12;
        o.lines.slice(o.top, o.top + vis).forEach((l, i) => print(p.x + 20, p.y + 52 + i * 25, cut(l, 62), 0.45, col(235, 235, 235, 128 * p.e)));
        printR(p.x + 560, p.y + 18, (o.top + 1) + "-" + Math.min(o.lines.length, o.top + vis) + " de " + o.lines.length, 0.42, col(200, 200, 200, 100 * p.e));
        return "Cima/Baixo rolar   L2/R2 pagina   O voltar";
    }
    if (o.kind === "hw") {
        const p = drawPanel("Teste de hardware", 580, 400, o.anim);
        const a = 128 * p.e;
        o.res.forEach((r, i) => {
            const y = p.y + 48 + i * 26;
            circle(p.x + 30, y + 10, 6, r[2] === false ? col(255, 90, 80, a) : (r[2] === true ? col(110, 230, 140, a) : col(150, 150, 160, a)));
            print(p.x + 46, y, r[0], 0.62, col(220, 220, 230, a));
            printR(p.x + 560, y, cut(r[1], 30), 0.62, col(255, 255, 255, a));
        });
        print(p.x + 24, p.y + 372, "Verde ok, vermelho atencao. Salvo em diagnostico.txt", 0.62, col(150, 160, 190, a * 0.9));
        return "O voltar   X refazer";
    }
    if (o.kind === "stretch") {
        const p = drawPanel("Esticar a tela", 420, 170, o.anim);
        printLite(p.x + 24, p.y + 60, "Largura (X): " + (settings.stretchX || 100) + "%", 0.66, col(255, 255, 255, 128));
        printLite(p.x + 24, p.y + 95, "Altura (Y): " + (settings.stretchY || 100) + "%", 0.66, col(255, 255, 255, 128));
        // cantos da tela: mostram ate onde a imagem vai
        const x0 = OFX, y0 = OFY, x1 = OFX + W * KX, y1 = OFY + H * KY, wc = col(255, 220, 80, 128);
        Draw.rect(x0, y0, 40, 4, wc); Draw.rect(x0, y0, 4, 40, wc);
        Draw.rect(x1 - 40, y0, 40, 4, wc); Draw.rect(x1 - 4, y0, 4, 40, wc);
        Draw.rect(x0, y1 - 4, 40, 4, wc); Draw.rect(x0, y1 - 40, 4, 40, wc);
        Draw.rect(x1 - 40, y1 - 4, 40, 4, wc); Draw.rect(x1 - 4, y1 - 40, 4, 40, wc);
        return "Dir/Esq largura  Cima/Baixo altura  Triang 100%  X salvar";
    }
    if (o.kind === "temp") {
        const p = drawPanel("Temperatura do PS2", 560, 330, o.anim);
        const a = 128 * p.e;
        if (!tempOk) {
            print(p.x + 24, p.y + 70, "Este PS2 nao informa a temperatura.", 0.6, col(255, 255, 255, a));
            return "O voltar";
        }
        if (tempNow === null) { sampleTemp(); print(p.x + 24, p.y + 70, "Medindo...", 0.6, col(255, 255, 255, a)); return "O voltar"; }
        const hot = tempNow >= 62, warm = tempNow >= 55;
        const c = hot ? col(128, 45, 40, a) : (warm ? col(128, 100, 40, a) : col(55, 115, 70, a));
        print(p.x + 24, p.y + 52, tempNow.toFixed(1) + " C", 1.25, c);
        print(p.x + 170, p.y + 60, hot ? "Quente: pause e deixe ventilar" : (warm ? "Morno: tudo bem, mas de olho" : "Normal"), 0.6, col(230, 230, 230, a));
        print(p.x + 170, p.y + 86, "Maxima nesta sessao: " + tempMax.toFixed(1) + " C", 0.5, col(200, 200, 200, a * 0.85));
        // grafico dos ultimos 4 minutos (uma barra a cada 2 s), escala 30-80 C
        const gx = p.x + 24, gy = p.y + 130, gw = 512, gh = 140;
        box(gx, gy, gw, gh, col(0, 0, 0, 40 * p.e));
        [40, 50, 60, 70].forEach(v => { const y = gy + gh - (v - 30) / 50 * gh; box(gx, y, gw, 1, col(255, 255, 255, 18 * p.e)); print(gx + gw - 36, y - 16, v + "", 0.5, col(180, 180, 180, 70 * p.e)); });
        const bw = gw / 120;
        temps.forEach((v, i) => {
            const h = clamp((v - 30) / 50, 0.02, 1) * gh;
            box(gx + i * bw, gy + gh - h, Math.max(1, bw - 1), h, v >= 62 ? col(255, 90, 80, a) : (v >= 55 ? col(255, 200, 80, a) : col(110, 230, 140, a * 0.8)));
        });
        print(gx, gy + gh + 8, "Ultimos 4 minutos. A ventoinha e controlada pela placa do PS2.", 0.5, col(190, 190, 190, a * 0.8));
        return "O voltar";
    }
    if (o.kind === "remote_msg") {
        o.left--;
        if (o.left <= 0) { overlay = null; return ""; }
        const p = drawPanel("Mensagem", 540, 220, o.anim);
        const lines = o.text.match(/.{1,40}(\s|$)|\S+/g) || [o.text];
        lines.slice(0, 5).forEach((l, i) => print(p.x + 24, p.y + 56 + i * 32, l.trim(), 0.7, col(255, 255, 255, 128 * p.e)));
        return "O fechar";
    }
    if (o.kind === "news") {
        const p = drawPanel("Novidades", 520, 200, o.anim);
        const txt = news || "Nenhuma novidade por enquanto.";
        const lines = txt.match(/.{1,46}(\s|$)|\S+/g) || [txt];
        lines.slice(0, 5).forEach((l, i) => print(p.x + 24, p.y + 56 + i * 26, l.trim(), 0.52, col(235, 235, 235, 128 * p.e)));
        return "O voltar";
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
    if (o.kind === "temp") { if (pad.justPressed(Pads.CIRCLE) || pad.justPressed(Pads.CROSS)) overlay = null; return; }
    if (o.kind === "stretch") {
        const L = pad.pressed(Pads.LEFT), R = pad.pressed(Pads.RIGHT), U = pad.pressed(Pads.UP), D = pad.pressed(Pads.DOWN);
        if (L || R || U || D) o.hold++; else o.hold = 0;
        const step = o.hold === 1 ? 1 : (o.hold > 20 && o.hold % 2 === 0 ? (o.hold > 90 ? 5 : 1) : 0);
        if (step) {
            let sx = settings.stretchX || 100, sy = settings.stretchY || 100;
            if (R) sx += step; if (L) sx -= step; if (U) sy += step; if (D) sy -= step;
            settings.stretchX = Math.max(1, sx); settings.stretchY = Math.max(1, sy);
            applyStretch();
        }
        if (pad.justPressed(Pads.TRIANGLE)) { settings.stretchX = 100; settings.stretchY = 100; applyStretch(); }
        if (pad.justPressed(Pads.CROSS) || pad.justPressed(Pads.CIRCLE)) { saveSettings(); overlay = null; }
        return;
    }
    if (o.kind === "hw") { if (pad.justPressed(Pads.CIRCLE)) overlay = null; else if (pad.justPressed(Pads.CROSS)) o.res = runHardwareTest(); return; }
    if (o.kind === "video") {
        if (pad.justPressed(Pads.CROSS)) videoDecide(true);
        else if (pad.justPressed(Pads.CIRCLE)) videoDecide(false);
        return;
    }
    if (o.kind === "grid") {
        const cols = settings.wide ? 7 : 5, n = games.length;
        if (pad.justPressed(Pads.RIGHT)) o.sel = Math.min(n - 1, o.sel + 1);
        if (pad.justPressed(Pads.LEFT)) o.sel = Math.max(0, o.sel - 1);
        if (pad.justPressed(Pads.DOWN)) o.sel = Math.min(n - 1, o.sel + cols);
        if (pad.justPressed(Pads.UP)) o.sel = Math.max(0, o.sel - cols);
        if (pad.justPressed(Pads.CROSS)) { sel = o.sel; overlay = null; }
        else if (pad.justPressed(Pads.TRIANGLE)) { sel = o.sel; openGameMenu(games[sel]); }
        else if (pad.justPressed(Pads.CIRCLE)) overlay = null;
        return;
    }
    if (o.kind === "text") {
        const max = Math.max(0, o.lines.length - 12);
        if (pad.justPressed(Pads.DOWN)) o.top = Math.min(max, o.top + 1);
        if (pad.justPressed(Pads.UP)) o.top = Math.max(0, o.top - 1);
        if (pad.justPressed(Pads.R2)) o.top = Math.min(max, o.top + 12);
        if (pad.justPressed(Pads.L2)) o.top = Math.max(0, o.top - 12);
        if (pad.justPressed(Pads.CIRCLE)) overlay = null;
        return;
    }
    if (o.kind === "cc") {
        const items = ccItems();
        o.sel = clamp(o.sel || 0, 0, items.length - 1);
        if (pad.justPressed(Pads.RIGHT)) o.sel = (o.sel + 1) % items.length;
        if (pad.justPressed(Pads.LEFT)) o.sel = (o.sel + items.length - 1) % items.length;
        if (pad.justPressed(Pads.CROSS)) { items[o.sel].act(); return; }
        if (pad.justPressed(Pads.CIRCLE) || pad.justPressed(Pads.SELECT)) { overlay = null; return; }
        return;
    }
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
// saida de video (HDTV): 480i padrao, 480p progressivo; volta sozinho se a TV nao mostrar
// =====================================================================
const VIDEO_NAMES = ["480i (padrao)", "480p progressivo (HDTV)", "720p HD (experimental)", "1080i antigo (listrado)", "480i tela cheia", "1080i antigo (sem imagem)", "1080i leve (como o OPL)"];
const VIDEO_CYCLE = [0, 6, 1, 2];
// trocar o modo com o app aberto trava o Athena (a fonte se perde). Entao o modo novo
// fica "pendente" e o iniciador aplica na proxima abertura, antes de criar a fonte.
function setupScale() {
    KX = 1; KY = 1;
    try {
        if ((globalThis.VIDEO_NOW | 0) >= 2) { const m = Screen.getMode(); KX = (m.width || 640) / 640; KY = (m.height || 448) / 448; }
    } catch (e) { KX = 1; KY = 1; }
    BASE_KX = KX; BASE_KY = KY;
    applyStretch();
}
// Esticar a tela: X e Y livres, de 1 em 1% (segurando acelera). Sem limite; so nunca zero.
function applyStretch() {
    const sx = 100, sy = 100;   // esticar por software desligado (nao alcanca a borda da TV)
    KX = BASE_KX * Math.max(1, sx) / 100; KY = BASE_KY * Math.max(1, sy) / 100;
    // estica a partir do centro da tela
    OFX = (W * BASE_KX - W * KX) / 2; OFY = (H * BASE_KY - H * KY) / 2;
}
function videoDecide() { overlay = null; }
function goOnline() {
    writeText(DIR + "online.txt", "1\n");   // o iniciador apaga ao ler: so vale para uma abertura
    restartApp();
}
function restartApp() {
    // escolhe o arquivo ANTES de resetar o IOP: depois do reset o pendrive e o memory card ainda
    // nao respondem, nenhum arquivo "existia" e o app seguia sem reabrir (e congelava) - 7.0
    const p = [DIR + "athena.elf", "mc0:/PS2CONSOLE/athena.elf", "mc1:/PS2CONSOLE/athena.elf"].find(x => fileSize(x) > 0) || "mc0:/PS2CONSOLE/athena.elf";
    log("info", "reabrindo pelo " + p);
    prepareIOP();
    if (p) { try { System.loadELF(p); } catch (e) {} }
    toastMsg("Feche e abra o PS2 Console para aplicar");
}
function tryVideo(idx) {
    if (idx === (settings.video || 0)) { delete settings.video_pending; saveSettings(); return; }
    settings.video_pending = idx; saveSettings();
    log("info", "video: pendente " + VIDEO_NAMES[idx]);
    overlay = { kind: "confirm", title: "Saida de video", text: "Reiniciar agora para testar " + VIDEO_NAMES[idx].split(" ")[0] + "?", yes: () => { exitRequest = { label: "Reiniciando em " + VIDEO_NAMES[idx].split(" ")[0], run: restartApp }; }, anim: 0 };
}
function videoAtBoot() {
    setupScale();
    // nao confirma o modo por conta propria: quem confirma e o X na tela do iniciador
    // (antes o app gravava o modo novo e ele nunca mais voltava sozinho para 480i)
}

// =====================================================================
// novidades (mensagens que o Claude publica no ntfy)
// =====================================================================
const NEWS_URL = "http://ntfy.sh/ps2console-news-jp-4h8w2x/raw?poll=1&since=12h";
let news = settings.lastNews || "";
function fetchNews() {
    try {
        const r = req(); r.timeout = 8000;
        const res = r.get(NEWS_URL);
        // acerta o relogio com o cabecalho "Date" da resposta
        try {
            const dm = /date:\s*([^\r\n]+)/i.exec(String(res.headers || ""));
            if (dm) { const ms = Date.parse(dm[1]); if (!isNaN(ms)) clockOffset = ms - Date.now(); }
        } catch (e) {}
        const lines = String(res.text || "").split("\n").map(x => x.trim()).filter(x => x && x !== "triggered" && x[0] !== "{");
        if (lines.length) {
            news = lines[lines.length - 1];
            if (settings.lastNews !== news) { settings.lastNews = news; saveSettings(); toastMsg("Novidade: " + cut(news, 40)); }
        }
    } catch (e) {}
}

// =====================================================================
// central de controle (SELECT), como o botao PS do PS5
// =====================================================================
// Diagnostico do congelamento nas abas: depois de cada troca, por ~10 s, deixa um "estou vivo"
// a cada 15 quadros no registro. O ultimo que aparecer diz em que quadro/etapa parou.
let hbUntil = 0, hbStage = "";
function hb(stage) {
    if (t > hbUntil || t % 15 !== 0) return;
    const avg = frameMs.length ? Math.round(frameMs.reduce((a, b) => a + b, 0) / frameMs.length) : 0;
    let v = null; try { v = Screen.getMemoryStats(Screen.VRAM_USED_TOTAL); } catch (e) {}
    log("info", "v " + TABS[tab] + " q" + t + " " + stage + " " + avg + "ms" + (overlay ? " " + overlay.kind : "") + (v ? " " + Math.round(v / 1024) + "K" : ""));
}
function tabTrail() {
    let v = null; try { v = Screen.getMemoryStats(Screen.VRAM_USED_TOTAL); } catch (e) {}
    let r = null; try { r = System.getMemoryStats().used; } catch (e) {}
    log("info", "indo para aba " + TABS[tab], { de: TABS[tabFrom], vram: v, ram: r, capas: coverCount, quadro: t });
}
function ccItems() {
    let ip = "sem rede";
    try { ip = netCfg().ip || ip; } catch (e) {}
    const temp = tempNow !== null ? tempNow + " C" : "";
    return [
        { t: "Inicio", s: "Jogos", act: () => { overlay = null; tab = 0; tabAnim = 0; } },
        { t: "Ajustes", s: "Video, tema...", act: () => { overlay = null; tab = 4; tabAnim = 0; } },
        { t: "Novidades", s: news ? cut(news, 16) : "ver", act: () => { overlay = { kind: "news", anim: 0 }; } },
        { t: "Atualizar", s: "v" + VERSION, act: () => { overlay = null; exitRequest = { label: "Procurando atualizacao", run: restartApp }; } },
        { t: "Sistema", s: ip + (temp ? "  " + temp : ""), act: () => { overlay = { kind: "about", anim: 0 }; } },
        { t: "Abrir OPL", s: "Open PS2 Loader", act: () => { overlay = null; exitRequest = { label: "Open PS2 Loader", run: () => openOPL() }; } },
        { t: "Reiniciar", s: "Reabre o PS2 Console", act: () => { overlay = null; exitRequest = { label: "Reiniciando", run: restartApp }; } },
        { t: "Sair", s: "Navegador do PS2", act: () => { overlay = null; exitRequest = { label: "Navegador", run: () => System.exitToBrowser() }; } }
    ];
}

// =====================================================================
// capas automaticas: o PS2 avisa quais faltam (ntfy), o GitHub baixa e diminui
// (workflow "Capas do PS2 Console", de hora em hora) e o PS2 baixa as prontas
// =====================================================================
function smallCover(g) { return DIR + "capas2/" + g.id + ".png"; }
function hasLocalCover(g) { return exists(g.root + ":/ART/" + g.id + "_COV.jpg") || exists(g.root + ":/ART/" + g.id + "_COV.png"); }
let coversReported = false;
function reportMissingCovers() {
    if (coversReported || games.some(g => !g.idTried)) return;
    coversReported = true;
    const ids = games.filter(g => /^[A-Z]{4}_\d{3}\.\d{2}$/.test(g.id) && !hasLocalCover(g)).map(g => g.id).sort();
    const key = ids.join(",");
    if (ids.length && settings.lastMissingSent !== key) {
        log("info", "capas faltando", { ids: ids });
        settings.lastMissingSent = key; saveSettings();
    }
}
function syncCovers(manual) {
    log("info", "capas: verificando");
    let index = [];
    try { index = JSON.parse(httpText(RAW + "console/covers/index.json")); } catch (e) { if (manual) toastMsg("Nao consegui ver as capas: " + String(e).substring(0, 30)); return; }
    try { os.mkdir(DIR + "capas2"); } catch (e) {}
    const todo = games.filter(g => g.id && index.indexOf(g.id) >= 0 && (!exists(smallCover(g)) || !hasLocalCover(g)));
    if (!todo.length) { if (manual) toastMsg("Todas as capas disponiveis ja estao no pendrive"); return; }
    startJob("Baixando capas", todo.map(g => () => {
        if (!exists(smallCover(g))) httpFile(RAW + "console/covers/" + g.id + ".png", smallCover(g));
        if (!hasLocalCover(g)) httpFile(RAW + "console/covers/" + g.id + "_COV.jpg", g.root + ":/ART/" + g.id + "_COV.jpg");
        if (coverCache[g.id] === null) delete coverCache[g.id];
        return g.title;
    }), () => { toastMsg(todo.length + " capas novas"); log("info", "capas baixadas", { qtd: todo.length }); });
}

// =====================================================================
// controle remoto: comandos chegam pelo ntfy (o Claude ou voce pelo celular)
// canal: ntfy.sh/ps2console-ctl-jp-9q4r7t   ex.: "jogar tekken", "msg oi", "status"
// =====================================================================
const CTL_URL = "http://ntfy.sh/ps2console-ctl-jp-9q4r7t/json?poll=1";
let ctlReq = null, ctlNext = 0, ctlSince = "30s", ctlSeen = {}, ctlOn = settings.remote2 === true;
(function ctlGuard() {
    // se a checagem de comandos travou o app na ultima vez, desliga sozinho
    const st = (readText(DIR + "ctl_test.txt") || "").trim();
    if (false) { ctlOn = false; settings.remote = false; saveSettings(); writeText(DIR + "ctl_test.txt", "failed\n"); log("warn", "controle remoto travou: desligado"); }
})();
function findGame(q) {
    q = q.toLowerCase().trim();
    if (!q) return null;
    return games.find(g => g.title.toLowerCase() === q) || games.find(g => g.title.toLowerCase().indexOf(q) >= 0) || games.find(g => (g.id || "").toLowerCase() === q);
}
function runCommand(raw) {
    const text = String(raw || "").trim();
    const sp = text.indexOf(" ");
    const cmd = (sp < 0 ? text : text.substring(0, sp)).toLowerCase();
    const arg = sp < 0 ? "" : text.substring(sp + 1).trim();
    let reply = "ok";
    if (cmd === "jogar" || cmd === "play") {
        const g = findGame(arg);
        if (g) { sel = games.indexOf(g); tab = 0; overlay = null; launchGame(g); reply = "abrindo " + g.title; }
        else reply = "nao achei jogo com: " + arg;
    } else if (cmd === "selecionar" || cmd === "ir") {
        const g = findGame(arg);
        if (g) { sel = games.indexOf(g); tab = 0; overlay = null; reply = "selecionado " + g.title; } else reply = "nao achei: " + arg;
    } else if (cmd === "app") {
        const q = arg.toLowerCase(), a = apps.find(x => x.title.toLowerCase().indexOf(q) >= 0);
        if (a) { launchApp(a); reply = "abrindo app " + a.title; } else reply = "nao achei app: " + arg;
    } else if (cmd === "opl") {
        exitRequest = { label: "Open PS2 Loader", run: () => openOPL() }; reply = "abrindo OPL";
    } else if (cmd === "msg" || cmd === "mensagem") {
        overlay = { kind: "remote_msg", text: arg || "(vazio)", left: 900, anim: 0 }; reply = "mensagem na tela";
    } else if (cmd === "aba") {
        const i = TABS.findIndex(n => n.toLowerCase().indexOf(arg.toLowerCase()) === 0);
        if (i >= 0) { tab = i; tabAnim = 0; overlay = null; reply = "aba " + TABS[i]; } else reply = "abas: " + TABS.join(", ");
    } else if (cmd === "proximo" || cmd === "direita") { sel = Math.min(games.length - 1, sel + 1); reply = games[sel] ? games[sel].title : "";
    } else if (cmd === "anterior" || cmd === "esquerda") { sel = Math.max(0, sel - 1); reply = games[sel] ? games[sel].title : "";
    } else if (cmd === "lista" || cmd === "jogos") { reply = games.map(g => g.title).join(" | ").substring(0, 900);
    } else if (cmd === "capas") { deferNet("covers"); reply = "capas na proxima abertura";
    } else if (cmd === "tema") { settings.theme = (settings.theme + 1) % THEMES.length; saveSettings(); reply = "tema " + THEMES[settings.theme].name;
    } else if (cmd === "atualizar" || cmd === "update") { exitRequest = { label: "Procurando atualizacao", run: restartApp }; reply = "reabrindo para atualizar";
    } else if (cmd === "sair") { exitRequest = { label: "Navegador", run: () => System.exitToBrowser() }; reply = "saindo para o navegador";
    } else if (cmd === "status" || cmd === "ping") {
        const temp = tempNow;
        log("info", "status", { versao: VERSION, aba: TABS[tab], jogo: games[sel] ? games[sel].title : null, jogos: games.length, video: VIDEO_NAMES[settings.video || 0], temp: temp, neutrino: hasNeutrino() });
        return;
    } else {
        reply = "comandos: jogar <nome>, selecionar <nome>, app <nome>, opl, msg <texto>, aba <nome>, proximo, anterior, lista, capas, tema, status, atualizar, sair";
    }
    toastMsg("Remoto: " + cut(text, 34));
    log("info", "comando: " + text, { resposta: reply });
}
// O pedido assincrono (asyncGet) nunca ficava pronto neste Athena. Agora e um pedido rapido
// normal, so quando o controle esta parado ha 3 s (para a pausinha nao atrapalhar).
function ctlTick() {
    return; // desligado no meio da tela: congelava o PS2
    if (!ctlOn || job || exitRequest || overlay && overlay.kind !== "remote_msg") return;
    if (t < ctlNext || idle < 180) return;
    ctlNext = t + 300;              // a cada ~5 segundos
    let body = "";
    try {
        const r = req(); r.timeout = 3000;
        log("info", "controle: perguntando");
        const res = r.get(CTL_URL + "&since=" + ctlSince + "&t=" + Date.now());
        log("info", "controle: resposta " + res.status_code);
        if (res.status_code !== 200) { ctlNext = t + 900; return; }
        body = String(res.text || "");
    } catch (e) { ctlNext = t + 900; return; }
    if (ctlSince === "30s") ctlSince = "2m";
    body.split("\n").forEach(line => {
        try {
            const m = JSON.parse(line);
            if (m.event !== "message" || ctlSeen[m.id]) return;
            ctlSeen[m.id] = true; ctlSince = m.id;
            runCommand(m.message);
        } catch (e) {}
    });
}

// =====================================================================
// iniciar direto: o proprio PS2 instala o lancador no memory card e ajusta o FreeMcBoot
// (copiar pelo celular deixava os arquivos com 0 bytes)
// =====================================================================
const MC_DIR = "mc0:/PS2CONSOLE/", MC_CNF = "mc0:/SYS-CONF/FREEMCB.CNF", MC_BAK = "mc0:/SYS-CONF/FREEMCB.PS2";
const MC_ELF = "mc?:/PS2CONSOLE/athena.elf";
function patchCnf(text) {
    const lines = text.replace(/\r/g, "").split("\n");
    const idx = k => lines.findIndex(l => l.split("=")[0].trim() === k);
    const set = (k, v) => {
        const i = idx(k);
        if (i >= 0) lines[i] = k + " = " + v;
        else { const j = lines.findIndex(l => l.indexOf("LK_") === 0); lines.splice(j >= 0 ? j : lines.length, 0, k + " = " + v); }
    };
    set("pad_delay", "1000");
    set("LK_Auto_E1", MC_ELF);
    if (idx("LK_Auto_E2") < 0) set("LK_Auto_E2", "mc?:/BOOT/BOOT.ELF");
    set("LK_R2_E1", MC_ELF);
    if (!lines.some(l => /^name_OSDSYS_ITEM_\d+\s*=\s*PS2 Console/.test(l))) {
        let n = 6; while (idx("name_OSDSYS_ITEM_" + n) >= 0) n++;
        const at = lines.findIndex(l => l.indexOf("name_OSDSYS_ITEM_98") === 0);
        const add = ["name_OSDSYS_ITEM_" + n + " = PS2 Console", "path1_OSDSYS_ITEM_" + n + " = " + MC_ELF];
        lines.splice(at >= 0 ? at : lines.length, 0, add[0], add[1]);
    }
    while (lines.length && lines[lines.length - 1] === "") lines.pop();
    return lines.join("\n") + "\n";
}
// Athena com tela de erro que reabre o PS2 Console sozinha (compilado pelo GitHub)
function installAutoRestart() {
    const NEW = DIR + "athena_novo.elf";
    startJob("Athena corrigido v2", [
        () => { httpFile(ATHENA_BASE + "console/athena/athena.elf", NEW); if (fileSize(NEW) !== ATHENA_INFO.size) throw new Error("download incompleto"); return "baixado"; },
        () => {
            // guarda o original SO se o atual for o oficial (1809076 bytes)
            if (!exists(DIR + "athena_orig.elf") && fileSize(DIR + "athena.elf") === 1809076) copyFile(DIR + "athena.elf", DIR + "athena_orig.elf");
            if (fileSize(DIR + "athena_orig.elf") !== 1809076) throw new Error("sem copia do Athena original: nao vou trocar");
            copyFile(NEW, DIR + "athena.elf");
            try { os.remove(NEW); } catch (e) {}
            return "pendrive ok";
        }
    ], () => { settings.athenaInstalled = ATHENA_INFO.commit; saveSettings(); log("info", "Athena v2 instalado"); });
}
// PS2 Console nativo (C, sem Athena): baixa quando sai versao nova e depois faz a faxina
// Boot direto: o FreeMcBoot abre o PS2 Console nativo do pendrive, sem passar pelo Athena.
// Sem o pendrive (ou sem o nativo) ele cai no Athena do memory card e depois no navegador.
// R1 segurado ao ligar abre o Athena (para conectar e atualizar).
const NATIVE_FMCB = "mass:/APPS/PS2Console/ps2console.elf";
function directBoot() {
    if (!(fileSize(DIR + "ps2console.elf") > 100000)) return;
    if ((readText(DIR + "native_ok.txt") || "").trim() === "") return;   // so depois que o nativo ja rodou bem
    const cur = readText(MC_CNF) || "";
    if (cur.indexOf("CNF_version") < 0) return;   // FreeMcBoot nao configurado por nos
    const lines = cur.replace(/\r/g, "").split("\n");
    const get = k => { const l = lines.find(x => x.split("=")[0].trim() === k); return l ? l.split("=").slice(1).join("=").trim() : null; };
    // 8.2: ligar sem botao caia no navegador -> o FreeMcBoot nao abriu o "mass:" (USB) na hora do boot.
    // Copia o nativo para o memory card (o FreeMcBoot sempre le o card) e, se tudo falhar, abre o
    // mesmo programa do R2 (LaunchELF) em vez do navegador.
    const MC_NAT = MC_DIR + "ps2console.elf";
    let free = -1; try { const info = System.getMCInfo(0); if (info && info.freemem !== undefined) free = info.freemem; } catch (e) {}
    const natSize = fileSize(DIR + "ps2console.elf");
    let onMc = fileSize(MC_NAT) === natSize;
    if (!onMc && free + Math.max(0, fileSize(MC_NAT)) / 1024 > natSize / 1024 + 100) {
        try { copyFile(DIR + "ps2console.elf", MC_NAT); onMc = fileSize(MC_NAT) === natSize; }
        catch (e) { log("warn", "boot direto: copia no card falhou: " + e); try { os.remove(MC_NAT); } catch (x) {} }
    }
    const r2 = get("LK_R2_E1");
    const fallback = (r2 && r2 !== "OSDSYS" && r2.indexOf("PS2CONSOLE") < 0) ? r2 : "OSDSYS";
    log("info", "boot direto: antes", { auto1: get("LK_Auto_E1"), auto2: get("LK_Auto_E2"), auto3: get("LK_Auto_E3"), r2: r2, livreKB: free, nativoNoCard: onMc, athenaNoCard: fileSize(MC_DIR + "athena.elf"), cnfNoCard2: fileSize("mc1:/SYS-CONF/FREEMCB.CNF"), cnfExtra: lines.filter(x => /^(pad_delay|hacked_OSDSYS|Debug_|LK_Auto|CNF_version|Skip)/i.test(x)).join(" | ") });
    // o pendrive em 1o falhava no boot (caia no navegador): o Athena do card vai na frente
    const want = [["LK_Auto_E1", onMc ? "mc?:/PS2CONSOLE/ps2console.elf" : MC_ELF],
                  ["LK_Auto_E2", NATIVE_FMCB],
                  ["LK_Auto_E3", fallback],
                  ["LK_R1_E1", MC_ELF]];
    if (want.every(([k, v]) => get(k) === v)) return;   // ja esta
    if (!exists(MC_BAK)) writeText(MC_BAK, cur);
    const set = (k, v) => {
        const i = lines.findIndex(x => x.split("=")[0].trim() === k);
        if (i >= 0) lines[i] = k + " = " + v;
        else { const j = lines.findIndex(x => x.indexOf("LK_") === 0); lines.splice(j >= 0 ? j : lines.length, 0, k + " = " + v); }
    };
    want.forEach(([k, v]) => set(k, v));
    while (lines.length && lines[lines.length - 1] === "") lines.pop();
    const out = lines.join("\n") + "\n";
    writeText(MC_CNF, out);
    const back = readText(MC_CNF) || "";
    if (back.length !== out.length) { writeText(MC_CNF, cur); throw new Error("FREEMCB.CNF nao gravou; voltei o anterior"); }
    log("info", "boot direto configurado", { auto: want.map(x => x[1]).join(" > ") });
}
// commit do ultimo comando publicado (o githack guarda copia velha dos arquivos da branch por minutos)
function cmdCommit() {
    try {
        const txt = String(req().get("http://ntfy.sh/ps2console-cmd-jp-4h8w2x/raw?poll=1&since=12h").text || "");
        let m, last = null; const re = /v[\d.]+-([0-9a-f]{40})/g;
        while ((m = re.exec(txt)) !== null) last = m[1];
        return last;
    } catch (e) { return null; }
}
function installNative() {
    const c = cmdCommit();
    const BASE = c ? "http://raw.githack.com/" + REPO + "/" + c + "/" : RAW;
    let info = null;
    try { info = JSON.parse(httpText(BASE + "native/out/info.json")); } catch (e) { return; }
    if (!info || !info.version || !info.size) return;
    const have = (readText(DIR + "native_version.txt") || "").trim();
    if (have === info.version && fileSize(DIR + "ps2console.elf") === info.size) return;
    const tmp = DIR + "ps2console_novo.elf";
    bootScreen("PS2 Console nativo " + info.version, "Baixando o programa novo...");
    globalThis.onPart = (k, n) => bootScreen("PS2 Console nativo " + info.version, "Baixando parte " + k + " de " + n);
    try { httpFile(BASE + "native/out/ps2console.elf", tmp); } finally { globalThis.onPart = null; }
    if (fileSize(tmp) !== info.size) throw new Error("tamanho errado: " + fileSize(tmp) + " de " + info.size);
    bootScreen("PS2 Console nativo " + info.version, "Instalando...");
    copyFile(tmp, DIR + "ps2console.elf");
    if (fileSize(DIR + "ps2console.elf") !== info.size) throw new Error("copia incompleta");
    writeText(DIR + "native_version.txt", info.version + "\n");
    writeText(DIR + "native_bad.txt", "");
    writeText(DIR + "native_try.txt", "");
    log("info", "nativo instalado", { versao: info.version, bytes: info.size });
    // faxina: o que sobrou de download e de testes antigos
    const gone = [];
    const rm = p => { try { const n = fileSize(p); if (n >= 0 && os.remove(p) === 0) gone.push(p.split("/").pop()); } catch (e) {} };
    rm(tmp);
    ["athena_teste.elf", "athena_novo.elf", "zeros.tmp", "slot_test.txt", "hb.txt", "video_try.txt"].forEach(n => rm(DIR + n));
    // a pasta PS2CONSOLE da raiz do pendrive tinha so arquivos vazios (0 B) de uma gravacao que falhou
    try { const [l] = os.readdir("mass0:/PS2CONSOLE/"); (l || []).forEach(n => { if (n !== "." && n !== ".." && fileSize("mass0:/PS2CONSOLE/" + n) === 0) rm("mass0:/PS2CONSOLE/" + n); }); } catch (e) {}
    if (gone.length) log("info", "faxina depois do download", { itens: gone });
}
function copyFile(a, b) {
    // copia em blocos de 256 KB (arquivos de 5 MB nao cabem inteiros na memoria do PS2)
    const fi = std.open(a, "rb"); if (!fi) throw new Error("nao abri " + a);
    const fo = std.open(b, "wb"); if (!fo) { fi.close(); throw new Error("nao gravei " + b); }
    const buf = new ArrayBuffer(256 * 1024);
    let n = 0;
    try {
        for (;;) { const r = fi.read(buf, 0, buf.byteLength); if (!r || r <= 0) break; fo.write(buf, 0, r); n += r; }
    } finally { fi.close(); fo.close(); }
    if (fileSize(b) !== n) throw new Error(b + " ficou incompleto");
}
function installMcBoot() {
    let free = -1;
    try { const info = System.getMCInfo(0); if (info && info.freemem !== undefined) free = info.freemem; } catch (e) {}
    if (free >= 0 && free < 1850 && fileSize(MC_DIR + "athena.elf") !== 1809076) { toastMsg("Memory card cheio: precisa de 1,8 MB livres (tem " + free + " KB)"); return; }
    log("info", "mcboot: instalacao comecou", { livreKB: free });
    const steps = [];
    let manifest = null;
    steps.push(() => {
        manifest = JSON.parse(httpText(RAW + "console/mc/manifest.json"));
        mkdirs(MC_DIR);
        manifest.files.forEach(f => job.steps.splice(job.steps.length - 1, 0, () => {
            const dest = MC_DIR + f.path;
            if (fileSize(dest) === f.size) return "ja tinha: " + f.path;
            httpFile(RAW + "console/mc/" + f.path, dest);
            const got = fileSize(dest);
            if (got !== f.size) throw new Error(f.path + " ficou com " + got + " de " + f.size + " bytes");
            return f.path + " ok";
        }));
        return "Lista: " + manifest.files.length + " arquivos";
    });
    steps.push(() => {
        // configuracao: parte da atual; se estiver vazia, usa o backup FREEMCB.OLD ou o modelo do GitHub
        let cur = readText(MC_CNF) || "";
        if (cur.length < 200) cur = readText("mc0:/SYS-CONF/FREEMCB.OLD") || "";
        if (cur.length < 200) cur = httpText(RAW + "console/mc/FREEMCB.CNF");
        if (cur.indexOf("CNF_version") < 0) throw new Error("configuracao do FreeMcBoot invalida");
        if (!exists(MC_BAK)) writeText(MC_BAK, cur);
        const out = patchCnf(cur);
        writeText(MC_CNF, out);
        const back = readText(MC_CNF) || "";
        if (back.length !== out.length) throw new Error("FREEMCB.CNF nao gravou (" + back.length + " de " + out.length + ")");
        log("info", "mcboot: FREEMCB.CNF gravado", { bytes: out.length });
        return "FREEMCB.CNF ajustado";
    });
    startJob("Iniciar direto no PS2 Console", steps, () => {
        toastMsg("Pronto! Desligue e ligue o PS2 sem apertar nada");
        log("info", "mcboot: instalado");
    });
}
function undoMcBoot() {
    const bak = readText(MC_BAK);
    if (!bak || bak.length < 200) { toastMsg("Nao achei o backup FREEMCB.PS2"); return; }
    writeText(MC_CNF, bak);
    toastMsg("Configuracao do FreeMcBoot restaurada");
    log("info", "mcboot: desfeito");
}

// =====================================================================
// inicio
// =====================================================================
videoAtBoot();
checkInstall();
scanGames();
scanApps();
if (settings.lastGame) { const i = games.findIndex(g => g.key === settings.lastGame); if (i >= 0) { sel = i; pos = i; } }
if (coverBroken) toastMsg("Capas travaram: desliguei pra voce");
else if (!hasNeutrino()) toastMsg("Dica: Ajustes > Instalar Neutrino abre jogos direto");

// =====================================================================
// laco principal
// =====================================================================
// Athena corrigido (fila de texturas + memoria de video + reabre sozinho apos erro).
// Instala sozinho ANTES da tela, quando a internet ja esta ligada e nada esta sendo desenhado.
function barText(k, n) { const w = 12, f = Math.round(w * k / Math.max(1, n)); return "  [" + "#".repeat(f) + "-".repeat(w - f) + "]"; }
let bootTick = 0;
function bootScreen(msg, sub) {
    bootTick++;
    try {
        Screen.clear(col(8, 12, 28));
        print(60, 170, msg, 0.85, col(255, 255, 255));
        if (sub) print(60, 210, sub, 0.62, col(170, 190, 230));
        // anel estilo PS5: 32 tracinhos em circulo, um arco claro com rastro que gira a cada parte
        // (so retangulos pequenos: o Draw.circle travava este Athena). Se parar de girar por minutos, travou.
        const N = 32, cx = 90, cy = 262, R = 24, head = (bootTick * 3) % N;
        for (let d = 0; d < N; d++) {
            const a = d / N * 6.2832, back = (head - d + N) % N;
            const alpha = back < 10 ? Math.round(128 - back * 11) : 18;
            boxRaw(cx + Math.cos(a) * R - 2, cy + Math.sin(a) * R - 2, 4, 4, col(255, 255, 255, alpha));
        }
        print(130, 256, "O circulo gira a cada parte baixada", 0.62, col(150, 160, 190, 100));
        Screen.flip();
    } catch (e) {}
}
// endereco preso a um commit: o githack guardava uma copia velha do info.json da branch
const ATHENA_BASE = "http://raw.githack.com/" + REPO + "/1e2339a4ece2d3a94fdbe270827ad386d778f78b/";
const ATHENA_INFO = { size: 5464308, commit: "oficial-0801+pula-v2" };
(function autoInstallAthena() {
    return; // desligado: o Athena com a trava parece congelar logo ao abrir
    const info = ATHENA_INFO;
    if (!info || !info.size || settings.athenaInstalled === info.commit) return;
    if (settings.athenaFailFor !== info.commit) { settings.athenaFailFor = info.commit; settings.athenaFail = 0; }
    if ((settings.athenaFail | 0) >= 2) return;
    const NEW = DIR + "athena_novo.elf";
    try {
        bootScreen("Instalando Athena corrigido (1/2)", "Baixando... pode levar 2 minutos. Nao desligue.");
        globalThis.onPart = (k, n) => bootScreen("Instalando Athena corrigido (1/2)", "Baixando parte " + k + " de " + n + ". Nao desligue.");
        httpFile(ATHENA_BASE + "console/athena/athena.elf", NEW);
        globalThis.onPart = null;
        if (fileSize(NEW) !== info.size) throw new Error("download incompleto: " + fileSize(NEW));
        bootScreen("Instalando Athena corrigido (2/2)", "Gravando no pendrive...");
        if (!exists(DIR + "athena_orig.elf") && exists(DIR + "athena.elf")) copyFile(DIR + "athena.elf", DIR + "athena_orig.elf");
        copyFile(NEW, DIR + "athena.elf");
        const mc = "nao precisa";
        settings.athenaInstalled = info.commit; settings.autoRestart = true; delete settings.athenaFail; saveSettings();
        log("info", "Athena corrigido instalado", { bytes: info.size, memoryCard: mc });
        // reabrir sozinho travava neste PS2: o Athena novo vale na proxima abertura
        bootScreen("Athena corrigido instalado!", "Vale na proxima vez que abrir o PS2 Console");
        try { os.sleep(2500); } catch (x) {}
    } catch (e) {
        settings.athenaFail = (settings.athenaFail | 0) + 1; saveSettings();
        log("warn", "Athena corrigido falhou", { erro: String(e), tentativa: settings.athenaFail });
        bootScreen("Nao deu para instalar agora", "Tento de novo na proxima abertura");
        try { os.sleep(1500); } catch (x) {}
    }
})();

// fila de internet: roda aqui, antes da tela
(function runNetQueue() {
    try { loadStore(); refreshInstalled(); } catch (e) {}
    if (!ONLINE) return;   // a fila fica guardada para quando conectar
    // hora certa da internet para o nativo (o relogio do PS2 esta atrasado): diferenca em minutos
    try { if (globalThis.CLOCK_OFFSET !== undefined) { writeText(DIR + "clock_offset.txt", Math.round(globalThis.CLOCK_OFFSET / 60000) + "\n"); log("info", "hora", { offsetMin: Math.round(globalThis.CLOCK_OFFSET / 60000), agoraPS2: new Date().toISOString(), agoraNet: new Date(Date.now() + globalThis.CLOCK_OFFSET).toISOString() }); } } catch (e) {}
    try { installNative(); } catch (e) { log("warn", "nativo: " + e); }
    try { directBoot(); } catch (e) { log("warn", "boot direto: " + e); }
    const q = settings.netQueue || [];
    if (!q.length) return;
    settings.netQueue = []; saveSettings();   // tira da fila antes: se travar, nao repete para sempre
    q.forEach((it, n) => {
        const fn = NET_TASKS[it.k]; if (!fn) return;
        job = null;
        try { fn(it.a); } catch (e) { log("warn", "fila " + it.k + ": " + e); }
        let guard = 0;
        globalThis.onPart = (k, m) => bootScreen((n + 1) + "/" + q.length + "  " + job.title, "Parte " + k + " de " + m + barText(k, m) + "   (nao desligue)");
        while (job && !job.done && guard++ < 400) {
            bootScreen((n + 1) + "/" + q.length + "  " + job.title, "Passo " + (job.i + 1) + " de " + job.steps.length + barText(job.i, job.steps.length) + "  " + cut(job.msg || "", 30));
            jobTick();
        }
        globalThis.onPart = null;
        if (job && job.done) {
            bootScreen(job.title + (job.error ? ": erro" : ": pronto"), job.error ? cut(job.error, 50) : "");
            try { os.sleep(job.error ? 2500 : 1200); } catch (e) {}
            if (!job.error && job.onDone) { /* onDone ja chamado pelo jobTick */ }
        }
        job = null;
    });
    try { refreshInstalled(); } catch (e) {}
})();

// faxina: apaga sobras de atualizacoes passadas (pendrive e memory card)
(function cleanup() {
    const freed = [];
    const rm = p => { try { const n = fileSize(p); if (n >= 0 && os.remove(p) === 0) freed.push(p.split("/").pop() + " " + Math.round(n / 1024) + "KB"); } catch (e) {} };
    // download temporario do Athena (5 MB) depois de instalado
    if (settings.athenaInstalled === ATHENA_INFO.commit) rm(DIR + "athena_novo.elf");
    // capas de 256 cores antigas (a pasta nova e capas2)
    try { const [list] = os.readdir(DIR + "capas"); (list || []).forEach(n => { if (n !== "." && n !== "..") rm(DIR + "capas/" + n); }); try { os.remove(DIR + "capas"); } catch (e) {} } catch (e) {}
    ["cover_test.txt", "ctl_test.txt", "fresh.txt", "install.txt"].forEach(n => rm(DIR + n));
    // memory card: o Athena compilado hoje travava em "Pasta"; troca pelo oficial (mesmo tamanho, nao ocupa mais espaco)
    try {
        const mcSize = fileSize(MC_DIR + "athena.elf");
        if (mcSize > 0 && mcSize !== 1809076 && fileSize(DIR + "athena_orig.elf") === 1809076) {
            copyFile(DIR + "athena_orig.elf", MC_DIR + "athena.elf");
            freed.push("memory card: Athena oficial de volta");
        }
    } catch (e) {}
    if (freed.length) log("info", "faxina", { itens: freed });
})();

// carrega todas as letras na fonte de uma vez, antes da tela: letra nova no meio da navegacao
// obriga o PS2 a reenviar a fonte para a placa de video
try {
    ui.color = col(0, 0, 0, 0);
    const ALL = " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~";
    for (const z of SIZES) { ui.scale = z; ui.print(0, -200, ALL); }
    Screen.clear(col(0, 0, 0)); Screen.flip();
} catch (e) {}
// 480p forcado no jogo deixa a TV sem imagem neste adaptador (DBZ ficou preto): volta para 480i uma vez
if (!settings.mig480p) {
    let n = 0;
    if ((settings.gsm | 0) > 0) { settings.gsm = 0; n++; }
    Object.keys(gameData).forEach(k => { if (gameData[k] && (gameData[k].gsm | 0) > 0) { gameData[k].gsm = 0; n++; } });
    settings.mig480p = true; saveSettings(); saveGames();
    if (n) log("info", "480p forcado desligado nos jogos", { qtd: n });
}
log("info", VERSION + ": entrando no laco");
logOffline = true;
// Tela azul "upload_texture_handler": o Athena oficial, numa interrupcao falsa da placa de video,
// le a posicao 65535 da fila de texturas. Essa posicao cai DENTRO dos buffers de rede (lwIP,
// PBUF_POOL, conferido no mapa de memoria do Athena). Depois de um download grande eles ficam
// cheios de bytes do download e o Athena usa esses bytes como endereco: tela azul. Se ali tiver
// zero, ele so ignora. Entao a ULTIMA coisa de rede antes da tela e baixar 256 KB de zeros
// (gravando no pendrive, que e lento: a rede enche os buffers como num download de verdade).
// Depois disso nada mais usa a rede ate fechar o app.
// Correcao direta (so no Athena oficial, conferido byte a byte antes): escreve zero na posicao
// 65535 da fila. memcpy/memset sao chamados pelos enderecos do Athena oficial (achados pela
// assinatura no binario da release), e o memcpy so e usado depois de conferir os tamanhos.
const ATH_OFI = { memcpy: 0x4924d8, memset: 0x492818, slot: 0x6D0594, handler: 0x112150 };
let slotFix = false, slotFirst = null, slotZeroed = 0, slotStatus = "nao testado";
function athRead(addr, n) {
    const b = new ArrayBuffer(n);
    System.nativeCall(ATH_OFI.memcpy, [{ type: System.JS_BUFFER, value: b }, { type: System.T_PTR, value: addr }, { type: System.T_UINT, value: n }]);
    return new Uint8Array(b);
}
function slotZero() {
    if (!slotFix) return;
    try {
        const v = athRead(ATH_OFI.slot, 4);
        const x = (v[0] | (v[1] << 8) | (v[2] << 16) | (v[3] << 24)) >>> 0;
        if (x !== 0) {
            if (slotFirst === null) slotFirst = x;
            System.nativeCall(ATH_OFI.memset, [{ type: System.T_PTR, value: ATH_OFI.slot }, { type: System.T_INT, value: 0 }, { type: System.T_UINT, value: 4 }]);
            slotZeroed++;
        }
    } catch (e) { slotFix = false; slotStatus = "erro: " + e; }
}
(function slotSetup() {
    if (settings.slotFix !== true) { slotStatus = "desligada (6.4 travou com ela)"; return; }
    const st = (readText(DIR + "slot_test.txt") || "").trim();
    if (st === "testing") { settings.slotFix = false; saveSettings(); writeText(DIR + "slot_test.txt", "failed\n"); slotStatus = "travou antes: desligada"; log("warn", "correcao da fila travou: desligada"); return; }
    // so se todos os Athenas conhecidos forem o oficial (1809076 bytes)
    const sizes = [MC_DIR + "athena.elf", "mc1:/PS2CONSOLE/athena.elf", DIR + "athena.elf"].map(fileSize).filter(n => n > 0);
    if (!sizes.length || sizes.some(n => n !== 1809076)) { slotStatus = "Athena diferente do oficial"; return; }
    writeText(DIR + "slot_test.txt", "testing\n");
    try {
        const h = athRead(ATH_OFI.handler, 8), m = athRead(ATH_OFI.memset, 8);
        const hex = a => Array.from(a).map(b => ("0" + b.toString(16)).slice(-2)).join("");
        if (hex(h) === "0000828cffff0534" && hex(m) === "0300833025108000") { slotFix = true; slotStatus = "ativa"; }
        else slotStatus = "bytes diferentes (" + hex(h) + ")";
    } catch (e) { slotStatus = "erro: " + e; }
    writeText(DIR + "slot_test.txt", "ok\n");
    log("info", "correcao da fila: " + slotStatus);
})();
(function zeroNetBuffers() {
    if (settings.zeroNet === false) return;
    if (!ONLINE) return;   // sem internet a memoria de rede continua zerada
    // Conectado so para baixar: termina reabrindo o Athena do zero, o que limpa toda a memoria
    // (inclusive a de rede). A proxima abertura ja e isolada. Se nao reabrir, segue com os zeros.
    if (globalThis.BOOT_ONLINE === true) {
        try { fetchNews(); } catch (e) {}
        log("info", "sessao conectada terminou: pedindo reset");
        try { if (globalThis.markHealthy) markHealthy(); } catch (e) {}
        // 8.2: reinicio automatico - abre o PS2 Console nativo, que reseta o IOP inteiro sozinho
        // (descarrega a rede). Reabrir o Athena e que congelava; se o nativo nao abrir, fica a tela do RESET.
        const NAT = DIR + "ps2console.elf";
        if (fileSize(NAT) > 0 && fileSize(DIR + "stay_athena.txt") <= 0) {
            for (let k = 0; k < 90; k++) {
                try {
                    Screen.clear(col(8, 12, 28));
                    printLite(60, 160, "Pronto! Tudo atualizado.", 0.85, col(255, 255, 255));
                    printLite(60, 210, "Reiniciando sozinho...", 0.72, col(170, 190, 230));
                    Screen.flip();
                } catch (e) {}
            }
            log("info", "reinicio automatico: abrindo o nativo");
            try { System.loadELF(NAT); } catch (e) { log("warn", "reinicio automatico falhou: " + e); }
        }
        while (true) {
            try {
                Screen.clear(col(8, 12, 28));
                printLite(60, 160, "Pronto! Tudo atualizado.", 0.85, col(255, 255, 255));
                printLite(60, 210, "Aperte RESET no PS2", 0.72, col(170, 190, 230));
                printLite(60, 240, "(ou desligue e ligue)", 0.72, col(170, 190, 230));
                printLite(60, 270, "para abrir sem internet.", 0.72, col(170, 190, 230));
                Screen.flip();
            } catch (e) {}
        }
    }
    if (slotFix) { try { fetchNews(); } catch (e) {} return; }   // a correcao direta ja resolve
    let ip = ""; try { ip = netCfg().ip || ""; } catch (e) {}
    if (!ip || ip === "0.0.0.0") return;   // sem rede: os buffers nunca foram usados
    try { fetchNews(); } catch (e) {}
    const tmp = DIR + "zeros.tmp";
    for (let k = 0; k < 2; k++) {
        bootScreen("Preparando", "Limpando a memoria de rede" + (k ? " (2)" : "") + "...");
        try { const r = req(); r.timeout = 20000; r.download(RAW + "console/zeros.txt", tmp); } catch (e) {}
    }
    try { os.remove(tmp); } catch (e) {}
})();
slotZero();
let idle = 0, saver = false, tabLogPending = 0;
const temps = []; let tempOk = true, tempMax = 0, tempNow = null;
function sampleTemp() {
    if (!tempOk) return;
    let v; try { v = System.getTemperature(); } catch (e) { tempOk = false; return; }
    if (typeof v !== "number" || isNaN(v) || v <= 0) { tempOk = false; log("warn", "temperatura indisponivel", { valor: String(v) }); return; }
    v = Math.round(v * 10) / 10;
    tempNow = v; tempMax = Math.max(tempMax, v);
    temps.push(v); if (temps.length > 120) temps.shift();
}
function drawSaver() {
    Screen.clear(col(0, 0, 0));
    const k = (t / 600) % 1, x = 120 + Math.sin(t / 400) * 160, y = 170 + Math.cos(t / 530) * 110;
    printC(x + 80, y, clockText(), 1.6, col(255, 255, 255, 70));
    printC(x + 80, y + 52, "Aperte qualquer botao", 0.45, col(200, 200, 200, 40 + 20 * Math.sin(k * 6.28)));
}
let panicT = 0, lastFrameMs = Date.now(), frameMs = [];
while (true) {
    pad.update();
    t++;
    if (t % 120 === 0) slotZero();
    { const now = Date.now(); frameMs.push(now - lastFrameMs); lastFrameMs = now; if (frameMs.length > 60) frameMs.shift(); }
    // emergencia: segurar SELECT + START por 2 s volta para 480i e reabre (para imagem quebrada)
    try {
        if (pad.pressed(Pads.SELECT) && pad.pressed(Pads.START)) panicT++; else panicT = 0;
        if (panicT === 120) {
            settings.video = 0; delete settings.video_pending; saveSettings();
            try { writeText(DIR + "video_boot.txt", "ok\n"); } catch (e) {}
            log("warn", "SELECT+START: voltando para 480i");
            restartApp();
        }
    } catch (e) {}
    let hints = "";
    // protetor de tela depois de 5 minutos parado (protege a TV)
    let anyBtn = false;
    try { anyBtn = pad.btns !== 0; } catch (e) {}
    if (anyBtn || job) idle = 0; else idle++;
    if (saver) {
        if (anyBtn) { saver = false; idle = 0; }
        drawSaver(); Screen.flip(); continue;
    }
    if (idle > 18000 && !exitRequest) { saver = true; log("info", "protetor de tela"); }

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
        if (pad.justPressed(Pads.R1)) { tabFrom = tab; tab = (tab + 1) % TABS.length; tabAnim = 0; tabLogPending = 2; tabTrail(); }
        if (pad.justPressed(Pads.L1)) { tabFrom = tab; tab = (tab + TABS.length - 1) % TABS.length; tabAnim = 0; tabLogPending = 2; tabTrail(); }
        if (pad.justPressed(Pads.SELECT)) overlay = { kind: "cc", sel: 0, anim: 0 };
        else if (tab === 0) inputGames();
        else if (tab === 1) { const it = inputList(lists.apps, appItems()); if (it) launchApp(it.a); }
        else if (tab === 2) {
            if (!store.loaded) { if (pad.justPressed(Pads.CROSS)) toastMsg("A loja carrega na abertura (SELECT > Reiniciar)"); }
            else { const it = inputList(lists.store, storeItems()); if (it) deferNet("store", it.a); }
        }
        else if (tab === 3) {
            let it = null;
            if (!mediaItems) { if (pad.justPressed(Pads.CROSS)) { log("info", "midia: listando " + mediaPath); loadMedia(); log("info", "midia: " + mediaItems.length + " itens"); } }
            else it = inputList(lists.media, mediaItems);
            if (it && it.up) { mediaPath = mediaPath.replace(/[^/]+\/$/, ""); loadMedia(); }
            else if (it && it.e && it.e.dir) { mediaPath += it.e.name + "/"; loadMedia(); }
            else if (it && it.e && /\.(txt|cfg|ini|json|toml|md|log|conf|cnf)$/i.test(it.e.name) && it.e.size < 65536) {
                const txt = readText(mediaPath + it.e.name) || "";
                overlay = { kind: "text", title: it.e.name, lines: txt.split("\n").map(l => l.replace(/\t/g, "  ")), top: 0, anim: 0 };
            }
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
    if (t === 2 && globalThis.CLOCK_OFFSET !== undefined) clockOffset = globalThis.CLOCK_OFFSET;
    if (t > 240) ctlTick();
    if (t > 300 && t % 120 === 0 && !coversReported) reportMissingCovers();
    // (sem downloads automaticos: pedidos de rede no meio da tela congelavam o PS2; capas so em Ajustes)
    // a temperatura e lida pelo controlador do drive de disco (fazia barulho de leitura sem parar):
    // so mede com o painel de Temperatura aberto
    if (overlay && overlay.kind === "temp" && t % 120 === 0) {
        sampleTemp();
        if (t % 1800 === 0 && tempNow !== null) log("info", "temperatura", { agora: tempNow, max: tempMax });
        if (tempNow !== null && tempNow >= 62 && t % 3600 === 0) { toastMsg("PS2 quente: " + tempNow + " C. Deixe ventilar"); log("warn", "temperatura alta", { temp: tempNow }); }
    }

    // desenho
    if (t === 1) log("info", "q1: desenhando fundo");
    drawBackground();
    drawTopBar();
    if (t === 1) log("info", "q1: fundo ok");
    hb("d");
    const slide = (1 - ease(tabAnim)) * 30;
    if (tab === 0) { drawGames(); hints = "X Jogar   Triang Opcoes   Cima Biblioteca   SELECT Central"; }
    else if (tab === 1) { drawList(lists.apps, appItems(), { title: "Apps", empty: "Nenhum app em APPS/" }); hints = "X Abrir  L1/R1 Abas  SELECT Central"; }
    else if (tab === 2) {
        if (store.loaded) drawList(lists.store, storeItems(), { title: "Loja PS2Stix", footer: "Catalogo PS2Stix do seu GitHub" });
        else {
            print(54 + slide, 130, "Loja PS2Stix", 0.95, col(255, 255, 255, 128));
            print(54 + slide, 170, store.error ? "Sem internet na abertura: " + store.error : "O catalogo carrega quando o PS2 Console abre", 0.6, col(225, 225, 225, 110));
        }
        hints = "X Instalar (na proxima abertura)  L1/R1 Abas";
    }
    else if (tab === 3) {
        if (!mediaItems) { printLite(54, 130, "Midia", 0.82, col(255, 255, 255, 128)); printLite(54, 175, "Aperte X para abrir o pendrive", 0.66, col(225, 225, 225, 115)); hints = "X Abrir  L1/R1 Abas"; }
        else { drawList(lists.media, mediaItems, { title: "Midia", footer: cut(mediaPath, 60), empty: "Pasta vazia" }); hints = "X Entrar  O Voltar  L1/R1 Abas"; }
    }
    else if (tab === 4) { drawList(lists.settings, settingsItems(), { title: "Ajustes" }); hints = "X Mudar  L1/R1 Abas  SELECT Central"; }
    if (overlay) hints = drawOverlay() || hints;
    // abertura: logo aparece e some
    if (t < 75 && settings.anim !== 2) {
        const k = t < 45 ? 1 : 1 - (t - 45) / 30;
        box(0, 0, W, H, col(4, 6, 14, 128 * k));
        printC(W / 2, 190 + (1 - ease(t / 40)) * 12, "PS2 Console", 1.25, col(255, 255, 255, 128 * k * ease(t / 25)));
        printC(W / 2, 238, "v" + VERSION, 0.5, col(200, 200, 200, 100 * k * ease(t / 35)));
    }
    if (job) hints = drawJob();
    drawHints(hints);
    if (t === 1) log("info", "q1: indo para a tela");
    Screen.flip();
    if (fps30()) { try { Screen.waitVblankStart(); } catch (e) {} }
    if (tabLogPending === 2) { tabLogPending = 1; let vram = null; try { vram = Screen.getMemoryStats(Screen.VRAM_USED_TOTAL); } catch (e) {}
        log("info", "aba " + TABS[tab] + ": 1o quadro ok", { vram: vram, capas: coverCount, temp: tempNow }); }
    if (t === 1 || t === 30) log("info", VERSION + ": quadro " + t + " ok");
    hb("f");

    if (!healthy && t === 180) {
        healthy = true;
        try { if (globalThis.markHealthy) markHealthy(); } catch (e) {}
        log("info", VERSION + ": rodando bem (3s)", { jogos: games.length, apps: apps.length, neutrino: hasNeutrino() });
    }
}
