"""What a learning step says reaches the screen that follows it.

The step learns the corrections on the image in the editor and says whether the
profile took them. Five paths then put another image on the screen: a grabbed
area, a monitor capture, the demo, a finding of the file guard and the closing of
a tray slot. Each one lost what the step said - the stash took it into the tray
with the old image, or the path's own text wrote over it.

These tests read the five paths in order and, where there is a C++ compiler, build
the hand-over from the shell's own functions and run it.
"""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import pytest

from tests.test_learn_warning import SOURCES, _block

ROOT = Path(__file__).resolve().parents[1]

# A path -> its file, the head of its function and the lines in the order they must stand.
PATHS = {
    "grabbed area": (
        "capture",
        "bool RunInteractiveSnipOverlay(",
        (
            "const std::wstring step_banner = CommitPendingLearning(owner_hwnd, &profile_written);",
            "CommitActiveEditorToTraySlot();",
            "ShowLearnStepBanner(step_banner, profile_written);",
            "AdoptScreenGrab(",
        ),
    ),
    "monitor capture": (
        "monitor_picker",
        "bool CaptureScreenRectToEditor(",
        (
            "ok = g_app->engine.CaptureRectToRAM(",
            "const std::wstring step_banner = CommitPendingLearning(owner_hwnd, &profile_written);",
            "CommitActiveEditorToTraySlot();",
            "ShowLearnStepBanner(step_banner, profile_written);",
            "g_app->raw_bgra = std::move(captured_bgra);",
        ),
    ),
    "demo": (
        "editor_layout",
        "void LoadBuiltInDemo() {",
        (
            "const std::wstring step_banner = CommitPendingLearning(g_app->hwnd, &profile_written);",
            "CommitActiveEditorToTraySlot();",
            'RegisterNewActiveTraySlot(L"Demo");',
            "ShowLearnStepBanner(step_banner, profile_written);",
        ),
    ),
    "guard finding": (
        "session_tray",
        "void ApplyGuardFindingPayload(",
        (
            "CommitPendingLearning(hwnd, &profile_written);",
            "CommitActiveEditorToTraySlot();",
            "g_app->last_learn_banner = LearningProfileWarning(\n        profile_written,",
        ),
    ),
    "closing a tray slot": (
        "session_tray",
        "void CloseTraySlot(",
        (
            "CommitPendingLearning(hwnd, &profile_written);",
            "g_app->session_tray.CloseSlot(slot_id);",
            "LoadActiveTraySlotToEditor(hwnd);",
            "g_app->last_learn_banner = LearningProfileWarning(false, g_app->last_learn_banner);",
        ),
    ),
}


@pytest.mark.parametrize("path", PATHS, ids=list(PATHS))
def test_the_path_carries_what_the_step_says(path: str) -> None:
    key, head, lines = PATHS[path]
    body = _block(SOURCES[key], head, "\n}\n")
    places = []
    for line in lines:
        assert line in body, f"{path} lost the line: {line[:70]}"
        places.append(body.index(line))
    assert places == sorted(places), f"{path}: the lines stand in the wrong order"


# The hand-over, by the heads of the shell's functions that build it.
FUNCTIONS = {
    "capture": (
        "std::wstring CommitPendingLearning(HWND owner_hwnd, bool* profile_written) {",
        "void ShowLearnStepBanner(const std::wstring& step_banner, bool profile_written) {",
    ),
    "learning_ui": ("std::wstring LearningProfileWarning(bool profile_written, const std::wstring& follows) {",),
}

CHECKS = [
    "nothing to learn: nothing to say",
    "learned and stored: the line goes with the step",
    "nothing new in the learning: nothing to say",
    "not stored: the warning goes with the step",
    "nothing to say leaves the banner alone",
    "the line about the learning is a success",
    "the warning is no success",
    "a stored learning leaves the text alone",
    "a learning in RAM stands in front of the text",
    "a learning in RAM before no text stands alone",
]


def test_the_handover_built_here(tmp_path: Path) -> None:
    """The shell's own functions, built with whatever compiler the host has.

    Every check has to be on the list and every list entry printed: a check whose
    wording moved, or one added without being named there, fails.
    """
    if os.name == "nt":
        pytest.skip("on Windows the built PrivateShot.exe carries the hand-over")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")
    extracted = tmp_path / "learn_banner_handover.inc"
    functions = (head + _block(SOURCES[key], head, "\n}\n") + "\n}\n\n" for key, heads in FUNCTIONS.items() for head in heads)
    extracted.write_text("".join(functions), encoding="utf-8")
    exe = tmp_path / "learn_banner_check"
    build = subprocess.run(
        [
            compiler, "-std=c++17", "-O1", f"-I{tmp_path}",
            str(ROOT / "tests" / "native" / "learn_banner_check_main.cpp"), "-o", str(exe),
        ],
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    assert build.returncode == 0, f"the hand-over does not build:\n{build.stderr}"
    run = subprocess.run(
        [str(exe)], capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600, check=False
    )
    assert run.returncode == 0, f"the hand-over's checks failed:\n{run.stdout}"
    assert "[FAIL]" not in run.stdout, run.stdout
    printed = [line[len("[OK]   ") :] for line in run.stdout.splitlines() if line.startswith("[OK]   ")]
    assert printed == CHECKS, run.stdout
    assert "learn banner checks: all passed" in run.stdout
