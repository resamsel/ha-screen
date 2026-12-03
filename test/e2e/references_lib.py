"""Reference screenshots (issue #20): compare the board's screen with a stored image.

References live in test/e2e/references/<name>.png, named by the screen, the screenshot size
(the board's orientation) and the theme. Regions that change by themselves (live values, the
status line) are masked through references/masks.json. A failed comparison writes the screenshot
and a diff image to test/e2e/out/.
"""
import json
import os

from PIL import Image, ImageChops, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
REFS = os.path.join(HERE, "references")
OUT = os.path.join(HERE, "out")
TOLERANCE = 0.01      # share of (unmasked) pixels that may differ
PIXEL = 24            # per-channel difference that counts as different


def theme(img):
    """'dark' or 'light' by the mean brightness of the screen."""
    g = img.convert("L")
    return "light" if sum(g.getdata()) / (g.size[0] * g.size[1]) > 110 else "dark"


def ref_name(screen, img):
    return "%s-%dx%d-%s" % (screen, img.size[0], img.size[1], theme(img))


def _masks(name):
    try:
        with open(os.path.join(REFS, "masks.json")) as f:
            m = json.load(f)
    except OSError:
        return []
    return m.get("*", []) + m.get(name, [])


def _masked(img, boxes):
    img = img.copy()
    d = ImageDraw.Draw(img)
    for x1, y1, x2, y2 in boxes:
        d.rectangle((x1, y1, x2, y2), fill=(255, 0, 255))
    return img


def diff_share(a, b, boxes=()):
    """Share of pixels outside the masks that differ by more than PIXEL in any channel."""
    d = ImageChops.difference(_masked(a, boxes), _masked(b, boxes))
    bad = sum(1 for p in d.getdata() if max(p) > PIXEL)
    return bad / (a.size[0] * a.size[1]), d


def check(img, screen, update=False):
    """Returns None when img matches its reference (or it was written), else a message."""
    name = ref_name(screen, img)
    path = os.path.join(REFS, name + ".png")
    if update:
        os.makedirs(REFS, exist_ok=True)
        img.save(path)
        return None
    if not os.path.exists(path):
        return "no reference %s.png (run with --update-references)" % name
    ref = Image.open(path).convert("RGB")
    if ref.size != img.size:
        return "%s: size %s, reference %s" % (name, img.size, ref.size)
    share, d = diff_share(ref, img, _masks(name))
    if share <= TOLERANCE:
        return None
    os.makedirs(OUT, exist_ok=True)
    img.save(os.path.join(OUT, name + ".png"))
    d.point(lambda v: 255 if v > PIXEL else 0).save(os.path.join(OUT, name + "-diff.png"))
    return "%s: %.1f %% of the pixels differ (see test/e2e/out/)" % (name, share * 100)
