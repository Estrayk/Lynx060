#!/usr/bin/env python3
"""mkicon.py icon.png Lynx060.info [preview.png | -drawer | -project tool]

-drawer: the icon of a drawer instead of a program.
-project: the icon of a document, opened with that tool.

Makes the program icon: 256 colours for AmigaOS 3.5 or better, and the classic
image in four colours for the rest. The selected one is a bit brighter."""
import struct, sys
from PIL import Image, ImageEnhance
src = Image.open(sys.argv[1]).convert('RGBA'); W, H = src.size
sel = ImageEnhance.Brightness(src.convert('RGB')).enhance(1.45).convert('RGBA'); sel.putalpha(src.split()[3])
imgs = [src, sel]; SOLID = 128
def coloured(a):
    q = a.convert('RGB').quantize(255, dither=0); p = q.getpalette()[:765]; n = max(q.tobytes()) + 1
    return bytes([170] * 3 + p[:3 * n]), bytes(0 if al < SOLID else v + 1 for v, al in zip(q.tobytes(), a.split()[3].tobytes()))
def planar(a):
    pl = [bytearray(), bytearray()]; g = a.convert('L').tobytes(); al = a.split()[3].tobytes(); row = (W + 15) // 16 * 2
    for y in range(H):
        bits = [0, 0]
        for x in range(W):
            l = g[y * W + x]; c = 0 if al[y * W + x] < SOLID else 1 if l < 62 else 3 if l < 130 else 2
            for k in (0, 1): bits[k] = bits[k] << 1 | (c >> k & 1)
        for k in (0, 1): pl[k] += (bits[k] << (row * 8 - W)).to_bytes(row, 'big')
    return bytes(pl[0] + pl[1])
o = struct.pack('>HH', 0xe310, 1) + struct.pack('>IhhhhHHHIIIiIHI', 0, 0, 0, W, H + 1, 6, 3, 1, 1, 1, 0, 0, 0, 0, 1)
drawer = '-drawer' in sys.argv; tool = sys.argv[4].encode('latin1') + b'\0' if '-project' in sys.argv else b''
o += struct.pack('>BBIIiiIII', 2 if drawer else 4 if tool else 3, 0, int(tool != b''), 0, -0x80000000, -0x80000000, int(drawer), 0, 0 if drawer else 8192 if tool else 65536)      # stack of the program
if drawer: o += struct.pack('>hhhhBBIIIIIIIhhHHHii', 80, 60, 340, 160, 255, 255, 0, 0x240027f, 0, 0, 0, 0, 0, 90, 40, 65535, 65535, 1, 0, 0)
for i in imgs: o += struct.pack('>hhhhhIBBI', 0, 0, W, H, 2, 1, 3, 0, 0) + planar(i)
if tool: o += struct.pack('>I', len(tool)) + tool
if drawer: o += struct.pack('>IH', 0, 0)         # what to show: the usual
def ch(n, b): return n + struct.pack('>I', len(b)) + b + (b'\0' if len(b) & 1 else b'')
c = [coloured(i) for i in imgs]
body = ch(b'FACE', struct.pack('>BBBBH', W - 1, H - 1, 0, 0, max(len(p) for p, _ in c) - 1))
for p, px in c: body += ch(b'IMAG', struct.pack('>BBBBBBHH', 0, len(p) // 3 - 1, 3, 0, 0, 8, len(px) - 1, len(p) - 1) + px + p)
o += b'FORM' + struct.pack('>I', len(body) + 4) + b'ICON' + body
open(sys.argv[2], 'wb').write(o)
if len(sys.argv) > 3 and not drawer and not tool:
    v = Image.new('RGB', (W * 10, H * 5), (170,) * 3)
    for k, i in enumerate(imgs): b = i.resize((W * 5, H * 5), 0); v.paste(b, (k * W * 5, 0), b.split()[3])
    v.save(sys.argv[3])
