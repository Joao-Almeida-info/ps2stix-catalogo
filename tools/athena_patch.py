#!/usr/bin/env python3
"""Muda a tela de erro do AthenaEnv: em vez de parar para sempre, espera alguns segundos
e reabre o PS2 Console pelo memory card (mc0:/PS2CONSOLE/athena.elf), que entao baixa a
versao corrigida sozinho. Uso: python3 tools/athena_patch.py <pasta do AthenaEnv>"""
import sys, os

src = os.path.join(sys.argv[1], "src", "excepHandler.c")
s = open(src).read()

helper = r'''
// PS2 Console: reinicia sozinho depois de um erro
static void ps2console_restart(void)
{
    static char *paths[] = { "mc0:/PS2CONSOLE/athena.elf", "mc1:/PS2CONSOLE/athena.elf" };
    int s, i;
    for (s = 8; s > 0; s--) {
        scr_printf("\r    PS2 Console: reabrindo sozinho em %d s...   ", s);
        volatile unsigned int k;
        for (k = 0; k < 60000000; k++) { }
    }
    scr_printf("\n    Reabrindo...\n");
    for (i = 0; i < 2; i++)
        LoadExecPS2(paths[i], 0, NULL);
    scr_printf("    Nao achei o PS2 Console no memory card. Desligue e ligue o PS2.\n");
}
'''

marker = "////////////////////////////////////////////////////////////////////////\n// The 'ee exception handler'"
assert marker in s, "marcador do handler EE nao encontrado"
s = s.replace(marker, helper + marker, 1)

# os dois "SleepThread();" finais (EE e IOP) passam a reiniciar antes
n = s.count("    SleepThread();\n}")
assert n >= 1, "SleepThread do handler nao encontrado"
s = s.replace("    SleepThread();\n}", "    ps2console_restart();\n    SleepThread();\n}")
open(src, "w").write(s)
print("patch aplicado em", n, "handlers")

# Correcoes no gerenciador de texturas (causa provavel da tela azul "upload_texture_handler"):
tm = os.path.join(sys.argv[1], "src", "texture_manager.c")
t = open(tm).read()
# 1) a interrupcao podia ler um numero de fila invalido (65535 = "limpo") e acessar memoria fora da fila
old = "\t\tif (texture_upload_queue[tex_id]) {"
assert old in t, "fila de upload nao encontrada"
t = t.replace(old, "\t\tif (tex_id < TEXTURE_UPLOAD_QUEUE_SIZE && texture_upload_queue[tex_id]) {", 1)
# 2) ao alinhar um bloco de memoria de video, o tamanho nao diminuia (a conta usava o inicio
#    ja alterado), entao dois blocos podiam ocupar a mesma memoria
old2 = "\t\tblock->iStart = aligned_start;\n\t\tblock->iSize -= (aligned_start - block->iStart);"
assert old2 in t, "alinhamento de bloco nao encontrado"
t = t.replace(old2, "\t\tblock->iSize -= (aligned_start - block->iStart);\n\t\tblock->iStart = aligned_start;", 1)
open(tm, "w").write(t)
print("texture_manager corrigido")
