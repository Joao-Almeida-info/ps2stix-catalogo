// PS2 Console - bootstrap (fase 1)
// Liga a rede, baixa a versao mais nova do GitHub, manda logs pro Supabase e roda o app.
// Este arquivo quase nunca muda: o resto se atualiza sozinho.

const BOOT_VERSION = "4.2";

// A versao nova do Athena nao tem mais System.boot_path: usamos a pasta atual
function findAppDir() {
    try { if (System.boot_path) return System.boot_path.replace(/\/?$/, "/"); } catch (e) {}
    try {
        const r = os.getcwd();
        const p = Array.isArray(r) ? r[0] : r;
        if (p) return p.replace(/\/?$/, "/");
    } catch (e) {}
    return "mass:/APPS/PS2Console/";
}
const APP_DIR = findAppDir();
// O Athena nao faz HTTPS: usamos espelhos do GitHub que respondem em HTTP puro
const REPO = "Joao-Almeida-info/ps2stix-catalogo";
// Canal de comando do Claude (sem cache): diz qual versao/commit baixar.
// So aponta para commits deste repositorio, entao nao da para injetar codigo de fora.
const CMD_URLS = [
    "http://ntfy.sh/ps2console-cmd-jp-4h8w2x/raw?poll=1&since=12h",
    "http://ntfy.sh/ps2console-cmd-jp-4h8w2x/json?poll=1&since=12h"
];
const MIRRORS = [
    { name: "githack", branch: "http://raw.githack.com/" + REPO + "/main/console/", commit: c => "http://raw.githack.com/" + REPO + "/" + c + "/console/" },
    { name: "gitcdn",  branch: "http://gitcdn.link/cdn/" + REPO + "/main/console/", commit: c => "http://gitcdn.link/cdn/" + REPO + "/" + c + "/console/" }
];
const LOG_URL = "http://ntfy.sh/ps2console-jp-7f3k9q2m"; // HTTP puro: o Athena nao faz HTTPS

// ---- modo de video: precisa ser trocado ANTES de criar a fonte (trocar depois trava o Athena) ----
function bootReadJSON(path) {
    try { const f = std.open(path, "r"); if (!f) return null; let t = "", l; while ((l = f.getline()) !== null) t += l + "\n"; f.close(); return JSON.parse(t); } catch (e) { return null; }
}
function bootWriteJSON(path, obj) { try { const f = std.open(path, "w"); if (f) { f.puts(JSON.stringify(obj)); f.close(); } } catch (e) {} }
const BOOT_SETTINGS = bootReadJSON(APP_DIR + "settings.json") || {};
let VIDEO_PENDING = BOOT_SETTINGS.video_pending ? BOOT_SETTINGS.video_pending | 0 : 0;
let VIDEO_NOW = VIDEO_PENDING || (BOOT_SETTINGS.video | 0);
// modos que nao funcionam neste PS2 (tela cheia, 1080i antigos): volta para 480i sozinho
if ([3, 4, 5].indexOf(VIDEO_NOW) >= 0 || [3, 4, 5].indexOf(VIDEO_PENDING) >= 0) { VIDEO_NOW = 0; VIDEO_PENDING = 0; BOOT_SETTINGS.video = 0; delete BOOT_SETTINGS.video_pending; bootWriteJSON(APP_DIR + "settings.json", BOOT_SETTINGS); }
try {
    // segurar SELECT ao abrir volta para 480i
    const p0 = Pads.get(); let sel = false;
    for (let k = 0; k < 20 && !sel; k++) { p0.update(); sel = p0.pressed(Pads.SELECT); os.sleep(25); }
    if (sel) { VIDEO_NOW = 0; VIDEO_PENDING = 0; BOOT_SETTINGS.video = 0; delete BOOT_SETTINGS.video_pending; bootWriteJSON(APP_DIR + "settings.json", BOOT_SETTINGS); }
} catch (e) {}
function setVideo(idx) {
    if (!idx) return;
    const c = Screen.getMode();
    if (idx === 1) { c.mode = Screen.DTV_480p; c.interlace = Screen.PROGRESSIVE; c.field = Screen.FRAME; }
    // HD: o chip de video amplia a imagem (largura/altura dividem a resolucao da TV) e a cor de 16 bits
    // faz os dois quadros caberem nos 4 MB de video. Mesmos sinais que o OPL manda.
    if (idx === 2) { c.mode = Screen.DTV_720p; c.width = 640; c.height = 720; c.interlace = Screen.PROGRESSIVE; c.field = Screen.FRAME; c.psm = Screen.CT16; c.zbuffering = false; }
    // 4 = tela cheia: imagem de 576 de largura. O chip de video amplia 5x em vez de 4x e a imagem
    // ocupa a largura toda da TV (o 704x480 da 3.0 deixava a tela azul, sem nada).
    if (idx === 4) { c.mode = Screen.NTSC; c.width = 576; c.height = 448; c.interlace = Screen.INTERLACED; c.field = Screen.FIELD; }
    // 1080i igual ao OPL: largura cheia (1920, sem ampliar), cor de 16 bits e UM buffer so
    // (o OPL tambem usa um buffer; dois de 1920 nao cabem na memoria de video)
    // 5 = 1080i com 960 de largura (letras com proporcao melhor), tambem com um buffer so
    // 5 = 1080i com 960 de largura e cor de 32 bits, um buffer so (2 MB). O 1080i com 16 bits deu
    // sinal mas a imagem saiu listrada: o Athena desenha em 32 bits mesmo pedindo 16.
    if (idx === 5) { c.mode = Screen.DTV_1080i; c.width = 960; c.height = 1080; c.interlace = Screen.INTERLACED; c.field = Screen.FRAME; c.psm = Screen.CT32; c.zbuffering = false; c.double_buffering = false; }
    // 6 = 1080i leve: desenha em 640x540 (cor de 32 bits, 2 buffers = 2,7 MB) e o chip de video
    // estica para 1920x1080 entrelacado. O 960x1080 em 32 bits passava dos 4 MB (por isso sem imagem).
    if (idx === 6) { c.mode = Screen.DTV_1080i; c.width = 640; c.height = 540; c.interlace = Screen.INTERLACED; c.field = Screen.FRAME; c.psm = Screen.CT32; c.zbuffering = false; c.double_buffering = true; }
    if (idx === 3) { c.mode = Screen.DTV_1080i; c.width = 1920; c.height = 1080; c.interlace = Screen.INTERLACED; c.field = Screen.FRAME; c.psm = Screen.CT16S; c.zbuffering = false; c.double_buffering = false; }
    Screen.setMode(c);
}
// se a ultima tentativa de modo HD nao chegou a rodar o app, volta para 480i sozinho
const VIDEO_TRY = APP_DIR + "video_boot.txt";
let lastTry = "";
try { const f = std.open(VIDEO_TRY, "r"); if (f) { lastTry = (f.getline() || "").trim(); f.close(); } } catch (e) {}
if (VIDEO_PENDING && lastTry === "tentando") {
    VIDEO_NOW = 0; VIDEO_PENDING = 0; BOOT_SETTINGS.video = 0; delete BOOT_SETTINGS.video_pending;
    bootWriteJSON(APP_DIR + "settings.json", BOOT_SETTINGS);
}
try { const f = std.open(VIDEO_TRY, "w"); if (f) { f.puts(VIDEO_PENDING ? "tentando\n" : "ok\n"); f.close(); } } catch (e) {}
try { setVideo(VIDEO_NOW); } catch (e) { VIDEO_NOW = 0; }
globalThis.VIDEO_NOW = VIDEO_NOW;

try { Screen.setParam(Screen.DEPTH_TEST_ENABLE, false); } catch (e) {} // sem isso o Athena novo nao mostra desenhos 2D
let font;
try { font = new Font("default"); } catch (e) { font = new Font(APP_DIR + "fonts/Karla-Regular.ttf"); }
font.scale = 0.8;
// o app reaproveita esta fonte: criar outra depois da rede trava o Athena
globalThis.UI_FONT = font;
const lines = [];

function show(msg) {
    lines.push(msg);
    if (lines.length > 14) lines.shift();
    Screen.clear(Color.new(8, 12, 28, 128));
    font.color = Color.new(90, 160, 255, 128);
    font.print(20, 16, "PS2 Console");
    font.color = Color.new(128, 128, 128, 128);
    lines.forEach((l, i) => font.print(20, 56 + i * 26, l.substring(0, 56)));
    Screen.flip();
}

function readText(path) {
    const f = std.open(path, "r");
    if (!f) return null;
    let out = "", line;
    while ((line = f.getline()) !== null) out += line + "\n";
    f.close();
    return out;
}

function writeText(path, text) {
    const f = std.open(path, "w");
    if (!f) return false;
    f.puts(text);
    f.close();
    return true;
}

let NET_OK = false;
let APP_VERSION = "0";

// Log remoto via ntfy (HTTP): o Claude le esses registros
globalThis.remoteLog = function (level, message, data) {
    console.log("[" + level + "] " + message);
    if (!NET_OK) return;
    try {
        const r = new Request();
        r.verifyTLS = false;
        r.timeout = 30000;
        r.post(LOG_URL, JSON.stringify({
            device: "ps2-slim",
            version: APP_VERSION,
            boot: BOOT_VERSION,
            level: level,
            message: String(message).substring(0, 3000),
            data: data || null
        }));
    } catch (e) {
        console.log("log falhou: " + e);
    }
};

function initNetwork() {
    // (esse jeito funcionou no seu PS2: rede OK com IP)
    IOP.reset();
    IOP.loadModule("usbmass_bd");
    try { IOP.loadModule("ps2fs"); } catch (e) {}
    try { IOP.loadModule("cdfs"); } catch (e) {}
    try { IOP.loadModule("mcserv"); } catch (e) {}
    try { IOP.loadModule("padman"); } catch (e) {}
    show("Carregando driver de rede...");
    IOP.loadModule("SMAP");
    show("Pegando IP do roteador...");
    Network.init();
    NET_OK = true;
}

function newReq() {
    const r = new Request();
    r.verifyTLS = false;
    r.timeout = 120000;
    return r;
}

function diagWrite(line) {
    // grava cada resultado no pendrive na hora (se travar, o arquivo mostra ate onde foi)
    try {
        const old = readText(APP_DIR + "diag.txt") || "";
        writeText(APP_DIR + "diag.txt", old + line + "\n");
    } catch (e) {}
}

function netTest(label, url, headers) {
    diagWrite("tentando " + label + " ...");
    const t0 = Date.now();
    let out;
    try {
        const r = new Request();
        r.verifyTLS = false;
        r.followRedirects = false;
        r.timeout = 30000;
        if (headers) r.headers = headers;
        const res = r.get(url);
        out = label + ": OK " + res.status_code + " (" + Math.round((Date.now() - t0) / 1000) + "s)";
    } catch (e) {
        out = label + ": FALHOU " + String(e).replace("InternalError: ", "").substring(0, 40) + " (" + Math.round((Date.now() - t0) / 1000) + "s)";
    }
    diagWrite(out);
    return out;
}

function verNum(v) {
    return String(v || "0").split(".").map(n => parseInt(n, 10) || 0)
        .reduce((acc, n, i) => acc + n * Math.pow(1000, 3 - i), 0);
}

function fileSize(path) {
    const t = readText(path);
    return t ? t.length : 0;
}

function fetchText(path, commit) {
    const urls = [];
    MIRRORS.forEach(m => urls.push(m.commit(commit) + path));
    MIRRORS.forEach(m => urls.push(m.branch + path));
    for (const u of urls) {
        try {
            const res = newReq().get(u);
            const t = res.text || "";
            if (res.status_code === 200 && t.length > 0 && t.trim()[0] !== "<") return { text: t, from: u };
        } catch (e) {}
    }
    return null;
}

// Atualiza o proprio main.js (assim voce nunca mais precisa copiar pelo pendrive)
function selfUpdate(cmd) {
    show("Atualizando o iniciador para " + cmd.boot + "...");
    const got = fetchText("main.js", cmd.commit);
    if (!got || got.text.indexOf("const BOOT_VERSION") < 0) {
        remoteLog("warn", "selfUpdate falhou", { boot: cmd.boot });
        return;
    }
    writeText(APP_DIR + "main.js", got.text);
    const check = readText(APP_DIR + "main.js") || "";
    remoteLog("info", "iniciador atualizado", { para: cmd.boot, from: got.from, bytes: got.text.length, gravado: check.length });
    // reiniciar com a rede ligada trava a tela: a versao nova vale na proxima vez que abrir
    if (check.length === got.text.length) show("Iniciador " + cmd.boot + " instalado (vale na proxima abertura)");
}

// ---- protecao contra travamento: se uma versao travar, volta para a anterior sozinho ----
const STATE = APP_DIR + "state.txt", BAD = APP_DIR + "bad.txt";
function badList() { return (readText(BAD) || "").split("\n").map(x => x.trim()).filter(x => x); }
function isBad(v) { return badList().indexOf(String(v)) >= 0; }
function checkLastRun() {
    // a lista de "versoes com problema" de hoje foi enchida pelas quedas do Athena (nao das versoes): zera uma vez
    if (readText(APP_DIR + "bad_reset.txt") !== "3.7\n") { writeText(BAD, ""); writeText(APP_DIR + "bad_reset.txt", "3.7\n"); }
    const st = (readText(STATE) || "").trim();
    if (st.indexOf("starting:") !== 0) return;
    const ver = st.substring(9);
    // o Athena original cai sozinho de vez em quando: so desiste da versao depois de 3 quedas seguidas na abertura
    const sk = (readText(APP_DIR + "strikes.txt") || "").trim().split(":");
    const n = (sk[0] === ver ? (parseInt(sk[1], 10) || 0) : 0) + 1;
    writeText(APP_DIR + "strikes.txt", ver + ":" + n + "\n");
    if (n < 3) {
        show("A versao " + ver + " caiu na abertura (" + n + "/3). Tentando de novo.");
        writeText(STATE, "ok:retry\n");
        return;
    }
    writeText(APP_DIR + "strikes.txt", "");
    if (!isBad(ver)) writeText(BAD, (readText(BAD) || "") + ver + "\n");
    const prev = readText(APP_DIR + "app_prev.js");
    const prevVer = (readText(APP_DIR + "prev_version.txt") || "").trim();
    remoteLog("warn", "versao " + ver + " caiu 3 vezes; voltando para " + (prevVer || "?"), { temBackup: !!prev });
    show("A versao " + ver + " caiu 3 vezes. Voltando para " + (prevVer || "a anterior") + ".");
    if (prev && prevVer && prevVer !== ver) {
        writeText(APP_DIR + "app.js", prev);
        writeText(APP_DIR + "version.txt", prevVer + "\n");
    }
    writeText(STATE, "ok:fallback\n");
}

function update() {
    // 1) canal de comando (ntfy, sem cache)  2) espelhos do GitHub. Fica com a versao mais nova.
    let best = null, errs = [];
    const consider = (v, from) => {
        if (v && v.version && isBad(v.version)) { errs.push("versao " + v.version + " marcada como problema"); return; }
        if (v && v.version && (!best || verNum(v.version) > verNum(best.info.version))) best = { info: v, from: from };
    };
    // le o canal de comando: procura "v0.4-<commit>-boot2.2" em qualquer linha da resposta
    let last = null;
    const re = /v([\d.]+)-([0-9a-f]{40})(?:-boot([\d.]+))?/g;
    for (const u of CMD_URLS) {
        try {
            const res = newReq().get(u);
            const txt = String(res.text || "");
            // hora certa da internet (o relogio do PS2 perde a hora com a bateria fraca)
            try {
                const dm = /date:\s*([^\r\n]+)/i.exec(String(res.headers || ""));
                if (dm && globalThis.CLOCK_OFFSET === undefined) { const ms = Date.parse(dm[1]); if (!isNaN(ms)) globalThis.CLOCK_OFFSET = ms - Date.now(); }
            } catch (e) {}
            let k;
            while ((k = re.exec(txt)) !== null) last = { version: k[1], commit: k[2], boot: k[3], files: ["app.js"] };
            re.lastIndex = 0;
            if (!last) errs.push("ntfy " + res.status_code + " " + txt.length + "b: " + txt.substring(0, 80));
        } catch (e) { errs.push("ntfy " + String(e).substring(0, 40)); }
        if (last) break;
    }
    if (last) {
        show("comando: versao " + last.version);
        consider(last, "ntfy");
        if (last.boot && verNum(last.boot) > verNum(BOOT_VERSION)) selfUpdate(last);
    }
    MIRRORS.forEach(m => {
        try {
            const res = newReq().get(m.branch + "version.json?t=" + Date.now());
            if (res.status_code !== 200) { errs.push(m.name + " " + res.status_code); return; }
            const v = JSON.parse(res.text);
            show(m.name + ": versao " + v.version);
            consider(v, m.name);
        } catch (e) { errs.push(m.name + " " + String(e).substring(0, 40)); }
    });
    remoteLog("info", "fontes", { best: best ? best.info.version + " via " + best.from : null, errs: errs });
    if (!best) throw new Error("nenhum espelho respondeu: " + errs.join("; "));

    const remote = best.info;
    const local = readText(APP_DIR + "version.txt");
    const localVer = local ? local.trim() : "0";
    if (verNum(remote.version) <= verNum(localVer) && fileSize(APP_DIR + "app.js") > 0) {
        show("Ja esta na versao " + localVer);
        return localVer;
    }
    show("Atualizando " + localVer + " -> " + remote.version);
    // guarda a versao atual como reserva (caso a nova trave)
    const cur = readText(APP_DIR + "app.js");
    if (cur) { writeText(APP_DIR + "app_prev.js", cur); writeText(APP_DIR + "prev_version.txt", localVer + "\n"); }

    // baixa pelo endereco do commit (nunca fica velho), com a branch como reserva
    remote.files.forEach(name => {
        show("Baixando " + name + "...");
        const got = fetchText(name, remote.commit || "main");
        if (!got) throw new Error("nao consegui baixar " + name);
        const content = got.text, from = got.from;
        // no pendrive do PS2 renomear por cima falha: entao sobrescrevemos o arquivo direto
        writeText(APP_DIR + name, content);
        const check = readText(APP_DIR + name) || "";
        remoteLog("info", "baixado " + name, { from: from, bytes: content.length, gravado: check.length });
        if (check.length !== content.length) throw new Error("falha ao gravar " + name);
    });
    writeText(APP_DIR + "version.txt", remote.version + "\n");
    return remote.version;
}

function fatal(e) {
    const pad = Pads.get();
    const msg = String(e) + (e && e.stack ? " " + e.stack : "");
    try { remoteLog("error", "bootstrap quebrou: " + msg); } catch (x) {}
    const parts = msg.match(/.{1,54}/g) || [msg];
    while (true) {
        pad.update();
        Screen.clear(Color.new(40, 0, 0, 128));
        font.color = Color.new(255, 120, 120, 128);
        font.print(20, 20, "PS2 Console - erro (tire foto desta tela)");
        font.color = Color.new(128, 128, 128, 128);
        font.print(20, 50, "Pasta: " + APP_DIR);
        parts.slice(0, 12).forEach((l, n) => font.print(20, 80 + n * 24, l));
        font.print(20, 410, "X tentar de novo");
        if (pad.justPressed(Pads.CROSS)) std.reload("main.js");
        Screen.flip();
    }
}

try {
    try { Screen.setVSync(true);
// ---- confirma o modo de video novo (10 s); se ninguem confirmar, volta para 480i e reabre ----
(function confirmVideo() {
    if (!VIDEO_PENDING) return;
    const names = ["480i", "480p", "720p", "1080i (igual OPL)", "tela cheia", "1080i (960)", "1080i leve"];
    const KX = Screen.getMode().width / 640, KY = Screen.getMode().height / 448;
    const pad = Pads.get();
    for (let i = 600; i > 0; i--) {
        pad.update();
        Screen.clear(Color.new(8, 12, 28, 128));
        font.scale = 0.8 * KY;
        font.color = Color.new(255, 255, 255, 128);
        font.print(40 * KX, 120 * KY, "Esta vendo esta tela em " + names[VIDEO_PENDING] + "?");
        font.color = Color.new(128, 180, 255, 128);
        font.print(40 * KX, 170 * KY, "X manter   O voltar   (volta sozinho em " + Math.ceil(i / 60) + "s)");
        Screen.flip();
        if (pad.justPressed(Pads.CROSS)) { try { const f = std.open(VIDEO_TRY, "w"); if (f) { f.puts("ok\n"); f.close(); } } catch (e) {} BOOT_SETTINGS.video = VIDEO_PENDING; delete BOOT_SETTINGS.video_pending; bootWriteJSON(APP_DIR + "settings.json", BOOT_SETTINGS); font.scale = 0.8; return; }
        if (pad.justPressed(Pads.CIRCLE)) break;
    }
    // nao confirmou: salva 480i e reinicia o app do zero
    BOOT_SETTINGS.video = 0; delete BOOT_SETTINGS.video_pending; bootWriteJSON(APP_DIR + "settings.json", BOOT_SETTINGS);
    for (const p of [APP_DIR + "athena.elf", "mc0:/PS2CONSOLE/athena.elf"]) { try { System.loadELF(p); } catch (e) {} }
    try { System.exitToBrowser(); } catch (e) {}
})(); } catch (e) {}
    show("Pasta: " + APP_DIR);
    // ---- PS2 Console nativo (C, sem Athena): abre direto se estiver instalado ----
    // Fica neste (Athena) quando: R1 segurado (internet/atualizar), L1 segurado (interface antiga),
    // o nativo pediu (stay_athena.txt), ha conexao pedida (online.txt) ou a versao instalada
    // do nativo nao chegou a rodar bem da ultima vez (native_bad.txt).
    (function tryNative() {
        const NAT = APP_DIR + "ps2console.elf";
        if (!(fileSize(NAT) > 100000)) return;
        let r1 = false, l1 = false;
        try { const pr = Pads.get(); for (let k = 0; k < 8; k++) { pr.update(); if (pr.pressed(Pads.R1)) r1 = true; if (pr.pressed(Pads.L1)) l1 = true; os.sleep(25); } } catch (e) {}
        const stay = (readText(APP_DIR + "stay_athena.txt") || "").trim() !== "";
        if (stay) writeText(APP_DIR + "stay_athena.txt", "");
        if (r1 || l1 || stay) { show("Ficando no PS2 Console (Athena)"); return; }
        if ((readText(APP_DIR + "online.txt") || "").trim() !== "") return;
        const ver = (readText(APP_DIR + "native_version.txt") || "?").trim();
        // a tentativa anterior nao marcou "ok": essa versao do nativo falhou
        if ((readText(APP_DIR + "native_try.txt") || "").trim() === ver && (readText(APP_DIR + "native_ok.txt") || "").trim() === "") {
            writeText(APP_DIR + "native_bad.txt", ver + "\n");
            writeText(APP_DIR + "native_try.txt", "");
        }
        if ((readText(APP_DIR + "native_bad.txt") || "").trim() === ver) { show("Nativo " + ver + " falhou antes: usando o Athena"); return; }
        writeText(APP_DIR + "native_ok.txt", "");
        writeText(APP_DIR + "native_try.txt", ver + "\n");
        show("Abrindo o PS2 Console nativo " + ver + "...");
        try { System.loadELF(NAT); } catch (e) {}
        show("Nao abriu o nativo: seguindo no Athena");
    })();
    // Modo isolado: so liga a internet quando o app pediu (Ajustes > Conectar e atualizar grava
    // online.txt e reabre). O arquivo e apagado aqui: vale para uma abertura so.
    let ONLINE = false;
    try { ONLINE = (readText(APP_DIR + "online.txt") || "").trim() !== ""; } catch (e) {}
    if (ONLINE) { try { os.remove(APP_DIR + "online.txt"); } catch (e) {} try { writeText(APP_DIR + "online.txt", ""); } catch (e) {} }
    // R1 segurado na abertura tambem conecta (caso o app nao abra para chegar nos Ajustes)
    try { const pr = Pads.get(); for (let k = 0; k < 8 && !ONLINE; k++) { pr.update(); if (pr.pressed(Pads.R1)) ONLINE = true; os.sleep(25); } } catch (e) {}
    globalThis.BOOT_ONLINE = ONLINE;
    if (ONLINE) {
        show("Iniciando rede (cabo no roteador)...");
        try {
            initNetwork();
            const cfg = Network.getConfig();
            show("Rede OK - IP " + (cfg ? cfg.ip : "?"));
        } catch (e) {
            show("Sem rede: " + e + " (rodando versao local)");
        }
    } else {
        show("Modo isolado - internet: Ajustes > Conectar e atualizar (ou R1 ao abrir)");
    }

    try { checkLastRun(); } catch (e) { remoteLog("warn", "checkLastRun: " + e); }

    const lv = readText(APP_DIR + "version.txt");
    APP_VERSION = lv ? lv.trim() : "0";

    if (NET_OK) {
        try {
            const before = APP_VERSION;
            APP_VERSION = update();
            // versao nova baixada: reabre do zero em vez de rodar logo apos tanta internet
            // (rodar na mesma abertura costumava travar)
            if (false) { // reabrir sozinho depois de atualizar travava neste PS2: desligado
                writeText(APP_DIR + "fresh.txt", APP_VERSION + "\n");
                show("Atualizado para " + APP_VERSION + "! Reabrindo...");
                try { Network.deinit(); } catch (x) {}
                try { IOP.reset(); } catch (x) {}
                try { IOP.loadModule("usbmass_bd"); } catch (x) {}
                try { os.sleep(1000); } catch (x) {}
                for (const p of [APP_DIR + "athena.elf", "mc0:/PS2CONSOLE/athena.elf"]) { try { System.loadELF(p); } catch (x) {} }
            }
        } catch (e) {
            show("Nao atualizou: " + e);
            remoteLog("warn", "update falhou: " + e, { boot: BOOT_VERSION });
        }
    }

    remoteLog("info", "boot", { boot: BOOT_VERSION, app: APP_VERSION, ip: NET_OK ? (Network.getConfig() || {}).ip : null });

    try {
        show("Abrindo versao " + APP_VERSION + "...");
        writeText(STATE, "starting:" + APP_VERSION + "\n");
        // o app chama isto depois de alguns segundos rodando bem
        globalThis.markHealthy = function () { writeText(STATE, "ok:" + APP_VERSION + "\n"); writeText(APP_DIR + "strikes.txt", ""); };
        std.loadScript(APP_DIR + "app.js");
    } catch (e) {
        const msg = String(e) + (e && e.stack ? "\n" + e.stack : "");
        remoteLog("error", "app.js quebrou: " + msg);
        show("Erro no app. O log ja foi enviado.");
        show(String(e));
        show("Aperte X para tentar de novo.");
        const pad = Pads.get();
        while (true) {
            pad.update();
            if (pad.justPressed(Pads.CROSS)) std.reload("main.js");
            Screen.flip();
        }
    }

} catch (e) {
    fatal(e);
}
