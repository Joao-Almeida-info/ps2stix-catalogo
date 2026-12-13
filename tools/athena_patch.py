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
