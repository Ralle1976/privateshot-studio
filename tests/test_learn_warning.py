"""A learning step that the local profile could not take is said to the user.

The program learns on commit: a correction the user makes is learned, and the
learning is written to the local profile so that it comes back at the next start.
When the profile could not be written, the learning stays in RAM and is gone at
the next start. The user has to hear that on every path that learns - the dialog
save, the quick save, the replace of the guard, the scroll capture, the opened
file and the learn step itself.

The path is one program, not one function: the commit lives in the engine, the
five paths that learn live in the shell, the text lives in the catalog. These
tests read the source, so a path that learns without saying it fails here.
"""
from __future__ import annotations

import re

import pytest

from tests.app_source import NATIVE

FILES = {
    "learning_ui": "win32_learning_ui.h",
    "app_state": "win32_app_state.h",
    "capture": "win32_capture.h",
    "file_open": "win32_image_file_open.h",
    "monitor_picker": "win32_monitor_picker.h",
    "editor_layout": "win32_editor_layout.h",
    "session_tray": "win32_session_tray.h",
    "actions": "win32_action_dispatch.h",
    "studio": "win32_studio_actions.h",
    "paint": "win32_main_window_paint.h",
    "catalog": "ui_strings.cpp",
}
SOURCES = {key: (NATIVE / name).read_text(encoding="utf-8") for key, name in FILES.items()}

# A call of a learning step, indented like a call: the definitions stand at the left margin.
LEARN_CALL = re.compile(r"\b(CommitPendingLearning|CommitActiveScreenLearning)\(")
# What takes the image - and with it the banner that stands on the screen - away.
TAKES_THE_IMAGE = ("CommitActiveEditorToTraySlot(", "LoadActiveTraySlotToEditor(")
KEEPS_THE_STEP = ("ShowLearnStepBanner(", "LearningProfileWarning(")


def _block(source: str, head: str, tail: str) -> str:
    assert head in source, f"the block is gone or was renamed: {head.strip()[:70]}"
    return source.split(head, 1)[1].split(tail, 1)[0]


def _guard_commit_tells(src: dict[str, str]) -> None:
    """The commit says whether the profile took the step."""
    commit = _block(
        src["learning_ui"],
        "bool CommitActiveScreenLearning(HWND hwnd, bool live_reclassify_current, bool* profile_written) {",
        "\n}\n",
    )
    assert "if (profile_written) *profile_written = true;" in commit, (
        "the commit does not say that the profile took the step"
    )
    failed = "if (profile_written) *profile_written = false;"
    assert failed in commit, "a profile that could not be written is not said"
    assert commit.index("if (!ok) {") < commit.index(failed), (
        "the answer stands outside the branch of the failed write"
    )
    # The caller can ask: the declaration carries the way to ask.
    assert (
        "bool CommitActiveScreenLearning(HWND hwnd, bool live_reclassify_current, bool* profile_written = nullptr);"
        in src["app_state"]
    ), "the caller has no way to ask whether the profile took the step"


def _guard_paths_say_it(src: dict[str, str]) -> None:
    """Every path that learns says it, and the banner that follows a step carries it."""
    # The guard's replace: the file is replaced, the learning is committed.
    replace = _block(src["actions"], "if (id == ID_BTN_GUARD_COMMIT_REPLACE", "\n        return;\n")
    assert "profile_written = g_app->engine.CommitUserLearningAndSave(" in replace, (
        "the replace throws the result of the commit away"
    )
    assert "ui::Str(ui::UiKey::LearningNotWrittenNote)" in replace, "the message box of the replace lies"
    assert "} else if (!profile_written) {" in replace, (
        "the failed/cancelled guard replace drops the unwritten-learning warning"
    )
    assert replace.count("LearningProfileWarning(false, g_app->last_learn_banner)") >= 2, (
        "the guard replace must preserve the warning via LearningProfileWarning on both success and failure/cancel paths"
    )

    # The dialog save: the message box announced a learning that was stored.
    save_as = _block(src["actions"], "if (GetSaveFileNameW(&ofn)) {", "\n    } else if (id == ID_BTN_WIPE")
    assert "const bool profile_written = g_app->engine.CommitUserLearningAndSave(" in save_as, (
        "the save throws the result of the commit away"
    )
    assert "if (profile_written) {" in save_as, "the note of the save does not ask"
    assert "learn_note = ui::Str(ui::UiKey::LearningNotWrittenNote);" in save_as, (
        "the note of the save announces a learning that stayed in RAM"
    )
    assert save_as.count("LearningProfileWarning(false, g_app->last_learn_banner)") >= 2, (
        "the dialog save must preserve the warning on the banner on both success and PNG-save-failure paths"
    )
    assert "err_msg += ui::Str(ui::UiKey::LearningNotWrittenNote);" in save_as, (
        "PNG save failure error dialog drops the unwritten-learning warning"
    )

    # The quick save: the toast is about the file, the banner is about the learning.
    quick = _block(src["studio"], "// Same learn-on-commit as the dialog save", "\n}\n")
    assert "profile_written = g_app->engine.CommitUserLearningAndSave(" in quick, (
        "the quick save throws the result of the commit away"
    )
    assert "ui::Str(ui::UiKey::LearningNotWrittenPlain)" in quick, "the quick save says nothing"

    # The scroll capture: the banner of the strip follows the learning step.
    scroll = _block(src["capture"], "void FinishScrollCapture(", "\n}\n")
    assert "CommitPendingLearning(owner_hwnd, &profile_written);" in scroll, (
        "the scroll capture does not ask whether the profile took the step"
    )
    assert "LearningProfileWarning(profile_written, scroll_text)" in scroll, (
        "the banner of the scroll capture hides the warning"
    )

    # The opened file: the banner of the file follows the learning step.
    opened = _block(src["file_open"], "bool LoadImageFileIntoEditor(HWND hwnd, const std::wstring& path) {", "\n}\n")
    assert "CommitPendingLearning(hwnd, &profile_written);" in opened, (
        "the opened file does not ask whether the profile took the step"
    )
    assert "LearningProfileWarning(" in opened and "profile_written," in opened, (
        "the banner of the opened file hides the warning"
    )

    # The banner of the learn step itself carries the warning.
    commit = _block(src["learning_ui"], "bool CommitActiveScreenLearning(", "\n}\n")
    assert "ui::Str(ui::UiKey::LearningNotWritten," in commit, "the learn step says nothing"


def _shell_headers(src: dict[str, str]) -> list[tuple[str, str]]:
    """Every part of the shell: the given text where there is one, the file otherwise."""
    named = {name: src[key] for key, name in FILES.items()}
    return [(path.name, named.get(path.name) or path.read_text(encoding="utf-8")) for path in sorted(NATIVE.glob("*.h"))]


def _function_around(lines: list[str], index: int) -> list[str]:
    """The lines after `index` up to the end of the function it is in.

    A function of the shell opens with a header at the left margin that ends in `{`
    and closes with a `}` at the left margin; everything inside is indented.
    """
    head = index
    while head > 0 and not (lines[head - 1].endswith("{") and not lines[head - 1][:1].isspace()):
        head -= 1
    end = index
    while end + 1 < len(lines) and lines[end + 1] != "}":
        end += 1
    return lines[index + 1 : end + 1]


def _guard_no_result_thrown_away(src: dict[str, str]) -> None:
    """No path of the shell commits a learning and looks away, nor loses what the step says.

    The step says on the screen whether the profile took it. A path that then puts
    another image on the screen has to carry that over: a stash or a switch takes the
    banner away with the old image, and a text of its own writes over it.
    """
    for key in ("actions", "studio", "learning_ui"):
        text = src[key]
        for match in re.finditer(r"CommitUserLearningAndSave\(", text):
            line = text[text.rfind("\n", 0, match.start()) + 1 : match.start()]
            assert "=" in line, (
                f"{FILES[key]}: the result of a learning commit is thrown away: {line.strip()[:60]}"
            )

    for name, text in _shell_headers(src):
        lines = text.split("\n")
        for index, line in enumerate(lines):
            match = LEARN_CALL.search(line)
            if not match or not line[:1].isspace():
                continue
            where = f"{name}:{index + 1}"
            # The learn-now button speaks on the image it learned; every other step is followed by something else.
            if re.search(r"CommitActiveScreenLearning\(\s*\w+\s*,\s*true\b", line):
                continue
            assert "profile_written" in line, f"{where}: the step is not asked whether the profile took it"
            rest = _function_around(lines, index)
            assert not any("last_learn_banner.clear()" in other for other in rest), (
                f"{where}: the banner of the step is cleared"
            )
            for other in rest:
                if "g_app->last_learn_banner =" in other:
                    assert any(keeps in other for keeps in KEEPS_THE_STEP), (
                        f"{where}: a text of the path writes over the banner of the step: {other.strip()[:60]}"
                    )
            for number, other in enumerate(rest):
                if any(takes in other for takes in TAKES_THE_IMAGE):
                    after = "\n".join(rest[number + 1 :])
                    assert any(keeps in after for keeps in KEEPS_THE_STEP), (
                        f"{where}: the image is taken away and what the step said goes with it"
                    )


def _guard_catalog(src: dict[str, str]) -> None:
    """The warning is text of the catalog, in German and in English."""
    catalog = src["catalog"]
    rows = {
        key: (de, en)
        for de, en, key in re.findall(
            r'\{\s*L"((?:[^"\\]|\\.)*)"\s*,\s*L"((?:[^"\\]|\\.)*)"\s*\},?\s*//\s*(\w+)', catalog
        )
    }
    for key in ("LearningNotWrittenPlain", "LearningNotWrittenAfter", "LearningNotWrittenNote"):
        assert key in rows, f"the catalog has no row for {key}"
        de, en = rows[key]
        assert de and en, f"{key} is without a German or an English text"
        assert "Lerndatei" in de and "learning file" in en, f"{key} does not name the learning file"
    assert "LearningNotWrittenTitle" in rows, "the catalog has no row for LearningNotWrittenTitle"
    assert all(rows["LearningNotWrittenTitle"]), "LearningNotWrittenTitle needs German and English text"
    # The row with a placeholder carries it in both languages.
    assert "{0}" in rows["LearningNotWrittenAfter"][0] and "{0}" in rows["LearningNotWrittenAfter"][1], (
        "the warning in front of a text loses its placeholder in one language"
    )


def _guard_warning_ui_renders(src: dict[str, str]) -> None:
    """Warning banners and the F5 learn dialog render visually distinct, non-clipped warnings (#58)."""
    banner = _block(src["paint"], "if (in.canvas_banner) {", "\n                // Live 9x9 Pipette")
    assert "!g_app->last_banner_is_success" in banner, "PaintMainWindow never reads last_banner_is_success"
    assert "st_theme.review_col" in banner, "warning banner has no distinct warning border color"
    assert "StringFormatFlagsNoWrap" in banner and "StringTrimmingEllipsisCharacter" in banner, (
        "canvas banner must stay single-line with ellipsis trimming to avoid vertical clipping"
    )

    dialog = _block(src["learning_ui"], "void PaintLearnStepDialog(", "\nLRESULT CALLBACK LearnStepDialogWndProc(")
    assert "const bool learned_unsaved = st->info.learned && !st->info.saved;" in dialog
    assert "learned_unsaved ? t.review_col" in dialog, "F5 dialog stays green when !info.saved"
    assert "ui::Str(ui::UiKey::LearningNotWrittenTitle)" in dialog, "F5 dialog still claims success when !info.saved"
    assert "ui::DrawText(gr, sub_txt.c_str(), fSub, Gdiplus::RectF(" in dialog, (
        "F5 dialog subtitle must draw through ui::DrawText inside a bounded RectF"
    )
    assert "gr.DrawString(sub_txt.c_str()" not in dialog, "unbounded DrawString clips warning subtitle"


GUARDS = (_guard_commit_tells, _guard_paths_say_it, _guard_no_result_thrown_away, _guard_catalog, _guard_warning_ui_renders)


def test_the_commit_says_whether_the_profile_took_it() -> None:
    _guard_commit_tells(SOURCES)


def test_every_path_that_learns_says_the_warning() -> None:
    _guard_paths_say_it(SOURCES)


def test_no_path_throws_the_result_away() -> None:
    _guard_no_result_thrown_away(SOURCES)


def test_the_catalog_carries_the_warning_in_both_languages() -> None:
    _guard_catalog(SOURCES)


def test_warning_banners_and_dialog_render_distinctly() -> None:
    _guard_warning_ui_renders(SOURCES)


MUTATIONS = [
    ("learning_ui", "if (profile_written) *profile_written = false;", ""),
    ("actions", "profile_written = g_app->engine.CommitUserLearningAndSave(", "g_app->engine.CommitUserLearningAndSave("),
    ("studio", "profile_written = g_app->engine.CommitUserLearningAndSave(", "g_app->engine.CommitUserLearningAndSave("),
    ("actions", "ui::Str(ui::UiKey::LearningNotWrittenNote)", "std::wstring()"),
    ("studio", "ui::Str(ui::UiKey::LearningNotWrittenPlain)", "std::wstring()"),
    ("capture", "LearningProfileWarning(profile_written, scroll_text)", "scroll_text"),
    ("file_open", "LearningProfileWarning(", "std::wstring("),
    ("capture", "ShowLearnStepBanner(step_banner, profile_written);", ""),
    (
        "capture",
        "std::swap(step_banner, g_app->last_learn_banner);\n    return step_banner;",
        "g_app->last_learn_banner.clear();\n    return step_banner;",
    ),
    ("editor_layout", "CommitPendingLearning(g_app->hwnd, &profile_written);", "CommitPendingLearning(g_app->hwnd);"),
    ("monitor_picker", "ShowLearnStepBanner(step_banner, profile_written);", ""),
    ("session_tray", "CommitPendingLearning(hwnd, &profile_written);", "CommitPendingLearning(hwnd);"),
    (
        "session_tray",
        "g_app->last_learn_banner = LearningProfileWarning(false, g_app->last_learn_banner);",
        "g_app->last_learn_banner.clear();",
    ),
    (
        "session_tray",
        "g_app->last_learn_banner = LearningProfileWarning(\n        profile_written,\n        L\"Datei-W",
        "g_app->last_learn_banner = std::wstring(\n        L\"Datei-W",
    ),
    ("paint", "!g_app->last_banner_is_success", "false"),
    ("paint", "sfVC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);", ""),
    ("learning_ui", "ui::Str(ui::UiKey::LearningNotWrittenTitle)", 'L"Lernschritt erfolgreich"'),
    ("actions", "} else if (!profile_written) {", "} else if (false) {"),
    ("actions", "err_msg += ui::Str(ui::UiKey::LearningNotWrittenNote);", ""),
]


@pytest.mark.parametrize("key,old,new", MUTATIONS, ids=[f"{key}:{old[:34]}" for key, old, _ in MUTATIONS])
def test_the_guard_catches_the_mutation(key: str, old: str, new: str) -> None:
    """Every way of taking the warning away makes a guard red."""
    broken = dict(SOURCES)
    assert old in broken[key], f"the mutation does not fit the source any more: {old[:60]}"
    broken[key] = broken[key].replace(old, new, 1)
    with pytest.raises(AssertionError):
        for guard in GUARDS:
            guard(broken)
