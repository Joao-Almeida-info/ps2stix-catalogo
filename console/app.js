// PS2 Console - app (versao 0.2: teste da conexao)
// Este arquivo e atualizado pelo Claude no GitHub; o PS2 baixa sozinho ao abrir.

const pad = Pads.get();
try { Screen.setParam(Screen.DEPTH_TEST_ENABLE, false); } catch (e) {} // sem isso o Athena novo nao mostra desenhos 2D
let font;
try { font = new Font("default"); } catch (e) { font = new Font("fonts/Karla-Regular.ttf"); }

const info = {
    freeRam: System.getFreeMemory ? System.getFreeMemory() : null,
    ip: (Network.getConfig() || {}).ip || null
};
try { info.temp = System.getTemperature(); } catch (e) {}
remoteLog("info", "app 0.2 aberto", info);

let presses = 0;
while (true) {
    pad.update();
    Screen.clear(Color.new(10, 20, 60, 128));
    font.scale = 1.1;
    font.color = Color.new(255, 255, 255, 128);
    font.print(40, 60, "PS2 Console");
    font.scale = 0.75;
    font.color = Color.new(140, 180, 255, 128);
    font.print(40, 110, "Conexao com o Claude funcionando!");
    font.color = Color.new(128, 128, 128, 128);
    font.print(40, 150, "Versao do app: " + APP_VERSION);
    font.print(40, 176, "IP: " + (info.ip || "?"));
    font.print(40, 230, "X  manda um 'oi' pro Claude");
    font.print(40, 256, "SELECT  sair");
    if (presses) font.print(40, 300, "Mensagens enviadas: " + presses);
    if (pad.justPressed(Pads.CROSS)) { presses++; remoteLog("info", "oi do PS2 #" + presses); }
    if (pad.justPressed(Pads.SELECT)) System.exitToBrowser();
    Screen.flip();
}
