"""The learning profile on disk: saved whole or not at all, and lying where the
program reads it again.

Both live in the engine (`privateshot_inference.cpp`); the Windows CI builds the
binary and runs its self-tests. These tests read the source, so a change that
writes the profile in place again, or saves it where nothing reads it, fails here.
"""
from __future__ import annotations

from tests.app_source import NATIVE

ENGINE = (NATIVE / "privateshot_inference.cpp").read_text(encoding="utf-8")


def _block(source: str, head: str, tail: str) -> str:
    assert head in source, f"the block is gone or was renamed: {head.strip()[:70]}"
    return source.split(head, 1)[1].split(tail, 1)[0]


def test_the_profile_is_saved_whole_or_not_at_all() -> None:
    save = _block(ENGINE, "bool SaveHeuristicsTo(const std::wstring& target) const {", "\n    }\n")
    written = "std::ofstream ofs(tmp, std::ios::trunc);"
    assert written in save and "const std::wstring tmp = target + L\".tmp\";" in save, "the new profile goes straight into the old one"
    assert save.index("const std::wstring tmp = target + L\".tmp\";") < save.index(written)
    assert save.index(written) < save.index("if (!ofs) return false;"), "a file that cannot be opened is written on"
    # The stream is asked and closed before the file takes the old one's place.
    assert save.index(written) < save.index("ofs.flush();") < save.index("const bool whole = static_cast<bool>(ofs);") < save.index("ofs.close();")
    assert save.index("ofs.close();") < save.index("MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)")
    # Neither a half file nor a whole one that could not be moved stays beside the profile.
    assert save.count("DeleteFileW(tmp.c_str());") == 2, "a file beside the profile is left behind on failure"


def test_a_place_that_takes_no_profile_gives_way_to_appdata() -> None:
    outer = _block(ENGINE, "bool SaveHeuristics() const {", "\n    }\n")
    assert "std::wstring target = HeuristicsFilePath();\n        if (target.empty()) return false;" in outer
    # Every refusal of the place counts. Only the failed opening did before; a folder that lets a
    # file be created but not moved refused every save, and nothing else was tried.
    assert "if (SaveHeuristicsTo(target)) return true;" in outer
    assert outer.index("SaveHeuristicsTo(target)") < outer.index("if (fallback != target) return SaveHeuristicsTo(fallback);")
    assert "MoveFileExW" not in outer and "ofstream" not in outer, "a second writer beside SaveHeuristicsTo"


def test_a_profile_a_variable_named_is_not_given_way() -> None:
    """%APPDATA% is where the profile of the user lies. A self-test, the bench and the developer
    diagnosis name an isolated profile with PRIVATESHOT_HEURISTICS_PATH; a save of theirs that
    failed was given way to the profile of the user (found in the self-pentest of the acceptance)."""
    outer = _block(ENGINE, "bool SaveHeuristics() const {", "\n    }\n")
    gate = "if (!ReadEnvVarDynamic(kProfileVariable).empty()) return false;"
    assert outer.count(gate) == 1, "the gate is gone, or stands twice"
    assert outer.index("if (SaveHeuristicsTo(target)) return true;") < outer.index(gate) < outer.index('GetEnvironmentVariableW(L"APPDATA"')
    # Asked with the name the path asks: one constant, so the two cannot drift apart.
    path = _block(ENGINE, "static std::wstring HeuristicsFilePath() {", "\n    }\n")
    assert "std::wstring custom_p = ReadEnvVarDynamic(kProfileVariable);" in path
    # A pointer is no integral type: as a member of its class the constant is inline, or the
    # compiler stops at it (C2864 on the Windows CI, where the first push of this fix ended).
    assert 'static inline const wchar_t* const kProfileVariable = L"PRIVATESHOT_HEURISTICS_PATH";' in ENGINE


def test_a_folder_nobody_writes_keeps_the_profile_where_it_is_read() -> None:
    path = _block(ENGINE, "static std::wstring HeuristicsFilePath() {", "\n    }\n")
    assert "if (portable) {" in path, "the copy beside the program is no longer told apart"
    portable = _block(path, "if (portable) {", "\n            }\n")
    assert "static const bool takes_files = FolderTakesFiles(exe_dir);" in portable, "the folder beside the program is not asked"
    # A profile that lies beside the program is read first, whatever the medium allows. Asked
    # before, the answer sent a copy on a medium nobody writes to a fresh profile under %APPDATA%
    # at every start - and nothing it learned came back.
    existing = "if (GetFileAttributesW(beside.c_str()) != INVALID_FILE_ATTRIBUTES) return beside;"
    assert existing in portable and portable.index(existing) < portable.index("FolderTakesFiles(exe_dir)")
    assert portable.count("return beside;") == 2, "a profile beside the program is read on one way only"
    # The place a self-test names is taken as it is, before anything is asked of a folder.
    assert path.index("ReadEnvVarDynamic(kProfileVariable)") < path.index("if (portable) {")
    probe = _block(ENGINE, "static bool FolderTakesFiles(const std::wstring& dir) {", "\n    }\n")
    assert "CreateFileW(" in probe and "DeleteFileW(" in probe, "the question leaves a file behind, or asks nothing"
    # Asked with the steps of the save: create, move over the old one, take away.
    assert "MoveFileExW(beside.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)" in probe, "the question does not ask the step of the save"
    assert "const bool gone = DeleteFileW(target.c_str()) != FALSE;" in probe, "a file that cannot be taken away says yes"
    # Taken away in either case: the short form left the probe behind when the move failed.
    assert "return answer && gone;" in probe and "return answer && DeleteFileW" not in probe, "the question leaves its file behind"
