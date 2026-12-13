#!/usr/bin/env python3
"""Versao do Athena SO para o emulador: escreve na tela cada etapa da inicializacao."""
import sys, os, re
src = os.path.join(sys.argv[1], "src", "main.c")
s = open(src).read()
s = '#include <debug.h>\n#include <unistd.h>\nstatic void etapa(const char *m) { scr_printf("  ATHENA: %s\\n", m); }\n' + s
def after(anchor, msg, count=1):
    global s
    assert anchor in s, anchor
    s = s.replace(anchor, anchor + '\n    etapa("' + msg + '");', count)
def before(anchor, msg):
    global s
    assert anchor in s, anchor
    s = s.replace(anchor, 'etapa("' + msg + '");\n    ' + anchor, 1)
# tela de texto logo na primeira linha do main
s = s.replace("    char newCWD[255];\n", "    char newCWD[255];\n    init_scr(); etapa(\"main comecou\");\n", 1)
before("init_memory_manager();", "vai iniciar a memoria")
after("init_memory_manager();", "memoria ok")
after("init_lockman();", "lockman ok")
after("init_taskman();", "tarefas ok")
after("register_iop_modules();", "modulos registrados")
after("getcwd(boot_path, sizeof(boot_path));", "cwd lido")
s = s.replace('etapa("cwd lido");', 'scr_printf("  boot_path = %s\\n", boot_path);', 1)
before("if (reset_iop) {\n        iopman_reset();", "vai resetar o IOP")
before("if (!ignore_ini) {", "dispositivo pronto, lendo athena.ini")
before("installExceptionHandlers();", "ini lido")
before("init_graphics();", "vai iniciar o video (a tela de texto some aqui)")
open(src, "w").write(s)
print("ok")
