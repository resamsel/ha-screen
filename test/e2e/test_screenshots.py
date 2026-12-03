"""Reference screenshots of every screen (issue #20): the layout drifting (icons, padding, text)
fails the test. Needs references: write them once on a known-good build with

  pytest test/e2e/test_screenshots.py --port <port> --update-references

then review the images in test/e2e/references/ and commit them. Mask what changes by itself
(clock, live values) in references/masks.json. Pages and config screens that don't exist on the
board are skipped.
"""
import pytest

from references_lib import check

MAX_PAGES = 12
CONFIG_SCREENS = range(5)     # list, display, presentation, night, firmware


def compare(request, img, screen):
    msg = check(img, screen, request.config.getoption("--update-references"))
    if msg and msg.startswith("no reference"):
        pytest.skip(msg)
    assert msg is None, msg


@pytest.mark.parametrize("n", range(MAX_PAGES))
def test_main_page(request, dev, n):
    dev.page(n)
    first = dev.screenshot()
    if n and not _differs_from_first(dev, first):
        pytest.skip("no page %d on this board" % n)
    compare(request, first, "main-page%d" % n)


def _differs_from_first(dev, img):
    """Assumption, unverified on a board: asking for a page that doesn't exist leaves page 0
    (or the current page) showing, so a screenshot identical to page 0 means "no such page"."""
    from device import diff_ratio
    dev.page(0)
    zero = dev.screenshot()
    return diff_ratio(zero, img) > 0.005


@pytest.mark.parametrize("n", CONFIG_SCREENS)
def test_config_screen(request, dev, n):
    dev.cfg(n)
    compare(request, dev.screenshot(), "config-%d" % n)
