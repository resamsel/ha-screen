"""Reference screenshots of every screen in both themes and orientations (issue #20): the layout
drifting (icons, padding, text) fails the test. Write the references once on a known-good build

  pytest test/e2e/test_screenshots.py --port <port> --update-references

then review the images in test/e2e/references/ and commit them. Mask what changes by itself
(clock, live values) in references/masks.json. Without a reference a test is skipped, and so is
a page the board doesn't have.

Unlike the rest of the suite this changes the board: it switches the theme (M<n>: written to HA's
theme helper, like the config panel's button) and the orientation (R<n>), and puts both back at
the end. Auto-rotate would turn the screen back by itself: switch it off first.
"""
import pytest

from device import diff_ratio
from references_lib import check, theme

MAX_PAGES = 12
CONFIG_SCREENS = range(5)     # list, display, presentation, night, firmware
VARIANTS = [(o, t) for o in ("portrait", "landscape") for t in ("dark", "light")]
_last = {}                    # the previous page's screenshot, to tell a missing page


@pytest.fixture(scope="module", params=VARIANTS, ids=["-".join(v) for v in VARIANTS])
def variant(request, dev):
    """Puts the board in this orientation and theme for the module's tests that use it; the
    original ones come back afterwards."""
    start = dev.screenshot()
    was_light, was_land = theme(start) == "light", start.size[0] > start.size[1]
    orient, th = request.param
    dev.theme(th == "light")
    dev.rot(1 if orient == "landscape" else 0)
    dev.close_cfg()
    _last.clear()
    yield request.param
    dev.theme(was_light)
    dev.rot(1 if was_land else 0)


def compare(request, img, screen):
    msg = check(img, screen, request.config.getoption("--update-references"))
    if msg and msg.startswith("no reference"):
        pytest.skip(msg)
    assert msg is None, msg


@pytest.mark.parametrize("n", range(MAX_PAGES))
def test_main_page(request, dev, variant, n):
    dev.page(n)
    img = dev.screenshot()
    # Assumption, unverified for every board: a page the board doesn't have repeats the one
    # before it, so a screenshot like the previous page's means "no such page".
    prev = _last.get(variant)
    _last[variant] = img
    if n and prev is not None and diff_ratio(prev, img) < 0.001:
        pytest.skip("no page %d on this board" % n)
    compare(request, img, "main-page%d" % n)


@pytest.mark.parametrize("n", CONFIG_SCREENS)
def test_config_screen(request, dev, variant, n):
    dev.cfg(n)
    compare(request, dev.screenshot(), "config-%d" % n)
