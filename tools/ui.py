# Paints the menu's brushes, in a container (numpy, pillow, scipy): docker build -t afterlight/look:1 tools/look, then
# docker run --rm -v "<project>:/w" -w /w afterlight/look:1 python3 tools/ui.py Content/Interface/Brushes
# All white on transparent: the menu tints them. An ink stroke laid by a dry brush, an engraved rule with a diamond,
# a diamond for slider handles and bullets, and a wash of ink with ragged edges.
import sys, os
import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, zoom

OUT = sys.argv[1] if len(sys.argv) > 1 else 'Content/Interface/Brushes'
os.makedirs(OUT, exist_ok=True)
rng = np.random.default_rng(1737)


def fbm(h, w, scale, octaves=5):
    """Smooth noise in 0..1, features about `scale` pixels wide."""
    out = np.zeros((h, w))
    amp, total = 1.0, 0.0
    for o in range(octaves):
        s = max(2, int(scale / 2 ** o))
        g = rng.random((h // s + 3, w // s + 3))
        z = zoom(g, (s, s), order=3)[:h, :w]
        out += amp * z
        total += amp
        amp *= .5
    out /= total
    return (out - out.min()) / (out.max() - out.min())


def save(name, alpha):
    a = (np.clip(alpha, 0, 1) * 255).astype(np.uint8)
    rgba = np.dstack([np.full_like(a, 255)] * 3 + [a])
    Image.fromarray(rgba, 'RGBA').save(os.path.join(OUT, name))
    print(name, a.shape[1], 'x', a.shape[0])


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


# A dry-brush stroke: wide in the middle, tapering, its bristles leaving streaks and the ends breaking up.
W, H = 1024, 160
x = np.linspace(0, 1, W)[None, :]
y = np.linspace(-1, 1, H)[:, None]
wobble = (fbm(1, W, 300)[0] - .5) * .25
centre = wobble[None, :]
half = (.55 + .25 * fbm(1, W, 120)[0])[None, :] * smooth(0, .09, x) * smooth(1, .8, x) ** .6
edge = (fbm(H, W, 6) - .5) * .18
body = smooth(0, .12, half + edge - np.abs(y - centre))
streaks = fbm(H, W * 1, 3)
streaks = zoom(fbm(H, 64, 3), (1, W / 64), order=1)[:H, :W]
dry = smooth(.25, .6, streaks + .55 * x - .15 + .3 * (1 - smooth(0, .2, x)))
stroke = body * (.55 + .45 * dry) * (.75 + .25 * fbm(H, W, 40))
stroke = gaussian_filter(stroke, .7)
save('stroke.png', stroke / stroke.max())

# An engraved rule: a hairline thinning to nothing at both ends, a diamond in the middle between two dots.
W, H = 1024, 48
img = np.zeros((H, W))
yy, xx = np.mgrid[0:H, 0:W]
cx, cy = W / 2, H / 2
line = np.exp(-((yy - cy) / .9) ** 2) * smooth(0, .42, np.minimum(xx, W - xx) / W) * (np.abs(xx - cx) > 34)
diamond = smooth(1.5, 0, np.abs(xx - cx) / 1.0 + np.abs(yy - cy) * 1.6 - 15)
hollow = smooth(0, 1.5, np.abs(xx - cx) / 1.0 + np.abs(yy - cy) * 1.6 - 9)
dots = sum(smooth(3.2, 2.2, np.hypot(xx - (cx + s * 27), yy - cy)) for s in (-1, 1))
img = np.maximum.reduce([line, diamond * hollow, dots])
save('rule.png', gaussian_filter(img, .5))

# A diamond, for slider handles and the marker of what is chosen.
S = 64
yy, xx = np.mgrid[0:S, 0:S]
d = np.abs(xx - S / 2 + .5) + np.abs(yy - S / 2 + .5)
save('diamond.png', smooth(S * .42, S * .38, d))

# A wash of ink: dense in the middle, ragged and thin where it ran out.
S = 512
yy, xx = np.mgrid[0:S, 0:S] / S - .5
r = np.hypot(xx * 1.0, yy * 1.35)
rag = (fbm(S, S, 60) - .5) * .16 + (fbm(S, S, 12) - .5) * .05
wash = smooth(.5, .28, r + rag) * (.82 + .18 * fbm(S, S, 30))
save('wash.png', gaussian_filter(wash, 1.2))
