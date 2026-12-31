"""Block N9 for the file guard: its own output is not scanned again, and a file the live way read
goes not through the scanner twice while it stays as it is.

The rule stands twice: as a name (`file_guard_output_name.h`, pure `<string>`, so its cases run
here with whatever compiler the host has) and as a memory of what the live way read last
(`live_read_` in `file_guard_engine.cpp`). The memory starts empty when the judgement moves - the
mask, the engine, or a learning step (the engine counts those: `JudgementGeneration`). The shipped
binary measures all of it on the real watcher (`--test-file-guard`, block N9 a-e in the self-test;
CI runs it). These tests read the source.
"""
from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import pytest

from tests.app_source import NATIVE

ROOT = Path(__file__).resolve().parents[1]
ENGINE = (NATIVE / "file_guard_engine.cpp").read_text(encoding="utf-8")
NAME_H = (NATIVE / "file_guard_output_name.h").read_text(encoding="utf-8")
BUILD = (ROOT / "build_native.py").read_text(encoding="utf-8")

OWN_OUTPUT_CASES = [
    "C:\\vault\\beleg_geschwaerzt.png -> yes",
    "C:\\vault\\beleg_geschwaerzt (2).png -> yes",
    "C:\\vault\\beleg_geschwaerzt (31).pdf -> yes",
    "beleg_geschwaerzt_3748291.png -> yes",
    "bericht_2024_geschwaerzt.docx -> yes",
    "/srv/vault/mail_geschwaerzt.pdf -> yes",
    "C:\\vault\\BELEG_GESCHWAERZT.PNG -> yes",
    "C:\\vault\\Beleg_Geschwaerzt (2).pdf -> yes",
    "BELEG_GESCHWAERZT_12345.PNG -> yes",
    "Beleg_GeScHwAeRzT.JPG -> yes",
    "beleg.png -> no",
    "beleg_geschwaerzt_v2.png -> no",
    "BELEG_GESCHWAERZT_V2.PNG -> no",
    "geschwaerzt.png -> no",
    "GESCHWAERZT.PNG -> no",
    "_GESCHWAERZT.PNG -> no",
    "beleg (2).png -> no",
    "beleg_geschwaerzt (zwei).png -> no",
    "BELEG_GESCHWAERZT (ZWEI).PNG -> no",
    "beleg_geschwaerzt_.png -> no",
    ".geschwaerzt -> no",
]


def _block(source: str, head: str, tail: str) -> str:
    assert head in source, f"the block is gone or was renamed: {head.strip()[:70]}"
    return source.split(head, 1)[1].split(tail, 1)[0]


def _scan() -> str:
    return _block(ENGINE, "    bool ScanSingleFileInternal(\n", "\n    void RecursiveScanDirectory(")


def test_the_own_output_names_build_and_run_here(tmp_path: Path) -> None:
    """The name rule on the running function: the three forms the guard writes, and names that only look like them."""
    if os.name == "nt":
        pytest.skip("on Windows the built PrivateShot.exe runs the self-test with the real watcher")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")
    exe = tmp_path / "own_output_name"
    build = subprocess.run(
        [
            compiler, "-std=c++17", "-O1", f"-I{NATIVE}",
            str(NATIVE / "file_guard_output_name.h"), str(ROOT / "tests" / "native" / "file_guard_output_name_main.cpp"),
            "-o", str(exe),
        ],
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    assert build.returncode == 0, f"the name rule does not build:\n{build.stderr}"
    run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=600, check=False)
    assert run.returncode == 0, f"the cases of the name rule failed:\n{run.stdout}"
    assert "[FAIL]" not in run.stdout, run.stdout
    printed = [line[len("[OK]   own output name? ") :] for line in run.stdout.splitlines() if line.startswith("[OK]   ")]
    assert printed == OWN_OUTPUT_CASES, run.stdout
    assert f"file guard output name: {len(OWN_OUTPUT_CASES)} of {len(OWN_OUTPUT_CASES)} cases right" in run.stdout


def test_the_name_rule_needs_no_windows() -> None:
    includes = [line for line in NAME_H.splitlines() if line.startswith("#include")]
    assert includes == ["#include <string>"], "the name rule grew a dependency on the platform"


def test_every_scan_skips_the_own_output_name() -> None:
    # One door for the live way and for a scan of a folder: what is refused there is never read.
    scan = _scan()
    door = "        if (IsRedactedCopyName(full_path)) return false;\n"
    assert scan.count(door) == 1, "the scan has no door for the guard's own output, or more than one"
    assert scan.index("if (IsPathSuppressed(full_path)) return false;") < scan.index(door) < scan.index("ClassifyFileKind(full_path, kind)")


def test_the_live_way_reads_a_file_once_while_it_stays_as_it_is() -> None:
    scan = _scan()
    same_form = "if (from_live_watch && fp_ok && content_fp != 0) {"
    assert scan.count(same_form) == 2, "looking up and remembering are no longer both bound to the live way"
    lookup, remember = scan.split(same_form)[1:]
    assert "read->second == content_fp) return false;" in lookup.split("StreamDocumentPages(")[0], "a file is skipped on its path alone"
    # Under the judgement of then only: a learning step in between empties the memory before the lookup.
    assert lookup.index("eng->JudgementGeneration()") < lookup.index("live_read_.clear();") < lookup.index("live_read_.find(fkey)")
    assert scan.index("QuickContentFingerprint(full_path, fp_ok)") < scan.index(same_form) < scan.index("StreamDocumentPages(")
    # Remembered after the pages were read to the end: a scan that broke off remembers nothing.
    assert remember.index("live_read_[fkey] = content_fp;") < remember.index("return flagged_now;")
    # Bounded - and emptied before the entry goes in, so the file just read keeps its own entry.
    bound = "if (live_read_.size() >= kLiveReadLimit) live_read_.clear();\n            live_read_[fkey] = content_fp;"
    assert bound in remember, "the memory has no bound, or the file just read loses its entry at the limit"
    # With the fingerprint from before the scan, and no second read after it: a file that changed
    # while it was read differs at its next message. The second read was a whole read of the file
    # for no gain - it told the same as the next message does.
    assert "QuickContentFingerprint(full_path, still_ok)" not in remember
    assert remember.index("live_read_[fkey] = content_fp;") < remember.index("return flagged_now;")
    # A file of nothing but tiny pages broke off as well; a tiny page in a file with readable pages did not.
    assert "if (!ok_stream || (skipped_tiny_image && page_hits.empty()) || (cancel_flag && cancel_flag->load())) {\n            return false;\n        }" in scan


def test_only_the_live_worker_touches_the_memory() -> None:
    # The memory takes no lock: that holds only while one worker thread reads and writes it. The
    # flag next to it is atomic and is counted apart (test_a_new_judgement_empties_the_memory_before_the_next_scan).
    # Eight places: the declaration, the loop's reset, the lookup's emptying and its read, the bound, the remembering.
    assert ENGINE.count("live_read_") - ENGINE.count("live_read_reset_") == 8, "a place besides the declaration, the lookup, the bound and the reset touches the memory"
    assert ENGINE.count("ScanSingleFileInternal(") == 4, "a caller of the scan was added"
    live_calls = [line for line in ENGINE.splitlines() if "ScanSingleFileInternal(" in line and ", true," in line]
    assert live_calls == ["            bool new_hit = ScanSingleFileInternal(ready_item.full_path, true, nullptr);"], "the live way is not the only one that reads as live"
    worker = _block(ENGINE, "    void StartLiveDebounceWorker() {\n", "\n    }\n")
    assert "if (live_worker_thread_.joinable()) return;" in worker, "a second live worker could start"


def test_a_new_judgement_empties_the_memory_before_the_next_scan() -> None:
    # Another engine or another mask judges a file differently, so what the live way read before is
    # no reason to skip it. The flag is set where those change (the API thread); the memory itself is
    # emptied by the live worker, the one thread that holds it.
    assert "std::atomic<bool> live_read_reset_ = false;" in ENGINE
    loop = _block(ENGINE, "    void LiveDebounceLoop() {\n", "\n    bool ScanSingleFileInternal(")
    reset = "if (live_read_reset_.exchange(false)) live_read_.clear();"
    assert loop.count(reset) == 1 and loop.index(reset) < loop.index("ScanSingleFileInternal(ready_item.full_path, true, nullptr)")
    assert ENGINE.count("live_read_reset_.store(true);") == 2 and ENGINE.count("live_read_reset_.exchange(false)") == 1, "the flag is set or cleared in another place"
    for head in ("void FileGuardController::Initialize(\n", "void FileGuardController::SetCategoryMask(unsigned category_mask) {\n"):
        assert "impl_->live_read_reset_.store(true);" in _block(ENGINE, head, "\n}\n"), f"{head.strip()} does not set the flag"
    selftest = _block(ENGINE, "    // Block N9: the guard's own output is not scanned", "\n    // Test IgnoreFinding")
    assert "ctrl.SetCategoryMask(PS_CAT_ALL);" in selftest, "the self-test does not judge anew"
    assert "[FAIL] N9 new judgement: after another mask the file read before did not come through the scanner again." in selftest


def test_a_learning_step_empties_the_memory_before_the_next_scan() -> None:
    # A learning step judges a file differently too - most of all the learn-on-commit of a save. The
    # engine counts its changes (an atomic, so the live thread asks without a lock); the scan reads
    # the count where the engine is known to be there, and empties the memory when it moved.
    scan = _scan()
    assert "uint64_t engine_generation_ = 0;" in ENGINE, "the memory does not say under which judgement it was read"
    assert scan.index("eng = eng_;") < scan.index("const uint64_t generation = eng->JudgementGeneration();") < scan.index("live_read_.find(fkey)")
    assert "if (generation != engine_generation_) {\n                live_read_.clear();\n                engine_generation_ = generation;\n            }" in scan
    assert "GetHeuristicsStats" not in ENGINE, "the guard reads the unlocked stats of the engine from its live thread"
    # The self-test measures it with a real learning step, saved to the profile of the test.
    selftest = _block(ENGINE, "    // Block N9: the guard's own output is not scanned", "\n    // Test IgnoreFinding")
    step = "learned_saved = eng.CommitUserLearningAndSave(first, fin, toks, learned_rx, learned_saved) && learned_saved;"
    assert step in selftest and "eng.JudgementGeneration() == generation_before" in selftest, "the self-test does not learn before it asks for a second scan"
    assert selftest.index(step) > selftest.index("ctrl.SetCategoryMask(PS_CAT_ALL);"), "the learning step comes before the part of the mask"
    assert "if (!write_same_bytes(live_png)) {\n            ctrl.Shutdown();\n            std::cerr << \"[FAIL] N9 learning step:" in selftest
    assert "[FAIL] N9 learning step: after the engine learned, the file read before did not come through the scanner again." in selftest
    assert selftest.count("return cleanup_all(103);") == 1 and selftest.count("return cleanup_all(105);") == 1


def test_the_name_is_the_one_the_writer_uses() -> None:
    writer = _block(ENGINE, "std::wstring FindFreeRedactedCopyPath(", "\n}\n")
    assert 'stem + L"_geschwaerzt" + suffix + ext' in writer and 'L"_geschwaerzt_" + std::to_wstring(GetTickCount64())' in writer
    assert NAME_H.count('L"_geschwaerzt"') == 1, "the rule names its mark more than once, or not at all"


def test_the_self_test_measures_both_halves_on_the_watcher() -> None:
    selftest = _block(ENGINE, "    // Block N9: the guard's own output is not scanned", "\n    // Test IgnoreFinding")
    assert 'JoinWinPath(scan_dir, L"live_eingang_geschwaerzt.png")' in selftest, "no file under the output name goes to the watcher"
    assert "[FAIL] N9 own output: a file under the guard's output name went through the scanner." in selftest
    assert "std::ofstream ofs(ToExtendedPath(path), std::ios::binary | std::ios::trunc);" in selftest, "the same bytes are not written again"
    assert "[FAIL] N9 second scan: the same file, unchanged, went through the scanner again." in selftest
    assert 'CreateSyntheticPiiPng(live_png, L"Kontakt: Berta Langfeld")' in selftest, "the changed file is not written"
    assert "[FAIL] N9 changed file: the changed file did not come through the scanner again." in selftest


def test_nothing_came_is_read_after_a_measured_time_only() -> None:
    # "Nothing came" is a statement about a wait. A fixed sleep let a slow machine pass without the
    # rule, a message dropped along the way let a fast one pass without the memory. The wait is as
    # long again as the live find took on this machine, and every message from the write on is counted.
    selftest = _block(ENGINE, "    // Block N9: the guard's own output is not scanned", "\n    // Test IgnoreFinding")
    assert "const long long live_settle_ms = std::max(3000LL, 2 * live_first_ms);" in selftest
    assert selftest.count("live_settle_ms)") == 4, "a part reads 'nothing came' before the measured time"
    assert "Sleep(3000);" not in selftest and "Sleep(700);" not in selftest, "a fixed sleep is back"
    written = selftest.index("if (!write_same_bytes(live_png)) {")
    quiet = selftest.index("auto t_quiet0 = std::chrono::steady_clock::now();")
    assert written < quiet, "the wait of the second scan starts before the file is written"
    assert selftest[quiet:].split("if (second_scan) {", 1)[0].count("drain_live_notify()") == 1, "a message is dropped on the way"


def test_the_copies_keep_being_read_under_a_plain_name() -> None:
    # The leak check of the redacted copies (re-scan, 0 findings) would go hollow now that every
    # scan skips their name: the self-test puts the same bytes under a plain name and scans that.
    copies = _block(ENGINE, "    // Block N9: every scan skips the guard's own output name now", "\n    std::cout << \"[PASS] N9 copies:")
    assert 'JoinWinPath(scan_dir, L"beleg_2022_geschwaerzt.png"), msg_pdf_out' in copies
    assert "CopyFileW(" in copies and copies.index("StartScanSingleFolder(copies_dir)") < copies.index("GetFindingsSnapshot().empty()")
    assert "Re-scan of the redacted copies under a plain name found residual PII" in copies[ copies.index("StartScanSingleFolder(copies_dir)") :]


def test_the_build_runs_the_guard_self_test() -> None:
    assert BUILD.count('"--test-file-guard"') == 1, "the build step does not run the guard's self-test"
