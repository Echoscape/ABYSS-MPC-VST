#!/usr/bin/env python3
"""build_skins.py - builds Abyss' MPC touch UI into ../skins/.

  F1 PERFORM  hand-made: tracked note, Sub 1 / Sub 2 / Fund / Sub Mix readouts, the four output-mode
              buttons (Stereo, Mono, Mono Lows, Sub Only) and an XY pad: X = Harmonics, Y = Sub Mix
  F2 MAIN     levels, shape, tone, Lo Boost, output
  F3 DETECT   detection range, envelope, gate, glide

Usage (after a native build so build/params.json exists):
    python3 skin/build_skins.py --sdk /path/to/mpc-plugin-builder-sdk
"""
import argparse
import math
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from skinlib import O, bounds, build, entry, image, label_text, label_value, tab, xypad  # noqa: E402

DEEP, CYAN, AQUA, WHITE = (2, 10, 24), (40, 220, 255), (0, 150, 190), (235, 250, 255)
MODES = ["STEREO", "MONO", "MONO LOWS", "SUB ONLY"]

PAGES = [
    ("MAIN", ["Sub 1 Oct", "Sub 2 Oct", "Fund", "Sub Mix", "Dry", "Shape", "Harmonics", "Tone",
              "Lo Boost", "Lo Freq", "Out Mode", "Mono Below", "Output"]),
    ("DETECT", ["Detect Low", "Detect High", "Attack", "Release", "Gate", "Glide", "Note"]),
]
FN = {"PERFORM": (0, 0), "MAIN": (1, 0), "DETECT": (2, 0)}
DYNAMIC = {"Note"}
QLINKS = ["Sub 1 Oct", "Sub 2 Oct", "Fund", "Sub Mix", "Dry", "Harmonics", "Shape", "Tone",
          "Detect Low", "Detect High", "Release", "Glide", "Lo Boost", "Lo Freq", "Out Mode", "Output"]
THEME = {"kit": "violet", "accent": "ff28dcff", "background": "ff020a18", "text": "ffebfaff", "muted": "ff7fa8bc"}


def radio(name, handle, on_img, off_img, button_id, count, x, y, w, h):
    data = O(("version", 2), ("onImage", on_img), ("offImage", off_img), ("buttonId", button_id), ("numButtonsInGroup", count),
             ("handleName", handle), ("gestureBehaviour", "Instant"))
    return entry(name, "Button", data, bounds(x, y, w, h))


def make_images(out):
    from PIL import Image, ImageDraw, ImageFilter, ImageFont

    def font(size):
        try:
            return ImageFont.load_default(size=size)
        except TypeError:
            return ImageFont.load_default()

    W, H = 1280, 628
    bg = Image.new("RGBA", (W, H), DEEP + (255,))
    px = bg.load()
    for y in range(H):
        t = y / H
        for x in range(W):
            px[x, y] = (int(2 + 6 * (1 - t)), int(14 + 34 * (1 - t)), int(30 + 60 * (1 - t)), 255)
    rays = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    rd = ImageDraw.Draw(rays)
    for k in range(7):                                    # light shafts from the surface
        x0 = 80 + k * 110
        rd.polygon([(x0, 0), (x0 + 40, 0), (x0 + 140, H), (x0 + 60, H)], fill=(120, 220, 255, 14))
    random.seed(4)
    for _ in range(70):                                   # bubbles
        x, y, r = random.randint(0, 740), random.randint(0, H), random.randint(1, 4)
        rd.ellipse((x - r, y - r, x + r, y + r), outline=(180, 240, 255, 70))
    bg.alpha_composite(rays.filter(ImageFilter.GaussianBlur(2)))
    d = ImageDraw.Draw(bg)
    for o, col in [(3, AQUA), (0, WHITE)]:
        d.text((22 + o, 8 + o), "ABYSS", fill=col + (255,), font=font(56))
    d.text((230, 36), "subharmonic generator  by ECHOSCAPE", fill=(150, 210, 230, 230), font=font(18))
    d.rounded_rectangle((16, 80, 732, 196), 18, fill=(4, 20, 40, 220), outline=CYAN + (150,), width=2)
    for i in range(4):
        x = 16 + i * 180
        d.rounded_rectangle((x, 212, x + 170, 312), 14, fill=(4, 22, 44, 220), outline=AQUA + (160,), width=2)
    bg.save(os.path.join(out, "perform_bg.png"))

    def pill(text, on):
        w, h = 170, 64
        im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        if on:
            glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
            ImageDraw.Draw(glow).rounded_rectangle((6, 6, w - 7, h - 7), 22, fill=CYAN + (170,))
            im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(6)))
        dd = ImageDraw.Draw(im)
        dd.rounded_rectangle((8, 8, w - 9, h - 9), 20, fill=(CYAN if on else (8, 34, 60)) + (255,), outline=(220, 250, 255, 230 if on else 90), width=3)
        dd.text((w // 2, h // 2), text, fill=(DEEP + (255,)) if on else (190, 230, 245, 230), font=font(20), anchor="mm")
        return im

    for m in MODES:
        slug = m.lower().replace(" ", "_")
        pill(m, True).save(os.path.join(out, "mode_%s_on.png" % slug))
        pill(m, False).save(os.path.join(out, "mode_%s_off.png" % slug))

    S = 500                                               # sonar XY field
    xy = Image.new("RGBA", (S, S), (2, 16, 32, 240))
    xd = ImageDraw.Draw(xy)
    for r in range(30, 360, 30):
        xd.ellipse((S / 2 - r, S - 20 - r, S / 2 + r, S - 20 + r), outline=(40, 220, 255, max(20, 150 - r // 3)), width=2)
    for i in range(1, 8):
        xd.line((i * S / 8, 0, i * S / 8, S), fill=(255, 255, 255, 14))
        xd.line((0, i * S / 8, S, i * S / 8), fill=(255, 255, 255, 14))
    xd.rounded_rectangle((1, 1, S - 2, S - 2), 26, outline=CYAN + (255,), width=4)
    f = font(20)
    xd.text((S - 14, S - 14), "GRIT (HARMONICS)  >", fill=CYAN, font=f, anchor="rs")
    xd.text((14, 14), "^  DEPTH (SUB MIX)", fill=WHITE, font=f, anchor="lt")
    xy.save(os.path.join(out, "xy_sonar.png"))
    dot = Image.new("RGBA", (60, 60), (0, 0, 0, 0))
    glow = Image.new("RGBA", (60, 60), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse((6, 6, 54, 54), fill=CYAN + (150,))
    dot.alpha_composite(glow.filter(ImageFilter.GaussianBlur(5)))
    dd = ImageDraw.Draw(dot)
    dd.ellipse((14, 14, 46, 46), outline=WHITE + (255,), width=4)
    dd.ellipse((24, 24, 36, 36), fill=CYAN + (255,))
    dot.save(os.path.join(out, "xy_dot.png"))


def perform(params):
    idx = {p["name"]: p["index"] for p in params}
    P = lambda n: "Parameter %d" % idx[n]
    comps = [image("bg", "perform_bg.png", 0, 0, 1280, 628),
             label_text("note cap", "TRACKING", 36, 88, 300, 28, 18, "ff7fa8bc"),
             label_value("note", P("Note"), 36, 116, 680, 72, 52, "ffffffff", "left verticallyCentred")]
    for i, (name, cap) in enumerate([("Sub 1 Oct", "SUB -1 OCT"), ("Sub 2 Oct", "SUB -2 OCT"), ("Fund", "FUNDAMENTAL"), ("Sub Mix", "SUB MIX")]):
        x = 16 + i * 180
        comps.append(label_text("cap %d" % i, cap, x + 14, 220, 150, 26, 15, "ff7fa8bc"))
        comps.append(label_value("val %d" % i, P(name), x + 14, 250, 150, 54, 30, "ffffffff", "left verticallyCentred"))
    comps.append(label_text("mode cap", "OUTPUT", 24, 326, 300, 28, 18, "ff7fa8bc"))
    for i, m in enumerate(MODES):
        slug = m.lower().replace(" ", "_")
        comps.append(radio("mode %d" % i, P("Out Mode"), "mode_%s_on.png" % slug, "mode_%s_off.png" % slug, i, 4, 16 + i * 180, 356, 170, 64))
    for i, (name, cap) in enumerate([("Detect Low", "DETECT LOW"), ("Detect High", "DETECT HIGH"), ("Lo Boost", "LO BOOST"), ("Output", "OUTPUT LEVEL")]):
        x = 16 + i * 180
        comps.append(label_text("c2 %d" % i, cap, x + 14, 440, 160, 26, 15, "ff7fa8bc"))
        comps.append(label_value("v2 %d" % i, P(name), x + 14, 466, 160, 44, 26, "ffebfaff", "left verticallyCentred"))
    comps.append(label_text("hint", "Q-Links 1-4: sub -1, sub -2, fundamental, sub mix", 24, 560, 700, 30, 16, "ff7fa8bc"))
    comps.append(image("xy field", "xy_sonar.png", 752, 66, 500, 500))
    comps.append(xypad("xy", P("Harmonics"), P("Sub Mix"), "xy_dot.png", 752, 66, 500, 500))
    comps.append(label_text("xy cap", "X  Harmonics      Y  Sub Mix", 752, 574, 500, 30, 18, "ffbfe8f5", "horizontallyCentred verticallyCentred"))
    return tab("PERFORM", comps, "ff020a18")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sdk", required=True, help="path to the MPC plugin builder SDK")
    ap.add_argument("--basic", action="store_true", help="skip the PERFORM page (fallback if the MPC rejects it)")
    ap.add_argument("--out", default=None, help="destination folder (default: skins/)")
    a = ap.parse_args()
    build(PROJECT, a.sdk, PAGES, FN, perform, QLINKS, make_images, DYNAMIC, THEME, a.out, a.basic, bipolar=("Lo Boost",))


if __name__ == "__main__":
    main()
