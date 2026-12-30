"""Block N6 for the settings file: a damaged file costs its defaults field by
field, and a save never leaves half a file behind.

The reader and the writer live in one part and change together; what the
values mean is checked by the selftest of the shipped binary (CI runs it).
"""
from __future__ import annotations

import re
from pathlib import Path

from tests.app_source import NATIVE, app_source

ROOT = Path(__file__).resolve().parent.parent
PART = (NATIVE / "win32_settings_file.h").read_text(encoding="utf-8")
BUILD = (ROOT / "build_native.py").read_text(encoding="utf-8")
CI = (ROOT / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8")


def _block(source: str, head: str, tail: str) -> str:
    return source.split(head, 1)[1].split(tail, 1)[0]


def test_reader_and_writer_are_the_same_fields_in_the_same_order() -> None:
    reader = _block(PART, "void ReadUiSettings(std::istream& in, UiSettings& s) {", "\n    std::string token;")
    writer = _block(PART, "std::string WriteUiSettings(const UiSettings& s) {", "\n}\n")
    # The reader names what it takes; the version number of the category line is the one extra.
    read_fields = [name for name in re.findall(r">> (\w+)", reader) if name != "cat_version"]
    written_fields = re.findall(r"s\.(\w+)", writer)
    assert len(written_fields) == 11 and len(set(written_fields)) == 11, "a field of the file went missing or is written twice"
    assert read_fields == written_fields[:9], "the numbers are not read in the order they are written"
    assert written_fields[9:] == ["diag_pipe", "quick_pattern"], "the key=value lines are not the last two fields"


def test_a_number_out_of_range_leaves_its_field_alone() -> None:
    reader = _block(PART, "void ReadUiSettings(std::istream& in, UiSettings& s) {", "\n    std::string token;")
    # Every line that hands a number to a field carries a condition on that number.
    for line in reader.splitlines():
        if "s." in line and "if (" not in line and "s.hotkey_mods" not in line and "s.hotkey_vk" not in line and "s.cat_mask = cat_mask" not in line:
            raise AssertionError(f"a field is set without a condition: {line.strip()}")
    assert "0.90f" in reader and "2.20f" in reader and "delay_sec >= 1 && delay_sec <= 120" in reader
    assert "hotkey_vk <= 0xFF" in reader, "a key code that is no key turns the hotkey off instead of leaving the default"


def test_unknown_lines_are_read_past() -> None:
    tail = PART.split("std::string token;", 1)[1].split("\n}\n", 1)[0]
    assert "while (in >> token) {" in tail
    assert "break;" not in tail and "setstate" not in tail, "an unknown line ends the reading"
    assert 'token.rfind("quick_pattern=", 0) == 0' in tail
    # The pipe is switched by its line alone; a bare number would come from a line nobody wrote.
    assert 'token == "diag_pipe=1") s.diag_pipe = true;' in tail and 'token == "diag_pipe=0") s.diag_pipe = false;' in tail
    assert 'token == "1"' not in tail and 'token == "0"' not in tail, "a bare number switches the diagnostic pipe"
    test = _block(PART, "int RunSettingsSelfTest() {", "\n}\n")
    assert "a bare number is no line of this file: the pipe stays as it was" in test


def test_saving_goes_through_a_file_beside_and_replaces_the_old_one() -> None:
    shell = app_source()
    save = _block(shell, "void SaveUiPreferences() {", "\n}\n")
    assert "ReplaceFileWith(" in save
    assert "std::ios::trunc" not in save and "ofstream" not in save, "the settings file is written in place"
    replace = _block(PART, "bool ReplaceFileWith(const std::wstring& path, const std::string& text) {", "\n}\n")
    assert 'path + L".tmp"' in replace, "the new text does not go to a file beside the old one"
    assert "ReplaceFileW(" in replace, "the old file is not replaced in one step"
    assert "FlushFileBuffers(" in replace, "the new text is not on disk before it takes the old one's place"
    assert replace.count("DeleteFileW(tmp.c_str());") == 2, "a file beside the old one is left behind on failure"
    # Fallback only where there is nothing to replace; a failed replacement keeps the old file.
    assert "GetLastError() == ERROR_FILE_NOT_FOUND && MoveFileExW(" in replace


def test_the_self_test_never_touches_the_file_of_the_user() -> None:
    test = _block(PART, "int RunSettingsSelfTest() {", "\n}\n")
    assert "GetTempPathW(" in test and "CreateDirectoryW(" in test
    assert "GetUiConfigPath(" not in test and "APPDATA" not in test, "the selftest reads or writes where the user's file lies"
    assert "SaveUiPreferences(" not in test
    for text in ('"wide 1 2 0 7 3 65 1 31 3', '"99 1 2 0 7 3 65 1 31 3', '"1.50 7 2 1 7 3 65 1 31 3', '"1.50 1 2 1 7 3 99999 1 31 3'):
        assert text in test, f"no rubbish case {text}"


def test_ci_runs_the_settings_selftest() -> None:
    assert BUILD.count('"--test-settings"') == 1, "the build step does not run it"
    assert '"--test-settings"' in CI
    switch = app_source().split("int wmain(", 1)[1]
    gate = switch.index("CheckStartGate(session_mutex)")
    assert 0 <= switch.index('L"--test-settings"') < gate, "the switch lies behind the start gate: a raised runner could not ask"
