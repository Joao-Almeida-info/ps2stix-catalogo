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
after("init_taskman();", "memoria e tarefas ok")
s = s.replace('etapa("memoria e tarefas ok");', 'init_scr(); etapa("memoria e tarefas ok");', 1)
after("register_iop_modules();", "modulos registrados")
after("getcwd(boot_path, sizeof(boot_path));", "cwd lido")
s = s.replace('etapa("cwd lido");', 'scr_printf("  boot_path = %s\\n", boot_path);', 1)
before("if (reset_iop) {\n        iopman_reset();", "vai resetar o IOP")
before("if (!ignore_ini) {", "dispositivo pronto, lendo athena.ini")
before("installExceptionHandlers();", "ini lido")
before("init_graphics();", "vai iniciar o video (a tela de texto some aqui)")
open(src, "w").write(s)
print("ok")
