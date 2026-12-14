#!/usr/bin/env python3
"""Gera um atlas de fonte (alpha 8 bits) em C para o PS2 Console nativo.
Uso: bake_font.py fonte.ttf tamanho nome saida.h
Caracteres: ASCII 32..126. O atlas tem largura 512 e altura potencia de 2."""
import sys
from PIL import Image, ImageDraw, ImageFont

ttf, size, name, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
font = ImageFont.truetype(ttf, size)
asc, desc = font.getmetrics()
W = 512
x = y = 1
rowh = asc + desc + 2
glyphs = []
for c in range(32, 127):
    ch = chr(c)
    l, t, r, b = font.getbbox(ch)
    w = max(1, r - l)
    adv = round(font.getlength(ch))
    if x + w + 2 > W:
        x = 1; y += rowh
    glyphs.append((c, x, y, w, rowh - 2, l, adv))
    x += w + 2
H = 1
while H < y + rowh: H *= 2
img = Image.new("L", (W, H), 0)
d = ImageDraw.Draw(img)
for c, gx, gy, w, h, l, adv in glyphs:
    d.text((gx - l, gy), chr(c), font=font, fill=255)
data = img.tobytes()
with open(out, "w") as f:
    f.write("// gerado por tools/bake_font.py (Quicksand, licenca OFL)\n")
    f.write("#define %s_W %d\n#define %s_H %d\n#define %s_LINE %d\n" % (name.upper(), W, name.upper(), H, name.upper(), rowh - 2))
    f.write("static const unsigned char %s_alpha[%d] = {" % (name, len(data)))
    for i, v in enumerate(data):
        if i % 32 == 0: f.write("\n")
        f.write("%d," % v)
    f.write("};\n")
    f.write("// x, y, w, h, avanco, deslocamento\nstatic const short %s_glyph[95][6] = {\n" % name)
    for c, gx, gy, w, h, l, adv in glyphs:
        f.write("{%d,%d,%d,%d,%d,%d},\n" % (gx, gy, w, h, adv, l))
    f.write("};\n")
print(name, W, H, "linha", rowh - 2)
