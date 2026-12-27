#include <time.h>
// PS2 Console nativo (C + gsKit, sem Athena) - visual estilo PS5
// 480i (padrao) ou 1080i como o OPL (gsKit hires). Jogos do pendrive (DVD/CD) abrem pelo Neutrino.
#define NEWLIB_PORT_AWARE   // usamos fileXio direto (pendrive mass0:)
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <sbv_patches.h>
#include <libpad.h>
#include <libcdvd.h>
#include <fileXio_rpc.h>
#include <libmc.h>
#include <gsKit.h>
#include <gsToolkit.h>
#include <gsHires.h>
#include <dmaKit.h>
#include <elf-loader.h>
#include <osd_config.h>
#include <libpwroff.h>
#include <audsrv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <ctype.h>
#include <unistd.h>
#include <math.h>
#include <strings.h>
#include <zlib.h>

extern int LoadELFFromFileWithPartitionNoReset(const char *filename, const char *partition, int argc, char *argv[]);

#include "font_s.h"
#include "font_l.h"
#include "font_fhs.h"
#include "font_fhl.h"
#include "icons.h"

#define VERSION "3.11"
#define APPDIR "mass0:/APPS/PS2Console/"
#define PREV_ELF APPDIR "ps2console_anterior.elf"   // 3.3: Ponto seguro
#define PREV_VER APPDIR "anterior_versao.txt"
#define TRY_FILE APPDIR "tentativa.txt"
#define BAD_FILE APPDIR "versao_ruim.txt"
#define GSM_FILE APPDIR "gsm.txt"   // jogos com video 480p, um nome de arquivo por linha

// ---------------------------------------------------------------- modulos do IOP
#define IRX(n) extern unsigned char n##_irx[]; extern unsigned int size_##n##_irx;
IRX(iomanX) IRX(fileXio) IRX(usbd) IRX(bdm) IRX(bdmfs_fatfs) IRX(usbmass_bd) IRX(poweroff) IRX(audsrv)

static void load_irx(unsigned char *buf, unsigned int size) { int ret = 0; SifExecModuleBuffer(buf, size, 0, NULL, &ret); }
static int aud_loaded;   // audsrv carregou de verdade (sem ele, audsrv_init trava para sempre)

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
    load_irx(poweroff_irx, size_poweroff_irx);
    poweroffInit();
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    SifLoadModule("rom0:MCMAN", 0, NULL);
    SifLoadModule("rom0:MCSERV", 0, NULL);
#ifndef DEMO
    {   // som: LIBSD da ROM primeiro, depois o audsrv (ele depende do LIBSD)
        int r1 = SifLoadModule("rom0:LIBSD", 0, NULL), r2 = 0;
        int id = r1 >= 0 ? SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, &r2) : -1;
        aud_loaded = r1 >= 0 && id >= 0 && (r2 & 3) != 1;
    }
    load_irx(usbd_irx, size_usbd_irx);
    load_irx(bdm_irx, size_bdm_irx);
    load_irx(bdmfs_fatfs_irx, size_bdmfs_fatfs_irx);
    load_irx(usbmass_bd_irx, size_usbmass_bd_irx);
#endif
}

// ---------------------------------------------------------------- arquivos
static int file_exists(const char *p) { int fd = fileXioOpen(p, 1); if (fd < 0) return 0; fileXioClose(fd); return 1; }
static void write_file(const char *p, const char *s, int append) {
    int fd = fileXioOpen(p, 0x0002 | 0x0200 | (append ? 0x0100 : 0x0400));
    if (fd >= 0) { fileXioWrite(fd, (void *)s, strlen(s)); fileXioClose(fd); }
}
static int read_file(const char *p, char *buf, int max) {
    int fd = fileXioOpen(p, 1); if (fd < 0) return -1;
    int n = fileXioRead(fd, buf, max - 1); fileXioClose(fd);
    if (n < 0) n = 0; buf[n] = 0; return n;
}
static void nlog(const char *m) {
    char line[220]; snprintf(line, sizeof line, "{\"l\":\"info\",\"m\":\"nativo " VERSION ": %s\",\"d\":null}\n", m);
    write_file(APPDIR "pending_logs.txt", line, 1);
}

// capas e prints melhorados pela IA (Real-ESRGAN, no GitHub): o console baixa sozinho uma vez
#define ART_VER "ps3c"   // 3.8: capa do Bomba Patch 2026 enviada pelo dono   // 3.0: capas, miniaturas e prints no formato do PS2 (.psz). 3.1: prints com pontilhado
#define ART_MARK APPDIR "art_ver.txt"
static volatile int art_auto, art_req;   // art_req: 3.1, pedido pelo Ajustes
#define MUS_VER "m2"   // trocar quando o pacote de musicas mudar: o PS2 baixa de novo uma vez
#define MUS_MARK APPDIR "musica_ver.txt"
static volatile int mus_auto;
#define OPL_VER "o1"   // 3.7: OPL oficial (para abrir os jogos com volta); trocar quando o pacote mudar
#define OPL_MARK APPDIR "opl_ver.txt"
static volatile int opl_auto, vf_req;   // vf_req: "Verificar arquivos" (Ajustes)
#ifdef DEMO
static char wx_txt[8] = "29";
#else
static char wx_txt[8];   // 3.7: temperatura de agora (wttr.in pelo IP da casa)
#endif
static char diag_buf[1600]; static volatile int diag_req, diag_done;   // 3.1: "Enviar diagnostico" (Ajustes)
static unsigned vram_free_kb;   // 3.1: memoria de video que sobra para as imagens
#include "net.h"

// ---------------------------------------------------------------- configuracao (video)
static int cfg_video, cfg_pending, cfg_prev;
#define MC_CFG "mc0:/PS2CONSOLE/native.cfg"   // copia no memory card: le na hora, sem esperar o pendrive
static int cfg_read(const char *path) {
    char b[128];
    if (read_file(path, b, sizeof b) <= 0) return 0;
    return sscanf(b, "video=%d pending=%d prev=%d", &cfg_video, &cfg_pending, &cfg_prev) >= 1;
}
static void cfg_load(void) {
    cfg_video = cfg_pending = cfg_prev = 0;
    cfg_read(APPDIR "native.cfg");
}
static void cfg_save(void) {
    char b[64]; snprintf(b, sizeof b, "video=%d pending=%d prev=%d\n", cfg_video, cfg_pending, cfg_prev);
    write_file(APPDIR "native.cfg", b, 0);
    if (file_exists("mc0:/PS2CONSOLE/athena.elf")) write_file(MC_CFG, b, 0);
}

// ---------------------------------------------------------------- video
static GSGLOBAL *gs;
static int hd;                 // 1 = 1080i (hires)
static float CW, CH, SX, SY;   // tamanho da tela "logica" e escala para pixels
static GSTEXTURE tex_s, tex_l, tex_ico, tex_hg, tex_vg, tex_sh, tex_bm, tex_pg;   // hg/vg: degrades suaves (sem faixas, sem linhas)
#define RGBA(r, g, b, a) GS_SETREG_RGBAQ((r) >> 1, (g) >> 1, (b) >> 1, (a), 0x00)   // tudo e desenhado com textura: 128 = cor cheia

static void alpha_tex32(GSTEXTURE *t, const unsigned char *alpha, int w, int h, int linear) {
    u32 *px = memalign(128, w * h * 4);
    for (int i = 0; i < w * h; i++) px[i] = 0x00FFFFFF | ((u32)((alpha[i] + 1) >> 1) << 24);
    memset(t, 0, sizeof(*t));
    t->Width = w; t->Height = h; t->PSM = GS_PSM_CT32; t->Mem = px;
    t->Filter = linear ? GS_FILTER_LINEAR : GS_FILTER_NEAREST;
    t->Delayed = 1;
}
// 8 bits com paleta (letras grandes do 1080i: ocupam 1/4 da memoria de video)
static void alpha_tex8(GSTEXTURE *t, const unsigned char *alpha, int w, int h) {
    u8 *px = memalign(128, w * h);
    memcpy(px, alpha, w * h);
    u32 *clut = memalign(128, 256 * 4);
    for (int i = 0; i < 256; i++) {
        int j = (i & 0xE7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1);   // ordem da paleta no GS (CSM1)
        clut[j] = 0x00FFFFFF | ((u32)((i + 1) >> 1) << 24);
    }
    memset(t, 0, sizeof(*t));
    t->Width = w; t->Height = h; t->PSM = GS_PSM_T8; t->Mem = (u32 *)px;
    t->Clut = clut; t->ClutPSM = GS_PSM_CT32; t->ClutStorageMode = GS_CLUT_STORAGE_CSM1;
    t->Filter = GS_FILTER_LINEAR;
    t->Delayed = 1;
}

static void video_init(void) {
    gs = gsKit_init_global();
    if (hd) {
        gs->Mode = GS_MODE_DTV_1080I; gs->Interlace = GS_INTERLACED; gs->Field = GS_FRAME;
        gs->Width = 1920; gs->Height = 540;
        gs->PSM = GS_PSM_CT16S; gs->PSMZ = GS_PSMZ_16S; gs->Dithering = GS_SETTING_OFF;   // 0.9: o pontilhado do 16 bits aparecia como quadradinhos na TV
        CW = 854; CH = 480;
    } else {
        gs->PSM = GS_PSM_CT32; gs->PSMZ = GS_PSMZ_16S;
        CW = 640; CH = 448;
    }
    SX = gs->Width / CW; SY = gs->Height / CH;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->PrimAlphaEnable = GS_SETTING_ON;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    if (hd) gsKit_hires_init_screen(gs, 3);
    else { gsKit_init_screen(gs); gsKit_mode_switch(gs, GS_ONESHOT); }
    gsKit_TexManager_init(gs);
    vram_free_kb = (4u * 1024 * 1024 - gs->CurrentPointer) / 1024;   // 3.1: o que sobra para as imagens (painel)
    gsKit_set_clamp(gs, GS_CMODE_CLAMP);
    gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);
    gsKit_set_test(gs, GS_ZTEST_OFF);
    if (hd) { alpha_tex8(&tex_s, fhs_alpha, FHS_W, FHS_H); alpha_tex8(&tex_l, fhl_alpha, FHL_W, FHL_H); }
    else { alpha_tex8(&tex_s, fnt_s_alpha, FNT_S_W, FNT_S_H); alpha_tex8(&tex_l, fnt_l_alpha, FNT_L_W, FNT_L_H); }   // 2.9: 8 bits (antes 32): sobra memoria de video
    alpha_tex32(&tex_ico, ico_alpha, ICO_W, ICO_H, 1);
    {   // degrade de 64 passos: esticado com filtro linear fica liso (as faixas sobrepostas faziam linhas na TV)
        static unsigned char h[64 * 8], v[8 * 64];
        for (int y = 0; y < 8; y++) for (int x = 0; x < 64; x++) h[y * 64 + x] = (unsigned char)(255 - x * 255 / 63);
        for (int y = 0; y < 64; y++) for (int x = 0; x < 8; x++) v[y * 8 + x] = (unsigned char)(y * 255 / 63);
        alpha_tex32(&tex_hg, h, 64, 8, 1);
        static unsigned char sh[128 * 128];   // reflexo: faixa diagonal (x+y = 128) bem suave
        for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
            float d = (x + y - 128) / 10.0f; float a = expf(-d * d) * 230 + expf(-d * d / 16) * 55;
            sh[y * 128 + x] = a > 255 ? 255 : (int)a;
        }
        alpha_tex32(&tex_sh, sh, 128, 128, 1);
        static unsigned char bm[128 * 128];   // feixe: faixa horizontal suave no meio (y = 64)
        for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
            float d = (y - 64) / 11.0f; float a = expf(-d * d) * 210 + expf(-d * d / 6) * 60;
            bm[y * 128 + x] = a > 255 ? 255 : (int)a;
        }
        alpha_tex32(&tex_bm, bm, 128, 128, 1);
        static unsigned char pg[128 * 128];   // brilho do aperto: luz suave que preenche a capa, mais forte embaixo a esquerda
        for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
            float dx = (x - 50) / 128.0f, dy = (y - 80) / 128.0f, d2 = dx * dx + dy * dy;
            float a = 150 + 105 * expf(-d2 * 5.0f);
            pg[y * 128 + x] = a > 255 ? 255 : (int)a;
        }
        alpha_tex32(&tex_pg, pg, 128, 128, 1);
        alpha_tex32(&tex_vg, v, 8, 64, 1);
    }
}

// 3.0: relogio do processador (294,912 MHz) e o "sinal" que a tela da ao despachante a cada quadro
static inline u32 ticks(void) { u32 c; __asm__ volatile("mfc0 %0, $9" : "=r"(c)); return c; }
#define TPMS 294912u
static int wk_go = -1; static volatile u32 wk_deadline; static u32 fr_start;
static GSTEXTURE *pm_seen[64]; static int pm_seen_n;
// o desenho do quadro ja foi entregue: o despachante pode usar o processador ate ~15 ms depois do inicio do quadro
// (a tela so esperaria a TV nesse tempo). Se a tela ja passou disso, ele ganha 1 ms.
static void wk_kick(void) {
    if (wk_go < 0) return;
    u32 now = ticks(), dl = fr_start + 12 * TPMS;   // 3.1: 12 ms (antes 15): sobra folga ate a TV trocar o quadro
    if ((int)(dl - now) < (int)TPMS) dl = now + TPMS;
    wk_deadline = dl; SignalSema(wk_go);
}
static volatile u32 vb_n;   // quantas vezes a TV trocou de quadro (para animar por tempo e contar quadros perdidos)
static int vb_handler(int cause) { (void)cause; vb_n++; ExitHandler(); return 0; }
// 3.1: medidor (painel de desempenho): quanto do tempo o processador gasta montando o quadro (cpu),
// quanto a parte grafica leva para desenhar e receber as imagens (gs) e quanto o leitor do pendrive fica ocupado
static u32 pm_cpu, pm_gs, pm_t0, pm_tex, pm_texmax; static volatile u32 pm_wk;
static int pm_cpu_pct, pm_gs_pct = -1, pm_wk_pct; static unsigned pm_tex_kb;
static int bright_mode, dim_ready; static void dim_draw(void);   // 3.10: brilho da interface
static void present(void) {
    if (dim_ready) dim_draw();
    u32 a = ticks(); pm_cpu += a - fr_start;
    if (hd) { wk_kick(); gsKit_hires_sync(gs); gsKit_hires_flip(gs); }
    else { gsKit_queue_exec(gs); pm_gs += ticks() - a; wk_kick(); gsKit_sync_flip(gs); }
    gsKit_TexManager_nextFrame(gs);
    fr_start = ticks();
    if (pm_tex > pm_texmax) pm_texmax = pm_tex;
    pm_tex = 0; pm_seen_n = 0;
    u32 el = fr_start - pm_t0;
    if (el >= 500 * TPMS) {   // a cada meio segundo
        if (pm_t0) { pm_cpu_pct = (int)((u64)pm_cpu * 100 / el); pm_gs_pct = hd ? -1 : (int)((u64)pm_gs * 100 / el); pm_wk_pct = (int)((u64)pm_wk * 100 / el); pm_tex_kb = pm_texmax / 1024; }
        pm_cpu = pm_gs = 0; pm_wk = 0; pm_texmax = 0; pm_t0 = fr_start;
    }
}

// desenho em coordenadas logicas (CW x CH)
static unsigned anim_t;
static u32 fdt = 1, fr_lost;   // 3.0: quadros da TV desde o ultimo desenho (1 = normal)
static float ease(float k) { float r = 1 - k, p = r; for (u32 i = 1; i < fdt; i++) p *= r; return 1 - p; }
// 3.0: modo leve (sem o contorno girando e sem a capa "respirando"), painel de desempenho e vibracao ao abrir jogo
static int lite_f = -1, perf_on, rum_off = -1, rum_n;
// 3.7: app Musica: toca as trilhas que o PS2 Console ja tem (musica/*.pcm) uma depois da outra, em qualquer aba
static int mp_on, mp_i, mp_n, mp_seen; static char mp_ids[40][16], mp_names[40][48]; static volatile int mus_loops;
static void mp_scan(void) {
#ifdef DEMO
    {   // 3.8: so para a foto do emulador: lista de musicas de exemplo
        const char *d[] = {"Cha-La Head-Cha-La (Dragon Ball Z)", "Tekken 5: tema da tela inicial", "God of War II: tema principal", "Gran Turismo 4: menu", "Shadow of the Colossus: o despertar"};
        for (mp_n = 0; mp_n < 5; mp_n++) { snprintf(mp_ids[mp_n], 16, "m%d", mp_n); snprintf(mp_names[mp_n], 48, "%s", d[mp_n]); }
        return;
    }
#endif
    mp_n = 0; int fd = fileXioDopen(APPDIR "musica/"); if (fd < 0) return;
    iox_dirent_t e;
    while (fileXioDread(fd, &e) > 0 && mp_n < 40) { int L = strlen(e.name); if (L > 4 && L - 4 < 16 && !strcasecmp(e.name + L - 4, ".pcm")) { memcpy(mp_ids[mp_n], e.name, L - 4); mp_ids[mp_n][L - 4] = 0; mp_n++; } }
    fileXioDclose(fd);
    for (int i = 0; i < mp_n; i++) {   // 3.8: nome de cada musica (1a linha do .txt), para a aba Midia e a Busca
        char f[96], b[64]; snprintf(f, sizeof f, APPDIR "musica/%s.txt", mp_ids[i]);
        if (read_file(f, b, sizeof b) > 0) { b[strcspn(b, "\r\n")] = 0; snprintf(mp_names[i], 48, "%s", b); } else snprintf(mp_names[i], 48, "%s", mp_ids[i]);
    }
}
static int lite_auto;   // 3.7: ligado sozinho quando a memoria aperta (so ate desligar)
static int lite_on(void) { if (lite_f < 0) lite_f = file_exists(APPDIR "modo_leve.txt"); return lite_f || lite_auto; }
// 3.7: acessibilidade (texto_maior.txt, alto_contraste.txt) e perfis (perfil_atual.txt = 1, 2 ou 3)
static int big_f = -1, hc_f = -1;
static int big_on(void) { if (big_f < 0) big_f = file_exists(APPDIR "texto_maior.txt"); return big_f; }
static int hc_on(void) { if (hc_f < 0) hc_f = file_exists(APPDIR "alto_contraste.txt"); return hc_f; }
static float ACC(void) { return big_on() ? 1.12f : 1.0f; }
static int prof_slot = -1;
static const char *pf(const char *base) {   // arquivo do perfil: perfil.txt, perfil2.txt, perfil3.txt...
    static char b[4][64]; static int k; k = (k + 1) & 3;
    if (prof_slot < 0) { char t[8] = ""; prof_slot = read_file(APPDIR "perfil_atual.txt", t, sizeof t) > 0 ? (atoi(t) - 1) % 3 : 0; if (prof_slot < 0) prof_slot = 0; }
    const char *d = strrchr(base, '.');
    if (prof_slot <= 0 || !d) snprintf(b[k], 64, APPDIR "%s", base); else snprintf(b[k], 64, APPDIR "%.*s%d%s", (int)(d - base), base, prof_slot + 1, d);
    return b[k];
}
static int black_f = -1, auto_off = -1;   // 3.4: fundo preto (fundo_preto.txt) e desligar sozinho parado (desligar_sozinho.txt = minutos)
static int black_on(void) { if (black_f < 0) black_f = file_exists(APPDIR "fundo_preto.txt"); return black_f; }
static volatile int pad_lost;   // 3.4: 1 = controle saiu (avisar), 2 = avisado, 3 = voltou (avisar)
static float DX;   // deslocamento horizontal do conteudo (animacao de troca de aba)
static void tbind(GSTEXTURE *t) {   // 3.1: conta quanta memoria de video as imagens deste quadro pedem
    gsKit_TexManager_bind(gs, t);
    if (!perf_on) return;
    for (int i = 0; i < pm_seen_n; i++) if (pm_seen[i] == t) return;
    if (pm_seen_n < 64) pm_seen[pm_seen_n++] = t;
    pm_tex += gsKit_texture_size(t->Width, t->Height, t->PSM) + (t->Clut ? 1024 : 0);
}
static void tex_part(GSTEXTURE *t, float x, float y, float w, float h, float u, float v, float uw, float vh, u64 c) {
    x += DX;
    tbind(t);
    gsKit_prim_sprite_texture(gs, t, x * SX, y * SY, u, v, (x + w) * SX, (y + h) * SY, u + uw, v + vh, 2, c);
}
// imagem recortada com cantos arredondados de verdade: um leque de triangulos (sem pontas saindo)
static void tex_rrect(GSTEXTURE *t, float x, float y, float w, float h, float r, float u0, float v0, float uw, float vh, u64 c) {
    float px[32], py[32]; int n = 0;
    x += DX;
    const float cx[4] = {x + w - r, x + r, x + r, x + w - r}, cy[4] = {y + r, y + r, y + h - r, y + h - r};
    for (int k = 0; k < 4; k++) for (int j = 0; j <= 6; j++) {
        float a = (k * 90 + j * 15) * 0.0174533f;
        px[n] = cx[k] + cosf(a) * r; py[n] = cy[k] - sinf(a) * r; n++;
    }
    tbind(t);
    float mx = x + w / 2, my = y + h / 2, mu = u0 + uw / 2, mv = v0 + vh / 2;
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        float ui = u0 + (px[i] - x) / w * uw, vi = v0 + (py[i] - y) / h * vh, uj = u0 + (px[j] - x) / w * uw, vj = v0 + (py[j] - y) / h * vh;
        gsKit_prim_triangle_texture(gs, t, mx * SX, my * SY, mu, mv, px[i] * SX, py[i] * SY, ui, vi, px[j] * SX, py[j] * SY, uj, vj, 2, c);
    }
}
// retangulo: usa o miolo (opaco) do circulo do atlas, assim tudo passa pelo mesmo caminho de cor
static void rect(float x, float y, float w, float h, u64 c) { tex_part(&tex_ico, x, y, w, h, 60, 60, 8, 8, c); }
// circulo perfeito (com borda suave) a partir do circulo de 128 do atlas
static int clock_min = -1;
static void dim_draw(void) {   // 0 automatico (22h as 6h mais escuro), 1 100%, 2 80%, 3 60%
    int a = bright_mode == 2 ? 0x1a : bright_mode == 3 ? 0x33 : (bright_mode == 0 && clock_min >= 0 && (clock_min >= 22 * 60 || clock_min < 6 * 60)) ? 0x22 : 0;
    if (a) rect(0, 0, CW, CH, RGBA(0, 0, 0, a));
}
static void circle(float cx, float cy, float r, u64 c) { tex_part(&tex_ico, cx - r, cy - r, 2 * r, 2 * r, 0, 0, 128, 128, c); }
// pilula perfeita: pontas sao meios circulos exatos (raio = metade da altura)
static void pill(float x, float y, float w, float h, u64 c) {
    float r = h / 2;
    tex_part(&tex_ico, x, y, r, h, 0, 0, 64, 128, c);
    tex_part(&tex_ico, x + w - r, y, r, h, 64, 0, 64, 128, c);
    rect(x + r, y, w - 2 * r, h, c);
}
// retangulo arredondado: cantos de circulo de verdade (4 quartos) + 3 retangulos
static void rrect(float x, float y, float w, float h, float r, u64 c) {
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    tex_part(&tex_ico, x, y, r, r, 0, 0, 64, 64, c);
    tex_part(&tex_ico, x + w - r, y, r, r, 64, 0, 64, 64, c);
    tex_part(&tex_ico, x, y + h - r, r, r, 0, 64, 64, 64, c);
    tex_part(&tex_ico, x + w - r, y + h - r, r, r, 64, 64, 64, 64, c);
    rect(x + r, y, w - 2 * r, h, c);
    rect(x, y + r, r, h - 2 * r, c);
    rect(x + w - r, y + r, r, h - 2 * r, c);
}

// texto: tamanho 0 (pequeno) ou 1 (grande); atlas certo para cada resolucao (sempre nitido)
typedef const short glyph_t[6];
static glyph_t *glyphs(int big) { return hd ? (big ? fhl_glyph : fhs_glyph) : (big ? fnt_l_glyph : fnt_s_glyph); }
// as letras foram geradas na escala B (1 no 480i, 2,25 no 1080i): desenha em X e em Y na escala da tela
// (antes saiam com o dobro da altura: cada linha do PS2 aparece 2 vezes na TV)
static float FB(void) { return hd ? 2.25f : 1.0f; }
static int intro_fade = 24;   // o menu surge saindo do escuro
static float TS = 1;   // escala do texto (as dicas de baixo usam menor)
static float text_w(const char *s, int big) {
    glyph_t *g = glyphs(big);
    int w = 0;
    for (; *s; s++) { int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?'; w += g[c - 32][4]; }
    return w * TS / FB() * ACC();
}
static float line_h(int big) { return (hd ? (big ? FHL_LINE : FHS_LINE) : (big ? FNT_L_LINE : FNT_S_LINE)) * TS / FB() * ACC(); }
// 2.9: cor do tema (tema.txt): contorno da capa (degrade girando) e o tom de todas as letras
#define NTHEME 7
static int theme = -1;
static const char *THEME_NAME[NTHEME] = {"Branco", "Azul", "Vermelho", "Verde", "Roxo", "Dourado", "Rosa"};
static const u8 THEME_D[NTHEME][3] = {{120, 124, 140}, {20, 60, 175}, {150, 18, 30}, {18, 120, 60}, {88, 30, 165}, {165, 105, 10}, {170, 35, 110}};   // tom escuro
static const u8 THEME_L[NTHEME][3] = {{255, 255, 255}, {120, 195, 255}, {255, 115, 110}, {125, 240, 165}, {200, 145, 255}, {255, 215, 100}, {255, 150, 210}};   // tom claro
static u64 theme_col(u64 col) {   // letra clara pega um pouco da cor do tema; letra cinza-azulada pega mais; letra escura fica igual
    if (theme <= 0) return col;
    int r = (col & 0x7F) << 1, g = ((col >> 8) & 0x7F) << 1, b = ((col >> 16) & 0x7F) << 1, a = (col >> 24) & 0xFF;
    float k = (r >= 200 && g >= 200 && b >= 200) ? 0.30f : (b >= 140 && r >= 90 && r < b) ? 0.55f : 0;
    if (k == 0) return col;
    const u8 *L = THEME_L[theme];
    return RGBA((int)(r + (L[0] - r) * k), (int)(g + (L[1] - g) * k), (int)(b + (L[2] - b) * k), a);
}
static void text(float x, float y, const char *s, int big, u64 col) {
    col = theme_col(col);
    if (hc_on()) {   // 3.7: alto contraste: letra clara vira branca, escura vira preta
        int r = col & 0xff, g8 = (col >> 8) & 0xff, b8 = (col >> 16) & 0xff, a = (col >> 24) & 0xff;
        col = (r + g8 + b8) / 3 >= 0x30 ? GS_SETREG_RGBAQ(0x80, 0x80, 0x80, a, 0) : GS_SETREG_RGBAQ(0, 0, 0, a, 0);
    }
    glyph_t *g = glyphs(big);
    GSTEXTURE *t = big ? &tex_l : &tex_s;
    tbind(t);
    float kx = SX * TS / FB() * ACC(), ky = SY * TS / FB() * ACC();
    float px = (int)((x + DX) * SX), py = (int)(y * SY);
    for (; *s; s++) {
        int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?';
        const short *q = g[c - 32];
        if (c != ' ') {
            float gx = (int)(px + q[5] * kx);
            gsKit_prim_sprite_texture(gs, t, gx, py, q[0], q[1], gx + q[2] * kx, py + q[3] * ky, q[0] + q[2], q[1] + q[3], 2, col);
        }
        px += q[4] * kx;
    }
}
static void text_r(float rx, float y, const char *s, int big, u64 col) { text(rx - text_w(s, big), y, s, big, col); }
static void text_c(float cx, float y, const char *s, int big, u64 col) { text(cx - text_w(s, big) / 2, y, s, big, col); }
static void fit(char *dst, const char *src, float max, int big) {
    snprintf(dst, 128, "%s", src);   // dst precisa de 132 bytes (sem preencher o resto com zeros)
    if (text_w(dst, big) <= max) return;
    int n = strlen(dst);
    while (n > 0) { dst[--n] = 0; char tmp[132]; snprintf(tmp, sizeof tmp, "%s...", dst); if (text_w(tmp, big) <= max) { strcpy(dst, tmp); return; } }
}

// icones dos botoes (desenhados por nos, no formato e cores do controle)
enum { B_CROSS, B_TRI, B_CIRCLE, B_SQUARE };
static float btn(float x, float cy, int b, const char *label) {
    float r = 14 * TS;
    circle(x + r, cy, r, RGBA(200, 200, 205, 0x80));
    circle(x + r, cy, r - 1.5f, RGBA(16, 16, 18, 0x80));
    static const float uv[4][2] = {{128, 0}, {192, 0}, {128, 64}, {192, 64}};
    static const u8 cc[4][3] = {{120, 170, 255}, {60, 210, 150}, {255, 80, 80}, {240, 120, 190}};   // X azul, triangulo verde, bola vermelha, quadrado rosa
    float k = 2 * TS;
    tex_part(&tex_ico, x + k, cy - r + k, 2 * r - 2 * k, 2 * r - 2 * k, uv[b][0], uv[b][1], 64, 64, RGBA(cc[b][0], cc[b][1], cc[b][2], 0x80));
    text(x + 2 * r + 7, cy - line_h(0) / 2, label, 0, RGBA(235, 240, 255, 0x80));
    return x + 2 * r + 7 + text_w(label, 0) + 22 * TS;
}
static float shoulder(float x, float cy, const char *k) {
    float w = 34 * TS, h = 22 * TS;
    rrect(x, cy - h / 2, w, h, 7 * TS, RGBA(200, 200, 205, 0x80));
    rrect(x + 1.5f, cy - h / 2 + 1.5f, w - 3, h - 3, 6 * TS, RGBA(16, 16, 18, 0x80));
    text_c(x + w / 2, cy - line_h(0) / 2, k, 0, RGBA(255, 255, 255, 0x80));
    return x + w + 5;
}

// ---------------------------------------------------------------- jogos e apps
#define MAXG 300
typedef struct { char title[96]; char file[160]; char arg[200]; char folder[12]; char id[16]; int idTried; float gb; u8 r, g, b; char ini[3]; GSTEXTURE thumb; int thumbState; int gsm; int noCover; int fav, hid; int rec, gc; int nota; int crit, critv; long played; int neu; } Game;
static Game games[MAXG]; static int ngames;
static volatile int disc_state;   // 3.2: disco na bandeja. 0 nenhum, 1 novo (a tela avisa), 2 ja avisado
static char disc_boot[64], disc_id[16], disc_test[24];
static void colorize(Game *g);
static int is_disc(const Game *g) { return !strcmp(g->folder, "DISCO"); }
static volatile int disc_nav;   // 3.4: disco que so o navegador do PS2 abre (copia, PS1): 1 = PS2/desconhecido, 2 = PS1
static void disc_add(void) {   // 3.3: o jogo do disco entra como 1o da lista (capa pelo ID, selinho de disco)
    if (!disc_boot[0] || ngames >= MAXG) return;   // 3.5: copia que o leitor nao le nao entra na lista (so o aviso)
    char t[96]; snprintf(t, sizeof t, "%s", disc_nav ? (disc_nav == 2 ? "Disco de PS1" : "Disco na bandeja") : disc_id);
    if (disc_id[0]) for (int i = 0; i < ngames; i++) if (!strcasecmp(games[i].id, disc_id)) { snprintf(t, sizeof t, "%s", games[i].title); break; }   // 3.4.1: sem ID pegava o nome do 1o jogo sem ID
    memmove(&games[1], &games[0], ngames * sizeof(Game)); ngames++;
    Game *g = &games[0]; memset(g, 0, sizeof *g);
    snprintf(g->title, sizeof g->title, "%s", t); strcpy(g->folder, "DISCO"); strcpy(g->arg, "disco");
    snprintf(g->id, sizeof g->id, "%s", disc_id); g->idTried = 1; colorize(g);
}
typedef struct { char title[64]; char path[200]; } App;
static App apps[64]; static int napps;

static void colorize(Game *g) {
    unsigned h = 5381; for (const char *p = g->title; *p; p++) h = h * 33 + (unsigned char)*p;
    static const u8 pal[8][3] = {{120, 40, 36}, {78, 44, 104}, {30, 82, 72}, {112, 66, 26}, {40, 54, 110}, {100, 34, 60}, {28, 72, 110}, {96, 78, 24}};
    const u8 *c = pal[h % 8]; g->r = c[0]; g->g = c[1]; g->b = c[2];
    int n = 0; g->ini[0] = g->ini[1] = g->ini[2] = 0;
    for (const char *p = g->title; *p && n < 2; p++)
        if (isalnum((unsigned char)*p) && (p == g->title || p[-1] == ' ')) g->ini[n++] = toupper((unsigned char)*p);
    if (!n) g->ini[0] = '?';
}
static int has_suffix(const char *s, const char *suf) { int a = strlen(s), b = strlen(suf); return a >= b && !strcasecmp(s + a - b, suf); }
static int is_id(const char *p) {   // SLUS_123.45
    for (int i = 0; i < 4; i++) if (!isupper((unsigned char)p[i])) return 0;
    if (p[4] != '_' && p[4] != '-') return 0;
    for (int i = 5; i < 8; i++) if (!isdigit((unsigned char)p[i])) return 0;
    return p[8] == '.' && isdigit((unsigned char)p[9]) && isdigit((unsigned char)p[10]);
}

static void scan_folder(const char *dir) {
    char path[160]; snprintf(path, sizeof path, "mass0:/%s/", dir);
    int fd = fileXioDopen(path);
    if (fd < 0) return;
    iox_dirent_t e;
    while (fileXioDread(fd, &e) > 0 && ngames < MAXG) {
        if (!(e.stat.mode & FIO_S_IFREG)) continue;
        if (!has_suffix(e.name, ".iso") && !has_suffix(e.name, ".zso")) continue;
        Game *g = &games[ngames++];
        memset(g, 0, sizeof *g);
        char base[96]; strncpy(base, e.name, 95); base[95] = 0;
        char *dot = strrchr(base, '.'); if (dot) *dot = 0;
        const char *t = base;
        if (strlen(base) > 12 && is_id(base) && base[11] == '.') { memcpy(g->id, base, 11); g->id[4] = '_'; g->idTried = 1; t = base + 12; }
        strncpy(g->title, t, 95);
        for (char *p = g->title; *p; p++) if (*p == '_') *p = ' ';
        snprintf(g->file, sizeof g->file, "%s%s", path, e.name);
        snprintf(g->arg, sizeof g->arg, "-dvd=mass0:%s/%s", dir, e.name);
        strncpy(g->folder, strrchr(dir, '/') ? strrchr(dir, '/') + 1 : dir, 11);
        g->gb = ((double)e.stat.hisize * 4294967296.0 + e.stat.size) / 1073741824.0;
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
        if (!strcasecmp(e.name, "PS2Console") || !strcasecmp(e.name, "neutrino") || !strcasecmp(e.name, "AthenaTeste")) continue;   // 3.9: Athena teste fora da lista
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
    // programas do memory card (o wLaunchELF do R2, OPL, configurador do FreeMcBoot)
    static const char *MC[][2] = {{"wLaunchELF", "mc0:/BOOT/BOOT.ELF"}, {"Open PS2 Loader (memory card)", "mc0:/OPL/OPNPS2LD.ELF"},
        {"Open PS2 Loader (memory card)", "mc0:/APPS/OPNPS2LD.ELF"}, {"Configurar o FreeMcBoot", "mc0:/SYS-CONF/FMCB_CFG.ELF"}};
    for (int i = 0; i < 4 && napps < 64; i++) {
        if (i == 2 && napps && !strcmp(apps[napps - 1].title, MC[1][0])) continue;
        if (!file_exists(MC[i][1])) continue;
        App *a = &apps[napps++];
        snprintf(a->title, sizeof a->title, "%s", MC[i][0]); snprintf(a->path, sizeof a->path, "%s", MC[i][1]);
    }
    // nomes bonitos para as pastas conhecidas
    for (int i = 0; i < napps; i++) {
        if (!strcasecmp(apps[i].title, "OPL")) strcpy(apps[i].title, "Open PS2 Loader");
        else if (!strcasecmp(apps[i].title, "WLE")) strcpy(apps[i].title, "wLaunchELF (pendrive)");
        else if (!strcasecmp(apps[i].title, "FMCB")) strcpy(apps[i].title, "Instalar o FreeMcBoot");
        else if (!strcasecmp(apps[i].title, "AthenaTeste")) strcpy(apps[i].title, "Athena (teste)");
    }
}

// codigo do jogo dentro do ISO (para achar a capa): procura "SLUS_123.45" no diretorio raiz
static void iso_id(const char *file, char *id) {   // 3.0: sem memoria compartilhada (a tela e o despachante usam)
    if (!has_suffix(file, ".iso")) return;
    int fd = fileXioOpen(file, 1); if (fd < 0) return;
    u8 *buf = memalign(64, 8192); if (!buf) { fileXioClose(fd); return; }
    if (fileXioLseek(fd, 0x8000, 0) == 0x8000 && fileXioRead(fd, buf, 2048) == 2048 && !memcmp(buf + 1, "CD001", 5)) {
        u32 lba = buf[158] | (buf[159] << 8) | (buf[160] << 16) | (buf[161] << 24);
        u32 len = buf[166] | (buf[167] << 8) | (buf[168] << 16) | (buf[169] << 24);
        if (len > 0 && len <= 8192 && fileXioLseek(fd, lba * 2048, 0) == (int)(lba * 2048) && fileXioRead(fd, buf, len) == (int)len)
            for (u32 i = 0; i + 11 <= len; i++) if (is_id((char *)buf + i)) { memcpy(id, buf + i, 11); id[4] = '_'; id[11] = 0; break; }
    }
    fileXioClose(fd); free(buf);
}
static void read_iso_id(Game *g) { g->idTried = 1; iso_id(g->file, g->id); }

static int wait_usb(void) {
    for (int i = 0; i < 100; i++) {   // ate 5 s esperando o pendrive aparecer
        int fd = fileXioDopen("mass0:/");
        if (fd >= 0) { fileXioDclose(fd); usleep(300 * 1000); return 1; }
        usleep(50 * 1000);
    }
    return 0;
}

static const char *base_name(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static void gsm_load(void) {
    static char b[4096]; if (read_file(GSM_FILE, b, sizeof b) <= 0) return;
    for (int i = 0; i < ngames; i++) {
        const char *n = base_name(games[i].file); games[i].gsm = 0;
        for (char *l = b; l && *l; ) {
            char *nl = strchr(l, '\n'); int m = 0; char nm[160] = "";
            if (sscanf(l, "%d %159[^\r\n]", &m, nm) == 2 && !strcmp(nm, n)) games[i].gsm = m % 5;
            l = nl ? nl + 1 : NULL;
        }
    }
}
static void gsm_save(void) {
    static char b[4096]; int n = 0; b[0] = 0;
    for (int i = 0; i < ngames && n < 3900; i++) if (games[i].gsm) n += snprintf(b + n, sizeof b - n, "%d %s\n", games[i].gsm, base_name(games[i].file));
    write_file(GSM_FILE, b, 0);
}
// 2.7: favoritos e jogos escondidos, um nome de arquivo por linha (como o gsm.txt)
#define FAV_FILE APPDIR "jogos_favoritos.txt"
#define HID_FILE APPDIR "jogos_escondidos.txt"
static int show_hidden = -1, nhidden;
static int list_has(const char *b, const char *n) {
    for (const char *l = b; l && *l; ) {
        const char *nl = strchr(l, '\n'); int len = nl ? (int)(nl - l) : (int)strlen(l);
        while (len > 0 && (l[len - 1] == '\r' || l[len - 1] == ' ')) len--;
        if (len == (int)strlen(n) && !strncmp(l, n, len)) return 1;
        l = nl ? nl + 1 : NULL;
    }
    return 0;
}
static void list_set(const char *path, const char *n, int on) {   // tira o nome da lista e poe de novo se on
    static char b[4096], o[4200]; int m = 0; b[0] = 0; if (read_file(path, b, sizeof b) < 0) b[0] = 0;
    for (char *l = b; l && *l; ) {
        char *nl = strchr(l, '\n'); if (nl) *nl = 0;
        char *e = l + strlen(l); while (e > l && (e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
        if (*l && strcmp(l, n) && m < 4000) m += snprintf(o + m, sizeof o - m, "%s\n", l);
        l = nl ? nl + 1 : NULL;
    }
    if (on && m < 4000) m += snprintf(o + m, sizeof o - m, "%s\n", n);
    o[m] = 0; write_file(path, o, 0);
}
// 2.8: ordem dos jogos (0 nome, 1 tamanho, 2 ultimos jogados), nomes trocados, compatibilidade do Neutrino
#define ORD_FILE APPDIR "ordem_jogos.txt"
#define REC_FILE APPDIR "jogos_recentes.txt"
#define REN_FILE APPDIR "jogos_nomes.txt"
#define GC_FILE APPDIR "jogos_compat.txt"
#define NOTA_FILE APPDIR "jogos_nota.txt"   // 3.5: nota de 1 a 5 estrelas
static int sort_mode = -1;
static const char *ORD_NAME[] = {"nome", "tamanho", "ultimos jogados", "nota"};
static const char *GC_ARG[] = {"", "0", "2", "3", "5", "7", "23"};
static const char *GC_NAME[] = {"desligada", "0 (leitura rapida)", "2 (leitura sincrona)", "3 (sem ganchos)", "5 (DVD de 2 camadas)", "7 (corrige buffer)", "2 e 3 juntos"};
#define NGC 7
// 3.7: nota da critica (IGDB, 1 a 100) guardada em notas_criticas.txt; crit_get: 0 = ainda nao tem, -1 = sem nota
#define CRIT_FILE APPDIR "notas_criticas.txt"
static char crit_buf[16384]; static int crit_ver = 1, crit_loaded, crit_seen, crit_asked;
static void crit_load(void) {
#ifdef DEMO
    if (!crit_loaded) { crit_loaded = 1; snprintf(crit_buf, sizeof crit_buf, "SLUS_216.78 93|2007|Acao|1\n"); } return;   // so para a foto do emulador
#endif
    if (!crit_loaded) { crit_loaded = 1; int r = read_file(CRIT_FILE, crit_buf, sizeof crit_buf - 1); crit_buf[r > 0 ? r : 0] = 0; } }
static int crit_get(Game *g) {
    if (!g->id[0]) return 0;
    if (g->critv == crit_ver) return g->crit;
    crit_load();
    int v = 0, n = strlen(g->id);
    for (const char *l = crit_buf; l && *l; ) {
        if (!strncmp(l, g->id, n) && l[n] == ' ') { v = atoi(l + n + 1); if (v < 1 || v > 100) v = -1; break; }
        l = strchr(l, '\n'); if (l) l++;
    }
    g->crit = v; g->critv = crit_ver; return v;
}
static int crit_field(Game *g, int k, char *out, int n) {   // 3.7: ficha "ID nota|ano|genero|jogadores": campo k (1 ano, 2 genero, 3 jogadores)
    out[0] = 0; if (!g->id[0]) return 0; crit_load();
    int L = strlen(g->id);
    for (const char *l = crit_buf; l && *l; ) {
        if (!strncmp(l, g->id, L) && l[L] == ' ') {
            const char *p = l + L + 1;
            for (int i = 0; i < k && p; i++) { p = strpbrk(p, "|\n"); if (p && *p == '|') p++; else p = NULL; }
            if (!p) return 0;
            int m = 0; while (p[m] && p[m] != '|' && p[m] != '\n' && p[m] != '\r' && m < n - 1) { out[m] = p[m]; m++; } out[m] = 0; return m > 0;
        }
        l = strchr(l, '\n'); if (l) l++;
    }
    return 0;
}
static char pasta[24] = "?";   // 3.7: pasta (genero) escolhida em Ajustes; "" = todos
static char gen_list[16][24]; static int ngen;
static int stars_of(Game *g) {   // estrelas cheias: a critica arredondada (87 -> 4), ou a nota dele se nao tem
    int c = crit_get(g); if (c > 0) { int s = (c + 10) / 20; return s < 1 ? 1 : s > 5 ? 5 : s; }
    return g->nota;
}
static int cmp_fav(const void *a, const void *b) {
    const Game *x = a, *y = b;
    if (x->fav != y->fav) return y->fav - x->fav;   // favoritos primeiro
    if (sort_mode == 1 && x->gb != y->gb) return x->gb > y->gb ? -1 : 1;   // maiores primeiro
    if (sort_mode == 2 && x->rec != y->rec) return x->rec - y->rec;       // jogado por ultimo primeiro
    if (sort_mode == 3) { int cx = crit_get((Game *)x), cy = crit_get((Game *)y);   // 3.7: critica primeiro, a dele (x20) se nao tem
        int kx = cx > 0 ? cx : x->nota * 20, ky = cy > 0 ? cy : y->nota * 20; if (kx != ky) return ky - kx; }
    return strcasecmp(x->title, y->title);
}
static void recent_push(const char *n) {   // poe o jogo no topo da lista de recentes (ate 60)
    static char b[4096], o[4200]; int m = 0, k = 0; b[0] = 0; if (read_file(REC_FILE, b, sizeof b) < 0) b[0] = 0;
    m = snprintf(o, sizeof o, "%s\n", n);
    for (char *l = b; l && *l && k < 59; ) {
        char *nl = strchr(l, '\n'); if (nl) *nl = 0;
        char *e = l + strlen(l); while (e > l && (e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
        if (*l && strcmp(l, n) && m < 4000) { m += snprintf(o + m, sizeof o - m, "%s\n", l); k++; }
        l = nl ? nl + 1 : NULL;
    }
    write_file(REC_FILE, o, 0);
}
static int line_val(const char *b, const char *n, char sep, char *out, int max) {   // "<nome><sep><valor>": acha o valor do jogo
    int ln = strlen(n);
    for (const char *l = b; l && *l; ) {
        const char *nl = strchr(l, '\n'); int len = nl ? (int)(nl - l) : (int)strlen(l);
        while (len > 0 && (l[len - 1] == '\r')) len--;
        if (len > ln && l[ln] == sep && !strncmp(l, n, ln)) { int v = len - ln - 1; if (v > max - 1) v = max - 1; memcpy(out, l + ln + 1, v); out[v] = 0; return 1; }
        l = nl ? nl + 1 : NULL;
    }
    return 0;
}
static void line_put(const char *path, const char *n, char sep, const char *val) {   // troca (ou tira, com val vazio) a linha do jogo
    static char b[8192], o[8400]; int m = 0, ln = strlen(n); b[0] = 0; if (read_file(path, b, sizeof b) < 0) b[0] = 0;
    for (char *l = b; l && *l; ) {
        char *nl = strchr(l, '\n'); if (nl) *nl = 0;
        char *e = l + strlen(l); while (e > l && e[-1] == '\r') *--e = 0;
        if (*l && !((int)strlen(l) > ln && l[ln] == sep && !strncmp(l, n, ln)) && m < 8000) m += snprintf(o + m, sizeof o - m, "%s\n", l);
        l = nl ? nl + 1 : NULL;
    }
    if (val && *val && m < 8000) m += snprintf(o + m, sizeof o - m, "%s%c%s\n", n, sep, val);
    o[m] = 0; write_file(path, o, 0);
}
static void marks_apply(void) {
    static char fb[4096], hb[4096], rb[4096], nb[8192], cb[4096], sb[4096], tb[4096], ub[4096]; fb[0] = hb[0] = rb[0] = nb[0] = cb[0] = sb[0] = tb[0] = ub[0] = 0;
    if (read_file(APPDIR "tempo_jogado.txt", tb, sizeof tb) < 0) tb[0] = 0;   // 3.7
    if (read_file(APPDIR "jogos_neutrino.txt", ub, sizeof ub) < 0) ub[0] = 0;
    if (pasta[0] == '?') { if (read_file(APPDIR "pasta.txt", pasta, sizeof pasta) <= 0) pasta[0] = 0; pasta[strcspn(pasta, "\r\n")] = 0; }
    ngen = 0;
    if (read_file(FAV_FILE, fb, sizeof fb) < 0) fb[0] = 0;
    if (read_file(HID_FILE, hb, sizeof hb) < 0) hb[0] = 0;
    if (read_file(REC_FILE, rb, sizeof rb) < 0) rb[0] = 0;
    if (read_file(REN_FILE, nb, sizeof nb) < 0) nb[0] = 0;
    if (read_file(GC_FILE, cb, sizeof cb) < 0) cb[0] = 0;
    if (read_file(NOTA_FILE, sb, sizeof sb) < 0) sb[0] = 0;
    if (show_hidden < 0) show_hidden = file_exists(APPDIR "mostrar_escondidos.txt");
    if (sort_mode < 0) { char o[8] = ""; sort_mode = read_file(ORD_FILE, o, sizeof o) > 0 ? atoi(o) % 4 : 0; }
    int n = 0; nhidden = 0;
    for (int i = 0; i < ngames; i++) {
        Game *g = &games[i]; const char *bn = base_name(g->file);
        g->fav = list_has(fb, bn); g->hid = list_has(hb, bn);
        {   // posicao na lista de recentes (9999 = nunca jogado por aqui)
            g->rec = 9999; int k = 0;
            for (const char *l = rb; l && *l; k++) { const char *nl = strchr(l, '\n'); int len = nl ? (int)(nl - l) : (int)strlen(l); while (len > 0 && l[len - 1] == '\r') len--;
                if (len == (int)strlen(bn) && !strncmp(l, bn, len)) { g->rec = k; break; } l = nl ? nl + 1 : NULL; }
        }
        char v[96]; if (line_val(nb, bn, '|', v, sizeof v) && v[0]) { snprintf(g->title, sizeof g->title, "%s", v); colorize(g); }
        g->gc = line_val(cb, bn, ' ', v, 8) ? atoi(v) % NGC : 0;
        g->nota = line_val(sb, bn, ' ', v, 8) ? atoi(v) % 6 : 0;
        g->played = line_val(tb, bn, ' ', v, 16) ? atol(v) : 0; g->neu = list_has(ub, bn);   // 3.7
        {   // 3.7: pastas = generos dos jogos (da ficha)
            char gn[24]; if (crit_field(g, 2, gn, sizeof gn)) {
                int k = 0; while (k < ngen && strcmp(gen_list[k], gn)) k++;
                if (k == ngen && ngen < 16) snprintf(gen_list[ngen++], 24, "%s", gn);
            }
            if (pasta[0] && strcmp(gn, pasta)) continue;
        }
        if (g->hid) nhidden++;
        if (g->hid && !show_hidden) continue;
        if (n != i) games[n] = *g;
        n++;
    }
    ngames = n;
    qsort(games, ngames, sizeof(Game), cmp_fav);
}
static void scan_all(void) {
    ngames = napps = 0;
#ifdef DEMO
    const char *demo[] = {"Dragon Ball Z Budokai Tenkaichi 3", "Mortal Kombat Shaolin Monks", "Tekken 5", "God of War II",
                          "Gran Turismo 4", "Shadow of the Colossus", "Burnout 3 Takedown"};
    for (int i = 0; i < 7; i++) { Game *g = &games[ngames++]; memset(g, 0, sizeof *g); strcpy(g->title, demo[i]); strcpy(g->arg, "-dvd=demo"); strcpy(g->folder, "DVD"); g->gb = 3.1f + i * 0.4f; g->idTried = 1; strcpy(g->id, "SLUS_216.78"); colorize(g); }
    strcpy(apps[0].title, "OPL"); strcpy(apps[1].title, "WLE"); napps = 2;
    games[5].fav = 1; qsort(games, ngames, sizeof(Game), cmp_fav);   // so para a foto do emulador: um favorito
    strcpy(disc_boot, "cdrom0:\\SLUS_216.78;1"); strcpy(disc_id, "SLUS_216.78"); strcpy(disc_test, "leitura boa"); disc_add();   // 3.3: disco de mentira no emulador
#else
    const char *dirs[] = {"DVD", "CD", "PS2/DVD", "PS2/CD"};
    for (int i = 0; i < 4; i++) scan_folder(dirs[i]);
    qsort(games, ngames, sizeof(Game), cmp_game);
    gsm_load();
    marks_apply();
    scan_apps();
    disc_add();
#endif
}

// ---------------------------------------------------------------- capas
// Abre png/jpg, converte para 32 bits com alfa cheio (0x80) e reduz para no maximo `maxs` de lado.
// (a 0.2-0.4 deixava a capa no formato do arquivo: saia preta)
static int img_load(const char *path, int maxs, GSTEXTURE *t) {
    memset(t, 0, sizeof *t);
    if (!file_exists(path)) return 0;
    t->Delayed = 1;
    int r = has_suffix(path, ".png") ? gsKit_texture_png(gs, t, (char *)path) : gsKit_texture_jpeg(gs, t, (char *)path);
    if (r != 0 || !t->Mem || t->Width <= 0 || t->Height <= 0 || (t->PSM != GS_PSM_CT24 && t->PSM != GS_PSM_CT32)) {
        char m[160]; snprintf(m, sizeof m, "capa falhou %s r=%d psm=%d %dx%d", path, r, t->PSM, t->Width, t->Height); nlog(m);
        if (t->Mem) free(t->Mem); if (t->Clut) free(t->Clut); memset(t, 0, sizeof *t); return 0;
    }
    int bpp = t->PSM == GS_PSM_CT24 ? 3 : 4, w = t->Width, h = t->Height, step = 1;
    while (w / step > maxs || h / step > maxs) step++;
    int nw = w / step, nh = h / step;
    u8 *src = (u8 *)t->Mem, *dst = memalign(128, nw * nh * 4);
    if (!dst) { free(t->Mem); memset(t, 0, sizeof *t); return 0; }
    // 2.9.2: sem divisao por ponto (antes eram 3 divisoes por ponto mesmo sem reduzir: ~70 ms num print, a troca agarrava)
    if (step == 1) {
        int np = w * h; u8 *d = dst;
        for (int k = 0; k < np; k++, src += bpp, d += 4) { d[0] = src[0]; d[1] = src[1]; d[2] = src[2]; d[3] = 0x80; }
        src = (u8 *)t->Mem;
    } else {
        unsigned rc = 65536u / (unsigned)(step * step);
        for (int y = 0; y < nh; y++) for (int x = 0; x < nw; x++) {
            unsigned acc[3] = {0, 0, 0};
            for (int yy = 0; yy < step; yy++) { u8 *p = src + ((y * step + yy) * w + x * step) * bpp;
                for (int xx = 0; xx < step; xx++, p += bpp) { acc[0] += p[0]; acc[1] += p[1]; acc[2] += p[2]; } }
            u8 *d = dst + (y * nw + x) * 4;
            d[0] = (acc[0] * rc + 32768) >> 16; d[1] = (acc[1] * rc + 32768) >> 16; d[2] = (acc[2] * rc + 32768) >> 16; d[3] = 0x80;
        }
    }
    free(t->Mem);
    t->Mem = (u32 *)dst; t->Width = nw; t->Height = nh; t->PSM = GS_PSM_CT32; t->Filter = GS_FILTER_LINEAR; t->Delayed = 1;
    return 1;
}
static void img_free(GSTEXTURE *t) { if (t->Mem) { gsKit_TexManager_free(gs, t); free(t->Mem); if (t->Clut) free(t->Clut); } memset(t, 0, sizeof *t); }
// passa a imagem de uma variavel para outra. A memoria de video e marcada pelo endereco da variavel,
// entao solta o lugar antigo antes: a proxima imagem nao reaproveita um lugar de outro tamanho.
static void tex_move(GSTEXTURE *dst, GSTEXTURE *src) { gsKit_TexManager_free(gs, src); *dst = *src; memset(src, 0, sizeof *src); }
// ---------------------------------------------------------------- perfil: nome e foto
// a foto fica guardada ja pequena (128x128, sem compressao): ao ligar nao precisa abrir jpg/png
// 2.8: 128 px (antes 96) com media de area (antes pegava 1 ponto a cada tantos: serrilhava) e uma copia de 32 px
// para a barra do alto (a imagem grande encolhida para 27 px na tela tremia e borrava)
#define AV_S 128
#define AV_SM 32
#define AV_FILE pf("perfil_foto.raw")
static GSTEXTURE av_tex, av_sm; static int av_ok;
static char prof_name[16] = "Joao";
// 2.9.2: media sem divisao (inverso multiplicado): a divisao do EE e lenta
static u32 inv_tab[64];
static inline u32 avg_px(unsigned r, unsigned g, unsigned b, unsigned c) {
    if (c <= 1) return r | (g << 8) | (b << 16) | 0x80000000u;
    unsigned rc;
    if (c < 64) { if (!inv_tab[c]) inv_tab[c] = 65536u / c; rc = inv_tab[c]; } else rc = 65536u / c;
    return ((r * rc + 32768) >> 16) | (((g * rc + 32768) >> 16) << 8) | (((b * rc + 32768) >> 16) << 16) | 0x80000000u;
}
static u32 *av_shrink(const u32 *src, int sw, int x0, int y0, int side, int n) {   // quadrado side x side -> n x n (media)
    u32 *px = memalign(128, n * n * 4); if (!px) return NULL;
    int lim[257]; if (n > 256) { free(px); return NULL; }   // 3.0: na pilha (a tela e o despachante usam)
    for (int k = 0; k <= n; k++) lim[k] = k * side / n;   // 2.9.2: limites calculados uma vez (antes 4 divisoes por ponto)
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        int ax = x0 + lim[x], bx = x0 + lim[x + 1], ay = y0 + lim[y], by = y0 + lim[y + 1];
        if (bx <= ax) bx = ax + 1; if (by <= ay) by = ay + 1;
        unsigned r = 0, g = 0, b = 0, c = 0;
        for (int yy = ay; yy < by; yy++) for (int xx = ax; xx < bx; xx++) { u32 v = src[yy * sw + xx]; r += v & 255; g += (v >> 8) & 255; b += (v >> 16) & 255; c++; }
        px[y * n + x] = avg_px(r, g, b, c);
    }
    return px;
}
static void av_set(u32 *px, int n) {
    img_free(&av_tex); img_free(&av_sm);
    av_tex.Width = n; av_tex.Height = n; av_tex.PSM = GS_PSM_CT32; av_tex.Mem = px;
    av_tex.Filter = GS_FILTER_LINEAR; av_tex.Delayed = 1; av_ok = 1;
    u32 *sm = av_shrink(px, n, 0, 0, n, AV_SM);
    if (sm) { av_sm.Width = AV_SM; av_sm.Height = AV_SM; av_sm.PSM = GS_PSM_CT32; av_sm.Mem = sm; av_sm.Filter = GS_FILTER_LINEAR; av_sm.Delayed = 1; }
}
// abre a foto de novo com mais detalhe (ate 512 px), recorta o quadrado do meio e guarda como foto do perfil
static int av_from(const char *path, GSTEXTURE *shown) {
    GSTEXTURE t; int own = img_load(path, 512, &t);
    GSTEXTURE *s = own ? &t : shown;
    if (!s->Mem || s->PSM != GS_PSM_CT32 || s->Width < 8 || s->Height < 8) { if (own) img_free(&t); return 0; }
    int w = s->Width, h = s->Height, side = w < h ? w : h;
    u32 *px = av_shrink((const u32 *)s->Mem, w, (w - side) / 2, (h - side) / 2, side, AV_S);
    if (own) img_free(&t);
    if (!px) return 0;
    int fd = fileXioOpen(AV_FILE, 0x0002 | 0x0200 | 0x0400);
    if (fd >= 0) { fileXioWrite(fd, (void *)px, AV_S * AV_S * 4); fileXioClose(fd); }
    av_set(px, AV_S);
    return fd >= 0;
}
static void profile_load(void);
static void prof_switch(int d) {   // 3.7: troca entre os 3 perfis (nome, foto e senha de cada um)
    pf(""); prof_slot = (prof_slot + d + 3) % 3;
    char b[8]; snprintf(b, sizeof b, "%d\n", prof_slot + 1); write_file(APPDIR "perfil_atual.txt", b, 0);
    img_free(&av_tex); img_free(&av_sm); av_ok = 0; snprintf(prof_name, sizeof prof_name, "%s", prof_slot ? "" : "Joao");
    profile_load();
}
static void profile_load(void) {
    pf(""); if (prof_slot > 0) snprintf(prof_name, sizeof prof_name, "Jogador %d", prof_slot + 1);   // 3.7: perfis 2 e 3 comecam com esse nome
    char b[64]; if (read_file(pf("perfil.txt"), b, sizeof b) > 0) { b[strcspn(b, "\r\n")] = 0; if (b[0]) snprintf(prof_name, sizeof prof_name, "%s", b); }
#ifdef DEMO
    {   // so para a foto do emulador: uma "foto" de degrade no lugar da do pendrive
        u32 *px = memalign(128, AV_S * AV_S * 4);
        for (int y = 0; y < AV_S; y++) for (int x = 0; x < AV_S; x++) {
            int dx = x - 64, dy = y - 54, d = dx * dx + dy * dy;
            u32 r = d < 530 ? 250 : 40 + x, g = d < 530 ? 200 : 90 + y / 2, bl = d < 530 ? 120 : 200;
            px[y * AV_S + x] = r | (g << 8) | (bl << 16) | 0x80000000u;
        }
        av_set(px, AV_S);
    }
#else
    int fd = fileXioOpen(AV_FILE, 1); if (fd < 0) return;
    u32 *px = memalign(128, AV_S * AV_S * 4);
    int n = px ? fileXioRead(fd, (void *)px, AV_S * AV_S * 4) : 0; fileXioClose(fd);
    if (n == AV_S * AV_S * 4) av_set(px, AV_S);
    else if (n == 96 * 96 * 4) av_set(px, 96);   // foto guardada pela 2.6/2.7 (96 px): continua valendo
    else if (px) free(px);
#endif
}
static void av_remove(void) { img_free(&av_tex); img_free(&av_sm); av_ok = 0; fileXioRemove(AV_FILE); }
// desenha a foto redonda (ou a bolinha com a inicial) com centro em cx, cy
static void avatar(float cx, float cy, float r, int big, float ts, int al) {
    if (av_ok) {   // pequena (barra do alto): copia de 32 px; grande: a de 128
        GSTEXTURE *t = (r < 24 && av_sm.Mem) ? &av_sm : &av_tex;
        tex_rrect(t, cx - r, cy - r, 2 * r, 2 * r, r, 0, 0, t->Width, t->Height, RGBA(255, 255, 255, al)); return; }
    circle(cx, cy, r, RGBA(60, 110, 230, al));
    char ini[2] = {(char)toupper((unsigned char)prof_name[0]), 0};
    float o = TS; TS = ts; text_c(cx, cy - line_h(big) / 2, ini, big, RGBA(255, 255, 255, al)); TS = o;
}
// capa do jogo: as pequenas que o PS2 Console antigo baixou, ou as do OPL (pasta ART)
static int cover_path(Game *g, char *out, int n) {
    if (!g->idTried) read_iso_id(g);
    if (!g->id[0]) return 0;
    const char *fmt[] = {APPDIR "capas3/%s.psz", APPDIR "capas2/%s.png", "mass0:/ART/%s_COV.png", "mass0:/ART/%s_COV.jpg", "mass0:/ART/%s_COV.PNG", "mass0:/ART/%s_COV.JPG"};
    for (int k = 0; k < 6; k++) { snprintf(out, n, fmt[k], g->id); if (file_exists(out)) return 1; }
    return 0;
}
static GSTEXTURE cover, blur; static int cover_ok, cover_for = -1; static float cover_fade;
static GSTEXTURE prevc; static int prev_ok;
// capas dos jogos vizinhos ja abertas (esquerda/direita): trocar para um deles nao le o pendrive
static GSTEXTURE near_t[2]; static int near_i[2] = {-1, -1};
static void near_free(void) { for (int k = 0; k < 2; k++) { if (near_i[k] >= 0) img_free(&near_t[k]); near_i[k] = -1; } }
static void snaps_free(void);
static void cover_free(void) { img_free(&cover); img_free(&blur); img_free(&prevc); cover_ok = 0; prev_ok = 0; near_free(); snaps_free(); }
// fundo desfocado (como o PS5): a capa reduzida para 24 px de largura e suavizada.
// Esticada na tela com filtro linear vira um degrade de cores, sem os quadradinhos da capa pequena.
static void make_blur(void) {
    int w = cover.Width, h = cover.Height, bw = 24, bh = 24 * h / w; if (bh < 8) bh = 8; if (bh > 48) bh = 48;
    u8 *src = (u8 *)cover.Mem, *a = malloc(bw * bh * 4), *d = memalign(128, bw * bh * 4);
    if (!a || !d) { free(a); free(d); return; }
    for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) {
        int x0 = x * w / bw, x1 = (x + 1) * w / bw, y0 = y * h / bh, y1 = (y + 1) * h / bh, acc[3] = {0, 0, 0}, n = 0;
        for (int yy = y0; yy < y1; yy++) for (int xx = x0; xx < x1; xx++) { u8 *q = src + (yy * w + xx) * 4; acc[0] += q[0]; acc[1] += q[1]; acc[2] += q[2]; n++; }
        if (!n) n = 1;
        u8 *o = a + (y * bw + x) * 4; o[0] = acc[0] / n; o[1] = acc[1] / n; o[2] = acc[2] / n; o[3] = 0x80;
    }
    for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) {   // mais um desfoque 3x3
        int acc[3] = {0, 0, 0}, n = 0;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
            int xx = x + dx, yy = y + dy; if (xx < 0 || yy < 0 || xx >= bw || yy >= bh) continue;
            u8 *q = a + (yy * bw + xx) * 4; acc[0] += q[0]; acc[1] += q[1]; acc[2] += q[2]; n++;
        }
        u8 *o = d + (y * bw + x) * 4; o[0] = acc[0] / n; o[1] = acc[1] / n; o[2] = acc[2] / n; o[3] = 0x80;
    }
    free(a);
    memset(&blur, 0, sizeof blur);
    blur.Width = bw; blur.Height = bh; blur.PSM = GS_PSM_CT32; blur.Mem = (u32 *)d; blur.Filter = GS_FILTER_LINEAR; blur.Delayed = 1;
}
// capa anterior: fica no fundo ate a nova aparecer por cima
static GSTEXTURE snaps[2]; static int nsnaps, snaps_k = 2; static unsigned snap_t; static float snap_fade;
// medicao da troca (vai uma linha so para o registro, depois de 12 trocas)
static unsigned tr_n, tr_cache, tr_cov_ms, tr_cov_max, tr_snap_ms, tr_snap_max, tr_snap_n; static int tr_logged;
static __attribute__((unused)) unsigned ms_since(clock_t c0) { clock_t d = clock() - c0; return (unsigned)((unsigned long long)d * 1000 / CLOCKS_PER_SEC); }
static int tab, sel_g;   // (declarados de novo mais abaixo, com as outras escolhas da tela)
// ---- musica de cada jogo (como o PS5): musica/<ID>.pcm (22050 Hz, 16 bits, estereo), entra e sai com fade
// 3.0: quem le o arquivo e o despachante (a thread que faz toda leitura do pendrive, mais abaixo). A tela so decide
// qual musica toca e o volume. Uma thread pequena, acima de tudo, entrega a reserva ao som a cada 10 ms.
static int mus_for = -1, mus_ok, mus_off = -1; static int mus_pending = -2, mus_pending_frames, mus_target = -1; static volatile float mus_gain; static char mus_name[80]; static float mus_ang;
static GSTEXTURE mus_art; static int mus_art_ok;   // foto da musica (musica/<ID>.png ou .jpg), opcional: sem ela o disco usa a capa do jogo
static volatile int mus_req_seq, mus_done_seq, mus_live; static char mus_req_id[16];   // pedido da tela -> despachante
static int mus_got;                                                                     // ultimo resultado ja pego pela tela
static char mus_wname[80]; static GSTEXTURE mus_wart; static int mus_wart_ok, mus_wfd = -1;   // so o despachante mexe
#define MUS_ON (mus_done_seq == mus_req_seq && mus_live)
static volatile int clk_n;   // 3.0: som curto de navegacao (amostras que faltam tocar)
static int clk_off = -1;
#ifndef DEMO
#define MUS_RING (256 * 1024)                    // ~3 s de musica (22050 Hz x 4 bytes = 88 KB por segundo)
static u8 mus_ring[MUS_RING] __attribute__((aligned(64)));
static volatile unsigned mus_wr, mus_rd;         // so o despachante avanca mus_wr, so a thread avanca mus_rd
static volatile int mus_flush, mus_stopreq, mus_th = -1;
static u8 mus_stack[16 * 1024] __attribute__((aligned(16)));
extern void *_gp;
#define CLK_LEN 700                              // ~32 ms
static void mix_click(short *buf, int n) {       // "tic" suave: seno de 1,4 kHz que apaga rapido
    static short wav[CLK_LEN]; static int made;
    if (!made) { for (int i = 0; i < CLK_LEN; i++) { float e = 1.0f - i / (float)CLK_LEN; wav[i] = (short)(2600 * e * e * sinf(i * 0.399f)); } made = 1; }
    for (int i = 0; i + 1 < n && clk_n > 0; i += 2) { int s = wav[CLK_LEN - clk_n], a = buf[i] + s, b = buf[i + 1] + s;
        buf[i] = a > 32767 ? 32767 : (a < -32768 ? -32768 : a); buf[i + 1] = b > 32767 ? 32767 : (b < -32768 ? -32768 : b); clk_n--; }
}
static void mus_thread(void *arg) {
    static short buf[1024];                       // 2 KB por vez
    (void)arg;
    for (;;) {
        if (mus_stopreq) { audsrv_stop_audio(); mus_rd = mus_wr; mus_stopreq = 0; }
        if (mus_flush) { mus_rd = mus_wr; mus_flush = 0; }
        int room = audsrv_available();
        static int primed;                        // so volta a tocar com ~0,4 s guardado (sem picotar no comeco)
        if (mus_wr - mus_rd < sizeof buf) primed = 0; else if (mus_wr - mus_rd >= 32 * 1024) primed = 1;
        while (primed && room >= (int)sizeof buf && !mus_flush && !mus_stopreq && mus_wr - mus_rd >= sizeof buf) {
            unsigned at = mus_rd % MUS_RING, n1 = MUS_RING - at; if (n1 > sizeof buf) n1 = sizeof buf;
            memcpy(buf, mus_ring + at, n1); if (n1 < sizeof buf) memcpy((u8 *)buf + n1, mus_ring, sizeof buf - n1);
            int g = (int)(mus_gain * 256);
            if (g < 256) for (int i = 0; i < (int)(sizeof buf / 2); i++) buf[i] = (short)((buf[i] * g) >> 8);
            if (clk_n > 0) mix_click(buf, sizeof buf / 2);
            audsrv_play_audio((char *)buf, sizeof buf); room -= sizeof buf; mus_rd += sizeof buf;
        }
        // 2.7: sem musica na reserva (saiu da aba Jogos, troca de jogo, comeco), entrega silencio.
        // Antes o som ficava sem dados e repetia o que sobrou no buffer dele: era o zumbido.
        if (!mus_stopreq && (!primed || mus_wr - mus_rd < sizeof buf)) {
            while (room >= (int)sizeof buf) { memset(buf, 0, sizeof buf); if (clk_n > 0) mix_click(buf, sizeof buf / 2); audsrv_play_audio((char *)buf, sizeof buf); room -= sizeof buf; }
        }
        usleep(10 * 1000);
    }
}
static void mus_drop(void) { if (mus_th >= 0) mus_flush = 1; else mus_rd = mus_wr; }   // joga fora o que estava na reserva
#endif
static void wk_park(void), wk_resume(void);
static void music_stop(void) {
#ifdef DEMO
    return;
#else
    wk_park();   // o despachante fecha o arquivo da musica e para de ler
    if (mus_th >= 0) { mus_stopreq = 1; for (int k = 0; k < 50 && mus_stopreq; k++) usleep(10 * 1000); }
    else if (mus_ok > 0) audsrv_stop_audio();
#endif
}
// (no despachante) troca de musica pedida pela tela e enche a reserva. Ler o pendrive deixa a thread dormindo:
// a tela continua desenhando enquanto isso.
static void mus_service(void) {
#ifndef DEMO
    if (mus_req_seq != mus_done_seq) {
        int seq = mus_req_seq; char id[16]; memcpy(id, mus_req_id, sizeof id); id[15] = 0;
        mus_live = 0;
        if (mus_wfd >= 0) { fileXioClose(mus_wfd); mus_wfd = -1; }
        mus_drop();
        mus_wname[0] = 0; if (mus_wart.Mem) free(mus_wart.Mem); memset(&mus_wart, 0, sizeof mus_wart); mus_wart_ok = 0;
        if (id[0]) {
            char p[128]; snprintf(p, sizeof p, APPDIR "musica/%s.pcm", id);
            int fd = fileXioOpen(p, 1);
            if (fd >= 0) {
                snprintf(p, sizeof p, APPDIR "musica/%s.txt", id);   // nome da musica (1a linha)
                int nf = fileXioOpen(p, 1); if (nf >= 0) { int r = fileXioRead(nf, mus_wname, sizeof mus_wname - 1); fileXioClose(nf); mus_wname[r > 0 ? r : 0] = 0; for (char *c = mus_wname; *c; c++) if (*c == '\r' || *c == '\n') { *c = 0; break; } }
                snprintf(p, sizeof p, APPDIR "musica/%s.png", id); mus_wart_ok = img_load(p, 96, &mus_wart);   // pequena (96 px)
                if (!mus_wart_ok) { snprintf(p, sizeof p, APPDIR "musica/%s.jpg", id); mus_wart_ok = img_load(p, 96, &mus_wart); }
                mus_wfd = fd; mus_live = 1;
            }
        }
        mus_done_seq = seq;
    }
    if (mus_wfd < 0 || mus_flush) return;   // espera a thread jogar fora a musica anterior antes de encher de novo
    for (int k = 0; k < 4; k++) {   // ate 64 KB por vez, em pedacos de 16 KB
        unsigned used = mus_wr - mus_rd, space = MUS_RING - used; if (space < 16384) break;
        unsigned at = mus_wr % MUS_RING, n = MUS_RING - at; if (n > space) n = space; if (n > 16384) n = 16384;
        int r = fileXioRead(mus_wfd, mus_ring + at, n); if (r > 0) r &= ~3;
        if (r <= 0) { fileXioLseek(mus_wfd, 0, 0); mus_loops++; break; }   // volta ao comeco (o trecho ja tem fade); 3.7: conta as voltas (app Musica)
        mus_wr += r;
    }
#endif
}
static void music_tick(int want) {   // want = jogo que deveria tocar (-1 = nenhum)
#ifndef DEMO
    if (mus_off < 0) mus_off = file_exists(APPDIR "musica_off.txt");
    if (mus_off) want = -1;
    if (mp_on && mp_n) { if (mus_loops != mp_seen) { mp_seen = mus_loops; if (mus_for >= 10000) mp_i = (mp_i + 1) % mp_n; } want = 10000 + mp_i; }   // 3.7: app Musica
    if (mus_ok < 0) return;
    /* Aguarda a selecao ficar parada ~0,4 s antes de trocar de musica (evita trocar a cada capa ao passar).
       A escolha estavel fica guardada em mus_target, para o fade de saida continuar quadro a quadro ate o fim. */
    if (want != mus_pending) { mus_pending = want; mus_pending_frames = 0; }
    else if (mus_pending_frames < 24) mus_pending_frames++;
    if (mus_pending_frames >= 24) mus_target = mus_pending;
    want = mus_target;
    int done = mus_done_seq == mus_req_seq;
    if (done && mus_got != mus_req_seq) {   // o despachante terminou a troca: pega o nome e a foto
        mus_got = mus_req_seq;
        memcpy(mus_name, mus_wname, sizeof mus_name);
        img_free(&mus_art); mus_art = mus_wart; mus_art_ok = mus_wart_ok; memset(&mus_wart, 0, sizeof mus_wart); mus_wart_ok = 0;
    }
    int late_id = want >= 0 && want < 10000 && want == mus_for && !mus_req_id[0] && games[want].id[0];   // o codigo do jogo chegou depois
    if (want != mus_for || late_id) {
        float g = mus_gain - 0.06f;                    // apaga a anterior
        if ((g <= 0 || !MUS_ON) && done) {
            mus_gain = 0; mus_for = want;
            snprintf(mus_req_id, sizeof mus_req_id, "%s", want >= 10000 ? mp_ids[(want - 10000) % 40] : want >= 0 ? games[want].id : "");
            mus_req_seq++;                             // o despachante fecha, joga fora a reserva e abre a nova
        } else if (g > 0) mus_gain = g; else mus_gain = 0;
    } else if (MUS_ON && mus_gain < 1) { float g = mus_gain + 0.02f; mus_gain = g > 1 ? 1 : g; }
    if (!MUS_ON) return;
    if (!mus_ok) {   // so liga o som quando existe musica para tocar
        if (!aud_loaded || audsrv_init() != 0) { mus_ok = -1; nlog("som: audsrv nao iniciou"); return; }
        struct audsrv_fmt_t f = {22050, 16, 2}; audsrv_set_format(&f); audsrv_set_volume(MAX_VOLUME); mus_ok = 1;
        // a tela fica abaixo da thread do som (como faz a rede), senao a thread so roda quando a tela para
        ChangeThreadPriority(GetThreadId(), 0x70);
        ee_thread_t th; memset(&th, 0, sizeof th);
        th.func = (void *)mus_thread; th.stack = mus_stack; th.stack_size = sizeof mus_stack;
        th.gp_reg = &_gp; th.initial_priority = 0x50;
        int tid = CreateThread(&th);
        if (tid >= 0 && StartThread(tid, NULL) >= 0) { mus_th = tid; nlog("som: ligado"); }
        else nlog("som: ligado sem thread");
    }
    if (mus_th < 0 && !mus_flush) {   // sem a thread: entrega daqui mesmo, como antes
        static short buf[1024];
        int room = audsrv_available();
        while (room >= (int)sizeof buf && mus_wr - mus_rd >= sizeof buf) {
            unsigned at = mus_rd % MUS_RING, n1 = MUS_RING - at; if (n1 > sizeof buf) n1 = sizeof buf;
            memcpy(buf, mus_ring + at, n1); if (n1 < sizeof buf) memcpy((u8 *)buf + n1, mus_ring, sizeof buf - n1);
            int g = (int)(mus_gain * 256);
            if (g < 256) for (int i = 0; i < (int)(sizeof buf / 2); i++) buf[i] = (short)((buf[i] * g) >> 8);
            audsrv_play_audio((char *)buf, sizeof buf); room -= sizeof buf; mus_rd += sizeof buf;
        }
        if (mus_wr - mus_rd < sizeof buf) { memset(buf, 0, sizeof buf); while (room >= (int)sizeof buf) { audsrv_play_audio((char *)buf, sizeof buf); room -= sizeof buf; } }
    }
#else
    mus_for = want; mus_live = want >= 0; mus_gain = 1; strcpy(mus_name, "Cha-La Head-Cha-La (abertura de Dragon Ball Z, versao completa)");   // so para a foto do emulador (nome longo: testa a rolagem)
#endif
}
static void nav_click(void) {   // 3.0: "tic" ao andar (so quando o som ja esta ligado; desliga em Ajustes)
#ifndef DEMO
    if (clk_off < 0) clk_off = file_exists(APPDIR "som_nav_off.txt");
    if (!clk_off && mus_th >= 0) clk_n = CLK_LEN;
#endif
}
// 2.9.2: print do fundo reduzido com media para 320x240 (formato antigo, jpg). 3.0: o normal agora e o .psz
// de 640x448 em 8 bits (feito no GitHub): mais nitido, ocupa menos memoria de video e abre sem conta pesada.
#define SNAP_W 320
#define SNAP_H 240
static int snap_load(const char *path, GSTEXTURE *t) {
    GSTEXTURE f; if (!img_load(path, 512, &f)) return 0;
    int w = f.Width, h = f.Height, nw = w < SNAP_W ? w : SNAP_W, nh = h * nw / w; if (nh > SNAP_H) { nh = SNAP_H; nw = w * nh / h; }
    if (nw < 1 || nh < 1) { free(f.Mem); memset(t, 0, sizeof *t); return 0; }
    if (nw == w && nh == h) { *t = f; return 1; }
    u32 *px = memalign(128, nw * nh * 4); const u32 *src = (const u32 *)f.Mem;
    if (!px) { free(f.Mem); memset(t, 0, sizeof *t); return 0; }
    static int lx[SNAP_W + 1], ly[SNAP_H + 1];   // fora da pilha (so o despachante usa)
    for (int k = 0; k <= nw; k++) lx[k] = k * w / nw;
    for (int k = 0; k <= nh; k++) ly[k] = k * h / nh;
    for (int y = 0; y < nh; y++) for (int x = 0; x < nw; x++) {
        int ax = lx[x], bx = lx[x + 1], ay = ly[y], by = ly[y + 1];
        if (bx <= ax) bx = ax + 1; if (by <= ay) by = ay + 1;
        unsigned r = 0, g = 0, b = 0, c = 0;
        for (int yy = ay; yy < by; yy++) for (int xx = ax; xx < bx; xx++) { u32 v = src[yy * w + xx]; r += v & 255; g += (v >> 8) & 255; b += (v >> 16) & 255; c++; }
        px[y * nw + x] = avg_px(r, g, b, c);
    }
    free(f.Mem); memset(t, 0, sizeof *t);
    t->Width = nw; t->Height = nh; t->PSM = GS_PSM_CT32; t->Mem = px; t->Filter = GS_FILTER_LINEAR; t->Delayed = 1;
    return 1;
}
static void snaps_free(void) { for (int k = 0; k < 2; k++) img_free(&snaps[k]); nsnaps = 0; snaps_k = 2; snap_t = 0; snap_fade = 0; }
// miniatura (formato antigo): recorta o quadrado que aparece na tela (sem a faixa PlayStation 2) e reduz para 128x128
static int thumb_from(GSTEXTURE *f, GSTEXTURE *t) {
    int w = f->Width, h = f->Height, side = w < h ? w : h, v0 = h - side; if (v0 > h * 12 / 100) v0 = h * 12 / 100;
    int n = side < 128 ? side : 128;
    u32 *px = av_shrink((const u32 *)f->Mem, w, (w - side) / 2, v0, side, n);
    free(f->Mem); memset(f, 0, sizeof *f); memset(t, 0, sizeof *t);
    if (!px) return 0;
    t->Width = n; t->Height = n; t->PSM = GS_PSM_CT32; t->Mem = px; t->Filter = GS_FILTER_LINEAR; t->Delayed = 1;
    return 1;
}

// ---------------------------------------------------------------- 3.0: despachante (uma fila so para o pendrive)
// Antes a tela lia capa, prints, vizinhos, miniaturas e musica ela mesma, entre um quadro e outro: cada leitura
// segurava o desenho (o "agarrado" na troca). Agora uma thread so faz tudo isso, numa ordem fixa, como um DNS
// que responde um pedido por vez: musica primeiro, depois capa, prints, vizinhos e miniaturas.
// - ler o pendrive deixa a thread dormindo: a tela segue desenhando;
// - a conta (descompactar) vai em fatias: a cada quadro a tela diz ate quando a thread pode usar o processador
//   (o resto do quadro, enquanto a tela so espera a TV); passou disso, a thread espera o proximo quadro;
// - trocou de jogo no meio: o pedido velho e cancelado no proximo pedaco.
// A tela nunca espera a thread: so pega o que ficou pronto (wk_collect) e diz o que quer (wk_plan).
enum { S_COVER, S_SNAP0, S_SNAP1, S_NEAR0, S_NEAR1, S_THUMB, NSLOT };   // ordem = prioridade
typedef struct { volatile int st, cancel; int g, k; char file[160]; char id[16]; int need_id; GSTEXTURE t; int ok; unsigned ms; } Slot;   // st: 0 livre, 1 pedido, 2 andando, 3 pronto
static Slot wk[NSLOT];
static int wk_mtx = -1, wk_tid = -1;
static volatile int wk_quit, wk_parked;
static u8 wk_stack[48 * 1024] __attribute__((aligned(16)));
static unsigned pf_cov_ms, pf_snap_ms;   // painel de desempenho: tempo do ultimo pedido de capa e de print
static void wk_lock(void) { if (wk_mtx >= 0) WaitSema(wk_mtx); }
static void wk_unlock(void) { if (wk_mtx >= 0) SignalSema(wk_mtx); }
static u32 wk_t0;
static int wk_over(void) { return (int)(ticks() - wk_deadline) >= 0; }
// passou do tempo deste quadro: espera o proximo. Devolve 1 se e para desistir do pedido.
static int wk_yield(Slot *s) {
    while (wk_tid >= 0 && wk_over() && !wk_quit) { pm_wk += ticks() - wk_t0; WaitSema(wk_go); wk_t0 = ticks(); if (!wk_quit) mus_service(); }
    return wk_quit || (s && s->cancel);
}
static void wk_drop(GSTEXTURE *t) { if (t->Mem) free(t->Mem); if (t->Clut) free(t->Clut); memset(t, 0, sizeof *t); }   // nunca foi para a memoria de video
#ifdef DEMO
extern unsigned char demo_cov[], demo_snap[], demo_th[]; extern unsigned int size_demo_cov, size_demo_snap, size_demo_th;
#endif
typedef struct { int fd; const u8 *m; u32 n, at; } RF;   // arquivo do pendrive (ou, no emulador, imagem embutida)
static int rf_open(RF *f, const char *p) {
    f->fd = -1; f->m = NULL; f->n = f->at = 0;
#ifdef DEMO
    if (strstr(p, "capas3/")) { f->m = demo_cov; f->n = size_demo_cov; return 1; }
    if (strstr(p, "thumbs3/")) { f->m = demo_th; f->n = size_demo_th; return 1; }
    if (strstr(p, "snaps3/") && strstr(p, "_1.psz")) { f->m = demo_snap; f->n = size_demo_snap; return 1; }
    return 0;
#else
    f->fd = fileXioOpen(p, 1); return f->fd >= 0;
#endif
}
static int rf_read(RF *f, void *b, int n) {
    if (f->m) { if (n > (int)(f->n - f->at)) n = f->n - f->at; memcpy(b, f->m + f->at, n); f->at += n; return n; }
    return fileXioRead(f->fd, b, n);
}
static void rf_close(RF *f) { if (f->fd >= 0) fileXioClose(f->fd); f->fd = -1; }
// .psz (feito pelo tools/art.py): "PSZ1", largura, altura, formato (0 = 32 bits, 1 = 8 bits com paleta), tamanho, zlib
static int psz_load(const char *path, GSTEXTURE *t, Slot *s) {
    RF f; memset(t, 0, sizeof *t);
    if (!rf_open(&f, path)) return 0;
    u8 hd[16] __attribute__((aligned(64))); u8 *z = NULL, *px = NULL; u32 *cl = NULL; int ok = 0, w = 0, h = 0, fmt = 0; u32 zl = 0, np = 0;
    z_stream zs; memset(&zs, 0, sizeof zs);
    if (rf_read(&f, hd, 16) != 16 || memcmp(hd, "PSZ1", 4)) goto out;
    w = hd[4] | (hd[5] << 8); h = hd[6] | (hd[7] << 8); fmt = hd[8];
    zl = hd[12] | (hd[13] << 8) | (hd[14] << 16) | ((u32)hd[15] << 24);
    if (w < 8 || h < 8 || w > 1024 || h > 1024 || fmt > 1 || zl < 16 || zl > (4u << 20)) goto out;
    np = (u32)w * h * (fmt ? 1 : 4);
    z = malloc(zl); px = memalign(128, np); if (fmt) cl = memalign(128, 1024);
    if (!z || !px || (fmt && !cl)) goto out;
    for (u32 got = 0; got < zl; ) {   // le em pedacos de 32 KB (dormindo); entre um e outro ve se ainda e para continuar
        int n = zl - got > 16384 ? 16384 : (int)(zl - got), r = rf_read(&f, z + got, n);   // 3.1: 16 KB (antes 32)
        if (r <= 0) goto out;
        got += r;
        if (wk_yield(s)) goto out;
    }
    rf_close(&f);
    if (inflateInit(&zs) != Z_OK) goto out;
    zs.next_in = z; zs.avail_in = zl;
    int zr = Z_OK;
    for (int part = fmt ? 0 : 1; part < 2 && zr == Z_OK; part++) {   // paleta (1 KB) e depois os pontos
        u8 *d = part == 0 ? (u8 *)cl : px; u32 len = part == 0 ? 1024 : np;
        zs.next_out = d;
        while ((u32)(zs.next_out - d) < len) {   // 16 KB por fatia
            u32 left = len - (u32)(zs.next_out - d); zs.avail_out = left > 4096 ? 4096 : left;   // 3.1: 4 KB por fatia (antes 16): nunca passa da hora da tela
            zr = inflate(&zs, Z_NO_FLUSH);
            if (zr != Z_OK) break;
            if (wk_yield(s)) { zr = Z_DATA_ERROR; break; }
        }
    }
    if (zr == Z_OK) { u8 sobra; zs.next_out = &sobra; zs.avail_out = 1; zr = inflate(&zs, Z_FINISH); }
    ok = zr == Z_STREAM_END && zs.total_out == (uLong)((fmt ? 1024 : 0) + np);
    inflateEnd(&zs);
out:
    rf_close(&f); free(z);
    if (!ok) { free(px); free(cl); return 0; }
    t->Width = w; t->Height = h; t->Mem = (u32 *)px; t->Filter = GS_FILTER_LINEAR; t->Delayed = 1;
    if (fmt) { t->PSM = GS_PSM_T8; t->Clut = cl; t->ClutPSM = GS_PSM_CT32; t->ClutStorageMode = GS_CLUT_STORAGE_CSM1; }
    else t->PSM = GS_PSM_CT32;
    return 1;
}
static int fb_cover(const char *id, int maxs, GSTEXTURE *t) {   // capa no formato antigo: capas2 (png) ou a pasta ART do OPL
    const char *fmt[] = {APPDIR "capas2/%s.png", "mass0:/ART/%s_COV.png", "mass0:/ART/%s_COV.jpg", "mass0:/ART/%s_COV.PNG", "mass0:/ART/%s_COV.JPG"};
    char p[128];
    for (int k = 0; k < 5; k++) { snprintf(p, sizeof p, fmt[k], id); if (file_exists(p)) return img_load(p, maxs, t); }
    memset(t, 0, sizeof *t); return 0;
}
static void wk_run(Slot *s, int idx) {
    u32 t0 = ticks(); GSTEXTURE t; memset(&t, 0, sizeof t); int ok = 0; char p[160];
    if (s->need_id) iso_id(s->file, s->id);
    if (s->id[0] && !wk_yield(s)) {
        if (idx == S_COVER || idx == S_NEAR0 || idx == S_NEAR1) {
            snprintf(p, sizeof p, APPDIR "capas3/%s.psz", s->id);
            ok = psz_load(p, &t, s);
            if (!ok && !wk_yield(s)) ok = fb_cover(s->id, 256, &t);
        } else if (idx == S_THUMB) {
            snprintf(p, sizeof p, APPDIR "thumbs3/%s.psz", s->id);
            ok = psz_load(p, &t, s);
            if (!ok && !wk_yield(s)) { GSTEXTURE f; if (fb_cover(s->id, 512, &f)) ok = thumb_from(&f, &t); }
        } else {
            snprintf(p, sizeof p, APPDIR "snaps3/%s_%d.psz", s->id, s->k);
            ok = psz_load(p, &t, s);
            if (!ok && !wk_yield(s)) { snprintf(p, sizeof p, APPDIR "snaps/%s_%d.jpg", s->id, s->k); ok = snap_load(p, &t); }
        }
    }
    s->ms = (ticks() - t0) / TPMS;
    wk_lock();
    if (s->cancel || wk_quit) { wk_drop(&t); s->st = 0; s->cancel = 0; }
    else { s->t = t; s->ok = ok && t.Mem; s->st = 3; }
    wk_unlock();
}
static int wk_next(void) {   // pega o pedido de maior prioridade
    int s = -1; wk_lock();
    for (int i = 0; i < NSLOT; i++) if (wk[i].st == 1) { wk[i].st = 2; s = i; break; }
    wk_unlock(); return s;
}
static void wk_thread(void *a) {
    (void)a;
    for (;;) {
        pm_wk += ticks() - wk_t0; WaitSema(wk_go); wk_t0 = ticks();
        if (wk_quit) {
#ifndef DEMO
            if (mus_wfd >= 0) { fileXioClose(mus_wfd); mus_wfd = -1; }
#endif
            mus_live = 0; wk_parked = 1; continue;
        }
        mus_service();
        while (!wk_over() && !wk_quit) {
            int s = wk_next(); if (s < 0) break;
            wk_run(&wk[s], s);
            if (!wk_quit) mus_service();
        }
    }
}
extern void *_gp;
static void wk_start(void) {
    ee_sema_t sm; memset(&sm, 0, sizeof sm);
    sm.init_count = 1; sm.max_count = 1; wk_mtx = CreateSema(&sm);
    sm.init_count = 0; sm.max_count = 1; wk_go = CreateSema(&sm);
    if (wk_mtx < 0 || wk_go < 0) { wk_go = -1; nlog("despachante: sem semaforo (le na tela)"); return; }
    ChangeThreadPriority(GetThreadId(), 0x70);   // a tela abaixo do despachante, da rede e do som
    ee_thread_t th; memset(&th, 0, sizeof th);
    th.func = (void *)wk_thread; th.stack = wk_stack; th.stack_size = sizeof wk_stack;
    th.gp_reg = &_gp; th.initial_priority = 0x60;
    int tid = CreateThread(&th);
    if (tid >= 0 && StartThread(tid, NULL) >= 0) wk_tid = tid; else { wk_go = -1; nlog("despachante: sem thread (le na tela)"); }
}
static void wk_park(void) {   // antes de abrir outro programa: para de ler o pendrive
    if (wk_tid < 0) return;
    wk_parked = 0; wk_quit = 1; SignalSema(wk_go);
    for (int k = 0; k < 100 && !wk_parked; k++) { usleep(10 * 1000); SignalSema(wk_go); }
}
static void wk_sync(void) {   // sem a thread: faz um pedido por quadro aqui mesmo (como antes)
    if (wk_tid >= 0) return;
    int s = wk_next(); if (s < 0) return;
    wk_deadline = ticks() + 0x40000000u; wk_run(&wk[s], s);
#ifndef DEMO
    mus_service();
#endif
}
// ---- lado da tela
static int find_game(Slot *x) {
    if (x->g >= 0 && x->g < ngames && !strcmp(games[x->g].file, x->file)) return x->g;
    for (int i = 0; i < ngames; i++) if (!strcmp(games[i].file, x->file)) return i;
    return -1;
}
static int wk_post(int s, int g, int k) {
    Slot *x = &wk[s]; if (x->st != 0 || g < 0 || g >= ngames) return 0;
    Game *gm = &games[g];
    x->g = g; x->k = k; snprintf(x->file, sizeof x->file, "%s", gm->file); snprintf(x->id, sizeof x->id, "%s", gm->id);
    x->need_id = !gm->idTried; x->ok = 0; x->cancel = 0; memset(&x->t, 0, sizeof x->t);
    wk_lock(); x->st = 1; wk_unlock();
    return 1;
}
static void wk_cancel(int s) {
    Slot *x = &wk[s]; wk_lock();
    if (x->st == 1) x->st = 0; else if (x->st == 2) x->cancel = 1; else if (x->st == 3) { wk_drop(&x->t); x->st = 0; }
    wk_unlock();
}
static int cover_wait, cover_adopt = -1, cover_need_post, snaps_posted; static u32 cov_t0;
static void cover_got(GSTEXTURE *t, int ok) {   // a capa chegou (ou nao existe)
    if (ok && t) { img_free(&cover); cover = *t; memset(t, 0, sizeof *t); }
    cover_ok = ok; cover_wait = 0; cover_adopt = -1; cover_need_post = 0;
    unsigned ms = (ticks() - cov_t0) / TPMS; pf_cov_ms = ms; tr_cov_ms += ms; if (ms > tr_cov_max) tr_cov_max = ms;
    if (!cover_ok) { img_free(&prevc); prev_ok = 0; snaps_k = 2; snaps_posted = 1; }   // jogo sem capa: nao deixa a do anterior
}
static void cover_load(int i) {
    int keep = prev_ok && (cover_ok || cover_wait) && ((nsnaps == 0 && snaps_k < 2) || (nsnaps > 0 && snap_fade < 0.5f));
    if (keep) { img_free(&cover); cover_ok = 0; }   // o que esta na tela ainda e o fundo anterior: continua ele
    else { img_free(&prevc); prev_ok = 0; }
    if (keep) {}
    else if (cover_ok && nsnaps > 0 && snap_fade >= 0.5f) {   // estava no carrossel: guarda a imagem que estava na tela
        int a = (snap_t / 420) % nsnaps; tex_move(&prevc, &snaps[a]); prev_ok = 1;
        img_free(&cover); cover_ok = 0;
    } else if (cover_ok) { tex_move(&prevc, &cover); prev_ok = 1; cover_ok = 0; }
    snaps_free(); snaps_k = 0; snaps_posted = 0;
    wk_cancel(S_SNAP0); wk_cancel(S_SNAP1);
    img_free(&blur);
    cover_for = i; cover_fade = 0; cover_wait = 1; cover_adopt = -1; cover_need_post = 0; cov_t0 = ticks();
    tr_n++;
    for (int k = 0; k < 2; k++) if (near_i[k] == i) {   // ja estava aberta: so troca o ponteiro
        tex_move(&cover, &near_t[k]); near_i[k] = -1; tr_cache++; cover_got(NULL, 1);
    }
    int nb0 = (i + 1) % ngames, nb1 = (i + ngames - 1) % ngames;
    for (int s = S_NEAR0; s <= S_NEAR1; s++) {
        if (cover_wait && wk[s].st && !wk[s].cancel && wk[s].g == i) { cover_adopt = s; continue; }   // ja estava sendo lida como vizinha
        if (wk[s].st && wk[s].g != nb0 && wk[s].g != nb1) wk_cancel(s);
    }
    if (cover_wait && cover_adopt < 0) { wk_cancel(S_COVER); cover_need_post = !wk_post(S_COVER, i, 0); }
    if (tr_n == 12 && !tr_logged) {
        tr_logged = 1; char m[160];
        snprintf(m, sizeof m, "troca: 12 trocas, %u da memoria, capa media %u ms (max %u), print medio %u ms (max %u)",
                 tr_cache, tr_cov_ms / 12, tr_cov_max, tr_snap_n ? tr_snap_ms / tr_snap_n : 0, tr_snap_max);
        nlog(m);
    }
}
static void wk_collect(void) {   // pega o que ficou pronto (nunca espera)
    for (int s = 0; s < NSLOT; s++) {
        Slot *x = &wk[s]; if (x->st != 3) continue;
        int gi = find_game(x);
        if (s == S_SNAP1 && gi == cover_for && snaps_k < 1) continue;   // o 2o print entra depois do 1o
        if (gi >= 0 && x->need_id && !games[gi].idTried) { memcpy(games[gi].id, x->id, sizeof games[gi].id); games[gi].idTried = 1; }
        GSTEXTURE t = x->t; int ok = x->ok; unsigned ms = x->ms;
        wk_lock(); memset(&x->t, 0, sizeof x->t); x->st = 0; wk_unlock();
        if (s == cover_adopt || s == S_COVER) {
            if (gi >= 0 && gi == cover_for && cover_wait && (s == cover_adopt || cover_adopt < 0)) cover_got(&t, ok);
            else if (s != S_COVER && gi >= 0 && !ok) games[gi].noCover = 1;
        } else if (s == S_SNAP0 || s == S_SNAP1) {
            if (gi >= 0 && gi == cover_for && cover_ok && snaps_k == s - S_SNAP0) {
                if (ok && nsnaps < 2) { snaps[nsnaps++] = t; memset(&t, 0, sizeof t); pf_snap_ms = ms; tr_snap_ms += ms; tr_snap_n++; if (ms > tr_snap_max) tr_snap_max = ms; }
                snaps_k++;
            }
        } else if (s == S_NEAR0 || s == S_NEAR1) {
            if (gi >= 0 && !ok) games[gi].noCover = 1;
            else if (gi >= 0 && gi != cover_for && near_i[0] != gi && near_i[1] != gi) {
                int k = near_i[0] < 0 ? 0 : (near_i[1] < 0 ? 1 : -1);
                if (k >= 0) { img_free(&near_t[k]); near_t[k] = t; memset(&t, 0, sizeof t); near_i[k] = gi; }
            }
        } else if (s == S_THUMB) {
            if (gi >= 0) { if (ok) { img_free(&games[gi].thumb); games[gi].thumb = t; memset(&t, 0, sizeof t); } games[gi].thumbState = ok ? 1 : 2; }
        }
        wk_drop(&t);   // o que nao foi usado
    }
}
static unsigned sel_rest;   // quadros parado no mesmo jogo
static void wk_plan(int hold, unsigned long t) {   // diz ao despachante o que a tela quer agora
    if (tab == 0 && ngames) {
        if (cover_for != sel_g && hold == 0 && sel_rest >= 3) cover_load(sel_g);
        if (cover_need_post && cover_for == sel_g && wk_post(S_COVER, cover_for, 0)) cover_need_post = 0;
        if (!snaps_posted && cover_for == sel_g && !cover_wait && sel_rest >= 20) {   // prints: 3.1 so quando ele para no jogo (~1/3 s)
            if (cover_ok && games[sel_g].id[0]) { if (wk[S_SNAP0].st == 0 && wk[S_SNAP1].st == 0) { wk_post(S_SNAP0, sel_g, 1); wk_post(S_SNAP1, sel_g, 2); snaps_posted = 1; } }
            else { snaps_k = 2; snaps_posted = 1; }
        }
        if (cover_for == sel_g && !cover_wait && snaps_k >= 2 && sel_rest >= 30 && ngames > 1) {   // capas dos vizinhos (troca instantanea)
            int want[2] = {(sel_g + 1) % ngames, (sel_g + ngames - 1) % ngames};
            for (int k = 0; k < 2; k++)   // solta o que nao e mais vizinho
                if (near_i[k] >= 0 && near_i[k] != want[0] && near_i[k] != want[1]) { img_free(&near_t[k]); near_i[k] = -1; }
            for (int w = 0; w < 2; w++) {
                int g = want[w]; if (g == sel_g || g == cover_for || games[g].noCover || near_i[0] == g || near_i[1] == g) continue;
                if ((wk[S_NEAR0].st && wk[S_NEAR0].g == g) || (wk[S_NEAR1].st && wk[S_NEAR1].g == g)) continue;
                if (wk[S_NEAR0 + w].st == 0) wk_post(S_NEAR0 + w, g, 0);
            }
        }
    }
    if (hold == 0 && t > 30 && (tab != 0 || sel_rest >= 20) && wk[S_THUMB].st == 0)   // miniaturas, uma por vez
        for (int i = 0; i < ngames; i++) if (games[i].thumbState == 0) { if (wk_post(S_THUMB, i, 0)) games[i].thumbState = 3; break; }
    wk_sync();
}
static void art_reset(void) {   // capas novas no pendrive: esquece tudo o que estava aberto
    for (int s = 0; s < NSLOT; s++) wk_cancel(s);
    cover_free(); cover_for = -1; cover_wait = 0; cover_adopt = -1; cover_need_post = 0;
    for (int i = 0; i < ngames; i++) { img_free(&games[i].thumb); games[i].thumbState = 0; games[i].noCover = 0; }
}
static void wk_resume(void) { if (wk_tid >= 0) { wk_quit = 0; wk_parked = 0; mus_for = -2; art_reset(); } }   // o programa nao abriu: volta

// ---------------------------------------------------------------- relogio (RTC do PS2 fica no horario do Japao)
static unsigned clock_frame;
static int bcd(int v) { return (v >> 4) * 10 + (v & 15); }
static void clock_read(void) {
#ifndef DEMO
    sceCdCLOCK c;
    if (!sceCdReadClock(&c)) return;
    int h = bcd(c.hour), m = bcd(c.minute);
    { static int logged; if (!logged) { char lm[64]; snprintf(lm, sizeof lm, "relogio do PS2 %02d:%02d dia %d", h, m, bcd(c.day)); nlog(lm); logged = 1; } }
    // mesma conta do Athena: time() da libcglue + diferenca medida pela internet (clock_offset.txt)
    if (net_clock_ok) { long u = (long)time(NULL) + net_clock_off - 3 * 3600; clock_min = (int)(((u / 60) % 1440 + 1440) % 1440); return; }   // hora exata da internet
    long t = (long)((time(NULL) / 60) % 1440);
    char b[32]; int off;
    if (read_file(APPDIR "clock_offset.txt", b, sizeof b) > 0 && sscanf(b, "%d", &off) == 1) t += off - 180;   // horario de Brasilia
    else t = h * 60 + m - 9 * 60 - 180;
    clock_min = (int)(((t % 1440) + 1440) % 1440);
#else
    clock_min = 20 * 60 + 47;
#endif
}

// ---------------------------------------------------------------- controle
static char padbuf[256] __attribute__((aligned(64)));
static int pad_ok;
static void pad_init(void) {
#ifndef DEMO
    padInit(0);
    pad_ok = padPortOpen(0, 0, padbuf);
#endif
}
static int rumble_ok;
static int pad_lx = 128, pad_ly = 128, pad_rx = 128, pad_ry = 128;   // 3.10: para o teste do controle
static u32 pad_read(void) {
    if (!pad_ok) return 0;
    int st = padGetState(0, 0);
    static int was_ok, bad_n;   // 3.4: aviso de controle desconectado / conectado de novo
    if (st != PAD_STATE_STABLE && st != PAD_STATE_FINDCTP1) { if (was_ok && ++bad_n == 90) { pad_lost = 1; was_ok = 0; } return 0; }
    bad_n = 0; if (!was_ok) { if (pad_lost == 2) pad_lost = 3; was_ok = 1; }
    if (!rumble_ok && st == PAD_STATE_STABLE) {   // 3.0: motores do DualShock (uma vez)
        rumble_ok = -1;
        if (padInfoAct(0, 0, -1, 0) > 0) { static char al[6] = {0, 1, 0xff, 0xff, 0xff, 0xff}; if (padSetActAlign(0, 0, al)) rumble_ok = 1; }
    }
    struct padButtonStatus b;
    if (padRead(0, 0, &b) == 0) return 0;
    {   // 3.2: analogico mexendo sozinho (o app nao usa o analogico, entao inclinado por 5 s sem botao = drift)
        static int still; extern volatile int ana_drift;
        int dx = b.ljoy_h - 128, dy = b.ljoy_v - 128, rx = b.rjoy_h - 128, ry = b.rjoy_v - 128;
        if ((b.mode >> 4) == 7) { pad_lx = b.ljoy_h; pad_ly = b.ljoy_v; pad_rx = b.rjoy_h; pad_ry = b.rjoy_v; }
        if ((b.mode >> 4) == 7 && b.btns == 0xffff && (dx * dx + dy * dy > 45 * 45 || rx * rx + ry * ry > 45 * 45)) { if (++still == 300 && !ana_drift) ana_drift = 1; }
        else still = 0;
    }
    return 0xffff ^ b.btns;
}

static void rumble_set(int big) { if (rumble_ok <= 0) return; static char ad[6] __attribute__((aligned(64))); memset(ad, 0, sizeof ad); ad[1] = big; padSetActDirect(0, 0, ad); }
static void rumble_stop(void) { if (rum_n > 0) { rum_n = 0; rumble_set(0); } }
static void rumble(int frames) {   // vibracao curta (desliga em Ajustes)
#ifndef DEMO
    if (rum_off < 0) rum_off = file_exists(APPDIR "vibrar_off.txt");
    if (rum_off || rumble_ok <= 0) return;
    rum_n = frames; rumble_set(110);
#else
    (void)frames;
#endif
}
static void rumble_tick(void) { if (rum_n > 0 && --rum_n == 0) rumble_set(0); }
// ---------------------------------------------------------------- abrir programas
static int open_mark;   // 3.2: "desligou sozinho": marca no pendrive enquanto o PS2 Console esta aberto
static void busy(const char *s) {
    if (open_mark && s[0] != 'T') { fileXioRemove(APPDIR "aberto.txt"); open_mark = 0; }   // saida normal (abrir, reiniciar, desligar)
    rect(0, 0, CW, CH, RGBA(8, 12, 28, 0x80));
    text(60, CH / 2 - 20, s, 1, RGBA(255, 255, 255, 0x80));
    present();
}
static void music_stop(void); static void wk_park(void), wk_resume(void); static void rumble_stop(void);
static Game *launch_g;   // 3.4: tela de abertura do jogo (capa grande e nome) antes de carregar
static void game_splash(Game *g);
static void launch(const char *path, int argc, char **argv) {
    rumble_stop();
    music_stop();
    if (launch_g) { game_splash(launch_g); launch_g = NULL; } else busy("Abrindo...");
    net_quiet();
    LoadELFFromFileWithPartitionNoReset(path, NULL, argc, argv);
    wk_resume();
}
static void relaunch_self(void) {
    busy("Reiniciando...");
    wk_park();
    net_quiet();
    LoadELFFromFileWithPartitionNoReset(APPDIR "ps2console.elf", NULL, 0, NULL);
    wk_resume();
}
// FreeMcBoot: ligar sem botao caia no navegador. O 1o item (pendrive) falha cedo demais no boot e o
// FreeMcBoot desiste da lista. Poe primeiro o Athena do memory card (o mesmo do R2, que funciona e
// pula sozinho para este app) e o pendrive em 2o.
// 3.5: so le (nao muda nada) como esta o boot direto do FreeMcBoot e manda no registro e no diagnostico
static char fmcb_info[420] = "nao lido";
static void fmcb_report(void) {
#ifndef DEMO
    static char b[16384]; int n = read_file("mc0:/SYS-CONF/FREEMCB.CNF", b, sizeof b - 1);
    if (n <= 0) { snprintf(fmcb_info, sizeof fmcb_info, "sem FREEMCB.CNF no mc0"); nlog("fmcb: sem FREEMCB.CNF no mc0"); return; }
    b[n] = 0; int w = 0;
    const char *keys[] = {"LK_Auto_E1", "LK_Auto_E2", "LK_Auto_E3", "OSDSYS_Skip_Disc", "Pad_Delay", "OSDSYS_Skip_Logo"};
    for (int k = 0; k < 6; k++) {
        char *p = strstr(b, keys[k]); char v[48] = "-";
        if (p) { p = strchr(p, '='); if (p) { p++; while (*p == ' ') p++; int L = 0; while (p[L] && p[L] != '\r' && p[L] != '\n' && p[L] != '"' && p[L] != '\\' && L < 46) L++; snprintf(v, sizeof v, "%.*s", L, p); } }
        if (k == 3) { char lm[200]; snprintf(lm, sizeof lm, "fmcb: %s", fmcb_info); nlog(lm); }   // registro em 2 linhas curtas (o registro corta linha longa)
        w += snprintf(fmcb_info + w, sizeof fmcb_info - w, "%s%s=%s", k ? " | " : "", keys[k] + (k < 3 ? 8 : 0), v);
    }
    w += snprintf(fmcb_info + w, sizeof fmcb_info - w, " | mc athena=%d elf=%d | pendrive elf=%d", file_exists("mc0:/PS2CONSOLE/athena.elf"), file_exists("mc0:/PS2CONSOLE/ps2console.elf"), file_exists(APPDIR "ps2console.elf"));
    { char *q = strstr(fmcb_info, "Skip_Disc"); char lm[200]; snprintf(lm, sizeof lm, "fmcb2: %s", q ? q : fmcb_info); nlog(lm); }
#endif
}
static void fix_fmcb(void) {
#ifndef DEMO
    const char *CNF = "mc0:/SYS-CONF/FREEMCB.CNF", *MASS = "mass:/APPS/PS2Console/ps2console.elf", *MC = "mc?:/PS2CONSOLE/athena.elf";
    if (!file_exists("mc0:/PS2CONSOLE/athena.elf")) return;
    static char b[16384], o[16600];
    int n = read_file(CNF, b, sizeof b);
    if (n <= 0 || !strstr(b, "CNF_version")) return;
    int has_e2 = strstr(b, "LK_Auto_E2") != NULL;
    int changed = 0, w = 0; char *line = b;
    while (line && *line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char key[32] = ""; sscanf(line, " %31[^ =\r]", key);
        const char *val = NULL;
        if (!strcmp(key, "LK_Auto_E1")) val = MASS;      // 1.0.1: FreeMcBoot de verdade abre o pendrive; o Athena do card travava
        else if (!strcmp(key, "LK_Auto_E2")) val = MC;
        if (val) {
            char want[160]; snprintf(want, sizeof want, "%s = %s", key, val);
            char cur[200]; snprintf(cur, sizeof cur, "%s", line); int L = strlen(cur); if (L && cur[L - 1] == '\r') cur[L - 1] = 0;
            if (strcmp(cur, want)) changed = 1;
            w += snprintf(o + w, sizeof o - w, "%s\n", want);
        } else w += snprintf(o + w, sizeof o - w, "%s\n", line);
        line = nl ? nl + 1 : NULL;
        if (w >= (int)sizeof o - 200) return;
    }
    if (!has_e2 && w < (int)sizeof o - 200) { w += snprintf(o + w, sizeof o - w, "LK_Auto_E2 = %s\n", MC); changed = 1; }
    if (!changed) return;
    // reler para conferir; se nao gravou certo, volta o original
    static char orig[16384]; read_file(CNF, orig, sizeof orig);
    write_file(CNF, o, 0);
    static char back[16600]; int bn = read_file(CNF, back, sizeof back);
    if (bn != w || memcmp(back, o, w)) { write_file(CNF, orig, 0); nlog("boot direto: FREEMCB.CNF nao gravou, voltei o anterior"); return; }
    nlog("boot direto: pendrive em 1o, Athena do memory card em 2o");
#endif
}
// O que roda ao ligar (com R2) e o wLaunchELF do memory card, nao o FreeMcBoot desta config.
// Entao o boot direto e pelo LaunchELF: se nada for apertado em 3 s, ele abre este app sozinho.
static void fix_ule(void) {
#ifndef DEMO
    const char *CNF = "mc0:/SYS-CONF/LAUNCHELF.CNF", *NAT = "mass:/APPS/PS2Console/ps2console.elf";
    static char b[8192], o[8400], back[8400];
    int n = read_file(CNF, b, sizeof b);
    if (n <= 0 || !strstr(b, "CNF_version")) return;
    int w = 0, changed = 0, seenA = 0, seenT = 0; char *line = b;
    while (line && *line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        int L = strlen(line); if (L && line[L - 1] == '\r') line[--L] = 0;
        char key[40] = ""; sscanf(line, " %39[^ =]", key);
        if (!strcmp(key, "LK_auto_E1")) { seenA = 1; char want[120]; snprintf(want, sizeof want, "LK_auto_E1 = %s", NAT); if (strcmp(line, want)) changed = 1; w += snprintf(o + w, sizeof o - w, "%s\r\n", want); }
        else if (!strcmp(key, "LK_auto_Timer")) { seenT = 1; if (strcmp(line, "LK_auto_Timer = 3")) changed = 1; w += snprintf(o + w, sizeof o - w, "LK_auto_Timer = 3\r\n"); }
        else w += snprintf(o + w, sizeof o - w, "%s\r\n", line);
        line = nl ? nl + 1 : NULL;
        if (w >= (int)sizeof o - 200) return;
    }
    if (!seenA || !seenT || !changed) return;
    static char orig[8192]; int on = read_file(CNF, orig, sizeof orig);
    if (!file_exists("mc0:/SYS-CONF/LAUNCHELF.BAK") && on > 0) write_file("mc0:/SYS-CONF/LAUNCHELF.BAK", orig, 0);
    write_file(CNF, o, 0);
    int bn = read_file(CNF, back, sizeof back);
    if (bn != w || memcmp(back, o, w)) { write_file(CNF, orig, 0); nlog("boot direto: LAUNCHELF.CNF nao gravou, voltei o anterior"); return; }
    nlog("boot direto: LaunchELF abre o PS2 Console sozinho em 3 s");
#endif
}
static void residue_clean(void);
static void mark_ok(void) {
    write_file(APPDIR "native_ok.txt", VERSION "\n", 0); nlog(hd ? "rodando bem (3s) em 1080i" : "rodando bem (3s)");
    fileXioRemove(APPDIR "tentativa.txt");   // 3.3: Ponto seguro: esta versao abre bem
    residue_clean();
}

static void disc_launch(void);
// 3.7: os jogos abrem pelo OPL (copia propria em opl/, baixada pela atualizacao): no jogo, L1+L2+R1+R2+SELECT+START
// volta para a copia do PS2 Console no memory card (exit_path do OPL). Neutrino fica de reserva por jogo.
#define OPL_ELF APPDIR "opl/OPNPS2LD.ELF"
#define IGR_ELF "mc0:/PS2CONSOLE/ps2console.elf"
static long fsize(const char *p); static int copy_file(const char *src, const char *dst);
static void toast(const char *s);
static int mbox(const char *title, const char *sub, const char **opt, int n);
// 3.7: no memory card fica so o lancador pequeno (abre o PS2 Console do pendrive) no lugar da copia inteira
extern unsigned char lancador_elf[]; extern unsigned int size_lancador_elf;
static int write_all(const char *p, const char *b, int n);
static int mc_loader_ok(void) { return fsize(IGR_ELF) == (long)size_lancador_elf; }
static int mc_loader_put(void) {
    fileXioMkdir("mc0:/PS2CONSOLE", 0777);
    return write_all(IGR_ELF, (const char *)lancador_elf, size_lancador_elf) == 0 && mc_loader_ok();
}
static int opl_ready(void) { static int ok = -1; static unsigned at; if (ok < 0 || clock_frame - at > 1800) { ok = fsize(OPL_ELF) > 100000; at = clock_frame; } return ok; }   // olha o pendrive no maximo a cada ~30 s
static int igr_prepare(void) {
    if (!mc_loader_ok() && !mc_loader_put()) { nlog("volta: nao gravou o lancador no memory card"); return 0; }   // a volta do jogo abre o lancador
    const char *cf = file_exists("mc0:/OPL/conf_opl.cfg") ? "mc0:/OPL/conf_opl.cfg" : "mass0:/OPL/conf_opl.cfg";
    static char b[8192]; int r = read_file(cf, b, sizeof b); if (r < 0) r = 0;
    if (strstr(b, "exit_path=" IGR_ELF)) return 1;
    if (r > 7000) { nlog("volta: conf_opl.cfg grande demais, nao mexi"); return 0; }
    char bak[64]; snprintf(bak, sizeof bak, "%.*sconf_opl.bak", (int)(strrchr(cf, '/') - cf + 1), cf);
    if (r > 0 && !file_exists(bak)) write_file(bak, b, 0);   // copia de seguranca (uma vez)
    if (cf[0] == 'm' && cf[1] == 'a') fileXioMkdir("mass0:/OPL", 0777);
    line_put(cf, "exit_path", '=', IGR_ELF);
    { char m[120]; snprintf(m, sizeof m, "volta: exit_path do OPL em %s", cf); nlog(m); }
    return 1;
}
static void fmt_dur(char *o, int n, long s) { long m = s / 60; if (m < 60) snprintf(o, n, "%ld min", m < 1 ? 1 : m); else if (m % 60) snprintf(o, n, "%ld h %ld min", m / 60, m % 60); else snprintf(o, n, "%ld h", m / 60); }
static long today_secs(void) { char b[48] = ""; long d = 0, s = 0; if (read_file(APPDIR "jogado_hoje.txt", b, sizeof b) > 0) sscanf(b, "%ld %ld", &d, &s); return d == (long)(time(NULL) / 86400) ? s : 0; }
static int lim_min = -1;   // limite_tempo.txt: minutos por dia (0 = sem limite)
static int limit_get(void) { if (lim_min < 0) { char b[8] = ""; lim_min = read_file(APPDIR "limite_tempo.txt", b, sizeof b) > 0 ? atoi(b) : 0; } return lim_min; }
static void play(Game *g) {
    if (is_disc(g)) { disc_launch(); return; }
    if (limit_get() && today_secs() >= limit_get() * 60L) {   // 3.7: passou do limite de hoje: pergunta antes
        const char *o[] = {"Jogar mesmo assim", "Voltar"}; char s[64], d[24]; fmt_dur(d, sizeof d, today_secs()); snprintf(s, sizeof s, "Voce ja jogou %s hoje", d);
        if (mbox("Limite de tempo de hoje", s, o, 2) != 0) return;
    }
    {   // 3.7: hora em que o jogo abriu (o tempo jogado e contado quando o PS2 Console abre de novo)
        char f[160], b[220]; snprintf(f, sizeof f, "%s", g->file); snprintf(b, sizeof b, "%s\n%ld\n", base_name(f), (long)time(NULL)); write_file(APPDIR "jogando.txt", b, 0);
    }
    if (!g->idTried) read_iso_id(g);
    if (!g->neu && g->id[0] && opl_ready() && (!strcmp(g->folder, "DVD") || !strcmp(g->folder, "CD"))) {
        if (igr_prepare()) {
            static char *oa[4]; static char fn[128], id[16], md[4];
            { char f[160]; snprintf(f, sizeof f, "%s", g->file); snprintf(fn, sizeof fn, "%s", base_name(f)); }
            snprintf(id, sizeof id, "%s", g->id); snprintf(md, sizeof md, "%s", g->folder);
            oa[0] = fn; oa[1] = id; oa[2] = md; oa[3] = "bdm";
            char m[200]; snprintf(m, sizeof m, "jogar pelo OPL (com volta): %s", g->title); for (char *p = m; *p; p++) if (*p == '"' || *p == '\\') *p = ' '; nlog(m);
            { char f[160]; snprintf(f, sizeof f, "%s", g->file); recent_push(base_name(f)); }
            launch_g = g;
            launch(OPL_ELF, 4, oa);
            return;
        }
        toast("Sem espaco no memory card para a volta: abrindo pelo Neutrino");
    }
    static char *argv[6];
    char m[160]; snprintf(m, sizeof m, "jogar %s", g->title); for (char *p = m; *p; p++) if (*p == '"' || *p == '\\') *p = ' '; nlog(m);
    // video do jogo (opcao -gsm do Neutrino): fp2 = 480p, 1080ix2 = 1080i; ":1" = modo de compatibilidade (field flipping)
    static const char *GSM[] = {"", "-gsm=fp2", "-gsm=fp2:1", "-gsm=1080ix2", "-gsm=1080ix2:1"};
    static char gca[16]; int n = 0;
    argv[n++] = "-cwd=mass0:/APPS/neutrino/"; argv[n++] = "-bsd=usb"; argv[n++] = g->arg; argv[n++] = "-qb";
    if (g->gsm % 5) argv[n++] = (char *)GSM[g->gsm % 5];
    if (g->gc % NGC) { snprintf(gca, sizeof gca, "-gc=%s", GC_ARG[g->gc % NGC]); argv[n++] = gca; }   // 2.8: compatibilidade escolhida no "..."
    { char f[160]; snprintf(f, sizeof f, "%s", g->file); recent_push(base_name(f)); }   // 2.8: ordem "ultimos jogados"
    launch_g = g;
    launch("mass0:/APPS/neutrino/neutrino.elf", n, argv);
}

// ---------------------------------------------------------------- tela
static const char *TABS[] = {"Jogos", "Apps", "Ajustes", "Midia", "Busca"};   // 3.8: Busca com teclado
#define NTABS 5
// Midia: fotos .jpg/.png do pendrive (pasta FOTOS e raiz)
#define MAXP 200
static char photos[MAXP][160]; static int nphotos, sel_p, photos_scanned, view_open; static GSTEXTURE ptex; static int ptex_ok, ptex_for = -1;
static void scan_photos(void) {
    nphotos = 0; photos_scanned = 1;
    const char *dirs[] = {"mass0:/FOTOS/", "mass0:/Fotos/", "mass0:/DCIM/", "mass0:/"};
    for (int d = 0; d < 4; d++) {
        int fd = fileXioDopen(dirs[d]); if (fd < 0) continue;
        iox_dirent_t e;
        while (fileXioDread(fd, &e) > 0 && nphotos < MAXP) {
            if (!(e.stat.mode & FIO_S_IFREG)) continue;
            if (!has_suffix(e.name, ".jpg") && !has_suffix(e.name, ".jpeg") && !has_suffix(e.name, ".png")) continue;
            int dup = 0;   // 3.1: FOTOS e Fotos sao a mesma pasta no pendrive: a mesma foto nao entra duas vezes
            for (int i = 0; i < nphotos && !dup; i++) if (!strcasecmp(base_name(photos[i]), e.name)) dup = 1;
            if (dup) continue;
            snprintf(photos[nphotos++], 160, "%s%s", dirs[d], e.name);
        }
        fileXioDclose(fd);
    }
}
static int tab, sel_g, sel_a, sel_s;
static float cam, grow;
static int focus, fbtn, opt_open, opt_sel, tab_fade, tab_dir;   // foco: 0 = fileira de jogos, 1 = botoes (Jogar / ...); menu de opcoes
static char msg[96]; static int msg_t;
volatile int ana_drift;
static void toast(const char *s) { strncpy(msg, s, 95); msg[95] = 0; msg_t = 150; }
// 3.2: manutencao. Guarda o dia (contado pelo relogio do PS2) em que ele disse que fez cada coisa.
static long today_days(void) { return (long)(time(NULL) / 86400); }
static long man_days(const char *f) {   // dias desde a ultima vez, -1 se nao sabe
    char b[24]; long d; if (read_file(f, b, sizeof b) <= 0 || sscanf(b, "%ld", &d) != 1) return -1;
    long n = today_days() - d; return n < 0 ? 0 : n;
}
static long man_p = -2, man_a = -2;   // lido uma vez (a tela de ajustes nao le o pendrive a cada quadro)
static void man_set(const char *f) { man_p = man_a = -2; char b[24]; snprintf(b, sizeof b, "%ld\n", today_days()); write_file(f, b, 0); }
static void man_label(char *o, int n, const char *what, long d) {
    if (d < 0) snprintf(o, n, "%s: nao sei quando (aperte se fez hoje)", what);
    else if (d < 31) snprintf(o, n, "%s: feita ha %ld dias", what, d);
    else snprintf(o, n, "%s: feita ha %ld meses", what, d / 30);
}
// 3.2: temperatura. O mechacon Dragon (slim) responde ao comando 0x03 0xEF, mas a conta para graus nao e conhecida:
// por enquanto so le o valor bruto e manda no diagnostico (sem aviso na tela), para medir no PS2 dele.
static char temp_raw[48] = "nao lido";
static int temp_c10 = -1;   // 3.4: temperatura em decimos de grau (-1 = nao sabe)
static void temp_read(void) {
#ifndef DEMO
    u8 in[1] = {0xEF}; u8 out[16] __attribute__((aligned(64))); memset(out, 0, sizeof out);
    if (sceCdApplySCmd(0x03, in, 1, out) != 1) { snprintf(temp_raw, sizeof temp_raw, "falhou"); return; }
    snprintf(temp_raw, sizeof temp_raw, "%02x %02x %02x %02x %02x %02x", out[0], out[1], out[2], out[3], out[4], out[5]);
    {   // 3.4: o diagnostico do PS2 dele deu 19 1f e 19 9f = 6431 e 6559 / 128 = 50,2 e 51,2 graus (bate com o que se ve em slims)
        int raw = (out[1] << 8) | out[2], c10 = raw * 10 / 128;
        temp_c10 = (c10 >= 100 && c10 <= 990) ? c10 : -1;
    }
#endif
}
// 3.2: disco na bandeja. Uma thread abaixo da tela olha o leitor a cada 2 s (so uma pergunta rapida ao leitor);
// quando entra um disco de PS2, le o SYSTEM.CNF, mede a leitura de 3 MB (teste da lente) e para o disco.
static int disc_kbps, disc_err;
static u8 disc_stack[16 * 1024] __attribute__((aligned(16)));
static void disc_wait(void) { while (sceCdSync(1)) usleep(2000); }
static volatile int disc_fail, disc_kind;   // 3.4: disc_kind = tipo novo para avisar na tela (a thread principal avisa)
static char disc_dbg[80] = "nenhum disco visto";   // 3.3.1: vai no diagnostico (o que o leitor respondeu)
static int disc_probe(void) {   // 0 = leu; negativo = em que passo parou (tenta de novo)
    static u8 buf[2048 * 16] __attribute__((aligned(64)));
    sceCdRMode m; memset(&m, 0, sizeof m); m.spindlctrl = SCECdSpinNom; m.datapattern = SCECdSecS2048; m.trycount = 5;
    sceCdDiskReady(0);   // 3.3.1: espera o leitor terminar de reconhecer o disco (antes procurava cedo demais e desistia)
    sceCdlFILE f; if (!sceCdSearchFile(&f, "\\SYSTEM.CNF;1")) return -1;
    if (!sceCdRead(f.lsn, 1, buf, &m)) return -2; disc_wait();
    if (sceCdGetError()) return -3;
    buf[2047] = 0; char *b = strstr((char *)buf, "cdrom0:"); if (!b) b = strstr((char *)buf, "CDROM0:"); if (!b) return -4;
    char *e = b; while (*e && *e != ';' && *e != '\r' && *e != '\n' && e - b < 56) e++;
    snprintf(disc_boot, sizeof disc_boot, "%.*s;1", (int)(e - b), b);
    char *n = strrchr(disc_boot, '\\'); n = n ? n + 1 : disc_boot + 7;
    int k = 0; while (n[k] && n[k] != ';' && k < 15) { disc_id[k] = n[k]; k++; } disc_id[k] = 0;
    // teste da lente: 1o pedaco so gira o disco; depois mede 3 MB seguidos
    int err = 0; if (!sceCdRead(16, 16, buf, &m)) err++; else disc_wait();
    clock_t t0 = clock();
    for (int i = 1; i <= 96; i++) { if (!sceCdRead(16 + i * 16, 16, buf, &m)) { err++; continue; } disc_wait(); if (sceCdGetError()) err++; }
    long ms = (long)((clock() - t0) * 1000 / CLOCKS_PER_SEC); if (ms < 1) ms = 1;
    disc_kbps = (int)(96L * 32 * 1000 / ms); disc_err = err;
    snprintf(disc_test, sizeof disc_test, "%s", err ? "leitura com erros" : disc_kbps < 500 ? "leitura lenta" : "leitura boa");
    sceCdStop(); disc_wait();
    disc_state = 1;
    return 0;
}
static void disc_thread(void *arg) {
    (void)arg; sceCdInit(SCECdINoD); int last = -1, tries = 0;
    for (;;) {
        int t = sceCdGetDiskType();
        if (t != last) { last = t; tries = 0; disc_fail = 0; snprintf(disc_dbg, sizeof disc_dbg, "tipo %02x", t); if (t > SCECdDETCTDVDD) disc_kind = t; }
        if (t == SCECdPS2CD || t == SCECdPS2CDDA || t == SCECdPS2DVD) {
            if (!disc_boot[0] && tries < 6) {   // 3.3.1: se falhar, tenta de novo (antes tentava uma vez so e desistia calado)
                int r = disc_probe(); tries++;
                snprintf(disc_dbg, sizeof disc_dbg, "tipo %02x, passo %d, erro %d, tentativa %d", t, r, sceCdGetError(), tries);
                if (r < 0 && tries == 6) disc_fail = 1;   // o registro e gravado pela thread principal (fileXio so aguenta uma)
            }
        } else if (t == SCECdNODISC && (disc_boot[0] || disc_nav)) { disc_boot[0] = 0; disc_id[0] = 0; disc_nav = 0; disc_state = 0; }
        else if (!disc_nav && !disc_boot[0] && (t == SCECdUNKNOWN || t == SCECdDVDV || t == SCECdIllegalMedia || t == SCECdPSCD || t == SCECdPSCDDA)) {
            // 3.4: copia que o leitor nao reconhece aqui, mas o navegador do PS2 abre: entra na lista e abre pelo navegador
            disc_nav = (t == SCECdPSCD || t == SCECdPSCDDA) ? 2 : 1; snprintf(disc_test, sizeof disc_test, "abre pelo navegador"); disc_state = 1;
        }
        usleep((t >= SCECdDETCT && t <= SCECdDETCTDVDD ? 500 : 2000) * 1000);   // reconhecendo: olha mais vezes
    }
}
static void disc_start(void) {
#ifndef DEMO
    ee_thread_t th; memset(&th, 0, sizeof th);
    th.func = (void *)disc_thread; th.stack = disc_stack; th.stack_size = sizeof disc_stack;
    th.gp_reg = &_gp; th.initial_priority = 0x6F;   // 3.3: logo acima da tela (a tela nunca dorme, entao 0x74 nunca rodava); quase todo o tempo ela dorme esperando o leitor
    int tid = CreateThread(&th); if (tid >= 0) StartThread(tid, NULL);
#endif
}
static const char *disc_title(void) { for (int i = 0; i < ngames; i++) if (disc_id[0] && !strcasecmp(games[i].id, disc_id)) return games[i].title; return disc_id[0] ? disc_id : "disco"; }
// 3.2: "Disco na bandeja ao ligar" = opcao Skip Disc Boot do FreeMcBoot (OSDSYS_Skip_Disc). Guarda copia (FREEMCB.BAK)
// antes da 1a mudanca, confere relendo e volta o original se nao gravou. So muda quando ele aperta o item.
static int skip_disc = -2;   // -2 nao lido, -1 sem FreeMcBoot, 0 abre o jogo, 1 abre o PS2 Console
static int skip_disc_read(void) {
    static char b[16384]; int n = read_file("mc0:/SYS-CONF/FREEMCB.CNF", b, sizeof b - 1); if (n <= 0) return -1; b[n] = 0;
    char *p = strstr(b, "OSDSYS_Skip_Disc"); if (!p) return 0; p = strchr(p, '='); return p && atoi(p + 1) == 1;
}
static int skip_disc_set(int on) {
#ifndef DEMO
    const char *CNF = "mc0:/SYS-CONF/FREEMCB.CNF";
    static char b[16384], o[16600], back[16600];
    int n = read_file(CNF, b, sizeof b - 1); if (n <= 0 || !strstr(b, "CNF_version")) return 0; b[n] = 0;
    if (!file_exists("mc0:/SYS-CONF/FREEMCB.BAK")) write_file("mc0:/SYS-CONF/FREEMCB.BAK", b, 0);
    static char orig[16384]; memcpy(orig, b, n + 1);
    int w = 0, seen = 0; char *line = b;
    while (line && *line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char key[32] = ""; sscanf(line, " %31[^ =\r]", key);
        if (!strcmp(key, "OSDSYS_Skip_Disc")) { seen = 1; w += snprintf(o + w, sizeof o - w, "OSDSYS_Skip_Disc = %d\n", on); }
        else w += snprintf(o + w, sizeof o - w, "%s\n", line);
        line = nl ? nl + 1 : NULL;
        if (w >= (int)sizeof o - 200) return 0;
    }
    if (!seen) w += snprintf(o + w, sizeof o - w, "OSDSYS_Skip_Disc = %d\n", on);
    write_file(CNF, o, 0);
    int bn = read_file(CNF, back, sizeof back);
    if (bn != w || memcmp(back, o, w)) { write_file(CNF, orig, 0); nlog("pular disco: FREEMCB.CNF nao gravou, voltei o anterior"); return 0; }
    nlog(on ? "pular disco: ligado" : "pular disco: desligado");
#else
    (void)on;
#endif
    return 1;
}
static void disc_launch(void) {
#ifndef DEMO
    if (disc_nav && !disc_boot[0]) { nlog("disco: jogar copia (ainda abre pelo navegador)"); toast("Esta copia ainda abre so pelo navegador do PS2. Estou ajustando o Jogar"); return; }   // 3.4.1: chamar o navegador reiniciava o PS2 Console
    if (!disc_boot[0]) { toast("Coloque um disco de PS2 na bandeja"); return; }
    static char *av[1]; av[0] = disc_boot; rumble_stop(); music_stop(); busy("Abrindo o disco..."); net_quiet(); SifExitRpc(); LoadExecPS2("rom0:PS2LOGO", 1, av);
#endif
}
// 3.3: limpeza de residuos. So dentro das pastas do PS2 Console (pendrive e memory card) e so o que e lixo
// conhecido: temporarios, gravacao pela metade e marcas de versoes antigas. Nunca saves, capas, fotos, musicas ou outros programas.
static void residue_clean(void) {
    const char *dirs[] = {APPDIR, "mc0:/PS2CONSOLE/"}; int n = 0;
    for (int d = 0; d < 2; d++) {
        int fd = fileXioDopen(dirs[d]); if (fd < 0) continue;
        char (*del)[64] = malloc(32 * 64); int k = 0; iox_dirent_t e;
        if (!del) { fileXioDclose(fd); continue; }
        while (fileXioDread(fd, &e) > 0) {
            if (e.stat.mode & FIO_S_IFDIR) continue;
            const char *x = strrchr(e.name, '.');
            int junk = (x && (!strcasecmp(x, ".tmp") || !strcasecmp(x, ".part"))) || !strcmp(e.name, "ps2console_novo.elf");
            if (junk && k < 32) snprintf(del[k++], 64, "%s", e.name);
        }
        fileXioDclose(fd);
        for (int i = 0; i < k; i++) { char p[160]; snprintf(p, sizeof p, "%s%s", dirs[d], del[i]); if (fileXioRemove(p) >= 0) n++; }
        free(del);
    }
    { char b[16] = ""; if (read_file(PREV_VER, b, sizeof b - 1) > 0 && !strncmp(b, VERSION, strlen(VERSION)) && (b[strlen(VERSION)] == '\n' || !b[strlen(VERSION)])) { fileXioRemove(PREV_ELF); fileXioRemove(PREV_VER); n++; } }   // anterior igual a esta: nao serve
    if (n) { char m[64]; snprintf(m, sizeof m, "limpeza: %d residuos apagados", n); nlog(m); }
}
// 3.3: aviso de manutencao: caixa preta de quinas redondas com o icone de aviso, que espera a resposta.
// Volta -1 se ele apertar O (pergunta de novo daqui a 30 dias).
static void background(void); static void topbar(void);
static void tri(float x0, float y0, float x1, float y1, float x2, float y2, u64 c);
static float stars(float x, float cy, float r, int n, u64 on, u64 off);
static int mbox_eat;   // 3.3.1: o loop principal ignora o controle ate todos os botoes soltarem
static void background(void); static void topbar(void);
static void game_splash(Game *g) {
    if (open_mark) { fileXioRemove(APPDIR "aberto.txt"); open_mark = 0; }   // saida normal
    int has = cover_ok && cover_for >= 0 && cover_for < ngames && &games[cover_for] == g;
    for (int f = 0; f <= 36; f++) {
        float k = f / 18.0f; if (k > 1) k = 1; k = 1 - (1 - k) * (1 - k);
        int a = (int)(0x80 * k);
        rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x80));
        float sz = CH * 0.52f, x = CW / 2 - sz / 2, y = CH * 0.16f - (1 - k) * 12;
        if (has) {
            float side = cover.Width < cover.Height ? cover.Width : cover.Height;
            float v0 = cover.Height - side; if (v0 > cover.Height * 0.12f) v0 = cover.Height * 0.12f;
            tex_rrect(&cover, x, y, sz, sz, 22, (cover.Width - side) / 2, v0, side, side, RGBA(255, 255, 255, a));
        } else rrect(x, y, sz, sz, 22, RGBA(g->r, g->g, g->b, a));
        char nm[132]; fit(nm, g->title, CW - 120, 1);
        text_c(CW / 2, y + sz + 22, nm, 1, RGBA(255, 255, 255, a));
        text_c(CW / 2, y + sz + 30 + line_h(1), "Abrindo...", 0, RGBA(154, 166, 200, a));
        present();
    }
}
// 3.4: caixa de leitura (novidades): mesma caixa preta do aviso, so com X para fechar
static void info_box(const char *title, const char **ln, int n) {
    u32 old = 0xFFFF;
    for (int f = 0; f < 60 * 120; f++) {
        u32 now = pad_read(), p = now & ~old; old = now;
#ifdef DEMO
        p = f == 7000 ? PAD_CROSS : 0;
#endif
        if (p & (PAD_CROSS | PAD_CIRCLE)) { for (int k = 0; k < 90 && pad_read(); k++) { background(); topbar(); present(); } mbox_eat = 1; return; }
        background(); topbar();
        rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x40));
        TS = 0.86f; float lh = line_h(0) + 3; TS = 1;
        float w = 520, h = 84 + line_h(1) + n * lh, x = CW / 2 - w / 2, y = CH / 2 - h / 2 + 16;   // a TV (e o emulador) cortam as bordas
        rrect(x, y, w, h, 22, RGBA(0, 0, 0, 0x78));
        text(x + 30, y + 16, title, 1, RGBA(255, 255, 255, 0x80));
        TS = 0.86f;
        for (int i = 0; i < n; i++) { char t[132]; fit(t, ln[i], w - 60, 0); text(x + 30, y + 28 + line_h(1) / 0.86f + i * lh, t, 0, ln[i][0] == '-' ? RGBA(235, 240, 255, 0x80) : RGBA(154, 166, 200, 0x80)); }
        TS = 1;
        btn(x + w - 130, y + h - 24, B_CROSS, "Fechar");
        present();
    }
}
// 3.6: saves no memory card (so le): pastas de jogo e quanto cada uma ocupa
static long alarm_at;   // 3.6: hora (time) em que o alarme toca; 0 = desligado
// 3.11: Saves no memory card pelo servidor do memory card (libmc), como o wLaunchELF faz.
// Antes lia as pastas do cartao pelo fileXio por cima do MCMAN da ROM, e no PS2 de verdade isso travava.
#ifndef MC_ATTR_SUBDIR
#define MC_ATTR_SUBDIR 0x0020
#endif
static int mcx_ok;   // 0 nao tentou, 1 pronto, -1 falhou
static sceMcTblGetDir mcx_t[64] __attribute__((aligned(64))), mcx_s[64] __attribute__((aligned(64)));
static int mcx_dir(const char *pat, sceMcTblGetDir *t, int max) { int r = -1; if (mcGetDir(0, 0, pat, 0, max, t) != 0) return -1; mcSync(0, NULL, &r); return r; }
static void saves_box(void) {
    static char ln[14][72]; static const char *lp[14]; int n = 0;
    typedef struct { char name[40]; long kb; } Sv; static Sv sv[64]; int ns = 0; long tot = 0, pk = 0, ok_ = 0;
    if (!mcx_ok) { mcx_ok = mcInit(MC_TYPE_MC) >= 0 ? 1 : -1; nlog(mcx_ok > 0 ? "saves: servidor do memory card pronto" : "saves: servidor do memory card falhou"); }
    int type = 0, fr = 0, fmt = 0, r = -99;
    if (mcx_ok > 0 && mcGetInfo(0, 0, &type, &fr, &fmt) == 0) mcSync(0, NULL, &r);
    if (mcx_ok < 0 || r < -1 || type != 2) { lp[0] = "Memory card 1 nao encontrado (ou nao e de PS2)"; info_box("Saves no memory card", lp, 1); return; }
    int nd = mcx_dir("/*", mcx_t, 64);
    { char m[64]; snprintf(m, sizeof m, "saves: %d itens no cartao, %d KB livres", nd, fr); nlog(m); }
    const char *sys[] = {"BOOT", "SYS-CONF", "PS2CONSOLE", "OPL", "APPS", "BAEXEC", "BEEXEC", "BIEXEC", "BCEXEC", "BXEXEC", "FORTUNA", "PS2BBL"};
    for (int i = 0; i < nd && ns < 64; i++) {
        const char *nm = (const char *)mcx_t[i].EntryName;
        if (!(mcx_t[i].AttrFile & MC_ATTR_SUBDIR) || nm[0] == '.') continue;
        char pat[48]; snprintf(pat, sizeof pat, "/%.31s/*", nm); long b = 0; int k = mcx_dir(pat, mcx_s, 64);
        for (int j = 0; j < k; j++) if (!(mcx_s[j].AttrFile & MC_ATTR_SUBDIR)) b += mcx_s[j].FileSizeByte;
        long kb = (b + 1023) / 1024;
        int skip = 0; for (int q = 0; q < 12; q++) if (!strncasecmp(nm, sys[q], strlen(sys[q]))) skip = 1;
        if (skip) { if (!strncasecmp(nm, "PS2CONSOLE", 10)) pk += kb; else ok_ += kb; continue; }
        snprintf(sv[ns].name, sizeof sv[ns].name, "%s", nm); sv[ns].kb = kb; tot += kb; ns++;
    }
    for (int i = 0; i < ns; i++) for (int j = i + 1; j < ns; j++) if (sv[j].kb > sv[i].kb) { Sv t = sv[i]; sv[i] = sv[j]; sv[j] = t; }
    snprintf(ln[n], 72, "Livre: %d KB de 8000 KB", fr); lp[n] = ln[n]; n++;
    snprintf(ln[n], 72, "Saves: %d, %ld KB. PS2 Console: %ld KB. Outros: %ld KB", ns, tot, pk, ok_); lp[n] = ln[n]; n++;
    for (int i = 0; i < ns && n < 11; i++) {
        const char *nm = sv[i].name; char id[16] = "";   // pasta tipo BASLUS-21678...: acha o nome do jogo pelo codigo
        if (strlen(nm) >= 12) snprintf(id, sizeof id, "%.4s_%.3s.%.2s", nm + 2, nm + 7, nm + 10);
        for (int g = 0; g < ngames && id[0]; g++) if (!strcasecmp(games[g].id, id)) { nm = games[g].title; break; }
        snprintf(ln[n], 72, "- %.48s: %ld KB", nm, sv[i].kb); lp[n] = ln[n]; n++;
    }
    if (ns > 9) { snprintf(ln[n], 72, "e mais %d", ns - 9); lp[n] = ln[n]; n++; }
    info_box("Saves no memory card", lp, n);
}
// 3.6: armazenamento: os jogos que mais ocupam o pendrive
static void storage_box(void) {
    static char ln[14][72]; static const char *lp[14]; int n = 0; float tot = 0;
    static int ix[256]; int m = 0;
    for (int i = 0; i < ngames && m < 256; i++) if (!is_disc(&games[i])) { ix[m++] = i; tot += games[i].gb; }
    for (int i = 0; i < m; i++) for (int j = i + 1; j < m; j++) if (games[ix[j]].gb > games[ix[i]].gb) { int t = ix[i]; ix[i] = ix[j]; ix[j] = t; }
    snprintf(ln[n], 72, "%d jogos, %.1f GB no pendrive", m, tot); lp[n] = ln[n]; n++;
    for (int i = 0; i < m && n < 12; i++) { snprintf(ln[n], 72, "- %.48s: %.1f GB", games[ix[i]].title, games[ix[i]].gb); lp[n] = ln[n]; n++; }
    info_box("Armazenamento dos jogos", lp, n);
}
static const char *NEWS34[] = {
    "3.8: Ajustes em categorias, como no PS5",
    "3.8: Busca em aba propria, com teclado na tela",
    "3.8: Musica na aba Midia; pastas no quadrado da aba Jogos",
    "- Jogos abrem pelo OPL e voltam (L1+L2+R1+R2+SELECT+START)",
    "- Tempo jogado, limite por dia, ficha do jogo e pastas",
    "- Musica em todo o console, clima, busca e 3 perfis",
    "- Central com favoritos, backup dos saves, acessibilidade",
    "- Nota da critica (IGDB) em estrelas de verdade",
    "- Ajustes: saves no memory card, com o tamanho",
    "- Ajustes: armazenamento dos jogos no pendrive",
    "- Ajustes: alarme de 15 min, 30 min ou 1 h",
    "- Ajustes: consertar boot direto do FreeMcBoot",
    "3.5: nota em estrelas e ordem por nota",
    "3.5: copia que o leitor nao le sai da lista",
    "- Memory card: so um lancador pequeno, mais espaco para saves"};
#define NNEWS34 12
static void news_box(void) { info_box("Novidades da versao " VERSION, NEWS34, NNEWS34); }
static int mbox(const char *title, const char *sub, const char **opt, int n) {
    int sel = 0; u32 old = 0xFFFF;
    for (int f = 0; f < 60 * 120; f++) {
        u32 now = pad_read(), p = now & ~old; old = now;
#ifdef DEMO
        p = f == 1200 ? PAD_CROSS : (f == 300 ? PAD_DOWN : 0);
#endif
        if (p & PAD_UP) sel = (sel + n - 1) % n;
        if (p & PAD_DOWN) sel = (sel + 1) % n;
        if (p & (PAD_CROSS | PAD_CIRCLE)) {   // 3.3.1: espera soltar o botao, senao o mesmo aperto abria o jogo atras da caixa
            for (int k = 0; k < 90 && pad_read(); k++) { background(); topbar(); present(); }
            mbox_eat = 1;
            return (p & PAD_CROSS) ? sel : -1;
        }
        background(); topbar();
        rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x40));
        float lh = line_h(0) + 14, w = 520, h = 116 + line_h(1) + n * lh, x = CW / 2 - w / 2, y = CH / 2 - h / 2;
        rrect(x, y, w, h, 22, RGBA(0, 0, 0, 0x78));
        float ix = x + 44, iy = y + 40;   // icone de aviso: triangulo amarelo com "!"
        tri(ix, iy - 20, ix + 22, iy + 18, ix - 22, iy + 18, RGBA(255, 196, 60, 0x80));
        rect(ix - 2, iy - 8, 4, 15, RGBA(0, 0, 0, 0x80)); rect(ix - 2, iy + 10, 4, 4, RGBA(0, 0, 0, 0x80));
        text(x + 84, y + 22, title, 1, RGBA(255, 255, 255, 0x80));
        text(x + 84, y + 26 + line_h(1), sub, 0, RGBA(184, 194, 224, 0x80));
        float oy = y + 52 + line_h(1) + line_h(0);
        for (int i = 0; i < n; i++) {
            if (i == sel) rrect(x + 24, oy + i * lh - 6, w - 48, lh - 2, 12, RGBA(255, 255, 255, 0x80));
            text(x + 44, oy + i * lh, opt[i], 0, i == sel ? RGBA(10, 12, 20, 0x80) : RGBA(235, 240, 255, 0x80));
        }
        { float bx = x + w - 300, by = y + h - 26; bx = btn(bx, by, B_CROSS, "Escolher"); btn(bx + 10, by, B_CIRCLE, "Depois"); }
        present();
    }
    return -1;
}
static void man_set_ago(const char *f, long ago) { man_p = man_a = -2; char b[24]; snprintf(b, sizeof b, "%ld\n", today_days() - ago); write_file(f, b, 0); }
static void man_later(void) { char b[24]; snprintf(b, sizeof b, "%ld\n", today_days()); write_file(APPDIR "manut_perguntado.txt", b, 0); }
static int auto_diag;   // 3.3: travou da ultima vez: manda o diagnostico sozinho quando a internet ligar
static void maint_check(void) {   // um aviso so ao abrir, o mais importante primeiro (nada fica rodando)
    temp_read(); { char lm[96]; snprintf(lm, sizeof lm, "temperatura %d,%d graus (bruta %s)", temp_c10 / 10, temp_c10 % 10, temp_raw); nlog(lm); }
    if (temp_c10 >= 650) { char m[96]; snprintf(m, sizeof m, "O PS2 esta quente (%d graus): veja a ventoinha e a poeira", temp_c10 / 10); toast(m); return; }   // 3.4
    int fell = file_exists(APPDIR "aberto.txt");
    write_file(APPDIR "aberto.txt", "1\n", 0); open_mark = 1;
    { char b[16] = ""; if (read_file(APPDIR "ponto_seguro_voltou.txt", b, sizeof b - 1) > 0) { b[strcspn(b, "\r\n")] = 0; fileXioRemove(APPDIR "ponto_seguro_voltou.txt");
        char m[96]; snprintf(m, sizeof m, "A versao %s nao abriu bem: voltei para esta sozinho", b); toast(m); auto_diag = 1; return; } }
    if (fell) { nlog("desligou ou travou da ultima vez"); auto_diag = 1; toast("Da ultima vez o PS2 travou ou desligou sozinho: vou mandar o diagnostico"); return; }
#ifndef DEMO
    sceCdCLOCK c;
    if (sceCdReadClock(&c) && bcd(c.year) < 20) { toast("A data do PS2 voltou: a bateria do relogio pode estar fraca"); return; }
#endif
    if (man_days(APPDIR "manut_perguntado.txt") >= 0 && man_days(APPDIR "manut_perguntado.txt") < 30) return;   // respondeu "Depois" ha pouco
    long p = man_days(APPDIR "manut_poeira.txt"), a = man_days(APPDIR "manut_almofada.txt");
    if (p < 0) {
        const char *o[] = {"Menos de 6 meses", "Entre 6 meses e 1 ano", "Mais de 1 ano", "Nao sei"}; const long ago[] = {90, 270, 400};
        int r = mbox("Manutencao do PS2", "Quando foi a ultima limpeza de poeira?", o, 4);
        if (r < 0 || r == 3) { man_later(); if (r == 3) toast("Sem saber, vale fazer a limpeza. Depois anote em Ajustes"); return; }
        man_set_ago(APPDIR "manut_poeira.txt", ago[r]); p = ago[r];
        if (p > 180) { toast("Ja passou de 6 meses: vale fazer a limpeza de poeira"); return; }
    } else if (p > 180) {
        const char *o[] = {"Fiz a limpeza agora", "Lembrar depois"};
        int r = mbox("Limpeza de poeira", "Ja passou de 6 meses da ultima limpeza", o, 2);
        if (r == 0) { man_set(APPDIR "manut_poeira.txt"); toast("Anotado. Aviso de novo em 6 meses"); } else man_later();
        return;
    }
    if (a < 0) {
        const char *o[] = {"Menos de 1 ano", "Entre 1 e 2 anos", "Mais de 2 anos", "Nao sei"}; const long ago[] = {180, 545, 800};
        int r = mbox("Manutencao do PS2", "Quando trocou a almofada termica?", o, 4);
        if (r < 0 || r == 3) { man_later(); if (r == 3) toast("A almofada termica e trocada a cada 2 anos. Anote em Ajustes"); return; }
        man_set_ago(APPDIR "manut_almofada.txt", ago[r]);
        if (ago[r] > 730) toast("Ja passou de 2 anos: vale trocar a almofada termica");
    } else if (a > 730) {
        const char *o[] = {"Troquei agora", "Lembrar depois"};
        int r = mbox("Almofada termica", "Ja passou de 2 anos da ultima troca", o, 2);
        if (r == 0) { man_set(APPDIR "manut_almofada.txt"); toast("Anotado. Aviso de novo em 2 anos"); } else man_later();
    }
}


// Fundo: o 1080i do PS2 so tem 16 bits de cor, entao degrades escuros viravam blocos.
// Agora so cores chapadas: capa + veu escuro uniforme, ou (Apps/Ajustes) um azul escuro com
// "bolhas" de luz grandes e translucidas andando devagar, como a tela inicial do PS5.
static void background(void) {
    static unsigned bt; bt += fdt;
    u32 fdc = fdt > 2 ? 2 : fdt;   // 3.1: se a tela travou, a transicao nao pula de uma vez (era a piscada)
    rect(0, 0, CW, CH, RGBA(8, 12, 30, 0x80));
    // troca de jogo: a capa anterior continua ate a nova carregar e aparecer por cima (sem piscar o azul)
    if (tab == 0 && (cover_ok || prev_ok)) {
        if (cover_fade < 1 && cover_ok) { cover_fade += fdc / 20.0f; if (cover_fade > 1) cover_fade = 1; }
        float fa = 1 - (1 - cover_fade) * (1 - cover_fade);
        int carousel = nsnaps > 0 && cover_ok;
        // 2.5: jogo com prints fica com o fundo anterior ate o 1o print abrir (antes a capa grande aparecia antes do carrossel)
        int waiting = cover_ok && cover_for >= 0 && games[cover_for].id[0] && nsnaps == 0 && snaps_k < 2;
        if (!waiting && cover_ok && snap_fade < 1) { snap_fade += fdc / 30.0f; if (snap_fade > 1) snap_fade = 1; }   // fundo novo entra por cima do anterior
        float nf = prev_ok ? snap_fade : fa;
        if (prev_ok && (!cover_ok || nf < 1)) {
            float vh = prevc.Width * CH / CW; if (vh > prevc.Height) vh = prevc.Height;
            tex_part(&prevc, 0, 0, CW, CH, 0.5f, 0.5f, prevc.Width - 1, vh - 1, RGBA(230, 230, 230, 0x80));
        }
        if (cover_ok && ((!carousel && (!waiting || !prev_ok)) || (carousel && !prev_ok && snap_fade < 1))) {   // capa so para jogo sem print
            GSTEXTURE *bg = &cover;
            float vh = bg->Width * CH / CW; if (vh > bg->Height) vh = bg->Height;
            tex_part(bg, 0, 0, CW, CH, 0.5f, 0.5f, bg->Width - 1, vh - 1, RGBA(230, 230, 230, (int)(0x80 * (carousel ? fa : nf))));
        }
        if (cover_ok && prev_ok && !waiting && nf >= 1) { img_free(&prevc); prev_ok = 0; }
        if (carousel) {   // carrossel: uma imagem por vez (duas grandes juntas faltavam memoria de video e piscava)
            snap_t += fdc;
            unsigned per = 420; int a = (snap_t / per) % nsnaps; float ph = (snap_t % per) / (float)per;
            float al = fa * snap_fade;
            if (nsnaps > 1) { if (ph < 0.06f && snap_t >= per) al *= ph / 0.06f; else if (ph > 0.94f) al *= (1 - ph) / 0.06f; }   // apaga e acende suave
            GSTEXTURE *t = &snaps[a];
            float z = 1 + 0.06f * ph, w = CW * z, h = CH * z;   // zoom bem devagar
            float vh = t->Width * CH / CW; if (vh > t->Height) vh = t->Height; float v0 = (t->Height - vh) / 2;
            tex_part(t, (CW - w) / 2, (CH - h) / 2, w, h, 0.5f, v0 + 0.5f, t->Width - 1, vh - 1, RGBA(230, 230, 230, (int)(0x80 * al)));
        }
        rect(0, 0, CW, CH, RGBA(6, 8, 20, 0x34));   // veu uniforme: o texto le bem e nao forma faixas
        return;
    }
    if (black_on()) { rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x80)); return; }   // 3.4: fundo preto (mais leve: sem as bolhas)
    static const float B[4][6] = {   // x, y, raio, r, g, b
        {0.82f, 0.18f, 230, 40, 90, 220}, {0.62f, 0.78f, 260, 70, 40, 190}, {0.12f, 0.95f, 200, 20, 110, 200}, {0.95f, 0.70f, 150, 110, 60, 230}};
    for (int i = 0; i < 4; i++) {
        float t = bt * 0.004f + i * 1.7f;
        float x = CW * B[i][0] + sinf(t) * 30, y = CH * B[i][1] + cosf(t * 0.8f) * 20;
        circle(x, y, B[i][2], RGBA((int)B[i][3], (int)B[i][4], (int)B[i][5], 0x1C));
        circle(x, y, B[i][2] * 0.6f, RGBA((int)B[i][3], (int)B[i][4], (int)B[i][5], 0x14));
    }
}

static int clk12 = -1;   // 2.7: relogio de 12 horas (relogio_12h.txt)
static void topbar(void) {
    float x = 48, tx = 48, tw = 40;
    for (int i = 0; i < NTABS; i++) {
        u64 c = i == tab ? RGBA(255, 255, 255, 0x80) : RGBA(154, 166, 200, 0x80);
        text(x, 20, TABS[i], 0, c);
        if (i == tab) { tx = x; tw = text_w(TABS[i], 0); }
        x += text_w(TABS[i], 0) + 24;   // 3.8: 5 abas (cabe o clima)
    }
    {   // tracinho embaixo da aba desliza ate a aba nova
        static float ux = -1, uw;
        if (ux < 0) { ux = tx; uw = tw; }
        ux += (tx - ux) * 0.3f; uw += (tw - uw) * 0.3f;
        pill(ux, 22 + line_h(0), uw, 3, RGBA(255, 255, 255, 0x80));
    }
    if (clock_min >= 0) {
        char c[12]; int hh = clock_min / 60, mm = clock_min % 60;
        if (clk12 > 0) snprintf(c, sizeof c, "%d:%02d %s", hh % 12 ? hh % 12 : 12, mm, hh < 12 ? "AM" : "PM");
        else snprintf(c, sizeof c, "%02d:%02d", hh, mm);
        text_r(CW - 48, 20, c, 0, RGBA(255, 255, 255, 0x80));
        float cx0 = CW - 48 - text_w(c, 0);
        if (net_state == 2) circle(cx0 - 14, 20 + line_h(0) / 2, 4, RGBA(80, 220, 140, 0x80));
        // perfil: bolinha colorida com a inicial (como o avatar do PS5)
        float ax = cx0 - 46, ay = 20 + line_h(0) / 2;
        { static int wx_off = -1; if (wx_off < 0 || clock_frame % 600 == 0) wx_off = file_exists(APPDIR "clima_off.txt");   // 3.7: clima perto do relogio
          if (!wx_off && wx_txt[0]) { float wx = ax - 26; TS = 0.6f; text_r(wx, 17, "o", 0, RGBA(220, 226, 245, 0x80)); float ow = text_w("o", 0); TS = 1; text_r(wx - ow - 1, 20, wx_txt, 0, RGBA(220, 226, 245, 0x80)); } }
        circle(ax, ay, 15, RGBA(255, 255, 255, 0x80));
        avatar(ax, ay, 13.5f, 0, 1, 0x80);
    }
}

// ponto no contorno de um quadrado arredondado (d = distancia andada no contorno)
static void rr_point(float x, float y, float w, float h, float r, float d, float *px, float *py) {
    float sw = w - 2 * r, sh = h - 2 * r, q = 1.5708f * r, P = 2 * sw + 2 * sh + 4 * q;
    d = fmodf(d, P); if (d < 0) d += P;
    float a;
    if (d < sw) { *px = x + r + d; *py = y; return; } d -= sw;
    if (d < q) { a = -1.5708f + d / r; *px = x + w - r + cosf(a) * r; *py = y + r + sinf(a) * r; return; } d -= q;
    if (d < sh) { *px = x + w; *py = y + r + d; return; } d -= sh;
    if (d < q) { a = d / r; *px = x + w - r + cosf(a) * r; *py = y + h - r + sinf(a) * r; return; } d -= q;
    if (d < sw) { *px = x + w - r - d; *py = y + h; return; } d -= sw;
    if (d < q) { a = 1.5708f + d / r; *px = x + r + cosf(a) * r; *py = y + h - r + sinf(a) * r; return; } d -= q;
    if (d < sh) { *px = x; *py = y + h - r - d; return; } d -= sh;
    a = 3.1416f + d / r; *px = x + r + cosf(a) * r; *py = y + r + sinf(a) * r;
}
// brilho que corre em volta da capa (como no PS5): uma "cauda" de pontinhos claros
static void glow_ring(float x, float y, float s, float r) {
    // faixa de luz continua correndo pela borda: ponta forte, cauda apagando, halo em volta
    float P = 4 * (s - 2 * r) + 6.2832f * r, head = fmodf(anim_t * 1.6f, P), L = P * 0.30f;
    for (float d = 0; d < L; d += 4.0f) {         // halo largo e fraco
        float px, py; rr_point(x, y, s, s, r, head - d, &px, &py);
        float k = 1 - d / L;
        circle(px, py, 7 + 3 * k, RGBA(120, 180, 255, (int)(0x18 * k)));
    }
    for (float d = 0; d < L; d += 1.3f) {         // linha de luz
        float px, py; rr_point(x, y, s, s, r, head - d, &px, &py);
        float k = 1 - d / L;
        circle(px, py, 1.6f + 1.4f * k, RGBA(200 + (int)(55 * k), 230 + (int)(25 * k), 255, (int)(0x80 * k * k) + 6));
    }
}

// reflexo do PS5: uma faixa de luz diagonal que passa pela capa (do canto de cima/esquerda para baixo/direita)
static unsigned sheen_t0;   // quando a capa foi escolhida
static void sheen(float x, float y, float s, float r) {
    // PS5: ao focar o jogo, um reflexo de luz cruza a capa uma vez, na diagonal, rapido e suave
    unsigned f = (anim_t - sheen_t0) % 480;           // repete a cada ~8 s enquanto ficar parado
    if (f > 34) return;
    float k = f / 34.0f; k = 1 - (1 - k) * (1 - k) * (1 - k);   // sai rapido e freia no fim
    float o = 64 - k * 64;
    int al = (int)(0x70 * (f < 6 ? f / 6.0f : 1) * (f > 28 ? (34 - f) / 6.0f : 1));
    tex_rrect(&tex_sh, x, y, s, s, r, o, o, 64, 64, RGBA(255, 255, 255, al));
}
// brilho que corre pelo contorno da capa: uma luz branca suave e longa dando a volta devagar
// feixe do PS5: uma faixa de luz horizontal e larga que desce pela capa inteira, de cima para baixo
static __attribute__((unused)) void beam(float x, float y, float s, float r) {
    unsigned f = (anim_t - sheen_t0) % 300;   // passa ao escolher o jogo e repete a cada ~5 s
    if (f > 45) return;
    float k = f / 45.0f; k = k * k * (3 - 2 * k);
    float o = 64 - k * 64;                          // janela desce: a faixa vai do alto ate embaixo
    int al = (int)(0x78 * (f < 8 ? f / 8.0f : 1) * (f > 37 ? (45 - f) / 8.0f : 1));
    tex_rrect(&tex_bm, x, y, s, s, r, 32, o, 64, 64, RGBA(255, 255, 255, al));
}
// aperto do X (video do PS5): a capa acende por dentro (~0,35 s), apaga (~0,35 s) e so entao o jogo abre
#define PRESS_UP 21
#define PRESS_LEN 42
static int press_f = -1, press_g;
static float press_k(void) {
    if (press_f < 0) return 0;
    float k = press_f < PRESS_UP ? press_f / (float)PRESS_UP : 1 - (press_f - PRESS_UP) / (float)(PRESS_LEN - PRESS_UP);
    if (k < 0) k = 0; return k * k * (3 - 2 * k);
}
static void press_glow(float x, float y, float s, float r) {
    float k = press_k(); if (k <= 0) return;
    tex_rrect(&tex_pg, x, y, s, s, r, 0, 0, 128, 128, RGBA(255, 255, 255, (int)(0x5C * k)));
}
static void outline_gleam(float x, float y, float s, float r) {
    float P = 4 * (s - 2 * r) + 6.2832f * r, head = fmodf(anim_t * (P / 200.0f), P), L = P * 0.35f;
    for (float d = 0; d < L; d += 1.0f) {
        float px, py; rr_point(x, y, s, s, r, head - d, &px, &py);
        float k = d / L, w = k < 0.5f ? k * 2 : (1 - k) * 2;   // claro no meio, suave nas pontas
        circle(px, py, 1.7f, RGBA(255, 255, 255, (int)(0x70 * w * w)));
    }
}
static const char *GSM_NAME[] = {"original", "480p", "480p (compativel)", "1080i", "1080i (compativel)"};
static const char *OPT[] = {"Jogar", "", "", "", "Renomear", "", "", "Recarregar jogos e capas", "", "Ficha do jogo", "Fechar"};
#define NOPT 11
static void overlays(void);
static void control_center(void);
static void draw_media(void);
// disco de vinil girando com a capa do jogo no meio (selo), como um "tocando agora"
static void tex_disc(GSTEXTURE *t, float cx, float cy, float r, float ang, float u0, float v0, float sd, u64 c) {
    tbind(t); cx += DX;
    float mu = u0 + sd / 2, mv = v0 + sd / 2;
    for (int i = 0; i < 24; i++) {
        float a0 = i * 0.261799f, a1 = (i + 1) * 0.261799f;
        float x0 = cx + cosf(a0) * r, y0 = cy + sinf(a0) * r, x1 = cx + cosf(a1) * r, y1 = cy + sinf(a1) * r;
        float tu0 = mu + cosf(a0 - ang) * sd / 2, tv0 = mv + sinf(a0 - ang) * sd / 2, tu1 = mu + cosf(a1 - ang) * sd / 2, tv1 = mv + sinf(a1 - ang) * sd / 2;
        gsKit_prim_triangle_texture(gs, t, cx * SX, cy * SY, mu, mv, x0 * SX, y0 * SY, tu0, tv0, x1 * SX, y1 * SY, tu1, tv1, 2, c);
    }
}
// "PS2" com letras geometricas proprias (tracos arredondados), centrado em (cx, cy)
static void ps2_mark(float cx, float cy, float h, u64 c) {
    float t = h * 0.22f, w = h * 0.7f, g = h * 0.24f, r = t / 2, x = cx - (3 * w + 2 * g) / 2, y = cy - h / 2, m = y + h / 2 - t / 2;
    // P
    rrect(x, y, t, h, r, c); rrect(x, y, w, t, r, c); rrect(x + w - t, y, t, h * 0.6f, r, c); rrect(x, y + h * 0.6f - t, w, t, r, c);
    x += w + g;   // S
    rrect(x, y, w, t, r, c); rrect(x, y, t, h / 2 + t / 2, r, c); rrect(x, m, w, t, r, c); rrect(x + w - t, m, t, h / 2 + t / 2, r, c); rrect(x, y + h - t, w, t, r, c);
    x += w + g;   // 2
    rrect(x, y, w, t, r, c); rrect(x + w - t, y, t, h / 2 + t / 2, r, c); rrect(x, m, w, t, r, c); rrect(x, m, t, h / 2 + t / 2, r, c); rrect(x, y + h - t, w, t, r, c);
}
static void draw_vinyl(float x, float cy, GSTEXTURE *ct) {
    if (!MUS_ON || mus_for != sel_g) return;
    float k = mus_gain; if (k < 0.02f) return;
    float e = 1 - (1 - k) * (1 - k) * (1 - k);                          // entrada suave (ease-out)
    int a = (int)(0x80 * e);
    mus_ang += 0.045f * e; if (mus_ang > 6.2832f) mus_ang -= 6.2832f;  // acelera como um toca-discos ao ligar
    float r = 27 * (0.7f + 0.3f * e), dx = x + 27 - 14 * (1 - e);        // desliza e cresce ao aparecer
    circle(dx + 1, cy + 2, r + 2, RGBA(0, 0, 0, a / 2));               // sombra
    circle(dx, cy, r, RGBA(14, 14, 18, a));                             // vinil
    for (int g = 0; g < 4; g++) circle(dx, cy, r - 3 - g * 3, RGBA(g & 1 ? 14 : 24, g & 1 ? 14 : 24, g & 1 ? 18 : 30, a));   // sulcos
    if (mus_art_ok) ct = &mus_art;                                      // foto da propria musica, quando existe
    if (ct) {
        float side = ct->Width < ct->Height ? ct->Width : ct->Height;
        float v0 = ct->Height - side; if (v0 > ct->Height * 0.12f) v0 = ct->Height * 0.12f;
        tex_disc(ct, dx, cy, r * 0.5f, mus_ang, (ct->Width - side) / 2, v0, side, RGBA(255, 255, 255, a));
    } else circle(dx, cy, r * 0.5f, RGBA(games[sel_g].r, games[sel_g].g, games[sel_g].b, a));
    circle(dx, cy, 2.2f, RGBA(8, 8, 10, a));                            // furo
    // texto entra um pouco depois do disco, deslizando
    float t2 = (k - 0.3f) / 0.7f; if (t2 < 0) t2 = 0; t2 = 1 - (1 - t2) * (1 - t2);
    int ta = (int)(0x80 * t2); if (ta < 2) return;
    float tx = x + 54 + 10 + 10 * (1 - t2);
    {   // 3.7: nome da musica sempre inteiro: letra menor e ate 3 linhas (sem rolar e sem cortar); a TV corta a borda direita
        const char *mn = mus_name[0] ? mus_name : "Musica do jogo"; float maxw = CW - tx - 120;
        char ln[3][96]; int nl = 0;
        for (TS = 0.8f; ; TS -= 0.04f) {   // quebra em palavras; diminui a letra ate caber em 3 linhas
            nl = 0; ln[0][0] = 0; const char *p = mn; int ok = 1;
            while (*p && ok) {
                const char *e = strchr(p, ' '); int wl = e ? (int)(e - p) : (int)strlen(p);
                char t[96]; snprintf(t, sizeof t, "%s%s%.*s", ln[nl], ln[nl][0] ? " " : "", wl, p);
                if (text_w(t, 0) <= maxw || !ln[nl][0]) snprintf(ln[nl], 96, "%s", t);
                else if (nl < 2) { nl++; snprintf(ln[nl], 96, "%.*s", wl, p); }
                else ok = 0;
                p += wl; while (*p == ' ') p++;
            }
            int wide = 0; for (int k = 0; k <= nl; k++) if (text_w(ln[k], 0) > maxw) wide = 1;
            if ((ok && !wide) || TS <= 0.5f) break;
        }
        float lh = line_h(0), y0 = cy + 1 - nl * lh * 0.5f;
        for (int q = 0; q < 3; q++) {   // equalizador: 3 barrinhas que pulam (acompanham o nome)
            float h = 3 + 6 * (0.5f + 0.5f * sinf(anim_t * (0.21f + q * 0.07f) + q * 1.9f)) * t2;
            rrect(tx + q * 5, y0 - 5 - h, 3, h, 1.5f, RGBA(235, 240, 255, ta));
        }
        float ts = TS; TS = 0.66f; text(tx + 19, y0 - line_h(0) - 2, "Tocando agora", 0, RGBA(154, 166, 200, ta)); TS = ts;
        for (int k = 0; k <= nl; k++) text(tx, y0 + k * lh, ln[k], 0, RGBA(255, 255, 255, ta));
        TS = 1;
    }
}
static void draw_games(void) {
    if (!ngames) {
        text(48, 150, "Nenhum jogo encontrado", 1, RGBA(255, 255, 255, 0x80));
        text(48, 200, "Coloque os .iso em DVD/ ou CD/ no pendrive", 0, RGBA(184, 194, 224, 0x80));
        return;
    }
    // fileira de icones no alto: o selecionado cresce (animado)
    float big = 86, small = 58, gap = 12;
    int glow_after = 0; float gx = 0, gy = 0, gs = 0;
    float target = sel_g * (small + gap);
    cam += (target - cam) * ease(0.25f);
    grow += (1 - grow) * ease(0.3f);
    for (int i = 0; i < ngames; i++) {
        int on = i == sel_g;
        float s = on ? small + (big - small) * grow : small;
        float x = 48 + i * (small + gap) - cam + (i > sel_g ? (big - small) * grow : 0);
        if (x < -100 || x > CW + 10) continue;
        float y = on ? 66 : 66 + (big - small) / 2;
        Game *g = &games[i];
        if (on) {   // 2.9: contorno com degrade da cor do tema (escuro e claro) girando em volta, com folga escura
            int oa = (int)(0x80 * grow) ; if (focus != 0 && press_f < 0) oa /= 2;
            int th = theme < 0 ? 1 : theme; const u8 *D = THEME_D[th], *L = THEME_L[th];
            float bs = s + 6, br = 17.5f, P = 4 * (bs - 2 * br) + 6.2832f * br, rot = anim_t / 240.0f;   // 3.3.1: traco mais fino   // uma volta a cada ~4 s
            if (lite_on()) rrect(x - 4, y - 4, s + 8, s + 8, 18, RGBA(L[0], L[1], L[2], oa));   // 3.0 modo leve: contorno parado
            else {   // 3.0: cosseno de tabela e ~1/3 menos pontos (antes ~216 cossenos por quadro)
                static float ct[256]; static int ctok; if (!ctok) { for (int q = 0; q < 256; q++) ct[q] = 0.5f + 0.5f * cosf(q * 6.2832f / 256); ctok = 1; }
                float iP = 256.0f / P; int r0 = (int)(rot * 256);
                for (float d = 0; d < P; d += 1.8f) {
                    float px, py; rr_point(x - 3, y - 3, bs, bs, br, d, &px, &py);
                    float k = ct[((int)(d * iP) - r0) & 255];
                    circle(px, py, 1.4f, RGBA((int)(D[0] + (L[0] - D[0]) * k), (int)(D[1] + (L[1] - D[1]) * k), (int)(D[2] + (L[2] - D[2]) * k), oa));
                }
            }
            rrect(x - 2, y - 2, s + 4, s + 4, 16, RGBA(12, 14, 20, 0x80));
        }
        if (on) glow_after = 1, gx = x, gy = y, gs = s;   // posicao da capa escolhida (para o brilho do aperto)
        GSTEXTURE *ct = (on && cover_ok && cover_for == i) ? &cover : (g->thumbState == 1 ? &g->thumb : NULL);
        if (ct) {
            // quadrado da capa sem a faixa "PlayStation 2" do alto, com os cantos redondos
            float side = ct->Width < ct->Height ? ct->Width : ct->Height;
            float v0 = ct->Height - side; if (v0 > ct->Height * 0.12f) v0 = ct->Height * 0.12f;
            float u0 = (ct->Width - side) / 2;
            tex_rrect(ct, x, y, s, s, 14, u0, v0, side, side, RGBA(255, 255, 255, 0x80));
        } else {
            rrect(x, y, s, s, 14, RGBA(g->r, g->g, g->b, 0x80));
            text_c(x + s / 2, y + s / 2 - line_h(on) / 2, g->ini, on, RGBA(255, 255, 255, 0x80));
        }
        if (on && focus == 0 && press_f < 0 && !lite_on()) {   // 2.8: como no PS5, a capa escolhida "respira" (clareia e volta devagar)
            float k = 0.5f - 0.5f * cosf(anim_t * 6.2832f / 180.0f);   // 2.9: ~3 s (antes 1,5 s)
            int a = (int)(0x1C * k * grow); if (a > 0) rrect(x, y, s, s, 14, RGBA(255, 255, 255, a));
        }
        if (is_disc(g)) { rect(x + 6, y + 6, 58, 22, RGBA(12, 16, 30, 0x80)); text(x + 12, y + 8, "DISCO", 0, RGBA(120, 200, 255, 0x80)); }   // 3.3: selinho
        if (g->fav) { circle(x + s - 9, y + 9, 7, RGBA(20, 22, 30, 0x80)); circle(x + s - 9, y + 9, 5, RGBA(255, 196, 60, 0x80)); }   // favorito
        if (g->hid) rrect(x, y, s, s, 14, RGBA(0, 0, 0, 0x48));   // escondido (so aparece com "mostrar")
    }
    if (glow_after && press_f >= 0) press_glow(gx, gy, gs, 14);   // 2.5: sem o feixe repetindo; a capa so brilha quando aperta X
    Game *g = &games[sel_g];
    {   // como no PS5: selo da plataforma + nome do jogo embaixo das outras capas
        float bx = 48 + big + 22, by = 66 + big - 2 - (big - small) / 2 + 6;
        TS = 0.7f;
        rrect(bx, by, 38, 18, 4, RGBA(245, 246, 250, 0x80));   // selo branco solido, letras proprias escuras
        ps2_mark(bx + 19, by + 9, 10, RGBA(20, 24, 34, 0x80));
        char nm[132]; fit(nm, g->title, CW - bx - 120, 0); text(bx + 44, by + 9 - line_h(0) / 2, nm, 0, RGBA(235, 240, 255, 0x80));
        TS = 1;
    }
    char t[132]; fit(t, g->title, CW - 96, 1);
    text(48, 172, t, 1, RGBA(255, 255, 255, 0x80));
    char sub[64]; int ns = is_disc(g) ? 0 : stars_of(g); if (is_disc(g)) snprintf(sub, sizeof sub, "PS2  -  Disco na bandeja"); else snprintf(sub, sizeof sub, "%sPS2  -  %s  -  %.1f GB%s", g->rec == 0 ? "Continuar jogando  -  " : "", g->folder, g->gb, ns ? "  -" : "");   // 3.10
    { float sy = 172 + line_h(1) + 2; text(48, sy, sub, 0, RGBA(184, 194, 224, 0x80));
      if (ns) stars(48 + text_w(sub, 0) + 8, sy + line_h(0) / 2, 7.5f, ns, RGBA(240, 244, 255, 0x80), RGBA(150, 160, 190, 0x80)); }   // 3.7: estrelas de verdade
    // pilula "Jogar" (pontas perfeitamente redondas) + botao redondo de opcoes
    // botoes e cartoes menores (0.9), como no PS5
    float ph = 36, pw = 124, py = CH * 0.62f + 30 - ph - 18;   // logo acima dos cartoes (nao encosta no texto)
    {   // estilo PS5: o botao com foco fica branco com um anel em volta; sem foco fica grafite
        int fj = focus == 1 && fbtn == 0, fo = focus == 1 && fbtn == 1;
        static float kj, ko; kj += ((fj ? 1.0f : 0.0f) - kj) * 0.22f; ko += ((fo ? 1.0f : 0.0f) - ko) * 0.22f;   // cinza -> branco suave
        #define MIXC(k, a) RGBA((int)(70 + 185 * (k)), (int)(74 + 181 * (k)), (int)(88 + 167 * (k)), (int)(0x60 + 0x20 * (k)))
        #define MIXT(k) RGBA((int)(255 - 239 * (k)), (int)(255 - 231 * (k)), (int)(255 - 215 * (k)), 0x80)
        float ox = 48 + pw + 12 + ph / 2;
        if (kj > 0.05f) pill(48 - 4, py - 4, pw + 8, ph + 8, RGBA(255, 255, 255, (int)(0x50 * kj)));
        pill(48, py, pw, ph, MIXC(kj, 0));
        TS = 0.8f;
        text_c(48 + pw / 2, py + ph / 2 - line_h(1) / 2, "Jogar", 1, MIXT(kj));
        TS = 1;
        if (ko > 0.05f) circle(ox, py + ph / 2, ph / 2 + 4, RGBA(255, 255, 255, (int)(0x50 * ko)));
        circle(ox, py + ph / 2, ph / 2, MIXC(ko, 0));
        for (int k = -1; k <= 1; k++) circle(ox + k * 7, py + ph / 2, 2.2f, MIXT(ko));
    }
    // cartoes de informacao
    float cy = CH * 0.62f + 30, cw = 170, chh = 56;
    const char *lab[3] = {"Abre com", "Pasta", "Jogo"};
    char val[3][32];
    snprintf(val[0], 32, "%s", is_disc(g) ? (disc_nav && !disc_boot[0] ? "Navegador" : "Leitor") : (!g->neu && opl_ready() ? "OPL" : "Neutrino")); snprintf(val[1], 32, "%s", g->folder); snprintf(val[2], 32, "%d de %d", sel_g + 1, ngames);
    for (int k = 0; k < 3; k++) {
        float x = 48 + k * (cw + 12);
        rrect(x, cy, cw, chh, 12, RGBA(40, 44, 58, 0x58));   // cartoes translucidos (como no PS5)
        TS = 0.78f; text(x + 12, cy + 6, lab[k], 0, RGBA(154, 166, 200, 0x80));
        float ly = cy + 8 + line_h(0); TS = 0.72f; text(x + 12, ly, val[k], 1, RGBA(255, 255, 255, 0x80)); TS = 1;
    }
    {   // disco girando com a capa: ao lado dos cartoes (tela larga) ou ao lado dos botoes (tela 4:3)
        GSTEXTURE *ct = (cover_ok && cover_for == sel_g) ? &cover : (g->thumbState == 1 ? &g->thumb : NULL);
        float vx = 48 + 3 * (cw + 12) + 6;
        if (vx + 200 <= CW) draw_vinyl(vx, cy + chh / 2, ct); else draw_vinyl(48 + pw + 12 + ph + 24, py + ph / 2, ct);
    }
    if (opt_open) {   // menu do "..." (ou triangulo): cartao ao lado do botao
        float mx = 48 + pw + 12 + ph + 12, mw = 330, rh = 34, my = CH - (NOPT * rh + 16) - 26; if (my > 150) my = 150;
        rrect(mx, my, mw, NOPT * rh + 16, 16, RGBA(40, 40, 48, 0x80));
        for (int i = 0; i < NOPT; i++) {
            float y = my + 8 + i * rh;
            if (i == opt_sel) pill(mx + 8, y, mw - 16, rh - 4, RGBA(255, 255, 255, 0x80));
            char vl[48]; const char *lab = OPT[i]; if (i == 1) { snprintf(vl, sizeof vl, "Video do jogo: %s", GSM_NAME[games[sel_g].gsm % 5]); lab = vl; }
            if (i == 2) lab = games[sel_g].fav ? "Tirar dos favoritos" : "Favoritar";
            if (i == 3) lab = games[sel_g].hid ? "Mostrar na lista" : "Esconder da lista";
            if (i == 5) { snprintf(vl, sizeof vl, "Compatibilidade: %s", GC_NAME[games[sel_g].gc % NGC]); lab = vl; }
            if (i == 6) lab = games[sel_g].neu ? "Abrir com: Neutrino" : "Abrir com: OPL";   // 3.7
            int mn = 0; if (i == 8) { mn = games[sel_g].nota; snprintf(vl, sizeof vl, "%s", mn ? "Minha nota:" : "Minha nota: sem nota"); lab = vl; }   // 3.5 (3.7: estrelas)
            char ft[132]; fit(ft, lab, mw - 44, 0); lab = ft;
            u64 tc = i == opt_sel ? RGBA(16, 24, 40, 0x80) : RGBA(235, 240, 255, 0x80);
            text(mx + 26, y + (rh - 4) / 2 - line_h(0) / 2, lab, 0, tc);
            if (mn) stars(mx + 26 + text_w(lab, 0) + 8, y + (rh - 4) / 2, 6.5f, mn, tc, i == opt_sel ? RGBA(90, 100, 120, 0x80) : RGBA(150, 160, 190, 0x80));
        }
    }
}

static void draw_list(const char **labels, int n, int sel) {
    float top = 76, rh = 38;
    int nv = (int)((CH - 150) / rh); if (nv > n) nv = n;
    rrect(36, top - 8, CW - 72, nv * rh + 16, 14, RGBA(30, 30, 36, 0x80));
    int first = sel - nv / 2; if (first > n - nv) first = n - nv; if (first < 0) first = 0;
    // o destaque branco desliza ate o item escolhido (por aba)
    static float py[4] = {-1, -1, -1, -1}; float target = top + (sel - first) * rh;
    float *cy = &py[tab % 4]; if (*cy < 0 || tab_fade > 0) *cy = target; *cy += (target - *cy) * 0.35f;
    pill(44, *cy, CW - 88, rh - 4, RGBA(255, 255, 255, 0x80));
    for (int i = first; i < first + nv; i++) {
        float y = top + (i - first) * rh;
        int on = fabsf(y - *cy) < rh / 2;   // texto escuro so onde o destaque esta
        char t[132]; fit(t, labels[i], CW - 140, 0);
        text(64, y + (rh - 4) / 2 - line_h(0) / 2, t, 0, on ? RGBA(16, 24, 40, 0x80) : RGBA(235, 240, 255, 0x80));
    }
}

static const char *SET[] = {"", "Procurar atualizacao agora", "", "Informacoes do sistema", "Recarregar jogos e apps", "Abrir o PS2 Console antigo (Athena)", "Reiniciar o PS2 Console", "Voltar ao navegador do PS2", "Desligar o PS2", "Senha do perfil", "", "", "", "", "Teste de hardware", "", "", "Baixar as capas que faltam", "Novidades", "", "Recarregar capas e prints", "", "", "", "", "Enviar diagnostico", "Limpeza de poeira", "Almofada termica", "Jogo do disco", "Disco na bandeja ao ligar", "", "", "Novidades das versoes", "Saves no memory card", "Armazenamento dos jogos", "", "Consertar boot direto (regrava a copia do memory card)", "", "", "", "", "", "", "Copiar os saves para o pendrive", "Verificar arquivos (baixa de novo o que estragou)", "", "", "Resumo da semana", "Estatistica geral", "Teste do controle", ""};
#define NSET 51
static int pin_mode; static char pin_buf[8]; static int pin_n;
// nome do perfil pelo controle: setas mudam a letra e a posicao
static const char NCH[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-:.'&!";
#define NAME_MAX 12
#define GNAME_MAX 40
static int name_mode, name_cur, name_lim = NAME_MAX, name_game; static char name_buf[GNAME_MAX + 1], name_file[160];
static void name_open_search(void) { name_game = 2; name_lim = 24; strcpy(name_buf, "A"); name_cur = 0; name_mode = 1; }   // 3.7: Busca
static void name_open(void) { name_game = 0; name_lim = NAME_MAX; snprintf(name_buf, NAME_MAX + 1, "%s", prof_name); name_cur = strlen(name_buf) - 1; if (name_cur < 0) { strcpy(name_buf, "A"); name_cur = 0; } name_mode = 1; }
static void name_open_game(Game *g) {   // 2.8: renomear o jogo com o mesmo editor do nome do perfil
    name_game = 1; name_lim = GNAME_MAX; snprintf(name_file, sizeof name_file, "%s", g->file);
    snprintf(name_buf, GNAME_MAX + 1, "%s", g->title); name_cur = strlen(name_buf) - 1; if (name_cur < 0) { strcpy(name_buf, "A"); name_cur = 0; } name_mode = 1;
}
static void name_step(int d) {
    const char *q = strchr(NCH, name_buf[name_cur]); int i = q ? (int)(q - NCH) : 0, n = sizeof NCH - 1;
    name_buf[name_cur] = NCH[(i + d + n) % n];
}
static int info_open, offl = -1;
// ---------------------------------------------------------------- 2.7: teste de hardware (so quando escolhe em Ajustes)
static int hw_open, hw_n; static char hw_l[12][72]; static char hw_ok[12]; static float fps_now;
static void hw_add(const char *n, const char *v, int ok) {   // ok: 1 bom, 0 ruim, -1 so informa
    if (hw_n >= 12) return;
    snprintf(hw_l[hw_n], sizeof hw_l[0], "%s: %s", n, v); hw_ok[hw_n++] = ok;
}
static int dir_ok(const char *p) { int d = fileXioDopen(p); if (d < 0) return 0; fileXioDclose(d); return 1; }
static void hw_run(void) {
    busy("Testando o hardware...");
    hw_n = 0; char v[64]; (void)v;
#ifdef DEMO
    hw_add("PS2 Console", VERSION, -1); hw_add("Memoria livre", "18 MB de 32 MB", 1); hw_add("Pendrive (leitura)", "1,9 MB/s", 1);
    hw_add("Pendrive (gravacao)", "0,8 MB/s", 1); hw_add("Memory card 1", "conectado", 1); hw_add("Memory card 2", "vazio", -1);
    hw_add("Rede (cabo)", "192.168.0.15", 1); hw_add("Som", "ok", 1); hw_add("Controle", "respondendo", 1); hw_add("Temperatura", "50,2 graus", 1); hw_add("Quadros por segundo", "60", 1);
#else
    static char rom[20]; if (!rom[0]) { read_file("rom0:ROMVER", rom, sizeof rom); rom[14] = 0; }
    snprintf(v, sizeof v, "%s, ROM %.4s (%.8s)", VERSION, rom, rom + 6); hw_add("PS2 Console", v, -1);
    {   // memoria: maior pedaco livre que da para pegar agora
        int mb = 0; for (int sz = 24; sz >= 1; sz--) { void *q = malloc(sz << 20); if (q) { free(q); mb = sz; break; } }
        snprintf(v, sizeof v, "%d MB de 32 MB", mb); hw_add("Memoria livre", v, mb >= 2);
    }
    {   // pendrive: le 1 MB de um jogo (ou de uma musica) e grava 256 KB num arquivo de teste
        u8 *b = malloc(64 * 1024);
        const char *src = ngames ? games[0].file : APPDIR "native.cfg";
        int fd = b ? fileXioOpen(src, 1) : -1;
        if (fd >= 0) {
            clock_t c0 = clock(); int rd = 0;
            for (int i = 0; i < 16; i++) { int r = fileXioRead(fd, b, 64 * 1024); if (r <= 0) break; rd += r; }
            fileXioClose(fd);
            unsigned ms = ms_since(c0); if (!ms) ms = 1;
            float mbs = rd / 1048576.0f / (ms / 1000.0f);
            snprintf(v, sizeof v, "%d,%d MB/s", (int)mbs, (int)(mbs * 10) % 10); hw_add("Pendrive (leitura)", rd ? v : "nao leu", rd && mbs > 0.8f);
        } else hw_add("Pendrive (leitura)", "nao abriu arquivo", 0);
        if (b) {
            memset(b, 0x5a, 64 * 1024);
            const char *tmp = APPDIR "teste_hw.tmp";
            clock_t c0 = clock(); int wr = 0;
            int wf = fileXioOpen(tmp, 0x0002 | 0x0200 | 0x0400);
            if (wf >= 0) { for (int i = 0; i < 4; i++) { int r = fileXioWrite(wf, b, 64 * 1024); if (r <= 0) break; wr += r; } fileXioClose(wf); }
            unsigned ms = ms_since(c0); if (!ms) ms = 1;
            fileXioRemove(tmp);
            float mbs = wr / 1048576.0f / (ms / 1000.0f);
            snprintf(v, sizeof v, "%d,%d MB/s", (int)mbs, (int)(mbs * 10) % 10); hw_add("Pendrive (gravacao)", wr == 256 * 1024 ? v : "falhou", wr == 256 * 1024 && mbs > 0.3f);
            free(b);
        }
    }
    hw_add("Memory card 1", dir_ok("mc0:/") ? "conectado" : "vazio", dir_ok("mc0:/") ? 1 : -1);
    hw_add("Memory card 2", dir_ok("mc1:/") ? "conectado" : "vazio", dir_ok("mc1:/") ? 1 : -1);
    hw_add("Rede (cabo)", net_state == 2 ? net_ip : (net_state == 1 ? "conectando" : "desligada"), net_state == 2 ? 1 : -1);
    hw_add("Som", aud_loaded ? "ok" : "nao iniciou", aud_loaded ? 1 : 0);
    hw_add("Controle", pad_ok ? "respondendo" : "sem resposta", pad_ok ? 1 : 0);
    temp_read(); if (temp_c10 > 0) { snprintf(v, sizeof v, "%d,%d graus", temp_c10 / 10, temp_c10 % 10); hw_add("Temperatura", v, temp_c10 < 650); } else hw_add("Temperatura", "nao leu", -1);   // 3.4
    snprintf(v, sizeof v, "%d", (int)(fps_now + 0.5f)); hw_add("Quadros por segundo", v, fps_now >= 45);
    {   // resultado tambem no pendrive
        static char out[1200]; int m = 0;
        for (int i = 0; i < hw_n; i++) m += snprintf(out + m, sizeof out - m, "%s %s\n", hw_ok[i] == 0 ? "[!]" : "[ok]", hw_l[i]);
        write_file(APPDIR "diagnostico.txt", out, 0);
        nlog("teste de hardware feito");
    }
#endif
    hw_open = 1;
}
static int cc_open, cc_sel; static float cc_k;   // central de controle
static const char *CC[] = {"Jogos", "Imagem", "Atualizar", "Reiniciar", "Desligar", "Musica", "Proxima", "Alarme", "Busca"};
#define NCC_ALL 9
static int cc_fav = -1, cc_map[NCC_ALL], NCC = NCC_ALL;   // 3.7: favoritos (quadrado) ficam no comeco
static void cc_build(void) {
    if (cc_fav < 0) { char b[16] = ""; cc_fav = read_file(APPDIR "central_favoritos.txt", b, sizeof b) > 0 ? atoi(b) : 0; }
    NCC = 0; for (int i = 0; i < NCC_ALL; i++) if (cc_fav & (1 << i)) cc_map[NCC++] = i;
    for (int i = 0; i < NCC_ALL; i++) if (!(cc_fav & (1 << i))) cc_map[NCC++] = i;
}

// 3.8: Ajustes em categorias (grade com icones, como no PS5); os numeros sao as linhas de SET
static const char *SCAT_NAME[] = {"Sistema", "Tela e som", "Acessibilidade", "Armazenamento", "Jogos", "Manutencao", "Usuarios"};
static const char *SCAT_SUB[] = {"Atualizacao, informacoes e energia", "Imagem, brilho, tema, sons e clima", "Texto maior e alto contraste",
    "Memory card, saves, jogos e capas", "Resumo, estatistica, ordem e limite de tempo", "Poeira, almofada termica e testes", "Perfis, nome, foto e senha"};
static const signed char SCAT[7][16] = {
    {1, 3, 2, 25, 44, 6, 7, 8, -1},   // 3.9: sem Novidades, Novidades das versoes, Consertar boot direto e PS2 Console antigo
    {0, 50, 19, 31, 21, 13, 45, 10, 22, 23, 24, -1},   // 3.10: brilho
    {40, 41, -1},
    {33, 43, 34, 4, 17, 20, -1},
    {47, 48, 16, 15, 38, 37, 28, 29, -1},   // 3.10: resumo e estatistica
    {26, 27, 14, 49, 30, -1},   // 3.10: teste do controle
    {42, 11, 12, 9, -1}};
#define NSCAT 7
static int set_cat = -1, set_gi, set_ci, med_sec;

static void set_grid(void); static void draw_search(void);
static void hints_(int kind);
static void hints(int kind) { TS = 0.78f; hints_(kind); TS = 1; }   // dicas menores, como no PS5
static void hints_(int kind) {
    float y = CH - 24, x = 48;
    if (kind == 0 && opt_open) { x = btn(x, y, B_CROSS, "Escolher"); x = btn(x, y, B_CIRCLE, "Fechar"); return; }
    if (kind == 3) { x = btn(x, y, B_CROSS, "Digitar"); x = btn(x, y, B_SQUARE, "Apagar"); x = btn(x, y, B_TRI, "Espaco"); x = shoulder(x, y, "L1"); x = shoulder(x, y, "R1"); text(x + 2, y - line_h(0) / 2, "Abas", 0, RGBA(235, 240, 255, 0x80)); return; }   // 3.8
    if (kind == 4) { x = btn(x, y, B_CROSS, "Abrir"); x = shoulder(x, y, "L1"); x = shoulder(x, y, "R1"); text(x + 2, y - line_h(0) / 2, "Abas", 0, RGBA(235, 240, 255, 0x80)); return; }
    if (kind == 5) { x = btn(x, y, B_CROSS, med_sec ? "Tocar" : "Abrir"); x = btn(x, y, B_SQUARE, med_sec ? "Fotos" : "Musica"); x = shoulder(x, y, "L1"); x = shoulder(x, y, "R1"); text(x + 2, y - line_h(0) / 2, "Abas", 0, RGBA(235, 240, 255, 0x80)); return; }
    if (kind == 6) { x = btn(x, y, B_CROSS, "Escolher"); x = btn(x, y, B_CIRCLE, "Voltar"); x = shoulder(x, y, "L1"); x = shoulder(x, y, "R1"); text(x + 2, y - line_h(0) / 2, "Abas", 0, RGBA(235, 240, 255, 0x80)); return; }
    x = btn(x, y, B_CROSS, kind == 0 ? (focus == 1 && fbtn == 1 ? "Opcoes" : "Jogar") : (kind == 1 ? "Abrir" : "Escolher"));
    if (kind == 0 && !(focus == 1 && fbtn == 1)) x = btn(x, y, B_TRI, "Opcoes");
    if (kind == 0 && focus == 1) x = btn(x, y, B_CIRCLE, "Voltar");
    if (kind == 0 && focus == 0) x = btn(x, y, B_SQUARE, "Pasta");   // 3.8
    x = shoulder(x, y, "L1"); x = shoulder(x, y, "R1");
    text(x + 2, y - line_h(0) / 2, "Abas", 0, RGBA(235, 240, 255, 0x80)); x += text_w("Abas", 0) + 26;
    x = shoulder(x, y, "SEL"); text(x + 2, y - line_h(0) / 2, "Central", 0, RGBA(235, 240, 255, 0x80)); return;
    text(x + 2, y - line_h(0) / 2, "Abas", 0, RGBA(235, 240, 255, 0x80));
}

static void frame(void) {
    DX = 0;
    background();
    topbar();
    // troca de aba: o conteudo entra deslizando do lado da aba nova (com freada) e aparece por fade
    if (tab_fade > 0) { float k = tab_fade / 14.0f; DX = tab_dir * 80 * k * k; }
    if (tab == 0) { draw_games(); hints(0); }
    else if (tab == 1) {
        if (!napps) text(48, 150, "Nenhum app em APPS/", 1, RGBA(255, 255, 255, 0x80));
        else { const char *l[64]; for (int i = 0; i < napps; i++) l[i] = apps[i].title; draw_list(l, napps, sel_a); }
        hints(1);
    } else if (tab == 3) {
        draw_media();
        if (!view_open) hints(5);
    } else if (tab == 4) {
        draw_search(); hints(3);
    } else if (set_cat < 0 && !info_open && !hw_open && !name_mode && !pin_mode) {   // 3.8: Ajustes em grade, como no PS5
        set_grid(); hints(4);
        text_r(CW - 48, CH - 26 - line_h(0) / 2, "PS2 Console " VERSION, 0, RGBA(120, 132, 170, 0x80));
    } else {
        char v[64]; snprintf(v, sizeof v, "Imagem: %s", hd ? "1080i (como o OPL)" : "480i");
        if (offl < 0) offl = file_exists(APPDIR "offline.txt");
        char nt[64]; snprintf(nt, sizeof nt, "Internet ao ligar: %s", offl ? "desligada" : "ligada");
        char mu[48]; snprintf(mu, sizeof mu, "Musica dos jogos: %s", mus_off > 0 ? "desligada" : "ligada");
        char pn[40]; snprintf(pn, sizeof pn, "Nome do perfil: %s", prof_name);
        const char *pf = av_ok ? "Foto do perfil: tirar a foto" : "Foto do perfil: escolher na aba Midia";
        if (clk12 < 0) clk12 = file_exists(APPDIR "relogio_12h.txt");
        const char *ck = clk12 ? "Relogio: 12 horas" : "Relogio: 24 horas";
        char hj[48]; snprintf(hj, sizeof hj, "Jogos escondidos: %s (%d)", show_hidden > 0 ? "aparecendo" : "escondidos", nhidden);
        const char *l[NSET]; for (int i = 0; i < NSET; i++) l[i] = SET[i]; l[0] = v; l[2] = nt; l[10] = mu; l[11] = pn; l[12] = pf; l[13] = ck; l[15] = hj;
        static char lp[64], al[64]; if (man_p == -2) { man_p = man_days(APPDIR "manut_poeira.txt"); man_a = man_days(APPDIR "manut_almofada.txt"); man_label(lp, sizeof lp, "Limpeza de poeira", man_p); man_label(al, sizeof al, "Almofada termica", man_a); } l[26] = lp; l[27] = al;
        static char dl[100], sk[80]; static int dl_st = -1;
        if (dl_st != disc_state) { dl_st = disc_state; if (disc_nav && !disc_boot[0]) snprintf(dl, sizeof dl, "Jogo do disco: %s", disc_nav == 2 ? "disco de PS1 (nao abre aqui)" : "o leitor nao le este disco"); else if (disc_boot[0]) snprintf(dl, sizeof dl, "Jogo do disco: %.50s (%s)", disc_title(), disc_test); else snprintf(dl, sizeof dl, "Jogo do disco: nenhum disco de PS2 na bandeja"); }
        if (skip_disc == -2) { skip_disc = skip_disc_read(); snprintf(sk, sizeof sk, "Disco na bandeja ao ligar: %s", skip_disc < 0 ? "FreeMcBoot nao encontrado" : skip_disc ? "abre o PS2 Console" : "abre o jogo"); }
        l[28] = dl; l[29] = sk;
        if (auto_off < 0) { char b[8] = ""; auto_off = read_file(APPDIR "desligar_sozinho.txt", b, sizeof b - 1) > 0 ? atoi(b) : 0; }
        char ao[56]; if (auto_off > 0) snprintf(ao, sizeof ao, "Desligar sozinho parado: depois de %d min", auto_off); else snprintf(ao, sizeof ao, "Desligar sozinho parado: nunca"); l[30] = ao;
        l[31] = black_on() ? "Fundo: preto (mais leve)" : "Fundo: azul com bolhas";
        char alm[48]; if (alarm_at) { long r = (alarm_at - (long)time(NULL) + 59) / 60; if (r < 0) r = 0; snprintf(alm, sizeof alm, "Alarme: toca em %ld min (aperte para mudar)", r); } else snprintf(alm, sizeof alm, "Alarme: desligado"); l[35] = alm;
        char od[48]; snprintf(od, sizeof od, "Ordem dos jogos: %s", ORD_NAME[sort_mode < 0 ? 0 : sort_mode]); l[16] = od;
        char cvl[64]; if (cv_state == 1) snprintf(cvl, sizeof cvl, "Baixar as capas que faltam (procurando...)"); else l[17] = SET[17];
        if (cv_state == 1) l[17] = cvl;
        char tm[40]; snprintf(tm, sizeof tm, "Cor do tema: %s", THEME_NAME[theme < 0 ? 1 : theme]); l[19] = tm;
        if (clk_off < 0) clk_off = file_exists(APPDIR "som_nav_off.txt");
        if (rum_off < 0) rum_off = file_exists(APPDIR "vibrar_off.txt");
        l[21] = lite_on() ? "Modo leve: ligado" : "Modo leve: desligado";
        l[22] = clk_off ? "Som ao navegar: desligado" : "Som ao navegar: ligado";
        l[23] = rum_off ? "Vibrar ao abrir jogo: desligado" : "Vibrar ao abrir jogo: ligado";
        l[24] = perf_on ? "Painel de desempenho: aparecendo" : "Painel de desempenho: escondido";
        // 3.7
        l[37] = "Os jogos abrem pelo OPL (no jogo, L1+L2+R1+R2+SELECT+START volta)";
        char lm[64]; { char d[24]; fmt_dur(d, sizeof d, today_secs()); if (limit_get()) snprintf(lm, sizeof lm, "Limite de tempo por dia: %d h (hoje: %s)", limit_get() / 60, d); else snprintf(lm, sizeof lm, "Limite de tempo por dia: sem limite (hoje: %s)", d); } l[38] = lm;
        char pz[48]; snprintf(pz, sizeof pz, "Pasta dos jogos: %s", pasta[0] && pasta[0] != '?' ? pasta : "todos"); l[39] = pz;
        l[40] = big_on() ? "Texto maior: ligado" : "Texto maior: desligado";
        l[41] = hc_on() ? "Alto contraste: ligado" : "Alto contraste: desligado";
        char pr[48]; snprintf(pr, sizeof pr, "Perfil %d de 3: %s (X troca)", prof_slot + 1, prof_name); l[42] = pr;
        l[45] = file_exists(APPDIR "clima_off.txt") ? "Clima no topo: escondido" : "Clima no topo: aparecendo";
        l[46] = "Central de controle: SELECT abre, quadrado marca favorito";
        static const char *BRN[] = {"Brilho: automatico (mais escuro a noite)", "Brilho: 100%", "Brilho: 80%", "Brilho: 60%"}; l[50] = BRN[bright_mode & 3];   // 3.10
        if (set_cat >= 0) {   // 3.8: a lista da categoria escolhida
            const char *sl[16]; int n = 0; for (int i = 0; i < 16 && SCAT[set_cat][i] >= 0; i++) sl[n++] = l[SCAT[set_cat][i]];
            TS = 0.7f; text(48, 56, SCAT_NAME[set_cat], 0, RGBA(154, 166, 200, 0x80)); TS = 1;
            draw_list(sl, n, set_ci); hints(6);
        } else draw_list(l, NSET, sel_s);
        text_r(CW - 48, CH - 26 - line_h(0) / 2, "PS2 Console " VERSION, 0, RGBA(120, 132, 170, 0x80));
        if (pin_mode) {
            rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x50));
            rrect(CW / 2 - 220, CH / 2 - 80, 440, 160, 18, RGBA(36, 36, 46, 0x80));
            text_c(CW / 2, CH / 2 - 60, "Aperte 4 botoes para a senha", 0, RGBA(255, 255, 255, 0x80));
            for (int k = 0; k < 4; k++) circle(CW / 2 - 36 + k * 24, CH / 2 + 4, 7, k < pin_n ? RGBA(255, 255, 255, 0x80) : RGBA(90, 100, 120, 0x80));
            text_c(CW / 2, CH / 2 + 40, "SELECT tira a senha", 0, RGBA(160, 170, 200, 0x80));
        }
        if (name_mode) {   // editor do nome
            float w = 520, h = 190, x0 = CW / 2 - w / 2, y0 = CH / 2 - h / 2;
            rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x50));
            rrect(x0, y0, w, h, 18, RGBA(36, 36, 46, 0x80));
            text_c(CW / 2, y0 + 16, name_game ? "Nome do jogo" : "Nome do perfil", 0, RGBA(200, 208, 230, 0x80));
            int n = strlen(name_buf); float cw = 0, tw = 0;
            for (int i = 0; i < n; i++) { char c[2] = {name_buf[i] == ' ' ? '_' : name_buf[i], 0}; tw += text_w(c, 1) + 4; }
            if (tw > w - 40) {   // 2.8: nome de jogo comprido fica com letra menor para caber
                TS = (w - 40) / tw; if (TS < 0.45f) TS = 0.45f; tw = 0;
                for (int i = 0; i < n; i++) { char c[2] = {name_buf[i] == ' ' ? '_' : name_buf[i], 0}; tw += text_w(c, 1) + 4; }
            }
            float x = CW / 2 - tw / 2, ty = y0 + 58;
            for (int i = 0; i < n; i++) {
                char c[2] = {name_buf[i] == ' ' ? '_' : name_buf[i], 0}; cw = text_w(c, 1);
                if (i == name_cur) {
                    rrect(x - 4, ty - 6, cw + 8, line_h(1) + 12, 8, RGBA(255, 255, 255, 0x80));
                    pill(x + cw / 2 - 6, ty - 16, 12, 4, RGBA(255, 255, 255, 0x80));
                    pill(x + cw / 2 - 6, ty + line_h(1) + 12, 12, 4, RGBA(255, 255, 255, 0x80));
                }
                text(x, ty, c, 1, i == name_cur ? RGBA(16, 24, 40, 0x80) : RGBA(255, 255, 255, 0x80));
                x += cw + 4;
            }
            TS = 0.78f; float hx = x0 + 24, hy = y0 + h - 28;
            hx = btn(hx, hy, B_CROSS, "Salvar"); hx = btn(hx, hy, B_CIRCLE, "Cancelar"); hx = btn(hx, hy, B_SQUARE, "Apagar");
            if (name_game) hx = btn(hx, hy, B_TRI, "Nome original");
            else text(hx, hy - line_h(0) / 2, "Setas: letra", 0, RGBA(160, 170, 200, 0x80));
            TS = 1;
        }
        if (hw_open) {   // cartao do teste de hardware
            TS = 0.8f; float lh = line_h(0) + 2; TS = 1;   // letra um pouco menor: as 10 linhas cabem na tela de 448
            float w = 520, h = 22 + line_h(1) + 8 + hw_n * lh + 40, x = CW / 2 - w / 2, y = CH / 2 - h / 2; if (y < 12) y = 12;
            rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x40));
            rrect(x, y, w, h, 18, RGBA(36, 36, 46, 0x80));
            text(x + 24, y + 14, "Teste de hardware", 1, RGBA(255, 255, 255, 0x80));
            for (int i = 0; i < hw_n; i++) {
                float ly = y + 22 + line_h(1) + 4 + i * lh; TS = 0.8f;
                circle(x + 30, ly + line_h(0) / 2, 4, hw_ok[i] == 1 ? RGBA(80, 220, 140, 0x80) : hw_ok[i] == 0 ? RGBA(240, 90, 80, 0x80) : RGBA(150, 160, 190, 0x80));
                char t[132]; fit(t, hw_l[i], w - 70, 0); text(x + 44, ly, t, 0, RGBA(200, 208, 230, 0x80)); TS = 1;
            }
            TS = 0.78f; float bx = x + 24, by = y + h - 22; bx = btn(bx, by, B_CROSS, "Fechar"); btn(bx, by, B_TRI, "Testar de novo"); TS = 1;
        }
        if (info_open) {   // cartao de informacoes
            float w = 420, h = 210, x = CW / 2 - w / 2, y = CH / 2 - h / 2;
            rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x40));
            rrect(x, y, w, h, 18, RGBA(36, 36, 46, 0x80));
            text(x + 24, y + 18, "Sistema", 1, RGBA(255, 255, 255, 0x80));
            char a[6][64]; static char rom[20]; if (!rom[0]) { read_file("rom0:ROMVER", rom, sizeof rom); rom[14] = 0; }
            snprintf(a[0], 64, "PS2 Console %s", VERSION);
            snprintf(a[1], 64, "Internet: %s", net_state == 2 ? net_ip : (net_state == 1 ? "conectando..." : "desligada"));
            snprintf(a[2], 64, "ROM do PS2: %.4s (%.8s)", rom, rom + 6);
            snprintf(a[3], 64, "Jogos: %d   Apps: %d", ngames, napps);
            snprintf(a[4], 64, "Imagem: %s", hd ? "1080i" : "480i");
            for (int i = 0; i < 5; i++) text(x + 24, y + 26 + line_h(1) + i * (line_h(0) + 4), a[i], 0, RGBA(200, 208, 230, 0x80));
        }
        if (set_cat < 0) hints(2);   // 3.9: dentro de uma categoria so as dicas dela (nao desenha uma por cima da outra)
    }
    if (msg_t > 0) {
        msg_t--;
        float w = text_w(msg, 0) + 40;
        pill(CW / 2 - w / 2, CH - 92, w, 38, RGBA(50, 50, 58, 0x80));
        text_c(CW / 2, CH - 92 + 19 - line_h(0) / 2, msg, 0, RGBA(255, 255, 255, 0x80));
    }
    if (tab_fade > 0) { DX = 0; rect(0, 52, CW, CH - 52, RGBA(14, 14, 18, tab_fade * 8)); tab_fade--; }   // troca de aba suave
    DX = 0;
    if (mp_on && mp_n && !cc_open) {   // 3.7: mini player (app Musica) em qualquer aba
        char t[96]; snprintf(t, sizeof t, "Tocando: %.70s", mus_name[0] ? mus_name : mp_ids[mp_i % 40]);
        TS = 0.8f; char f[132]; fit(f, t, 300, 0); float w = text_w(f, 0) + 44; float y = CH - 132;
        pill(CW - 48 - w, y, w, 30, RGBA(36, 36, 46, 0x78)); circle(CW - 48 - w + 16, y + 15, 5, RGBA(120, 220, 160, 0x80));
        text(CW - 48 - w + 30, y + 15 - line_h(0) / 2, f, 0, RGBA(235, 240, 255, 0x80)); TS = 1;
    }
    control_center();
    overlays();
    if (intro_fade > 0) { rect(0, 0, CW, CH, RGBA(8, 12, 30, intro_fade * 5)); intro_fade--; }
}

// texto quebrado em linhas (devolve quantas linhas desenhou)
static int text_wrap(float x, float y, float maxw, const char *s, int maxl, u64 c) {
    char line[160]; int nl = 0; const char *p = s;
    while (*p && nl < maxl) {
        int n = 0, cut = 0;
        while (p[n] && n < 158) {
            char t[160]; memcpy(t, p, n + 1); t[n + 1] = 0;
            if (text_w(t, 0) > maxw) break;
            if (p[n] == ' ') cut = n;
            n++;
        }
        if (p[n] && cut > 0) n = cut;
        memcpy(line, p, n); line[n] = 0;
        if (nl == maxl - 1 && p[n]) { int L = strlen(line); if (L > 3) strcpy(line + L - 3, "..."); }
        text(x, y + nl * line_h(0), line, 0, c);
        nl++; p += n; while (*p == ' ') p++;
    }
    return nl;
}
static void spinner(float cx, float cy, float R) {   // anel estilo PS5: arco claro com rastro girando
    int N = 28, head = (anim_t / 2) % N;
    for (int d = 0; d < N; d++) {
        float a = d * 6.2832f / N; int back = (head - d + N) % N;
        int al = back < 11 ? 0x80 - back * 10 : 0x14;
        circle(cx + cosf(a) * R, cy + sinf(a) * R, 3.2f, RGBA(255, 255, 255, al));
    }
}
static int rmsg_seen, rmsg_t;
// 2.8: novidades (topico ntfy de novidades): a ultima fica guardada em novidade.txt
#define NEWS_FILE APPDIR "novidade.txt"
static char news_cur[240]; static int news_seen, news_loaded;
static const char *nt_title = "Mensagem do Claude", *nt_text = rmsg;
static void news_show(void) { nt_title = "Novidade"; nt_text = news_cur; rmsg_t = 720; }
static void overlays(void) {
    anim_t++;
    if (upd_state == 1 || upd_state == 2) {   // baixando a atualizacao: cartao no centro
        rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x50));
        float w = 460, h = 170, x = CW / 2 - w / 2, y = CH / 2 - h / 2;
        rrect(x, y, w, h, 20, RGBA(34, 34, 42, 0x80));
        spinner(x + 70, y + h / 2, 26);
        text(x + 120, y + 42, "Atualizando", 1, RGBA(255, 255, 255, 0x80));
        char t[64];
        if (upd_state == 2) snprintf(t, sizeof t, "Instalando a versao %s...", upd_ver);
        else snprintf(t, sizeof t, "Versao %s  -  %d%%", upd_ver, upd_total ? (int)((long long)upd_prog * 100 / upd_total) : 0);
        text(x + 120, y + 52 + line_h(1), t, 0, RGBA(184, 194, 224, 0x80));
        float bw = w - 150, pr = upd_total ? (float)upd_prog / upd_total : 0; if (pr > 1) pr = 1;
        pill(x + 120, y + h - 40, bw, 8, RGBA(70, 70, 80, 0x80));
        if (pr > 0.02f) pill(x + 120, y + h - 40, bw * pr, 8, RGBA(255, 255, 255, 0x80));
    }
    if (inst_state == 1) {   // baixando um pacote (ex.: instalador do FreeMcBoot)
        float w = 420, h = 120, x = CW / 2 - w / 2, y = CH - h - 60;
        rrect(x, y, w, h, 18, RGBA(34, 34, 42, 0x80));
        spinner(x + 56, y + h / 2, 20);
        text(x + 100, y + 28, !strcmp(inst_name, "art") ? "Baixando capas e imagens" : "Baixando o instalador", 0, RGBA(255, 255, 255, 0x80));
        char t[48]; snprintf(t, sizeof t, "Arquivo %d de %d", inst_k + 1, inst_n);
        text(x + 100, y + 30 + line_h(0), t, 0, RGBA(184, 194, 224, 0x80));
    }
    if (rmsg_seq != rmsg_seen) { rmsg_seen = rmsg_seq; nt_title = "Mensagem do Claude"; nt_text = rmsg; rmsg_t = 720; }
    if (!news_loaded) { news_loaded = 1; int r = read_file(NEWS_FILE, news_cur, sizeof news_cur); if (r < 0) r = 0; news_cur[r < (int)sizeof news_cur ? r : (int)sizeof news_cur - 1] = 0; char *e = strchr(news_cur, '\n'); if (e) *e = 0; }
    if (news_seq != news_seen) {   // chegou novidade da internet: so mostra se for diferente da guardada
        news_seen = news_seq;
        if (news_txt[0] && strcmp(news_txt, news_cur)) { snprintf(news_cur, sizeof news_cur, "%s", news_txt); char b[250]; snprintf(b, sizeof b, "%s\n", news_cur); write_file(NEWS_FILE, b, 0); news_show(); }
    }
    if (rmsg_t > 0) {   // notificacao estilo PS5 no canto de cima
        rmsg_t--;
        float k = rmsg_t > 700 ? (720 - rmsg_t) / 20.0f : (rmsg_t < 20 ? rmsg_t / 20.0f : 1);
        float w = 380, x = CW - w - 24 + (1 - k) * 60, y = 56;
        int al = (int)(0x80 * k);
        rrect(x, y, w, 132, 16, RGBA(40, 40, 50, al));
        circle(x + 30, y + 30, 13, RGBA(120, 170, 255, al));
        text_c(x + 30, y + 30 - line_h(0) / 2, "C", 0, RGBA(16, 24, 40, al));
        text(x + 52, y + 30 - line_h(0) / 2, nt_title, 0, RGBA(154, 166, 200, al));
        text_wrap(x + 18, y + 54, w - 36, nt_text, 3, RGBA(255, 255, 255, al));
    }
}

static int med_ms;
static void media_chips(void) {   // 3.8: Fotos | Musica (quadrado troca)
    const char *c[2] = {"Fotos", "Musica"}; float x = 48;
    TS = 0.8f;
    for (int i = 0; i < 2; i++) { float w = text_w(c[i], 0) + 28; pill(x, 45, w, 22, i == med_sec ? RGBA(255, 255, 255, 0x80) : RGBA(44, 44, 56, 0x70));
        text(x + 14, 56 - line_h(0) / 2, c[i], 0, i == med_sec ? RGBA(16, 24, 40, 0x80) : RGBA(220, 226, 245, 0x80)); x += w + 10; }
    TS = 1;
}
static void draw_media(void) {
    if (!view_open) media_chips();
    if (med_sec) {
        if (!mp_n) mp_scan();
        if (!mp_n) { text(48, 150, "Nenhuma musica ainda", 1, RGBA(255, 255, 255, 0x80)); text(48, 200, "As trilhas dos jogos chegam pelas atualizacoes", 0, RGBA(184, 194, 224, 0x80)); return; }
        static char lb[40][64]; const char *l[40];
        for (int i = 0; i < mp_n; i++) { snprintf(lb[i], 64, "%s%s", mp_on && mp_i == i ? "Tocando: " : "", mp_names[i]); l[i] = lb[i]; }
        draw_list(l, mp_n, med_ms % mp_n);
        return;
    }
    if (!photos_scanned) scan_photos();
    if (!nphotos) {
        text(48, 150, "Nenhuma foto encontrada", 1, RGBA(255, 255, 255, 0x80));
        text(48, 200, "Coloque fotos .jpg ou .png na pasta FOTOS do pendrive", 0, RGBA(184, 194, 224, 0x80));
        return;
    }
    if (view_open) {   // foto em tela cheia, mantendo a proporcao
        if (ptex_for != sel_p) { img_free(&ptex); ptex_ok = img_load(photos[sel_p], 384, &ptex); ptex_for = sel_p; }
        rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x80));
        if (ptex_ok) {
            float k1 = CW / ptex.Width, k2 = CH / ptex.Height, k = k1 < k2 ? k1 : k2, w = ptex.Width * k, h = ptex.Height * k;
            tex_part(&ptex, CW / 2 - w / 2, CH / 2 - h / 2, w, h, 0, 0, ptex.Width, ptex.Height, RGBA(255, 255, 255, 0x80));
        } else text_c(CW / 2, CH / 2, "Nao consegui abrir esta foto", 0, RGBA(255, 255, 255, 0x80));
        char t[32]; snprintf(t, sizeof t, "%d / %d", sel_p + 1, nphotos);
        pill(CW / 2 - 50, CH - 44, 100, 30, RGBA(30, 30, 36, 0x80));
        text_c(CW / 2, CH - 29 - line_h(0) / 2, t, 0, RGBA(255, 255, 255, 0x80));
        if (ptex_ok) { TS = 0.78f; pill(40, CH - 46, text_w("Usar no perfil", 0) + 64, 34, RGBA(30, 30, 36, 0x80)); btn(48, CH - 29, B_TRI, "Usar no perfil"); TS = 1; }
        return;
    }
    const char *l[MAXP]; for (int i = 0; i < nphotos; i++) l[i] = base_name(photos[i]);
    draw_list(l, nphotos, sel_p);
}

// 2.8: icones desenhados (no lugar da letra): triangulo, traco grosso com pontas redondas e arco
static void tri(float x0, float y0, float x1, float y1, float x2, float y2, u64 c) {
    tbind(&tex_ico);
    gsKit_prim_triangle_texture(gs, &tex_ico, (x0 + DX) * SX, y0 * SY, 62, 62, (x1 + DX) * SX, y1 * SY, 66, 62, (x2 + DX) * SX, y2 * SY, 64, 66, 2, c);
}
static void seg(float x0, float y0, float x1, float y1, float w, u64 c) {
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy); if (l < 0.01f) l = 0.01f;
    float nx = -dy / l * w / 2, ny = dx / l * w / 2;
    tri(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, c);
    tri(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
    circle(x0, y0, w / 2, c); circle(x1, y1, w / 2, c);
}
// 3.7: 5 estrelas de 10 pontas (cheias = n, o resto so o contorno); volta a largura usada
static float stars(float x, float cy, float r, int n, u64 on, u64 off) {
    float gap = r * 0.55f;
    for (int s = 0; s < 5; s++) {
        float cx = x + r + s * (2 * r + gap), px[11], py[11];
        for (int k = 0; k <= 10; k++) { float a = -1.5707963f + k * 0.6283185f, rr = (k & 1) ? r * 0.42f : r; px[k] = cx + cosf(a) * rr; py[k] = cy + sinf(a) * rr; }
        if (s < n) for (int k = 0; k < 10; k++) tri(cx, cy, px[k], py[k], px[k + 1], py[k + 1], on);
        else for (int k = 0; k < 10; k++) seg(px[k], py[k], px[k + 1], py[k + 1], 1.2f, off);
    }
    return 5 * 2 * r + 4 * gap;
}
static void arc(float cx, float cy, float r, float w, float a0, float a1, u64 c) {   // angulos em graus, 0 = direita, sentido horario
    int n = (int)((a1 - a0) / 15) + 1; float px = 0, py = 0;
    for (int i = 0; i <= n; i++) {
        float a = (a0 + (a1 - a0) * i / n) * 0.0174533f, x = cx + cosf(a) * r, y = cy + sinf(a) * r;
        if (i) seg(px, py, x, y, w, c);
        px = x; py = y;
    }
}
static void cc_icon(int i, float cx, float cy, u64 fg, u64 bg) {
    if (i == 0) {   // Jogos: controle
        pill(cx - 14, cy - 7, 28, 13, fg); circle(cx - 10, cy + 5, 5.5f, fg); circle(cx + 10, cy + 5, 5.5f, fg);
        rect(cx - 12, cy - 1.5f, 8, 3, bg); rect(cx - 9.5f, cy - 4, 3, 8, bg);   // setas
        circle(cx + 6, cy - 2, 1.8f, bg); circle(cx + 10, cy + 1.5f, 1.8f, bg);   // botoes
    } else if (i == 1) {   // Imagem: tela com pe
        rrect(cx - 14, cy - 11, 28, 18, 4, fg); rrect(cx - 11, cy - 8, 22, 12, 2, bg);
        rect(cx - 1.5f, cy + 7, 3, 5, fg); pill(cx - 8, cy + 10, 16, 3.5f, fg);
    } else if (i == 2) {   // Atualizar: seta para baixo entrando na bandeja
        seg(cx, cy - 12, cx, cy + 2, 3.5f, fg); tri(cx - 7, cy - 1, cx + 7, cy - 1, cx, cy + 7, fg);
        seg(cx - 12, cy + 4, cx - 12, cy + 11, 3.5f, fg); seg(cx - 12, cy + 11, cx + 12, cy + 11, 3.5f, fg); seg(cx + 12, cy + 4, cx + 12, cy + 11, 3.5f, fg);
    } else if (i == 3) {   // Reiniciar: seta em circulo
        arc(cx, cy, 10, 3.5f, -60, 230, fg);
        float a = -60 * 0.0174533f, ex = cx + cosf(a) * 10, ey = cy + sinf(a) * 10;
        tri(ex - 6, ey - 5, ex + 5, ey - 4, ex - 1, ey + 6, fg);
    } else if (i == 4) {   // Desligar: simbolo de energia
        arc(cx, cy + 1, 10, 3.5f, -50, 230, fg); seg(cx, cy - 13, cx, cy - 1, 3.5f, fg);
    } else if (i == 5) {   // 3.7: Musica: nota
        circle(cx - 4, cy + 7, 5, fg); seg(cx + 0.5f, cy + 7, cx + 0.5f, cy - 11, 3, fg); seg(cx + 0.5f, cy - 11, cx + 9, cy - 7, 3, fg);
    } else if (i == 6) {   // Proxima
        tri(cx - 11, cy - 8, cx - 11, cy + 8, cx - 1, cy, fg); tri(cx - 1, cy - 8, cx - 1, cy + 8, cx + 9, cy, fg); seg(cx + 11, cy - 8, cx + 11, cy + 8, 3, fg);
    } else if (i == 7) {   // Alarme: relogio com sininhos
        arc(cx, cy + 1, 10, 3, -180, 180, fg); seg(cx, cy + 1, cx, cy - 5, 2.5f, fg); seg(cx, cy + 1, cx + 5, cy + 3, 2.5f, fg);
        circle(cx - 9, cy - 9, 3, fg); circle(cx + 9, cy - 9, 3, fg);
    } else {   // Busca: lupa
        arc(cx - 3, cy - 3, 8, 3, -180, 180, fg); seg(cx + 3, cy + 3, cx + 11, cy + 11, 3.5f, fg);
    }
}
static void control_center(void) {
    cc_k += ((cc_open ? 1.0f : 0.0f) - cc_k) * 0.2f;   // 3.9: sobe e desce suave
    if (cc_k < 0.02f) return;
    float k = cc_k, off = (1 - k) * (1 - k) * 240;
    rect(0, 0, CW, CH, RGBA(0, 0, 0, (int)(0x50 * k)));
    // cartoes
    float cw = 160, chh = 110, y = CH - 240 + off, x0 = 48;
    char a[3][64], b[3][64];
    snprintf(a[0], 64, "Jogo"); snprintf(b[0], 64, "%s", ngames ? games[sel_g].title : "Nenhum");
    snprintf(a[1], 64, "Internet"); snprintf(b[1], 64, "%s", net_state == 2 ? net_ip : (net_state == 1 ? "Conectando" : "Desligada"));
    char hc[8] = "--:--"; if (clock_min >= 0) snprintf(hc, sizeof hc, "%02d:%02d", clock_min / 60, clock_min % 60);
    snprintf(a[2], 64, "PS2 Console %s", VERSION); snprintf(b[2], 64, "%s", hc);
    for (int i = 0; i < 3; i++) {
        float x = x0 + i * (cw + 14);
        rrect(x, y, cw, chh, 16, RGBA(40, 40, 52, 0x80));
        text(x + 16, y + 14, a[i], 0, RGBA(154, 166, 200, 0x80));
        TS = 0.66f; char t[132]; fit(t, b[i], cw - 30, 1); text(x + 16, y + 20 + line_h(0), t, 1, RGBA(255, 255, 255, 0x80)); TS = 1;   // 3.8: cartoes menores
    }
    // barra de icones
    float by = CH - 110 + off;
    rrect(40, by, CW - 120, 74, 20, RGBA(28, 28, 36, 0x80));
    for (int i = 0; i < NCC; i++) {
        float stp = NCC > 1 ? (CW - 236) / (NCC - 1) : 0;   // 3.8: tudo dentro da area que a TV mostra if (stp > 120) stp = 120;
        float cx = 48 + 50 + i * stp, cy = by + 30 + (1 - k) * (1 - k) * (24 + i * 10);   // 3.9: icones chegam um atras do outro
        int on = i == cc_sel;
        if (on) circle(cx, cy, 24, RGBA(255, 255, 255, 0x80));
        circle(cx, cy, 21, on ? RGBA(255, 255, 255, 0x80) : RGBA(60, 60, 72, 0x80));
        cc_icon(cc_map[i], cx, cy, on ? RGBA(16, 24, 40, 0x80) : RGBA(255, 255, 255, 0x80), on ? RGBA(255, 255, 255, 0x80) : RGBA(60, 60, 72, 0x80));
        if (cc_fav & (1 << cc_map[i])) circle(cx + 17, cy - 17, 4, RGBA(255, 200, 70, 0x80));   // 3.7: favorito
        TS = 0.6f; text_c(cx, cy + 24, CC[cc_map[i]], 0, RGBA(200, 208, 230, 0x80)); TS = 1;
    }
}

static void reload_games(const char *keep) {   // recarrega a lista e volta para o mesmo jogo
    char k[160] = ""; if (keep) snprintf(k, sizeof k, "%s", keep);
    art_reset();
    scan_all(); sel_g = 0; focus = 0; mus_for = -2;
    for (int i = 0; k[0] && i < ngames; i++) if (!strcmp(games[i].file, k)) { sel_g = i; break; }
    if (sel_g >= ngames) sel_g = 0;
}
// 2.8: capas que faltam. A tela junta os IDs sem capa, a rede avisa o GitHub (que busca as capas
// em ate ~1 hora) e baixa as que ja estao la para mass0:/ART/<ID>_COV.jpg (a mesma pasta do OPL)
static int cv_manual, cv_auto_done;
static int covers_missing(int manual) {
    for (int i = 0; i < ngames; i++) if (!games[i].thumbState || games[i].thumbState == 3) return -1;   // ainda olhando as capas
    char ids[1600]; int n = 0, len = 0; ids[0] = 0;
    for (int i = 0; i < ngames; i++) {
        Game *g = &games[i]; if (g->thumbState != 2 || !g->id[0]) continue;
        if (len + 20 >= (int)sizeof ids) break;
        len += snprintf(ids + len, sizeof ids - len, "%s\"%s\"", n ? "," : "", g->id); n++;
    }
    if (!n || net_state != 2 || cv_state == 1) return n;
    char old[1600]; int r = read_file(APPDIR "capas_pedidas.txt", old, sizeof old - 1); old[r > 0 ? r : 0] = 0;
    char *e = strchr(old, '\n'); if (e) *e = 0;
    cv_post = manual || strcmp(old, ids);   // avisa o GitHub so se a lista mudou (ou se pediram)
    if (cv_post) { char b[1610]; snprintf(b, sizeof b, "%s\n", ids); write_file(APPDIR "capas_pedidas.txt", b, 0); }
    snprintf(cv_ids, sizeof cv_ids, "%s", ids); cv_manual = manual; cv_state = 1; cv_req = 1;
    return n;
}
// 3.7: IDs sem nota da critica: avisa o GitHub (uma vez por vez que liga, so se a lista mudou)
static void notas_missing(void) {
    for (int i = 0; i < ngames; i++) if (!games[i].thumbState || games[i].thumbState == 3) return;   // ainda lendo os IDs
    crit_asked = 1;
    char ids[1600]; int n = 0, len = 0; ids[0] = 0;
    for (int i = 0; i < ngames; i++) { Game *g = &games[i]; if (!g->id[0] || is_disc(g) || crit_get(g) != 0 || strstr(ids, g->id)) continue;
        if (len + 20 >= (int)sizeof ids) break; len += snprintf(ids + len, sizeof ids - len, "%s\"%s\"", n ? "," : "", g->id); n++; }
    if (!n) return;
    char old[1600]; int r = read_file(APPDIR "notas_pedidas.txt", old, sizeof old - 1); old[r > 0 ? r : 0] = 0;
    char *e = strchr(old, '\n'); if (e) *e = 0;
    if (!strcmp(old, ids)) return;
    char b[1610]; snprintf(b, sizeof b, "%s\n", ids); write_file(APPDIR "notas_pedidas.txt", b, 0);
    snprintf(crit_ids, sizeof crit_ids, "%s", ids); crit_post = 1;
}
static int saver_on; static unsigned idle_f;
static void saver(void) {   // tela quase toda preta com o relogio andando devagar
    anim_t++;
    rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x80));
    if (clock_min < 0) return;
    char c[12]; int hh = clock_min / 60, mm = clock_min % 60;
    if (clk12 > 0) snprintf(c, sizeof c, "%d:%02d %s", hh % 12 ? hh % 12 : 12, mm, hh < 12 ? "AM" : "PM"); else snprintf(c, sizeof c, "%02d:%02d", hh, mm);
    float x = CW / 2 + sinf(anim_t / 400.0f) * (CW / 4), y = CH / 2 + cosf(anim_t / 530.0f) * (CH / 4);
    text_c(x, y - line_h(1), c, 1, RGBA(255, 255, 255, 0x46));
    TS = 0.7f; text_c(x, y + 8, "Aperte qualquer botao", 0, RGBA(200, 200, 210, 0x28)); TS = 1;
}
static void set_video(int v) {
    cfg_prev = hd; cfg_video = v; cfg_pending = 1; cfg_save();
    nlog(v ? "trocando para 1080i" : "trocando para 480i");
    relaunch_self();
}

static int copy_file(const char *src, const char *dst);
static long fsize(const char *p) { int fd = fileXioOpen(p, 1); if (fd < 0) return -1; long n = fileXioLseek(fd, 0, 2); fileXioClose(fd); return n; }
// 3.6: o FreeMcBoot abre primeiro a copia do memory card (E1). Se ela ficou pela metade (card cheio ao atualizar),
// ele desiste e mostra o menu. Ele aperta em Ajustes para regravar a copia a partir do pendrive (so esse arquivo).
static int mc_elf_ok(void) { return mc_loader_ok(); }   // 3.7: no memory card fica o lancador
static __attribute__((unused)) int mc_elf_ok_old(void) {
    long a = fsize("mc0:/PS2CONSOLE/ps2console.elf"), b = fsize(APPDIR "ps2console.elf");
    if (a < 0 || b <= 0 || a != b) return 0;
    int fa = fileXioOpen("mc0:/PS2CONSOLE/ps2console.elf", 1), fb = fileXioOpen(APPDIR "ps2console.elf", 1); int same = fa >= 0 && fb >= 0;
    static char ba[16384], bb[16384];
    while (same) { int ra = fileXioRead(fa, ba, sizeof ba), rb = fileXioRead(fb, bb, sizeof bb); if (ra != rb) same = 0; else if (ra <= 0) break; else if (memcmp(ba, bb, ra)) same = 0; }
    if (fa >= 0) fileXioClose(fa); if (fb >= 0) fileXioClose(fb);
    return same;
}
static void boot_fix(void) {
    busy("Conferindo a copia do memory card...");
    if (mc_elf_ok()) { toast("A copia do memory card esta igual a do pendrive"); nlog("boot direto: copia do mc ja estava certa"); return; }
    busy("Gravando a copia no memory card (pode levar 1 minuto)...");
    int ok = mc_loader_put();   // 3.7: grava o lancador pequeno
    char m[96]; snprintf(m, sizeof m, "boot direto: copia do mc regravada %s (mc %ld, pendrive %ld)", ok ? "ok" : "FALHOU", fsize("mc0:/PS2CONSOLE/ps2console.elf"), fsize(APPDIR "ps2console.elf")); nlog(m);
    toast(ok ? "Pronto: desligue e ligue para testar o boot direto" : "Nao consegui gravar: o memory card pode estar cheio");
}
static void diag_build(void) {   // 3.1 (3.3: tambem enviado sozinho depois de uma travada)
                    int q = 0; for (int k = 0; k < NSLOT; k++) if (wk[k].st == 1 || wk[k].st == 2) q++;
                    temp_read();
                    snprintf(diag_buf, sizeof diag_buf,
                        "{\"versao\":\"" VERSION "\",\"imagem\":\"%s\",\"qps\":%d,\"perdidos\":%u,\"capa_ms\":%u,\"print_ms\":%u,\"fila\":%d,"
                        "\"cpu\":%d,\"gs\":%d,\"leitor\":%d,\"texturas_kb\":%u,\"vram_livre_kb\":%u,"
                        "\"trocas\":%u,\"da_memoria\":%u,\"capa_max_ms\":%u,\"print_max_ms\":%u,\"jogos\":%d,\"fotos\":%d,\"modo_leve\":%d,\"painel\":%d,\"temp_bruto\":\"%s\",\"temp_c10\":%d,\"fmcb\":\"%s\",\"mc_elf\":%ld,\"pen_elf\":%ld,\"disco\":\"%s %s\"}",
                        hd ? "1080i" : "480i", (int)(fps_now + 0.5f), (unsigned)fr_lost, pf_cov_ms, pf_snap_ms, q,
                        pm_cpu_pct, pm_gs_pct, pm_wk_pct, pm_tex_kb, vram_free_kb,
                        tr_n, tr_cache, tr_cov_max, tr_snap_max, ngames, nphotos, lite_on(), perf_on, temp_raw, temp_c10, fmcb_info, fsize("mc0:/PS2CONSOLE/ps2console.elf"), fsize(APPDIR "ps2console.elf"), disc_dbg, disc_test);
}
// 3.7: ficha do jogo (nota da critica, ano, genero e jogadores do IGDB + tempo jogado + parecidos da lista)
static void ficha_box(Game *g) {
    static char ln[8][96]; const char *lp[8]; int n = 0; char v[48];
    int c = crit_get(g);
    if (c > 0) snprintf(ln[n], 96, "Nota da critica: %d de 100", c); else snprintf(ln[n], 96, "Nota da critica: %s", c < 0 ? "sem nota" : "ainda buscando"); n++;
    if (crit_field(g, 1, v, sizeof v)) { snprintf(ln[n], 96, "Ano: %s", v); n++; }
    char gn[24] = ""; if (crit_field(g, 2, gn, sizeof gn)) { snprintf(ln[n], 96, "Genero: %s", gn); n++; }
    if (crit_field(g, 3, v, sizeof v)) { snprintf(ln[n], 96, "Jogadores: %s", v); n++; }
    if (g->played > 0) { char d[24]; fmt_dur(d, sizeof d, g->played); snprintf(ln[n], 96, "Tempo jogado: %s", d); n++; }
    if (gn[0]) {
        int m = 0, k = snprintf(ln[n], 96, "Parecidos na sua lista: ");
        for (int i = 0; i < ngames && m < 3; i++) { if (&games[i] == g) continue; char o[24]; if (crit_field(&games[i], 2, o, sizeof o) && !strcmp(o, gn)) { k += snprintf(ln[n] + k, 96 - k, "%s%.24s", m ? ", " : "", games[i].title); m++; } }
        if (m) n++;
    }
    for (int i = 0; i < n; i++) lp[i] = ln[i];
    char t[64]; snprintf(t, sizeof t, "%.40s", g->title); info_box(t, lp, n);
}
static int has_ci(const char *h, const char *nd) {   // contem, sem ligar para maiusculas
    int L = strlen(nd); if (!L) return 0;
    for (; *h; h++) { int k = 0; while (k < L && h[k] && tolower((unsigned char)h[k]) == tolower((unsigned char)nd[k])) k++; if (k == L) return 1; }
    return 0;
}
static void search_go(const char *q) {
    for (int i = 0; i < ngames; i++) if (has_ci(games[i].title, q)) { tab = 0; sel_g = i; focus = 0; tab_fade = 14; char t[132]; snprintf(t, sizeof t, "Achei: %.60s", games[i].title); toast(t); return; }
    for (int i = 0; i < napps; i++) if (has_ci(apps[i].title, q)) { tab = 1; sel_a = i; tab_fade = 14; char t[132]; snprintf(t, sizeof t, "Achei: %.60s", apps[i].title); toast(t); return; }
    toast("Nada encontrado com esse nome");
}
static void alarm_cycle(void) {   // 3.6 (3.7: tambem na central): desligado -> 15 min -> 30 min -> 1 h -> desligado
    static const int M[] = {0, 15, 30, 60}; static int k; k = (k + 1) % 4;
    alarm_at = M[k] ? (long)time(NULL) + M[k] * 60L : 0;
    char t[48]; if (M[k]) snprintf(t, sizeof t, "Alarme em %d min", M[k]); else snprintf(t, sizeof t, "Alarme desligado"); toast(t);
}
static void mp_toggle(void) {
    if (!mp_on) { mp_scan(); if (!mp_n) { toast("Ainda nao ha musicas no PS2 Console"); return; } mp_on = 1; mp_seen = mus_loops; toast("Musica tocando em todo o PS2 Console"); }
    else { mp_on = 0; toast("Musica parada"); }
}
static void saves_backup(void) {   // 3.7: copia as pastas de save do memory card para mass0:/SAVES_BACKUP/ (troca a copia anterior)
    static char nm[64][40]; int ns = 0, files = 0, fail = 0;
    busy("Copiando os saves para o pendrive...");
    int fd = fileXioDopen("mc0:/"); if (fd < 0) { toast("Memory card 1 nao encontrado"); return; }
    iox_dirent_t e;
    while (fileXioDread(fd, &e) > 0 && ns < 64) {
        if (!(e.stat.mode & FIO_S_IFDIR) || e.name[0] == '.') continue;
        const char *sys[] = {"BOOT", "SYS-CONF", "PS2CONSOLE", "OPL", "APPS", "BAEXEC", "BEEXEC", "BIEXEC", "BCEXEC", "BXEXEC", "B?EXEC", "FORTUNA", "PS2BBL"};
        int skip = 0; for (int k = 0; k < 13; k++) if (!strncasecmp(e.name, sys[k], strlen(sys[k]))) skip = 1;
        if (!skip) snprintf(nm[ns++], 40, "%s", e.name);
    }
    fileXioDclose(fd);
    fileXioMkdir("mass0:/SAVES_BACKUP", 0777);
    for (int i = 0; i < ns; i++) {
        char sd[64], dd[80]; snprintf(sd, sizeof sd, "mc0:/%s/", nm[i]); snprintf(dd, sizeof dd, "mass0:/SAVES_BACKUP/%s", nm[i]); fileXioMkdir(dd, 0777);
        static char fl[32][40]; int nf = 0; int d = fileXioDopen(sd); if (d < 0) { fail++; continue; }
        while (fileXioDread(d, &e) > 0 && nf < 32) if (!(e.stat.mode & FIO_S_IFDIR) && e.name[0] != '.') snprintf(fl[nf++], 40, "%s", e.name);
        fileXioDclose(d);
        for (int k = 0; k < nf; k++) { char a[110], b[130]; snprintf(a, sizeof a, "%s%s", sd, fl[k]); snprintf(b, sizeof b, "%s/%s", dd, fl[k]); if (copy_file(a, b) == 0) files++; else fail++; }
    }
    char t[96]; snprintf(t, sizeof t, fail ? "%d saves copiados, %d arquivos falharam" : "%d saves copiados para SAVES_BACKUP no pendrive", ns, fail); toast(t);
    char m[80]; snprintf(m, sizeof m, "backup dos saves: %d pastas, %d arquivos, %d falhas", ns, files, fail); nlog(m);
}
// 3.8: icones das categorias dos Ajustes
static void set_icon(int k, float cx, float cy, u64 fg, u64 bg) {
    if (k == 0) {   // Sistema: engrenagem
        for (int i = 0; i < 8; i++) { float a = i * 0.785398f, c = cosf(a), s2 = sinf(a); seg(cx + c * 8, cy + s2 * 8, cx + c * 13, cy + s2 * 13, 4.5f, fg); }
        circle(cx, cy, 10, fg); circle(cx, cy, 4, bg);
    } else if (k == 1) cc_icon(1, cx, cy, fg, bg);   // Tela e som: TV
    else if (k == 2) {   // Acessibilidade: pessoa de bracos abertos
        circle(cx, cy - 10, 3.6f, fg); seg(cx - 11, cy - 4, cx + 11, cy - 4, 3, fg); seg(cx, cy - 4, cx, cy + 4, 3.5f, fg);
        seg(cx, cy + 4, cx - 6, cy + 13, 3, fg); seg(cx, cy + 4, cx + 6, cy + 13, 3, fg);
    } else if (k == 3) {   // Armazenamento: 3 gavetas
        for (int i = 0; i < 3; i++) { rrect(cx - 13, cy - 12 + i * 8.5f, 26, 7, 2.5f, fg); circle(cx + 8, cy - 8.5f + i * 8.5f, 1.4f, bg); }
    } else if (k == 4) cc_icon(0, cx, cy, fg, bg);   // Jogos: controle
    else if (k == 5) {   // Manutencao: chave inglesa
        seg(cx - 9, cy + 9, cx + 3, cy - 3, 4.5f, fg); circle(cx + 6, cy - 6, 6.5f, fg); circle(cx + 9, cy - 9, 3, bg);
    } else {   // Usuarios: busto
        circle(cx, cy - 6, 5.5f, fg); pill(cx - 11, cy + 2, 22, 12, fg);
    }
}
static void set_grid(void) {
    float tw = 112, th = 100, gap = 12, x0 = 48 + (CW - 96 - (4 * tw + 3 * gap)) / 2, y0 = 70;
    static float hx = -1, hy, gk; static int gl = -1;   // 3.9: gk = quanto o escolhido ja cresceu
    if (gl != set_gi) { gl = set_gi; gk = 0; } gk += (1 - gk) * 0.22f;
    for (int k = 0; k < NSCAT; k++) {
        int r = k / 4, c = k % 4; float rx = x0 + c * (tw + gap) + (r ? (tw + gap) / 2 : 0), ry = y0 + r * (th + gap);
        int on = k == set_gi;
        if (on) { if (hx < 0) { hx = rx; hy = ry; } hx += (rx - hx) * 0.35f; hy += (ry - hy) * 0.35f; }
        rrect(rx, ry, tw, th, 18, RGBA(40, 42, 54, 0x70));
        if (on) { float e = 5 * gk; rrect(hx - 3 - e, hy - 3 - e, tw + 6 + 2 * e, th + 6 + 2 * e, 21, RGBA(255, 255, 255, 0x80)); rrect(hx - e, hy - e, tw + 2 * e, th + 2 * e, 18, RGBA(250, 250, 255, 0x80)); }
        float cx = rx + tw / 2, cy = ry + 38;
        if (on) cy -= 3 * gk;
        circle(cx, cy, on ? 24 + 3 * gk : 24, on ? RGBA(20, 28, 48, 0x80) : RGBA(64, 66, 82, 0x80));
        set_icon(k, cx, cy, RGBA(255, 255, 255, 0x80), on ? RGBA(20, 28, 48, 0x80) : RGBA(64, 66, 82, 0x80));
        TS = 0.8f; text_c(cx, ry + 74, SCAT_NAME[k], 0, on ? RGBA(16, 24, 40, 0x80) : RGBA(230, 234, 250, 0x80)); TS = 1;
    }
    TS = 0.8f; text_c(CW / 2, y0 + 2 * (th + gap) + 8, SCAT_SUB[set_gi % NSCAT], 0, RGBA(154, 166, 200, 0x80)); TS = 1;
}
// 3.8: Busca em aba propria, com teclado na tela; os resultados aparecem enquanto digita
static const char *KB_ROWS[4] = {"ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ0123", "456789-':&"};
static int kb_r, kb_c, sr_focus, sr_sel, sr_n, kb_fl, kb_fr, kb_fc; static char sr_q[25];   // 3.9: kb_fl = piscada da tecla apertada
typedef struct { int kind, idx; char label[64]; } SRes; static SRes sr[8];
static void search_run(void) {
    sr_n = 0; if (!sr_q[0]) return;
    for (int i = 0; i < ngames && sr_n < 8; i++) if (has_ci(games[i].title, sr_q)) { sr[sr_n].kind = 0; sr[sr_n].idx = i; snprintf(sr[sr_n].label, 64, "%s", games[i].title); sr_n++; }
    for (int i = 0; i < napps && sr_n < 8; i++) if (has_ci(apps[i].title, sr_q)) { sr[sr_n].kind = 1; sr[sr_n].idx = i; snprintf(sr[sr_n].label, 64, "%s", apps[i].title); sr_n++; }
    if (!mp_n) mp_scan();
    for (int i = 0; i < mp_n && sr_n < 8; i++) if (has_ci(mp_names[i], sr_q)) { sr[sr_n].kind = 2; sr[sr_n].idx = i; snprintf(sr[sr_n].label, 64, "%s", mp_names[i]); sr_n++; }
    if (sr_sel >= sr_n) sr_sel = 0;
}
static void search_open(int k) {
    SRes *r = &sr[k];
    if (r->kind == 0) { tab = 0; sel_g = r->idx; focus = 0; tab_fade = 14; tab_dir = -1; }
    else if (r->kind == 1) { tab = 1; sel_a = r->idx; tab_fade = 14; tab_dir = -1; }
    else { mp_on = 1; mp_i = r->idx; mp_seen = mus_loops; toast("Musica tocando em todo o PS2 Console"); }
    sr_focus = 0;
}
static void search_input(u32 p) {
    int L = strlen(sr_q);
    if (sr_focus) {
        if (p & PAD_DOWN) sr_sel = (sr_sel + 1) % sr_n;
        if (p & PAD_UP) sr_sel = (sr_sel + sr_n - 1) % sr_n;
        if (p & (PAD_LEFT | PAD_CIRCLE)) sr_focus = 0;
        if ((p & PAD_CROSS) && sr_n) search_open(sr_sel);
        return;
    }
    if (p & PAD_RIGHT) {   // na ultima coluna, a seta para a direita vai para os resultados
        int edge = kb_r < 4 ? kb_c == 9 : kb_c >= 5;
        if (edge && sr_n) { sr_focus = 1; sr_sel = 0; return; }
        kb_c = kb_r == 4 ? 5 : (kb_c + 1) % 10;
    }
    if (p & PAD_LEFT) kb_c = kb_r == 4 ? (kb_c >= 5 ? 0 : kb_c) : (kb_c + 9) % 10;
    if (p & PAD_DOWN) kb_r = (kb_r + 1) % 5;
    if (p & PAD_UP) kb_r = (kb_r + 4) % 5;
    int ch = 0, del = 0;
    if (p & PAD_CROSS) { if (kb_r < 4) ch = KB_ROWS[kb_r][kb_c]; else if (kb_c < 5) ch = ' '; else del = 1; }
    if (p & PAD_TRIANGLE) ch = ' ';
    if (p & PAD_SQUARE) del = 1;
    if (p & PAD_START) { if (sr_n) search_open(0); return; }
    if (ch || del) { kb_fl = 12; kb_fr = kb_r; kb_fc = kb_r < 4 ? kb_c : (kb_c < 5 ? 0 : 1); }
    if (ch && L < 24 && !(ch == ' ' && (!L || sr_q[L - 1] == ' '))) { sr_q[L] = ch; sr_q[L + 1] = 0; search_run(); nav_click(); }
    if (del && L) { sr_q[L - 1] = 0; search_run(); }
}
static void draw_search(void) {
    float fx = 40, fy = 64, fw = 344;
    rrect(fx, fy, fw, 36, 14, RGBA(28, 30, 40, 0x80)); rrect(fx + 1, fy + 1, fw - 2, 34, 13, RGBA(44, 46, 60, 0x70));
    arc(fx + 20, fy + 16, 6, 2.2f, -180, 180, RGBA(170, 180, 210, 0x80)); seg(fx + 24, fy + 20, fx + 29, fy + 25, 2.4f, RGBA(170, 180, 210, 0x80));
    TS = 0.9f;
    if (sr_q[0]) { char t[40]; snprintf(t, sizeof t, "%s%s", sr_q, (anim_t / 30) % 2 ? "|" : ""); text(fx + 40, fy + 18 - line_h(0) / 2, t, 0, RGBA(255, 255, 255, 0x80)); }
    else text(fx + 40, fy + 18 - line_h(0) / 2, "Jogo, app ou musica", 0, RGBA(120, 130, 160, 0x80));
    TS = 1;
    float kx = 40, ky = 114, kw = 31, kh = 30, g = 3.4f;
    for (int r = 0; r < 5; r++) for (int c = 0; c < (r < 4 ? 10 : 2); c++) {
        float x = kx + (r < 4 ? c * (kw + g) : c * 5 * (kw + g)), w = r < 4 ? kw : 5 * kw + 4 * g, y = ky + r * (kh + g);
        int on = !sr_focus && kb_r == r && (r < 4 ? kb_c == c : (kb_c < 5 ? c == 0 : c == 1));
        int fl = kb_fl > 0 && kb_fr == r && kb_fc == c; float e = fl ? kb_fl * 0.25f : 0;
        rrect(x - e, y - e, w + 2 * e, kh + 2 * e, 8, fl ? RGBA(110 + kb_fl * 10, 160 + kb_fl * 7, 255, 0x80) : on ? RGBA(255, 255, 255, 0x80) : RGBA(46, 48, 62, 0x78));
        char t[8]; if (r < 4) { t[0] = KB_ROWS[r][c]; t[1] = 0; } else snprintf(t, sizeof t, "%s", c ? "Apagar" : "Espaco");
        TS = 0.82f; text_c(x + w / 2, y + kh / 2 - line_h(0) / 2, t, 0, on || fl ? RGBA(16, 24, 40, 0x80) : RGBA(235, 240, 255, 0x80)); TS = 1;
    }
    if (kb_fl > 0) kb_fl--;
    float rx = 396, ry = 64, rw = CW - 396 - 80, rh = 5 * (kh + g) + 50 - 2;
    rrect(rx, ry, rw, rh, 16, RGBA(30, 32, 42, 0x78));
    TS = 0.72f; text(rx + 14, ry + 10, "Resultados", 0, RGBA(154, 166, 200, 0x80));
    float ly = ry + 32, lh = 28;
    if (!sr_q[0]) text(rx + 14, ly + 4, "Aparecem enquanto voce digita", 0, RGBA(120, 130, 160, 0x80));
    else if (!sr_n) text(rx + 14, ly + 4, "Nada encontrado", 0, RGBA(120, 130, 160, 0x80));
    for (int i = 0; i < sr_n; i++) {
        float y = ly + i * lh; int on = sr_focus && sr_sel == i;
        if (on) pill(rx + 6, y - 2, rw - 12, lh - 2, RGBA(255, 255, 255, 0x80));
        u64 dot = sr[i].kind == 0 ? RGBA(110, 160, 255, 0x80) : sr[i].kind == 1 ? RGBA(110, 220, 150, 0x80) : RGBA(255, 130, 190, 0x80);
        circle(rx + 18, y + lh / 2 - 1, 4, dot);
        char t[132]; fit(t, sr[i].label, rw - 44, 0); text(rx + 30, y + lh / 2 - 1 - line_h(0) / 2, t, 0, on ? RGBA(16, 24, 40, 0x80) : RGBA(235, 240, 255, 0x80));
    }
    TS = 1;
}
// 3.10: resumo da semana, estatistica geral e teste do controle
static void week_add(const char *nm, long el) {   // semana.txt: "dia segundos nome" (guarda 2 semanas)
    static char b[8192], o[8192]; int r = read_file(APPDIR "semana.txt", b, sizeof b - 1); b[r > 0 ? r : 0] = 0;
    long today = (long)(time(NULL) / 86400); int w = 0;
    for (char *l = b; l && *l; ) { char *nl = strchr(l, '\n'); if (nl) *nl = 0; long d = atol(l);
        if (d >= today - 13 && *l && w + (int)strlen(l) + 2 < (int)sizeof o - 200) w += snprintf(o + w, sizeof o - w, "%s\n", l); l = nl ? nl + 1 : NULL; }
    snprintf(o + w, sizeof o - w, "%ld %ld %.150s\n", today, el, nm); write_file(APPDIR "semana.txt", o, 0);
}
static void week_box(void) {
    static char b[8192]; int r = read_file(APPDIR "semana.txt", b, sizeof b - 1); b[r > 0 ? r : 0] = 0;
    long today = (long)(time(NULL) / 86400), cur = 0, prev = 0; int days = 0; long seen[7] = {0};
    static char gn[24][64]; static long gt[24]; int ng = 0;
    for (char *l = b; l && *l; ) { char *nl = strchr(l, '\n'); long d = 0, s = 0; int k = 0; char nm[160] = "";
        if (sscanf(l, "%ld %ld %n", &d, &s, &k) >= 2) { int L = nl ? (int)(nl - l) - k : (int)strlen(l + k); if (L > 63) L = 63; if (L > 0) { memcpy(nm, l + k, L); nm[L] = 0; }
            if (d > today - 7 && d <= today) { cur += s; int di = (int)(today - d); if (!seen[di]) { seen[di] = 1; days++; }
                int g = 0; while (g < ng && strcmp(gn[g], nm)) g++; if (g == ng && ng < 24) { snprintf(gn[ng], 64, "%s", nm); gt[ng++] = 0; } if (g < 24) gt[g] += s; }
            else if (d > today - 14 && d <= today - 7) prev += s; }
        l = nl ? nl + 1 : NULL; }
    static char ln[8][96]; const char *lp[8]; int n = 0; char a[24], c[24];
    if (!cur) snprintf(ln[n++], 96, "Nenhum jogo nos ultimos 7 dias");
    else { fmt_dur(a, sizeof a, cur); snprintf(ln[n++], 96, "Ultimos 7 dias: %s, em %d dia%s", a, days, days > 1 ? "s" : ""); }
    if (prev) { fmt_dur(c, sizeof c, prev); snprintf(ln[n++], 96, "Semana anterior: %s", c); }
    for (int i = 0; i < ng && n < 7; i++) { int m = i; for (int j = i + 1; j < ng; j++) if (gt[j] > gt[m]) m = j;
        long t = gt[i]; gt[i] = gt[m]; gt[m] = t; char tn[64]; snprintf(tn, 64, "%s", gn[i]); snprintf(gn[i], 64, "%s", gn[m]); snprintf(gn[m], 64, "%s", tn);
        if (i < 3) { fmt_dur(a, sizeof a, gt[i]); snprintf(ln[n++], 96, "- %.40s: %s", gn[i], a); } }
    if (!b[0]) snprintf(ln[n++], 96, "O tempo de cada jogo aparece aqui depois que voce jogar");
    for (int i = 0; i < n; i++) lp[i] = ln[i];
    info_box("Resumo da semana", lp, n);
}
static void stats_box(void) {
    static char b[4096]; int r = read_file(APPDIR "tempo_jogado.txt", b, sizeof b - 1); b[r > 0 ? r : 0] = 0;
    long tot = 0, best = 0; int played = 0; char bn[64] = ""; static char gname[12][24]; static long gtime[12]; int ngn = 0;
    for (char *l = b; l && *l; ) { char *nl = strchr(l, '\n'); int L = nl ? (int)(nl - l) : (int)strlen(l); char ln_[200]; if (L > 199) L = 199; memcpy(ln_, l, L); ln_[L] = 0;
        char *sp = strrchr(ln_, ' '); if (sp) { *sp = 0; long s = atol(sp + 1); if (s > 0) { tot += s; played++; if (s > best) { best = s; snprintf(bn, sizeof bn, "%s", ln_); }
            for (int i = 0; i < ngames; i++) if (!strcmp(games[i].title, ln_)) { char g[24]; if (crit_field(&games[i], 2, g, sizeof g)) { int k = 0; while (k < ngn && strcmp(gname[k], g)) k++;
                if (k == ngn && ngn < 12) { snprintf(gname[ngn], 24, "%s", g); gtime[ngn++] = 0; } if (k < 12) gtime[k] += s; } break; } } }
        l = nl ? nl + 1 : NULL; }
    int nd = 0, nf = 0; for (int i = 0; i < ngames; i++) { if (is_disc(&games[i])) nd++; if (games[i].fav) nf++; }
    static char ln[8][96]; const char *lp[8]; int n = 0; char a[24];
    snprintf(ln[n++], 96, "Jogos na lista: %d (favoritos: %d)", ngames - nd, nf);
    snprintf(ln[n++], 96, "Jogos ja jogados aqui: %d", played);
    fmt_dur(a, sizeof a, tot); snprintf(ln[n++], 96, "Tempo total jogando: %s", tot ? a : "nada ainda");
    if (best) { fmt_dur(a, sizeof a, best); snprintf(ln[n++], 96, "Mais jogado: %.36s (%s)", bn, a); }
    if (ngn) { int m = 0; for (int i = 1; i < ngn; i++) if (gtime[i] > gtime[m]) m = i; snprintf(ln[n++], 96, "Genero que voce mais joga: %s", gname[m]); }
    { char d[24]; fmt_dur(d, sizeof d, today_secs()); snprintf(ln[n++], 96, "Hoje: %s", today_secs() ? d : "nada ainda"); }
    for (int i = 0; i < n; i++) lp[i] = ln[i];
    info_box("Estatistica geral", lp, n);
}
static void pad_test(void) {   // cada botao acende quando aperta; analogicos mostram para onde vao
    static const struct { u32 m; const char *n; } B[] = {{PAD_CROSS, "X"}, {PAD_CIRCLE, "O"}, {PAD_TRIANGLE, "Triangulo"}, {PAD_SQUARE, "Quadrado"},
        {PAD_UP, "Cima"}, {PAD_DOWN, "Baixo"}, {PAD_LEFT, "Esquerda"}, {PAD_RIGHT, "Direita"}, {PAD_L1, "L1"}, {PAD_L2, "L2"}, {PAD_R1, "R1"}, {PAD_R2, "R2"},
        {PAD_L3, "L3"}, {PAD_R3, "R3"}, {PAD_SELECT, "SELECT"}, {PAD_START, "START"}};
    static u32 seen; seen = 0; int hold = 0;
    for (int f = 0;; f++) {
        u32 now = pad_read();
#ifdef DEMO
        now = (f / 40) % 2 ? PAD_CROSS | PAD_L1 | PAD_UP : PAD_TRIANGLE; if (f == 30000) break;
#endif
        seen |= now;
        if (now == PAD_START) { if (++hold > 90) break; } else hold = 0;
        background(); topbar(); rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x40));
        float x0 = 44, y0 = 62, w = CW - 124;
        rrect(x0, y0, w, CH - 120, 20, RGBA(0, 0, 0, 0x78));
        text(x0 + 22, y0 + 14, "Teste do controle", 1, RGBA(255, 255, 255, 0x80));
        TS = 0.74f; text(x0 + 22, y0 + 18 + line_h(1) / 0.74f, hold ? "Saindo..." : "Aperte cada botao (verde = ja funcionou). Segure START para sair.", 0, RGBA(154, 166, 200, 0x80)); TS = 1;
        float bw = (w - 44 - 3 * 10) / 4, bh = 30, by = y0 + 76;
        for (int i = 0; i < 16; i++) {
            float x = x0 + 22 + (i % 4) * (bw + 10), y = by + (i / 4) * (bh + 8); int on = (now & B[i].m) != 0, ok = (seen & B[i].m) != 0;
            rrect(x, y, bw, bh, 10, on ? RGBA(255, 255, 255, 0x80) : ok ? RGBA(40, 110, 70, 0x80) : RGBA(46, 48, 62, 0x78));
            TS = 0.8f; text_c(x + bw / 2, y + bh / 2 - line_h(0) / 2, B[i].n, 0, on ? RGBA(16, 24, 40, 0x80) : RGBA(235, 240, 255, 0x80)); TS = 1;
        }
        float ay = by + 4 * (bh + 8) + 36;
        for (int s = 0; s < 2; s++) {   // analogicos
            float cx = x0 + w / 2 + (s ? 70 : -70); int hx = s ? pad_rx : pad_lx, hy = s ? pad_ry : pad_ly;
            circle(cx, ay, 30, RGBA(60, 64, 80, 0x80)); circle(cx, ay, 28, RGBA(30, 32, 42, 0x80));
            circle(cx + (hx - 128) * 22 / 128.0f, ay + (hy - 128) * 22 / 128.0f, 7, RGBA(110, 160, 255, 0x80));
            TS = 0.7f; text_c(cx, ay + 36, s ? "Analogico direito" : "Analogico esquerdo", 0, RGBA(154, 166, 200, 0x80)); TS = 1;
        }
        present();
    }
    mbox_eat = 1;
    int cnt = 0; for (int i = 0; i < 16; i++) if (seen & B[i].m) cnt++;
    char m[64]; snprintf(m, sizeof m, "teste do controle: %d de 16 botoes", cnt); nlog(m);
}
static void input(u32 p) {
    if (name_mode) {
#ifdef DEMO
        if (p & (PAD_R1 | PAD_L1)) name_mode = 0;   // so na foto do emulador: fecha e segue trocando de aba
        if (!name_mode) {} else
#endif
        {
        int n = strlen(name_buf);
        if (p & PAD_UP) name_step(1);
        if (p & PAD_DOWN) name_step(-1);
        if (p & PAD_LEFT) { if (name_cur > 0) name_cur--; }
        if (p & PAD_RIGHT) { if (name_cur < n - 1) name_cur++; else if (n < name_lim) { name_buf[n] = 'a'; name_buf[n + 1] = 0; name_cur = n; } }
        if ((p & PAD_SQUARE) && n > 1) { memmove(name_buf + name_cur, name_buf + name_cur + 1, n - name_cur); if (name_cur >= n - 1) name_cur = n - 2; }
        if (p & PAD_CIRCLE) name_mode = 0;
        if ((p & (PAD_CROSS | PAD_START)) && name_game == 2) {   // 3.7: Busca
            int e = strlen(name_buf); while (e > 0 && name_buf[e - 1] == ' ') name_buf[--e] = 0;
            char *b = name_buf; while (*b == ' ') b++;
            name_mode = 0; if (*b) search_go(b); return;
        }
        if ((p & PAD_TRIANGLE) && name_game == 1) { line_put(REN_FILE, base_name(name_file), '|', ""); name_mode = 0; reload_games(name_file); toast("Nome original de volta"); return; }
        if ((p & (PAD_CROSS | PAD_START)) && name_game == 1) {
            int e = strlen(name_buf); while (e > 0 && name_buf[e - 1] == ' ') name_buf[--e] = 0;
            char *b = name_buf; while (*b == ' ') b++;
            if (*b) { line_put(REN_FILE, base_name(name_file), '|', b); reload_games(name_file); toast("Nome do jogo salvo"); }
            name_mode = 0; return;
        }
        if (p & (PAD_CROSS | PAD_START)) {
            int e = strlen(name_buf); while (e > 0 && name_buf[e - 1] == ' ') name_buf[--e] = 0;
            char *b = name_buf; while (*b == ' ') b++;
            if (*b) { snprintf(prof_name, sizeof prof_name, "%s", b); char f[24]; snprintf(f, sizeof f, "%s\n", prof_name); write_file(pf("perfil.txt"), f, 0); toast("Nome salvo"); }
            name_mode = 0;
        }
        return;
        }
    }
    if ((p & PAD_SELECT) && !pin_mode) { cc_build(); cc_open = !cc_open; cc_sel = 0; opt_open = 0; return; }
    if (cc_open) {
        if (p & PAD_RIGHT) cc_sel = (cc_sel + 1) % NCC;
        if (p & PAD_LEFT) cc_sel = (cc_sel + NCC - 1) % NCC;
        if (p & (PAD_CIRCLE | PAD_TRIANGLE)) cc_open = 0;
        if (p & PAD_SQUARE) {   // 3.7: marca ou tira dos favoritos (vao para o comeco da barra)
            int it = cc_map[cc_sel % NCC]; cc_fav ^= 1 << it; char b[16]; snprintf(b, sizeof b, "%d\n", cc_fav); write_file(APPDIR "central_favoritos.txt", b, 0);
            cc_build(); for (int i = 0; i < NCC; i++) if (cc_map[i] == it) cc_sel = i;
            toast(cc_fav & (1 << it) ? "Favorito: fica no comeco da central" : "Tirado dos favoritos");
        }
        if (p & PAD_CROSS) {
            cc_open = 0;
            int it = cc_map[cc_sel % NCC];
            if (it == 0) { tab = 0; tab_fade = 14; tab_dir = -1; }
            if (it == 1) set_video(!hd);
            if (it == 2) { if (upd_state == 6) upd_state = 2; else { upd_req = 1; toast(net_state == 2 ? "Procurando atualizacao..." : "Sem internet agora"); } }
            if (it == 3) relaunch_self();
            if (it == 4) { busy("Desligando..."); net_quiet(); poweroffShutdown(); }
            if (it == 5) mp_toggle();
            if (it == 6) { if (!mp_on) mp_toggle(); else if (mp_n) { mp_i = (mp_i + 1) % mp_n; } }
            if (it == 7) alarm_cycle();
            if (it == 8) { tab = 4; tab_fade = 14; tab_dir = 1; }   // 3.8: Busca tem aba propria
        }
        return;
    }
    if (p & (PAD_R1 | PAD_L1)) { hw_open = 0; info_open = 0; set_cat = -1; }   // 3.9: voltar aos Ajustes mostra a grade de novo
    if (p & PAD_R1) { tab = (tab + 1) % NTABS; opt_open = 0; view_open = 0; tab_fade = 14; tab_dir = 1; return; }
    if (p & PAD_L1) { tab = (tab + NTABS - 1) % NTABS; opt_open = 0; view_open = 0; tab_fade = 14; tab_dir = -1; return; }
    if (tab == 0 && ngames && opt_open) {
        if (p & PAD_DOWN) opt_sel = (opt_sel + 1) % NOPT;
        if (p & PAD_UP) opt_sel = (opt_sel + NOPT - 1) % NOPT;
        if (p & (PAD_CIRCLE | PAD_TRIANGLE)) opt_open = 0;
        if (p & PAD_CROSS) {
            opt_open = 0;
            if (opt_sel == 0) { if (file_exists("mass0:/APPS/neutrino/neutrino.elf") || (!games[sel_g].neu && opl_ready())) { press_f = 0; press_g = sel_g; rumble(14); } else toast("Neutrino nao encontrado em APPS/neutrino"); }
            if (opt_sel == 9) ficha_box(&games[sel_g]);   // 3.7
            if (opt_sel == 1) { Game *g = &games[sel_g]; g->gsm = (g->gsm + 1) % 5; gsm_save(); toast(g->gsm ? "Se o jogo travar ou tremer, troque o modo aqui" : "Video original do jogo"); opt_open = 1; }
            if (opt_sel == 2) { Game *g = &games[sel_g]; char f[160]; snprintf(f, sizeof f, "%s", g->file);
                g->fav = !g->fav; list_set(FAV_FILE, base_name(f), g->fav); toast(g->fav ? "Favorito: fica no comeco da lista" : "Tirado dos favoritos"); reload_games(f); }
            if (opt_sel == 3) { Game *g = &games[sel_g]; char f[160]; snprintf(f, sizeof f, "%s", g->file);
                g->hid = !g->hid; list_set(HID_FILE, base_name(f), g->hid);
                if (g->hid && !show_hidden) { int at = sel_g; reload_games(NULL); sel_g = ngames ? (at < ngames ? at : ngames - 1) : 0; toast("Escondido. Para ver de novo: Ajustes > Jogos escondidos"); }
                else { nhidden += g->hid ? 1 : -1; toast(g->hid ? "Escondido" : "Volta a aparecer na lista"); } }
            if (opt_sel == 4) { name_open_game(&games[sel_g]); }
            if (opt_sel == 5) { Game *g = &games[sel_g]; char f[160], v[8]; snprintf(f, sizeof f, "%s", g->file); g->gc = (g->gc + 1) % NGC;
                snprintf(v, sizeof v, "%d", g->gc); line_put(GC_FILE, base_name(f), ' ', g->gc ? v : ""); toast(g->gc ? "Se o jogo travar ou ficar com tela preta, teste outro modo" : "Compatibilidade desligada"); opt_open = 1; }
            if (opt_sel == 8 && !is_disc(&games[sel_g])) { Game *g = &games[sel_g]; char f[160], v[8]; snprintf(f, sizeof f, "%s", g->file); g->nota = (g->nota + 1) % 6;   // 3.5: nota 1 a 5 (X de novo troca)
                snprintf(v, sizeof v, "%d", g->nota); line_put(NOTA_FILE, base_name(f), ' ', g->nota ? v : ""); opt_open = 1; }
            if (opt_sel == 6) { Game *g = &games[sel_g]; char f[160]; snprintf(f, sizeof f, "%s", g->file); g->neu = !g->neu; list_set(APPDIR "jogos_neutrino.txt", base_name(f), g->neu);   // 3.7
                toast(g->neu ? "Este jogo abre pelo Neutrino (sem volta)" : opl_ready() ? "Este jogo abre pelo OPL: no jogo, L1+L2+R1+R2+SELECT+START volta" : "Abre pelo OPL assim que ele terminar de baixar"); opt_open = 1; }
            if (opt_sel == 7) { art_reset(); scan_all(); sel_g = sel_a = 0; focus = 0; char t[64]; snprintf(t, sizeof t, "%d jogos, %d apps", ngames, napps); toast(t); }
        }
        return;
    }
    if (tab == 0 && (p & PAD_SQUARE) && !opt_open) {   // 3.8: pasta (genero) como filtro da aba Jogos
        int k = 0; if (pasta[0] && pasta[0] != '?') { while (k < ngen && strcmp(gen_list[k], pasta)) k++; k++; } else k = 0;
        if (k >= ngen) pasta[0] = 0; else snprintf(pasta, sizeof pasta, "%s", gen_list[k]);
        if (pasta[0]) { char b[32]; snprintf(b, sizeof b, "%s\n", pasta); write_file(APPDIR "pasta.txt", b, 0); } else fileXioRemove(APPDIR "pasta.txt");
        reload_games(NULL); { char t[48]; snprintf(t, sizeof t, "Pasta: %s", pasta[0] ? pasta : "todos os jogos"); toast(ngen ? t : "As pastas aparecem quando as fichas dos jogos chegarem"); }
        return;
    }
    if (tab == 0 && ngames) {
        int old = sel_g;
        if (p & PAD_TRIANGLE) { opt_open = 1; opt_sel = 0; return; }
        if (focus == 0) {
            if (p & PAD_RIGHT) sel_g = (sel_g + 1) % ngames;
            if (p & PAD_LEFT) sel_g = (sel_g + ngames - 1) % ngames;
            if (p & PAD_R2) sel_g = sel_g + 5 < ngames ? sel_g + 5 : ngames - 1;   // 3.0: pula 5 (ou vai ao ultimo)
            if (p & PAD_L2) sel_g = sel_g >= 5 ? sel_g - 5 : 0;                    // 3.0: volta 5 (ou vai ao primeiro)
            if (p & PAD_DOWN) { focus = 1; fbtn = 0; }
        } else {
            if (p & (PAD_UP | PAD_CIRCLE)) focus = 0;
            if (p & PAD_RIGHT) fbtn = 1;
            if (p & PAD_LEFT) fbtn = 0;
        }
        if (old != sel_g) { grow = 0; sheen_t0 = anim_t + 10; nav_click(); }
        if ((p & PAD_CROSS) && focus == 1 && fbtn == 1) { opt_open = 1; opt_sel = 0; }
        else if (p & PAD_CROSS) {
            if (file_exists("mass0:/APPS/neutrino/neutrino.elf")) { press_f = 0; press_g = sel_g; rumble(14); }   // brilho primeiro, o jogo abre no fim dele
            else toast("Neutrino nao encontrado em APPS/neutrino");
        }
    } else if (tab == 3 && !view_open && ((p & PAD_SQUARE) || med_sec)) {   // 3.8: Musica na aba Midia
        if (p & PAD_SQUARE) { med_sec = !med_sec; if (med_sec && !mp_n) mp_scan(); return; }
        if (mp_n) {
            static int ms; if (ms >= mp_n) ms = 0;
            if (p & PAD_DOWN) ms = (ms + 1) % mp_n;
            if (p & PAD_UP) ms = (ms + mp_n - 1) % mp_n;
            if (p & PAD_CROSS) { if (mp_on && mp_i == ms) { mp_on = 0; toast("Musica parada"); } else { mp_on = 1; mp_i = ms; mp_seen = mus_loops; toast("Musica tocando em todo o PS2 Console"); } }
            med_ms = ms;
        }
    } else if (tab == 3 && nphotos) {
        if (view_open) {
            if (p & (PAD_RIGHT | PAD_R2)) sel_p = (sel_p + 1) % nphotos;
            if (p & (PAD_LEFT | PAD_L2)) sel_p = (sel_p + nphotos - 1) % nphotos;
            if ((p & PAD_TRIANGLE) && ptex_ok && ptex_for == sel_p) toast(av_from(photos[sel_p], &ptex) ? "Foto do perfil trocada" : "Nao consegui guardar a foto");
            if (p & (PAD_CIRCLE | PAD_CROSS)) { view_open = 0; img_free(&ptex); ptex_ok = 0; ptex_for = -1; }
        } else {
            if (p & PAD_DOWN) sel_p = (sel_p + 1) % nphotos;
            if (p & PAD_UP) sel_p = (sel_p + nphotos - 1) % nphotos;
            if (p & PAD_CROSS) view_open = 1;
        }
    } else if (tab == 1 && napps) {
        if (p & PAD_DOWN) sel_a = (sel_a + 1) % napps;
        if (p & PAD_UP) sel_a = (sel_a + napps - 1) % napps;
        if (p & PAD_CROSS) launch(apps[sel_a].path, 0, NULL);
    } else if (tab == 4) {
        search_input(p);
    } else if (tab == 2) {
        if (set_cat < 0 && !info_open && !hw_open && !pin_mode) {   // 3.8: grade de categorias (4 em cima, 3 embaixo)
            if (p & PAD_RIGHT) set_gi = (set_gi + 1) % NSCAT;
            if (p & PAD_LEFT) set_gi = (set_gi + NSCAT - 1) % NSCAT;
            if (p & PAD_DOWN) set_gi = set_gi < 4 ? (set_gi + 4 < NSCAT ? set_gi + 4 : NSCAT - 1) : set_gi;
            if (p & PAD_UP) set_gi = set_gi >= 4 ? set_gi - 4 : set_gi;
            if (p & PAD_CROSS) { set_cat = set_gi; set_ci = 0; sel_s = SCAT[set_cat][0]; nav_click(); tab_fade = 14; tab_dir = 1; }   // 3.9: abre deslizando
            return;
        }
        if (set_cat >= 0 && !info_open && !hw_open && !pin_mode) {
            int n = 0; while (n < 16 && SCAT[set_cat][n] >= 0) n++;
            if (p & PAD_CIRCLE) { set_cat = -1; tab_fade = 14; tab_dir = -1; return; }   // 3.9: volta deslizando
            if (p & PAD_DOWN) set_ci = (set_ci + 1) % n;
            if (p & PAD_UP) set_ci = (set_ci + n - 1) % n;
            sel_s = SCAT[set_cat][set_ci];
            if (p & (PAD_DOWN | PAD_UP)) return;
        }
        if (info_open) { if (p & (PAD_CROSS | PAD_CIRCLE)) info_open = 0; return; }
        if (hw_open) { if (p & (PAD_CROSS | PAD_CIRCLE)) hw_open = 0; if (p & PAD_TRIANGLE) hw_run(); return; }
        if (pin_mode) {   // gravando a senha: 4 botoes (X O triangulo quadrado); SELECT apaga a senha
            if (p & PAD_SELECT) { fileXioRemove(pf("perfil_senha.txt")); pin_mode = 0; toast("Senha removida"); return; }
            char c = (p & PAD_CROSS) ? 'X' : (p & PAD_CIRCLE) ? 'O' : (p & PAD_TRIANGLE) ? 'T' : (p & PAD_SQUARE) ? 'Q' : 0;
            if (c) { pin_buf[pin_n++] = c; pin_buf[pin_n] = 0; }
            if (pin_n == 4) { char b[8]; snprintf(b, sizeof b, "%s\n", pin_buf); write_file(pf("perfil_senha.txt"), b, 0); pin_mode = 0; toast("Senha salva"); }
            return;
        }
        if (p & PAD_CROSS) {
            if (sel_s == 0) set_video(!hd);
            if (sel_s == 1 && upd_state == 6) { upd_state = 2; } else if (sel_s == 1) { upd_req = 1; toast(net_state == 2 ? "Procurando atualizacao..." : "Sem internet agora"); }
            if (sel_s == 2) { if (file_exists(APPDIR "offline.txt")) { fileXioRemove(APPDIR "offline.txt"); offl = 0; toast("Internet volta a ligar ao abrir"); } else { write_file(APPDIR "offline.txt", "1\n", 0); offl = 1; toast("Internet desligada a partir da proxima vez"); } }
            if (sel_s == 3) info_open = 1;
            if (sel_s == 4) { art_reset(); scan_all(); sel_g = sel_a = 0; char t[64]; snprintf(t, sizeof t, "%d jogos, %d apps", ngames, napps); toast(t); }
            if (sel_s == 5) {
                const char *pth = file_exists(APPDIR "athena.elf") ? APPDIR "athena.elf" : "mc0:/PS2CONSOLE/athena.elf";
                if (file_exists(pth)) { write_file(APPDIR "stay_athena.txt", "1\n", 0); launch(pth, 0, NULL); }
                else toast("Athena nao encontrado");
            }
            if (sel_s == 6) relaunch_self();
            if (sel_s == 7) { busy("Saindo..."); net_quiet(); SifExitRpc(); LoadExecPS2("rom0:OSDSYS", 0, NULL); }
            if (sel_s == 8) { busy("Desligando..."); net_quiet(); poweroffShutdown(); }
            if (sel_s == 9) { pin_mode = 1; pin_n = 0; pin_buf[0] = 0; return; }
            if (sel_s == 11) { name_open(); return; }
            if (sel_s == 13) { clk12 = !clk12; if (clk12) write_file(APPDIR "relogio_12h.txt", "1\n", 0); else fileXioRemove(APPDIR "relogio_12h.txt"); }
            if (sel_s == 14) { hw_run(); return; }
            if (sel_s == 16) {   // 2.8: nome, tamanho ou ultimos jogados (favoritos sempre no comeco)
                sort_mode = ((sort_mode < 0 ? 0 : sort_mode) + 1) % 4; char b[8]; snprintf(b, sizeof b, "%d\n", sort_mode); write_file(ORD_FILE, b, 0);
                reload_games(ngames ? games[sel_g].file : NULL); tab = 2;
                char t[64]; snprintf(t, sizeof t, "Jogos por %s", ORD_NAME[sort_mode]); toast(t);
            }
            if (sel_s == 17) { int n = covers_missing(1); if (n < 0) toast("Ainda olhando as capas, tente daqui a pouco"); else if (!n) toast("Todos os jogos ja tem capa"); else if (net_state != 2) toast("Sem internet agora"); else toast("Procurando as capas que faltam..."); }
            if (sel_s == 19) {   // 2.9: troca a cor do tema (contorno da capa e letras)
                theme = ((theme < 0 ? 1 : theme) + 1) % NTHEME; char b[8]; snprintf(b, sizeof b, "%d\n", theme); write_file(APPDIR "tema.txt", b, 0);
                char t[48]; snprintf(t, sizeof t, "Tema %s", THEME_NAME[theme]); toast(t);
            }
            if (sel_s == 18) { if (news_cur[0]) news_show(); else toast("Nenhuma novidade ainda"); news_req = 1; }
            if (sel_s == 15) {
                show_hidden = !(show_hidden > 0);
                if (show_hidden) write_file(APPDIR "mostrar_escondidos.txt", "1\n", 0); else fileXioRemove(APPDIR "mostrar_escondidos.txt");
                reload_games(ngames ? games[sel_g].file : NULL);
                toast(show_hidden ? "Jogos escondidos aparecem (meio apagados)" : "Jogos escondidos sumiram da lista");
            }
            if (sel_s == 12) { if (av_ok) { av_remove(); toast("Foto do perfil tirada"); } else toast("Na aba Midia, abra uma foto e aperte triangulo"); }
            if (sel_s == 20) { if (net_state != 2) toast("Sem internet agora"); else { art_req = 1; toast("Baixando capas e prints de novo..."); } }
            if (sel_s == 21) { lite_f = !lite_on(); lite_auto = 0; if (lite_f) write_file(APPDIR "modo_leve.txt", "1\n", 0); else fileXioRemove(APPDIR "modo_leve.txt"); }
            if (sel_s == 22) { clk_off = !clk_off; if (clk_off) write_file(APPDIR "som_nav_off.txt", "1\n", 0); else fileXioRemove(APPDIR "som_nav_off.txt"); }
            if (sel_s == 23) { rum_off = !rum_off; if (rum_off) write_file(APPDIR "vibrar_off.txt", "1\n", 0); else { fileXioRemove(APPDIR "vibrar_off.txt"); rumble(12); } }
            if (sel_s == 24) perf_on = !perf_on;
            if (sel_s == 28) {
                if (!disc_boot[0]) toast("Coloque um disco de PS2 na bandeja");
                else disc_launch();
            }
            if (sel_s == 29) {
                if (skip_disc < 0) toast("FreeMcBoot nao encontrado no memory card");
                else if (skip_disc_set(!skip_disc)) { int was = skip_disc; skip_disc = -2; toast(was ? "Pronto: com disco na bandeja, o jogo abre ao ligar" : "Pronto: com disco na bandeja, o PS2 Console abre ao ligar"); }
                else toast("Nao consegui mudar: o memory card ficou como estava");
            }
            if (sel_s == 30) {   // 3.4: nunca -> 30 min -> 1 h -> 2 h -> nunca
                auto_off = auto_off <= 0 ? 30 : auto_off == 30 ? 60 : auto_off == 60 ? 120 : 0;
                if (auto_off) { char b[8]; snprintf(b, sizeof b, "%d\n", auto_off); write_file(APPDIR "desligar_sozinho.txt", b, 0); } else fileXioRemove(APPDIR "desligar_sozinho.txt");
            }
            if (sel_s == 31) { if (black_on()) { fileXioRemove(APPDIR "fundo_preto.txt"); black_f = 0; } else { write_file(APPDIR "fundo_preto.txt", "1\n", 0); black_f = 1; } }
            if (sel_s == 32) news_box();
            if (sel_s == 33) {   // 3.6; 3.9: o despachante (musica, capas) para enquanto le o memory card, e o log marca cada passo
                busy("Lendo o memory card..."); nlog("saves: lendo o memory card"); wk_park();
                saves_box(); wk_resume(); nlog("saves: fechou");
            }
            if (sel_s == 36) boot_fix();
            // 3.7
            if (sel_s == 37) toast(opl_ready() ? "Para abrir um jogo pelo Neutrino: triangulo > Abrir com" : "O OPL ainda esta baixando: ate la, os jogos abrem pelo Neutrino");
            if (sel_s == 47) week_box();   // 3.10
            if (sel_s == 48) stats_box();
            if (sel_s == 49) pad_test();
            if (sel_s == 50) { bright_mode = (bright_mode + 1) % 4; char bb[8]; snprintf(bb, sizeof bb, "%d\n", bright_mode); write_file(APPDIR "brilho.txt", bb, 0); }
            if (sel_s == 38) { int v = limit_get(); v = v == 0 ? 60 : v == 60 ? 120 : v == 120 ? 180 : 0; lim_min = v;
                if (v) { char b[8]; snprintf(b, sizeof b, "%d\n", v); write_file(APPDIR "limite_tempo.txt", b, 0); } else fileXioRemove(APPDIR "limite_tempo.txt"); }
            if (sel_s == 39) { int k = 0; if (pasta[0]) { while (k < ngen && strcmp(gen_list[k], pasta)) k++; k++; }
                if (k >= ngen) pasta[0] = 0; else snprintf(pasta, sizeof pasta, "%s", gen_list[k]);
                if (pasta[0]) { char b[32]; snprintf(b, sizeof b, "%s\n", pasta); write_file(APPDIR "pasta.txt", b, 0); } else fileXioRemove(APPDIR "pasta.txt");
                reload_games(NULL); if (!ngen) toast("As pastas aparecem quando as fichas dos jogos chegarem"); }
            if (sel_s == 40) { if (big_on()) fileXioRemove(APPDIR "texto_maior.txt"); else write_file(APPDIR "texto_maior.txt", "1\n", 0); big_f = -1; }
            if (sel_s == 41) { if (hc_on()) fileXioRemove(APPDIR "alto_contraste.txt"); else write_file(APPDIR "alto_contraste.txt", "1\n", 0); hc_f = -1; }
            if (sel_s == 42) { prof_switch(1); char t[48]; snprintf(t, sizeof t, "Agora no perfil %d: %s", prof_slot + 1, prof_name); toast(t); }
            if (sel_s == 43) saves_backup();
            if (sel_s == 44) { if (net_state != 2) toast("Sem internet agora"); else { vf_req = 1; toast("Conferindo os arquivos pela internet..."); }
                if (fsize(IGR_ELF) != fsize(APPDIR "ps2console.elf")) boot_fix(); }
            if (sel_s == 45) { if (file_exists(APPDIR "clima_off.txt")) fileXioRemove(APPDIR "clima_off.txt"); else write_file(APPDIR "clima_off.txt", "1\n", 0); }
            if (sel_s == 34) storage_box();
            if (sel_s == 35) alarm_cycle();   // 3.6: alarme no menu (nao toca dentro do jogo)
            if (sel_s == 26) { man_set(APPDIR "manut_poeira.txt"); toast("Anotado: limpeza feita hoje. Aviso de novo em 6 meses"); }
            if (sel_s == 27) { man_set(APPDIR "manut_almofada.txt"); toast("Anotado: almofada trocada hoje. Aviso de novo em 2 anos"); }
            if (sel_s == 25) {   // 3.1: manda um resumo do desempenho pela internet (so quando ele aperta)
                if (net_state != 2) toast("Sem internet agora");
                else if (diag_req) toast("Ainda enviando o diagnostico...");
                else { diag_build(); diag_done = 0; diag_req = 1; toast("Enviando o diagnostico...");
                }
            }
            if (sel_s == 10) { if (mus_off > 0) { fileXioRemove(APPDIR "musica_off.txt"); mus_off = 0; } else { write_file(APPDIR "musica_off.txt", "1\n", 0); mus_off = 1; } }
        }
    }
}

static int rm_rf(const char *path, int depth) {
    if (fileXioRemove(path) >= 0) return 1;
    if (depth > 6) return 0;
    char d[220]; snprintf(d, sizeof d, "%s%s", path, path[strlen(path) - 1] == '/' ? "" : "/");
    int fd = fileXioDopen(d); if (fd < 0) return 0;
    char (*names)[160] = malloc(64 * 160); int n = 0; iox_dirent_t e;
    if (!names) { fileXioDclose(fd); return 0; }
    while (fileXioDread(fd, &e) > 0 && n < 64) if (strcmp(e.name, ".") && strcmp(e.name, "..")) snprintf(names[n++], 160, "%s%s", d, e.name);
    fileXioDclose(fd);
    int c = 0; for (int i = 0; i < n; i++) c += rm_rf(names[i], depth + 1);
    free(names);
    fileXioRmdir(d); fileXioRmdir(path);
    return c + 1;
}
// "ls <pasta>": nomes e tamanhos; "ver <arquivo>": ate 3 KB do texto
static void fs_run(void) {
    char path[200]; const char *sp = strchr(fs_req, ' '); snprintf(path, sizeof path, "%s", sp ? sp + 1 : "");
    int n = 0; fs_out[0] = 0;
    if (!strncasecmp(fs_req, "ls", 2)) {
        int fd = fileXioDopen(path);
        if (fd < 0) snprintf(fs_out, sizeof fs_out, "nao abriu (%d)", fd);
        else { iox_dirent_t e;
            while (fileXioDread(fd, &e) > 0 && n < (int)sizeof fs_out - 300)
                n += snprintf(fs_out + n, sizeof fs_out - n, "%s%s %u | ", e.name, (e.stat.mode & FIO_S_IFDIR) ? "/" : "", e.stat.size);
            fileXioDclose(fd); }
    } else if (!strncasecmp(fs_req, "apagar", 6)) {   // faxina aprovada pelo dono: apaga arquivo ou pasta (com tudo dentro)
        // nunca mexe no desbloqueio, nos saves de jogo, nem no proprio app/jogos
        const char *deny[] = {"SYS-CONF", "EXEC-SYSTEM", "BOOT/BOOT.ELF", "APPS/PS2Console/ps2console.elf", "/DVD", "/CD", "neutrino", "/BA", "/BE", "/BI"};
        int bad = strlen(path) < 8; for (int i = 0; i < 10 && !bad; i++) if (strstr(path, deny[i])) bad = 1;
        if (bad) snprintf(fs_out, sizeof fs_out, "recusado (protegido): %s", path);
        else { int r = rm_rf(path, 0); snprintf(fs_out, sizeof fs_out, "apagado (%d): %s", r, path); }
    } else if (!strncasecmp(fs_req, "str", 3)) {   // "str <arquivo> [byte N]": textos legiveis de um binario
        int off = 0; char *sp2 = strrchr(path, ' '); if (sp2 && isdigit((unsigned char)sp2[1])) { off = atoi(sp2 + 1); *sp2 = 0; }
        int fd = fileXioOpen(path, 1);
        if (fd < 0) snprintf(fs_out, sizeof fs_out, "nao abriu");
        else {
            static char buf[32768]; fileXioLseek(fd, off, 0); int r = fileXioRead(fd, buf, sizeof buf); fileXioClose(fd);
            int i = 0, end = off;
            n = snprintf(fs_out, sizeof fs_out, "@%d: ", off);
            while (i < r && n < (int)sizeof fs_out - 120) {
                int j = i; while (j < r && buf[j] >= 32 && buf[j] < 127) j++;
                if (j - i >= 5) { int L = j - i; if (L > 100) L = 100; n += snprintf(fs_out + n, sizeof fs_out - n, "%.*s|", L, buf + i); }
                i = j + 1; end = off + i;
            }
            n += snprintf(fs_out + n, sizeof fs_out - n, " ->%d", end);
        }
    } else {   // "ver <arquivo> [a partir do byte N]"
        int off = 0; char *sp2 = strrchr(path, ' '); if (sp2 && isdigit((unsigned char)sp2[1])) { off = atoi(sp2 + 1); *sp2 = 0; }
        int fd = fileXioOpen(path, 1);
        if (fd < 0) snprintf(fs_out, sizeof fs_out, "nao abriu");
        else { fileXioLseek(fd, off, 0); int r = fileXioRead(fd, fs_out, sizeof fs_out - 1); fileXioClose(fd); fs_out[r > 0 ? r : 0] = 0; }
    }
    fs_out_ready = 1;
}

// grava um arquivo de pacote (cria as pastas no caminho)
static void pk_write(void) {
    char d[220]; snprintf(d, sizeof d, "%s", pk_dest);
    for (char *p = d + 7; *p; p++) if (*p == '/') { *p = 0; fileXioMkdir(d, 0777); *p = '/'; }
    if (pk_total > 0 && pk_off == 0) {   // arquivo grande: se ja esta inteiro no pendrive, nao regrava
        int fr = fileXioOpen(pk_dest, 1);
        if (fr >= 0) { int sz = fileXioLseek(fr, 0, SEEK_END); fileXioClose(fr); if (sz == pk_total) { pk_state = 4; return; } }
    }
    int fd = fileXioOpen(pk_dest, pk_off > 0 ? 0x0002 : (0x0002 | 0x0200 | 0x0400));
    if (fd < 0) { pk_state = 3; return; }
    if (pk_off > 0 && fileXioLseek(fd, pk_off, SEEK_SET) != pk_off) { fileXioClose(fd); pk_state = 3; return; }
    int w = 0; while (w < pk_len) { int c = pk_len - w > 65536 ? 65536 : pk_len - w; int r = fileXioWrite(fd, pk_buf + w, c); if (r <= 0) break; w += r; }
    fileXioClose(fd);
    pk_state = w == pk_len ? 2 : 3;
}

// grava o nativo novo que a rede baixou (so a thread principal mexe em arquivo)
static int write_all(const char *p, const char *b, int n) {
    int fd = fileXioOpen(p, 0x0002 | 0x0200 | 0x0400);
    if (fd < 0) return -1;
    int w = 0;
    while (w < n) { int c = n - w > 65536 ? 65536 : n - w; int r = fileXioWrite(fd, (void *)(b + w), c); if (r <= 0) break; w += r; }
    fileXioClose(fd);
    fd = fileXioOpen(p, 1); if (fd < 0) return -1;
    int sz = fileXioLseek(fd, 0, 2); fileXioClose(fd);
    return sz == n ? 0 : -1;
}
// 3.3: Ponto seguro. Antes de gravar a nova, guarda a versao que esta rodando (so ela: nada de versoes velhas acumulando).
// Se a nova nao chegar a rodar bem (3 s) ao abrir, na abertura seguinte volta sozinho para a anterior.
static int copy_file(const char *src, const char *dst) {
    int fi = fileXioOpen(src, 1); if (fi < 0) return -1;
    int fo = fileXioOpen(dst, 0x0002 | 0x0200 | 0x0400); if (fo < 0) { fileXioClose(fi); return -1; }
    static char cb[65536]; int tot = 0, r, ok = 1;
    while ((r = fileXioRead(fi, cb, sizeof cb)) > 0) { if (fileXioWrite(fo, cb, r) != r) { ok = 0; break; } tot += r; }
    int sz = fileXioLseek(fi, 0, 2); fileXioClose(fi); fileXioClose(fo);
    return ok && tot == sz && tot > 100000 ? 0 : -1;
}
static void safe_check(void) {
    char b[48] = ""; char v[16] = ""; int n = 0;
    { char k[16] = ""; if (read_file(BAD_FILE, k, sizeof k - 1) > 0) { k[strcspn(k, "\r\n")] = 0; snprintf(upd_skip, sizeof upd_skip, "%s", k); } }
    if (read_file(TRY_FILE, b, sizeof b - 1) <= 0 || sscanf(b, "%15s %d", v, &n) != 2 || strcmp(v, VERSION)) return;
    n++;
    char pv[16] = ""; int hp = read_file(PREV_VER, pv, sizeof pv - 1) > 0; pv[strcspn(pv, "\r\n")] = 0;
    if (n >= 2 && hp && pv[0] && strcmp(pv, VERSION) && file_exists(PREV_ELF)) {   // abriu e nao chegou a rodar bem: volta
        if (copy_file(PREV_ELF, APPDIR "ps2console.elf") == 0) {
            char w[24]; snprintf(w, sizeof w, "%s\n", VERSION); write_file(BAD_FILE, w, 0);
            snprintf(w, sizeof w, "%s\n", pv); write_file(APPDIR "native_version.txt", w, 0);
            snprintf(w, sizeof w, "%s\n", VERSION); write_file(APPDIR "ponto_seguro_voltou.txt", w, 0);
            fileXioRemove(TRY_FILE);
            char m[96]; snprintf(m, sizeof m, "ponto seguro: %s nao abriu bem, voltando para %s", VERSION, pv); nlog(m);
            relaunch_self(); return;
        }
        nlog("ponto seguro: nao consegui voltar a versao anterior");
    }
    snprintf(b, sizeof b, "%s %d\n", VERSION, n); write_file(TRY_FILE, b, 0);
}
static void install_update(void) {
    frame(); present();
    char m[96];
    if (copy_file(APPDIR "ps2console.elf", PREV_ELF) == 0) { char w[24]; snprintf(w, sizeof w, "%s\n", VERSION); write_file(PREV_VER, w, 0); }   // 3.3: Ponto seguro
    else nlog("ponto seguro: nao guardei a versao anterior");
    if (write_all(APPDIR "ps2console_novo.elf", upd_buf, upd_len) || write_all(APPDIR "ps2console.elf", upd_buf, upd_len)) {
        snprintf(m, sizeof m, "atualizacao %s: falhou ao gravar", upd_ver); nlog(m);
        upd_state = 3; toast("Nao consegui gravar a atualizacao"); return;
    }
    fileXioRemove(APPDIR "ps2console_novo.elf");
    { char v[24]; snprintf(v, sizeof v, "%s\n", upd_ver); write_file(APPDIR "native_version.txt", v, 0); }
    write_file(APPDIR "native_ok.txt", "", 0);
    { char w[24]; snprintf(w, sizeof w, "%s 0\n", upd_ver); write_file(TRY_FILE, w, 0); }   // 3.3: a nova ainda vai provar que abre
    // 3.7: o memory card tem so o lancador (abre a versao do pendrive): nada a regravar la
    snprintf(m, sizeof m, "atualizado sozinho pela internet: %s -> %s", VERSION, upd_ver); nlog(m);
    relaunch_self();
}

// contagem de 3 s depois de trocar a imagem: sem X, volta para a anterior
static void confirm_video(void) {
    for (int f = 180; f > 0; f--) {
        u32 p = pad_read();
        if (p & PAD_CROSS) { cfg_pending = 0; cfg_save(); nlog(hd ? "1080i confirmado" : "480i confirmado"); return; }
        background(); topbar();
        float w = 420, h = 150, x = CW / 2 - w / 2, y = CH / 2 - h / 2;
        rrect(x, y, w, h, 18, RGBA(30, 30, 36, 0x80));
        text_c(CW / 2, y + 18, "Manter esta imagem?", 1, RGBA(255, 255, 255, 0x80));
        char c[48]; snprintf(c, sizeof c, "Volta sozinho em %d", (f + 59) / 60);
        text_c(CW / 2, y + 30 + line_h(1), c, 0, RGBA(184, 194, 224, 0x80));
        btn(CW / 2 - 50, y + h - 28, B_CROSS, "Manter");
        present();
    }
    cfg_video = cfg_prev; cfg_pending = 0; cfg_save();
    nlog("imagem nao confirmada: voltando");
    relaunch_self();
}

// abertura: fundo com bolhas + nome + circulo girando, enquanto o pendrive acorda
static void background(void);
static void spinner(float cx, float cy, float R);
static int splash_f;
static void boot_bg(float k) {
    (void)k;
    rect(0, 0, CW, CH, RGBA(0, 0, 0, 0x80));   // preto
    for (int i = 0; i < 70; i++) {   // brasas: nascem embaixo, sobem tremulando, esfriam (amarelo -> laranja -> vermelho) e apagam
        unsigned h = i * 2654435761u;
        float sp = 0.5f + ((h >> 10) % 100) / 90.0f, life = CH * 0.9f;
        float t = fmodf(anim_t * sp + (h >> 7) % 900, life) / life;      // 0 = nasceu, 1 = apagou
        float x = CW * (0.1f + ((h % 1000) / 1000.0f) * 0.8f) + sinf(anim_t * 0.04f + i * 1.7f) * (8 + 14 * t) + t * 40;
        float y = CH + 10 - t * life;
        float heat = 1 - t, sz = 1.2f + ((h >> 17) % 100) / 70.0f;
        float fl = 0.75f + 0.25f * sinf(anim_t * 0.3f + i * 2.1f);       // tremula
        int al = (int)(0x80 * heat * fl);
        int r = 255, g = (int)(60 + 170 * heat * heat), b = (int)(20 * heat);
        circle(x, y, sz * 3.2f, RGBA(r, g / 2, 0, al / 5));               // brilho em volta
        circle(x, y, sz, RGBA(r, g, b, al));                              // miolo quente
    }
}
static void perf_draw(void) {   // 3.0: painel de desempenho (Ajustes)
    int q = 0; for (int k = 0; k < NSLOT; k++) if (wk[k].st == 1 || wk[k].st == 2) q++;
    char a[64], b[64];
    snprintf(a, sizeof a, "%d qps  perdidos %u", (int)(fps_now + 0.5f), (unsigned)fr_lost);
    snprintf(b, sizeof b, "capa %u ms  print %u ms  fila %d", pf_cov_ms, pf_snap_ms, q);
    char c[64], d[64];   // 3.1: medidor de cpu, parte grafica, leitor e memoria de video
    if (pm_gs_pct >= 0) snprintf(c, sizeof c, "cpu %d%%  gs %d%%  leitor %d%%", pm_cpu_pct, pm_gs_pct, pm_wk_pct);
    else snprintf(c, sizeof c, "cpu %d%%  leitor %d%%", pm_cpu_pct, pm_wk_pct);   // 1080i: a parte grafica nao da para medir separada
    snprintf(d, sizeof d, "imagens %u KB  livre %u KB", pm_tex_kb, vram_free_kb);
    float w = 300, x = CW - w - 16, y = 52;   // 3.1: mais largo (o medidor nao cabia)
    TS = 0.7f; float lh = line_h(0);
    rrect(x, y, w, 10 + lh * 4, 10, RGBA(0, 0, 0, 0x60));
    text(x + 10, y + 5, a, 0, RGBA(150, 255, 170, 0x80)); text(x + 10, y + 5 + lh, b, 0, RGBA(255, 255, 255, 0x80));
    text(x + 10, y + 5 + lh * 2, c, 0, RGBA(255, 255, 255, 0x80));
    text(x + 10, y + 5 + lh * 3, d, 0, pm_tex_kb > vram_free_kb ? RGBA(255, 150, 140, 0x80) : RGBA(255, 255, 255, 0x80)); TS = 1;
}
static void splash(const char *sub) {
    anim_t++; splash_f++;
    boot_bg(0);
    int al = splash_f * 4; if (al > 0x80) al = 0x80;
    TS = 1.25f; text_c(CW / 2, CH / 2 - 30, "PS2 Console", 1, RGBA(255, 255, 255, al)); TS = 1;
    if (sub && splash_f > 60) {
        char t[64]; int dots = (anim_t / 20) % 4; snprintf(t, sizeof t, "%s%.*s", sub, dots, "...");
        text_c(CW / 2, CH / 2 + 30, t, 0, RGBA(190, 210, 235, al));
    }
    present();
}
// "Quem esta jogando?" + senha opcional (sequencia de 4 botoes), como no PS5
static void profile_screen(void) {
#ifndef DEMO
    const char *name = prof_name; char pin[16] = "";
    { char b[16]; if (read_file(pf("perfil_senha.txt"), b, sizeof b) > 0) { b[strcspn(b, "\r\n")] = 0; snprintf(pin, sizeof pin, "%s", b); } }
    int stage = 0, got = 0, err = 0, go = -1; char typed[8] = "";
    for (int f = 0; ; f++) {
        anim_t++;
        boot_bg(0.5f);
        int al = f * 6 > 0x80 ? 0x80 : f * 6;
        text_c(CW / 2, 70, stage ? "Digite a senha" : "Quem esta jogando?", 1, RGBA(255, 255, 255, al));
        // 2.7: avatar parado (so entra crescendo); brilha uma vez quando aperta X, como a capa no Jogar
        float in = f < 24 ? f / 24.0f : 1; in = 1 - (1 - in) * (1 - in) * (1 - in);
        float gk = go >= 0 ? sinf(3.1416f * go / 22.0f) : 0;
        float cx = CW / 2, cy = CH / 2 - 10, R = 48 + 8 * in, rg = R + 7;
        circle(cx, cy, rg + 10 + 8 * gk, RGBA(90, 150, 255, (int)((0x14 + 0x30 * gk) * in)));   // halo
        circle(cx, cy, rg, RGBA(255, 255, 255, (int)((0x70 + 0x10 * gk) * in)));
        circle(cx, cy, rg - 2.5f, RGBA(0, 0, 0, 0x80));                                 // vazio entre o anel e a foto
        avatar(cx, cy, R, 1, 1.6f, al);
        text_c(cx, cy + R + 16, name, 1, RGBA(255, 255, 255, al));
        if (stage) {   // 4 bolinhas da senha
            for (int k = 0; k < 4; k++) circle(cx - 36 + k * 24, cy + R + 70, 7, k < got ? RGBA(255, 255, 255, 0x80) : RGBA(90, 100, 120, 0x80));
            if (err) text_c(cx, cy + R + 92, "Senha errada", 0, RGBA(255, 120, 120, 0x80));
        } else text_c(cx, CH - 50, "X  Entrar     Setas  Trocar de perfil", 0, RGBA(200, 210, 235, al));
        present();
        if (go >= 0) { if (++go >= 22) break; continue; }   // brilho do aperto e entra
        u32 p = pad_read(); static u32 last; u32 pr = p & ~last; last = p;
        if (!stage && (pr & (PAD_LEFT | PAD_RIGHT)) && f > 10) {   // 3.7: setas trocam de perfil
            prof_switch((pr & PAD_RIGHT) ? 1 : -1); pin[0] = 0;
            { char b[16]; if (read_file(pf("perfil_senha.txt"), b, sizeof b) > 0) { b[strcspn(b, "\r\n")] = 0; snprintf(pin, sizeof pin, "%s", b); } }
            continue;
        }
        if (!stage && (pr & PAD_CROSS) && f > 10) { if (!pin[0]) { go = 0; continue; } stage = 1; got = 0; err = 0; continue; }
        if (stage) {
            char c = (pr & PAD_CROSS) ? 'X' : (pr & PAD_CIRCLE) ? 'O' : (pr & PAD_TRIANGLE) ? 'T' : (pr & PAD_SQUARE) ? 'Q' : 0;
            if (c && got < 4) { typed[got++] = c; typed[got] = 0; err = 0; }
            if (got == 4) { if (!strcmp(typed, pin)) { go = 0; continue; } err = 1; got = 0; }
        }
    }
    for (int f = 0; f < 16; f++) { anim_t++; boot_bg(0.5f); rect(0, 0, CW, CH, RGBA(8, 12, 30, f * 8)); present(); }
#endif
}

int main(void) {
    iop_init();
#ifdef DEMO
    perf_on = 1;   // 3.1: no emulador o painel (com o medidor) aparece nas fotos do teste
#endif
    int usb = 0;
#ifndef DEMO
    sceCdInit(SCECdINoD);
    cfg_video = cfg_pending = cfg_prev = 0;
    int mc = cfg_read(MC_CFG);
    if (!mc) { usb = wait_usb(); cfg_load(); }   // 1a vez: so o pendrive sabe a imagem
#else
    cfg_load(); usb = 1;
#endif
    hd = cfg_video == 1;
#ifdef DEMO_HD
    hd = 1;
#endif
    pad_init();
    // SELECT segurado ao abrir: volta para 480i
    for (int k = 0; k < 12; k++) {
        if (pad_read() & PAD_SELECT) { hd = 0; cfg_video = 0; cfg_pending = 0; break; }
        usleep(20 * 1000);
    }
    video_init();
    {   // 3.0: contador de quadros da TV e o despachante
        int h = AddIntcHandler(INTC_VBLANK_S, vb_handler, 0); if (h >= 0) EnableIntc(INTC_VBLANK_S);
        wk_start();
    }
    splash(NULL);
#ifndef DEMO
    if (!usb) {   // espera o pendrive com a tela ja acesa (ate ~6 s)
        for (int f = 0; f < 360; f++) {
            splash(f > 90 ? "Procurando o pendrive" : NULL);
            if (f % 4 == 0) { int fd = fileXioDopen("mass0:/"); if (fd >= 0) { fileXioDclose(fd); usb = 1; break; } }
        }
        for (int f = 0; f < 18; f++) splash(NULL);
        if (!mc) cfg_load();
    }
    cfg_save();   // garante a copia no memory card
    if (usb) safe_check();   // 3.3: Ponto seguro (se esta versao nao abriu bem da ultima vez, volta para a anterior)
#endif
    splash("Procurando jogos");
    scan_all();
    profile_load();
    profile_screen();
    {   // 3.7: voltou de um jogo? soma o tempo jogado (entre 1 min e 10 h) e mostra o "continuar jogando"
        char b[240]; if (read_file(APPDIR "jogando.txt", b, sizeof b) > 0) {
            char nm[200] = ""; long t0 = 0; sscanf(b, "%199[^\n]\n%ld", nm, &t0); long el = (long)time(NULL) - t0;
            fileXioRemove(APPDIR "jogando.txt");
            if (nm[0] && el >= 60 && el <= 10 * 3600) {
                static char tb[4096]; char v[24]; long tot = el; if (read_file(APPDIR "tempo_jogado.txt", tb, sizeof tb) < 0) tb[0] = 0;
                if (line_val(tb, nm, ' ', v, sizeof v)) tot += atol(v);
                snprintf(v, sizeof v, "%ld", tot); line_put(APPDIR "tempo_jogado.txt", nm, ' ', v);
                long hs = today_secs() + el; char h[48]; snprintf(h, sizeof h, "%ld %ld\n", (long)(time(NULL) / 86400), hs); write_file(APPDIR "jogado_hoje.txt", h, 0);
                char d[24], t[120]; fmt_dur(d, sizeof d, el); snprintf(t, sizeof t, "Voce jogou %s", d);
                if (limit_get() && hs >= limit_get() * 60L) { char e[24]; fmt_dur(e, sizeof e, hs); snprintf(t, sizeof t, "Voce passou do limite de hoje: %s jogados", e); }
                toast(t); { char m[260]; snprintf(m, sizeof m, "tempo jogado: %ld s em %.150s", el, nm); nlog(m); }
                week_add(nm, el);   // 3.10: resumo da semana
                marks_apply();
            }
        }
        for (int i = 0; i < ngames; i++) if (games[i].rec == 0) { sel_g = i; break; }   // continuar jogando: o ultimo jogo ja vem escolhido
    }
    { char b[8] = ""; if (read_file(APPDIR "brilho.txt", b, sizeof b - 1) > 0) bright_mode = atoi(b) & 3; dim_ready = 1; }   // 3.10
#ifndef DEMO
    if (ngames && games[sel_g].rec == 0 && (pad_read() & PAD_CROSS)) {   // 3.10: continuar jogando: X segurado depois de escolher o perfil abre o ultimo jogo
        int k = 0; for (; k < 50 && (pad_read() & PAD_CROSS); k++) { boot_bg(0.5f); char t[140]; snprintf(t, sizeof t, "Continuar jogando: %.60s", games[sel_g].title);
            TS = 0.9f; text_c(CW / 2, CH / 2 - 10, t, 0, RGBA(255, 255, 255, 0x80)); TS = 1; rrect(CW / 2 - 100, CH / 2 + 24, 200 * k / 50.0f, 6, 3, RGBA(110, 160, 255, 0x80)); present(); }
        if (k >= 50) { nlog("continuar jogando: X segurado ao abrir"); play(&games[sel_g]); }
        mbox_eat = 1;
    }
#endif
    cc_build();
#ifndef DEMO
    if (file_exists(IGR_ELF) && !mc_loader_ok()) {   // 3.7: copia inteira (~2,3 MB) no memory card -> lancador pequeno
        long was = fsize(IGR_ELF);
        if (mc_loader_put()) { char m[120]; snprintf(m, sizeof m, "memory card: copia de %ld KB trocada pelo lancador de %u KB", was / 1024, size_lancador_elf / 1024); nlog(m); toast("Liberei espaco no memory card para os saves"); }
        else nlog("memory card: nao consegui gravar o lancador");
    }
#endif
    clock_read();
#ifndef DEMO
    { char m[80]; snprintf(m, sizeof m, "abriu: %d jogos, %d apps, %s", ngames, napps, hd ? "1080i" : "480i"); nlog(m); }
#endif
    if (cfg_pending) confirm_video();
#ifndef DEMO
    { char b[8] = ""; theme = read_file(APPDIR "tema.txt", b, sizeof b - 1) > 0 ? atoi(b) % NTHEME : 1; if (theme < 0) theme = 1; }
    { char b[8] = ""; auto_off = read_file(APPDIR "desligar_sozinho.txt", b, sizeof b - 1) > 0 ? atoi(b) : 0; }   // 3.4   // 2.9: Azul se nunca escolheu
    { char b[16] = ""; art_auto = read_file(ART_MARK, b, sizeof b) <= 0 || strncmp(b, ART_VER, strlen(ART_VER)) != 0; }
    { char b[16] = ""; mus_auto = read_file(MUS_MARK, b, sizeof b) <= 0 || strncmp(b, MUS_VER, strlen(MUS_VER)) != 0; }
    { char b[16] = ""; opl_auto = !opl_ready() || read_file(OPL_MARK, b, sizeof b) <= 0 || strncmp(b, OPL_VER, strlen(OPL_VER)) != 0; }   // 3.7
    if (!file_exists(APPDIR "offline.txt")) net_start();
    disc_start();   // offline.txt no pendrive desliga a internet
#endif

    unsigned long t = 0; u32 old = 0; int hold = 0;
    while (1) {
        u32 now = pad_read();
#ifdef DEMO
        now = 0;   // 3.8: no emulador o passeio pelas telas e feito direto (abaixo), sem apertar botoes
#endif
        u32 press = now & ~old;
        if (mbox_eat) { if (now) press = 0; else mbox_eat = 0; }   // 3.3.1
#ifndef DEMO
        if (press_f >= 0) press = 0;   // durante o brilho do aperto o controle espera
#endif
        // segurar esquerda/direita/cima/baixo repete
        u32 dirs = now & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN);
        if (dirs && dirs == (old & dirs)) { if (++hold > 22 && hold % 6 == 0) press |= dirs; } else hold = 0;
        old = now;
#ifndef DEMO
        {   // 2.7: emergencia: segurar SELECT + START por 2 s volta para 480i (para imagem quebrada)
            static int panic; if ((now & PAD_SELECT) && (now & PAD_START)) { if (++panic == 120) { if (hd) set_video(0); else toast("Ja esta em 480i"); } } else panic = 0;
        }
        {   // 2.7: protetor de tela depois de 5 minutos parado (protege a TV); qualquer botao volta
            if (now || press_f >= 0 || upd_state == 1) idle_f = 0; else if (idle_f < 1000000) idle_f++;
            if (saver_on && press) { saver_on = 0; idle_f = 0; press = 0; }
            if (!saver_on && idle_f > 60 * 300) saver_on = 1;
        }
#endif
        if (press) input(press);
#ifdef DEMO
        {   // 3.8: passeio para as fotos do emulador (uma tela por foto: 8, 15, 25, 40, 60, 90, 120, 180, 240, 300 s)
            static int st = -1; int k = t < 450 ? 0 : t < 960 ? 1 : t < 1710 ? 2 : t < 2760 ? 3 : t < 4260 ? 4 : t < 6060 ? 5 : 6;
            if (k != st) { st = k; tab_fade = 0; perf_on = k == 0; cc_open = 0; set_cat = -1; med_sec = 0;
                if (k == 0) tab = 0;
                if (k == 1) { tab = 2; set_gi = 0; }
                if (k == 2) { tab = 2; set_cat = 1; set_ci = 0; }
                if (k == 3) { tab = 4; snprintf(sr_q, sizeof sr_q, "go"); kb_r = 1; kb_c = 4; sr_focus = 0; search_run(); }
                if (k == 4) { tab = 3; med_sec = 1; med_ms = 0; }
                if (k == 5) { tab = 0; cc_build(); cc_open = 1; cc_sel = 2; }
                if (k == 6) { tab = 2; wk_park(); saves_box(); wk_resume(); }   // 3.11: saves do memory card pelo libmc ate o fim
            }
        }
#else
        if (press_f >= 0 && ++press_f >= PRESS_LEN) { press_f = -1; play(&games[press_g]); }
#endif
        // 3.0: a tela nao le mais o pendrive. Pega o que o despachante deixou pronto e diz o que quer agora
        // (capa -> prints -> capas dos vizinhos -> miniaturas). Musica e lida por ele tambem.
        { static int last_sel = -1;
          if (sel_g != last_sel || tab != 0 || hold) { last_sel = sel_g; sel_rest = 0; } else if (sel_rest < 100000) sel_rest += fdt;
          wk_collect(); wk_plan(hold, t); }
        rumble_tick();
        if (++clock_frame % 120 == 0) clock_read();
        music_tick(tab == 0 && ngames && cover_for == sel_g && !cc_open && !saver_on ? sel_g : -1);
        if (upd_state == 2) install_update();
        if (off_req && upd_state != 1) { busy("Desligando..."); net_quiet(); poweroffShutdown(); }
        if (pk_state == 1) pk_write();
        if (upd_state == 5) {   // 3.7: versao nova achada sozinha: pergunta antes de instalar
            const char *o[] = {"Atualizar agora", "Depois"}; char s[64]; snprintf(s, sizeof s, "A versao %s chegou e esta pronta", upd_ver);
            upd_state = mbox("Nova versao do PS2 Console", s, o, 2) == 0 ? 2 : 6;
            if (upd_state == 6) toast("Para atualizar depois: Ajustes > Procurar atualizacao");
        }
        {   // 3.7: modo leve automatico (quadros caindo ou memoria de video no fim)
            static int bad; if (!lite_on() && tab == 0 && ((fps_now > 1 && fps_now < 38) || (vram_free_kb && vram_free_kb < 120))) bad++; else bad = 0;
            if (bad > 300) { lite_auto = 1; bad = 0; nlog("modo leve ligou sozinho"); toast("Modo leve ligado sozinho: a memoria apertou"); }
        }
        if (!cv_auto_done && net_state == 2 && ngames && clock_frame % 60 == 0 && covers_missing(0) >= 0) cv_auto_done = 1;   // uma vez por vez que liga
        if (crit_seq != crit_seen) { crit_seen = crit_seq; crit_load();   // 3.7: notas novas da critica
            if (strcmp(crit_net, crit_buf)) { snprintf(crit_buf, sizeof crit_buf, "%s", crit_net); write_file(CRIT_FILE, crit_buf, 0); crit_ver++; } }
        if (!crit_asked && crit_seen && net_state == 2 && ngames && clock_frame % 60 == 30) notas_missing();
        { static int seen; if ((disc_state != 0) != seen) { seen = disc_state != 0; reload_games(sel_g < ngames && !is_disc(&games[sel_g]) ? games[sel_g].file : NULL); } }   // 3.3: disco entra/sai da lista
        if (alarm_at && clock_frame % 60 == 0 && (long)time(NULL) >= alarm_at) { alarm_at = 0; rumble(40); toast("Alarme: deu a hora"); nlog("alarme tocou"); }   // 3.6
        if (pad_lost == 1) { pad_lost = 2; toast("Controle desconectado: confira o cabo na porta 1"); }   // 3.4
        if (pad_lost == 3) { pad_lost = 0; toast("Controle conectado de novo"); }
#ifndef DEMO
        if (auto_off > 0 && idle_f > (unsigned)auto_off * 3600u && upd_state != 1 && inst_state != 1) { nlog("desligou sozinho: parado no menu"); busy("Desligando..."); net_quiet(); poweroffShutdown(); }   // 3.4
#endif
        if (disc_kind) {   // 3.4: diz na hora que tipo de disco o leitor viu
            int k = disc_kind; disc_kind = 0; const char *m = NULL;
            if (k == SCECdPS2CD || k == SCECdPS2CDDA || k == SCECdPS2DVD) m = "Disco de PS2: lendo...";
            else if (k == SCECdPSCD || k == SCECdPSCDDA || k == SCECdUNKNOWN || k == SCECdDVDV || k == SCECdIllegalMedia) m = NULL;   // vai para a lista (abre pelo navegador)
            else if (k == SCECdCDDA) m = "CD de musica na bandeja";
            else if (k == SCECdDVDV) m = "DVD de video na bandeja";
            else m = "O leitor nao reconheceu o disco";
            char lm[80]; snprintf(lm, sizeof lm, "disco: tipo %02x", k); nlog(lm); if (m) toast(m);
        }
        if (disc_fail == 1) { disc_fail = 2; char lm[110]; snprintf(lm, sizeof lm, "disco nao leu: %s", disc_dbg); nlog(lm); toast("O disco nao foi lido. Tire e coloque de novo, ou mande o diagnostico"); }
        if (disc_state == 1) { disc_state = 2; { char lm[120]; snprintf(lm, sizeof lm, "disco %s: %d KB/s, %d erros", disc_id, disc_kbps, disc_err); nlog(lm); } char m[96]; if (disc_nav && !disc_boot[0]) snprintf(m, sizeof m, "%s", disc_nav == 2 ? "Disco de PS1: o PS2 Console so abre jogos de PS2" : "O leitor nao le este disco. Use a ISO no pendrive"); else snprintf(m, sizeof m, "Disco inserido: %.50s (%s)", disc_title(), disc_test); toast(m); }
        if (ana_drift == 1) { ana_drift = 2; nlog("analogico mexendo sozinho"); toast("O analogico parece mexer sozinho: pode ser desgaste do controle"); }
#ifndef DEMO
        if (auto_diag && net_state == 2 && !diag_req) { auto_diag = 0; diag_build(); diag_done = 0; diag_req = 1; }   // 3.3: aviso de travada
#endif
        if (diag_done) { toast(diag_done == 1 ? "Diagnostico enviado" : "Nao consegui enviar o diagnostico"); diag_done = 0; }   // 3.1
        { static int was; if (cv_state == 2 && was != 2) {
            if (cv_got > 0) { art_reset();
                char t[64]; snprintf(t, sizeof t, cv_got == 1 ? "1 capa nova baixada" : "%d capas novas baixadas", cv_got); toast(t); }
            else if (cv_manual) toast("Pedi as capas: chegam em ate 1 hora, depois procure de novo");
            cv_manual = 0; } was = cv_state; }
        { static int was; if (inst_state == 2 && was != 2) {
            if (!strcmp(inst_name, "musica")) { mus_for = -2; write_file(MUS_MARK, MUS_VER "\n", 0); toast("Musicas novas prontas"); }
            else if (!strcmp(inst_name, "opl")) { write_file(OPL_MARK, OPL_VER "\n", 0); toast("OPL pronto: no jogo, L1+L2+R1+R2+SELECT+START volta ao PS2 Console"); }   // 3.7
            else if (!strcmp(inst_name, "art")) { fileXioRemove(APPDIR "snaps3/SLPM_663.74_1.psz"); fileXioRemove(APPDIR "snaps3/SLPM_663.74_2.psz");   // 3.8: prints do Winning Eleven 10 saem (o jogo e o Bomba Patch 2026)
                art_reset(); write_file(ART_MARK, ART_VER "\n", 0); toast("Capas e prints em alta definicao prontos"); }
            else { scan_all(); toast("Instalador do FreeMcBoot pronto em Apps"); } } was = inst_state; }
        {   // pedido remoto de pasta/arquivo
            static int seen; if (fs_req_seq != seen && !fs_out_ready) { seen = fs_req_seq; fs_run(); }
        }
        if (logs_sent == 1) { logs_sent = 2; write_file(APPDIR "pending_logs.txt", "", 0); }
        {   // "jogar <nome>" pelo controle remoto
            static int seen; if (ctl_play_seq != seen) { seen = ctl_play_seq;
                for (int i = 0; i < ngames; i++) { char lt[96]; int j; for (j = 0; games[i].title[j] && j < 95; j++) lt[j] = tolower((unsigned char)games[i].title[j]); lt[j] = 0;
                    if (strstr(lt, ctl_play)) { sel_g = i; tab = 0; char mm[120]; snprintf(mm, sizeof mm, "remoto: jogar %s", games[i].title); nlog(mm); play(&games[i]); break; } } }
        }
        if (t % 60 == 0) snprintf(st_line, sizeof st_line, "aba %d, jogo %s, %d jogos, %s, rede %d, atualizacao %d", tab, ngames ? games[sel_g].title : "-", ngames, hd ? "1080i" : "480i", net_state, upd_state);
        {   // quadros por segundo (para o teste de hardware)
            static clock_t c0; static int nf; if (!c0) c0 = clock();
            if (++nf >= 60) { unsigned ms = ms_since(c0); if (ms) fps_now = nf * 1000.0f / ms; nf = 0; c0 = clock(); }
        }
        if (saver_on) saver(); else frame();
        if (perf_on) perf_draw();
        present();
        t++;
        {   // 3.0: anima por tempo (se um quadro atrasar, a animacao nao fica lenta) e conta os quadros perdidos
            static u32 vb_last; u32 v = vb_n, d = v - vb_last; vb_last = v;
            if (!vb_last || d < 1) d = 1; if (d > 4) d = 4;
            if (t > 2 && d > 1) fr_lost += d - 1;
            fdt = vb_n ? d : 1; anim_t += fdt - 1;
        }
#ifdef DEMO
#endif
#ifndef DEMO
        if (t == 180) { mark_ok(); fmcb_report(); fix_fmcb(); }
        if (t == 300) { char b[16] = ""; read_file(APPDIR "versao_vista.txt", b, sizeof b - 1); b[strcspn(b, "\r\n")] = 0;
            if (strcmp(b, VERSION)) { write_file(APPDIR "versao_vista.txt", VERSION "\n", 0); if (b[0] || file_exists(PREV_VER)) news_box(); } }   // 3.4: novidades na 1a vez de cada versao
        if (t == 420) maint_check();
#endif
    }
    return 0;
}
