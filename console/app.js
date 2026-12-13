// PS2 Console - app 0.6: primeira interface estilo PS5 (biblioteca animada)
// Atualizado pelo Claude no GitHub; o PS2 baixa sozinho ao abrir.
// Regras aprendidas no seu PS2: nao criar Font nova (usar UI_FONT), sem HTTPS, tela 640x448.

try { Screen.setParam(Screen.DEPTH_TEST_ENABLE, false); } catch (e) {}

const VERSION = "0.6";
const pad = Pads.get();
const ui = globalThis.UI_FONT || new Font("default");
const W = 640, H = 448;

function log(level, msg, data) { try { remoteLog(level, msg, data); } catch (e) {} }
log("info", VERSION + ": inicio");

// ---------- utilidades ----------
function col(r, g, b, a) { return Color.new(r | 0, g | 0, b | 0, a === undefined ? 128 : a | 0); }
function lerp(a, b, t) { return a + (b - a) * t; }
function clamp(v, a, b) { return v < a ? a : (v > b ? b : v); }
function textW(s, scale) {
    try { ui.scale = scale; return ui.getTextSize(s).width; } catch (e) { return s.length * 9 * scale; }
}
function print(x, y, s, scale, c) {
    ui.scale = scale;
    ui.color = c;
    ui.print(x, y, s);
}
function printC(cx, y, s, scale, c) { print(cx - textW(s, scale) / 2, y, s, scale, c); }
function cut(s, n) { return s.length > n ? s.substring(0, n - 3) + "..." : s; }

// cor "da capa" gerada a partir do nome (enquanto nao temos as capas de verdade)
function hueOf(name) {
    let h = 0;
    for (let i = 0; i < name.length; i++) h = (h * 31 + name.charCodeAt(i)) & 0xffff;
    const palette = [[40, 70, 140], [120, 40, 60], [30, 100, 80], [110, 70, 20], [70, 40, 120], [20, 90, 120], [100, 30, 100], [60, 90, 30]];
    return palette[h % palette.length];
}
function initials(title) {
    const w = title.replace(/[^A-Za-z0-9 ]/g, " ").split(" ").filter(x => x.length > 2 || /^\d+$/.test(x));
    return ((w[0] || "?")[0] + (w[1] ? w[1][0] : (w[0] && w[0][1]) || "")).toUpperCase();
}

// ---------- biblioteca: le os jogos das pastas do OPL ----------
function scanFolder(dir, kind) {
    const out = [];
    let list = [];
    try {
        const r = os.readdir(dir);
        list = Array.isArray(r) && Array.isArray(r[0]) ? r[0] : (Array.isArray(r) ? r : []);
    } catch (e) { return out; }
    list.forEach(f => {
        if (!/\.(iso|zso)$/i.test(f)) return;
        const base = f.replace(/\.(iso|zso)$/i, "");
        const m = /^([A-Z]{4}_\d{3}\.\d{2})\.(.+)$/.exec(base);
        out.push({
            file: dir + f,
            id: m ? m[1] : "",
            title: (m ? m[2] : base).replace(/_/g, " ").trim(),
            kind: kind
        });
    });
    return out;
}

let games = scanFolder("mass0:/DVD/", "DVD").concat(scanFolder("mass0:/CD/", "CD"));
games.sort((a, b) => a.title.toLowerCase() < b.title.toLowerCase() ? -1 : 1);
games.forEach(g => { g.rgb = hueOf(g.title); g.ini = initials(g.title); });
log("info", VERSION + ": biblioteca", { jogos: games.length, exemplo: games.slice(0, 3).map(g => g.title) });

// ---------- estado da interface ----------
const TABS = ["Jogos", "Midia"];
let tab = 0;
let sel = 0;              // jogo selecionado
let pos = 0;              // posicao animada da fileira (segue "sel" suavemente)
let intro = 0;            // animacao de entrada 0..1
let titleFade = 0;        // texto do jogo selecionado aparece com fade
let lastSel = -1;
let bg = [10, 20, 60];    // cor atual do fundo (troca suave)
let t = 0;                // contador de quadros
let toast = "";           // mensagem curta embaixo
let toastT = 0;
let healthy = false;

function launchOPL() {
    log("info", "abrindo OPL", { jogo: games[sel] ? games[sel].title : null });
    const tries = ["mc0:/BOOT/BOOT2.ELF", "mc1:/BOOT/BOOT2.ELF", "mass0:/BOOT/BOOT2.ELF"];
    for (const p of tries) {
        try { Network.deinit(); } catch (e) {}
        try { System.loadELF(p); return; } catch (e) {}
    }
    toast = "Nao achei o OPL no memory card";
    toastT = 180;
}

// ---------- desenho ----------
const TILE = 92, GAP = 18, ROW_Y = 150, BASE_X = 70;

function drawBackground() {
    const target = games[sel] ? games[sel].rgb : [10, 20, 60];
    for (let i = 0; i < 3; i++) bg[i] = lerp(bg[i], target[i] * 0.55, 0.06);
    Screen.clear(col(bg[0], bg[1], bg[2]));
    // faixas suaves para dar profundidade (parallax leve)
    const drift = Math.sin(t / 120) * 20;
    Draw.rect(0, 300 + drift * 0.3, W, H, col(0, 0, 0, 40));
    Draw.rect(0, 340 + drift * 0.5, W, H, col(0, 0, 0, 40));
}

function drawTopBar() {
    TABS.forEach((name, i) => {
        const x = 40 + i * 110;
        const active = i === tab;
        print(x, 22, name, active ? 0.85 : 0.7, active ? col(255, 255, 255, 128) : col(200, 200, 200, 70));
        if (active) Draw.rect(x, 50, textW(name, 0.85), 3, col(255, 255, 255, 110));
    });
    let clock = "";
    try { const d = new Date(); clock = ("0" + d.getHours()).slice(-2) + ":" + ("0" + d.getMinutes()).slice(-2); } catch (e) {}
    print(W - 190, 22, "jotape.void", 0.6, col(230, 230, 230, 100));
    print(W - 70, 22, clock, 0.7, col(255, 255, 255, 128));
}

function drawTile(i) {
    const g = games[i];
    const d = i - pos;
    const near = clamp(1 - Math.abs(d), 0, 1);           // 1 no selecionado
    const scale = 1 + 0.38 * near;
    const size = TILE * scale;
    const slide = (1 - intro) * 400;                      // entrada pela direita
    let x = BASE_X + d * (TILE + GAP) + (d > 0 ? 0.38 * TILE : 0) + slide;
    if (d > 0 && d < 1) x -= (1 - d) * 0.38 * TILE;
    const y = ROW_Y - (size - TILE) / 2 - near * 10;
    if (x > W || x + size < 0) return;

    // sombra, cartao e brilho do selecionado
    Draw.rect(x + 4, y + 6, size, size, col(0, 0, 0, 50));
    const rgb = g.rgb;
    Draw.rect(x, y, size, size, col(rgb[0] * 1.6, rgb[1] * 1.6, rgb[2] * 1.6));
    Draw.rect(x, y + size * 0.62, size, size * 0.38, col(0, 0, 0, 45));
    printC(x + size / 2, y + size * 0.22, g.ini, 1.3 * scale, col(255, 255, 255, 120));
    print(x + 6, y + size - 20, g.kind, 0.45 * scale, col(255, 255, 255, 90));
    if (i === sel) {
        const pulse = 60 + Math.sin(t / 10) * 40;
        Draw.rect(x - 3, y - 3, size + 6, 3, col(255, 255, 255, pulse));
        Draw.rect(x - 3, y + size, size + 6, 3, col(255, 255, 255, pulse));
        Draw.rect(x - 3, y, 3, size, col(255, 255, 255, pulse));
        Draw.rect(x + size, y, 3, size, col(255, 255, 255, pulse));
    }
}

function drawGames() {
    if (!games.length) {
        print(60, 160, "Nenhum jogo encontrado em DVD/ ou CD/", 0.8, col(255, 255, 255, 128));
        print(60, 200, "Coloque os .iso/.zso no pendrive e abra de novo.", 0.6, col(220, 220, 220, 100));
        return;
    }
    for (let i = Math.max(0, sel - 3); i < Math.min(games.length, sel + 6); i++) if (i !== sel) drawTile(i);
    drawTile(sel); // o selecionado por cima

    const g = games[sel];
    const a = 128 * titleFade;
    const yOff = (1 - titleFade) * 12;
    print(BASE_X, 290 + yOff, cut(g.title, 34), 1.0, col(255, 255, 255, a));
    print(BASE_X, 325 + yOff, (g.id ? g.id + "   " : "") + g.kind + "   " + (sel + 1) + " de " + games.length, 0.55, col(220, 220, 220, a * 0.8));
    // botao "Jogar" estilo cartao
    const bx = BASE_X, by = 360 + yOff;
    Draw.rect(bx, by, 120, 34, col(255, 255, 255, a));
    printC(bx + 60, by + 7, "Jogar", 0.75, col(20, 20, 20, a));
    print(bx + 135, by + 9, "abre o OPL", 0.5, col(230, 230, 230, a * 0.7));
}

function drawMedia() {
    print(60, 160, "Midia", 1.0, col(255, 255, 255, 128));
    print(60, 200, "Em breve: musicas, videos e fotos do pendrive.", 0.6, col(220, 220, 220, 110));
}

function drawHints() {
    Draw.rect(0, H - 30, W, 30, col(0, 0, 0, 60));
    const hints = tab === 0 ? "X Jogar    L1/R1 Abas    Esq/Dir Navegar    SELECT Sair" : "L1/R1 Abas    SELECT Sair";
    print(30, H - 24, hints, 0.5, col(230, 230, 230, 100));
    if (toastT > 0) {
        toastT--;
        const w = textW(toast, 0.6) + 30;
        Draw.rect(W / 2 - w / 2, H - 80, w, 30, col(0, 0, 0, 90));
        printC(W / 2, H - 74, toast, 0.6, col(255, 255, 255, 128));
    }
}

// ---------- laco principal ----------
while (true) {
    pad.update();
    t++;

    if (pad.justPressed(Pads.R1)) tab = (tab + 1) % TABS.length;
    if (pad.justPressed(Pads.L1)) tab = (tab + TABS.length - 1) % TABS.length;
    if (tab === 0 && games.length) {
        if (pad.justPressed(Pads.RIGHT)) sel = Math.min(games.length - 1, sel + 1);
        if (pad.justPressed(Pads.LEFT)) sel = Math.max(0, sel - 1);
        if (pad.justPressed(Pads.CROSS)) launchOPL();
    }
    if (pad.justPressed(Pads.SELECT)) System.exitToBrowser();

    // animacoes
    intro = Math.min(1, intro + 0.03);
    const easedIntro = 1 - Math.pow(1 - intro, 3);
    pos = lerp(pos, sel, 0.18);
    if (sel !== lastSel) { titleFade = 0; lastSel = sel; }
    titleFade = Math.min(1, titleFade + 0.08);

    const savedIntro = intro;
    intro = easedIntro;
    drawBackground();
    drawTopBar();
    if (tab === 0) drawGames(); else drawMedia();
    drawHints();
    intro = savedIntro;

    Screen.flip();

    if (!healthy && t === 180) {          // 3 segundos rodando sem travar
        healthy = true;
        try { if (globalThis.markHealthy) markHealthy(); } catch (e) {}
        log("info", VERSION + ": rodando bem (3s)");
    }
}
