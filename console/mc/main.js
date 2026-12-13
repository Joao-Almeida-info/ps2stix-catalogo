// PS2 Console - lancador do memory card
// O FreeMcBoot nao consegue ler o pendrive na hora do boot, entao ele abre este
// lancador do memory card, que liga o pendrive e abre o PS2 Console de la.
(function () {
    try { Screen.setParam(Screen.DEPTH_TEST_ENABLE, false); } catch (e) {}
    const f = new Font("default");
    f.scale = 0.8;
    function show(lines) {
        Screen.clear(Color.new(8, 12, 28, 128));
        f.color = Color.new(90, 160, 255, 128);
        f.print(24, 20, "PS2 Console");
        f.color = Color.new(128, 128, 128, 128);
        lines.forEach((l, i) => f.print(24, 64 + i * 28, l));
        Screen.flip();
    }
    function has(p) {
        try { if (std.exists) return std.exists(p); } catch (e) {}
        try { const h = std.open(p, "r"); if (h) { h.close(); return true; } } catch (e) {}
        return false;
    }
    const APP = "mass0:/APPS/PS2Console/";
    function waitUsb() {
        try { IOP.loadModule("usbmass_bd"); } catch (e) {}
        for (let i = 0; i < 80; i++) {          // ate 8 segundos
            show(["Ligando o pendrive" + ".".repeat(1 + (i % 3))]);
            if (has(APP + "main.js")) return true;
            try { os.sleep(100); } catch (e) {}
        }
        return false;
    }
    while (true) {
        if (waitUsb()) {
            try { os.chdir(APP); } catch (e) {}
            std.loadScript(APP + "main.js");
            return;
        }
        const pad = Pads.get();
        while (true) {
            pad.update();
            show(["Pendrive nao encontrado.", "Confira se ele esta na porta USB.", "", "X  tentar de novo", "O  abrir o OPL"]);
            if (pad.justPressed(Pads.CROSS)) break;
            if (pad.justPressed(Pads.CIRCLE)) {
                for (const p of ["mc0:/BOOT/BOOT.ELF", "mc0:/BOOT/BOOT2.ELF"]) { try { System.loadELF(p); } catch (e) {} }
            }
        }
    }
})();
