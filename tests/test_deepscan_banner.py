"""The deep scan leaves the banner of the learning step alone.

The deep scan with its own model runs on a worker thread and reports when it is
done. By then the screen may show the warning that a learning step stayed in RAM,
or a newer image. The report used to write over that banner ("discarded") and to
empty it when it applied its findings, so the warning was gone before the user
read it. The scan owns its indicator while it runs and a toast when a scan the
user clicked for is discarded - it never writes the banner.

These tests read the scan's source and, where there is a C++ compiler, build the
function that takes the report and run it. They also hold where the toast's
default duration stands: the scan lies before the toast's definition in the
unit, so its call builds only with the default on the first declaration.
"""
from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import pytest

from tests.app_source import NATIVE
from tests.test_learn_warning import _block
from tests.test_ui_string_catalog import ROW, code_without_comments

ROOT = Path(__file__).resolve().parents[1]

DONE_HEAD = "static void OnLfmDeepScanDone(HWND hwnd, int gen, const PS_DeepScanReport* rep_ptr) {"
SAID = "if (!was_auto) ShowAppToast(ui::Str(ui::UiKey::DeepScanDiscarded), false, "
TOAST = "void ShowAppToast("

SOURCES = {
    "deepscan": (NATIVE / "win32_lfm_deepscan.h").read_text(encoding="utf-8"),
    "catalog": (NATIVE / "ui_strings.cpp").read_text(encoding="utf-8"),
    "state": (NATIVE / "win32_app_state.h").read_text(encoding="utf-8"),
    "unit": (NATIVE / "main_win32.cpp").read_text(encoding="utf-8"),
    "actions": (NATIVE / "win32_studio_actions.h").read_text(encoding="utf-8"),
}


def _guard_the_scan_writes_no_banner(src: dict[str, str]) -> None:
    """Neither its own text nor an empty one: the banner is the learning step's or the image path's."""
    code = code_without_comments(src["deepscan"])
    assert "last_learn_banner" not in code, "the deep scan writes the banner of the learning step"


def _guard_a_discarded_scan_is_said(src: dict[str, str]) -> None:
    """A scan the user clicked for that is discarded is said in a toast; a scan nobody clicked is not."""
    stale = _block(src["deepscan"], DONE_HEAD, "\n}\n").split("if (stale) {", 1)[1]
    assert SAID in stale, "a discarded scan the user clicked for is not said"
    assert "++g_lfm_done_discarded;" in stale, "a discarded scan is no longer counted"


def _guard_the_catalog_carries_the_toast(src: dict[str, str]) -> None:
    """The toast is text of the catalog, in German and in English, and takes no argument."""
    block = src["catalog"].split("constexpr Row kRows[] = {", 1)[1].split("};", 1)[0]
    catalog = {key: (german, english) for german, english, key in ROW.findall(block)}
    assert "DeepScanDiscarded" in catalog, "the catalog has no row for the toast"
    german, english = catalog["DeepScanDiscarded"]
    assert "verworfen" in german and "discarded" in english, "the toast does not say in both languages that it was discarded"
    assert "{" not in german and "{" not in english, "the toast takes an argument nobody fills"


def _guard_the_toast_default_comes_first(src: dict[str, str]) -> None:
    """A call with two arguments builds only where the default duration was declared before it."""
    unit = src["unit"]
    declaration, scan, definition = (
        unit.index(line)
        for line in ('#include "win32_app_state.h"', '#include "win32_lfm_deepscan.h"', '#include "win32_studio_actions.h"')
    )
    assert scan < definition, "the scan lies after the toast's definition: this guard has nothing to hold"
    assert declaration < scan, "the toast is declared only after the part that calls it with two arguments"
    declared = src["state"].split(TOAST, 1)[1].split("\n", 1)[0]
    assert "int duration_ms = 2800)" in declared, "the first declaration of the toast carries no default duration"
    defined = src["actions"].split(TOAST, 1)[1].split("\n", 1)[0]
    assert "=" not in defined, "the default stands a second time: the compiler refuses that"


GUARDS = (
    _guard_the_scan_writes_no_banner,
    _guard_a_discarded_scan_is_said,
    _guard_the_catalog_carries_the_toast,
    _guard_the_toast_default_comes_first,
)


def test_the_scan_writes_no_banner() -> None:
    _guard_the_scan_writes_no_banner(SOURCES)


def test_a_discarded_scan_is_said() -> None:
    _guard_a_discarded_scan_is_said(SOURCES)


def test_the_catalog_carries_the_toast() -> None:
    _guard_the_catalog_carries_the_toast(SOURCES)


def test_the_toast_default_comes_first() -> None:
    _guard_the_toast_default_comes_first(SOURCES)


MUTATIONS = [
    ("deepscan", SAID + "4200);", 'g_app->last_learn_banner = L"discarded";'),
    (
        "deepscan",
        "g_app->last_lfm_hits = hits;\n    if (hits > 0)",
        "g_app->last_lfm_hits = hits;\n    g_app->last_learn_banner.clear();\n    if (hits > 0)",
    ),
    ("deepscan", SAID + "4200);", ""),
    ("deepscan", SAID, "ShowAppToast("),
    (
        "catalog",
        'L"LFM deep scan discarded: the image was replaced, recaptured or saved in the meantime."',
        'L""',
    ),
    (
        "unit",
        '#include "win32_app_state.h"\n#include "win32_settings_file.h"\n#include "win32_theme_prefs.h"\n'
        '#include "win32_draw_helpers.h"\n#include "win32_editor_layout.h"\n#include "win32_learning_ui.h"\n'
        '#include "win32_countdown.h"\n#include "win32_capture.h"\n#include "win32_monitor_picker.h"\n'
        '#include "win32_image_file_open.h"\n#include "win32_lfm_deepscan.h"\n',
        '#include "win32_settings_file.h"\n#include "win32_theme_prefs.h"\n#include "win32_draw_helpers.h"\n'
        '#include "win32_editor_layout.h"\n#include "win32_learning_ui.h"\n#include "win32_countdown.h"\n'
        '#include "win32_capture.h"\n#include "win32_monitor_picker.h"\n#include "win32_image_file_open.h"\n'
        '#include "win32_lfm_deepscan.h"\n#include "win32_delay_dialog.h"\n#include "win32_app_state.h"\n',
    ),
    ("state", "int duration_ms = 2800);", "int duration_ms);"),
    ("actions", "int duration_ms) {", "int duration_ms = 2800) {"),
]


@pytest.mark.parametrize("key,old,new", MUTATIONS, ids=[f"{key}:{old[:34]}" for key, old, _ in MUTATIONS])
def test_the_guard_catches_the_mutation(key: str, old: str, new: str) -> None:
    """Every way of taking the banner away, or of not saying a clicked scan, makes a guard red."""
    broken = dict(SOURCES)
    assert old in broken[key], f"the mutation does not fit the source any more: {old[:60]}"
    broken[key] = broken[key].replace(old, new, 1)
    with pytest.raises(AssertionError):
        for guard in GUARDS:
            guard(broken)


CHECKS = [
    "a fresh report is applied and the banner stays",
    "a clicked scan that is discarded says so in a toast, the banner stays",
    "a scan nobody clicked is discarded in silence",
    "a cancelled scan is discarded and said",
    "a missing report is discarded",
    "the queued scan of the next image starts",
    "a queued manual scan starts as manual with its options",
    "every finished scan is counted",
]


def test_the_report_back_built_here(tmp_path: Path) -> None:
    """The shell's own function, built with whatever compiler the host has.

    Every check has to be on the list and every list entry printed: a check whose
    wording moved, or one added without being named there, fails.
    """
    if os.name == "nt":
        pytest.skip("on Windows the built PrivateShot.exe carries the report back")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")
    extracted = tmp_path / "deepscan_done.inc"
    extracted.write_text(DONE_HEAD + _block(SOURCES["deepscan"], DONE_HEAD, "\n}\n") + "\n}\n", encoding="utf-8")
    exe = tmp_path / "deepscan_done_check"
    build = subprocess.run(
        [
            compiler, "-std=c++17", "-O1", f"-I{tmp_path}",
            str(ROOT / "tests" / "native" / "deepscan_done_check_main.cpp"), "-o", str(exe),
        ],
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    assert build.returncode == 0, f"the report back does not build:\n{build.stderr}"
    run = subprocess.run(
        [str(exe)], capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600, check=False
    )
    assert run.returncode == 0, f"the report back's checks failed:\n{run.stdout}"
    assert "[FAIL]" not in run.stdout, run.stdout
    printed = [line[len("[OK]   ") :] for line in run.stdout.splitlines() if line.startswith("[OK]   ")]
    assert printed == CHECKS, run.stdout
    assert "deep scan report back checks: all passed" in run.stdout
