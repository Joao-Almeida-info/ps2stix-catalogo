// PS2 Console - app 0.5 (usa a fonte do iniciador)
// Atualizado pelo Claude no GitHub; o PS2 baixa sozinho ao abrir.

try { Screen.setParam(Screen.DEPTH_TEST_ENABLE, false); } catch (e) {}
const pad = Pads.get();
// criar uma fonte nova depois da rede trava o Athena: reaproveita a do iniciador
const ui = globalThis.UI_FONT || new Font("default");
ui.scale = 0.8;
ui.color = Color.new(128, 128, 128, 128);

remoteLog("info", "0.5: inicio");

// passo 1: um quadro simples, sem mudar escala
Screen.clear(Color.new(10, 20, 60, 128));
ui.print(40, 60, "PS2 Console 0.5");
Screen.flip();
remoteLog("info", "0.5: quadro 1 ok");

// passo 2: mudando a escala
Screen.clear(Color.new(10, 20, 60, 128));
ui.scale = 0.75;
ui.print(40, 60, "PS2 Console 0.5 - escala");
Screen.flip();
remoteLog("info", "0.5: escala ok");

// passo 3: 120 quadros seguidos (2 segundos), sem rede no meio
for (let i = 0; i < 120; i++) {
    Screen.clear(Color.new(10, 20, 60, 128));
    ui.print(40, 60, "Conexao com o Claude funcionando!");
    ui.print(40, 100, "Testando a tela... " + i);
    Screen.flip();
}
remoteLog("info", "0.5: 120 quadros ok");

let presses = 0;
let pending = false;
while (true) {
    pad.update();
    Screen.clear(Color.new(10, 20, 60, 128));
    ui.print(40, 60, "Conexao com o Claude funcionando!");
    ui.print(40, 110, "Versao do app: 0.5");
    ui.print(40, 160, "X  manda um 'oi' pro Claude");
    ui.print(40, 190, "SELECT  sair");
    if (presses) ui.print(40, 240, "Mensagens enviadas: " + presses);
    Screen.flip();
    // envia fora do desenho: so depois do flip
    if (pending) { pending = false; remoteLog("info", "oi do PS2 #" + presses); }
    if (pad.justPressed(Pads.CROSS)) { presses++; pending = true; }
    if (pad.justPressed(Pads.SELECT)) System.exitToBrowser();
}
