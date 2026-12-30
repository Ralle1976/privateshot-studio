"""Regression and mutation guards for QA batch #60, #61, #62, #63, #64.

Covers:
- #60: WYSIWYG preview & tray thumbnail invalidation (`MarkPreviewDirty()`) across
       ApplyDeepScanReport, CommitActiveScreenLearning (F5), and ResolveExportDoubts (IDYES),
       plus all sibling region-mutating editor paths.
- #61: DeepScan user_overridden preservation, spoofed WM_LFM_DONE rejection, and
       pending_manual queuing without auto downgrade (plus compiled C++17 native checks).
- #62: Cross-cutting WndProc lParam & GWLP_USERDATA hardening across every CALLBACK
       window procedure in src/native/.
- #63: CaptureScreenRectToEditor capture-before-stash transaction safety, MonitorPicker
       WM_QUIT forwarding, and session-end handling.
- #64: PrivateShot_Hilfe.html and docs/wiki parity with shipped N12, N8 (refused pack count),
       and N9 (--test-file-guard pass lines).
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

from tests.app_source import NATIVE
from tests.test_learn_warning import _block

ROOT = Path(__file__).resolve().parents[1]

DEEPSCAN = (NATIVE / "win32_lfm_deepscan.h").read_text(encoding="utf-8")
WNDPROC = (NATIVE / "win32_wndproc.h").read_text(encoding="utf-8")
APP_STATE = (NATIVE / "win32_app_state.h").read_text(encoding="utf-8")
MONITOR_PICKER = (NATIVE / "win32_monitor_picker.h").read_text(encoding="utf-8")
KP_REJECT = (NATIVE / "win32_knowledge_pack_reject.h").read_text(encoding="utf-8")
FILE_GUARD = (NATIVE / "file_guard_engine.cpp").read_text(encoding="utf-8")
HILFE = (ROOT / "PrivateShot_Hilfe.html").read_text(encoding="utf-8")
WIKI_SEC = (ROOT / "docs" / "wiki" / "Security-and-GDPR-Verification.md").read_text(encoding="utf-8")
WIKI_SETTINGS = (ROOT / "docs" / "wiki" / "Einstellungen-und-Schutzebenen.md").read_text(encoding="utf-8")
ACCEPTANCE = (ROOT / "docs" / "ACCEPTANCE_TESTS.md").read_text(encoding="utf-8")


# --------------------------------------------------------------------------- #60: WYSIWYG preview dirty guards


EXCLUDED_REGION_FILES = {"win32_proofs.h", "win32_tray_proof.h", "win32_cli_devtools.h"}
NON_PREVIEW_REGION_HELPERS = {
    "CommitActiveEditorToTraySlot",  # moves active regions out into the stashed tray slot
    "ApplyActivePolicy",  # shared helper; callers invalidate preview
    "MaybeAutoTriggerLfmFallback",  # only appends REVIEW doubt boxes after caller invalidated
}

REGION_MUTATION_RE = re.compile(
    r"g_app->regions\s*(?:\.(?:push_back|emplace_back|erase|clear|assign|swap)\b|=[^=])"
    r"|(?:PromoteOpenDoubtsToRedact|ApplyCategoryPolicy)\s*\(\s*g_app->regions\b"
    r"|(?<!const\s)auto&\s+\w+\s*(?:=\s*g_app->regions\[|:\s*g_app->regions\b)"
)
FUNC_HEAD_RE = re.compile(r"^[A-Za-z_][\w:<>*&\s]*\b([A-Za-z_]\w*)\s*\([^;]*\)\s*\{\s*$")
MULTILINE_FUNC_RE = re.compile(r"^[A-Za-z_][\w:<>*&\s]*\b([A-Za-z_]\w*)\s*\([^;{}]*$")


def _extract_top_level_functions(text: str) -> list[tuple[str, str]]:
    """Split a Win32 shell file into (function_name, body) pairs using column-0 braces."""
    lines = text.splitlines()
    out: list[tuple[str, str]] = []
    i = 0
    while i < len(lines):
        line = lines[i]
        m = FUNC_HEAD_RE.match(line)
        start = i
        if not m and MULTILINE_FUNC_RE.match(line) and not line.startswith(("if ", "for ", "while ", "switch ", "else", "namespace")):
            k = i + 1
            while k < len(lines) and k <= i + 8 and not lines[k].rstrip().endswith("{") and ";" not in lines[k]:
                k += 1
            if k < len(lines) and lines[k].rstrip().endswith("{"):
                m = MULTILINE_FUNC_RE.match(line)
                i = k
        if m and not lines[start].startswith(("if ", "for ", "while ", "switch ", "else", "namespace")):
            name = m.group(1)
            j = i + 1
            while j < len(lines) and lines[j] != "}":
                j += 1
            out.append((name, "\n".join(lines[start : j + 1])))
            i = j + 1
        else:
            i += 1
    return out


def _split_mutation_units(fn_name: str, body: str) -> list[tuple[str, str]]:
    """Break dispatcher functions into per-branch mutation units so sibling calls cannot mask gaps."""
    if fn_name == "LoadActiveTraySlotToEditor":
        parts = re.split(r"(?=\n    CancelInlineTextEdit\(hwnd\);)", body)
        return [(f"{fn_name}[branch {idx}]", part) for idx, part in enumerate(parts)]
    if fn_name == "TriggerAction":
        parts = re.split(r"(?=\n    \} else if \(id == |\n    if \(id == )", body)
        return [(f"{fn_name}[branch {idx}]", part) for idx, part in enumerate(parts)]
    if fn_name == "WndProc":
        cases = re.split(r"(?=\n    case WM_)", body)
        units: list[tuple[str, str]] = []
        for idx, case in enumerate(cases):
            # Split independent mouse-up / mouse-move blocks so sibling MarkPreviewDirty calls cannot mask gaps.
            if "case WM_LBUTTONUP:" in case:
                subs = re.split(r"(?=\n        if \(g_app && g_app->drag)", case)
                for sidx, sub in enumerate(subs):
                    units.append((f"{fn_name}[WM_LBUTTONUP.{sidx}]", sub))
            elif "case WM_RBUTTONUP:" in case:
                subs = re.split(r"(?=\n                \} else \{)", case)
                for sidx, sub in enumerate(subs):
                    units.append((f"{fn_name}[WM_RBUTTONUP.{sidx}]", sub))
            elif "case WM_MOUSEMOVE:" in case:
                subs = re.split(r"(?=\n        // \d+\. )", case)
                for sidx, sub in enumerate(subs):
                    units.append((f"{fn_name}[WM_MOUSEMOVE.{sidx}]", sub))
            elif "case WM_LBUTTONDOWN:" in case:
                subs = re.split(r"(?=\n                    \} else if \(!lr\.is_annotation|\n        if \(HandleTrayLButtonDown)", case)
                for sidx, sub in enumerate(subs):
                    units.append((f"{fn_name}[WM_LBUTTONDOWN.{sidx}]", sub))
            else:
                units.append((f"{fn_name}[case {idx}]", case))
        return units
    return [(fn_name, body)]


def _check_all_region_mutations_mark_preview_dirty(sources: dict[str, str]) -> None:
    """Every production editor path mutating g_app->regions must invalidate the WYSIWYG preview."""
    audited = 0
    for filename, text in sorted(sources.items()):
        if filename in EXCLUDED_REGION_FILES:
            continue
        if not (filename == "main_win32.cpp" or filename.startswith("win32_")):
            continue
        for fn_name, body in _extract_top_level_functions(text):
            if fn_name in NON_PREVIEW_REGION_HELPERS:
                continue
            for unit_name, unit_body in _split_mutation_units(fn_name, body):
                if not REGION_MUTATION_RE.search(unit_body):
                    continue
                audited += 1
                has_dirty = "MarkPreviewDirty();" in unit_body or "ResetStudioDocumentState();" in unit_body
                assert has_dirty, f"{filename}:{unit_name}: mutates g_app->regions without MarkPreviewDirty()"
                if fn_name == "ApplyDeepScanReport":
                    # Every action mutation and push_back branch (including REVIEW -> SAFE downgrades)
                    # must increment hits so MarkPreviewDirty() and has_uncommitted_learning fire reliably.
                    for match in re.finditer(
                        r'\b(?:target|ex)\.action\s*=\s*"(?:REDACT|SAFE)"|g_app->regions\.push_back\(',
                        unit_body,
                    ):
                        end_brace = unit_body.find("}", match.start())
                        tail = unit_body[match.start() : end_brace if end_brace != -1 else len(unit_body)]
                        assert "++hits;" in tail, (
                            f"{filename}:{unit_name}: mutation at offset {match.start()} misses ++hits"
                        )
                    summary = unit_body.split("g_app->last_lfm_hits = hits;", 1)[1]
                    assert "g_app->studio.MarkPreviewDirty();" in summary
                    assert summary.index("g_app->studio.MarkPreviewDirty();") < summary.index(
                        "InvalidateRect(hwnd, nullptr, FALSE);"
                    )
    assert audited >= 18, f"expected >= 18 audited region-mutating editor units, found {audited}"


def _editor_shell_sources() -> dict[str, str]:
    return {
        p.name: p.read_text(encoding="utf-8", errors="replace")
        for p in sorted(NATIVE.iterdir())
        if p.name == "main_win32.cpp" or (p.name.startswith("win32_") and p.suffix == ".h")
    }


def test_every_editor_region_mutation_marks_preview_dirty() -> None:
    _check_all_region_mutations_mark_preview_dirty(_editor_shell_sources())


@pytest.mark.parametrize(
    "filename,old,new",
    [
        (
            "win32_lfm_deepscan.h",
            '                target.reason = "LFM3 d1-2B Tiefenscan (Kein Personenname)";\n                ++hits;',
            '                target.reason = "LFM3 d1-2B Tiefenscan (Kein Personenname)";',
        ),
        (
            "win32_lfm_deepscan.h",
            '                    ex.reason = "LFM3 d1-2B Tiefenscan (keine Telefonnummer)";\n                    ++hits;',
            '                    ex.reason = "LFM3 d1-2B Tiefenscan (keine Telefonnummer)";',
        ),
        (
            "win32_lfm_deepscan.h",
            "        g_app->has_uncommitted_learning = true;\n        g_app->studio.MarkPreviewDirty();",
            "        g_app->has_uncommitted_learning = true;",
        ),
        (
            "win32_learning_ui.h",
            "        g_app->initial_regions = g_app->regions; ApplyActivePolicy();\n        g_app->studio.MarkPreviewDirty();",
            "        g_app->initial_regions = g_app->regions; ApplyActivePolicy();",
        ),
        (
            "main_win32.cpp",
            "            g_app->has_uncommitted_learning = true;\n            g_app->studio.MarkPreviewDirty();",
            "            g_app->has_uncommitted_learning = true;",
        ),
        (
            "win32_menus_dialogs.h",
            "    if (g_app) g_app->studio.MarkPreviewDirty();",
            "",
        ),
        (
            "win32_studio_actions.h",
            "    g_app->studio.step_counter = v3::NextStepBadgeNumber(g_app->studio.annotations);\n    g_app->studio.MarkPreviewDirty();",
            "    g_app->studio.step_counter = v3::NextStepBadgeNumber(g_app->studio.annotations);",
        ),
        (
            "win32_session_tray.h",
            "    g_app->sidebar_scroll = 0;\n    g_app->studio.MarkPreviewDirty();",
            "    g_app->sidebar_scroll = 0;",
        ),
        (
            "win32_session_tray.h",
            "    g_app->last_learn_banner.clear();\n    g_app->studio.MarkPreviewDirty();",
            "    g_app->last_learn_banner.clear();",
        ),
        (
            "win32_action_dispatch.h",
            "        if (any_flipped) {\n            g_app->studio.MarkPreviewDirty();",
            "        if (any_flipped) {",
        ),
        (
            "win32_wndproc.h",
            "                r.user_overridden = true;\n                st.MarkPreviewDirty();",
            "                r.user_overridden = true;",
        ),
        (
            "win32_wndproc.h",
            "                        st.MarkPreviewDirty();\n                        g_app->has_uncommitted_learning = true;",
            "                        g_app->has_uncommitted_learning = true;",
        ),
        (
            "win32_wndproc.h",
            "                            g_app->studio.MarkPreviewDirty();\n                            g_app->has_uncommitted_learning = true;",
            "                            g_app->has_uncommitted_learning = true;",
        ),
        (
            "win32_wndproc.h",
            "                    g_app->regions.push_back(nr);\n                    g_app->studio.MarkPreviewDirty();",
            "                    g_app->regions.push_back(nr);",
        ),
    ],
)
def test_region_mutation_guard_catches_regressions(filename: str, old: str, new: str) -> None:
    srcs = _editor_shell_sources()
    assert old in srcs[filename]
    srcs[filename] = srcs[filename].replace(old, new, 1)
    with pytest.raises(AssertionError, match=re.escape(filename)):
        _check_all_region_mutations_mark_preview_dirty(srcs)


# --------------------------------------------------------------------------- #61: DeepScan concurrency & spoof guards


def test_wm_lfm_done_ignores_unbacked_messages() -> None:
    case = _block(WNDPROC, "case WM_LFM_DONE: {", "\n    }\n")
    assert "if (!have) return 0;" in case
    assert case.index("if (!have) return 0;") < case.index("OnLfmDeepScanDone(hwnd, msg_gen, &rep);")
    assert "have ? &rep : nullptr" not in case


def test_invalidate_lfm_job_clears_pending_flags() -> None:
    fn = _block(APP_STATE, "static void InvalidateLfmJob() {", "\n}\n")
    assert "g_lfm.pending_auto = false;" in fn
    assert "g_lfm.pending_manual = false;" in fn


NATIVE_APPLY_CHECKS = [
    "REVIEW->SAFE downgrades (review & number) mark preview dirty (1->2) and flag uncommitted learning",
    "review hit promotes to REDACT and marks preview dirty",
    "user_overridden SAFE review region survives DeepScan",
    "user_overridden SAFE region blocks candidate merge and duplicate REDACT",
    "non-overridden candidate merges to REDACT and marks preview dirty",
    "user_overridden SAFE region blocks fallback number REDACT",
    "spoofed idle and active WM_LFM_DONE are ignored",
    "wrong-generation WM_LFM_DONE leaves ready report intact",
    "real WM_LFM_DONE is consumed exactly once",
    "manual DeepScan while older scan runs queues pending_manual without auto downgrade",
]


def test_deepscan_apply_and_wm_lfm_done_native(tmp_path: Path) -> None:
    """Compile and run the real C++ ApplyDeepScanReport, StartLfmDeepScan, and WM_LFM_DONE logic."""
    if os.name == "nt":
        pytest.skip("on Windows PrivateShot.exe carries the compiled shell")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")

    start_head = "static void StartLfmDeepScan(HWND hwnd, bool is_auto, PS_DeepScanOptions opt) {"
    start_body = start_head + _block(DEEPSCAN, start_head, "\n}\n") + "\n}\n\n"
    apply_head = "static void ApplyDeepScanReport(HWND hwnd, const PS_DeepScanReport& rep, bool is_auto) {"
    apply_body = apply_head + _block(DEEPSCAN, apply_head, "\n}\n\n// Applies the active layers") + "\n}\n"
    (tmp_path / "deepscan_apply.inc").write_text(start_body + apply_body, encoding="utf-8")

    wm_body = _block(WNDPROC, "case WM_LFM_DONE: {", "\n    }\n")
    (tmp_path / "wm_lfm_done.inc").write_text(wm_body + "\n", encoding="utf-8")

    exe = tmp_path / "deepscan_apply_check"
    build = subprocess.run(
        [
            compiler,
            "-std=c++17",
            "-O1",
            "-pthread",
            f"-I{tmp_path}",
            str(ROOT / "tests" / "native" / "deepscan_apply_check_main.cpp"),
            "-o",
            str(exe),
        ],
        capture_output=True,
        text=True,
        timeout=300,
        check=False,
    )
    assert build.returncode == 0, f"deepscan_apply_check failed to build:\n{build.stderr}"
    run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=300, check=False)
    assert run.returncode == 0, f"deepscan_apply_check failed:\n{run.stdout}\n{run.stderr}"
    assert "[FAIL]" not in run.stdout, run.stdout
    printed = [line[len("[OK]   ") :] for line in run.stdout.splitlines() if line.startswith("[OK]   ")]
    assert printed == NATIVE_APPLY_CHECKS, run.stdout


# --------------------------------------------------------------------------- #62: Cross-cutting WndProc lParam guard


LPARAM_STRUCT_CAST = re.compile(
    r"reinterpret_cast<\s*(?:const\s+)?([A-Za-z0-9_:]+)\s*\*\s*>\(\s*lParam\s*\)"
)


def _check_all_wndproc_lparam_casts(sources: dict[str, str]) -> None:
    """Every struct-pointer cast of lParam in src/native/ must have a null guard directly above it,
    and every CREATESTRUCTW cast must reject already-initialized userdata and null lpCreateParams."""
    cast_count = 0
    for rel, text in sorted(sources.items()):
        lines = text.splitlines()
        for idx, line in enumerate(lines):
            match = LPARAM_STRUCT_CAST.search(line)
            if not match:
                continue
            cast_count += 1
            struct_type = match.group(1)
            before = "\n".join(lines[max(0, idx - 6) : idx])
            after = "\n".join(lines[idx : min(len(lines), idx + 5)])
            assert ("lParam == 0" in before) or ("lParam != 0" in before), (
                f"{rel}:{idx + 1}: unchecked lParam cast to {struct_type}*"
            )
            if struct_type == "CREATESTRUCTW":
                assert "!= nullptr || lParam == 0" in before, (
                    f"{rel}:{idx + 1}: WM_CREATE/WM_NCCREATE does not guard existing GWLP_USERDATA"
                )
                assert re.search(r"if\s*\(\s*!(?:cs->lpCreateParams|[A-Za-z_]\w*)\s*\)\s*return\s*(?:-1|FALSE);", after), (
                    f"{rel}:{idx + 1}: WM_CREATE/WM_NCCREATE does not null-check lpCreateParams"
                )
    assert cast_count >= 13, f"expected >= 13 guarded lParam struct casts across src/native, found {cast_count}"


def _native_sources() -> dict[str, str]:
    return {
        p.name: p.read_text(encoding="utf-8", errors="replace")
        for p in sorted(NATIVE.iterdir())
        if p.suffix in {".h", ".cpp"}
    }


def test_every_wndproc_lparam_struct_cast_is_guarded() -> None:
    _check_all_wndproc_lparam_casts(_native_sources())


@pytest.mark.parametrize(
    "filename,old,new",
    [
        ("win32_wndproc.h", "if (lParam == 0) return 0;\n        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);",
         "auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);"),
        ("win32_edge_sliders.h", "if (sw != nullptr || lParam == 0) return FALSE;\n", ""),
        ("scroll_capture_window.cpp", "if (lParam == 0) return FALSE;\n            auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);",
         "auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);"),
        ("win32_monitor_picker.h", "if (!mp) return -1;\n", ""),
        ("dialogs_ui.cpp", "if (!cs->lpCreateParams) return -1;\n", ""),
    ],
)
def test_wndproc_lparam_guard_catches_regressions(filename: str, old: str, new: str) -> None:
    srcs = _native_sources()
    assert old in srcs[filename]
    srcs[filename] = srcs[filename].replace(old, new, 1)
    with pytest.raises(AssertionError):
        _check_all_wndproc_lparam_casts(srcs)


# --------------------------------------------------------------------------- #63: MonitorPicker capture safety


def test_capture_screen_rect_captures_into_temp_buffer_before_stashing() -> None:
    body = _block(MONITOR_PICKER, "bool CaptureScreenRectToEditor(", "\n}\n")
    assert "std::vector<uint8_t> captured_bgra;" in body
    assert body.index("CaptureRectToRAM(") < body.index("CommitPendingLearning(")
    assert body.index("CommitPendingLearning(") < body.index("CommitActiveEditorToTraySlot();")
    assert "InferenceEngine::SecureZeroAndVerify(captured_bgra);" in body


def _check_monitor_picker_dpi_guard_and_budget(picker: str) -> None:
    line_count = picker.count("\n")
    assert line_count <= 500, f"win32_monitor_picker.h exceeds 500-line budget: {line_count}"
    state = _block(picker, "struct MonitorPickerState {", "\n};")
    assert "bool armed = false;" in state, "MonitorPickerState misses armed flag"

    proc = _block(picker, "LRESULT CALLBACK MonitorPickerWndProc(", "\n// Shared capture path")
    dpi_branch = _block(proc, "case WM_WTSSESSION_CHANGE:", "case WM_DESTROY:")
    guard = "if (msg == WM_DPICHANGED && mp && !mp->armed) {"
    assert guard in dpi_branch, "initial WM_DPICHANGED before loop start is not guarded"
    assert dpi_branch.index(guard) < dpi_branch.index("session::EndsCapture(msg, wParam)"), (
        "initial WM_DPICHANGED guard must run before session::EndsCapture cancellation"
    )
    pre_arm = dpi_branch.split(guard, 1)[1].split("session::EndsCapture(msg, wParam)", 1)[0]
    assert "if (lParam != 0)" in pre_arm and "SetWindowPos(" in pre_arm and "return 0;" in pre_arm
    assert "mp->done = true" not in pre_arm

    run = _block(picker, "void RunVisualMonitorPicker(", "\n// 1-click capture")
    assert "mp.armed = true;" in run, "RunVisualMonitorPicker never arms the picker"
    assert run.index("CreateWindowExW(") < run.index("mp.armed = true;") < run.index("GetMessageW("), (
        "mp.armed must be set after CreateWindowExW and before entering the message loop"
    )


def test_monitor_picker_guards_initial_wm_dpichanged_and_line_budget() -> None:
    _check_monitor_picker_dpi_guard_and_budget(MONITOR_PICKER)


@pytest.mark.parametrize(
    "old,new",
    [
        ("if (msg == WM_DPICHANGED && mp && !mp->armed) {", "if (false && msg == WM_DPICHANGED && mp && !mp->armed) {"),
        ("        mp.armed = true;\n", ""),
    ],
)
def test_monitor_picker_dpi_guard_catches_regressions(old: str, new: str) -> None:
    assert old in MONITOR_PICKER
    broken = MONITOR_PICKER.replace(old, new, 1)
    with pytest.raises(AssertionError):
        _check_monitor_picker_dpi_guard_and_budget(broken)


# --------------------------------------------------------------------------- #64: Hilfe & Wiki factual parity


def test_hilfe_and_wiki_match_shipped_n12_n8_and_n9() -> None:
    # Exact refused pack count from win32_knowledge_pack_reject.h
    refuse_calls = len(re.findall(r'\brefuse\("', KP_REJECT))
    # Plus extra direct ++refused; cases outside the refuse(...) lambda body
    total_inc = KP_REJECT.count("++refused;")
    expected_refused = refuse_calls + (total_inc - 1)
    assert expected_refused == 10, f"expected 10 refused pack checks, found {expected_refused}"

    expected_n8_line = (
        f"knowledge pack: {expected_refused} packs refused on the import way, the profile as it was after each (block N8)"
    )
    assert expected_n8_line in HILFE, "PrivateShot_Hilfe.html N8 refused pack count is stale"
    assert expected_n8_line in WIKI_SEC, "Security-and-GDPR-Verification.md N8 refused pack count is stale"
    assert expected_n8_line in ACCEPTANCE, "ACCEPTANCE_TESTS.md N8 refused pack count is stale"

    # No stale N12 silence claim or stale 7-pack wording in active docs
    assert "lernen ohne Banner" not in HILFE
    assert "sieben abgelehnte Pakete" not in HILFE
    assert "7 packs refused" not in HILFE
    assert "7 packs refused" not in WIKI_SEC

    # Both Hilfe and Einstellungen-und-Schutzebenen.md must list all shipped N12 paths
    for doc_name, doc_text in (
        ("PrivateShot_Hilfe.html", HILFE),
        ("docs/wiki/Einstellungen-und-Schutzebenen.md", WIKI_SETTINGS),
    ):
        for phrase in ("Wechsel auf ein nächstes Bild", "Zeile des Zurücksetzens"):
            assert phrase in doc_text, f"{doc_name} missing N12 path wording {phrase!r}"

    # All [PASS] N9 lines emitted by file_guard_engine.cpp must appear in Hilfe & Security Wiki
    n9_prefixes = sorted(set(re.findall(r"\[PASS\] N9 [a-z ]+:", FILE_GUARD)))
    assert len(n9_prefixes) == 6, f"unexpected N9 pass lines: {n9_prefixes}"
    for prefix in n9_prefixes:
        assert prefix in HILFE, f"PrivateShot_Hilfe.html missing N9 output line {prefix!r}"
        assert prefix in WIKI_SEC, f"Security-and-GDPR-Verification.md missing N9 output line {prefix!r}"
