"""Tests for the native second reading of the segment boxes.

The fallback front-end's file-name rule was blind behind a destroyed page
reading: a name part came back as '/nja' where the picture shows 'Anja', and
no text rule can close that gap. The second reading (segment_reread.cpp)
reads the crop between the measured separator bars on its own - once at its
own size, once at twice its size - and hands those readings to the unchanged
file-name rule.

The step needs no Windows: its self-test is built and read here on whatever
host has a C++ compiler, the same contract as the scroll stitcher's.
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
from collections.abc import Callable
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
NATIVE = REPO_ROOT / "src" / "native"
PASS_LINE = "[PASS] segment reread complete"


@pytest.fixture(scope="module")
def reread_selftest(tmp_path_factory: pytest.TempPathFactory) -> str:
    """The step's self-test, built with g++/clang++ and run once."""
    if os.name == "nt":
        pytest.skip("on Windows the built PrivateShot.exe runs these checks")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")
    build_dir = tmp_path_factory.mktemp("segment_reread")
    exe = build_dir / "segment_reread_selftest"
    build = subprocess.run(
        [
            compiler,
            "-std=c++17",
            "-O1",
            f"-I{NATIVE}",
            str(NATIVE / "segment_reread.cpp"),
            str(NATIVE / "name_in_filename.cpp"),
            str(REPO_ROOT / "tests" / "native" / "segment_reread_selftest_main.cpp"),
            "-o",
            str(exe),
        ],
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    assert build.returncode == 0, f"the reread self-test does not build:\n{build.stderr}"
    run = subprocess.run(
        [str(exe)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=600,
        check=False,
    )
    assert run.returncode == 0, f"the reread self-test failed:\n{run.stdout}\n{run.stderr}"
    return run.stdout


def test_selftest_reports_complete(reread_selftest: str) -> None:
    """Every check passed: the complete line is there, no failure line is."""
    assert PASS_LINE in reread_selftest
    assert "[FAIL]" not in reread_selftest


# --------------------------------------------------------------------------- #57
# The second reading needs the picture. A caller that judges the tokens again without it
# drops what the second reading found at the scan - and a region that falls out of the
# redaction must not stay on the preview that shows what the export will look like.

EDITOR_CALLERS = ("win32_editor_layout.h", "win32_learning_ui.h", "win32_menus_dialogs.h", "win32_proofs.h")
REJUDGE_FILES = (
    *EDITOR_CALLERS,
    "win32_cli_devtools.h",
    "win32_lfm_deepscan.h",
    "file_guard_engine.cpp",
    "file_guard_ui.cpp",
    "file_guard_ui.h",
)
CLASSIFY_CALL = re.compile(r"ClassifyTokens\(([^;]+)\);")


def _rejudge_sources() -> dict[str, str]:
    return {name: (NATIVE / name).read_text(encoding="utf-8") for name in REJUDGE_FILES}


def _function(source: str, head: str) -> str:
    """The text of one function, from its head to the closing brace at column 0."""
    assert head in source, f"the function is gone or was renamed: {head}"
    return source.split(head, 1)[1].split("\n}\n", 1)[0]


def _in_order(text: str, *parts: str, why: str) -> None:
    """Every part stands in the text, one after the other."""
    places = [text.find(part) for part in parts]
    missing = [part for part, place in zip(parts, places, strict=True) if place < 0]
    assert not missing, f"{why}: gone is {missing[0]!r}"
    assert places == sorted(places), why


def _guard_every_product_caller_forwards_the_picture(src: dict[str, str]) -> None:
    """Editor, File Guard and the diagnosis hand the picture to ClassifyTokens."""
    # The editor: the scan, the learn step (F5), the IP layer (F4), the reset (F8), the background proof.
    for name in EDITOR_CALLERS:
        calls = CLASSIFY_CALL.findall(src[name])
        assert calls, f"{name}: no call of ClassifyTokens is left"
        for args in calls:
            assert "raw_bgra" in args and "img_w" in args and "img_h" in args, (
                f"{name}: ClassifyTokens is called without the picture: ClassifyTokens({args})"
            )
    assert len(CLASSIFY_CALL.findall(src["win32_menus_dialogs.h"])) == 2, (
        "the IP layer and the reset each judge the open image again"
    )
    # The File Guard: the scan of a file, the page opened in the editor, the page redacted without one.
    product = src["file_guard_engine.cpp"].split("int RunFileGuardSelfTest(", 1)[0]
    guard_calls = CLASSIFY_CALL.findall(product)
    assert len(guard_calls) == 3, f"three product calls of ClassifyTokens expected in the File Guard, found {len(guard_calls)}"
    for args in guard_calls:
        assert "&bgra, w, h" in args or "&out_bgra, out_w, out_h" in args, (
            f"file_guard_engine.cpp: ClassifyTokens is called without the picture: ClassifyTokens({args})"
        )
    # The diagnosis shows what the product shows: its first scan carries the picture it just loaded.
    diagnosis = _function(src["win32_cli_devtools.h"], "int RunDevDiagCli(int argc, wchar_t** argv) {")
    assert CLASSIFY_CALL.findall(diagnosis) == ["toks1, &bgra1, w1, h1"], (
        "the diagnosis judges its scan without the picture it loaded"
    )


def _guard_a_parked_verdict_marks_the_preview(src: dict[str, str]) -> None:
    """A layer that parks or restores a verdict changes the export: the preview hears of it."""
    policy = _function(src["win32_lfm_deepscan.h"], "void ApplyActivePolicy() {")
    changed = "if (InferenceEngine::ApplyCategoryPolicy(g_app->regions, g_cat_mask) > 0) {"
    assert changed in policy, "the policy throws away whether it changed a verdict"
    after = policy.split(changed, 1)[1]
    assert after.lstrip().startswith("g_app->studio.MarkPreviewDirty();"), (
        "a verdict the mask changed leaves the preview and the thumbnail of the tray as they were"
    )
    # The detector hears of the IP layer before the File Guard reads its preview again.
    _in_order(
        policy,
        "g_app->engine.SetIpProtectionEnabled(",
        "g_guard_ui.SetCategoryMask(g_cat_mask);",
        why="the File Guard reads its preview again under the IP layer of before",
    )


def _guard_the_file_guard_preview_is_read_again(src: dict[str, str]) -> None:
    """The File Guard's preview is read again when the IP layer or the engine's judgement moved."""
    assert "uint64_t preview_judgement_ = 0;" in src["file_guard_ui.h"]
    mask = _function(src["file_guard_ui.cpp"], "void FileGuardView::SetCategoryMask(unsigned category_mask) {")
    _in_order(
        mask,
        "const unsigned prev_mask = category_mask_;",
        "category_mask_ = category_mask;",
        why="the mask of before is read after it was overwritten",
    )
    assert "const bool ip_layer_changed = ((prev_mask ^ category_mask_) & PS_CAT_IP) != 0;" in mask
    assert "const bool judgement_moved = eng_ != nullptr && preview_judgement_ != eng_->JudgementGeneration();" in mask
    stale = mask.split("if (ip_layer_changed || judgement_moved) {", 1)
    assert len(stale) == 2, "a preview read under another judgement is kept"
    branch = stale[1].split("\n    }\n", 1)[0]
    _in_order(
        branch,
        "WipePreviewRam();",
        "if (active_tab_is_guard_) LoadPreviewForSelection();",
        "return;",
        why="the stale preview is not dropped and read again",
    )
    # Parking and restoring is for the six layers only, and comes after the stale preview is gone.
    assert stale[0].count("ApplyCategoryPolicy(") == 0, "a stale preview is parked instead of read again"
    assert "InferenceEngine::ApplyCategoryPolicy(preview_regions_, category_mask_);" in stale[1]

    load = _function(src["file_guard_ui.cpp"], "void FileGuardView::LoadPreviewForSelection() {")
    asked = "const uint64_t judgement = eng_ ? eng_->JudgementGeneration() : 0;"
    assert asked in load, "the preview does not ask under which judgement it is read"
    kept = load.split("if (preview_uid_ == sel->uid &&", 1)[1].split("return;", 1)[0]
    assert "preview_mask_ == category_mask_ &&" in kept
    assert "preview_judgement_ == judgement &&" in kept, "a preview read under another judgement counts as current"
    # Asked before the page is read, written down with the mask.
    assert load.count("preview_judgement_ = judgement;") == 2, "the judgement of a preview is not written down on every path"
    read = "controller_.LoadFindingPageForEditor("
    _in_order(load, asked, read, why="the judgement is asked after the page was read")
    assert load.rindex("preview_judgement_ = judgement;") < load.index(read)


def _guard_a_reset_judges_the_open_image_again(src: dict[str, str]) -> None:
    """The dialog of F8 resets the learning memory: the open image is judged again afterwards."""
    run = _function(src["win32_menus_dialogs.h"], "void RunShortcutsAndAiDialog(HWND owner_hwnd) {")
    before = "const uint64_t judgement_before = g_app->engine.JudgementGeneration();"
    dialog = "privateshot::dialogs::RunShortcutsAndAiDialog(owner_hwnd, BuildDialogHost());"
    unchanged = "if (!g_app || g_app->engine.JudgementGeneration() == judgement_before) return;"
    assert before in run and unchanged in run, "the dialog does not look whether the engine's judgement moved"
    _in_order(run, before, dialog, unchanged, why="the judgement is not asked on both sides of the dialog")
    after = run.split(unchanged, 1)[1]
    steps = (
        "g_app->engine.ClassifyTokens(",
        "InferenceEngine::ApplyCategoryPolicy(refreshed, g_cat_mask);",
        "PreserveUserEditsOnReclassify(old_regs, g_app->last_tokens, refreshed);",
        "g_app->regions = refreshed;",
        "g_app->initial_regions = g_app->regions;",
        "ApplyActivePolicy();",
        "g_app->studio.MarkPreviewDirty();",
        "InvalidateRect(owner_hwnd, nullptr, FALSE);",
    )
    _in_order(after, *steps, why="the second judgement of the open image lost a step or its order")
    # The policy and the mark stand outside the branch of the open image: the File Guard's
    # preview is read again with no image open as well.
    _in_order(
        after,
        "if (!g_app->last_tokens.empty()) {",
        "\n    }\n",
        "ApplyActivePolicy();",
        "g_app->studio.MarkPreviewDirty();",
        why="without an open image the File Guard hears nothing",
    )
    assert "g_app->raw_bgra" in after and "g_app->img_w" in after and "g_app->img_h" in after


REJUDGE_GUARDS = (
    _guard_every_product_caller_forwards_the_picture,
    _guard_a_parked_verdict_marks_the_preview,
    _guard_the_file_guard_preview_is_read_again,
    _guard_a_reset_judges_the_open_image_again,
)


@pytest.mark.parametrize("guard", REJUDGE_GUARDS, ids=[guard.__name__.removeprefix("_guard_") for guard in REJUDGE_GUARDS])
def test_a_second_judgement_keeps_the_picture_and_the_preview(guard: Callable[[dict[str, str]], None]) -> None:
    guard(_rejudge_sources())


PICTURE = (
    "\n            has_raw ? &g_app->raw_bgra : nullptr,"
    "\n            has_raw ? g_app->img_w : 0,"
    "\n            has_raw ? g_app->img_h : 0\n        "
)
REJUDGE_MUTATIONS = [
    # A caller judges again without the picture.
    ("win32_learning_ui.h", "g_app->last_tokens," + PICTURE + ");", "g_app->last_tokens);"),
    ("win32_menus_dialogs.h", "g_app->last_tokens," + PICTURE + ");", "g_app->last_tokens);"),
    ("win32_proofs.h", "ClassifyTokens(g_app->last_tokens, &g_app->raw_bgra, g_app->img_w, g_app->img_h)", "ClassifyTokens(g_app->last_tokens)"),
    ("win32_editor_layout.h", "ClassifyTokens(g_app->last_tokens, &g_app->raw_bgra, g_app->img_w, g_app->img_h)", "ClassifyTokens(g_app->last_tokens)"),
    ("file_guard_engine.cpp", "regs = eng->ClassifyTokens(toks, &bgra, w, h);", "regs = eng->ClassifyTokens(toks);"),
    ("file_guard_engine.cpp", "eng->ClassifyTokens(out_tokens, &out_bgra, out_w, out_h);", "eng->ClassifyTokens(out_tokens);"),
    ("win32_cli_devtools.h", "eng.ClassifyTokens(toks1, &bgra1, w1, h1);", "eng.ClassifyTokens(toks1);"),
    # The policy changes a verdict and says nothing.
    (
        "win32_lfm_deepscan.h",
        "    if (InferenceEngine::ApplyCategoryPolicy(g_app->regions, g_cat_mask) > 0) {\n        g_app->studio.MarkPreviewDirty();\n    }\n",
        "    InferenceEngine::ApplyCategoryPolicy(g_app->regions, g_cat_mask);\n",
    ),
    ("win32_lfm_deepscan.h", "g_cat_mask) > 0) {\n        g_app->studio.MarkPreviewDirty();", "g_cat_mask) > 0) {"),
    # The File Guard hears of the mask before the detector hears of the IP layer.
    (
        "win32_lfm_deepscan.h",
        "    g_app->engine.SetIpProtectionEnabled((g_cat_mask & PS_CAT_IP) != 0);\n    g_guard_ui.SetCategoryMask(g_cat_mask);\n",
        "    g_guard_ui.SetCategoryMask(g_cat_mask);\n    g_app->engine.SetIpProtectionEnabled((g_cat_mask & PS_CAT_IP) != 0);\n",
    ),
    # The File Guard keeps a preview read under another judgement.
    ("file_guard_ui.cpp", "if (ip_layer_changed || judgement_moved) {", "if (false) {"),
    ("file_guard_ui.cpp", "if (ip_layer_changed || judgement_moved) {", "if (judgement_moved) {"),
    ("file_guard_ui.cpp", "if (ip_layer_changed || judgement_moved) {", "if (ip_layer_changed) {"),
    ("file_guard_ui.cpp", "        WipePreviewRam();\n        if (active_tab_is_guard_) LoadPreviewForSelection();\n        return;\n", "        return;\n"),
    ("file_guard_ui.cpp", "        if (active_tab_is_guard_) LoadPreviewForSelection();\n        return;\n", "        return;\n"),
    ("file_guard_ui.cpp", "        preview_judgement_ == judgement &&\n", ""),
    ("file_guard_ui.cpp", "    preview_mask_ = category_mask_;\n    preview_judgement_ = judgement;\n\n", "    preview_mask_ = category_mask_;\n\n"),
    # The reset leaves the open image as it was judged before.
    ("win32_menus_dialogs.h", "g_app->engine.JudgementGeneration() == judgement_before) return;", "true) return;"),
    ("win32_menus_dialogs.h", "        g_app->regions = refreshed;\n        g_app->initial_regions = g_app->regions;\n    }\n", "    }\n"),
    (
        "win32_menus_dialogs.h",
        "        PreserveUserEditsOnReclassify(old_regs, g_app->last_tokens, refreshed);\n        g_app->regions = refreshed;\n        g_app->initial_regions = g_app->regions;\n    }\n",
        "        g_app->regions = refreshed;\n        g_app->initial_regions = g_app->regions;\n    }\n",
    ),
    ("win32_menus_dialogs.h", "    ApplyActivePolicy();\n    // Neither the picture", "    // Neither the picture"),
    (
        "win32_menus_dialogs.h",
        "    g_app->studio.MarkPreviewDirty();\n    if (owner_hwnd && IsWindow(owner_hwnd)) InvalidateRect(owner_hwnd, nullptr, FALSE);",
        "    if (owner_hwnd && IsWindow(owner_hwnd)) InvalidateRect(owner_hwnd, nullptr, FALSE);",
    ),
]


@pytest.mark.parametrize(
    "name,old,new",
    REJUDGE_MUTATIONS,
    ids=[f"{name}:{index}" for index, (name, _, _) in enumerate(REJUDGE_MUTATIONS)],
)
def test_the_rejudge_guards_catch_the_mutation(name: str, old: str, new: str) -> None:
    """Taking the picture, the mark or the second reading away makes a guard red."""
    broken = _rejudge_sources()
    assert old in broken[name], f"the mutation does not fit the source any more: {old.strip()[:60]}"
    broken[name] = broken[name].replace(old, new, 1)
    with pytest.raises(AssertionError):
        for guard in REJUDGE_GUARDS:
            guard(broken)
