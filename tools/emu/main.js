// Teste minimo do Athena no emulador: desenha um texto e um retangulo por 600 quadros
let font = null;
try { font = new Font("default"); } catch (e) {}
try { Screen.setParam(Screen.DEPTH_TEST_ENABLE, false); } catch (e) {}
let t = 0;
while (t < 3600) {
    Screen.clear(Color.new(10, 20, 60, 128));
    Draw.rect(40, 40, 200, 80, Color.new(255, 255, 255, 128));
    if (font) { font.color = Color.new(255, 255, 255, 128); font.print(40, 160, "ATHENA NO EMULADOR quadro " + t); }
    Screen.flip();
    t++;
}
