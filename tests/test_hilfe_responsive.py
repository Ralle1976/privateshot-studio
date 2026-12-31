"""Responsive layout, overflow, sticky-anchor, touch-target, and dark-mode E2E tests for PrivateShot_Hilfe.html (#56)."""

from __future__ import annotations

import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
HELP_HTML = ROOT / "PrivateShot_Hilfe.html"

VIEWPORTS = [
    ("phone_portrait", 393, 852, True),
    ("phone_landscape", 852, 393, True),
    ("tablet_portrait", 820, 1180, True),
    ("tablet_landscape", 1180, 820, True),
    ("laptop_wrapped_nav", 1320, 900, False),
    ("desktop_fhd", 1920, 1080, False),
    ("desktop_qhd", 2560, 1440, False),
]

ANCHORS = ("#betrieb", "#sicherheit", "#shortcuts", "#audit", "#dateiwaechter")


def test_help_html_declares_viewport_fit_safe_areas_tables_and_dark_mode() -> None:
    html = HELP_HTML.read_text(encoding="utf-8")
    assert "viewport-fit=cover" in html
    assert "env(safe-area-inset-left)" in html
    assert "env(safe-area-inset-right)" in html
    assert "@media (prefers-color-scheme: dark)" in html
    assert "scroll-margin-top:" in html
    assert html.count('<div class="table-wrap"') == html.count("<table>") == 4
    assert "transition: all" not in html


def test_help_html_scroll_margin_covers_the_wrapped_topbar() -> None:
    """From 1281 px the sticky topbar wraps its nav and grows past the base margin (#56)."""
    html = HELP_HTML.read_text(encoding="utf-8")
    band = re.search(
        r"@media \(min-width: 1281px\) and \(max-width: (\d+)px\) \{\s*"
        r"section\[id\], \[id\] \{ scroll-margin-top: (\d+)px; \}",
        html,
    )
    assert band, "no scroll-margin band for the wrapped topbar"
    assert int(band.group(1)) >= 1360, "the band stops before the widths the topbar wraps in"
    assert int(band.group(2)) >= 172, "the margin does not cover the wrapped topbar"


def test_help_html_zero_overflow_anchors_touch_and_dark_mode_playwright() -> None:
    playwright = pytest.importorskip("playwright.sync_api")
    html_url = HELP_HTML.resolve().as_uri()

    with playwright.sync_playwright() as p:
        browser = p.chromium.launch(args=["--mute-audio"])
        try:
            for scheme in ("light", "dark"):
                for name, w, h, is_touch_viewport in VIEWPORTS:
                    ctx = browser.new_context(
                        viewport={"width": w, "height": h},
                        color_scheme=scheme,
                    )
                    page = ctx.new_page()
                    page.goto(html_url, wait_until="load")

                    base = page.evaluate(
                        """() => {
                            const de = document.documentElement;
                            const bodyStyle = getComputedStyle(document.body);
                            const navHeights = [...document.querySelectorAll('nav a')].map(
                                a => Math.round(a.getBoundingClientRect().height)
                            );
                            const tableWrapCount = document.querySelectorAll('.table-wrap > table').length;
                            const totalTables = document.querySelectorAll('table').length;
                            return {
                                overflowX: de.scrollWidth - de.clientWidth,
                                minNavH: Math.min(...navHeights),
                                bg: bodyStyle.backgroundColor,
                                color: bodyStyle.color,
                                tableWrapCount,
                                totalTables,
                            };
                        }"""
                    )
                    assert base["overflowX"] == 0, f"{scheme}/{name} ({w}x{h}): overflowX={base['overflowX']}"
                    assert base["tableWrapCount"] == base["totalTables"] == 4
                    if is_touch_viewport:
                        assert base["minNavH"] >= 44, f"{scheme}/{name}: nav link height {base['minNavH']} < 44px"
                    if scheme == "dark":
                        assert base["bg"] == "rgb(24, 25, 28)", f"dark bg mismatch: {base['bg']}"
                        assert base["color"] == "rgb(243, 244, 246)", f"dark fg mismatch: {base['color']}"
                    else:
                        assert base["bg"] == "rgb(243, 244, 246)", f"light bg mismatch: {base['bg']}"

                    for anchor in ANCHORS:
                        page.goto(html_url + anchor, wait_until="load")
                        chk = page.evaluate(
                            """(sel) => {
                                const de = document.documentElement;
                                const topbar = document.querySelector('.topbar');
                                const tbPos = getComputedStyle(topbar).position;
                                const tbRect = topbar.getBoundingClientRect();
                                const h2 = document.querySelector(sel + ' h2');
                                const h2Rect = h2.getBoundingClientRect();
                                const hitX = Math.min(window.innerWidth - 4, Math.max(4, h2Rect.left + 12));
                                const hitY = Math.min(window.innerHeight - 4, Math.max(4, h2Rect.top + h2Rect.height * 0.5));
                                const topEl = document.elementFromPoint(hitX, hitY);
                                const hitInsideTopbar = topEl ? Boolean(topEl.closest('.topbar')) : false;
                                return {
                                    overflowX: de.scrollWidth - de.clientWidth,
                                    tbPos,
                                    tbBottom: Math.round(tbRect.bottom),
                                    h2Top: Math.round(h2Rect.top),
                                    hitInsideTopbar,
                                };
                            }""",
                            anchor,
                        )
                        assert chk["overflowX"] == 0, f"{scheme}/{name}{anchor}: overflowX={chk['overflowX']}"
                        assert not chk["hitInsideTopbar"], (
                            f"{scheme}/{name}{anchor}: .topbar covers heading (pos={chk['tbPos']}, "
                            f"tbBottom={chk['tbBottom']}, h2Top={chk['h2Top']})"
                        )
                        if chk["tbPos"] == "sticky":
                            assert chk["h2Top"] >= chk["tbBottom"], (
                                f"{scheme}/{name}{anchor}: sticky topbar bottom {chk['tbBottom']} > h2 top {chk['h2Top']}"
                            )
                        else:
                            assert chk["h2Top"] >= 0, f"{scheme}/{name}{anchor}: h2 clipped above viewport ({chk['h2Top']})"
                    ctx.close()
        finally:
            browser.close()
