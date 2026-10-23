#!/usr/bin/env python3
"""Draws the OpenMware application icon (original artwork) and writes every platform's files.

The artwork is an "M" made of two mountain peaks at blue hour, lit from the left, with a pink moon rising in the notch
between them and a few stars above. Everything is generated as SVG here and rasterised with rsvg-convert
(brew install librsvg); .icns needs iconutil (macOS).

Outputs (paths relative to launcher/):
  icons/*.svg                                     the generated masters (iOS, macOS, dark, tinted, Android layers)
  icon-512.png                                    macOS-shaped preview (README, Linux package)
  qt/resources/icon.{png,ico}                     Windows / Linux launcher: window icon and the .exe icon
  apple/Resources/Assets.xcassets/AppIcon...      iOS full-bleed 1024 px (light / dark / tinted) and the macOS sizes
  android/app/src/main/res/mipmap-*               Android adaptive icon layers + monochrome (minSdk 26, no legacy PNGs)

usage: python3 launcher/make_icons.py"""
import json, os, shutil, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
N = 1024

# palette -------------------------------------------------------------------------------------------------------------
BG = [("0", "#121a4a"), ("0.55", "#2f3a8e"), ("1", "#6a63c9")]          # blue hour, darker at the top
HORIZON = "#ff9fc0"                                                      # the glow along the foot of the mountains
MOON = "#ffc9de"
LIT = [("0", "#ffffff"), ("1", "#e6e4ff")]                               # sunward faces
SHADE = [("0", "#bdb9f2"), ("1", "#8f8ad8")]                             # faces turned away

# geometry: the M, its two shaded faces and the moon, on the 1024 grid ----------------------------------------------------
BASE = 760
M = [(196, BASE), (362, 292), (512, 556), (662, 292), (828, BASE)]   # the outline (single-colour variants)
# Each peak is a triangle with a lit and a shaded face; the right one stands in front, so the notch is where they cross.
PEAKS = [((196, BASE), (362, 292), (628, BASE), (432, BASE)),          # left, apex, right, foot of the ridge
         ((396, BASE), (662, 292), (828, BASE), (722, BASE))]
SHADED = [[apex, right, foot] for left, apex, right, foot in PEAKS]
MOON_C, MOON_R = (512, 428), 74
STARS = [(250, 214, 7, .9), (330, 150, 4.5, .6), (452, 196, 5, .75), (600, 138, 4, .55), (760, 206, 6.5, .8),
         (842, 300, 4, .5), (170, 330, 4, .45)]


def poly(pts):
    return "M" + " L".join(f"{x},{y}" for x, y in pts) + " Z"


def stops(spec):
    return "".join(f'<stop offset="{o}" stop-color="{c}"/>' for o, c in spec)


def squircle(x0, y0, size, r):
    """Rounded square with continuous (curvature-matched) corners, the outline of Apple app icons."""
    x1, y1 = x0 + size, y0 + size
    a, b, c, d, e, f = 1.52866483 * r, 1.08849299 * r, 0.86840701 * r, 0.63149399 * r, 0.37282401 * r, 0.16905201 * r
    g, h = 0.07491100 * r, 0.02044300 * r

    def corner(px, py, sx, sy, horizontal_first):
        pts = [(a, 0), (b, 0), (c, h), (d, g), (e, f), (f, e), (g, d), (h, c), (0, b), (0, a)]
        if not horizontal_first:
            pts = [(v, u) for u, v in pts]
        return [(px + sx * u, py + sy * v) for u, v in pts]

    segs = []
    for px, py, sx, sy, hf in ((x1, y0, -1, 1, True), (x1, y1, -1, -1, False), (x0, y1, 1, -1, True), (x0, y0, 1, 1, False)):
        q = corner(px, py, sx, sy, hf)
        segs.append((q[0], [q[1:4], q[4:7], q[7:10]]))
    out = f"M{segs[-1][1][-1][-1][0]:.2f},{segs[-1][1][-1][-1][1]:.2f}"
    for start, curves in segs:
        out += f" L{start[0]:.2f},{start[1]:.2f}"
        for c1, c2, end in curves:
            out += f" C{c1[0]:.2f},{c1[1]:.2f} {c2[0]:.2f},{c2[1]:.2f} {end[0]:.2f},{end[1]:.2f}"
    return out + " Z"


def defs():
    return f"""
    <linearGradient id="bg" x1="0" y1="0" x2="0.25" y2="1">{stops(BG)}</linearGradient>
    <radialGradient id="horizon" cx="512" cy="{BASE}" r="520" gradientUnits="userSpaceOnUse"
        gradientTransform="translate(0,{BASE}) scale(1,.45) translate(0,-{BASE})">
      <stop offset="0" stop-color="{HORIZON}" stop-opacity=".55"/><stop offset="1" stop-color="{HORIZON}" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="glow" cx="{MOON_C[0]}" cy="{MOON_C[1]}" r="{MOON_R * 2.6}" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="{MOON}" stop-opacity=".7"/><stop offset=".4" stop-color="{MOON}" stop-opacity=".22"/>
      <stop offset="1" stop-color="{MOON}" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="moon" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff1f6"/>
      <stop offset="1" stop-color="{MOON}"/></linearGradient>
    <linearGradient id="lit" x1="0" y1="292" x2="0" y2="{BASE}" gradientUnits="userSpaceOnUse">{stops(LIT)}</linearGradient>
    <linearGradient id="shade" x1="0" y1="292" x2="0" y2="{BASE}" gradientUnits="userSpaceOnUse">{stops(SHADE)}</linearGradient>
    <clipPath id="ground"><rect width="{N}" height="{BASE + 7}"/></clipPath>
    <filter id="shadow" x="-20%" y="-20%" width="140%" height="150%">
      <feGaussianBlur in="SourceAlpha" stdDeviation="20"/><feOffset dy="18" result="b"/>
      <feFlood flood-color="#0a0f33" flood-opacity=".45"/><feComposite in2="b" operator="in"/>
      <feMerge><feMergeNode/><feMergeNode in="SourceGraphic"/></feMerge>
    </filter>"""


def background():
    return f'<rect width="{N}" height="{N}" fill="url(#bg)"/><rect width="{N}" height="{N}" fill="url(#horizon)"/>'


def artwork(scale=1.0, stars=True):
    """The stars, the moon and the M, scaled about the centre (Android draws it smaller, inside the safe zone)."""
    star = "".join(f'<circle cx="{x}" cy="{y}" r="{r}" fill="#fff" opacity="{o}"/>' for x, y, r, o in STARS) if stars else ""
    peaks = "".join(f'''<g filter="url(#shadow)">
      <path d="{poly([left, apex, right])}" fill="url(#lit)" stroke="url(#lit)" stroke-width="14" stroke-linejoin="round"/>
      <path d="{poly([apex, right, foot])}" fill="url(#shade)" stroke="url(#shade)" stroke-width="14" stroke-linejoin="round"
          clip-path="url(#ground)"/></g>''' for left, apex, right, foot in PEAKS)
    return f"""
  <g transform="translate(512,512) scale({scale}) translate(-512,-512)">
    {star}
    <circle cx="{MOON_C[0]}" cy="{MOON_C[1]}" r="{MOON_R * 2.6}" fill="url(#glow)"/>
    <circle cx="{MOON_C[0]}" cy="{MOON_C[1]}" r="{MOON_R}" fill="url(#moon)"/>
    {peaks}
  </g>"""


def mono(scale=1.0, color="#fff"):
    """One colour, the shading as coverage: a mask painted like the artwork (lit faces opaque, shaded ones half)."""
    peaks = "".join(f'''<path d="{poly([left, apex, right])}" fill="#fff" stroke="#fff" stroke-width="14" stroke-linejoin="round"/>
      <path d="{poly([apex, right, foot])}" fill="#7a7a7a" stroke="#7a7a7a" stroke-width="14" stroke-linejoin="round"
          clip-path="url(#ground)"/>''' for left, apex, right, foot in PEAKS)
    return f"""<defs><clipPath id="ground"><rect width="{N}" height="{BASE + 7}"/></clipPath>
    <mask id="shape" maskUnits="userSpaceOnUse" x="0" y="0" width="{N}" height="{N}">
      <circle cx="{MOON_C[0]}" cy="{MOON_C[1]}" r="{MOON_R}" fill="#c8c8c8"/>{peaks}</mask></defs>
  <g transform="translate(512,512) scale({scale}) translate(-512,-512)">
    <rect width="{N}" height="{N}" fill="{color}" mask="url(#shape)"/>
  </g>"""


def svg(body, size=N):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" viewBox="0 0 {N} {N}">{body}</svg>\n'


def icon_square():
    """iOS: full bleed, opaque; the system applies the mask."""
    return svg(f"<defs>{defs()}</defs>{background()}{artwork()}")


def icon_dark():
    """iOS dark appearance: the artwork on a transparent canvas (the system supplies the dark backdrop)."""
    return svg(f"<defs>{defs()}</defs>{artwork()}")


def icon_tinted():
    """iOS tinted appearance: a grayscale image the system colours."""
    return svg(mono())


def icon_macos():
    """macOS (and the desktop window icon): 824 px continuous-corner body on the 1024 grid, with the system shadow."""
    k = 824 / N
    return svg(f"""<defs>{defs()}
    <clipPath id="body"><path d="{squircle(100, 100, 824, 185)}"/></clipPath>
    <filter id="drop" x="-20%" y="-20%" width="140%" height="150%">
      <feGaussianBlur in="SourceAlpha" stdDeviation="14"/><feOffset dy="12" result="b"/>
      <feFlood flood-color="#000" flood-opacity=".32"/><feComposite in2="b" operator="in"/>
      <feMerge><feMergeNode/><feMergeNode in="SourceGraphic"/></feMerge></filter>
    <linearGradient id="rim" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#fff" stop-opacity=".28"/><stop offset=".5" stop-color="#fff" stop-opacity="0"/></linearGradient>
  </defs>
  <g filter="url(#drop)"><path d="{squircle(100, 100, 824, 185)}" fill="#000"/></g>
  <g clip-path="url(#body)">
    <g transform="translate(512,512) scale({k}) translate(-512,-512)">{background()}{artwork()}</g>
  </g>
  <path d="{squircle(101, 101, 822, 184)}" fill="none" stroke="url(#rim)" stroke-width="2"/>""")


# Android adaptive icon: 108 dp layers, only the centre 66 dp circle is guaranteed visible --------------------------------
ANDROID_SCALE = 0.72


def android_background():
    return svg(f"<defs>{defs()}</defs>{background()}")


def android_foreground():
    return svg(f"<defs>{defs()}</defs>{artwork(ANDROID_SCALE, stars=False)}")


def android_monochrome():
    return svg(mono(ANDROID_SCALE, "#000"))


# raster helpers ------------------------------------------------------------------------------------------------------
def render(svg_path, png_path, size, opaque=False):
    args = ["rsvg-convert", "-w", str(size), "-h", str(size), "-o", png_path]
    if opaque:
        args[1:1] = ["-b", BG[0][1]]
    subprocess.run(args + [svg_path], check=True)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "w").write(text)


def write_ico(svg_path, ico_path, tmp):
    sizes = (16, 24, 32, 48, 64, 128, 256)
    blobs = []
    for s in sizes:
        p = os.path.join(tmp, f"ico{s}.png")
        render(svg_path, p, s)
        blobs.append(open(p, "rb").read())
    hdr = struct.pack("<HHH", 0, 1, len(sizes))
    off = 6 + 16 * len(sizes)
    dirs = b""
    for s, b in zip(sizes, blobs):
        dirs += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(b), off)
        off += len(b)
    open(ico_path, "wb").write(hdr + dirs + b"".join(blobs))


def main():
    if not shutil.which("rsvg-convert"):
        sys.exit("make_icons.py: rsvg-convert not found (brew install librsvg)")
    svgdir = os.path.join(HERE, "icons")
    masters = {
        "OpenMware.svg": icon_square(), "OpenMware-macOS.svg": icon_macos(), "OpenMware-dark.svg": icon_dark(),
        "OpenMware-tinted.svg": icon_tinted(), "android-background.svg": android_background(),
        "android-foreground.svg": android_foreground(), "android-monochrome.svg": android_monochrome(),
    }
    for name, text in masters.items():
        write(os.path.join(svgdir, name), text)
    S = lambda n: os.path.join(svgdir, n)

    # desktop (Qt launcher on Windows / Linux, README, Linux package)
    render(S("OpenMware-macOS.svg"), os.path.join(HERE, "icon-512.png"), 512)
    qt = os.path.join(HERE, "qt/resources")
    render(S("OpenMware-macOS.svg"), os.path.join(qt, "icon.png"), 512)
    with tempfile.TemporaryDirectory() as tmp:
        write_ico(S("OpenMware-macOS.svg"), os.path.join(qt, "icon.ico"), tmp)

    # Apple: one asset catalog for both apps (iOS takes the full-bleed 1024 px, macOS the shaped sizes)
    cat = os.path.join(HERE, "apple/Resources/Assets.xcassets/AppIcon.appiconset")
    for f in os.listdir(cat):
        if f.endswith(".png"):
            os.remove(os.path.join(cat, f))
    render(S("OpenMware.svg"), os.path.join(cat, "icon_1024.png"), 1024, opaque=True)
    render(S("OpenMware-dark.svg"), os.path.join(cat, "icon_1024_dark.png"), 1024)
    render(S("OpenMware-tinted.svg"), os.path.join(cat, "icon_1024_tinted.png"), 1024)
    images = [
        {"filename": "icon_1024.png", "idiom": "universal", "platform": "ios", "size": "1024x1024"},
        {"appearances": [{"appearance": "luminosity", "value": "dark"}],
         "filename": "icon_1024_dark.png", "idiom": "universal", "platform": "ios", "size": "1024x1024"},
        {"appearances": [{"appearance": "luminosity", "value": "tinted"}],
         "filename": "icon_1024_tinted.png", "idiom": "universal", "platform": "ios", "size": "1024x1024"},
    ]
    for base in (16, 32, 128, 256, 512):
        for scale in (1, 2):
            name = f"mac_{base}@{scale}x.png"
            render(S("OpenMware-macOS.svg"), os.path.join(cat, name), base * scale)
            images.append({"filename": name, "idiom": "mac", "scale": f"{scale}x", "size": f"{base}x{base}"})
    write(os.path.join(cat, "Contents.json"),
          json.dumps({"images": images, "info": {"author": "xcode", "version": 1}}, indent=2) + "\n")

    # Android
    res = os.path.join(HERE, "android/app/src/main/res")
    for dpi, k in (("mdpi", 1), ("hdpi", 1.5), ("xhdpi", 2), ("xxhdpi", 3), ("xxxhdpi", 4)):
        d = os.path.join(res, f"mipmap-{dpi}")
        os.makedirs(d, exist_ok=True)
        layer = round(108 * k)
        render(S("android-background.svg"), os.path.join(d, "ic_launcher_background.png"), layer, opaque=True)
        render(S("android-foreground.svg"), os.path.join(d, "ic_launcher_foreground.png"), layer)
        render(S("android-monochrome.svg"), os.path.join(d, "ic_launcher_monochrome.png"), layer)
    write(os.path.join(res, "mipmap-anydpi-v26/ic_launcher.xml"), """<?xml version="1.0" encoding="utf-8"?>
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@mipmap/ic_launcher_background"/>
    <foreground android:drawable="@mipmap/ic_launcher_foreground"/>
    <monochrome android:drawable="@mipmap/ic_launcher_monochrome"/>
</adaptive-icon>
""")


if __name__ == "__main__":
    main()
