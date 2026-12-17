#!/usr/bin/env python3
# Usage: skin_face_clean.py SKIN.drs OUT.drs [TEXTURE_INDEX] [--lift 0.6] [--grain 0.55] [--warm 0.03]
# Cleans the face texture of a skin (DevJunior, 17.12.2026: "Leon parece sucio", next to a picture of the Remake's
# clean Leon): the dark blotches of the skin (dirt, stubble shadow, baked grime) lifted toward the skin's own tone around
# them, the fine grain (pores, stubble dots) softened, a little warmth back into the pale tone. Only where the texel is
# skin: brows, lashes, eyes, lips and the painted hair (far from the skin's median colour) stay as they are.
# Skins and mod files never go into the repository.
import sys, struct, argparse
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import numpy as np, uhd_skin_convert as U, skin_graft as G
from PIL import Image, ImageFilter
from pathlib import Path

ap = argparse.ArgumentParser()
ap.add_argument('skin'); ap.add_argument('out'); ap.add_argument('idx', nargs='?', type=int, default=5)
ap.add_argument('--lift', type=float, default=0.85, help='how much of a dark blotch is lifted (0..1)')
ap.add_argument('--grain', type=float, default=0.4, help='how much of the fine grain stays (0..1)')
ap.add_argument('--marks', type=float, default=0.8, help='how much of a thin dark mark is filled (0..1)')
ap.add_argument('--warm', type=float, default=0.03, help='red up, blue down by this share')
a = ap.parse_args()

arc = U.Archive(open(a.skin, 'rb').read(), '>'); ents = [arc.entry(i) for i in range(len(arc.offsets))]
imgs = G.tpl_images(ents[3]); hdr, data = imgs[a.idx]; h, w, f = struct.unpack_from('>HHI', hdr)
img = np.asarray(U.decode_gx(h, w, f, data)).astype(np.float64)[:, :, :3]
k = w / 1024.0

def blur(x, r):
    if x.ndim == 2:
        return np.asarray(Image.fromarray(np.clip(x, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r))).astype(np.float64)
    return np.stack([blur(x[:, :, c], r) for c in range(3)], 2)

# thin dark marks (drips, scratches, stubble dots): a closing (largest, then smallest of 9 texels) fills what is
# narrower than it; taken where it is clearly brighter than the texel
def closing(x, n):
    ch = [Image.fromarray(np.clip(x[:, :, c], 0, 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(n)).filter(
        ImageFilter.MinFilter(n)) for c in range(3)]
    return np.stack([np.asarray(c).astype(np.float64) for c in ch], 2)
raw = img
closed = closing(img, 2 * int(4 * k) + 1)
dl = (closed - img) @ [0.299, 0.587, 0.114]
fill = np.clip((dl - 6) / 14, 0, 1) * a.marks
img = img * (1 - fill[:, :, None]) + closed * fill[:, :, None]
lum = img @ [0.299, 0.587, 0.114]
# the skin: near the median colour of the texture's bright half (the face's skin), in chroma and not much darker
sel = lum > np.percentile(lum, 40)
med = np.median(img[sel], 0)
chroma = img / np.maximum(lum, 1)[:, :, None]
cmed = med / max(med @ [0.299, 0.587, 0.114], 1)
cd = np.abs(chroma - cmed).sum(2)
skin = np.clip(1 - (cd - 0.12) / 0.15, 0, 1) * np.clip((lum - 0.30 * med.mean()) / (0.25 * med.mean()), 0, 1)
skin = np.asarray(Image.fromarray((skin * 255).astype(np.uint8)).filter(ImageFilter.MinFilter(5)).filter(
    ImageFilter.GaussianBlur(4 * k))).astype(np.float64) / 255

low = blur(img, 10 * k); high = img - low
big = blur(img, 40 * k)
llow, lbig = low @ [0.299, 0.587, 0.114], big @ [0.299, 0.587, 0.114]
gain = np.where(llow < lbig, 1 + a.lift * (lbig / np.maximum(llow, 1) - 1), 1.0)  # dark blotches only
low2 = low * np.clip(gain, 1, 1.6)[:, :, None]
res = low2 + high * a.grain
res = res * [1 + a.warm, 1.0, 1 - a.warm]
out = raw * (1 - skin[:, :, None]) + res * skin[:, :, None]
out = np.clip(out, 0, 255)
Image.fromarray(out.astype(np.uint8)).save(Path(a.out).with_suffix('.png'))
imgs[a.idx] = G.encode_image(Image.fromarray(out.astype(np.uint8)).convert('RGBA'), hdr)
ents[3] = G.build_tpl(imgs)
body = U.build_body(ents, arc.types); Path(a.out).write_bytes(U.build_archive(arc, body))
print(a.out, 'skin share %.0f%%, lifted %.0f%% of it' % (100 * (skin > 0.5).mean(), 100 * ((gain > 1.05) & (skin > 0.5)).mean() / max((skin > 0.5).mean(), 1e-9)))
