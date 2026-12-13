#!/usr/bin/env python3
"""Versao do Athena SO para o emulador: escreve na tela cada etapa da inicializacao."""
import sys, os, re
src = os.path.join(sys.argv[1], "src", "main.c")
s = open(src).read()
s = '#include <debug.h>\n#include <unistd.h>\n#include <stdio.h>\nstatic int etapa_tela = 1;\nstatic void etapa(const char *m) { if (etapa_tela == 2) { init_scr(); scr_printf("\\n\\n  (depois do video) ATHENA: %s\\n", m); for (volatile int k = 0; k < 60000000; k++); return; } if (etapa_tela) { scr_printf("  ATHENA: %s\\n", m); for (volatile int k = 0; k < 30000000; k++); } FILE *f = fopen("etapas.txt", "a"); if (f) { fprintf(f, "%s\\n", m); fclose(f); } }\n' + s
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
s = s.replace("init_graphics();", "init_graphics(); etapa_tela = 0;", 1)
after("installExceptionHandlers();", "excecoes instaladas")
before("export_symbols();", "modulos do IOP carregados")
after("export_symbols();", "simbolos exportados")
after("fntInit();", "fontes iniciadas")
before("int jump_ret = setjmp", "vai rodar o main.js")
before("athena_error_screen(err_msg, dark_mode);", "script terminou ou deu erro")
s = s.replace('etapa("script terminou ou deu erro");', 'init_scr(); scr_printf("\\n\\n  FIM DO SCRIPT. erro = %s\\n", err_msg ? err_msg : "(nenhum)"); for (volatile int k = 0; k < 900000000; k++);', 1)
open(src, "w").write(s)
print("ok")

# EMULADOR: no Play! o ReferThreadStatus de uma thread que nao existe nao zera o stack_size,
# e o laco que lista as threads nunca termina. So para o emulador.
tm = os.path.join(sys.argv[1], "src", "taskman.c")
t = open(tm).read()
old = "    do {\n        \n        ReferThreadStatus(tasks_size, &info);"
assert old in t, "laco de threads nao encontrado"
t = t.replace(old, "    do {\n        info.stack_size = 0;\n        if (ReferThreadStatus(tasks_size, &info) < 0) break;", 1)
open(tm, "w").write(t)
print("taskman ajustado para o emulador")

# EMULADOR: sem resetar o IOP, o "host:" do Play! continua montado e o main.js e encontrado
m = os.path.join(sys.argv[1], "src", "main.c")
x = open(m).read()
assert "bool reset_iop = true;" in x
pass  # (teste anterior: sem reset do IOP tambem nao achou o main.js)
open(m, "w").write(x)
print("sem reset do IOP (emulador)")


# EMULADOR: o Play! nao acha arquivos; o script de teste vai embutido no proprio ELF
js = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "stress.js")).read()
lit = "".join("\\x%02x" % b for b in js.encode())
x = open(m).read()
x = x.replace("err_msg = run_script(default_script, false);", 'err_msg = run_script("' + lit + '", true);', 1)
open(m, "w").write(x)
print("script embutido:", len(js), "bytes")

# EMULADOR: o run_script ignorava isBuffer; avalia o texto embutido direto
ev = os.path.join(sys.argv[1], "src", "js_api", "ath_env.c")
e = open(ev).read()
old = "    int s = qjs_handle_file(ctx, script, NULL);"
assert old in e, "qjs_handle_file nao encontrado"
e = e.replace(old, '    int s = isBuffer ? qjs_eval_buf(ctx, script, strlen(script), "teste.js", JS_EVAL_TYPE_GLOBAL) : qjs_handle_file(ctx, script, NULL);', 1)
if "#include <string.h>" not in e: e = "#include <string.h>\n" + e
open(ev, "w").write(e)
print("run_script aceita texto embutido")
