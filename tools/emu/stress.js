// Estresse da fila de texturas (o defeito da tela azul): muitas letras diferentes,
// tamanhos e cores mudando a cada quadro, como trocar de aba no PS2 Console.
// sem try: se a fonte falhar, o erro aparece na tela final do emulador
let font = new Font("default");
try { Screen.setParam(Screen.DEPTH_TEST_ENABLE, false); } catch (e) {}
const ABC = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789!?.,:;()[]{}<>+-*/=_";
let t = 0;
while (true) {
    Screen.clear(Color.new(10 + (t % 40), 20, 60, 128));
    for (let i = 0; i < 12; i++) Draw.rect(20 + i * 50, 30 + (t * 3 + i * 17) % 300, 40, 40, Color.new((i * 40) % 255, 128, 200, 100));
    if (font) {
        for (let k = 0; k < 14; k++) {
            font.scale = 0.5 + ((t + k) % 6) * 0.15;
            font.color = Color.new(255, 255, 255, 128);
            let s = ""; for (let j = 0; j < 24; j++) s += ABC[(t * 7 + k * 13 + j * 5) % ABC.length];
            font.print(20, 20 + k * 28, "quadro " + t + " " + s);
        }
    }
    Screen.flip();
    t++;
}
