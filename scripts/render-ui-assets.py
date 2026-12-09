import numpy as np
from PIL import Image, ImageFilter
import pathlib
OUT = str(pathlib.Path(__file__).resolve().parent.parent / "source" / "ui") + "/"
L = np.array([-0.55, -0.65, 0.52]); L = L / np.linalg.norm(L)   # light from top left, in front
rng = np.random.default_rng(7)

def grid(n):
    y, x = np.mgrid[0:n, 0:n].astype(np.float64)
    x = (x + .5) / n * 2 - 1; y = (y + .5) / n * 2 - 1
    return x, y

def knob(size, name, ss=4):
    n = size * ss
    x, y = grid(n)
    r = np.hypot(x, y); th = np.arctan2(y, x)
    R = 0.86                     # knob radius inside the canvas (room for shadow)
    rr = r / R
    img = np.zeros((n, n, 4))
    # Knurled black skirt: ridges round the edge, lit as a cylinder.
    ridges = 0.5 + 0.5 * np.cos(th * 64)
    edge_lit = np.clip(0.5 - 0.5 * (np.cos(th) * L[0] + np.sin(th) * L[1]), 0, 1)
    skirt = 0.05 + 0.10 * ridges * (0.35 + edge_lit) + 0.10 * edge_lit**3
    skirt_rgb = np.stack([skirt * 1.0, skirt * 0.95, skirt * 0.88], -1)
    # Brass cap: lathe-turned (concentric) finish. The highlight is a pair of radial
    # wedges along the light direction, plus fine turning rings.
    cap_r = 0.80
    cr = np.clip(rr / cap_r, 0, 1)
    phi = np.arctan2(L[1], L[0])
    wedge = np.abs(np.cos(th - phi)) ** 9
    rings = 0.5 + 0.5 * np.sin(cr * 420 + rng.normal(0, .3, cr.shape).cumsum(1) * .02)
    grain = np.clip(rng.normal(0, 1, cr.shape), -2, 2)
    base = np.array([0.80, 0.63, 0.30])
    hi = np.array([1.0, 0.93, 0.70])
    lo = np.array([0.34, 0.24, 0.09])
    # dome: slight falloff to the rim, chamfer lit on the top-left edge
    dome = 1 - 0.35 * cr**4
    t = (0.36 + 0.66 * wedge * (0.55 + 0.45 * cr) + 0.06 * rings + 0.03 * grain) * dome
    cap = lo + (base - lo) * np.clip(t * 1.6, 0, 1)[..., None] + (hi - base) * np.clip(t * 1.6 - 1, 0, 1)[..., None]
    cap += (hi - cap) * (0.55 * wedge * np.exp(-((cr - 0.15) ** 2) / 0.05))[..., None] * 0.35
    chamfer = np.clip((cr - 0.93) / 0.07, 0, 1)
    rim_light = np.clip(-(np.cos(th) * L[0] + np.sin(th) * L[1]), -1, 1)
    cap = cap * (1 - chamfer[..., None]) + (np.where(rim_light[..., None] > 0, hi * (0.6 + 0.4 * rim_light[..., None]), lo * 0.8)) * chamfer[..., None]
    rgb = np.where((rr < cap_r)[..., None], cap, skirt_rgb)
    # outer bevel of the skirt
    bevel = np.clip((rr - 0.94) / 0.06, 0, 1)
    rgb = rgb * (1 - 0.6 * bevel[..., None])
    alpha = np.clip((1 - rr) * n * R / 2, 0, 1)
    img[..., :3] = rgb; img[..., 3] = alpha
    im = Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8), "RGBA")
    # soft contact shadow, down and right, away from the light
    sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
    a = (alpha * 255 * 0.75).astype(np.uint8)
    shadow = Image.fromarray(np.dstack([np.zeros_like(a)] * 3 + [a]), "RGBA").filter(ImageFilter.GaussianBlur(n * 0.035))
    sh.paste(shadow, (int(n * 0.035), int(n * 0.05)), shadow)
    sh.alpha_composite(im)
    sh.resize((size, size), Image.LANCZOS).save(OUT + name, optimize=True)

def tile(w, h, sigma):
    noise = rng.normal(0, 1, (h, w))
    f = np.fft.fft2(noise)
    ky = np.fft.fftfreq(h)[:, None]; kx = np.fft.fftfreq(w)[None, :]
    f *= np.exp(-(kx**2 + ky**2) * sigma)
    out = np.real(np.fft.ifft2(f)); out = (out - out.mean()) / out.std()
    return out

def enamel():
    s = 256
    mottle = tile(s, s, 900)
    fine = tile(s, s, 2)
    base = np.array([29, 58, 42]) / 255
    v = 1 + 0.045 * mottle + 0.03 * fine
    rgb = np.clip(base[None, None, :] * v[..., None], 0, 1)
    Image.fromarray((rgb * 255).astype(np.uint8)).save(OUT + "enamel.png", optimize=True)

def walnut():
    w, h = 128, 512
    y, x = np.mgrid[0:h, 0:w].astype(float)
    warp = tile(w, h, 20000) * 2.5 + tile(w, h, 400) * 0.6 + y * 0.012
    grain = np.sin((x + warp) * 2 * np.pi / 9)
    fine = tile(w, h, 1.5)
    figure = tile(w, h, 6000)
    t = 0.5 + 0.22 * grain + 0.10 * fine + 0.12 * figure
    dark = np.array([52, 26, 13]) / 255; light = np.array([128, 70, 38]) / 255
    rgb = dark + (light - dark) * np.clip(t, 0, 1)[..., None]
    Image.fromarray((rgb * 255).astype(np.uint8)).save(OUT + "walnut.png", optimize=True)

def screw(size=36, ss=4):
    n = size * ss
    x, y = grid(n)
    r = np.hypot(x, y) / 0.82
    shade = np.clip(0.55 - 0.45 * (x * L[0] + y * L[1]) * -1, 0, 1)
    base = np.array([0.78, 0.62, 0.30]); lo = np.array([0.35, 0.25, 0.10]); hi = np.array([1, .92, .68])
    rgb = lo + (base - lo) * shade[..., None] + (hi - base) * np.clip((shade - .8) * 4, 0, 1)[..., None]
    c, s = np.cos(0.6), np.sin(0.6)
    slot = np.abs(-s * x + c * y) < 0.09
    rgb = np.where(slot[..., None], np.array([0.09, 0.07, 0.04]), rgb)
    alpha = np.clip((1 - r) * n * 0.41, 0, 1)
    im = Image.fromarray((np.dstack([rgb, alpha]) * 255).astype(np.uint8), "RGBA")
    im.resize((size, size), Image.LANCZOS).save(OUT + "screw.png", optimize=True)

knob(144, "knob.png")
knob(256, "knob-large.png")
enamel(); walnut(); screw()
