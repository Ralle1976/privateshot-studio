"""Runs the leak check as part of the pytest suite.

`benchmarks/leak_check_suite.py` drives the shipped engine through its real write
path and verifies that every name it marked `REDACT` is destroyed in the file the
app produced. Until now no gate executed it - the benchmark numbers in
`BENCHMARK_REPORT.md` could go stale without anything noticing. This test makes the
suite part of the normal test run, so CI verifies it on every push.

The suite needs `build/PrivateShot.exe` (built by `build_native.py`); without it the
test skips rather than fails, so a source-only checkout still collects.
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path
from types import SimpleNamespace

import pytest
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
SUITE = ROOT / "benchmarks" / "leak_check_suite.py"
EXE = ROOT / "build" / "PrivateShot.exe"

if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

import leak_check_suite
from second_ocr import normalize


def test_leak_check_suite_passes():
    """No name the engine marked REDACT may survive in the file the app wrote."""
    if not EXE.is_file():
        pytest.skip(f"{EXE} not built - run `python build_native.py` first")
    if not SUITE.is_file():
        pytest.fail(f"{SUITE} is missing")

    proc = subprocess.run(
        [sys.executable, str(SUITE)],
        capture_output=True,
        text=True,
        cwd=str(ROOT),
        timeout=900,
    )
    output = proc.stdout + proc.stderr
    assert proc.returncode == 0, f"leak check failed:\n{output[-4000:]}"
    assert "destroyed in the file the app wrote" in output, output[-2000:]


# ------------------------------------------------------------------ unit: REDACT precedence
# The subprocess gate above needs the built exe; these unit tests run `_check_scene`
# with a faked app run, so the REDACT-over-REVIEW precedence is pinned without the
# binary and without a second full suite run.

class _PassZweiLeer:
    """Pass II stub: available and empty - Pass II logic lives in tests/test_mbert_pass.py."""

    verfuegbar = True

    def pruefe(self, zeilen, bekannte_formen):
        return {"verfuegbar": True, "leaks": [], "funde": []}


class _OcrSkript:
    """Second front-end stand-in with a scripted reading: the pre-image first,
    then the written file.

    Which words the real engine reads in the control scene depends on the fonts
    of the node (on a Linux render it reads the scene as single glyphs and no
    name at all). The precedence rule under test does not - so the tests state
    the reading instead of borrowing it from the render."""

    def __init__(self, vor: list[str], nach: list[str]):
        self._vor, self._nach, self._aufrufe = vor, nach, 0

    def _lesen(self) -> list[str]:
        self._aufrufe += 1
        return self._vor if self._aufrufe == 1 else self._nach

    def readable_names(self, _png, expected: set[str]) -> set[str]:
        return {w for w in self._lesen() if normalize(w) in expected}

    def survivors(self, _png, readable_before: set[str]) -> list[str]:
        return sorted({w for w in self._lesen() if normalize(w) in readable_before})

    def words_by_line(self, _png) -> list[list[str]]:
        return [self._lesen()]


def _zeile(szene, row_id: str) -> list[tuple]:
    """One name's word entries: TortureScene.put() appends one entry per word."""
    return [w for w in szene.words if w[6] == row_id]


def _region_gruppe(worte: list[tuple], action: str, wuchs: int = 0) -> dict:
    """Region over the bounding box of a word group, optionally grown."""
    x0 = min(int(w[0]) for w in worte)
    y0 = min(int(w[1]) for w in worte)
    x1 = max(int(w[2]) for w in worte)
    y1 = max(int(w[3]) for w in worte)
    return {"action": action, "x": x0 - wuchs, "y": y0 - wuchs,
            "w": (x1 - x0) + 2 * wuchs, "h": (y1 - y0) + 2 * wuchs}


def _szene_laeuft(tmp_path: Path, monkeypatch: pytest.MonkeyPatch, ocr: _OcrSkript,
                  regionen: list[dict], brennen: list[dict] | None = None) -> dict:
    """Run `_check_scene` on the cross-engine control scene with a faked app run."""
    monkeypatch.setattr(leak_check_suite, "OUT", tmp_path)

    def _fake_app(_exe, raw_png, _json_out, redacted_png):
        bild = Image.open(raw_png)
        stift = ImageDraw.Draw(bild)
        for kasten in brennen or []:
            stift.rectangle(
                [kasten["x"], kasten["y"], kasten["x"] + kasten["w"], kasten["y"] + kasten["h"]],
                fill="black",
            )
        bild.save(redacted_png)
        return {"stage1_regions": regionen}

    monkeypatch.setattr(leak_check_suite, "_redact_with_app", _fake_app)
    return leak_check_suite._check_scene(
        leak_check_suite._control_scene(), ocr, Path("egal.exe"), _PassZweiLeer(), None
    )


# What a front-end that can read the control scene reads in it: both names, word by word.
_NAMEN = ["Max", "Mustermann", "Sabine", "Kraemer"]


def test_redact_claim_wins_over_an_overlapping_review_box(tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """A REDACT and a REVIEW box overlap the same name and the app did not burn:
    both words of the name stay measured (ink gate) and stay in the OCR gate, the
    REVIEW-only second name stays exempt. Before this fix the REVIEW exclusion
    silently dropped the overlapped name from the whole gate."""
    szene = leak_check_suite._control_scene()
    a, b = _zeile(szene, "ctl1"), _zeile(szene, "ctl2")
    ergebnis = _szene_laeuft(
        tmp_path, monkeypatch, _OcrSkript(_NAMEN, _NAMEN),
        [_region_gruppe(a, "REDACT"), _region_gruppe(a, "REVIEW", wuchs=6),
         _region_gruppe(b, "REVIEW", wuchs=4)],
    )
    assert [label for label, _stiche in ergebnis["burned_leaks"]] == [w[4] for w in a], ergebnis
    gelesen = {normalize(w) for w in ergebnis["ocr_leaks"]}
    # The Q2 bug dropped the REDACT-claimed words from the gate entirely, so the
    # survivors are exactly the regression signal.
    assert gelesen == {normalize(w[4]) for w in a}, ergebnis
    assert not ({normalize(w[4]) for w in b} & gelesen), ergebnis
    assert ergebnis["ocr_control_ok"] is True, ergebnis
    assert ergebnis["undetected"] == [], ergebnis


def test_overlapping_review_box_does_not_spoil_a_correct_burn(tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """The same overlap with a real burn: the name is gone from the written file,
    the gate stays PASS-shaped for both columns - the overlap may not corrupt a
    correct burn's verdict."""
    szene = leak_check_suite._control_scene()
    a, b = _zeile(szene, "ctl1"), _zeile(szene, "ctl2")
    ergebnis = _szene_laeuft(
        tmp_path, monkeypatch, _OcrSkript(_NAMEN, []),
        [_region_gruppe(a, "REDACT"), _region_gruppe(a, "REVIEW", wuchs=6),
         _region_gruppe(b, "REVIEW", wuchs=4)],
        brennen=[_region_gruppe(a, "REDACT")],
    )
    assert ergebnis["ocr_control_ok"] is True, ergebnis
    assert ergebnis["undetected"] == [], ergebnis


def test_a_refused_leak_gate_is_no_leak(monkeypatch, tmp_path, capsys):
    """Exit 1 is a leak or a false alarm. A run refused for a missing front-end measured nothing.

    The refusal used to be SystemExit("[FAIL] ..."): exit code 1, before any scene ran.
    """
    exe = tmp_path / "fremd.exe"  # outside the tree: the freshness rule does not judge it
    exe.write_bytes(b"MZ")
    monkeypatch.setattr(leak_check_suite, "require_indep_ocr", lambda: True)
    monkeypatch.setattr(leak_check_suite, "IndependentOcr", lambda: SimpleNamespace(verfuegbar=False))
    monkeypatch.setattr(sys, "argv", ["x", "--exe", str(exe)])
    assert leak_check_suite.main() == 2
    out = capsys.readouterr().out
    assert "[MESSFEHLER] PRIVATESHOT_REQUIRE_INDEP_OCR=1" in out and "[FAIL]" not in out
