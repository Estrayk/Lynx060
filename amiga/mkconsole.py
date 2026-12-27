#!/usr/bin/env python3
"""console.png -> Lynx060.console, the picture around the game in the mode "Console".

"LXC1", then words: width, height, x and y of the game (320 x 204), left, top, right
and bottom of the button OFF; 256 colours of red, green, blue, alpha; a byte per pixel."""
import os, struct, numpy as np
from PIL import Image, ImageDraw
here = os.path.dirname(os.path.abspath(__file__))
SCREEN = (602, 265, 1167, 646)          # the glass in console.png
OFF = (418, 416, 484, 512)
im = Image.open(here + '/console.png').convert('RGBA')
box = im.getchannel('A').point(lambda a: 255 * (a > 128)).getbbox()
k = 320 / (SCREEN[2] - SCREEN[0])
im = im.crop(box); W, H = round(im.width * k), round(im.height * k)
a = np.asarray(im).astype(float); al = a[:, :, 3:]
al = np.where(al >= 224, 255, np.where(al <= 16, 0, al))
pre = np.dstack([a[:, :, :3] * al / 255, al]).round().astype('uint8')   # no halo from what is not seen
s = np.dstack([np.asarray(Image.fromarray(pre[:, :, i]).resize((W, H), Image.LANCZOS)) for i in range(4)]).astype(float)
al = s[:, :, 3]; al = np.where(al >= 248, 255, np.where(al <= 8, 0, al))
rgb = np.where(al[:, :, None] > 0, s[:, :, :3] * 255 / np.maximum(al, 1)[:, :, None], 0).clip(0, 255)
x, y, x1, y1 = [round((v - box[i & 1]) * k) for i, v in enumerate(SCREEN)]
rgb[y:y1, x:x + 320] = 0
def means(v, n):                        # k-means, from a median cut
    q = Image.fromarray(v.round().astype('uint8')[None]).quantize(n, Image.Quantize.MEDIANCUT) if v.shape[1] == 3 else None
    c = np.array(q.getpalette()[:3 * n], float).reshape(-1, 3) if q else v[np.argsort(v[:, -1], kind='stable')[np.linspace(0, len(v) - 1, n).astype(int)]].copy()
    for _ in range(12):
        near = nearest(v, c)
        for j in range(len(c)):
            m = near == j
            if m.any(): c[j] = v[m].mean(0)
    return c.round()
def nearest(v, c):
    u, inv = np.unique(v.round().astype(int), axis=0, return_inverse=True)
    r = np.concatenate([((u[i:i + 4096, None] - c[None]) ** 2).sum(2).argmin(1) for i in range(0, len(u), 4096)])
    return r[inv.ravel()]
full = al == 255; part = (al > 0) & ~full
c1 = means(rgb[full], 215); v2 = np.concatenate([rgb[part], al[part][:, None]], 1); c2 = means(v2, 40)
pix = np.zeros((H, W), 'uint8')
pix[full] = 1 + nearest(rgb[full], c1); pix[part] = 216 + nearest(v2, c2)
pal = np.zeros((256, 4), 'uint8'); pal[1:1 + len(c1), :3] = c1; pal[1:1 + len(c1), 3] = 255; pal[216:216 + len(c2)] = c2
off = [round((v - box[i & 1]) * k) for i, v in enumerate(OFF)]
with open(here + '/Lynx060.console', 'wb') as f:
    f.write(b'LXC1' + struct.pack('>8H', W, H, x, y + (y1 - y - 204) // 2, *off) + pal.tobytes() + pix.tobytes())
print(W, H, x, y, y1, off, 'edge', part.sum(), 'error', np.abs(pal[pix][full][:, :3] - rgb[full]).mean())
