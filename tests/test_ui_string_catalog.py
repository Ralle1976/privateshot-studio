"""The catalog of interface text (block M) and the ratchet around it.

Every string the program shows comes from one place, `src/native/ui_strings.*`, with
German and English side by side in the source. These tests read that place and watch
the rest of `src/native/` for text that stands somewhere else.

M1 is a ratchet per file: the number of literal wide strings in a watched file may
only fall. A new string in a drawing or dialog file fails the test, and the way out
is the catalog, not a higher number. The file list is part of the test, so a file
that appears under `src/native/` fails until it is listed, and a listed file that is
gone fails too.
"""

from __future__ import annotations

import fnmatch
import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / "src" / "native"
CATALOG_H = NATIVE / "ui_strings.h"
CATALOG_CPP = NATIVE / "ui_strings.cpp"

# Self-tests and renderers write what a check or a proof needs, the CLI help is
# English for scripts, the catalog is the catalog: none of them speaks to the user
# in the window. "Selftest" is read by intent - the tree spells it `_selftest.`,
# `_selftest_rest.`, `selftest_desktop.` and `cli_selftests.`.
UNWATCHED = ("*selftest*", "win32_proofs.h", "win32_tray_proof.h", "win32_cli_devtools.h", "ui_strings.*")

# M1, measured when the catalog was born: literal wide strings per watched file.
# A number may only fall. When one does, lower it here, or the string can come back.
BASELINE = {
    "annotation_ops.cpp": 3,
    "app_version.h": 1,
    "capture_proof.cpp": 7,
    "capture_proof_scroll.cpp": 2,
    "capture_scene.cpp": 13,
    "console_attach.h": 0,
    "diag_pipe.cpp": 55,
    "diag_pipe.h": 1,
    "dialogs_ui.cpp": 114,    # 385 since #65: the names of the fixtures of the multi-frame self-test block and its three synthetic lines, minus the label of an attachment page that now stands once - fixtures and no text; the index error of a picture replaced the one-page error
    "file_guard_engine.cpp": 385,
    # 4 since block N9: the mark on the guard's own output, the separators, the digits, the space with the bracket - a name, no text.
    "file_guard_output_name.h": 4,    # 278 since #65: the empty line in front of the note on a file with several pictures - layout, no text
    "file_guard_ui.cpp": 278,
    "fragment_anchor.cpp": 13,
    "image_file_io.cpp": 24,
    "image_orientation.cpp": 3,
    "installer_main.cpp": 128,
    # 59 since block N: two switches of self-tests (session limits, settings), words for scripts.
    "main_win32.cpp": 59,
    # 64 since the Stage-4 audit and acceptance of block N: the name of the variable that names
    # a profile is one constant, read where the path is chosen and where the fallback is refused;
    # the rest are names from the audit - the probe file, the ending of the file beside the profile.
    "privateshot_inference.cpp": 64,
    "quick_export.cpp": 27,
    "scroll_capture_pill.cpp": 8,
    "scroll_capture_window.cpp": 7,
    "session_tray.cpp": 3,
    "snip_overlay.cpp": 3,
    "snip_overlay_paint.cpp": 6,
    "studio_ui.cpp": 200,
    "studio_ui.h": 3,
    "ui_text.cpp": 1,
    "v2_ui.cpp": 18,
    "win32_action_dispatch.h": 36,
    "win32_app_state.h": 3,
    "win32_capture.h": 12,
    "win32_countdown.h": 8,
    "win32_delay_dialog.h": 25,
    "win32_diag_pipe.h": 6,
    "win32_edge_sliders.h": 10,
    "win32_editor_layout.h": 24,
    "win32_image_file_open.h": 6,
    # 8 since block N8, its Stage-4 audit and the acceptance: the folder of a user under %APPDATA%
    # and the two parts of the way to a profile there, one variable of the fallback - names, no text.
    "win32_knowledge_pack_reject.h": 8,
    "win32_learning_ui.h": 40,
    "win32_lfm_deepscan.h": 24,
    "win32_main_window_paint.h": 25,
    "win32_menus_dialogs.h": 47,
    "win32_monitor_picker.h": 21,
    "win32_session_limits.h": 2,
    "win32_session_tray.h": 9,
    "win32_settings_file.h": 6,
    "win32_studio_actions.h": 55,
    "win32_theme_prefs.h": 33,
    "win32_wndproc.h": 8,
    "window_capture.cpp": 3,
}

# The rest of the watched files: no literal wide string when the catalog was born.
# They stay on the list so that a first one is noticed.
CLEAN = (
    "annotation_ops.h", "capture_proof.h", "capture_proof_parts.h", "capture_scene.h", "card_glue.cpp", "card_glue.h",
    "credential_label.cpp", "credential_label.h", "diag_pipe_answer.h", "dialogs_ui.h", "export_policy.cpp", "export_policy.h",
    "file_guard.h", "file_guard_ui.h", "fragment_anchor.h", "image_decode.cpp", "image_decode.h",
    "image_file_io.h", "image_orientation.h",
    "installer_resource.h", "ip_detect.cpp", "ip_detect.h", "key_rescue.cpp", "key_rescue.h", "label_glue.cpp",
    "label_glue.h", "label_value.cpp", "label_value.h", "monitor_geometry.cpp", "monitor_geometry.h",
    "name_in_filename.cpp", "name_in_filename.h", "name_list.cpp", "name_list.h", "privateshot_inference.h",
    "quick_export.h", "redaction_ops.h", "redaction_ops_box.cpp", "redaction_ops_box.h", "redaction_ops_history.cpp",
    "redaction_ops_history.h", "redaction_ops_pixel_ops.cpp", "redaction_ops_pixel_ops.h",
    "redaction_ops_smartfill.cpp", "redaction_ops_smartfill.h", "redaction_ops_style.cpp", "redaction_ops_style.h",
    "redaction_ops_types.h", "redaction_ops_utils.cpp", "redaction_ops_utils.h", "redaction_ops_verify.cpp",
    "redaction_ops_verify.h", "resource.h", "scroll_capture.cpp", "scroll_capture.h", "scroll_stitch.cpp",
    "scroll_stitch.h", "scroll_stitch_read.cpp", "scroll_stitch_rows.cpp", "scroll_stitch_rows.h",
    "segment_reread.cpp", "segment_reread.h", "session_messages.h", "session_tray.h", "snip_overlay.h",
    "snip_overlay_target.cpp",
    "ui_shapes.cpp", "ui_shapes.h", "ui_text.h", "v2_ui.h", "win32_draw_helpers.h", "window_capture.h",
)

# M2: rows without English. The number may only fall, and with the language switch it is 0.
MISSING_ENGLISH = 5

# The detector's own word lists. An entry of the catalog is never one of their words.
WORD_LISTS = ("src/pipeline/ui_vocabulary.py", "src/pipeline/label_vocabulary.py")

# Sources that decide what gets redacted: none of them reads the catalog.
DETECTION_SOURCES = (
    "privateshot_inference.cpp",
    "credential_label.cpp",
    "label_glue.cpp",
    "label_value.cpp",
    "card_glue.cpp",
    "fragment_anchor.cpp",
    "name_list.cpp",
    "name_in_filename.cpp",
    "key_rescue.cpp",
    "ip_detect.cpp",
)

# M6: a catalog that reads cannot be checked in the source.
DISK_READS = (
    "CreateFile", "ReadFile", "fopen", "ifstream", "fstream", "LoadLibrary", "GetModuleFileName",
    "FindResource", "LoadResource", "MapViewOfFile", "<filesystem>", "GetPrivateProfile", "RegOpenKey", "RegQueryValue",
)
INCLUDES = {"<cstddef>", "<string>", "<string_view>", "<cwchar>", '"ui_strings.h"'}

WIDE_LITERAL = re.compile(r'(?<![A-Za-z0-9_])L"(?:[^"\\\n]|\\.)*"')
ROW = re.compile(r'\{\s*L"((?:[^"\\]|\\.)*)"\s*,\s*L"((?:[^"\\]|\\.)*)"\s*\},?\s*//\s*(\w+)')
PLACEHOLDER = re.compile(r"\{(\d)\}")


def watched() -> list[Path]:
    return [
        path
        for path in sorted(NATIVE.iterdir())
        if path.suffix in (".cpp", ".h") and not any(fnmatch.fnmatch(path.name, pattern) for pattern in UNWATCHED)
    ]


def code_without_comments(text: str) -> str:
    """The source with both comment kinds blanked; string and char literals stay as they are."""
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if text.startswith("//", i):
            while i < n and text[i] != "\n":
                i += 1
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            i = n if end < 0 else end + 2
        elif ch == '"':
            j = i + 1
            while j < n and text[j] != '"':
                if text[j] == "\\":
                    j += 1
                j += 1
            out.append(text[i : j + 1])
            i = j + 1
        elif ch == "'":
            # A short closed piece is a char literal; a digit separator or a lone
            # apostrophe is an ordinary character.
            j = i + 1
            steps = 0
            while j < n and text[j] != "'" and steps < 8:
                if text[j] == "\\":
                    j += 1
                j += 1
                steps += 1
            if j < n and text[j] == "'" and "\n" not in text[i + 1 : j]:
                out.append(text[i : j + 1])
                i = j + 1
            else:
                out.append(ch)
                i += 1
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def wide_literals(text: str) -> list[str]:
    return WIDE_LITERAL.findall(code_without_comments(text))


def rows() -> list[tuple[str, str, str]]:
    """(German, English, key) for every row, in the order of the catalog."""
    block = CATALOG_CPP.read_text(encoding="utf-8").split("constexpr Row kRows[] = {", 1)[1].split("};", 1)[0]
    return ROW.findall(block)


def keys() -> list[str]:
    block = CATALOG_H.read_text(encoding="utf-8").split("enum class UiKey : unsigned {", 1)[1].split("};", 1)[0]
    names = re.findall(r"^\s*(\w+),", block, re.M)
    assert names[-1] == "Count", names
    return names[:-1]


def placeholders(text: str) -> list[str]:
    return PLACEHOLDER.findall(text)


def placeholders_differ(german: str, english: str) -> bool:
    return placeholders(german) != placeholders(english)


def word_list_entries() -> set[str]:
    entries: set[str] = set()
    for name in WORD_LISTS:
        text = (ROOT / name).read_text(encoding="utf-8")
        entries.update(word.lower() for word in re.findall(r'"([^"\n]+)"', text))
    return entries


@pytest.mark.parametrize(
    ("snippet", "expected"),
    [
        (r' DrawText(L"Bereich");', 1),
        (' DrawText(L"a" L"b");', 2),
        (r' MessageBox(L"sag \"ja\"");', 1),
        (' // L"im Kommentar"\n', 0),
        (' /* L"a" */ L"b"', 1),
        (' printf("narrow"); u8"utf8"; U"wide";', 0),
        (' CALL(IDL"x");', 0),
        (" char c = '\"'; L\"a\";", 1),
        (" int n = 1'000'000; L\"a\";", 1),
        (" // don't\n L\"a\";", 1),
    ],
)
def test_the_counter_sees_what_it_should(snippet: str, expected: int) -> None:
    """The ratchet is only as good as its counter: it counts wide literals, nothing around them."""
    assert len(wide_literals(snippet)) == expected, snippet


def test_the_watch_list_is_the_tree() -> None:
    """A file that appeared is not watched until it is listed; a listed file that is gone fails."""
    assert [path.name for path in watched()] == sorted([*BASELINE, *CLEAN])


def listed_counts() -> dict[str, int]:
    return {**dict.fromkeys(CLEAN, 0), **BASELINE}


def measured_counts() -> dict[str, int]:
    return {path.name: len(wide_literals(path.read_text(encoding="utf-8", errors="replace"))) for path in watched()}


def test_no_file_gains_a_literal_wide_string() -> None:
    """M1: a new string in a drawing or dialog file fails here. The way out is the catalog."""
    listed = listed_counts()
    risen = {name: (listed[name], count) for name, count in measured_counts().items() if count > listed[name]}
    assert not risen, f"literal wide strings appeared outside the catalog (listed, now): {risen}"


def test_a_fallen_number_is_written_back() -> None:
    """A string that moved into the catalog lowers its file's number - write that down, or it can come back."""
    listed = listed_counts()
    sunken = {name: (listed[name], count) for name, count in measured_counts().items() if count < listed[name]}
    assert not sunken, f"strings left these files - lower the baseline (listed, now): {sunken}"


def built_stems() -> list[str]:
    build = (ROOT / "build_native.py").read_text(encoding="utf-8")
    stems = re.search(r"for stem in \((.*?)\):", build, re.S)
    assert stems, "build_native.py no longer names its sources in one tuple"
    return re.findall(r'"(\w+)"', stems.group(1))


def test_the_build_compiles_the_catalog() -> None:
    assert "ui_strings" in built_stems(), "ui_strings is not in the list of sources"


def test_the_program_runs_the_checks_too() -> None:
    """The checks are not only a Linux matter: --self-test of the built program runs the same
    function, so the shipping compiler answers for them in every Windows build."""
    assert "ui_strings_selftest" in built_stems(), "the checks are not compiled into the program"
    shell = (NATIVE / "main_win32.cpp").read_text(encoding="utf-8")
    assert '#include "ui_strings.h"\n#include "ui_strings_selftest.h"\n' in shell
    self_test = (NATIVE / "win32_cli_selftests.h").read_text(encoding="utf-8")
    run = self_test.split("int RunSelfTest(const std::wstring& out_png) {", 1)[1].split("\n}\n", 1)[0]
    assert "if (privateshot::ui::RunUiStringsSelfTest() != 0) return 6;" in run


def test_rows_match_the_keys_in_order() -> None:
    """The compiler pairs a key with a row by position; the comment of a row is what lets a reader see it."""
    catalog = rows()
    assert catalog, "the catalog has no row"
    assert [key for _, _, key in catalog] == keys()
    assert len(set(keys())) == len(keys())


def test_every_row_says_something_in_german() -> None:
    for german, _, key in rows():
        assert german and german == german.strip(), f"{key}: the German text is empty or frayed"


def test_the_compiler_counts_rows_and_keys_too() -> None:
    source = CATALOG_CPP.read_text(encoding="utf-8")
    assert "static_assert(sizeof(kRows) / sizeof(kRows[0]) == static_cast<size_t>(UiKey::Count)" in source


def test_rows_without_english_only_become_fewer() -> None:
    """M2: English arrives area by area. Until the switch exists, the gap is a number that only falls."""
    missing = [key for _, english, key in rows() if not english]
    assert len(missing) == MISSING_ENGLISH, f"rows without English (was {MISSING_ENGLISH}): {missing}"


def test_placeholders_are_the_same_in_both_languages() -> None:
    """M3: count and order of the placeholders, and none that is not {0} to {9} one after the other."""
    for german, english, key in rows():
        for text in (german, english):
            if not text:
                continue
            found = placeholders(text)
            assert sorted(set(found)) == [str(digit) for digit in range(len(set(found)))], f"{key}: {found} leaves a gap"
            assert text.count("{") == len(found) == text.count("}"), f"{key}: a brace that is no placeholder: {text}"
        if english:
            assert not placeholders_differ(german, english), f"{key}: {german!r} vs {english!r}"


@pytest.mark.parametrize(
    ("german", "english", "differs"),
    [
        ("{0} von {1}", "{1} of {0}", True),
        ("{0} px", "px", True),
        ("{0}", "{0}", False),
        ("{0} und {1}", "{0} and {1}", False),
        ("{0} · {1}", "{1} · {0}", True),
    ],
)
def test_the_placeholder_check_catches_a_drifted_translation(german: str, english: str, differs: bool) -> None:
    assert placeholders_differ(german, english) is differs


def test_no_catalog_entry_is_part_of_a_word_list() -> None:
    """M4: the catalog holds interface text; a word the detector decides by never stands in it as an entry."""
    words = word_list_entries()
    assert {"cancel", "name"} <= words, "the word lists were not read"
    hit = [key for german, english, key in rows() for text in (german, english) if text and text.lower() in words]
    assert not hit, f"catalog rows that are detector words: {hit}"


def test_the_detector_never_reads_the_catalog() -> None:
    """A translation must not be able to change what gets redacted: the detector's sources leave the catalog alone."""
    for name in DETECTION_SOURCES:
        text = (NATIVE / name).read_text(encoding="utf-8", errors="replace")
        assert "ui_strings.h" not in text, f"{name} includes the catalog"
        assert "UiKey" not in text and "ui::Str" not in text, f"{name} takes its words from the catalog"


def test_the_catalog_reads_nothing_from_disk() -> None:
    """M6: two languages in the executable, no language files - and no Windows header, so it builds anywhere."""
    for path in (CATALOG_H, CATALOG_CPP):
        text = path.read_text(encoding="utf-8")
        found = [call for call in DISK_READS if call in text]
        assert not found, f"{path.name}: {found}"
        assert set(re.findall(r"^#include\s+(\S+)", text, re.M)) <= INCLUDES


HINT_KEYS = ("Pfeile", "Umschalt", "Eingabe", "Strg+Eingabe", "Esc")

# Every line the check program prints, in its order.
CHECKS = [
    "lang=en is English on a German Windows",
    "lang=en is English on an English Windows",
    "lang=de is German on a German Windows",
    "lang=de is German on an English Windows",
    "a file without lang= stays German on a German Windows",
    "a file without lang= stays German on an English Windows",
    "no file follows a German display language",
    "no file follows an English display language",
    "the interface is German until the switch exists",
    "Str gives the German row",
] + [
    f"the {version} keyboard hint names {key}" for version in ("long", "short") for key in HINT_KEYS
] + [
    "placeholders fill in order",
    "a placeholder may repeat and change places",
    "a placeholder without an argument stays visible",
    "braces that are no placeholder stay as written",
    "a row without placeholders passes unchanged",
    "a placeholder needs no space around it",
    "a lone brace stays as written",
    "no arguments leaves every placeholder",
    "an argument may be any text",
    "0.99 has a comma in German",
    "0.99 has a point in English",
    "one digit follows the language too",
    "one digit in English",
    "a negative number keeps its sign",
    "no digits give a whole number",
    "Num without a language speaks the interface's",
    "an integer is the same text in both languages",
    "a negative integer keeps its sign",
    "256 MiB reads the same in both languages",
    "44 px reads the same in both languages",
    "a percentage is a whole number, the same text in both languages",
    "Text and Str agree on a row without placeholders",
]


def test_the_catalog_built_here(tmp_path: Path) -> None:
    """M5 and M7 on the running catalog: its pure functions, built with whatever compiler the host has.

    Every check has to be on the list and every list entry printed: a check whose
    wording moved, or one added without being named there, fails.
    """
    if os.name == "nt":
        pytest.skip("on Windows the built PrivateShot.exe runs these checks")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")
    exe = tmp_path / "ui_strings_check"
    build = subprocess.run(
        [
            compiler, "-std=c++17", "-O1", f"-I{NATIVE}",
            str(CATALOG_CPP), str(NATIVE / "ui_strings_selftest.cpp"), str(ROOT / "tests" / "native" / "ui_strings_check_main.cpp"),
            "-o", str(exe),
        ],
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    assert build.returncode == 0, f"the catalog does not build:\n{build.stderr}"
    run = subprocess.run(
        [str(exe)], capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600, check=False
    )
    assert run.returncode == 0, f"the catalog's checks failed:\n{run.stdout}"
    assert "[FAIL]" not in run.stdout, run.stdout
    printed = [line[len("[OK]   ") :] for line in run.stdout.splitlines() if line.startswith("[OK]   ")]
    assert printed == CHECKS, run.stdout
    assert "ui_strings checks: all passed" in run.stdout
