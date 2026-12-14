// PS2 Console nativo (C + gsKit, sem Athena)
// Lista os jogos do pendrive (DVD/CD), abre pelo Neutrino, apps em APPS/.
// Desenho simples e fixo: fundo em 1 quadrilatero, textos de um atlas pronto, cantos
// arredondados por uma textura pequena. Nada de rede.
#define NEWLIB_PORT_AWARE   // usamos fileXio direto (pendrive mass0:)
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <sbv_patches.h>
#include <libpad.h>
#include <fileXio_rpc.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <elf-loader.h>
// (versoes velhas do cabecalho nao declaram a variante sem reset)
extern int LoadELFFromFileWithPartitionNoReset(const char *filename, const char *partition, int argc, char *argv[]);
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <ctype.h>

#include "font_s.h"
#include "font_l.h"

#define VERSION "0.1"
#define W 640
#define H 448

// ---------------------------------------------------------------- modulos do IOP
#define IRX(n) extern unsigned char n##_irx[]; extern unsigned int size_##n##_irx;
IRX(iomanX) IRX(fileXio) IRX(usbd) IRX(bdm) IRX(bdmfs_fatfs) IRX(usbmass_bd)

static void load_irx(unsigned char *buf, unsigned int size) {
    int ret = 0;
    SifExecModuleBuffer(buf, size, 0, NULL, &ret);
}

static void iop_init(void) {
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    SifInitRpc(0);
    SifLoadFileInit();
    SifInitIopHeap();
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();
    load_irx(iomanX_irx, size_iomanX_irx);
    load_irx(fileXio_irx, size_fileXio_irx);
    fileXioInit();
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    SifLoadModule("rom0:MCMAN", 0, NULL);
    SifLoadModule("rom0:MCSERV", 0, NULL);
#ifndef DEMO
    load_irx(usbd_irx, size_usbd_irx);
    load_irx(bdm_irx, size_bdm_irx);
    load_irx(bdmfs_fatfs_irx, size_bdmfs_fatfs_irx);
    load_irx(usbmass_bd_irx, size_usbmass_bd_irx);
#endif
}

// ---------------------------------------------------------------- video
static GSGLOBAL *gs;
static GSTEXTURE tex_fs, tex_fl;

#define RGBA(r, g, b, a) GS_SETREG_RGBAQ((r), (g), (b), (a), 0x00)

static void make_alpha_tex(GSTEXTURE *t, const unsigned char *alpha, int w, int h) {
    u32 *px = memalign(128, w * h * 4);
    for (int i = 0; i < w * h; i++) px[i] = 0x00FFFFFF | ((u32)((alpha[i] + 1) >> 1) << 24);
    memset(t, 0, sizeof(*t));
    t->Width = w; t->Height = h; t->PSM = GS_PSM_CT32; t->Mem = px;
    t->Filter = GS_FILTER_NEAREST;
    t->Vram = gsKit_vram_alloc(gs, gsKit_texture_size(w, h, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    gsKit_texture_upload(gs, t);
}

static void video_init(void) {
    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT32;
    gs->PSMZ = GS_PSMZ_16S;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->PrimAlphaEnable = GS_SETTING_ON;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);
    gsKit_set_test(gs, GS_ZTEST_OFF);

    make_alpha_tex(&tex_fs, fnt_s_alpha, FNT_S_W, FNT_S_H);
    make_alpha_tex(&tex_fl, fnt_l_alpha, FNT_L_W, FNT_L_H);
}

static void rect(float x, float y, float w, float h, u64 c) { gsKit_prim_sprite(gs, x, y, x + w, y + h, 1, c); }

// retangulo arredondado: miolo + faixas horizontais nos cantos (no maximo 2*5+1 desenhos)
static void rrect(float x, float y, float w, float h, float r, u64 c) {
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r < 3) { rect(x, y, w, h, c); return; }
    int n = r >= 12 ? 5 : 3;
    float bh = r / n;
    for (int k = 0; k < n; k++) {
        float yy = (k + 0.5f) * bh;                        // meio da faixa, medido da borda
        float dy = r - yy, in = r - __builtin_sqrtf(r * r - dy * dy);
        rect(x + in, y + k * bh, w - 2 * in, bh, c);              // em cima
        rect(x + in, y + h - (k + 1) * bh, w - 2 * in, bh, c);    // embaixo
    }
    rect(x, y + r, w, h - 2 * r, c);
}

// texto: so ASCII (o resto vira '?'), sem escala (nitido)
static int text_w(const char *s, int big) {
    const short (*g)[6] = big ? fnt_l_glyph : fnt_s_glyph;
    int w = 0;
    for (; *s; s++) { int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?'; w += g[c - 32][4]; }
    return w;
}
static void text(float x, float y, const char *s, int big, u64 col) {
    const short (*g)[6] = big ? fnt_l_glyph : fnt_s_glyph;
    GSTEXTURE *t = big ? &tex_fl : &tex_fs;
    for (; *s; s++) {
        int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?';
        const short *q = g[c - 32];
        if (c != ' ') {
            float gx = (int)(x + q[5]), gy = (int)y;
            gsKit_prim_sprite_texture(gs, t, gx, gy, q[0], q[1], gx + q[2], gy + q[3], q[0] + q[2], q[1] + q[3], 2, col);
        }
        x += q[4];
    }
}
static void text_r(float rx, float y, const char *s, int big, u64 col) { text(rx - text_w(s, big), y, s, big, col); }
static void text_c(float cx, float y, const char *s, int big, u64 col) { text(cx - text_w(s, big) / 2, y, s, big, col); }

// corta o texto para caber em max pixels
static void fit(char *dst, const char *src, int max, int big) {
    strncpy(dst, src, 127); dst[127] = 0;
    if (text_w(dst, big) <= max) return;
    int n = strlen(dst);
    while (n > 0) { dst[--n] = 0; char tmp[132]; snprintf(tmp, sizeof tmp, "%s...", dst); if (text_w(tmp, big) <= max) { strcpy(dst, tmp); return; } }
}

// ---------------------------------------------------------------- dados
#define MAXG 300
typedef struct { char title[96]; char file[160]; char arg[200]; u8 r, g, b; char ini[3]; } Game;
static Game games[MAXG]; static int ngames;
typedef struct { char title[64]; char path[200]; } App;
static App apps[64]; static int napps;

static void colorize(Game *g) {
    unsigned h = 5381; for (const char *p = g->title; *p; p++) h = h * 33 + (unsigned char)*p;
    int k = h % 6, v = 70 + (h >> 8) % 60;
    int c[6][3] = {{40, 90, 200}, {150, 50, 160}, {30, 140, 120}, {190, 90, 40}, {60, 60, 170}, {170, 40, 70}};
    g->r = c[k][0] * v / 100 + 20; g->g = c[k][1] * v / 100 + 20; g->b = c[k][2] * v / 100 + 20;
    int n = 0; g->ini[0] = g->ini[1] = g->ini[2] = 0;
    for (const char *p = g->title; *p && n < 2; p++)
        if (isalnum((unsigned char)*p) && (p == g->title || p[-1] == ' ')) g->ini[n++] = toupper((unsigned char)*p);
    if (!n) g->ini[0] = '?';
}

static int has_suffix(const char *s, const char *suf) {
    int a = strlen(s), b = strlen(suf);
    return a >= b && !strcasecmp(s + a - b, suf);
}

static void scan_folder(const char *dir, const char *rel) {
    char path[160]; snprintf(path, sizeof path, "mass0:/%s/", dir);
    int fd = fileXioDopen(path);
    if (fd < 0) return;
    iox_dirent_t e;
    while (fileXioDread(fd, &e) > 0 && ngames < MAXG) {
        if (!(e.stat.mode & FIO_S_IFREG)) continue;
        if (!has_suffix(e.name, ".iso") && !has_suffix(e.name, ".zso")) continue;
        Game *g = &games[ngames++];
        // titulo: tira "SLUS_123.45." do comeco e a extensao
        char base[96]; strncpy(base, e.name, 95); base[95] = 0;
        char *dot = strrchr(base, '.'); if (dot) *dot = 0;
        const char *t = base;
        if (strlen(base) > 12 && base[4] == '_' && base[8] == '.' && base[11] == '.') t = base + 12;
        strncpy(g->title, t, 95); g->title[95] = 0;
        for (char *p = g->title; *p; p++) if (*p == '_') *p = ' ';
        snprintf(g->file, sizeof g->file, "%s%s", path, e.name);
        snprintf(g->arg, sizeof g->arg, "-dvd=mass0:%s/%s", rel, e.name);
        colorize(g);
    }
    fileXioDclose(fd);
}

static int cmp_game(const void *a, const void *b) { return strcasecmp(((const Game *)a)->title, ((const Game *)b)->title); }

static void scan_apps(void) {
    int fd = fileXioDopen("mass0:/APPS/");
    if (fd < 0) return;
    iox_dirent_t e;
    while (fileXioDread(fd, &e) > 0 && napps < 64) {
        if (!(e.stat.mode & FIO_S_IFDIR) || e.name[0] == '.') continue;
        if (!strcasecmp(e.name, "PS2Console") || !strcasecmp(e.name, "neutrino")) continue;
        char d[160]; snprintf(d, sizeof d, "mass0:/APPS/%s/", e.name);
        int fd2 = fileXioDopen(d);
        if (fd2 < 0) continue;
        iox_dirent_t f;
        while (fileXioDread(fd2, &f) > 0) {
            if ((f.stat.mode & FIO_S_IFREG) && has_suffix(f.name, ".elf")) {
                App *a = &apps[napps++];
                strncpy(a->title, e.name, 63); a->title[63] = 0;
                snprintf(a->path, sizeof a->path, "%s%s", d, f.name);
                break;
            }
        }
        fileXioDclose(fd2);
    }
    fileXioDclose(fd);
}

static int wait_usb(void) {
    for (int i = 0; i < 40; i++) {   // ate ~4 s esperando o pendrive aparecer
        int fd = fileXioDopen("mass0:/");
        if (fd >= 0) { fileXioDclose(fd); return 1; }
        for (int k = 0; k < 6; k++) { gsKit_vsync_wait(); }
    }
    return 0;
}

static void scan_all(void) {
    ngames = napps = 0;
#ifdef DEMO
    const char *demo[] = {"Dragon Ball Z Budokai Tenkaichi 3", "Mortal Kombat Shaolin Monks", "Tekken 5", "God of War II",
                          "Gran Turismo 4", "Shadow of the Colossus", "Burnout 3 Takedown"};
    for (int i = 0; i < 7; i++) { Game *g = &games[ngames++]; strcpy(g->title, demo[i]); strcpy(g->file, "demo"); strcpy(g->arg, "-dvd=demo"); colorize(g); }
    strcpy(apps[0].title, "OPL"); strcpy(apps[1].title, "WLE"); napps = 2;
#else
    const char *dirs[][2] = {{"DVD", "DVD"}, {"CD", "CD"}, {"PS2/DVD", "PS2/DVD"}, {"PS2/CD", "PS2/CD"}};
    for (int i = 0; i < 4; i++) scan_folder(dirs[i][0], dirs[i][1]);
    qsort(games, ngames, sizeof(Game), cmp_game);
    scan_apps();
#endif
}

// ---------------------------------------------------------------- controle
static char padbuf[256] __attribute__((aligned(64)));
static u32 pad_old;
static int pad_ok;

static void pad_init(void) {
#ifndef DEMO
    padInit(0);
    pad_ok = padPortOpen(0, 0, padbuf);
#endif
}
static u32 pad_read(void) {
    if (!pad_ok) return 0;
    int st = padGetState(0, 0);
    if (st != PAD_STATE_STABLE && st != PAD_STATE_FINDCTP1) return 0;
    struct padButtonStatus b;
    if (padRead(0, 0, &b) == 0) return 0;
    return 0xffff ^ b.btns;
}

// ---------------------------------------------------------------- abrir programas
static void launch(const char *path, int argc, char **argv) {
    gsKit_clear(gs, RGBA(8, 12, 28, 0x80));
    text(60, 200, "Abrindo...", 1, RGBA(255, 255, 255, 0x80));
    gsKit_queue_exec(gs); gsKit_sync_flip(gs);
    LoadELFFromFileWithPartitionNoReset(path, NULL, argc, argv);
}

static int file_exists(const char *p) { int fd = fileXioOpen(p, 1 /* somente leitura */); if (fd < 0) return 0; fileXioClose(fd); return 1; }
static void nlog(const char *m) {
    int fd = fileXioOpen("mass0:/APPS/PS2Console/pending_logs.txt", 0x0002 | 0x0200 | 0x0100);   // gravar, criar, no fim
    if (fd < 0) return;
    char line[200]; int n = snprintf(line, sizeof line, "{\"l\":\"info\",\"m\":\"nativo " VERSION ": %s\",\"d\":null}\n", m);
    fileXioWrite(fd, line, n); fileXioClose(fd);
}
// avisa o iniciador (Athena) que esta versao abriu e rodou bem: se nao avisar, ele volta para o antigo
static void mark_ok(void) {
    int fd = fileXioOpen("mass0:/APPS/PS2Console/native_ok.txt", 0x0002 | 0x0200 | 0x0400);   // gravar, criar, zerar
    if (fd >= 0) { fileXioWrite(fd, VERSION "\n", sizeof(VERSION)); fileXioClose(fd); }
    nlog("rodando bem (3s)");
}

static void play(Game *g) {
    char m[160]; snprintf(m, sizeof m, "jogar %s", g->title); for (char *p = m; *p; p++) if (*p == '"' || *p == '\\') *p = ' '; nlog(m);
    static char *argv[4];
    argv[0] = "-cwd=mass0:/APPS/neutrino/";
    argv[1] = "-bsd=usb";
    argv[2] = g->arg;
    argv[3] = "-qb";
    if (file_exists("mass0:/APPS/neutrino/neutrino.elf")) launch("mass0:/APPS/neutrino/neutrino.elf", 4, argv);
}

// ---------------------------------------------------------------- tela
static const char *TABS[] = {"Jogos", "Apps", "Ajustes"};
#define NTABS 3
static int tab, sel_g, sel_a, sel_s;
static float cam;          // rolagem suave da fileira de jogos
static char msg[96]; static int msg_t;

static void background(void) {
    for (int i = 0; i < 16; i++) {           // 16 faixas: claro em cima, quase preto embaixo
        float k = 1.0f - i / 16.0f;
        rect(0, i * 28, W, 28, RGBA((int)(4 + 24 * k * k), (int)(6 + 42 * k * k), (int)(18 + 96 * k * k), 0x80));
    }
}

static void topbar(void) {
    float x = 48;
    for (int i = 0; i < NTABS; i++) {
        u64 c = i == tab ? RGBA(255, 255, 255, 0x80) : RGBA(170, 180, 210, 0x60);
        text(x, 22, TABS[i], 0, c);
        if (i == tab) rect(x, 50, text_w(TABS[i], 0), 3, RGBA(255, 255, 255, 0x80));
        x += text_w(TABS[i], 0) + 34;
    }
    text_r(W - 40, 22, "PS2 Console", 0, RGBA(170, 180, 210, 0x50));
}

static void draw_games(void) {
    if (!ngames) {
        text(60, 150, "Nenhum jogo encontrado", 1, RGBA(255, 255, 255, 0x80));
        text(60, 200, "Coloque os .iso em DVD/ ou CD/ no pendrive", 0, RGBA(200, 210, 235, 0x70));
        return;
    }
    // fileira de cartoes (estilo PS5): o selecionado maior
    float target = sel_g * 104.0f;
    cam += (target - cam) * 0.25f;
    for (int i = 0; i < ngames; i++) {
        float x = 60 + i * 104 - cam;
        if (x < -140 || x > W + 20) continue;
        Game *g = &games[i];
        int on = i == sel_g;
        float s = on ? 120 : 92, y = on ? 84 : 98;
        if (on) { x -= 4; rrect(x - 4, y - 4, s + 8, s + 8, 18, RGBA(255, 255, 255, 0x80)); }
        rrect(x, y, s, s, 14, RGBA(g->r, g->g, g->b, 0x80));
        text_c(x + s / 2, y + s / 2 - (on ? 19 : 13), g->ini, on, RGBA(255, 255, 255, 0x78));
    }
    Game *g = &games[sel_g];
    char t[128]; fit(t, g->title, W - 120, 1);
    text(60, 236, t, 1, RGBA(255, 255, 255, 0x80));
    rrect(60, 292, 130, 40, 20, RGBA(255, 255, 255, 0x80));
    text_c(125, 300, "Jogar", 0, RGBA(15, 18, 30, 0x80));
    char n[32]; snprintf(n, sizeof n, "%d de %d", sel_g + 1, ngames);
    text(210, 300, n, 0, RGBA(190, 200, 225, 0x70));
}

static void draw_list(const char **labels, int n, int sel) {
    rrect(40, 76, W - 80, 6 * 40 + 16, 16, RGBA(0, 0, 0, 0x30));
    int first = sel - 3; if (first > n - 6) first = n - 6; if (first < 0) first = 0;
    for (int i = first; i < n && i < first + 6; i++) {
        float y = 84 + (i - first) * 40;
        int on = i == sel;
        if (on) rrect(48, y, W - 96, 36, 12, RGBA(255, 255, 255, 0x80));
        char t[128]; fit(t, labels[i], W - 140, 0);
        text(66, y + 5, t, 0, on ? RGBA(15, 18, 30, 0x80) : RGBA(235, 240, 255, 0x78));
    }
}

static const char *SET[] = {"Abrir o OPL", "Abrir o PS2 Console antigo (Athena)", "Recarregar jogos e apps", "Voltar ao navegador do PS2"};
#define NSET 4

static void hints(const char *s) { text(48, H - 44, s, 0, RGBA(200, 210, 235, 0x68)); }

static void frame(void) {
    background();
    topbar();
    if (tab == 0) { draw_games(); hints("X Jogar   L1/R1 Abas"); }
    else if (tab == 1) {
        if (!napps) text(60, 150, "Nenhum app em APPS/", 1, RGBA(255, 255, 255, 0x80));
        else { const char *l[64]; for (int i = 0; i < napps; i++) l[i] = apps[i].title; draw_list(l, napps, sel_a); }
        hints("X Abrir   L1/R1 Abas");
    } else {
        draw_list(SET, NSET, sel_s);
        text(60, 360, "PS2 Console nativo " VERSION " (sem Athena)", 0, RGBA(170, 180, 210, 0x50));
        hints("X Escolher   L1/R1 Abas");
    }
    if (msg_t > 0) { msg_t--; rrect(W / 2 - 160, H - 100, 320, 40, 20, RGBA(30, 36, 56, 0x78)); text_c(W / 2, H - 92, msg, 0, RGBA(255, 255, 255, 0x80)); }
}

static void toast(const char *s) { strncpy(msg, s, 95); msg[95] = 0; msg_t = 120; }

static void input(u32 p) {
    if (p & PAD_R1) { tab = (tab + 1) % NTABS; return; }
    if (p & PAD_L1) { tab = (tab + NTABS - 1) % NTABS; return; }
    if (tab == 0 && ngames) {
        if (p & PAD_RIGHT) sel_g = (sel_g + 1) % ngames;
        if (p & PAD_LEFT) sel_g = (sel_g + ngames - 1) % ngames;
        if (p & PAD_CROSS) {
            if (file_exists("mass0:/APPS/neutrino/neutrino.elf")) play(&games[sel_g]);
            else toast("Neutrino nao encontrado em APPS/neutrino");
        }
    } else if (tab == 1 && napps) {
        if (p & PAD_DOWN) sel_a = (sel_a + 1) % napps;
        if (p & PAD_UP) sel_a = (sel_a + napps - 1) % napps;
        if (p & PAD_CROSS) launch(apps[sel_a].path, 0, NULL);
    } else if (tab == 2) {
        if (p & PAD_DOWN) sel_s = (sel_s + 1) % NSET;
        if (p & PAD_UP) sel_s = (sel_s + NSET - 1) % NSET;
        if (p & PAD_CROSS) {
            if (sel_s == 0) { if (file_exists("mass0:/APPS/OPL/OPNPS2LD.ELF")) launch("mass0:/APPS/OPL/OPNPS2LD.ELF", 0, NULL); else toast("OPL nao encontrado em APPS/OPL"); }
            if (sel_s == 1) {
                const char *p = file_exists("mass0:/APPS/PS2Console/athena.elf") ? "mass0:/APPS/PS2Console/athena.elf" : "mc0:/PS2CONSOLE/athena.elf";
                if (file_exists(p)) {
                    // avisa o iniciador para ficar no antigo desta vez (senao ele abriria este de novo)
                    int fd = fileXioOpen("mass0:/APPS/PS2Console/stay_athena.txt", 0x0002 | 0x0200 | 0x0400);
                    if (fd >= 0) { fileXioWrite(fd, "1\n", 2); fileXioClose(fd); }
                    launch(p, 0, NULL);
                } else toast("Athena nao encontrado");
            }
            if (sel_s == 2) { scan_all(); sel_g = sel_a = 0; char t[64]; snprintf(t, sizeof t, "%d jogos, %d apps", ngames, napps); toast(t); }
            if (sel_s == 3) { SifExitRpc(); LoadExecPS2("rom0:OSDSYS", 0, NULL); }
        }
    }
}

int main(void) {
    iop_init();
    video_init();
    pad_init();

    gsKit_clear(gs, RGBA(8, 12, 28, 0x80));
    text(60, 200, "PS2 Console", 1, RGBA(255, 255, 255, 0x80));
    text(60, 250, "Procurando o pendrive...", 0, RGBA(170, 190, 230, 0x70));
    gsKit_queue_exec(gs); gsKit_sync_flip(gs);
#ifndef DEMO
    wait_usb();
#endif
    scan_all();
#ifndef DEMO
    { char m[80]; snprintf(m, sizeof m, "abriu: %d jogos, %d apps", ngames, napps); nlog(m); }
#endif

    unsigned long t = 0;
    while (1) {
        u32 now = pad_read();
#ifdef DEMO
        // emulador: aperta botoes sozinho para testar todas as telas
        now = 0;
        if (t % 40 == 20) now = (t / 40) % 9 == 8 ? PAD_R1 : ((t / 400) % 3 == 0 ? PAD_RIGHT : PAD_DOWN);
#endif
        u32 press = now & ~pad_old; pad_old = now;
        if (press) input(press);
        gsKit_clear(gs, RGBA(0, 0, 0, 0x80));
        frame();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
        t++;
#ifndef DEMO
        if (t == 180) mark_ok();
#endif
    }
    return 0;
}
