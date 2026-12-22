// Internet do PS2 Console nativo (incluido no main.c)
// - liga a rede em segundo plano: o menu abre na hora; sem cabo/roteador em ~20 s desiste calado
// - manda os registros guardados (pending_logs.txt) para o ntfy
// - procura atualizacao do nativo (comando no ntfy -> native/out do commit) e baixa para a memoria
// - controle remoto: le ntfy.sh/ps2console-ctl-jp-9q4r7t ("msg <texto>", "status", "atualizar", "jogar <nome>")
// A thread da rede NUNCA mexe em arquivo (fileXio nao aguenta duas threads): quem grava e a thread principal.
#ifndef DEMO
#include <netman.h>
#include <ps2ip.h>
#include <netdb.h>

#define NET_REPO "Joao-Almeida-info/ps2stix-catalogo"
#define NTFY_HOST "ntfy.sh"
#define LOG_PATH "/ps2console-jp-7f3k9q2m"
#define CMD_PATH "/ps2console-cmd-jp-4h8w2x/raw?poll=1&since=12h"
#define CTL_TOPIC "/ps2console-ctl-jp-9q4r7t/json?poll=1&since="

IRX(ps2dev9) IRX(netman) IRX(smap)

static volatile int net_state;            // 0 desligada, 1 conectando, 2 ok, 3 sem rede
static char net_ip[20];
static volatile int net_busy;              // 1 enquanto a thread usa a rede
static volatile int upd_state;             // 0 nada, 1 baixando, 2 baixado (na memoria), 3 falhou
static volatile int upd_prog, upd_total;
static char upd_ver[16];
static char upd_skip[16]; static volatile int upd_manual;   // 3.3: versao que travou ao abrir (o Ponto seguro voltou dela): so baixa de novo se ele pedir
static char *upd_buf; static int upd_len;
static char rmsg[240]; static volatile int rmsg_seq;      // mensagem remota para a tela
static char ctl_play[96]; static volatile int ctl_play_seq; // "jogar <nome>" para a thread principal
static char *logs_buf; static int logs_len; static volatile int logs_sent;
static volatile int off_req, net_stop_req;               // "desligar" pelo controle remoto
static volatile int upd_req;               // "Procurar atualizacao agora" (Ajustes)
static char st_line[200];                  // resumo do estado para o comando "status"
// "ls <pasta>" / "ver <arquivo>" pelo controle remoto: a rede pede, a thread principal le (fileXio), a rede envia
static char fs_req[200]; static volatile int fs_req_seq;
static char fs_out[1700]; static volatile int fs_out_ready;
static volatile long net_clock_off; static volatile int net_clock_ok;   // segundos: hora da internet - time() do PS2
static long days_civil(int y, int m, int d) { y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400; long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy; return era * 146097 + doe - 719468; }
static void take_date(const char *h) {   // cabecalho "date: Mon, 15 Dec 2026 02:03:04 gmt" (ja em minusculas)
    const char *p = strstr(h, "\r\ndate: "); if (!p) return;
    int d, y, H, M, S; char mon[4];
    if (sscanf(p + 8, "%*[^,], %d %3s %d %d:%d:%d", &d, mon, &y, &H, &M, &S) != 6) return;
    const char *ms = "janfebmaraprmayjunjulaugsepoctnovdec"; const char *f = strstr(ms, mon); if (!f) return;
    long t = days_civil(y, (f - ms) / 3 + 1, d) * 86400L + H * 3600 + M * 60 + S;
    net_clock_off = t - (long)time(NULL); net_clock_ok = 1;
}

// ---------------------------------------------------------------- HTTP simples (HTTP/1.0, sem TLS)
static int tcp_open(const char *host) {
    struct hostent *he = gethostbyname(host);
    if (!he || !he->h_addr_list || !he->h_addr_list[0]) return -1;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in a; memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = (in_port_t)(((80 & 0xff) << 8) | (80 >> 8));
    memcpy(&a.sin_addr, he->h_addr_list[0], 4);
    if (connect(s, (struct sockaddr *)&a, sizeof a) < 0) { close(s); return -1; }
    return s;
}
static int send_all(int s, const char *b, int n) {
    while (n > 0) { int r = send(s, b, n, 0); if (r <= 0) return -1; b += r; n -= r; }
    return 0;
}
// faz o pedido e devolve o corpo (malloc) em *out. Retorna o codigo HTTP ou -1.
// max = tamanho maximo aceito; prog (opcional) recebe os bytes ja lidos do corpo.
static int http(const char *host, const char *path, const char *body, int blen, char **out, int *olen, int max, volatile int *prog) {
    *out = NULL; *olen = 0;
    int s = tcp_open(host);
    if (s < 0) return -1;
    char req[640]; int n;
    if (body) n = snprintf(req, sizeof req, "POST %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: ps2console/" VERSION "\r\nConnection: close\r\nContent-Type: text/plain\r\nContent-Length: %d\r\n\r\n", path, host, blen);
    else n = snprintf(req, sizeof req, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: ps2console/" VERSION "\r\nConnection: close\r\n\r\n", path, host);
    if (n <= 0 || n >= (int)sizeof req) { close(s); return -1; }
    if (send_all(s, req, n) < 0 || (body && send_all(s, body, blen) < 0)) { close(s); return -1; }
    int cap = 16 * 1024, len = 0;
    char *b = malloc(cap + 1);
    if (!b) { close(s); return -1; }
    int hdr_end = -1;
    for (;;) {
        if (len == cap) {
            if (cap >= max + 8192) break;
            int nc = cap * 2; if (nc > max + 8192) nc = max + 8192;
            char *nb = realloc(b, nc + 1); if (!nb) break;
            b = nb; cap = nc;
        }
        int r = recv(s, b + len, cap - len, 0);
        if (r <= 0) break;
        len += r;
        if (hdr_end < 0) { b[len] = 0; char *e = strstr(b, "\r\n\r\n"); if (e) hdr_end = e - b + 4; }
        if (prog && hdr_end >= 0) *prog = len - hdr_end;
    }
    close(s);
    b[len] = 0;
    if (hdr_end < 0) { free(b); return -1; }
    int code = 0; sscanf(b, "HTTP/%*s %d", &code);
    // cabecalhos em minusculas para procurar
    char h[2048]; int hl = hdr_end < (int)sizeof h - 1 ? hdr_end : (int)sizeof h - 1;
    for (int i = 0; i < hl; i++) h[i] = tolower((unsigned char)b[i]);
    h[hl] = 0;
    take_date(h);
    if ((code == 301 || code == 302 || code == 307) && !body) {
        static int depth;
        char *l = strstr(h, "\r\nlocation: http://");
        char loc[400] = "";
        if (l) sscanf(b + (l - h) + 19, "%399[^\r\n]", loc);   // do texto original (caminho com maiusculas)
        free(b);
        char *sl = strchr(loc, '/');
        if (!l || !sl || depth > 1) return code;
        char host2[128]; int hl2 = sl - loc; if (hl2 > 127) hl2 = 127; memcpy(host2, loc, hl2); host2[hl2] = 0;
        char path2[300]; snprintf(path2, sizeof path2, "%s", sl);
        depth++; int c2 = http(host2, path2, NULL, 0, out, olen, max, prog); depth--;
        return c2;
    }
    int body_len = len - hdr_end;
    memmove(b, b + hdr_end, body_len); b[body_len] = 0;
    if (strstr(h, "transfer-encoding: chunked")) {   // junta os pedacos
        int w = 0, r = 0;
        while (r < body_len) {
            unsigned sz = 0; if (sscanf(b + r, "%x", &sz) != 1) break;
            char *e = strstr(b + r, "\r\n"); if (!e) break;
            r = e - b + 2;
            if (sz == 0 || r + (int)sz > body_len) break;
            memmove(b + w, b + r, sz); w += sz; r += sz + 2;
        }
        body_len = w; b[w] = 0;
    }
    *out = b; *olen = body_len;
    return code;
}

// ---------------------------------------------------------------- texto
static void json_esc(char *dst, int max, const char *src) {
    int n = 0;
    for (; *src && n < max - 7; src++) {
        unsigned char c = *src;
        if (c == '"' || c == '\\') { dst[n++] = '\\'; dst[n++] = c; }
        else if (c < 32) dst[n++] = ' ';
        else dst[n++] = c;
    }
    dst[n] = 0;
}
// letras acentuadas (UTF-8) viram sem acento: a fonte do console so tem ASCII
static char fold(unsigned cp) {
    if (cp >= 0xC0 && cp <= 0xC5) return 'A'; if (cp == 0xC7) return 'C'; if (cp >= 0xC8 && cp <= 0xCB) return 'E';
    if (cp >= 0xCC && cp <= 0xCF) return 'I'; if (cp >= 0xD2 && cp <= 0xD6) return 'O'; if (cp >= 0xD9 && cp <= 0xDC) return 'U';
    if (cp >= 0xE0 && cp <= 0xE5) return 'a'; if (cp == 0xE7) return 'c'; if (cp >= 0xE8 && cp <= 0xEB) return 'e';
    if (cp >= 0xEC && cp <= 0xEF) return 'i'; if (cp >= 0xF2 && cp <= 0xF6) return 'o'; if (cp >= 0xF9 && cp <= 0xFC) return 'u';
    if (cp == 0xF1) return 'n'; if (cp == 0xD1) return 'N';
    return cp < 128 ? (char)cp : 0;
}
// le um texto JSON (depois da aspa de abertura) e devolve em ASCII
static const char *json_str(const char *p, char *dst, int max) {
    int n = 0;
    while (*p && *p != '"') {
        unsigned cp;
        if (*p == '\\') {
            p++;
            if (*p == 'u') { cp = 0; sscanf(p + 1, "%4x", &cp); p += 5; }
            else { cp = *p == 'n' ? ' ' : (unsigned char)*p; p++; }
        } else if (((unsigned char)*p & 0xE0) == 0xC0 && p[1]) { cp = (((unsigned char)p[0] & 0x1F) << 6) | ((unsigned char)p[1] & 0x3F); p += 2; }
        else if (((unsigned char)*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = 0x2026; p += 3; }       // emoji/simbolo: ignora
        else if (((unsigned char)*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) { cp = 0x2026; p += 4; }
        else { cp = (unsigned char)*p; p++; }
        char c = fold(cp);
        if (c && n < max - 1) dst[n++] = c;
    }
    dst[n] = 0;
    return *p == '"' ? p + 1 : p;
}
static int json_field(const char *line, const char *key, char *dst, int max) {
    char k[32]; snprintf(k, sizeof k, "\"%s\":\"", key);
    const char *p = strstr(line, k); if (!p) { dst[0] = 0; return 0; }
    json_str(p + strlen(k), dst, max); return 1;
}

static int post_log(const char *msg, const char *data_json) {
    int code = -1;
    char *b = malloc(4200); if (!b) return -1;
    char m[200]; json_esc(m, sizeof m, msg);
    int n = snprintf(b, 4200, "{\"device\":\"ps2-slim\",\"version\":\"nativo " VERSION "\",\"boot\":\"nativo\",\"level\":\"info\",\"message\":\"%s\",\"data\":%s}", m, data_json ? data_json : "null");
    char *o; int ol;
    if (n > 0 && n < 4200) { code = http(NTFY_HOST, LOG_PATH, b, n, &o, &ol, 4096, NULL); if (o) free(o); }
    free(b);
    return code;
}

// ---------------------------------------------------------------- base64
static int b64_decode(const char *in, int n, u8 *out, int max) {
    static signed char T[256]; static int ready;
    if (!ready) { memset(T, -1, sizeof T); const char *a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; i++) T[(u8)a[i]] = i; ready = 1; }
    int w = 0; unsigned acc = 0; int bits = 0;
    for (int i = 0; i < n; i++) {
        int v = T[(u8)in[i]]; if (v < 0) continue;   // pula =, quebras de linha
        acc = (acc << 6) | v; bits += 6;
        if (bits >= 8) { bits -= 8; if (w >= max) return -1; out[w++] = (acc >> bits) & 0xff; }
    }
    return w;
}

// ---------------------------------------------------------------- atualizacao
static char last_commit[41];
static void check_update(void) {
    char *o; int ol;
    if (http(NTFY_HOST, CMD_PATH, NULL, 0, &o, &ol, 64 * 1024, NULL) != 200 || !o) { if (o) free(o); return; }
    // ultimo comando "v<versao>-<commit de 40>-boot..."
    char commit[41] = ""; const char *p = o;
    while ((p = strchr(p, 'v'))) {
        int k = 1; while (p[k] && (isdigit((unsigned char)p[k]) || p[k] == '.')) k++;
        if (k > 1 && p[k] == '-') {
            int h = 0; while (h < 40 && isxdigit((unsigned char)p[k + 1 + h])) h++;
            if (h == 40) { memcpy(commit, p + k + 1, 40); commit[40] = 0; }
        }
        p++;
    }
    free(o);
    if (!commit[0]) return;
    memcpy(last_commit, commit, 41);
    char path[256]; snprintf(path, sizeof path, "/" NET_REPO "/%s/native/out/info.json", commit);
    if (http("raw.githack.com", path, NULL, 0, &o, &ol, 4096, NULL) != 200 || !o) { if (o) free(o); return; }
    char ver[16] = ""; int size = 0;
    const char *v = strstr(o, "\"version\""); if (v) { v = strchr(v + 9, '"'); if (v) sscanf(v + 1, "%15[^\"]", ver); }
    const char *z = strstr(o, "\"size\""); if (z) sscanf(z + 6, " : %d", &size);
    free(o);
    if (!ver[0] || size < 100000 || !strcmp(ver, VERSION)) return;
    if (upd_skip[0] && !strcmp(ver, upd_skip) && !upd_manual) return;   // 3.3
    int man = upd_manual; upd_manual = 0;   // 3.7: achada sozinha -> pergunta antes de instalar
    snprintf(upd_ver, sizeof upd_ver, "%s", ver);
    upd_total = size; upd_prog = 0; upd_state = 1;
    // o githack so entrega texto por HTTP (binario vira HTTPS): baixa a copia em base64, em pedacos de 256 KB
    char *buf = malloc(size + 16);
    int code = 0, got = 0, parts = (size + 262143) / 262144;
    if (!buf) { upd_state = 3; return; }
    o = NULL; ol = 0;
    for (int k = 0; k < parts; k++) {
        snprintf(path, sizeof path, "/" NET_REPO "/%s/bin64/native/out/ps2console.elf.p%03d.txt", commit, k);
        volatile int pp = 0;
        code = http("raw.githack.com", path, NULL, 0, &o, &ol, 360 * 1024, &pp);
        if (code != 200 || !o) break;
        int n = b64_decode(o, ol, (u8 *)buf + got, size - got);
        free(o); o = NULL;
        if (n <= 0) { code = -2; break; }
        got += n; upd_prog = got;
    }
    if (code == 200 && got == size && !memcmp(buf, "\x7f" "ELF", 4)) { upd_buf = buf; upd_len = got; upd_state = man ? 2 : 5; return; }
    free(buf); ol = got;
    if (o) free(o);
    char d[96]; snprintf(d, sizeof d, "{\"http\":%d,\"bytes\":%d,\"esperado\":%d}", code, ol, size);
    post_log("atualizacao do nativo falhou", d);
    upd_state = 3;
}

// ---------------------------------------------------------------- pacotes (ex.: instalador do FreeMcBoot)
// a rede baixa um arquivo por vez para a memoria; a thread principal grava (fileXio so numa thread)
static char pk_dest[220]; static char *pk_buf; static int pk_len, pk_off, pk_total; static volatile int pk_state;   // 1 = gravar, 2 = gravado, 3 = erro, 4 = ja estava completo
// pk_off > 0: continua o arquivo a partir dali (arquivo grande em pedacos); pk_total: tamanho final (0 = nao confere)
static volatile int inst_state, inst_k, inst_n;   // 1 baixando, 2 pronto, 3 falhou
static char inst_name[32];
static int is_text(const char *p) { const char *e = strrchr(p, '.'); return e && (!strcasecmp(e, ".txt") || !strcasecmp(e, ".js") || !strcasecmp(e, ".json") || !strcasecmp(e, ".md")); }
static void install_pkg(const char *name, const char *dest_dir) {
    if (!last_commit[0]) { check_update(); }
    if (!last_commit[0]) { post_log("pacote: sem commit", NULL); return; }
    snprintf(inst_name, sizeof inst_name, "%s", name);
    char path[300]; char *o; int ol;
    snprintf(path, sizeof path, "/" NET_REPO "/%s/console/%s/manifest.txt", last_commit, name);
    if (http("raw.githack.com", path, NULL, 0, &o, &ol, 64 * 1024, NULL) != 200 || !o) { if (o) free(o); post_log("pacote: sem lista", NULL); inst_state = 3; return; }
    char *list = o; int n = 0; for (char *q = list; *q; q++) if (*q == '\n') n++;
    inst_n = n; inst_k = 0; inst_state = 1;
    int ok = 1; char *line = list;
    while (line && *line && ok) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        int size = 0; char rel[200] = "";
        if (sscanf(line, "%d %199[^\r\n]", &size, rel) == 2 && !strstr(rel, "NotoSansJP")) {
            int text = is_text(rel);
            if (!text && size > 512 * 1024) {   // arquivo grande (musica): baixa e grava em pedacos de 256 KB, como o b64.py separa
                int parts = (size + 262143) / 262144, got = 0;
                char *buf = malloc(262144 + 16); if (!buf) { ok = 0; break; }
                for (int k = 0; k < parts && ok; k++) {
                    snprintf(path, sizeof path, "/" NET_REPO "/%s/bin64/console/%s/pkg/%s.p%03d.txt", last_commit, name, rel, k);
                    int code = http("raw.githack.com", path, NULL, 0, &o, &ol, 360 * 1024, NULL);
                    if (code != 200 || !o) { ok = 0; if (o) free(o); char d[300]; char e[220]; json_esc(e, sizeof e, rel); snprintf(d, sizeof d, "{\"arquivo\":\"%s\",\"parte\":%d,\"http\":%d}", e, k, code); post_log("pacote: falhou", d); break; }
                    int want = size - got > 262144 ? 262144 : size - got;
                    int len = b64_decode(o, ol, (u8 *)buf, want); free(o);
                    if (len != want) { ok = 0; post_log("pacote: parte errada", NULL); break; }
                    snprintf(pk_dest, sizeof pk_dest, "%s%s", dest_dir, rel);
                    pk_buf = buf; pk_len = len; pk_off = got; pk_total = size; pk_state = 1;
                    for (int w = 0; w < 600 && pk_state == 1; w++) usleep(50 * 1000);   // a tela grava
                    pk_buf = NULL;
                    if (pk_state == 4) break;   // ja estava no pendrive, completo: nao baixa o resto
                    if (pk_state != 2) { ok = 0; post_log("pacote: nao gravou no pendrive", NULL); break; }
                    got += len;
                }
                free(buf); pk_off = pk_total = 0;
                inst_k++; line = nl ? nl + 1 : NULL; continue;
            }
            if (text) snprintf(path, sizeof path, "/" NET_REPO "/%s/console/%s/pkg/%s", last_commit, name, rel);
            else snprintf(path, sizeof path, "/" NET_REPO "/%s/bin64/console/%s/pkg/%s.txt", last_commit, name, rel);
            int code = http("raw.githack.com", path, NULL, 0, &o, &ol, size * 14 / 10 + 4096, NULL);
            if (code != 200 || !o) { ok = 0; if (o) free(o); char d[300]; char e[220]; json_esc(e, sizeof e, rel); snprintf(d, sizeof d, "{\"arquivo\":\"%s\",\"http\":%d}", e, code); post_log("pacote: falhou", d); break; }
            char *buf = o; int len = ol;
            if (!text) { buf = malloc(size + 16); if (!buf) { free(o); ok = 0; break; } len = b64_decode(o, ol, (u8 *)buf, size); free(o); }
            if (len != size) { free(buf); ok = 0; char d[300]; char e[220]; json_esc(e, sizeof e, rel); snprintf(d, sizeof d, "{\"arquivo\":\"%s\",\"bytes\":%d,\"esperado\":%d}", e, len, size); post_log("pacote: tamanho errado", d); break; }
            snprintf(pk_dest, sizeof pk_dest, "%s%s", dest_dir, rel);
            pk_buf = buf; pk_len = len; pk_off = pk_total = 0; pk_state = 1;
            for (int w = 0; w < 600 && pk_state == 1; w++) usleep(50 * 1000);   // a tela grava
            free(buf); pk_buf = NULL;
            if (pk_state != 2) { ok = 0; post_log("pacote: nao gravou no pendrive", NULL); break; }
        }
        inst_k++;
        line = nl ? nl + 1 : NULL;
    }
    free(list);
    inst_state = ok ? 2 : 3;
    char d[80]; snprintf(d, sizeof d, "{\"arquivos\":%d,\"ok\":%d}", inst_k, ok);
    post_log(ok ? "pacote instalado" : "pacote incompleto", d);
}

// ---------------------------------------------------------------- controle remoto
static char ctl_since[32] = "10m";   // na primeira vez pega o que chegou nos ultimos 10 minutos
static void ctl_poll(void) {
    char path[96]; snprintf(path, sizeof path, CTL_TOPIC "%s", ctl_since);
    char *o; int ol;
    if (http(NTFY_HOST, path, NULL, 0, &o, &ol, 32 * 1024, NULL) != 200 || !o) { if (o) free(o); return; }
    char *line = o;
    while (line && *line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char ev[16], id[32], m[240];
        json_field(line, "event", ev, sizeof ev);
        if (!strcmp(ev, "message") && json_field(line, "id", id, sizeof id) && json_field(line, "message", m, sizeof m)) {
            snprintf(ctl_since, sizeof ctl_since, "%s", id);
            char low[240]; int i; for (i = 0; m[i] && i < 239; i++) low[i] = tolower((unsigned char)m[i]); low[i] = 0;
            if (!strncmp(low, "msg ", 4) || !strncmp(low, "mensagem ", 9)) {
                snprintf(rmsg, sizeof rmsg, "%s", strchr(m, ' ') + 1); rmsg_seq++;
            } else if (!strcmp(low, "status") || !strcmp(low, "ping")) {
                char d[260]; char e[220]; json_esc(e, sizeof e, st_line);
                snprintf(d, sizeof d, "{\"ip\":\"%s\",\"estado\":\"%s\"}", net_ip, e);
                post_log("status", d);
            } else if (!strcmp(low, "atualizar") || !strcmp(low, "update")) {
                if (upd_state == 0 || upd_state == 3) { upd_state = 0; check_update(); }
            } else if (!strncmp(low, "ls ", 3) || !strncmp(low, "ver ", 4) || !strncmp(low, "str ", 4) || !strncmp(low, "apagar ", 7)) {
                snprintf(fs_req, sizeof fs_req, "%s", m); fs_req_seq++;
            } else if (!strcmp(low, "desligar")) {
                post_log("desligando pelo controle remoto", NULL); off_req = 1;
            } else if (!strncmp(low, "baixar musica ", 14)) {
                char id[16] = "", url[220] = ""; int nn = 0; sscanf(m + 14, "%15s %219s %n", id, url, &nn);
                char nome[80] = ""; if (nn > 0) snprintf(nome, sizeof nome, "%s", m + 14 + nn);   // resto = nome da musica
                char *h = strstr(url, "://"); h = h ? h + 3 : url; char *sl = strchr(h, '/');
                if (id[0] && sl) {
                    char host[96]; int hl = sl - h; if (hl > 95) hl = 95; memcpy(host, h, hl); host[hl] = 0;
                    char *o; int ol; int code = http(host, sl, NULL, 0, &o, &ol, 4 * 1024 * 1024, NULL);
                    if (code == 200 && o && ol > 10000) {
                        for (int k = 0; id[k]; k++) id[k] = toupper((unsigned char)id[k]);
                        snprintf(pk_dest, sizeof pk_dest, APPDIR "musica/%s.pcm", id);
                        pk_buf = o; pk_len = ol; pk_off = pk_total = 0; pk_state = 1;
                        for (int w = 0; w < 600 && pk_state == 1; w++) usleep(50 * 1000);
                        int ok = pk_state == 2; free(o); o = NULL;
                        if (nome[0]) {   // grava o nome ao lado (musica/<ID>.txt), mostrado junto do disco
                            static char nb[96]; snprintf(nb, sizeof nb, "%s\n", nome);
                            snprintf(pk_dest, sizeof pk_dest, APPDIR "musica/%s.txt", id);
                            pk_buf = nb; pk_len = strlen(nb); pk_state = 1;
                            for (int w = 0; w < 100 && pk_state == 1; w++) usleep(50 * 1000);
                        }
                        char d[160]; snprintf(d, sizeof d, "{\"id\":\"%s\",\"bytes\":%d,\"gravou\":%d,\"nome\":\"%s\"}", id, ol, ok, nome);
                        post_log("musica baixada", d);
                    } else { char d[64]; snprintf(d, sizeof d, "{\"http\":%d,\"bytes\":%d}", code, ol); post_log("musica falhou", d); }
                    if (o) free(o); pk_buf = NULL;
                }
            } else if (!strcmp(low, "baixar capas")) {
                install_pkg("art", APPDIR);
            } else if (!strcmp(low, "baixar fmcb")) {
                install_pkg("fmcb", "mass0:/APPS/FMCB/");
            } else if (!strncmp(low, "jogar ", 6)) {
                snprintf(ctl_play, sizeof ctl_play, "%s", low + 6); ctl_play_seq++;
            } else { snprintf(rmsg, sizeof rmsg, "%s", m); rmsg_seq++; }   // texto solto: mostra na tela
        }
        line = nl ? nl + 1 : NULL;
    }
    free(o);
}

// ---------------------------------------------------------------- thread da rede
static int link_up(void) { return NetManIoctl(NETMAN_NETIF_IOCTL_GET_LINK_STATUS, NULL, 0, NULL, 0) == NETMAN_NETIF_ETH_LINK_STATE_UP; }
static int dhcp_ok(void) {
    t_ip_info ii;
    if (ps2ip_getconfig("sm0", &ii) < 0 || !ii.dhcp_enabled) return 0;
    return ii.dhcp_status == DHCP_STATE_BOUND;
}
// ---------------------------------------------------------------- 2.8: capas que faltam e novidades
#define NEWS_PATH "/ps2console-news-jp-4h8w2x/raw?poll=1&since=12h"
static char cv_ids[1600];                  // "ID1","ID2",... (a tela monta; so IDs sem capa)
static volatile int cv_req, cv_post;       // cv_req: baixar agora; cv_post: avisar o GitHub (lista mudou ou foi pedido)
static volatile int cv_state, cv_got, cv_want;   // 1 procurando, 2 terminou
static char news_txt[240]; static volatile int news_seq, news_req;
// 3.7: nota da critica (IGDB). O GitHub guarda console/notas.txt ("ID nota", -1 = sem nota); a rede so baixa o texto
// e a tela grava e usa. IDs que ainda nao estao no arquivo vao para o topico de log ("notas faltando").
static char crit_net[16384], crit_ids[1600]; static volatile int crit_seq, crit_post;
static void wx_poll(void) {   // 3.7: clima (wttr.in pelo IP; responde texto puro por HTTP)
    char *o; int ol;
    if (http("wttr.in", "/?format=%t", NULL, 0, &o, &ol, 256, NULL) == 200 && o) {
        int i = 0; while (i < ol && o[i] != '-' && !isdigit((unsigned char)o[i])) i++;
        if (i < ol) { int v = atoi(o + i); if (v > -60 && v < 70) snprintf(wx_txt, sizeof wx_txt, "%d", v); }
    }
    if (o) free(o);
}
static void crit_poll(void) {
    char *o; int ol; int st = http("raw.githack.com", "/" NET_REPO "/main/console/notas.txt", NULL, 0, &o, &ol, 16 * 1024 - 1, NULL);
    if (st == 200 && o) { int n = ol < (int)sizeof crit_net - 1 ? ol : (int)sizeof crit_net - 1; memcpy(crit_net, o, n); crit_net[n] = 0; crit_seq++; }
    else if (st == 404) { crit_net[0] = 0; crit_seq++; }   // ainda sem arquivo: a tela pode pedir as notas
    if (o) free(o);
}
static void covers_sync(void) {
    cv_state = 1; cv_got = 0; cv_want = 0;
    char ids[1600]; snprintf(ids, sizeof ids, "%s", cv_ids);
    if (!ids[0]) { cv_state = 2; return; }
    if (cv_post) { char *d = malloc(1700); if (d) { snprintf(d, 1700, "{\"ids\":[%s]}", ids); post_log("capas faltando", d); free(d); } cv_post = 0; }
    char *idx; int il;
    if (http("raw.githack.com", "/" NET_REPO "/main/console/covers/index.json", NULL, 0, &idx, &il, 64 * 1024, NULL) != 200 || !idx) { if (idx) free(idx); cv_state = 2; return; }
    for (char *q = ids; *q; ) {   // cada "ID" da lista
        char *a = strchr(q, '"'); if (!a) break; char *b = strchr(a + 1, '"'); if (!b) break;
        char id[16]; int n = b - a - 1; if (n > 15) n = 15; memcpy(id, a + 1, n); id[n] = 0; q = b + 1;
        cv_want++;
        char key[20]; snprintf(key, sizeof key, "\"%s\"", id);
        if (!strstr(idx, key)) continue;   // o GitHub ainda nao tem esta capa
        char path[200]; char *o; int ol;
        snprintf(path, sizeof path, "/" NET_REPO "/main/bin64/console/covers/%s_COV.jpg.txt", id);
        if (http("raw.githack.com", path, NULL, 0, &o, &ol, 96 * 1024, NULL) != 200 || !o) { if (o) free(o); continue; }
        char *buf = malloc(ol); if (!buf) { free(o); continue; }
        int len = b64_decode(o, ol, (u8 *)buf, ol); free(o);
        if (len > 100) {
            snprintf(pk_dest, sizeof pk_dest, "mass0:/ART/%s_COV.jpg", id);   // mesma pasta de capas do OPL
            pk_buf = buf; pk_len = len; pk_off = pk_total = 0; pk_state = 1;
            for (int w = 0; w < 200 && pk_state == 1; w++) usleep(50 * 1000);   // a tela grava
            if (pk_state == 2) cv_got++;
        }
        free(buf); pk_buf = NULL;
    }
    free(idx);
    cv_state = 2;
}
static void news_poll(void) {   // a ultima linha do topico de novidades
    char *o; int ol;
    if (http(NTFY_HOST, NEWS_PATH, NULL, 0, &o, &ol, 16 * 1024, NULL) != 200 || !o) { if (o) free(o); return; }
    char *last = NULL;
    for (char *line = o; line && *line; ) { char *nl = strchr(line, '\n'); if (nl) *nl = 0; if (line[0] && line[0] != '\r') last = line; line = nl ? nl + 1 : NULL; }
    if (last) {
        char t[240]; int k = 0; const u8 *p = (const u8 *)last;
        while (*p && k < 239) {   // UTF-8 -> letras sem acento (a fonte do PS2 e so ASCII)
            unsigned cp = *p++;
            if (cp >= 0xC0 && cp < 0xE0 && *p) cp = ((cp & 0x1F) << 6) | (*p++ & 0x3F);
            else if (cp >= 0xE0) { while ((*p & 0xC0) == 0x80) p++; cp = ' '; }
            char c = fold(cp); if (c && c != '\r') t[k++] = c;
        }
        t[k] = 0;
        if (k && strcmp(t, news_txt)) { snprintf(news_txt, sizeof news_txt, "%s", t); news_seq++; }
    }
    free(o);
}

static void net_thread(void *arg) {
    (void)arg;
    net_busy = 1;
    int k;
    for (k = 0; k < 10 && !link_up(); k++) usleep(1000 * 1000);
    if (k == 10) { net_state = 3; net_busy = 0; for (;;) SleepThread(); }
    for (k = 0; k < 15 && !dhcp_ok(); k++) usleep(1000 * 1000);
    if (k == 15) { net_state = 3; net_busy = 0; for (;;) SleepThread(); }
    t_ip_info ii;
    if (ps2ip_getconfig("sm0", &ii) >= 0) { struct ip4_addr *ia = (struct ip4_addr *)&ii.ipaddr; snprintf(net_ip, sizeof net_ip, "%d.%d.%d.%d", ip4_addr1(ia), ip4_addr2(ia), ip4_addr3(ia), ip4_addr4(ia)); }
    net_state = 2;
    // 1) registros guardados (em pedacos de ate ~3,5 KB: o ntfy corta mensagens maiores)
    {
        char *d = malloc(4000);
        if (d) {
            int sent = 0, ok = 1, part = 0;
            if (logs_len <= 0) {
                snprintf(d, 4000, "{\"ip\":\"%s\"}", net_ip);
                post_log("nativo conectado", d);
            }
            while (sent < logs_len && part < 6) {
                int n = snprintf(d, 4000, "{\"ip\":\"%s\",\"linhas\":[", net_ip), first = 1;
                while (sent < logs_len) {
                    char *e = memchr(logs_buf + sent, '\n', logs_len - sent);
                    int ll = e ? e - (logs_buf + sent) : logs_len - sent;
                    if (ll > 600) { sent += ll + 1; continue; }
                    if (n + ll + 4 > 3500) break;
                    if (ll > 1) { if (!first) d[n++] = ','; memcpy(d + n, logs_buf + sent, ll); n += ll; first = 0; }
                    sent += ll + 1;
                }
                n += snprintf(d + n, 4000 - n, "]}");
                char title[48]; snprintf(title, sizeof title, "sessao nativa (%d)", ++part);
                if (post_log(title, d) != 200) { ok = 0; break; }
            }
            free(d);
            if (ok) logs_sent = 1;
        }
    }
    // 2) atualizacao
    check_update();
    // 2b) capas e prints da IA: uma vez so (se nao veio atualizacao para instalar agora)
    if (art_auto && upd_state == 0 && last_commit[0]) { art_auto = 0; install_pkg("art", APPDIR); }
    // 2c) musicas novas: uma vez so, depois das capas
    if (mus_auto && upd_state == 0 && last_commit[0]) { mus_auto = 0; install_pkg("musica", APPDIR "musica/"); }
    // 2d) novidades (de novo a cada ~5 min)
    news_poll();
    crit_poll();   // 3.7: notas da critica (de novo a cada ~1 h)
    wx_poll();
    // 3.7: OPL oficial (para os jogos voltarem ao PS2 Console): uma vez so
    if (opl_auto && upd_state == 0 && last_commit[0]) { opl_auto = 0; install_pkg("opl", APPDIR "opl/"); }
    // 3) controle remoto a cada ~15 s
    for (int round = 1;; round++) {
        if (net_stop_req) { net_busy = 0; for (;;) SleepThread(); }
        ctl_poll();
        if (news_req || round % 20 == 0) { news_req = 0; news_poll(); }
        if (cv_req) { cv_req = 0; covers_sync(); }
        if (crit_post) { char *d = malloc(1700); if (d) { snprintf(d, 1700, "{\"ids\":[%s]}", crit_ids); post_log("notas faltando", d); free(d); } crit_post = 0; }   // 3.7
        if (round % 240 == 0) { crit_poll(); wx_poll(); }
        if (vf_req) { vf_req = 0; if (upd_state == 0 && last_commit[0]) { install_pkg("opl", APPDIR "opl/"); install_pkg("musica", APPDIR "musica/"); install_pkg("art", APPDIR); } }   // 3.7
        if (diag_req) { diag_done = post_log("diagnostico", diag_buf) == 200 ? 1 : 2; diag_req = 0; }   // 3.1
        if (art_req) { art_req = 0; if (upd_state == 0 && last_commit[0]) install_pkg("art", APPDIR); }   // 3.1: "Recarregar capas e prints" (antes so valia ao ligar)
        if (upd_req) { upd_req = 0; if (upd_state == 0 || upd_state == 3) { upd_state = 0; upd_manual = 1; check_update(); } }
        for (int k = 0; k < 20 && fs_req_seq && !fs_out_ready; k++) usleep(100 * 1000);   // da tempo da tela ler
        if (fs_out_ready) {
            char *d = malloc(7000);
            if (d) { char e[6600]; json_esc(e, sizeof e, fs_out); snprintf(d, 7000, "{\"pedido\":\"%s\",\"saida\":\"%s\"}", "", e); post_log(fs_req, d); free(d); }
            fs_out_ready = 0;
        }
        net_busy = 0;
        for (int k = 0; k < 30 && !upd_req && !net_stop_req && !cv_req && !news_req && !diag_req && !art_req; k++) usleep(500 * 1000);   // ~15 s, ou na hora se pedirem atualizacao
        net_busy = 1;
    }
}

static u8 net_stack[96 * 1024] __attribute__((aligned(16)));
extern void *_gp;
static void net_start(void) {
    // pendentes: le os registros antes (a thread da rede nao mexe em arquivo)
    {
        int fd = fileXioOpen(APPDIR "pending_logs.txt", 1);
        if (fd >= 0) {
            logs_buf = malloc(20 * 1024 + 1);
            if (logs_buf) { logs_len = fileXioRead(fd, logs_buf, 20 * 1024); if (logs_len < 0) logs_len = 0; logs_buf[logs_len] = 0; }
            fileXioClose(fd);
        }
    }
    int r1 = 0, r2 = 0, r3 = 0;
    SifExecModuleBuffer(ps2dev9_irx, size_ps2dev9_irx, 0, NULL, &r1);
    SifExecModuleBuffer(netman_irx, size_netman_irx, 0, NULL, &r2);
    SifExecModuleBuffer(smap_irx, size_smap_irx, 0, NULL, &r3);
    if (NetManInit() != 0) { net_state = 3; nlog("rede: NetManInit falhou"); return; }
    NetManSetLinkMode(NETMAN_NETIF_ETH_LINK_MODE_AUTO);
    struct ip4_addr ip, nm, gw;
    ip4_addr_set_zero(&ip); ip4_addr_set_zero(&nm); ip4_addr_set_zero(&gw);
    ps2ipInit(&ip, &nm, &gw);
    t_ip_info ii;
    if (ps2ip_getconfig("sm0", &ii) >= 0) { ii.dhcp_enabled = 1; ps2ip_setconfig(&ii); }
    // a tela (esta thread) fica abaixo da rede: quando a rede tem trabalho, ela roda primeiro
    ChangeThreadPriority(GetThreadId(), 0x70);
    ee_thread_t th; memset(&th, 0, sizeof th);
    th.func = (void *)net_thread; th.stack = net_stack; th.stack_size = sizeof net_stack;
    th.gp_reg = &_gp; th.initial_priority = 0x5C;
    int tid = CreateThread(&th);
    if (tid < 0) { net_state = 3; nlog("rede: thread falhou"); return; }
    net_state = 1;
    StartThread(tid, NULL);
}
// antes de abrir outro programa: espera a rede parar e desliga ela de verdade
// (reiniciar com a placa de rede ainda mandando dados deixava a tela verde)
static void net_quiet(void) {
    if (net_state == 0 || net_state == 3) return;
    net_stop_req = 1;
    for (int k = 0; k < 120 && net_busy; k++) usleep(16 * 1000);
    ps2ipDeinit();
    NetManDeinit();
    net_state = 0;
}
#else
static volatile int upd_req, off_req;
static volatile int net_state, upd_state, upd_prog, upd_total, rmsg_seq, ctl_play_seq, logs_sent, net_clock_ok, fs_req_seq, fs_out_ready, pk_state, inst_state, inst_k, inst_n;
static char pk_dest[220], inst_name[32]; static char *pk_buf; static int pk_len, pk_off, pk_total;
static char fs_req[200], fs_out[1700];
static volatile long net_clock_off;
static char upd_ver[16], rmsg[240], ctl_play[96], net_ip[20], st_line[200];
static char upd_skip[16];
static char *upd_buf; static int upd_len;
static char cv_ids[1600], news_txt[240]; static volatile int cv_req, cv_post, cv_state, cv_got, cv_want, news_seq, news_req;
static char crit_net[16384] = "SLUS_216.78 87\n", crit_ids[1600]; static volatile int crit_seq = 1, crit_post;   // DEMO: nota de exemplo
static void net_start(void) {}
static void net_quiet(void) {}
#endif
