#!/usr/bin/env python3
"""Lysview - builds the car app.

  python build.py            build/pkg: the app folder as it sits on the unit
  python build.py usb <XX>   the same, then build/usb: the VBF for a USB stick. XX: two capital letters,
                             higher than any that were installed before
  python build.py fake30     build/fake30/pkg, for tests/test_unit.py: a stand-in takes the place of view/graph30.c

Needs `pip install ziglang pillow certifi`."""
import glob
import math
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import certifi
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "ihu"))
import manifest  # noqa: E402
import toolchain  # noqa: E402

SDK = os.path.join(HERE, "ihu", "openihu")
FAKE30 = sys.argv[1:] == ["fake30"]
OUT = os.path.join(HERE, "build", *["fake30"] * FAKE30)
PKG = os.path.join(OUT, "pkg")
CONF = manifest.read_conf(os.path.join(HERE, "app.conf"))

# FFmpeg's H.264 decoder, for a 3.0: of FFmpeg only what is needed for it, and ihu/h264 in place of the rest
FF = os.path.join(HERE, "third_party", "ffmpeg")
FF_PORT = os.path.join(HERE, "ihu", "h264")
FF_FLAGS = ["-w", "-ffunction-sections", "-fdata-sections", "-I" + os.path.join(FF_PORT, "libc"), "-I" + os.path.join(HERE, "ihu", "libc"), "-DHAVE_AV_CONFIG_H",
            "-I" + FF_PORT, "-I" + FF, "-mfpu=neon",
            "-include", os.path.join(FF_PORT, "libc", "port.h")]
_LAVC, _LAVU, _ARM = os.path.join(FF, "libavcodec"), os.path.join(FF, "libavutil"), os.path.join(FF, "libavcodec", "arm")
FF_SOURCES = [os.path.join(_LAVC, f) for f in (
    "cabac.c", "golomb.c", "h264_cabac.c", "h264_cavlc.c", "h264_direct.c", "h264_loopfilter.c", "h264_mb.c", "h264_parse.c",
    "h264_picture.c", "h264_ps.c", "h264_refs.c", "h264_slice.c", "h264chroma.c", "h264data.c", "h264dec.c", "h264dsp.c",
    "h264idct.c", "h264pred.c", "h264qpel.c", "h2645_parse.c", "h2645_vui.c", "h2645data.c", "mathtables.c", "refstruct.c",
    "startcode.c", "videodsp.c", "vlc.c")]
FF_SOURCES += [os.path.join(_LAVU, f) for f in ("log2_tab.c", "reverse.c")]
FF_SOURCES += [os.path.join(_ARM, f) for f in (
    "h264chroma_init_arm.c", "h264pred_init_arm.c", "h264qpel_init_arm.c", "videodsp_init_arm.c", "videodsp_init_armv5te.c",
    "h264cmc_neon.S", "h264dsp_neon.S", "h264idct_neon.S", "h264pred_neon.S", "h264qpel_neon.S", "hpeldsp_neon.S", "neon.S",
    "videodsp_armv5te.S")]
FF_SOURCES += [os.path.join(FF_PORT, f) for f in ("deblock.c", "h264.c", "arm.S", "cabac_arm.S", "mem.S")]


def compile_all(cc, flags, sources, objdir):
    """compiles all of them, several at a time; returns the objects"""
    def one(src):
        obj = os.path.join(objdir, os.path.splitext(os.path.basename(src))[0] + ".o")
        r = subprocess.run(cc + flags + ["-c", "-o", obj, src], capture_output=True, text=True)
        return obj, r.returncode, r.stderr.strip()
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        done = list(pool.map(one, sources))
    for _, _, said in done:
        if said: print(said)
    if any(bad for _, bad, _ in done):
        sys.exit("FAILED")
    return [obj for obj, _, _ in done]


def program():
    """Lysview.exe, the window, and Web.exe, the browser"""
    tc = toolchain.Ihu(SDK, OUT)
    view, web = os.path.join(HERE, "view"), os.path.join(HERE, "web")
    tc.imports("coredll", [os.path.join(SDK, "spec", "coredll.spec"), os.path.join(view, "coredll_more.spec")])
    flags = tc.cflags + ["-Wall", "-Wextra", "-Wframe-larger-than=3900", "-I" + os.path.join(HERE, "ihu", "libc"), "-ffile-prefix-map=%s=." % HERE, '-DAPP_VERSION="%s"' % CONF["VersionName"]]
    exes = []
    shutil.rmtree(os.path.join(OUT, "ff"), ignore_errors=True)
    os.makedirs(os.path.join(OUT, "ff"))
    ff = compile_all(tc.cc, tc.cflags + ["-ffile-prefix-map=%s=." % HERE] + FF_FLAGS, FF_SOURCES, os.path.join(OUT, "ff"))
    for exe, folder, libs, more in ((CONF["ViewProcess"], view, "qt", []), ("Web.exe", web, "webqt", [os.path.join(view, "util.c"), os.path.join(view, "rt_div.c")])):
        tc.cxx_imports(libs, os.path.join(folder, "qt.imports"))
        objdir = os.path.join(OUT, os.path.basename(folder))
        shutil.rmtree(objdir, ignore_errors=True)
        os.makedirs(objdir)
        mine = [os.path.join(HERE, "tests", "fake_graph30.c") if FAKE30 and os.path.basename(f) == "graph30.c" else f for f in sorted(glob.glob(folder + "/*.c"))]
        c = compile_all(tc.cc, flags, mine + more, objdir)
        cxx = compile_all(tc.cxx, flags + tc.cxxflags, sorted(glob.glob(folder + "/*.cpp")), objdir)
        exes.append(tc.link(exe, c + cxx + (ff if folder == view else []), ["coredll", libs]))
    return exes


def glyph(name, colour="#ffffff"):
    """a picture of 64 x 64 for a tile or a round button, drawn eight times as large"""
    k = 8
    pic = Image.new("RGBA", (64 * k, 64 * k))
    d = ImageDraw.Draw(pic)
    clear = (0, 0, 0, 0)
    def line(*p, w=5, close=False):
        p = [(x * k, y * k) for x, y in p] + ([(p[0][0] * k, p[0][1] * k)] if close else [])
        d.line(p, fill=colour, width=w * k, joint="curve")
        for x, y in p: d.ellipse([x - w * k / 2, y - w * k / 2, x + w * k / 2, y + w * k / 2], fill=colour)
    def ring(x, y, r, w=5): d.ellipse([(x - r) * k, (y - r) * k, (x + r) * k, (y + r) * k], outline=colour, width=w * k)
    def dot(x, y, r, c=colour): d.ellipse([(x - r) * k, (y - r) * k, (x + r) * k, (y + r) * k], fill=c)
    def box(x0, y0, x1, y1, r, c=colour): d.rounded_rectangle([x0 * k, y0 * k, x1 * k, y1 * k], r * k, fill=c)
    def shape(*p, c=colour): d.polygon([(x * k, y * k) for x, y in p], fill=c)
    if name == "web":
        ring(32, 32, 24, 4); d.ellipse([22 * k, 8 * k, 42 * k, 56 * k], outline=colour, width=4 * k); line((9, 32), (55, 32), w=4)
    elif name == "news":
        box(8, 12, 56, 52, 6); box(14, 19, 32, 34, 2, clear)
        for x0, x1, y in ((37, 50, 19), (37, 50, 28), (14, 50, 39)): box(x0, y, x1, y + 5, 2, clear)
    elif name == "wiki":
        line((8, 17), (20, 50), (31, 24), w=5); line((29, 17), (43, 50), (56, 17), w=5)
    elif name == "video":
        box(6, 14, 58, 50, 12); shape((26, 22), (26, 42), (43, 32), c=clear)
    elif name == "game":
        for i in range(9): box(10 + i % 3 * 16, 10 + i // 3 * 16, 22 + i % 3 * 16, 22 + i // 3 * 16, 3, colour if i % 2 else (255, 255, 255, 90))
    elif name in ("phone", "phone_dark"):
        box(17, 5, 47, 59, 7); box(21, 12, 43, 48, 2, clear); dot(32, 53.5, 2.5, clear)
    elif name == "home":
        for x, y in ((9, 9), (35, 9), (9, 35), (35, 35)): box(x, y, x + 20, y + 20, 5)
    elif name == "sites":
        for y in (16, 32, 48): dot(13, y, 4); line((25, y), (53, y))
    elif name == "search":
        ring(27, 27, 18); line((41, 41), (54, 54), w=7)
    elif name == "stop": line((16, 16), (48, 48), w=6); line((48, 16), (16, 48), w=6)
    elif name == "reload":
        d.arc([11 * k, 11 * k, 53 * k, 53 * k], 20, 310, fill=colour, width=6 * k); shape((41, 22), (57, 24), (53, 8))
    else:
        turn = {"back": 0, "up": 1, "forward": 2, "down": 3}[name]
        arrow = [(40, 12), (20, 32), (40, 52)]
        for _ in range(turn): arrow = [(64 - y, x) for x, y in arrow]
        line(*arrow, w=7)
    return pic.resize((64, 64), Image.LANCZOS)


GLYPHS = ("web", "news", "wiki", "video", "game", "phone", "home", "sites", "search", "stop", "reload", "back", "up", "forward", "down")


def curve(*points, steps=24):
    """a smooth line through the points (Catmull-Rom)"""
    p, out = [points[0], *points, points[-1]], []
    for i in range(1, len(p) - 2):
        for n in range(steps):
            t = n / steps
            out.append(tuple(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - e) * t * t + (3 * b - a - 3 * c + e) * t ** 3) for a, b, c, e in zip(p[i - 1], p[i], p[i + 1], p[i + 2])))
    return out + [points[-1]]


def car():
    """the dark car on the big tile, from the side, with light along its roof"""
    k, w, h = 4, 330, 130
    body = curve((6, 92), (10, 72), (34, 60), (84, 52), (128, 24), (176, 13), (226, 18), (268, 44), (312, 54), (324, 74), (322, 94))
    pic = Image.new("RGBA", (w * k, h * k))
    d = ImageDraw.Draw(pic)
    big = lambda p: [(x * k, y * k) for x, y in p]
    d.ellipse([10 * k, 104 * k, 322 * k, 124 * k], fill=(0, 0, 0, 150))
    d.polygon(big(body + [(322, 100), (6, 100)]), fill="#3b3b44")
    d.polygon(big(curve((8, 76), (90, 68), (200, 64), (324, 72)) + [(322, 100), (6, 100)]), fill="#1b1b20")
    d.polygon(big(curve((100, 53), (132, 31), (172, 21)) + [(174, 52)]), fill="#0b0b0e")
    d.polygon(big([(181, 52), (179, 21)] + curve((179, 21), (222, 25), (254, 48)) + [(254, 50)]), fill="#0b0b0e")
    d.line(big(body[24:-24]), fill="#c9c9d6", width=2 * k, joint="curve")
    d.line(big(curve((26, 74), (120, 66), (220, 65), (312, 72))), fill="#6d6d7c", width=k, joint="curve")
    d.polygon(big([(10, 74), (34, 66), (40, 70), (14, 80)]), fill="#e9e9f5")
    d.polygon(big([(322, 72), (300, 67), (300, 71), (323, 78)]), fill="#6a58ea")
    for x in (70, 262):
        for r, c in ((27, "#0b0b0e"), (22, "#2b2b32"), (17, "#0b0b0e")): d.ellipse([(x - r) * k, (94 - r) * k, (x + r) * k, (94 + r) * k], fill=c)
        for i in range(5):
            t = i * math.tau / 5
            d.line(big([(x, 94), (x + 17 * math.cos(t), 94 + 17 * math.sin(t))]), fill="#8c8c9a", width=3 * k)
    return pic.resize((w, h), Image.LANCZOS)


def icon(side, share):
    """the app: a car from the front, in white on glossy black. share: how much of the canvas it takes"""
    k, n = 8, 128
    edge = Image.new("L", (n * k, n * k))
    ImageDraw.Draw(edge).rounded_rectangle([0, 0, n * k - 1, n * k - 1], 30 * k, fill=255)
    down = Image.linear_gradient("L").resize((n * k, n * k))
    pic = Image.composite(Image.new("RGB", down.size, "#141416"), Image.new("RGB", down.size, "#77777d"), down.point(lambda v: min(255, v * 2))).convert("RGBA")
    d = ImageDraw.Draw(pic)
    d.polygon([(x * k, y * k) for x, y in curve((0, 62), (64, 70), (128, 62)) + [(128, 128), (0, 128)]], fill="#111113")      # the shine ends here
    big = lambda *p: [(x * k, y * k) for x, y in p]
    both = lambda *p: list(p) + [(128 - x, y) for x, y in reversed(p)]
    white = "#ffffff"
    d.polygon(big(*both((28, 64), (36, 57), (44, 38), (50, 34))), fill=white)                       # roof and pillars
    d.polygon(big(*both((42, 56), (49, 40), (52, 39))), fill="#38383c")                             # windscreen
    for m in (lambda x: x, lambda x: 128 - x): d.polygon(big(*[(m(x), y) for x, y in ((21, 49), (32, 49), (35, 57), (24, 56))]), fill=white)      # mirrors
    d.rounded_rectangle([24 * k, 57 * k, 104 * k, 88 * k], 9 * k, fill=white)
    for x in (27, 86): d.rounded_rectangle([x * k, 80 * k, (x + 15) * k, 97 * k], 4 * k, fill=white)      # tyres
    for m in (lambda x: x, lambda x: 128 - x): d.polygon(big(*[(m(x), y) for x, y in ((30, 64), (46, 69), (44, 74), (32, 72))]), fill="#111113")      # lamps
    d.rounded_rectangle([50 * k, 69 * k, 78 * k, 74 * k], 2 * k, fill="#111113")
    d.rounded_rectangle([42 * k, 79 * k, 86 * k, 83 * k], 2 * k, fill="#111113")
    pic.putalpha(edge)
    inner = round(side * share)
    canvas = Image.new("RGBA", (side, side))
    canvas.paste(pic.resize((inner, inner), Image.LANCZOS), ((side - inner) // 2,) * 2)
    return canvas


def package():
    exes = program()
    shutil.rmtree(PKG, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, "qml"), os.path.join(PKG, "qml"))
    for name, side, share in (("app_pane", 84, 0.68), ("icon", 84, 0.68), ("mini", 80, 0.8), ("tile_icon", 176, 0.8)):
        icon(side, share).save(os.path.join(PKG, name + ".png"))
    for name in GLYPHS:
        glyph(name).save(os.path.join(PKG, "qml", name + ".png"))
    glyph("phone_dark", "#131315").save(os.path.join(PKG, "qml", "phone_dark.png"))
    car().save(os.path.join(PKG, "qml", "car.png"))
    for exe in exes:
        shutil.copy(exe, PKG)
    shutil.copy(certifi.where(), os.path.join(PKG, "ca.pem"))      # Mozilla's list of who may vouch for a web site
    os.makedirs(os.path.join(PKG, "licenses"))
    shutil.copy(os.path.join(HERE, "LICENSE"), os.path.join(PKG, "licenses", "GPL-2.0.txt"))
    shutil.copy(os.path.join(HERE, "ihu", "openihu", "LICENSE"), os.path.join(PKG, "licenses", "openihu.txt"))
    shutil.copy(os.path.join(FF, "COPYING.LGPLv2.1"), os.path.join(PKG, "licenses", "ffmpeg.txt"))
    shutil.copy(os.path.join(HERE, "NOTICE.txt"), os.path.join(PKG, "licenses"))
    manifest.write_manifest(CONF, os.path.join(PKG, "ManifestFile.ini"))
    print("package folder %s (%d kB)" % (PKG, sum(os.path.getsize(f) for f in glob.glob(PKG + "/**/*.*", recursive=True)) // 1024))


def usb(letters):
    """build/usb: the one file for a USB stick, with the app and its icons"""
    out = os.path.join(OUT, "usb")
    shutil.rmtree(out, ignore_errors=True)
    subprocess.check_call([sys.executable, os.path.join(HERE, "ihu", "vbf.py"), "pack", PKG, out, "--sw-version", letters, "--app-version", CONF["VersionName"]])


if __name__ == "__main__":
    if not FAKE30 and (len(sys.argv) not in (1, 3) or sys.argv[1:2] not in ([], ["usb"]) or (sys.argv[1:] and not re.fullmatch("[A-Z]{2}", sys.argv[2]))):
        sys.exit(__doc__)
    package()
    if sys.argv[2:]: usb(sys.argv[2])
