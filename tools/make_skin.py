#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make_skin.py - draws Noema's touch UI for the MPC into skins/ (and preview/*.png to look at).

    python3 tools/make_skin.py          (after a native build: reads build/params.json)

The look: a 2010s analogue polysynth's top panel. Dark grey metal between red wooden cheeks; black section bars
with grey legends; long faders over a scale of eleven lines (10, 5, 0), their black caps with two white marks;
square backlit switches (white, cream for EDIT, cyan for the chord and envelope keys); a column of wave lights
between the LFOs; a pale backlit LCD in a black frame, a data-entry knob with the navigation keys; striped silver
lettering over the panel. The maker's names and logos are not there: the name is NOEMA, with an emblem of its own.

Pages (function keys):
  F1 ARP · LFO · OSC        the panel's left half: ARP/SEQ, LFO 1, LFO 2 (the wave lights), OSC 1 & 2
  F2 POLY · VCF · ENV       the right half: POLY, VCF, VCA, HPF, ENVELOPES (VCA / VCF / MOD, CURVES)
  F3 PROGRAM, FX (F3 again) the LCD, DATA ENTRY and the program keys, VOLUME and PORTAMENTO; the four effects
  F4 EDIT OSC · LFO, EDIT VCF · POLY · ARP (F4 again): what the hardware's EDIT keys open
  F5 MOD 1-4, MOD 5-8 (F5 again): the modulation matrix
Q-Links: on the panel pages, the faders four at a time from the left; elsewhere each block of four.

The panel pages are written in the coordinates of the 2000 x 705 top view the panel follows (its left half and
its right half each fill a page, the faders taller). Needs Pillow. The JSON writer follows Felis's, Terrarium's
and Anvil's tools/make_skin.py (same author); the format: docs/ui-reference.md of the MPC Plugin SDK.
"""

import json
import math
import os
import random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "skins")
PREVIEW = os.path.join(ROOT, "preview")
SS = 2
W, H = 1280, 628
KNOB_FRAMES = 127

# colours (measured on the photograph)
METAL = (48, 48, 49)
METAL_TOP = (60, 60, 61)
BAR = (24, 24, 25)
LEGEND = (172, 178, 181)
SCALE = (128, 132, 135)
WOOD = (112, 36, 32)
LCD_BG = (232, 246, 246)
LCD_INK = (24, 30, 32)
WHITE_ON, WHITE_OFF = (250, 250, 248), (92, 92, 94)
CREAM_ON, CREAM_OFF = (255, 236, 168), (112, 102, 76)
CYAN_ON, CYAN_OFF = (172, 252, 252), (62, 98, 100)
AMBER = (255, 186, 70)
FOCUS = (255, 255, 255)

# ------------------------------------------------------------------------------------------------ the panel
# the two halves: photo x range -> page x; y is laid out per page (the faders taller)
LEFT = (55, 870)
RIGHT = (1278, 1945)
# y on the page for: the section bar, the "OSC 1 / OSC 2" rule, labels, the scale's 10 and 0, buttons' labels, buttons
Y_BAR0, Y_BAR1 = 62, 96
Y_SUB = 112
Y_LAB = 140
Y_TOP, Y_BOT = 186, 456
Y_BLAB, Y_BTN = 494, 530
Y_LEDS = 596

# faders: (parameter, photo x, label, scale "both"/"left"/"right"/None, special scale)
LEFT_FADERS = [("Arp Rate", 199, "RATE", "join", None), ("Arp Gate", 242, "GATE\nTIME", "right", None),
               ("LFO1 Rate", 301, "RATE", "left", None), ("LFO1 Delay", 345, "DELAY\nTIME", "right", None),
               ("LFO2 Rate", 446, "RATE", "left", None), ("LFO2 Delay", 489, "DELAY\nTIME", "right", None),
               ("OSC1 Pitch Mod", 549, "PITCH\nMOD", "left", None), ("OSC1 PWM", 592, "PWM", "right", None),
               ("OSC2 Pitch Mod", 652, "PITCH\nMOD", "left", None), ("OSC2 Tone Mod", 695, "TONE\nMOD", None, None),
               ("OSC2 Pitch", 738, "PITCH", None, None), ("OSC2 Level", 781, "LEVEL", "right", None),
               ("Noise Level", 841, "NOISE\nLEVEL", "both", None)]
RIGHT_FADERS = [("Unison Detune", 1312, "UNISON\nDETUNE", "both", None),
                ("VCF Freq", 1372, "FREQ", "left", None), ("VCF Res", 1415, "RES", "right", None),
                ("VCF Env", 1475, "ENV", "left", None), ("VCF LFO", 1518, "LFO", None, None), ("VCF Kybd", 1561, "KYBD", "right", None),
                ("VCA Level", 1621, "LEVEL", "both", ("+5", "0", "-5")), ("HPF Freq", 1681, "FREQ", "both", None),
                ("Env A", 1741, "A", "left", None), ("Env D", 1785, "D", None, None), ("Env S", 1827, "S", None, None),
                ("Env R", 1870, "R", "right", None)]
# sections: (photo x0, x1, title, sub-rules)
LEFT_SECTIONS = [(60, 124, "", []), (128, 270, "ARP / SEQ", []), (274, 394, "LFO 1", []), (397, 517, "LFO 2", []),
                 (521, 868, "OSC 1 & 2", [(530, 614, "OSC 1"), (632, 800, "OSC 2")])]
RIGHT_SECTIONS = [(1283, 1341, "POLY", []), (1345, 1590, "VCF", []), (1594, 1649, "VCA", []), (1653, 1710, "HPF", []),
                  (1714, 1942, "ENVELOPES", [])]
# switches: (parameter or None for a dark one, photo x, row ("top"/"mid"/"btn"), colour, label, k, n)
LEFT_BUTTONS = [("Chord", 156, "top", "cyan", "CHORD", 1, 1), ("Poly Chord", 156, "mid", "cyan", "POLY\nCHORD", 1, 1),
                ("Arp On", 156, "btn", "white", "ON/OFF", 1, 1), ("Hold", 199, "btn", "cyan", "TAP/HOLD", 1, 1),
                (None, 242, "btn", "cream", "EDIT", 0, 0), (None, 324, "btn", "cream", "EDIT", 0, 0), (None, 467, "btn", "cream", "EDIT", 0, 0),
                ("OSC1 Saw", 549, "btn", "white", "~saw", 1, 1), ("OSC1 Square", 592, "btn", "white", "~pulse", 1, 1),
                ("OSC2 Sync", 652, "btn", "white", "SYNC", 1, 1), (None, 717, "btn", "cream", "EDIT", 0, 0)]
RIGHT_BUTTONS = [(None, 1312, "btn", "cream", "EDIT", 0, 0), ("2 Pole", 1372, "btn", "white", "2 POLE", 1, 1),
                 (None, 1415, "btn", "cream", "EDIT", 0, 0), ("Env Invert", 1475, "btn", "white", "INVERT", 1, 1),
                 (None, 1621, "btn", "cream", "EDIT", 0, 0), ("Boost", 1681, "btn", "white", "BOOST", 1, 1),
                 ("Env Select", 1762, "btn", "white", "VCA", 0, 3), ("Env Select", 1805, "btn", "white", "VCF", 1, 3),
                 ("Env Select", 1849, "btn", "white", "MOD", 2, 3), ("Curves", 1911, "btn", "cyan", "CURVES", 1, 1)]
WAVES = ["sine", "tri", "square", "rampup", "rampdown", "S&H", "S&G"]


def map_left(x):
    return 14 + (x - LEFT[0]) * (1252.0 / (LEFT[1] - LEFT[0]))


def map_right(x):
    return 14 + (x - RIGHT[0]) * (1252.0 / (RIGHT[1] - RIGHT[0]))


# ------------------------------------------------------------------------------------------------ JSON helpers
class O(list):
    pass


def obj(*pairs):
    return O(pairs)


def dumps(o):
    if isinstance(o, O):
        return "{" + ", ".join(json.dumps(k) + ": " + dumps(v) for k, v in o) + "}"
    if isinstance(o, (list, tuple)):
        return "[" + ", ".join(dumps(v) for v in o) + "]"
    return json.dumps(o)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


TRANSPARENT = obj(("version", 1), ("focussed", obj(("version", 1), ("colour", "0"), ("image", ""))),
                  ("unfocussed", obj(("version", 1), ("colour", "0"), ("image", ""))))


def bounds(rect, focus="No", invalid="Show", when="Always", cond=None):
    items = [("version", 2 if cond else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", invalid),
             ("whenVisible", when), ("boundsType", "Absolute"), ("bounds", "%g %g %g %g" % tuple(round(v) for v in rect))]
    if cond:
        items.append(("additionalInvalidatingHandles", [cond]))
    return obj(*items)


def entry(name, typ, data, rect, remap=None, **kw):
    return obj(("version", 2),
               ("componentData", obj(("version", 1), ("name", name), ("type", typ), ("data", data))),
               ("handle remapping", obj(("version", 1), ("map", [obj(("key", k), ("value", v)) for k, v in (remap or [])]))),
               ("bounds", bounds(rect, **kw)))


def action(on, handler, extra=""):
    return obj(("version", 1), ("onAction", on), ("handler", handler), ("handleName", "Data"), ("additionalData", extra))


def component(children, overlay=None, qlink=True):
    acts = [action("Mouse Down", "Q-Link")] if qlink else []
    if overlay:
        acts += [action("Double Click", "Show Overlay", overlay), action("Enter Pressed", "Show Overlay", overlay)]
    return obj(("version", 2), ("actions", acts), ("backgroundData", TRANSPARENT), ("ignoreMousePresses", False),
               ("disableCoarseDataWheel", False), ("componentsData", children))


def text_style(height, colour, just, style="SemiBold", case="Original"):
    return obj(("version", 1), ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", style), ("height", float(height)))),
               ("colour", colour), ("justification", just), ("case", case))


def label(kind, rect, height, colour, just, style="SemiBold"):
    data = O([("version", 1), ("textStyle", text_style(height, colour, just, style)), ("type", kind), ("handleName", "Data")])
    return entry(kind.lower(), "Label", data, rect)


PREV_COND = []


def image(name, file, rect, cond=None):
    if cond:
        PREV_COND.append((file, rect, cond))
    return entry(name, "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", file)), rect, cond=cond)


def focus_ring(w, h):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "14ffffff"), ("outlineColour", argb(FOCUS)),
                                       ("backgroundInset", 2.0), ("outlineThickness", 2.0)),
                 (0, 0, w, h), when="WhenFocussed")


def knob_overlay(polarity):
    focus_lost = [obj(("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"), ("handleName", "Focus Lost"), ("additionalData", ""))]
    data = O([("version", 2), ("version", 1), ("actions", focus_lost), ("overlayType", "Knob With Header"), ("scaleType", "Linear"),
              ("polarityType", polarity), ("showMinusSign", True), ("handleName", "Data")])
    dark = obj(("version", 1), ("focussed", obj(("version", 1), ("colour", "ff1e1d1e"), ("image", ""))),
               ("unfocussed", obj(("version", 1), ("colour", "ff1e1d1e"), ("image", ""))))
    return obj(("version", 2), ("actions", []), ("backgroundData", dark), ("ignoreMousePresses", True), ("disableCoarseDataWheel", False),
               ("componentsData", [entry("overlay", "KnobOverlay", data, (0, 0, 1280, 800))]))


def film(name, strip, frames, rect):
    return entry(name, "Knob", obj(("version", 2), ("knobType", "FilmStrip"), ("filmStrip", strip), ("numFrames", frames),
                                   ("invert", False), ("handleName", "Data")), rect)


def button(name, on, off, k, n, rect):
    return entry(name, "Button", obj(("version", 2), ("onImage", on), ("offImage", off), ("buttonId", k),
                                     ("numButtonsInGroup", n), ("handleName", "Data"), ("gestureBehaviour", "Instant")), rect)


# ------------------------------------------------------------------------------------------------ drawing
def pil():
    global Image, ImageDraw, ImageFont, ImageFilter
    from PIL import Image, ImageDraw, ImageFont, ImageFilter  # noqa: F401


def font_path(kind):
    base = "/usr/share/fonts/truetype/"
    cands = {"bold": [base + "roboto/unhinted/RobotoCondensed-Bold.ttf", base + "dejavu/DejaVuSansCondensed-Bold.ttf"],
             "medium": [base + "roboto/unhinted/RobotoCondensed-Medium.ttf", base + "dejavu/DejaVuSansCondensed-Bold.ttf"],
             "reg": [base + "roboto/unhinted/RobotoCondensed-Regular.ttf", base + "dejavu/DejaVuSansCondensed.ttf"],
             "black": [base + "roboto/unhinted/RobotoTTF/Roboto-Black.ttf", base + "dejavu/DejaVuSans-Bold.ttf"],
             "mono": [base + "dejavu/DejaVuSansMono-Bold.ttf", base + "liberation/LiberationMono-Bold.ttf"]}[kind]
    for p in cands:
        if os.path.isfile(p):
            return p
    raise SystemExit("make_skin.py: no TrueType font found (install fonts-roboto or fonts-dejavu)")


_fonts = {}


def font(kind, size):
    k = (kind, int(round(size * SS)))
    if k not in _fonts:
        _fonts[k] = ImageFont.truetype(font_path(kind), max(4, k[1]))
    return _fonts[k]


def sc(*v):
    return tuple(int(round(x * SS)) for x in v)


def icon(d, kind, cx, cy, s, col=LEGEND):
    """the panel's little pictures: saw, pulse, the LFO waves, the envelope curves"""
    w, h = s * 1.3, s * 0.9
    lw = max(1, int(round(s * 0.14 * SS)))
    x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - h / 2, cy + h / 2
    if kind == "saw":
        pts = [(x0, y1), (x1, y0), (x1, y1)]
    elif kind == "pulse":
        pts = [(x0, y1), (x0, y0), (x0 + w * 0.3, y0), (x0 + w * 0.3, y1), (x0 + w * 0.55, y1), (x0 + w * 0.55, y0), (x1, y0), (x1, y1)]
    elif kind == "sine":
        pts = [(x0 + w * t / 24, cy - h / 2 * math.sin(2 * math.pi * t / 24)) for t in range(25)]
    elif kind == "tri":
        pts = [(x0, cy), (x0 + w * 0.25, y0), (x0 + w * 0.75, y1), (x1, cy)]
    elif kind == "square":
        pts = [(x0, y1), (x0, y0), (cx, y0), (cx, y1), (x1, y1), (x1, y0)]
    elif kind == "rampup":
        pts = [(x0, y1), (x1, y0), (x1, y1)]
    elif kind == "rampdown":
        pts = [(x0, y1), (x0, y0), (x1, y1)]
    elif kind == "curve_a":
        pts = [(x0 + w * t / 20, y1 - h * (1 - (1 - t / 20.0) ** 3)) for t in range(21)]
    elif kind == "curve_lin":
        pts = [(x0, y1), (cx, y0), (x1, y1)]
    elif kind == "curve_d":
        pts = [(x0 + w * t / 20, y0 + h * (1 - (1 - t / 20.0) ** 3)) for t in range(21)]
    else:
        d.text(sc(cx, cy), kind, font=font("bold", s * 0.85), fill=col + (255,), anchor="mm")
        return
    d.line([sc(*p) for p in pts], fill=col + (255,), width=lw, joint="curve")


def text(d, cx, cy, t, size, col=LEGEND, kind="bold", anchor="mm"):
    lines = t.split("\n")
    lh = size * 1.0
    y = cy - lh * (len(lines) - 1) / 2
    for ln in lines:
        if ln.startswith("~"):
            icon(d, ln[1:], cx, y, size * 1.1, col)
        else:
            d.text(sc(cx, y), ln, font=font(kind, size), fill=col + (255,), anchor=anchor)
        y += lh


def grain(img, rect, base, amount, seed):
    d = ImageDraw.Draw(img)
    rnd = random.Random(seed)
    x0, y0, x1, y1 = [int(v * SS) for v in rect]
    for _ in range(int((x1 - x0) * (y1 - y0) * 0.02)):
        x, y = rnd.randrange(x0, max(x0 + 1, x1)), rnd.randrange(y0, max(y0 + 1, y1))
        v = rnd.randint(-amount, amount)
        d.point((x, y), fill=(max(0, base[0] + v), max(0, base[1] + v), max(0, base[2] + v), 255))


def wood(d, x0, x1, seed):
    rnd = random.Random(seed)
    d.rectangle(sc(x0, 0, x1, H), fill=WOOD + (255,))
    for _ in range(int((x1 - x0) * 1.6)):
        x = rnd.uniform(x0 + 0.5, x1 - 0.5)
        c = (WOOD[0] + rnd.randint(-16, 14), WOOD[1] + rnd.randint(-8, 8), WOOD[2] + rnd.randint(-6, 6), 255)
        d.line(sc(x, 0, x + rnd.uniform(-1, 1), H), fill=c, width=max(1, SS // 2))


def wordmark(img, cx, cy, h, t="NOEMA"):
    """striped silver letters: a wide black face, cut by thin dark lines, lit from above"""
    f = ImageFont.truetype(font_path("black"), int(h * SS * 1.25))
    mask = Image.new("L", (int(W * SS), int(h * SS * 2.2)), 0)
    md = ImageDraw.Draw(mask)
    md.text((mask.size[0] / 2, mask.size[1] / 2), " ".join(t), font=f, fill=255, anchor="mm")
    bb = mask.getbbox()
    if not bb:
        return
    mask = mask.crop(bb)
    w_, h_ = mask.size
    sil = Image.new("RGBA", (w_, h_), (0, 0, 0, 0))
    px = sil.load()
    for y in range(h_):
        t_ = y / max(1, h_ - 1)
        v = int(235 - 70 * t_)
        stripe = (y // max(2, int(h_ / 14))) % 2 == 1 and t_ > 0.15
        c = (v - 40, v - 38, v - 34) if stripe else (v, v + 2, v + 4)
        for x in range(w_):
            px[x, y] = c + (255,)
    sil.putalpha(mask)
    shadow = Image.new("RGBA", (w_, h_), (0, 0, 0, 255))
    shadow.putalpha(mask.point(lambda a: a * 0.7))
    x, y = int(cx * SS - w_ / 2), int(cy * SS - h_ / 2)
    img.alpha_composite(shadow, (x + SS, y + SS * 2))
    img.alpha_composite(sil, (x, y))


def emblem(d, cx, cy, r, col=LEGEND):
    """Noema's emblem: a circle with a thought's wave through it, the name under it"""
    lw = max(1, int(r * 0.09 * SS))
    d.ellipse(sc(cx - r, cy - r, cx + r, cy + r), outline=col + (255,), width=lw)
    pts = [(cx - r * 0.72 + r * 1.44 * t / 30, cy + r * 0.32 * math.sin(2 * math.pi * t / 30 * 1.5) * (1 - abs(t / 15.0 - 1) * 0.4)) for t in range(31)]
    d.line([sc(*p) for p in pts], fill=col + (255,), width=lw, joint="curve")
    d.ellipse(sc(cx - r * 0.12, cy - r * 0.62, cx + r * 0.12, cy - r * 0.38), fill=col + (255,))
    text(d, cx, cy + r + 16, "noema", r * 0.75, col, "medium")


# ------------------------------------------------------------------------------------------------ strips and pictures
def fader_strip(travel, cap_w, cap_h):
    """fader_<travel>_<w>x<h>.png: the black cap with its two white marks, from the bottom (frame 0) to the top"""
    frames = max(2, min(101, 15800 // (travel + cap_h + 4)))
    name = "fader_%d_%dx%d.png" % (travel, cap_w, cap_h)
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return name, frames
    S4 = 4
    w, h = cap_w + 8, travel + cap_h + 4
    one = Image.new("RGBA", (w * S4, (cap_h + 8) * S4), (0, 0, 0, 0))
    sh = Image.new("L", one.size, 0)
    ImageDraw.Draw(sh).rounded_rectangle((5 * S4, 6 * S4, (cap_w + 5) * S4, (cap_h + 6) * S4), radius=3 * S4, fill=200)
    one.paste((0, 0, 0, 255), (0, 0), sh.filter(ImageFilter.GaussianBlur(2 * S4)))
    d = ImageDraw.Draw(one)
    x0, y0, x1, y1 = 4 * S4, 2 * S4, (cap_w + 4) * S4, (cap_h + 2) * S4
    for y in range(y0, y1):
        t = (y - y0) / float(y1 - y0)
        v = int(70 - 40 * t) if t < 0.5 else int(48 - 26 * (t - 0.5))
        d.line((x0, y, x1, y), fill=(v, v, v + 2, 255))
    d.rounded_rectangle((x0, y0, x1, y1), radius=3 * S4, outline=(18, 18, 19, 255), width=S4)
    my = (y0 + y1) / 2
    for (a, b) in ((x0 + (x1 - x0) * 0.08, x0 + (x1 - x0) * 0.34), (x0 + (x1 - x0) * 0.66, x0 + (x1 - x0) * 0.92)):
        d.rounded_rectangle((a, my - 1.6 * S4, b, my + 1.6 * S4), radius=S4, fill=(246, 246, 244, 255))
    one = one.resize((w, cap_h + 8), Image.LANCZOS)
    strip = Image.new("RGBA", (w, h * frames), (0, 0, 0, 0))
    for f in range(frames):
        t = f / (frames - 1.0)
        top = int(round((1 - t) * travel))
        strip.alpha_composite(one, (0, f * h + max(0, top - 2)))
    strip.save(path, optimize=True)
    return name, frames


def switch_images(w, h, colour):
    """the square backlit switch, lit and dark"""
    on, off = "sw_%s_%dx%d_on.png" % (colour, w, h), "sw_%s_%dx%d_off.png" % (colour, w, h)
    if os.path.exists(os.path.join(OUT, on)):
        return on, off
    lit, dark = {"white": (WHITE_ON, WHITE_OFF), "cream": (CREAM_ON, CREAM_OFF), "cyan": (CYAN_ON, CYAN_OFF)}[colour]
    S4 = 4
    for name, c, glow in ((on, lit, True), (off, dark, False)):
        im = Image.new("RGBA", (w * S4, h * S4), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.rounded_rectangle((0, 0, w * S4 - 1, h * S4 - 1), radius=5 * S4, fill=(14, 14, 15, 255))
        m = 3 * S4
        face = Image.new("RGBA", im.size, (0, 0, 0, 0))
        fd = ImageDraw.Draw(face)
        for y in range(m, h * S4 - m):
            t = (y - m) / float(h * S4 - 2 * m)
            k = 1.0 - 0.18 * t if glow else 0.92 - 0.2 * t
            fd.line((m, y, w * S4 - m, y), fill=tuple(min(255, int(v * k)) for v in c) + (255,))
        mask = Image.new("L", im.size, 0)
        ImageDraw.Draw(mask).rounded_rectangle((m, m, w * S4 - m, h * S4 - m), radius=4 * S4, fill=255)
        im.paste(face, (0, 0), mask)
        if glow:
            g = Image.new("RGBA", im.size, (255, 255, 255, 0))
            ga = Image.new("L", im.size, 0)
            ImageDraw.Draw(ga).ellipse((w * S4 * 0.15, h * S4 * 0.1, w * S4 * 0.85, h * S4 * 0.6), fill=110)
            g.putalpha(ga.filter(ImageFilter.GaussianBlur(w * S4 * 0.12)))
            im.alpha_composite(g)
        im.resize((w, h), Image.LANCZOS).save(os.path.join(OUT, name))
    return on, off


def led_images(r, colour):
    on, off = "led_%d_%02x%02x%02x_on.png" % (r, *colour), "led_%d_%02x%02x%02x_off.png" % (r, *colour)
    if os.path.exists(os.path.join(OUT, on)):
        return on, off, int(math.ceil(r * 5 + 4))
    S4 = 4
    size = int(math.ceil(r * 5 + 4))
    N = size * S4
    c = N / 2
    for name, lit in ((on, True), (off, False)):
        im = Image.new("RGBA", (N, N), colour + (0,))
        if lit:
            glow = Image.new("L", (N, N), 0)
            ImageDraw.Draw(glow).ellipse((c - r * S4 * 2, c - r * S4 * 2, c + r * S4 * 2, c + r * S4 * 2), fill=120)
            im.putalpha(glow.filter(ImageFilter.GaussianBlur(r * S4 * 0.7)))
        d = ImageDraw.Draw(im)
        col = colour if lit else tuple(int(v * 0.35) for v in colour)
        d.ellipse((c - r * S4, c - r * S4, c + r * S4, c + r * S4), fill=col + (255,))
        d.ellipse((c - r * S4 * 0.5, c - r * S4 * 0.6, c + r * S4 * 0.1, c - r * S4 * 0.1), fill=(255, 255, 255, 150 if lit else 40))
        im.resize((size, size), Image.LANCZOS).save(os.path.join(OUT, name))
    return on, off, size


def knob_strip(size, big=False):
    """knob_<size>.png: a black knob with a light line (DATA ENTRY: a large one in a ring)"""
    name = "knob_%d.png" % size
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return name
    S4 = 4
    N = size * S4
    c, R = N / 2, N * 0.44
    body = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    sh = Image.new("L", (N, N), 0)
    ImageDraw.Draw(sh).ellipse((c - R, c - R + N * 0.03, c + R, c + R + N * 0.03), fill=200)
    body.paste((0, 0, 0, 255), (0, 0), sh.filter(ImageFilter.GaussianBlur(N * 0.025)))
    cap = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    cp = cap.load()
    for y in range(int(c - R) - 1, int(c + R) + 2):
        for x in range(int(c - R) - 1, int(c + R) + 2):
            dx, dy = (x + 0.5 - c) / R, (y + 0.5 - c) / R
            rr = dx * dx + dy * dy
            if rr > 1.0:
                continue
            v = 26 + 22 * max(0.0, -(dx * 0.5 + dy * 0.86)) * (1 - rr * 0.5)
            if rr > 0.88:
                v = 44 + 30 * max(0.0, -(dx * 0.5 + dy * 0.86))
            edge = 1.0 if rr < 0.97 else max(0.0, (1.0 - rr) / 0.03)
            cp[x, y] = (int(v), int(v), int(v + 2), int(255 * edge))
    body.alpha_composite(cap)
    strip = Image.new("RGBA", (size, size * KNOB_FRAMES), (0, 0, 0, 0))
    for f in range(KNOB_FRAMES):
        ang = math.radians(-150.0 + 300.0 * f / (KNOB_FRAMES - 1.0))
        im = body.copy()
        dd = ImageDraw.Draw(im)
        if big:
            px, py = c + R * 0.72 * math.sin(ang), c - R * 0.72 * math.cos(ang)
            dd.ellipse((px - N * 0.04, py - N * 0.04, px + N * 0.04, py + N * 0.04), fill=(200, 200, 200, 255))
        else:
            dd.line([(c + R * 0.35 * math.sin(ang), c - R * 0.35 * math.cos(ang)), (c + R * 0.92 * math.sin(ang), c - R * 0.92 * math.cos(ang))],
                    fill=(236, 236, 232, 255), width=int(N * 0.06))
        strip.paste(im.resize((size, size), Image.LANCZOS), (0, f * size))
    strip.save(path, optimize=True)
    return name


def text_button(name, w, h, t, lit, size):
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return
    S4 = 4
    im = Image.new("RGBA", (w * S4, h * S4), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    fill, ink = ((236, 246, 246), (20, 26, 28)) if lit else ((40, 40, 42), (150, 154, 156))
    d.rounded_rectangle((S4, S4, w * S4 - S4, h * S4 - S4), radius=5 * S4, fill=fill + (255,), outline=(14, 14, 15, 255), width=S4 * 2)
    f = ImageFont.truetype(font_path("bold"), int(size * S4))
    d.text((w * S4 / 2, h * S4 / 2), t, font=f, fill=ink + (255,), anchor="mm")
    im.resize((w, h), Image.LANCZOS).save(path)


# ------------------------------------------------------------------------------------------------ a page's controls
class Ctx:
    def __init__(self, index, params, defs):
        self.index, self.params, self.defs = index, params, defs
        self.children, self.prev = [], []

    def bind(self, p):
        return [("Data", "Parameter %d" % self.index[p])]


def place_fader(ctx, d, p, cx, top, bot, cap_w=34, cap_h=22, bipolar=False):
    travel = int(round(bot - top))
    # the slot
    d.rounded_rectangle(sc(cx - 3.5, top - cap_h / 2 - 4, cx + 3.5, bot + cap_h / 2 + 4), radius=int(3 * SS), fill=(4, 4, 5, 255))
    strip, frames = fader_strip(travel, cap_w, cap_h)
    rect = (cx - cap_w / 2 - 4, top - cap_h / 2 - 2, cap_w + 8, travel + cap_h + 4)
    cname = "fader_%d_%d_%d_%s" % (travel, cap_w, cap_h, "bi" if bipolar else "uni")
    if cname not in ctx.defs:
        ctx.defs[cname] = component([focus_ring(rect[2], rect[3]), film("fader", strip, frames, (0, 0, rect[2], rect[3]))],
                                    "knob overlay bipolar" if bipolar else "knob overlay")
    ctx.children.append(entry(p, cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p), focus="Yes"))
    ctx.prev.append(("fader", p, rect, strip, frames))


NUMBER_X = []          # where scale numbers are on the page being drawn (no second one within 26 px)


def scale_lines(d, x0, x1, top, bot, numbers_left, numbers_right, marks=("10", "5", "0"), size=13):
    for k in range(11):
        y = top + (bot - top) * k / 10.0
        wide = k in (0, 5, 10)
        d.line(sc(x0, y, x1, y), fill=SCALE + (255,) if wide else (96, 98, 100, 255), width=max(1, int((1.6 if wide else 1.1) * SS)))
    places = []
    for (on, x) in ((numbers_left, x0 - 12), (numbers_right, x1 + 12)):
        if on and all(abs(x - q) > 26 for q in NUMBER_X):
            places.append(x)
            NUMBER_X.append(x)
    for x in places:
        for (y, t) in ((top, marks[0]), ((top + bot) / 2, marks[1]), (bot, marks[2])):
            text(d, x, y, t, size, LEGEND, "medium")


def place_switch(ctx, p, colour, cx, cy, w, h, k, n):
    on, off = switch_images(w, h, colour)
    rect = (cx - w / 2, cy - h / 2, w, h)
    cname = "btn_%s_%d_%d_%d_%d" % (colour, k, n, w, h)
    if cname not in ctx.defs:
        ctx.defs[cname] = component([button("button", on, off, k, n, (0, 0, w, h))], qlink=False)
    ctx.children.append(entry("%s %d" % (p, k), cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p)))
    ctx.prev.append(("button", p, rect, on, off, k, n))


def place_value(ctx, p, rect, size, colour, just="centred", touch=True, style="Bold"):
    w, h = round(rect[2]), round(rect[3])
    cname = "value_%d_%d_%d_%s_%s_%s" % (w, h, size, colour, just.split()[0], "t" if touch else "n")
    if cname not in ctx.defs:
        kids = [focus_ring(w, h)] if touch else []
        j = just + " verticallyCentred" if just != "centred" else just
        ctx.defs[cname] = component(kids + [label("Value", (0, 0, w, h), size, colour, j, style)], "knob overlay" if touch else None, qlink=touch)
    ctx.children.append(entry(p + " value", cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p),
                              focus="Yes" if touch else "No"))
    ctx.prev.append(("value", p, rect, size, colour, just))


def place_knob(ctx, d, p, cx, cy, size, bipolar=False, big=False, ticks=True):
    r = size / 2
    if ticks:
        for k in range(11):
            a = math.radians(-150 + 30 * k)
            r0, r1 = r + size * 0.08, r + size * 0.2
            d.line(sc(cx + r0 * math.sin(a), cy - r0 * math.cos(a), cx + r1 * math.sin(a), cy - r1 * math.cos(a)),
                   fill=LEGEND + (255,), width=max(1, int(size * 0.03 * SS)))
    strip = knob_strip(size, big)
    rect = (cx - r, cy - r, size, size)
    cname = "knob_%d_%s" % (size, "bi" if bipolar else "uni")
    if cname not in ctx.defs:
        ctx.defs[cname] = component([focus_ring(size, size), film("knob", strip, KNOB_FRAMES, (0, 0, size, size))],
                                    "knob overlay bipolar" if bipolar else "knob overlay")
    ctx.children.append(entry(p, cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p), focus="Yes"))
    ctx.prev.append(("knob", p, rect, strip, KNOB_FRAMES))


def touch_area(ctx, p, rect):
    w, h = round(rect[2]), round(rect[3])
    cname = "touch_%d_%d" % (w, h)
    if cname not in ctx.defs:
        ctx.defs[cname] = component([focus_ring(w, h)], "knob overlay")
    ctx.children.append(entry(p + " touch", cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p), focus="Yes"))


# ------------------------------------------------------------------------------------------------ the panel pages
def panel_base(img, title_right=None):
    d = ImageDraw.Draw(img)
    d.rectangle((0, 0, W * SS, H * SS), fill=METAL + (255,))
    d.rectangle(sc(0, 0, W, 50), fill=METAL_TOP + (255,))
    d.line(sc(0, 50, W, 50), fill=(30, 30, 31, 255), width=SS)
    grain(img, (0, 0, W, H), METAL, 4, 21)
    d = ImageDraw.Draw(img)
    wood(d, 0, 10, 1)
    wood(d, W - 10, W, 2)
    return d


def section(d, x0, x1, title, rules, mapx):
    a, b = mapx(x0), mapx(x1)
    d.rectangle(sc(a, Y_BAR0, b, Y_BAR1), fill=BAR + (255,))
    if title:
        d.text(sc((a + b) / 2, (Y_BAR0 + Y_BAR1) / 2), title, font=font("medium", 25), fill=LEGEND + (255,), anchor="mm")
    for (r0, r1, t) in rules:
        ra, rb = mapx(r0), mapx(r1)
        tw = d.textlength(t, font=font("medium", 17)) / SS
        mid = (ra + rb) / 2
        d.line(sc(ra, Y_SUB, mid - tw / 2 - 8, Y_SUB), fill=LEGEND + (255,), width=int(1.4 * SS))
        d.line(sc(mid + tw / 2 + 8, Y_SUB, rb, Y_SUB), fill=LEGEND + (255,), width=int(1.4 * SS))
        text(d, mid, Y_SUB, t, 17, kind="medium")
    # the dark strip under the buttons
    d.rectangle(sc(a, Y_BTN + 4, b, Y_BTN + 16), fill=BAR + (255,))
    # the section's edges
    d.line(sc(b + 2, Y_BAR0, b + 2, Y_BTN + 16), fill=(36, 36, 37, 255), width=SS)


def draw_faders(ctx, d, faders, mapx):
    xs = [mapx(f[1]) for f in faders]
    for i, (p, x, lab, sc_, marks) in enumerate(faders):
        cx = xs[i]
        text(d, cx, Y_LAB, lab, 17, kind="medium")
        half = 24
        left = sc_ in ("left", "both")
        right = sc_ in ("right", "both")
        x0 = cx - half - (6 if left else 0) + (10 if sc_ == "join" else 0)
        x1 = cx + half + (6 if right else 0)
        # join the scale lines to the next fader of a pair (as the panel does between paired faders)
        if i + 1 < len(faders) and sc_ in ("left", "join") and faders[i + 1][3] in ("right", None) and xs[i + 1] - cx < 80:
            x1 = xs[i + 1]
        scale_lines(d, x0, x1, Y_TOP, Y_BOT, left, right, marks or ("10", "5", "0"))
    for i, (p, x, lab, sc_, marks) in enumerate(faders):
        place_fader(ctx, d, p, xs[i], Y_TOP, Y_BOT, bipolar=(p == "VCA Level"))


def draw_buttons(ctx, d, buttons, mapx, img):
    for (p, x, row, colour, lab, k, n) in buttons:
        cx = mapx(x)
        cy = {"top": 214, "mid": 340, "btn": Y_BTN}[row]
        w, h = 40, 32
        ly = cy - 32 if row != "btn" else Y_BLAB
        if lab.startswith("~"):
            icon(d, lab[1:], cx, ly, 16)
        else:
            text(d, cx, ly - (8 if "\n" in lab and row != "btn" else 0), lab, 15, kind="medium")
        if p is None:                                    # an EDIT key: what it opens is on F4
            on, off = switch_images(w, h, colour)
            img.alpha_composite(Image.open(os.path.join(OUT, off)).resize((w * SS, h * SS), Image.LANCZOS), sc(cx - w / 2, cy - h / 2))
            d = ImageDraw.Draw(img)
            text(d, cx, cy, "F4", 11, (40, 38, 30), "bold")
            continue
        place_switch(ctx, p, colour, cx, cy, w, h, k, n)
    return ImageDraw.Draw(img)


def draw_left(ctx, img):
    d = panel_base(img)
    NUMBER_X[:] = [map_left(395) - 26, map_left(395), map_left(395) + 26]          # (the wave lights' column)
    wordmark(img, 900, 25, 30)
    d = ImageDraw.Draw(img)
    text(d, 1150, 25, "8-VOICE POLYPHONIC SYNTHESIZER", 13, LEGEND, "medium")
    for (x0, x1, t, rules) in LEFT_SECTIONS:
        section(d, x0, x1, t, rules, map_left)
    emblem(d, map_left(92), 250, 34)
    # the arpeggio's note value and clock under the ARP / SEQ bar (touch the value to choose one)
    ax0, ax1 = map_left(128), map_left(270)
    d.rounded_rectangle(sc(ax0 + 10, Y_SUB - 12, ax1 - 10, Y_SUB + 12), radius=int(4 * SS), fill=LCD_BG + (255,), outline=(8, 8, 9, 255), width=SS)
    place_value(ctx, "Arp Division", (ax0 + 12, Y_SUB - 11, (ax1 - ax0) / 2 - 12, 22), 15, argb(LCD_INK))
    place_value(ctx, "Arp Sync", (ax0 + (ax1 - ax0) / 2, Y_SUB - 11, (ax1 - ax0) / 2 - 12, 22), 15, argb(LCD_INK))
    draw_faders(ctx, d, LEFT_FADERS, map_left)
    d = draw_buttons(ctx, d, LEFT_BUTTONS, map_left, img)
    # the wave lights between the LFOs: LFO 1's on the left, LFO 2's on the right (touch one to choose that wave)
    cx = map_left(395)
    for k, wv in enumerate(WAVES):
        y = Y_TOP - 6 + k * 46
        icon(d, wv, cx, y, 15)
        for (p, dx) in (("LFO1 Wave", -26), ("LFO2 Wave", 26)):
            on, off, size = led_images(6, AMBER)
            place_led_button(ctx, p, on, off, size, cx + dx, y, k, 7)
    # the octave lights (touch one: the octave)
    text(d, map_left(115), Y_LEDS, "OCTAVE", 14, kind="medium")
    for k, t in enumerate(["-2", "-1", "0", "1", "2"]):
        x = map_left(150 + 24.75 * k)
        text(d, x, Y_LEDS - 20, t, 13, kind="medium")
        on, off, size = led_images(6, AMBER)
        place_led_button(ctx, "Octave", on, off, size, x, Y_LEDS + 4, k, 5)
    text(d, 900, Y_LEDS, "F1 ARP · LFO · OSC     F2 POLY · VCF · ENV     F3 PROGRAM / FX     F4 EDIT     F5 MOD", 13, (120, 122, 124), "reg")


def place_led_button(ctx, p, on, off, size, cx, cy, k, n):
    rect = (cx - size / 2, cy - size / 2, size, size)
    cname = "led_%s_%d_%d_%d" % (on[:-7], k, n, size)
    if cname not in ctx.defs:
        ctx.defs[cname] = component([button("led", on, off, k, n, (0, 0, size, size))], qlink=False)
    ctx.children.append(entry("%s %d" % (p, k), cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p)))
    ctx.prev.append(("button", p, rect, on, off, k, n))


def draw_right(ctx, img):
    d = panel_base(img)
    NUMBER_X[:] = []
    wordmark(img, 330, 25, 30)
    d = ImageDraw.Draw(img)
    for (x0, x1, t, rules) in RIGHT_SECTIONS:
        section(d, x0, x1, t, rules, map_right)
    draw_faders(ctx, d, RIGHT_FADERS, map_right)
    d = draw_buttons(ctx, d, RIGHT_BUTTONS, map_right, img)
    # the curves' pictures beside the envelopes' faders
    cx = map_right(1911)
    for (y, k) in ((Y_TOP + 10, "curve_a"), ((Y_TOP + Y_BOT) / 2, "curve_lin"), (Y_BOT - 10, "curve_d")):
        icon(d, k, cx, y, 22)
    # what the faders edit now
    place_value(ctx, "Env Select", (map_right(1720), Y_SUB - 10, 160, 22), 15, argb(LEGEND), "left", touch=False)
    # the voices' lights
    text(d, map_right(1600), Y_LEDS, "VOICES", 14, kind="medium")
    on, off, size = led_images(6, AMBER)
    for v in range(8):
        x = map_right(1645 + 38 * v)
        text(d, x, Y_LEDS - 20, str(v + 1), 13, kind="medium")
        img.alpha_composite(Image.open(os.path.join(OUT, off)).resize((size * SS, size * SS), Image.LANCZOS), sc(x - size / 2, Y_LEDS + 4 - size / 2))
        ctx.children.append(image("voice %d" % (v + 1), on, (x - size / 2, Y_LEDS + 4 - size / 2, size, size),
                                  cond="IndexedEnabling/1/2/Parameter %d" % ctx.index["Voice %d" % (v + 1)]))
    d = ImageDraw.Draw(img)
    text(d, 360, Y_LEDS, "8-VOICE POLYPHONIC SYNTHESIZER", 15, LEGEND, "medium")


def left_banks():
    def rect(px0, px1):
        a, b = map_left(px0), map_left(px1)
        return (a, Y_BAR0, b - a, Y_BTN + 16 - Y_BAR0)
    return [(rect(128, 394), ["Arp Rate", "Arp Gate", "LFO1 Rate", "LFO1 Delay"]),
            (rect(397, 614), ["LFO2 Rate", "LFO2 Delay", "OSC1 Pitch Mod", "OSC1 PWM"]),
            (rect(622, 806), ["OSC2 Pitch Mod", "OSC2 Tone Mod", "OSC2 Pitch", "OSC2 Level"]),
            (rect(812, 868), ["Noise Level", None, None, None])]


def right_banks():
    def rect(px0, px1):
        a, b = map_right(px0), map_right(px1)
        return (a, Y_BAR0, b - a, Y_BTN + 16 - Y_BAR0)
    return [(rect(1283, 1440), ["Unison Detune", "VCF Freq", "VCF Res", "VCF Env"]),
            (rect(1450, 1710), ["VCF LFO", "VCF Kybd", "VCA Level", "HPF Freq"]),
            (rect(1714, 1942), ["Env A", "Env D", "Env S", "Env R"])]


# ------------------------------------------------------------------------------------------------ F3 PROGRAM
def draw_program(ctx, img):
    d = panel_base(img)
    wordmark(img, 640, 25, 30)
    d = ImageDraw.Draw(img)
    # the LCD: black frame, pale glass, the program in large type, status lines
    lx0, ly0, lx1, ly1 = 60, 90, 640, 440
    d.rounded_rectangle(sc(lx0 - 14, ly0 - 14, lx1 + 14, ly1 + 14), radius=int(10 * SS), fill=(8, 8, 9, 255))
    d.rectangle(sc(lx0, ly0, lx1, ly1), fill=LCD_BG + (255,))
    for y in range(ly0, ly1, 3):                                  # the pixel grid's faint lines
        d.line(sc(lx0, y, lx1, y), fill=(222, 236, 236, 255), width=1)
    d.rectangle(sc(lx0 + 6, ly0 + 6, lx1 - 6, ly0 + 50), fill=LCD_INK + (255,))
    place_value(ctx, "Program View", (lx0 + 14, ly0 + 8, lx1 - lx0 - 28, 40), 30, argb(LCD_BG), "left", touch=False)
    rows = [("VOICES", "Voice Mode"), ("ARP", "Arp On"), ("ARP SYNC", "Arp Division"), ("FX 1", "FX1 Type"), ("FX 2", "FX2 Type"),
            ("OCTAVE", "Octave")]
    for i, (t, p) in enumerate(rows):
        y = ly0 + 78 + 40 * i
        d.text(sc(lx0 + 18, y), t, font=font("mono", 19), fill=LCD_INK + (255,), anchor="lm")
        place_value(ctx, p, (lx0 + 200, y - 16, 360, 32), 22, argb(LCD_INK), "left", touch=False)
    d.line(sc(lx0 + 6, ly1 - 60, lx1 - 6, ly1 - 60), fill=LCD_INK + (255,), width=2 * SS)
    for k, t in enumerate(["VCA ENV", "VCF ENV", "MOD ENV"]):
        x = lx0 + 20 + 190 * k
        d.rectangle(sc(x - 6, ly1 - 54, x + 170, ly1 - 30), fill=LCD_INK + (255,))
        d.text(sc(x + 82, ly1 - 42), t, font=font("mono", 15), fill=LCD_BG + (255,), anchor="mm")
        pts = [(x, ly1 - 8), (x + 20, ly1 - 26), (x + 60, ly1 - 18), (x + 130, ly1 - 18), (x + 165, ly1 - 8)]
        d.line([sc(*p) for p in pts], fill=LCD_INK + (255,), width=2 * SS)
    # touch the glass: the program
    touch_area(ctx, "Program", (lx0, ly0, lx1 - lx0, ly1 - ly0))
    # the menu keys under the LCD (dark: their menus are F3 to F5)
    for k, t in enumerate(["PROG", "FX", "GLOBAL", "COMPARE", "WRITE"]):
        x = lx0 + 40 + 125 * k
        text(d, x, 488, t, 15, kind="medium")
        on, off = switch_images(44, 34, "cream")
        img.alpha_composite(Image.open(os.path.join(OUT, on if t == "PROG" else off)).resize((44 * SS, 34 * SS), Image.LANCZOS), sc(x - 22, 513))
    d = ImageDraw.Draw(img)
    # DATA ENTRY: the knob (the program) and the keys
    kx, ky = 880, 270
    d.ellipse(sc(kx - 96, ky - 96, kx + 96, ky + 96), fill=(10, 10, 11, 255))
    d.ellipse(sc(kx - 88, ky - 88, kx + 88, ky + 88), fill=(28, 28, 29, 255))
    place_knob(ctx, d, "Program", kx, ky, 120, big=True, ticks=False)
    for (p, x, y, t, ty) in (("Bank/Up", kx, ky - 140, "BANK/UP", ky - 176), ("Bank/Down", kx, ky + 140, "BANK/DOWN", ky + 176),
                             ("-/No", kx - 150, ky, "-/NO", ky - 40), ("+/Yes", kx + 150, ky, "+/YES", ky - 40)):
        text(d, x, ty, t, 15, kind="medium")
        place_switch(ctx, p, "white", x, y, 50, 38, 1, 1)
    # VOLUME and PORTAMENTO, the DATA ENTRY fader's place: the knobs at the right
    for (p, x, t) in (("Volume", 1130, "VOLUME"), ("Portamento", 1130, "PORTAMENTO")):
        y = 170 if p == "Volume" else 380
        text(d, x, y - 70, t, 16, kind="medium")
        place_knob(ctx, d, p, x, y, 84)
        place_value(ctx, p, (x - 70, y + 54, 140, 24), 15, argb(LEGEND), touch=False)
    text(d, 640, 600, "Touch the display, turn DATA ENTRY or press -/NO, +/YES (one program), BANK (eight).", 14, (130, 132, 134), "reg")


def program_banks():
    return [((40, 70, 1210, 470), ["Program", "Volume", "Portamento", "Bend Range"])]


# ------------------------------------------------------------------------------------------------ F3 again: FX
def draw_fx(ctx, img):
    d = panel_base(img)
    NUMBER_X[:] = []
    wordmark(img, 640, 25, 30)
    d = ImageDraw.Draw(img)
    # the routing: how the four slots are joined (the delays run on the MPC's tempo)
    text(d, 40, 82, "ROUTING", 16, LEGEND, "medium", anchor="lm")
    for k, t in enumerate(["1 > 2 > 3 > 4", "1+2 > 3 > 4", "1>2  +  3>4", "1 + 2 + 3 + 4"]):
        on = "tb_route_%d_on.png" % k
        off = "tb_route_%d_off.png" % k
        text_button(on, 190, 32, t, True, 15)
        text_button(off, 190, 32, t, False, 15)
        rect = (150 + 200 * k, 66, 190, 32)
        cname = "tb_route_%d" % k
        if cname not in ctx.defs:
            ctx.defs[cname] = component([button("button", on, off, k, 4, (0, 0, 190, 32))], qlink=False)
        ctx.children.append(entry("FX Routing %d" % k, cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind("FX Routing")))
        ctx.prev.append(("button", "FX Routing", rect, on, off, k, 4))
    text(d, 1060, 82, "38 types each  ·  delays on the MPC's tempo", 13, (130, 132, 134), "reg")
    for k in range(4):
        x0 = 30 + 307 * k
        x1 = x0 + 295
        d.rectangle(sc(x0, 110, x1, 146), fill=BAR + (255,))
        d.text(sc((x0 + x1) / 2, 128), "FX %d" % (k + 1), font=font("medium", 22), fill=LEGEND + (255,), anchor="mm")
        n = "FX%d" % (k + 1)
        d.rounded_rectangle(sc(x0 + 10, 158, x1 - 10, 206), radius=int(6 * SS), fill=LCD_BG + (255,), outline=(8, 8, 9, 255), width=3 * SS)
        place_value(ctx, n + " Type", (x0 + 14, 162, x1 - x0 - 28, 40), 24, argb(LCD_INK))
        for j, (p, t) in enumerate(((n + " Mix", "MIX"), (n + " Param 1", "PARAM 1"), (n + " Param 2", "PARAM 2"))):
            cx = x0 + 52 + 95 * j
            text(d, cx, 232, t, 15, kind="medium")
            scale_lines(d, cx - 24, cx + 24, 276, 520, j == 0, j == 2, size=12)
            place_fader(ctx, d, p, cx, 276, 520)
            place_value(ctx, p, (cx - 46, 548, 92, 22), 13, argb(LEGEND), touch=False)


def fx_banks():
    return [((30 + 307 * k, 110, 295, 470), ["FX%d Type" % (k + 1), "FX%d Mix" % (k + 1), "FX%d Param 1" % (k + 1), "FX%d Param 2" % (k + 1)])
            for k in range(4)]


# ------------------------------------------------------------------------------------------------ F4 EDIT
TITLE_W = 190


def choice_row(ctx, d, p, title, labels, x0, y, width, bw_max=150):
    text(d, x0, y + 16, title, 15, LEGEND, "medium", anchor="lm")
    x0 += TITLE_W
    width -= TITLE_W
    n = len(labels)
    gap = 5
    bw = min(bw_max, int((width - gap * (n - 1)) / n))
    bh = 36
    for k, t in enumerate(labels):
        on = "tb_%s_%d_%d_on.png" % ("".join(ch for ch in p if ch.isalnum()), k, bw)
        off = on.replace("_on.png", "_off.png")
        size = 15 if bw > 70 else 13
        text_button(on, bw, bh, t, True, size)
        text_button(off, bw, bh, t, False, size)
        rect = (x0 + k * (bw + gap), y - 2, bw, bh)
        cname = "tb_%s_%d_%d" % (on[:-7], k, n)
        if cname not in ctx.defs:
            ctx.defs[cname] = component([button("button", on, off, k, n, (0, 0, bw, bh))], qlink=False)
        ctx.children.append(entry("%s %d" % (p, k), cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p)))
        ctx.prev.append(("button", p, rect, on, off, k, n))


def knob_row(ctx, d, p, title, x0, y, bipolar=False):
    text(d, x0, y + 16, title, 15, LEGEND, "medium", anchor="lm")
    place_knob(ctx, d, p, x0 + TITLE_W + 22, y + 16, 40, bipolar=bipolar, ticks=False)
    place_value(ctx, p, (x0 + TITLE_W + 52, y + 3, 220, 26), 16, argb((220, 222, 224)), "left", touch=False)


SRC6 = ["LFO 1", "LFO 2", "VCA", "VCF", "MOD", "MAN"]
WAVE7 = ["SIN", "TRI", "SQR", "UP", "DOWN", "S&H", "S&G"]


def edit_page(ctx, img, title, columns):
    d = panel_base(img)
    wordmark(img, 640, 25, 30)
    d = ImageDraw.Draw(img)
    for c, (head, rows) in enumerate(columns):
        x0 = 30 + 625 * c
        d.rectangle(sc(x0, 62, x0 + 595, 96), fill=BAR + (255,))
        d.text(sc(x0 + 297, 79), head, font=font("medium", 21), fill=LEGEND + (255,), anchor="mm")
        for r, row in enumerate(rows):
            y = 118 + 62 * r
            if row[0] == "choice":
                choice_row(ctx, d, row[1], row[2], row[3], x0 + 6, y, 584)
            elif row[0] == "knob":
                knob_row(ctx, d, row[1], row[2], x0 + 6, y, bipolar=len(row) > 3)
            elif row[0] == "choice2":                     # two lines of buttons, one choice
                half = (len(row[3]) + 1) // 2
                text(d, x0 + 6, y + 16, row[2], 15, LEGEND, "medium", anchor="lm")
                for line in range(2):
                    labels = row[3][line * half:(line + 1) * half]
                    xx = x0 + 6 + TITLE_W
                    bw = int((584 - TITLE_W - 5 * (half - 1)) / half)
                    for j, t in enumerate(labels):
                        k = line * half + j
                        on = "tb_%s_%d_%d_on.png" % ("".join(ch for ch in row[1] if ch.isalnum()), k, bw)
                        off = on.replace("_on.png", "_off.png")
                        text_button(on, bw, 36, t, True, 13)
                        text_button(off, bw, 36, t, False, 13)
                        rect = (xx + j * (bw + 5), y - 2 + 44 * line, bw, 36)
                        cname = "tb_%s_%d_%d" % (on[:-7], k, len(row[3]))
                        if cname not in ctx.defs:
                            ctx.defs[cname] = component([button("button", on, off, k, len(row[3]), (0, 0, bw, 36))], qlink=False)
                        ctx.children.append(entry("%s %d" % (row[1], k), cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(row[1])))
                        ctx.prev.append(("button", row[1], rect, on, off, k, len(row[3])))
            elif row[0] == "rule":
                d.line(sc(x0 + 6, y - 12, x0 + 590, y - 12), fill=(80, 82, 84, 255), width=SS)


EDIT1 = [("OSC 1 · OSC 2", [("choice", "OSC1 Range", "OSC 1 RANGE", ["16'", "8'", "4'"]),
                            ("choice", "OSC1 PM Source", "OSC 1 PITCH MOD", SRC6),
                            ("choice", "PWM Source", "OSC 1 PWM", SRC6),
                            ("choice", "Key Reset", "KEY RESET", ["OFF", "ON"]),
                            ("choice", "OSC2 Range", "OSC 2 RANGE", ["16'", "8'", "4'"]),
                            ("choice", "OSC2 PM Source", "OSC 2 PITCH MOD", SRC6),
                            ("choice", "Tone Mod Source", "OSC 2 TONE MOD", SRC6),
                            ("knob", "Drift", "DRIFT")]),
         ("LFO 1 · LFO 2", [("choice", "LFO1 Wave", "LFO 1 WAVE", WAVE7),
                            ("choice", "LFO1 Key Sync", "LFO 1 KEY SYNC", ["OFF", "ON"]),
                            ("choice", "LFO1 Mode", "LFO 1 MODE", ["POLY", "MONO"]),
                            ("rule",),
                            ("choice", "LFO2 Wave", "LFO 2 WAVE", WAVE7),
                            ("choice", "LFO2 Key Sync", "LFO 2 KEY SYNC", ["OFF", "ON"]),
                            ("choice", "LFO2 Mode", "LFO 2 MODE", ["POLY", "MONO"])])]
EDIT2 = [("VCF · VCA · POLY", [("choice", "VCF LFO Select", "VCF LFO", ["LFO 1", "LFO 2"]),
                               ("knob", "VCF Velocity", "VCF VELOCITY"),
                               ("knob", "VCA Velocity", "VCA VELOCITY"),
                               ("knob", "Pan Spread", "PAN SPREAD"),
                               ("choice", "Voice Mode", "VOICE MODE", ["POLY", "UNISON 2", "UNISON 4", "UNISON 8", "MONO"]),
                               ("knob", "Bend Range", "BEND RANGE"),
                               ("knob", "Portamento", "PORTAMENTO"),
                               ("choice", "Octave", "OCTAVE", ["-2", "-1", "0", "+1", "+2"])]),
         ("ARP / SEQ", [("choice", "Arp Mode", "ARP MODE", ["UP", "DOWN", "UP-DOWN", "RANDOM", "AS PLAYED"]),
                        ("choice", "Arp Octaves", "ARP OCTAVES", ["1", "2", "3", "4"]),
                        ("choice", "Arp Sync", "ARP CLOCK", ["FREE (RATE)", "MPC TEMPO"]),
                        ("choice2", "Arp Division", "ARP DIVISION", ["1/1", "1/2", "1/2T", "1/4D", "1/4", "1/4T", "1/8D",
                                                                     "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32", "1/32T"]),
                        ("skip",),
                        ("knob", "Arp Rate", "ARP RATE (FREE)"),
                        ("knob", "Volume", "VOLUME")])]


def edit_banks(columns):
    banks = []
    for c, (head, rows) in enumerate(columns):
        names = [r[1] for r in rows if r[0] not in ("rule", "skip")]
        for b in range(0, len(names), 4):
            part = names[b:b + 4]
            first = [i for i, r in enumerate(rows) if r[0] not in ("rule", "skip") and r[1] == part[0]][0]
            last = [i for i, r in enumerate(rows) if r[0] not in ("rule", "skip") and r[1] == part[-1]][0]
            banks.append(((30 + 625 * c, 118 + 62 * first - 8, 595, 62 * (last - first + 1)), part + [None] * (4 - len(part))))
    return banks[:4]


# ------------------------------------------------------------------------------------------------ F5 MOD
def draw_mod(ctx, img, first):
    d = panel_base(img)
    wordmark(img, 640, 25, 30)
    d = ImageDraw.Draw(img)
    d.rectangle(sc(30, 62, 1250, 96), fill=BAR + (255,))
    d.text(sc(640, 79), "MOD  ·  SLOTS %d-%d  (F5 AGAIN: %s)" % (first + 1, first + 4, "5-8" if first == 0 else "1-4"),
           font=font("medium", 21), fill=LEGEND + (255,), anchor="mm")
    for r in range(4):
        k = first + r
        y = 160 + 118 * r
        n = "Mod %d" % (k + 1)
        text(d, 80, y, "%d" % (k + 1), 36, LEGEND, "black")
        for (p, x0, t) in ((n + " Source", 140, "SOURCE"), (n + " Dest", 520, "DESTINATION")):
            text(d, x0, y - 40, t, 14, LEGEND, "medium", anchor="lm")
            d.rounded_rectangle(sc(x0, y - 26, x0 + 330, y + 26), radius=int(6 * SS), fill=LCD_BG + (255,), outline=(8, 8, 9, 255), width=3 * SS)
            place_value(ctx, p, (x0 + 4, y - 22, 322, 44), 24, argb(LCD_INK))
        d.polygon([sc(482, y - 12), sc(504, y), sc(482, y + 12)], fill=LEGEND + (255,))
        text(d, 1000, y - 40, "AMOUNT", 14, LEGEND, "medium")
        place_knob(ctx, d, n + " Amount", 1000, y + 4, 56, bipolar=True)
        place_value(ctx, n + " Amount", (1046, y - 10, 110, 30), 18, argb((220, 222, 224)), "left", touch=False)
        if r < 3:
            d.line(sc(40, y + 59, 1240, y + 59), fill=(70, 72, 74, 255), width=SS)


def mod_banks(first):
    return [((30, 160 + 118 * r - 58, 1220, 116), ["Mod %d Source" % (first + r + 1), "Mod %d Dest" % (first + r + 1),
                                                   "Mod %d Amount" % (first + r + 1), None]) for r in range(4)]


# ------------------------------------------------------------------------------------------------ main
def main():
    pil()
    params_path = os.path.join(ROOT, "build", "params.json")
    if not os.path.isfile(params_path):
        raise SystemExit("build/params.json is missing: run the SDK's tools/build.py . --target native first")
    info = json.load(open(params_path))
    params = {p["name"]: p for p in info["params"]}
    index = {n: p["index"] for n, p in params.items()}
    for f in LEFT_FADERS + RIGHT_FADERS:
        if f[0] not in index:
            raise SystemExit("make_skin.py: no parameter %r" % f[0])

    os.makedirs(OUT, exist_ok=True)
    os.makedirs(PREVIEW, exist_ok=True)
    for d_ in (OUT, PREVIEW):
        for f in os.listdir(d_):
            if f.endswith((".png", ".json")):
                os.remove(os.path.join(d_, f))

    defs, tabs, qmaps, previews = {}, [], [], []
    defs["knob overlay"] = knob_overlay("Unipolar")
    defs["knob overlay bipolar"] = knob_overlay("Bipolar")
    pages = [("ARP · LFO · OSC", 0, 0, draw_left, left_banks()),
             ("POLY · VCF · ENV", 1, 0, draw_right, right_banks()),
             ("PROGRAM", 2, 0, draw_program, program_banks()),
             ("FX", 2, 1, draw_fx, fx_banks()),
             ("EDIT OSC · LFO", 3, 0, lambda c, i: edit_page(c, i, "EDIT", EDIT1), edit_banks(EDIT1)),
             ("EDIT VCF · POLY · ARP", 3, 1, lambda c, i: edit_page(c, i, "EDIT", EDIT2), edit_banks(EDIT2)),
             ("MOD 1-4", 4, 0, lambda c, i: draw_mod(c, i, 0), mod_banks(0)),
             ("MOD 5-8", 4, 1, lambda c, i: draw_mod(c, i, 4), mod_banks(4))]
    for (name, fn, sub, draw, banks) in pages:
        img = Image.new("RGBA", (W * SS, H * SS), METAL + (255,))
        ctx = Ctx(index, params, defs)
        start = len(PREV_COND)
        draw(ctx, img)
        slug = "".join(ch if ch.isalnum() else "_" for ch in name.lower()).strip("_")
        while "__" in slug:
            slug = slug.replace("__", "_")
        bg_name = "page_%s.png" % slug
        img.resize((W, H), Image.LANCZOS).convert("RGB").save(os.path.join(OUT, bg_name), optimize=True)
        root = obj(("version", 2), ("actions", []),
                   ("backgroundData", obj(("version", 1), ("focussed", obj(("version", 1), ("colour", argb(METAL)), ("image", ""))),
                                          ("unfocussed", obj(("version", 1), ("colour", argb(METAL)), ("image", ""))))),
                   ("ignoreMousePresses", False), ("disableCoarseDataWheel", False),
                   ("componentsData", [image("panel", bg_name, (0, 0, W, H))] + ctx.children))
        tabs.append(obj(("version", 1), ("tabName", name), ("fnKeyIndex", fn), ("fnKeySubIndex", sub),
                        ("componentDefinition", root),
                        ("qlinkBoundsData", ["%d %d %d %d" % tuple(round(v) for v in r) for r, _ in banks])))
        ql = {}
        for b, (_, names) in enumerate(banks):
            for c, n in enumerate(names):
                ql[13 + c - 4 * b] = index[n] if n else -1
        qmaps.append(obj(("Tab", fn + 1), ("SubTab", sub + 1), ("Bank Direction", "RowTopDown"),
                         ("Q-Links", O([("Q-Link %d" % q, ql.get(q, -1)) for q in range(1, 17)]))))
        previews.append((bg_name, ctx.prev, PREV_COND[start:]))

    tui = obj(("pageData", obj(
        ("version", 1),
        ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                     ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]))),
        ("replacementStrings", []),
        ("info", obj(("version", 1), ("type", "CompleteDescription"))),
        ("tabs", tabs))))
    open(os.path.join(OUT, "TUI.json"), "w").write(dumps(tui) + "\n")
    program_qlinks = ["VCF Freq", "VCF Res", "VCF Env", "VCF LFO", "OSC1 Pitch Mod", "OSC1 PWM", "OSC2 Tone Mod", "OSC2 Level",
                      "LFO1 Rate", "LFO2 Rate", "Unison Detune", "Noise Level", "VCA Attack", "VCA Decay", "VCA Sustain", "VCA Release"]
    qfile = obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
                ("Screen Mode Q-Links", obj(("version", 4), ("map", qmaps))),
                ("Program Mode Q-Links", O([("Q-Link %d" % (i + 1), index[n]) for i, n in enumerate(program_qlinks)])))
    open(os.path.join(OUT, "Q-Links.json"), "w").write(dumps(qfile) + "\n")
    make_previews(previews, params)
    n_png = len([f for f in os.listdir(OUT) if f.endswith(".png")])
    big = max(Image.open(os.path.join(OUT, f)).size[1] for f in os.listdir(OUT) if f.endswith(".png"))
    print("skins/: %d pages, %d components, %d images (tallest %d px); previews in preview/" % (len(tabs), len(defs), n_png, big))


def cond_true(cond, by_index):
    _, k, n, p = cond.split("/")
    v = by_index[int(p.split()[1])]["default"]
    return int(round(v * (int(n) - 1))) == int(k)


def make_previews(previews, params):
    by_index = {p["index"]: p for p in params.values()}
    for n, (bg_name, items, conds) in enumerate(previews):
        img = Image.open(os.path.join(OUT, bg_name)).convert("RGBA")
        d = ImageDraw.Draw(img)
        for it in items:
            kind, p, rect = it[0], it[1], it[2]
            x, y, w, h = [int(round(v)) for v in rect]
            v = params[p]["default"] if p in params else 0
            if kind == "knob":
                s = Image.open(os.path.join(OUT, it[3]))
                f = int(round(v * (it[4] - 1)))
                img.alpha_composite(s.crop((0, f * w, w, f * w + w)), (x, y))
            elif kind == "fader":
                s = Image.open(os.path.join(OUT, it[3]))
                frames = it[4]
                fh = s.size[1] // frames
                f = int(round(v * (frames - 1)))
                img.alpha_composite(s.crop((0, f * fh, s.size[0], f * fh + fh)), (x, y))
            elif kind == "button":
                on, off, k, nn = it[3], it[4], it[5], it[6]
                lit = (v > 0.5) if nn == 1 else int(round(v * (nn - 1))) == k
                img.alpha_composite(Image.open(os.path.join(OUT, on if lit else off)), (x, y))
            elif kind == "value":
                size, colour, just = it[3], it[4], it[5]
                col = tuple(int(colour[i:i + 2], 16) for i in (2, 4, 6))
                f = ImageFont.truetype(font_path("bold"), int(size * 0.95))
                t = params[p]["display"]
                if just.startswith("left"):
                    d.text((x + 2, y + h / 2), t, font=f, fill=col, anchor="lm")
                else:
                    d.text((x + w / 2, y + h / 2), t, font=f, fill=col, anchor="mm")
        for (file, rect, cond) in conds:
            if cond_true(cond, by_index):
                img.alpha_composite(Image.open(os.path.join(OUT, file)), (int(round(rect[0])), int(round(rect[1]))))
        img.convert("RGB").save(os.path.join(PREVIEW, "%02d_%s" % (n + 1, bg_name[5:])))


if __name__ == "__main__":
    main()
